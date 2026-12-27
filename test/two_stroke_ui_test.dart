import 'dart:typed_data';

import 'package:cylinderworks/ui/engine_controls.dart';
import 'package:cylinderworks/ui/engine_state.dart';
import 'package:cylinderworks/ui/inspection.dart';
import 'package:cylinderworks/ui/pressure_trace.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';

Map<String, Object> _twoStrokeMap() => {
  'engineId': 1,
  'engineAvailable': 3,
  'cycleDeg': 360,
  'rpm': 1200.0,
  'actualRpm': 1120.0,
  'meanRpm': 1185.0,
  'state': 2,
  'angleDeg': 90.0,
  'paused': false,
  'visibleMask': 127,
  'timeScale': 1.0,
  'busVolts': 12.4,
  'currentAmps': 2.1,
  'pressureBar': 4.25,
  'peakBar': 21.5,
  'caseBar': 0.86,
  'temperatureK': 640.0,
  'volumeCc': 64.2,
  'caseCc': 389.4,
  'fault': 0,
  'fires': 14,
  'misses': 1,
  'reason': 0,
  'cameraPreset': -1,
  'quality': 0,
  'boreMm': 54.0,
  'strokeMm': 54.5,
  'rodMm': 105.0,
  'compression': 11.853656254212979,
  'trappedCompression': 7.610739046096411,
  'minIdle': 1000.0,
  'maxIdle': 3000.0,
  'reedMm': 0.28,
  'reedFlow': 0.00125,
  'transferFlow': -0.0004,
  'intakeFlow': 0.00125,
  'exhaustFlow': -0.0032,
  'transferAreaMm2': 214.5,
  'exhaustAreaMm2': 0.0,
  'pressureTrace': Float64List.fromList(List.generate(73, (i) => i / 10)),
  'caseTrace': Float64List.fromList(List.generate(73, (i) => 0.5 + i / 100)),
};

Map<String, Object> _fourStrokeMap() => {
  'engineId': 0,
  'engineAvailable': 3,
  'cycleDeg': 720,
  'rpm': 1200.0,
  'actualRpm': 1170.0,
  'meanRpm': 1180.0,
  'state': 2,
  'angleDeg': 330.0,
  'paused': false,
  'visibleMask': 127,
  'timeScale': 1.0,
  'busVolts': 12.3,
  'currentAmps': 2.6,
  'pressureBar': 9.1,
  'peakBar': 14.2,
  'temperatureK': 780.0,
  'volumeCc': 51.4,
  'intakeMm': 0.0,
  'exhaustMm': 0.2,
  'fault': 0,
  'fires': 9,
  'misses': 0,
  'reason': 0,
  'cameraPreset': -1,
  'quality': 0,
  'boreMm': 60.0,
  'strokeMm': 80.0,
  'rodMm': 120.4,
  'compression': 8.5,
  'trappedCompression': 8.5,
  'minIdle': 900.0,
  'maxIdle': 3000.0,
  'pressureTrace': Float64List.fromList(List.generate(145, (i) => i / 10)),
};

void main() {
  test('two-stroke state, traces, labels and defaults are cycle-aware', () {
    final map = _twoStrokeMap();
    final state = EngineControlsState.fromMap(map);
    expect(state.isTwoStroke, isTrue);
    expect(state.cycleDeg, 360);
    expect(state.pressureTrace, hasLength(73));
    expect(state.caseTrace, hasLength(73));
    expect(state.cameraNames, cameraPresets2t);
    expect(state.partLabels, partLabels2t);
    expect(state.engineName, 'Two-stroke');
    expect(state.displacementCc, closeTo(124.82, 0.01));
    expect(traceLengthForCycle(360), 73);
    expect(traceLengthForCycle(720), 145);
    expect(
      [0, 179, 180, 359, 360].map((a) => strokeAt(a, 360)),
      ['Power / exhaust', 'Power / exhaust',
       'Transfer / compression', 'Transfer / compression', 'Power / exhaust'],
    );
    expect(pistonDirection(90, 360), 'Down · power / exhaust');
    expect(pistonDirection(270, 360), 'Up · transfer / compression');

    // A 145-point trace must not leak into a 360-degree engine.
    final crossed = EngineControlsState.fromMap({
      ...map,
      'pressureTrace': List.generate(145, (i) => i / 10),
      'caseTrace': List.generate(145, (i) => i / 10),
    });
    expect(crossed.pressureTrace, isEmpty);
    expect(crossed.caseTrace, isEmpty);
    for (final bad in [
      null,
      <double>[],
      List.generate(73, (i) => i / 10)..[3] = double.nan,
      List.generate(73, (i) => i / 10)..[4] = -1,
    ]) {
      expect(EngineControlsState.fromMap({...map, 'caseTrace': bad}).caseTrace, isEmpty);
    }

    final defaults = EngineControlsState.fromMap({'engineId': 1});
    expect(defaults.boreMm, 54);
    expect(defaults.strokeMm, 54.5);
    expect(defaults.rodMm, 105);
    expect(defaults.minIdle, 1000);
    expect(defaults.caseBar, 1.01325);
    final four = EngineControlsState.fromMap({'engineId': 0, 'cycleDeg': 360});
    expect(four.caseTrace, isEmpty);
    expect(four.boreMm, 60);
    expect(four.cycleDeg, 720);
  });

  testWidgets('selector, paused 360-degree scrub and inspection switch cleanly', (
    tester,
  ) async {
    const channel = MethodChannel('engine/controls');
    final messenger = tester.binding.defaultBinaryMessenger;
    var snapshot = _twoStrokeMap();
    var audioEnabled = true;
    final calls = <MethodCall>[];
    messenger.setMockMethodCallHandler(channel, (call) async {
      if (call.method != 'getControls') calls.add(call);
      final args = call.arguments;
      switch (call.method) {
        case 'setEngine':
          snapshot = args['engineId'] == 0 ? _fourStrokeMap() : _twoStrokeMap();
        case 'setAudioEnabled':
          audioEnabled = args['enabled'] as bool;
        case 'setPaused':
          snapshot = {...snapshot, 'paused': args['paused'] as bool};
        case 'setAngleDegrees':
          snapshot = {...snapshot, 'angleDeg': args['degrees'] as double};
        case 'setCylinderAngleDegrees':
          snapshot = {
            ...snapshot,
            'angleDeg': args['degrees'] as double,
            'focusedAngleDeg': args['degrees'] as double,
          };
        case 'resetCold':
          snapshot = {...snapshot, 'state': 0, 'rpm': 0.0, 'paused': false};
      }
      return {...snapshot, 'audioEnabled': audioEnabled, 'audioAvailable': true};
    });
    addTearDown(() => messenger.setMockMethodCallHandler(channel, null));
    await tester.pumpWidget(
      MaterialApp(
        home: Scaffold(
          body: SizedBox(width: 360, height: 620, child: EngineControlsPanel()),
        ),
      ),
    );
    await tester.pumpAndSettle();
    expect(tester.widget<Slider>(find.byType(Slider)).min, 1000);
    expect(tester.widget<Slider>(find.byType(Slider)).max, 3000);

    await tester.tap(find.byTooltip('Mute engine sound'));
    await tester.pumpAndSettle();
    expect(calls.single.method, 'setAudioEnabled');
    expect(calls.single.arguments, {'enabled': false});
    await tester.tap(find.text('Pause'));
    await tester.pumpAndSettle();
    expect(snapshot['paused'], true);
    await tester.tap(find.text('Explore'));
    await tester.pumpAndSettle();
    final poseSlider = find.byKey(const Key('pose'));
    await tester.ensureVisible(poseSlider);
    await tester.pumpAndSettle();
    expect(tester.widget<Slider>(poseSlider).max, 360);
    await tester.drag(poseSlider, const Offset(500, 0));
    await tester.pumpAndSettle();
    expect(snapshot['angleDeg'], 360.0);
    expect(calls.last.method, 'setCylinderAngleDegrees');
    expect(calls.last.arguments, {'slot': 0, 'degrees': 360.0});

    await tester.ensureVisible(find.byKey(const Key('explore-readings')));
    await tester.pumpAndSettle();
    await tester.tap(find.byKey(const Key('explore-readings')));
    await tester.pumpAndSettle();
    expect(find.text('Manual pose · Geometry only'), findsOneWidget);
    expect(find.textContaining('Thermodynamics frozen'), findsOneWidget);

    await tester.tap(find.text('Run'));
    await tester.pumpAndSettle();
    await tester.tap(find.text('Build'));
    await tester.pumpAndSettle();
    await tester.tap(find.text('Four-stroke'));
    await tester.pumpAndSettle();
    expect(calls.where((c) => c.method == 'setEngine').last.arguments, {'engineId': 0});
    expect(find.text('60 × 80 mm'), findsOneWidget);
    expect(find.text('226.19 cc'), findsOneWidget);
    await tester.tap(find.text('Run'));
    await tester.pumpAndSettle();
    expect(find.byTooltip('Unmute engine sound'), findsOneWidget);
    await tester.tap(find.text('Explore'));
    await tester.pumpAndSettle();
    await tester.ensureVisible(find.byKey(const Key('explore-readings')));
    await tester.pumpAndSettle();
    await tester.tap(find.byKey(const Key('explore-readings')));
    await tester.pumpAndSettle();
    expect(find.text('60 × 80 mm'), findsOneWidget);
    expect(find.text('226.19 cc'), findsOneWidget);

    await tester.tap(find.text('Build'));
    await tester.pumpAndSettle();
    await tester.tap(find.text('Two-stroke'));
    await tester.pumpAndSettle();
    expect(calls.where((c) => c.method == 'setEngine').last.arguments, {'engineId': 1});
    await tester.tap(find.text('Run'));
    await tester.pumpAndSettle();
    expect(find.byTooltip('Unmute engine sound'), findsOneWidget);
    expect(calls.where((c) => c.method == 'setAudioEnabled'), hasLength(1));
    expect(find.text('Two-stroke'), findsNothing);
    expect(tester.widget<Slider>(find.byType(Slider)).min, 1000);
    await tester.tap(find.text('Explore'));
    await tester.pumpAndSettle();
    await tester.ensureVisible(find.byKey(const Key('explore-readings')));
    await tester.pumpAndSettle();
    await tester.tap(find.byKey(const Key('explore-readings')));
    await tester.pumpAndSettle();
    for (final text in [
      'Cylinder & crankcase', 'Crankcase pressure', '0.86 bar abs',
      'Reed lift', '0.28 mm', 'Reed flow', '+1.25 g/s',
      'Transfer flow', '-0.40 g/s', 'Exhaust flow', '-3.20 g/s',
      '54 × 54.5 mm', '105 mm', '124.82 cc', '11.85:1', '7.61:1',
    ]) {
      expect(find.text(text), findsOneWidget, reason: text);
    }
    await tester.pumpWidget(const SizedBox.shrink());
  });

  testWidgets('crank-angle pressure trace switches depth with a shared cursor', (
    tester,
  ) async {
    final cylinder = List<double>.generate(73, (i) => i == 10 ? 22.0 : 1.0 + i / 10);
    final crankcase = List<double>.generate(73, (i) => i == 4 ? 1.9 : 0.7 + i / 100);
    Future<void> show({List<double>? caseSamples}) => tester.pumpWidget(
      MaterialApp(
        home: Scaffold(
          body: SizedBox(
            width: 320,
            child: PressureTrace(
              samples: cylinder,
              caseSamples: caseSamples ?? crankcase,
              cycleDeg: 360,
              compact: true,
            ),
          ),
        ),
      ),
    );
    await show();
    expect(find.text('Cylinder pressure'), findsOneWidget);
    expect(find.text('Peak · 50° · Power / exhaust'), findsOneWidget);
    expect(find.text('22.00 bar abs'), findsOneWidget);
    await tester.tap(find.text('Crankcase'));
    await tester.pump();
    expect(find.text('Crankcase pressure'), findsOneWidget);
    expect(find.text('Peak · 20° · Power / exhaust'), findsOneWidget);
    expect(find.text('1.90 bar abs'), findsOneWidget);
    final plot = find.byKey(const Key('pressure-plot'));
    final rect = tester.getRect(plot);
    await tester.tapAt(rect.center);
    await tester.pump();
    final picked = find.textContaining('° · Power / exhaust');
    expect(picked, findsOneWidget);
    final angle = tester.widget<Text>(picked).data!.split('°').first;
    await tester.tap(find.text('Cylinder'));
    await tester.pump();
    expect(find.text('Cylinder pressure'), findsOneWidget);
    expect(find.text('$angle° · Power / exhaust'), findsOneWidget);
    expect(find.text('${cylinder[int.parse(angle) ~/ 5].toStringAsFixed(2)} bar abs'),
        findsOneWidget);

    await tester.tap(find.byTooltip('Show samples'));
    await tester.pumpAndSettle();
    expect(find.text('$angle°'), findsOneWidget);
    expect(find.text('Power / exhaust'), findsWidgets);

    await show(caseSamples: const []);
    expect(find.text('Crankcase pressure'), findsNothing);
    final caseButton = tester.widget<TextButton>(
      find.widgetWithText(TextButton, 'Crankcase'),
    );
    expect(caseButton.onPressed, isNull);
    await tester.tap(find.text('Crankcase'));
    await tester.pump();
    expect(find.text('Cylinder pressure'), findsOneWidget);
    await show(caseSamples: List.generate(145, (i) => 1.0));
    expect(find.text('Cylinder pressure'), findsOneWidget);
    expect(tester.widget<TextButton>(
      find.widgetWithText(TextButton, 'Crankcase'),
    ).onPressed, isNull);
  });

  testWidgets('inspection sign conventions and paused geometry-only state', (
    tester,
  ) async {
    final live = EngineControlsState.fromMap(_twoStrokeMap());
    await tester.pumpWidget(MaterialApp(
      home: Scaffold(body: SingleChildScrollView(
        child: SizedBox(width: 320, child: Inspection(state: live)),
      )),
    ));
    expect(find.text('+1.25 g/s'), findsOneWidget);
    expect(find.text('-0.40 g/s'), findsOneWidget);
    expect(find.text('Closed'), findsOneWidget);
    expect(find.text('214.5 mm² open'), findsOneWidget);
    expect(find.text('Down · power / exhaust'), findsOneWidget);
    expect(find.textContaining('Trapped compression uses'), findsOneWidget);

    final paused = EngineControlsState.fromMap({
      ..._twoStrokeMap(),
      'paused': true,
      'pressureBar': 4.25,
    });
    await tester.pumpWidget(MaterialApp(
      home: Scaffold(body: SingleChildScrollView(
        child: SizedBox(width: 320, child: Inspection(state: paused)),
      )),
    ));
    expect(find.text('Manual pose · Geometry only'), findsOneWidget);
    expect(find.text('4.25 bar abs'), findsNothing);
    expect(find.text('Reed & gas exchange'), findsNothing);
  });
}
