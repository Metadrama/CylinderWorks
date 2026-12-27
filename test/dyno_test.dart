import 'dart:typed_data';

import 'package:cylinderworks/ui/dyno.dart';
import 'package:cylinderworks/ui/engine_state.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';

const _stopped = EngineControlsState(engineId: 1, boreMm: 54, strokeMm: 54.5);
const _cycles = <double>[
  1200, -0.25, -0.03, -0.1, 250, 55, 470,
  2500, 7.55, 1.98, 3.8, 850, 76, 580,
  4600, 6.25, 3.01, 3.1, 1240, 70, 640,
];

Future<void> _show(
  WidgetTester tester, {
  EngineControlsState engine = _stopped,
  DynoState dyno = const DynoState(),
  String saved = '',
  String name = 'Stock',
  ValueChanged<double>? brake,
  void Function(bool, double)? pull,
  ValueChanged<String>? save,
}) => tester.pumpWidget(
  MaterialApp(
    theme: ThemeData.dark(),
    home: Scaffold(
      body: SingleChildScrollView(
        child: SizedBox(
          width: 280,
          child: DynoPanel(
            state: engine,
            dyno: dyno,
            savedRun: saved,
            buildName: name,
            onBrake: brake ?? (_) {},
            onPull: pull ?? (_, _) {},
            onSaveRun: save ?? (_) {},
            throttle: const Text('Spring grip'),
          ),
        ),
      ),
    ),
  ),
);

Future<void> _tap(WidgetTester tester, Finder target) async {
  await tester.ensureVisible(target);
  await tester.pumpAndSettle();
  await tester.tap(target);
  await tester.pumpAndSettle();
}

void main() {
  test('decodes typed or boxed cycle rows without aliasing the host buffer', () {
    for (final samples in [Float64List.fromList(_cycles), _cycles.toList()]) {
      final d = DynoState.fromMap({
        'pullSamples': samples,
        'pullStatus': 2,
        'pullBrakeNm': 3,
        'brakeNm': 50,
        'torqueNm': -1.25,
        'dynoReady': true,
      });
      samples.first = 0;
      expect(d.pullSamples, orderedEquals(_cycles));
      expect(d.pulling, isTrue);
      expect(d.pullBrakeNm, 3);
      expect(d.brakeNm, 16);
      expect(d.torqueNm, -1.25);
      expect(d.dynoReady, isTrue);
    }
    expect(DynoState.fromMap(null).pulling, isFalse);
    expect(DynoState.fromMap({'pullStatus': 1}).pulling, isTrue);
    expect(DynoState.fromMap({'pullStatus': 4}).pulling, isFalse);
    for (final bad in [
      null,
      _cycles.sublist(1),
      _cycles.toList()..[4] = double.nan,
      _cycles.toList()..[0] = -10,
      List.filled(129 * 7, 1),
    ]) {
      final d = DynoState.fromMap({'pullSamples': bad, 'pullStatus': 7});
      expect(d.pullSamples, isEmpty);
      expect(d.pullStatus, 0);
    }
  });

  testWidgets('one-tap cold pull, retained load, cancel and start interlocks', (tester) async {
    final calls = <(bool, double)>[];
    void pull(bool active, double nm) => calls.add((active, nm));
    await _show(tester, pull: pull);
    await _tap(tester, find.text('Start pull'));
    expect(calls.single, (true, 2.0));
    await _show(tester, dyno: const DynoState(pullStatus: 1), pull: pull);
    expect(find.text('Start pull'), findsNothing);
    expect(find.byType(Slider), findsNothing);
    await _tap(tester, find.text('Cancel pull'));
    expect(calls.last, (false, 2.0));
    await _show(tester, dyno: const DynoState(pullStatus: 4));
    tester.widget<Slider>(find.byKey(const Key('dyno-load'))).onChanged!(4.5);
    await _show(tester, pull: pull);
    await _tap(tester, find.text('Start pull'));
    expect(calls.last, (true, 4.5));
    for (final engine in const [
      EngineControlsState(),
      EngineControlsState(engineId: 1, paused: true),
      EngineControlsState(engineId: 1, state: 4),
    ]) {
      await _show(tester, engine: engine);
      expect(find.text('Start pull'), findsNothing);
      expect(find.text('Spring grip'), findsNothing);
    }
  });

  testWidgets('manual brake and grip are available on both running engines', (tester) async {
    for (final id in [0, 1]) {
      final running = EngineControlsState(state: 2, engineId: id, rpm: 1500);
      double? load;
      await _show(tester, engine: running, brake: (v) => load = v,
          dyno: const DynoState(dynoReady: true, torqueNm: -1.5, brakeKw: 0.45));
      expect(find.text('Spring grip'), findsOneWidget);
      expect(find.text('Start pull'), findsNothing);
      expect(find.text('-1.50 N·m'), findsOneWidget);
      expect(find.text('0.45 kW'), findsOneWidget);
      tester.widget<Slider>(find.byKey(const Key('dyno-brake'))).onChanged!(6);
      expect(load, 6);
      await _show(tester, engine: running, dyno: const DynoState(pullStatus: 2));
      expect(find.text('Spring grip'), findsNothing);
      expect(find.byType(Slider), findsNothing);
    }
  });

  testWidgets('pin round trip, inspect real RPM, switch metric and page samples', (tester) async {
    String saved = '';
    void save(String text) => saved = text;
    await _show(tester, save: save, dyno: const DynoState(pullStatus: 3, pullSamples: _cycles));
    await _tap(tester, find.text('Pin reference'));
    expect(saved, isNotEmpty);
    await tester.pumpWidget(const SizedBox.shrink());
    final next = DynoState.fromMap({
      'pullStatus': 3,
      'pullBrakeNm': 3,
      'pullSamples': [
        for (var i = 0; i < 10; i++) ...[1300 + i * 400, 4.5, 1.25, 3, 950, 65, 575],
      ],
    });
    await _show(tester, saved: saved, save: save, name: 'Race', dyno: next);
    expect(find.textContaining('Stock ·'), findsOneWidget);
    expect(find.textContaining('Race ·'), findsOneWidget);
    expect(find.textContaining('Different brake loads'), findsOneWidget);
    final plot = find.byKey(const Key('dyno-plot'));
    await tester.ensureVisible(plot);
    await tester.pumpAndSettle();
    await tester.tapAt(tester.getRect(plot).centerLeft + const Offset(1, 0));
    await tester.pump();
    expect(find.text('-0.25 N·m @ 1200 rpm'), findsOneWidget);
    expect(find.text('—'), findsOneWidget);
    await tester.sendKeyEvent(LogicalKeyboardKey.arrowRight);
    await tester.pump();
    expect(find.text('4.50 N·m @ 1300 rpm'), findsOneWidget);
    await _tap(tester, find.text('Torque · N·m'));
    await tester.tap(find.text('Power · kW').last);
    await tester.pumpAndSettle();
    await _show(tester, saved: saved, save: save, name: 'Race', dyno: next);
    expect(find.text('1.25 kW @ 1300 rpm'), findsOneWidget);
    await _tap(tester, find.byTooltip('Show sample table'));
    expect(find.text('-0.03'), findsOneWidget);
    await _tap(tester, find.byTooltip('Next samples'));
    expect(find.text('3.01'), findsOneWidget);
    await _tap(tester, find.text('Unpin'));
    expect(saved, isEmpty);
    expect(tester.takeException(), isNull);
  });

  testWidgets('interrupted partial run and invalid reference never become pin candidates', (tester) async {
    for (final text in ['{', '{"v":1,"samples":[1]}']) {
      await _show(tester, saved: text, dyno: DynoState(
        pullStatus: 4, pullSamples: _cycles.sublist(0, 7),
      ));
      expect(find.textContaining('Interrupted'), findsOneWidget);
      expect(find.text('Saved reference unavailable.'), findsOneWidget);
      expect(find.text('Pin reference'), findsNothing);
      expect(find.byKey(const Key('dyno-plot')), findsOneWidget);
      expect(tester.takeException(), isNull);
    }
  });
}
