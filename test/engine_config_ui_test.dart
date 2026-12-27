import 'dart:typed_data';

import 'package:cylinderworks/ui/engine_controls.dart';
import 'package:cylinderworks/ui/engine_state.dart';
import 'package:cylinderworks/ui/inspection.dart';
import 'package:cylinderworks/ui/precision_reel.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';

Map<String, Object?> _twoStrokeSnapshot() => {
  'engineId': 1,
  'cylinders': 1,
  'focusCylinder': 0,
  'engineAvailable': 3,
  'cycleDeg': 360,
  'rpm': 1200.0,
  'actualRpm': 1150.0,
  'meanRpm': 1180.0,
  'state': 2,
  'angleDeg': 90.0,
  'paused': false,
  'audioEnabled': true,
  'audioAvailable': true,
  'mechanicalIdle': true,
  'idleScrew': .5,
  'assembled': false,
  'throttleEpoch': 3,
  'throttleOpening': .1,
  'throttleDemand': .1,
  'visibleMask': 127,
  'timeScale': 1.0,
  'busVolts': 12.4,
  'currentAmps': 2.1,
  'pressureBar': 4.2,
  'peakBar': 21.0,
  'caseBar': .9,
  'temperatureK': 640.0,
  'volumeCc': 64.0,
  'caseCc': 389.0,
  'fault': 0,
  'fires': 10,
  'misses': 0,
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
  'reedMm': 0.1,
  'reedFlow': 0.0,
  'transferFlow': 0.0,
  'intakeFlow': 0.0,
  'exhaustFlow': 0.0,
  'transferAreaMm2': 0.0,
  'exhaustAreaMm2': 0.0,
  'exhaustTiming': 95.0,
  'transferTiming': 118.0,
  'reedLiftMax': 4.0,
  'configCustom': false,
  'configStock': true,
  'configBore': 54.0,
  'configStroke': 54.5,
  'configRod': 105.0,
  'configCompression': 11.853656254212979,
  'configExhaustTiming': 95.0,
  'configTransferTiming': 118.0,
  'configReedLift': 4.0,
  'configCylinders': 1,
  'configMaxMeanPistonSpeed': 21.0,
  'configPipeLength': 0.0,
  'maxMeanPistonSpeed': 21.0,
  'revLimitRpm': 11559.6,
  'pipeLengthMm': 785.6,
  'pipePeakRpm': 9016.5,
  'pipeBar': 1.32,
  'returnPulseBar': 1.08,
  'deliveryRatio': .81,
  'trappingPct': 65.4,
  'headTempK': 293.15,
  'wear': 0.0,
  'fouling': 0.0,
  'knockDamage': 0.0,
  'overRevDamage': 0.0,
  'heatDamage': 0.0,
  'knocks': 0,
  'pressureTrace': Float64List.fromList(List.generate(73, (i) => 1.0)),
  'caseTrace': Float64List.fromList(List.generate(73, (i) => 1.0)),
};

class _Host {
  final snapshot = _twoStrokeSnapshot();
  final calls = <MethodCall>[];
  bool clampOnApply = false;

  bool _isStock() =>
      snapshot['configBore'] == 54.0 &&
      snapshot['configStroke'] == 54.5 &&
      snapshot['configRod'] == 105.0 &&
      snapshot['configCompression'] == 11.853656254212979 &&
      snapshot['configExhaustTiming'] == 95.0 &&
      snapshot['configTransferTiming'] == 118.0 &&
      snapshot['configReedLift'] == 4.0 &&
      snapshot['configCylinders'] == 1;

  Future<Object?> respond(MethodCall call) async {
    if (call.method != 'getControls') calls.add(call);
    final args = call.arguments;
    switch (call.method) {
      case 'getWorkshop':
        return '';
      case 'setTune':
        snapshot.addAll(Map<String, Object?>.from(args as Map));
        snapshot.addAll({'state': 0, 'rpm': 0.0, 'actualRpm': 0.0});
      case 'setPull':
        snapshot['pullStatus'] = args['active'] == true ? 1 : 4;
        snapshot['pullBrakeNm'] = args['nm'];
      case 'setConfig':
        final map = Map<String, Object?>.from(args as Map);
        if (clampOnApply) {
          map['compression'] = (map['compression'] as double).clamp(9.0, 12.0);
        }
        for (final key in [
          'bore', 'stroke', 'rod', 'compression',
          'exhaustTiming', 'transferTiming', 'reedLift',
        ]) {
          snapshot['config${key[0].toUpperCase()}${key.substring(1)}'] = map[key];
        }
        final cylinders = (map['cylinders'] as num?)?.toInt() ?? 1;
        snapshot['configCylinders'] = cylinders;
        snapshot['cylinders'] = cylinders;
        snapshot['configMaxMeanPistonSpeed'] = map['maxMeanPistonSpeed'];
        snapshot['configPipeLength'] = map['pipeLength'];
        snapshot['maxMeanPistonSpeed'] = map['maxMeanPistonSpeed'];
        // Native telemetry mirrors the fitted values, derived from the config.
        snapshot['revLimitRpm'] =
            (map['maxMeanPistonSpeed'] as double) * 30.0 / (map['stroke'] as double) * 1000.0;
        final duration = 360.0 - 2.0 * (map['exhaustTiming'] as double);
        final pipe = map['pipeLength'] as double;
        final length = pipe > 0
            ? pipe
            : 500.0 * duration / (12.0 * .78 *
                ((map['maxMeanPistonSpeed'] as double) * 30.0 / (map['stroke'] as double) * 1000.0)) * 1000.0;
        snapshot['pipeLengthMm'] = length;
        snapshot['pipePeakRpm'] = 500.0 * duration / (12.0 * length * .001);
        snapshot['configStock'] = _isStock();
        snapshot['configCustom'] = snapshot['engineId'] == 1 && !_isStock();
        if (snapshot['engineId'] == 1) {
          snapshot['boreMm'] = map['bore'];
          snapshot['strokeMm'] = map['stroke'];
          snapshot['rodMm'] = map['rod'];
          snapshot['compression'] = map['compression'];
          snapshot['exhaustTiming'] = map['exhaustTiming'];
          snapshot['transferTiming'] = map['transferTiming'];
          snapshot['reedLiftMax'] = map['reedLift'];
          final c = EngineConfigValues(
            bore: map['bore'] as double,
            stroke: map['stroke'] as double,
            rod: map['rod'] as double,
            compression: map['compression'] as double,
            exhaustTiming: map['exhaustTiming'] as double,
            transferTiming: map['transferTiming'] as double,
            reedLift: map['reedLift'] as double,
            cylinders: cylinders,
          );
          snapshot['trappedCompression'] = c.trappedCompression;
        }
      case 'rebuild':
        snapshot.addAll({
          'wear': 0.0, 'fouling': 0.0, 'knockDamage': 0.0,
          'overRevDamage': 0.0, 'heatDamage': 0.0, 'knocks': 0,
          'headTempK': 300.0, 'state': 0, 'rpm': 0.0, 'actualRpm': 0.0,
          'reason': 0,
        });
      case 'setHealth':
        snapshot.addAll({
          'wear': args['wear'], 'fouling': args['fouling'],
          'knocks': args['knocks'], 'knockDamage': args['knockDamage'],
          'overRevDamage': args['overRevDamage'], 'heatDamage': args['heatDamage'],
        });
      case 'setEngine':
        final id = args['engineId'] as int;
        snapshot['engineId'] = id;
        snapshot['cycleDeg'] = id == 1 ? 360 : 720;
        snapshot['configCustom'] = id == 1 && !_isStock();
        if (id == 0) {
          snapshot.addAll({
            'boreMm': 60.0, 'strokeMm': 80.0, 'rodMm': 120.4,
            'compression': 8.5, 'trappedCompression': 8.5,
            'state': 0, 'rpm': 0.0, 'actualRpm': 0.0,
            'pressureTrace': Float64List.fromList(List.generate(145, (i) => 1.0)),
            'caseTrace': Float64List(0),
          });
        }
      case 'setRpm':
        final rpm = args['rpm'] as double;
        snapshot['rpm'] = rpm;
        if (args['activeOnly'] != true) {
          snapshot['state'] = rpm == 0 ? 0 : 1;
          snapshot['reason'] = 0;
        }
      case 'resetCold':
        snapshot.addAll({'state': 0, 'rpm': 0.0, 'actualRpm': 0.0, 'reason': 0});
      case 'setThrottle':
        return null;
    }
    return snapshot;
  }
}

Future<_Host> _mount(
  WidgetTester tester, {
  Size size = const Size(360, 640),
  double textScale = 1.0,
  bool compact = false,
}) async {
  tester.platformDispatcher.textScaleFactorTestValue = textScale;
  addTearDown(tester.platformDispatcher.clearTextScaleFactorTestValue);
  final host = _Host();
  const channel = MethodChannel('engine/controls');
  final messenger = tester.binding.defaultBinaryMessenger;
  messenger.setMockMethodCallHandler(channel, host.respond);
  addTearDown(() => messenger.setMockMethodCallHandler(channel, null));
  await tester.pumpWidget(
    MaterialApp(
      theme: ThemeData.dark(),
      home: Scaffold(
        body: SizedBox(
          width: size.width,
          height: size.height,
          child: EngineControlsPanel(compact: compact),
        ),
      ),
    ),
  );
  await tester.pumpAndSettle();
  return host;
}

Future<void> _tap(WidgetTester tester, Finder finder) async {
  await tester.ensureVisible(finder);
  await tester.pumpAndSettle();
  await tester.tap(finder);
  await tester.pumpAndSettle();
}

void main() {
  testWidgets('combined workshop draft survives polls, applies both parts and starts a pull', (tester) async {
    final host = await _mount(tester);
    host.snapshot['pullStatus'] = 0;
    await tester.pump(const Duration(milliseconds: 150));
    await _tap(tester, find.text('Build'));
    await _tap(tester, find.text('Road'));
    await _tap(tester, find.byKey(const Key('workshop-tuner')));
    tester.widget<Slider>(find.byKey(const Key('tune-mainPct'))).onChanged!(88);
    await tester.pump(const Duration(milliseconds: 250));
    expect(find.textContaining('Draft · Road · Tuned'), findsOneWidget);
    expect(host.calls.where((c) => c.method.startsWith('set')), isEmpty);
    await _tap(tester, find.byKey(const Key('config-apply')));
    expect(host.calls.map((c) => c.method), ['getWorkshop', 'setConfig', 'setTune']);
    expect(host.snapshot['mainPct'], 88);
    expect(host.snapshot['configBore'], 56);
    expect(find.text('Applied · Road · Tuned'), findsOneWidget);
    await _tap(tester, find.text('Test'));
    tester.widget<Slider>(find.byKey(const Key('dyno-load'))).onChanged!(3.5);
    await _tap(tester, find.text('Build'));
    await _tap(tester, find.text('Test'));
    await _tap(tester, find.byKey(const Key('test-dyno')));
    await _tap(tester, find.text('Start pull'));
    expect(host.calls.last.arguments, {'active': true, 'nm': 3.5});
    await _tap(tester, find.text('Cancel pull'));
    expect(host.calls.last.arguments, {'active': false, 'nm': 3.5});
    expect(tester.takeException(), isNull);
  });

  test('config parsing, derivation, clamping and health labels match native limits', () {
    final state = EngineControlsState.fromMap(_twoStrokeSnapshot());
    expect(state.configStock, isTrue);
    expect(state.configCustom, isFalse);
    expect(state.configValues.sameAs(const EngineConfigValues()), isTrue);
    expect(state.headTempK, 293.15);
    expect(state.healthSummary, 'Healthy');
    expect(state.healthWarning, isNull);

    final stock = const EngineConfigValues();
    expect(stock.displacementCc, closeTo(124.817, 0.001));
    expect(stock.clearanceCc, closeTo(11.5, 0.001));
    expect(stock.trappedCompression, closeTo(7.610739046096411, 1e-9));
    expect(stock.exhaustDuration, 170);
    expect(stock.transferDuration, 124);
    expect(stock.portGap, 23);
    for (final preset in enginePresets) {
      final clamped = preset.values.clamped();
      expect(clamped.sameAs(preset.values), isTrue, reason: preset.name);
      expect(clamped.portGap, greaterThanOrEqualTo(12));
    }
    // Real-world two-strokes keep their native dimensions and adaptive crown.
    final tzm = enginePresets.firstWhere((p) => p.name == 'TZM 150').values;
    expect(tzm.bore, 59);
    expect(tzm.stroke, 54);
    expect(tzm.pinDepthMm, closeTo(23, 1e-9));
    expect(tzm.crownY, 160);
    expect(tzm.pistonHeightMm, closeTo(62.5, 1e-9));
    expect(tzm.fullShell, isTrue);
    final mx = enginePresets.firstWhere((p) => p.name == '250 MX').values;
    expect(mx.bore, 66.4);
    expect(mx.stroke, 72);
    expect(mx.pinDepthMm, closeTo(18, 1e-9));
    expect(mx.crownY, closeTo(184, 1e-9));
    expect(mx.pistonHeightMm, closeTo(68.5, 1e-9));
    expect(mx.chamberHeightMm, closeTo(9, 1e-9));
    expect(mx.fullShell, isTrue);
    expect(const EngineConfigValues().fullShell, isFalse);
    expect(const EngineConfigValues(bore: 58, stroke: 54, rod: 104).fullShell, isFalse);

    final clamped = const EngineConfigValues(
      bore: 999,
      stroke: double.nan,
      rod: 200,
      compression: 30,
      exhaustTiming: 108,
      transferTiming: 100,
      reedLift: 0,
    ).clamped();
    expect(clamped.bore, 90);
    expect(clamped.stroke, 40);
    expect(clamped.rod, 160);
    expect(clamped.compression, 16);
    expect(clamped.exhaustTiming, 108);
    expect(clamped.transferTiming, 120);
    expect(clamped.reedLift, 2.5);
    expect(clamped.portGap, 12);

    // Mean-piston-speed ceiling and pipe tuning derive like Geometry2T.
    expect(stock.cutRpm, closeTo(21 * 30 / .0545, 1e-6));
    expect(stock.pipeIsAuto, isTrue);
    expect(stock.resolvedPipeLengthMm, closeTo(785.6, .1));
    expect(stock.pipeTotalMm, closeTo(stock.resolvedPipeLengthMm / .73, 1e-6));
    expect(stock.pipePeakRpm, closeTo(9016.5, 1));
    final tuned = const EngineConfigValues(
      maxMeanPistonSpeed: 100,
      pipeLength: 700,
    ).clamped();
    expect(tuned.maxMeanPistonSpeed, 26);
    expect(tuned.pipeLength, 700);
    expect(tuned.pipePeakRpm, greaterThan(stock.pipePeakRpm));
    expect(const EngineConfigValues(maxMeanPistonSpeed: double.nan).clamped().maxMeanPistonSpeed, 14);
    expect(const EngineConfigValues(pipeLength: double.nan).clamped().pipeLength, 0);
    expect(const EngineConfigValues(pipeLength: -5).clamped().pipeLength, 0);
    expect(const EngineConfigValues(pipeLength: 50).clamped().pipeLength, 300);
    expect(const EngineConfigValues(pipeLength: 9999).clamped().pipeLength, 1800);

    final configured = EngineControlsState.fromMap({
      ..._twoStrokeSnapshot(),
      'configBore': 100.0,
      'configStroke': 56.0,
      'configRod': 500.0,
      'configExhaustTiming': 108.0,
      'configTransferTiming': 100.0,
      'configStock': false,
      'configCustom': true,
      'headTempK': double.nan,
      'wear': -2.0,
      'fouling': 4.0,
      'knockDamage': double.nan,
      'overRevDamage': .4,
      'heatDamage': 1.2,
      'knocks': -3,
    });
    expect(configured.configBore, 90);
    expect(configured.configRod, 160);
    expect(configured.configTransferTiming, 120);
    expect(configured.configStock, isFalse);
    expect(configured.configCustom, isTrue);
    expect(configured.headTempK, 293.15);
    expect(configured.wear, 0);
    expect(configured.fouling, 1);
    expect(configured.knockDamage, 0);
    expect(configured.overRevDamage, .4);
    expect(configured.heatDamage, 1);
    expect(configured.knocks, 0);
    expect(configured.healthSummary, 'Failed');
    expect(
      [11, 12, 13, 14, 15].map((r) => EngineControlsState.fromMap({'reason': r}).reasonName),
      ['Seizure / overheat', 'Fouled plug', 'Fuel starvation', 'Knock damage', 'Over-rev damage'],
    );

    final hot = EngineControlsState.fromMap({
      ..._twoStrokeSnapshot(),
      'headTempK': 548.0,
      'fouling': .56,
      'wear': .3,
      'knocks': 2,
      'state': 5,
      'reason': 11,
    });
    expect(hot.healthSummary, 'Failed');
    expect(hot.healthWarning, contains('overheat'));
    final worn = EngineControlsState.fromMap({
      ..._twoStrokeSnapshot(),
      'headTempK': 460.0,
      'fouling': .56,
    });
    expect(worn.healthSummary, 'Worn');
    expect(worn.healthWarning, 'Plug fouling 56% · weak spark');
    final cool = EngineControlsState.fromMap({
      ..._twoStrokeSnapshot(),
      'headTempK': 460.0,
    });
    expect(cool.healthSummary, 'Healthy');
  });

  testWidgets('hundredth-mm reels validate entry, update fit and apply only on request', (tester) async {
    final host = await _mount(tester);
    await _tap(tester, find.text('Build'));
    await _tap(tester, find.byKey(const Key('config-stroke')));
    for (final invalid in ['NaN', '99.01', '54.001']) {
      await tester.enterText(find.byType(TextFormField), invalid);
      await _tap(tester, find.text('Set'));
      expect(find.byType(TextFormField), findsOneWidget);
    }
    await tester.enterText(find.byType(TextFormField), '54,72');
    await _tap(tester, find.text('Set'));
    await _tap(tester, find.byTooltip('Increase Rod length'));
    await _tap(tester, find.byTooltip('Decrease Bore'));
    const draft = EngineConfigValues(stroke: 54.72, rod: 105.01, bore: 53.99);
    expect(find.text('${draft.chamberHeightMm.toStringAsFixed(3)} mm'), findsOneWidget);
    expect(tester.widget<Text>(find.byKey(const Key('draft-displacement'))).data,
        draft.displacementCc.toStringAsFixed(2));
    expect(host.calls.where((call) => call.method == 'setConfig'), isEmpty);
    await _tap(tester, find.byKey(const Key('config-apply')));
    expect(host.calls.last.arguments, draft.toMap());
    await tester.pumpWidget(const SizedBox.shrink());
  });

  testWidgets('presets stage, clamp port gap, apply and reset geometry', (tester) async {
    final host = await _mount(tester);
    await _tap(tester, find.text('Build'));
    expect(find.text('Two-stroke configuration · Stock'), findsOneWidget);
    final apply = find.byKey(const Key('config-apply'));
    final reset = find.byKey(const Key('config-reset'));
    expect(tester.widget<FilledButton>(apply).onPressed, isNull);
    expect(tester.widget<OutlinedButton>(reset).onPressed, isNull);

    await _tap(tester, find.widgetWithText(TextButton, 'Road'));
    expect(tester.widget<FilledButton>(apply).onPressed, isNotNull);
    expect(tester.widget<OutlinedButton>(reset).onPressed, isNotNull);
    expect(find.text('${(56.0 * 56.0 * 3.141592653589793 / 4 * 53 / 1000).toStringAsFixed(2)} cc'),
        findsWidgets);
    double reel(String name) => tester.widget<PrecisionReel>(find.byKey(Key('config-$name'))).value;
    expect(reel('exhaust'), 97);

    await _tap(tester, find.byTooltip('Increase Bore'));
    expect(reel('bore'), 56.01);
    await _tap(tester, apply);
    expect(host.calls.last.method, 'setConfig');
    expect(host.calls.last.arguments, {
      'bore': 56.01, 'stroke': 53.0, 'rod': 103.0, 'compression': 12.2,
      'exhaustTiming': 97.0, 'transferTiming': 120.0, 'reedLift': 4.0,
      'cylinders': 1, 'maxMeanPistonSpeed': 21.0, 'pipeLength': 0.0,
    });
    expect(find.text('Two-stroke configuration · Custom'), findsOneWidget);
    expect(tester.widget<FilledButton>(apply).onPressed, isNull);
    expect(reel('transfer'), 120);
    expect(find.text('120.00'), findsOneWidget);

    // A draft with exhaust timing at its limit pushes transfer timing up to
    // keep the 12 degree port gap, matching EngineConfig::Clamped.
    await _tap(tester, find.widgetWithText(TextButton, 'Stock'));
    final exhaust = find.byKey(const Key('config-exhaust'));
    await tester.ensureVisible(exhaust);
    await tester.pumpAndSettle();
    await _tap(tester, exhaust);
    await tester.enterText(find.byType(TextFormField), '112');
    await _tap(tester, find.text('Set'));
    expect(reel('exhaust'), 112);
    expect(reel('transfer'), 124);
    expect(find.text('12°'), findsOneWidget);
    await _tap(tester, reset);
    expect(reel('bore'), 56.01);
    expect(find.text('Two-stroke configuration · Custom'), findsOneWidget);

    // The native reply wins when it clamps a value the UI allowed through.
    host.clampOnApply = true;
    await _tap(tester, find.widgetWithText(TextButton, 'Road'));
    await _tap(tester, apply);
    expect(host.calls.last.arguments['compression'], 12.2);
    expect(reel('compression'), 12);
    expect(find.textContaining('${EngineConfigValues(bore: 56, stroke: 53, rod: 103, compression: 12).clearanceCc.toStringAsFixed(2)} cc'),
        findsWidgets);
    await _tap(tester, find.text('Four-stroke'));
    expect(find.text('Four-stroke geometry'), findsOneWidget);
    expect(find.textContaining('Staged two-stroke configuration'), findsOneWidget);
    await _tap(tester, find.text('Configure two-stroke'));
    expect(host.calls.where((c) => c.method == 'setEngine').last.arguments, {'engineId': 1});
    expect(find.text('Two-stroke configuration · Custom'), findsOneWidget);
    await tester.pumpWidget(const SizedBox.shrink());
  });

  testWidgets('MPS limit and pipe length stage derived rev ceiling and resonance until apply', (tester) async {
    final host = await _mount(tester);
    await _tap(tester, find.text('Build'));
    double reel(String name) => tester.widget<PrecisionReel>(find.byKey(Key('config-$name'))).value;
    expect(reel('mps'), 21);
    expect(reel('pipe'), 0);
    expect(find.text('11560 rpm at 21.0 m/s'), findsOneWidget);
    expect(find.text('786 mm (auto)'), findsOneWidget);
    expect(find.text('9017 rpm · total 1076 mm'), findsOneWidget);

    await _tap(tester, find.byTooltip('Increase MPS limit'));
    expect(reel('mps'), 21.5);
    expect(find.text('11835 rpm at 21.5 m/s'), findsOneWidget);
    expect(host.calls.where((c) => c.method == 'setConfig'), isEmpty);

    final pipe = find.byKey(const Key('config-pipe'));
    await _tap(tester, pipe);
    await tester.enterText(find.byType(TextFormField), '950');
    await _tap(tester, find.text('Set'));
    expect(reel('pipe'), 950);
    expect(find.text('7456 rpm · total 1301 mm'), findsOneWidget);
    expect(host.calls.where((c) => c.method == 'setConfig'), isEmpty);

    await _tap(tester, find.byKey(const Key('config-apply')));
    expect(host.calls.last.method, 'setConfig');
    expect(host.calls.last.arguments['maxMeanPistonSpeed'], 21.5);
    expect(host.calls.last.arguments['pipeLength'], 950.0);
    expect(host.snapshot['configMaxMeanPistonSpeed'], 21.5);
    expect(host.snapshot['configPipeLength'], 950.0);
    await tester.pumpWidget(const SizedBox.shrink());
  });

  testWidgets('real-world TZM 150 and 250 MX presets stage full-shell geometry', (tester) async {
    final host = await _mount(tester);
    await _tap(tester, find.text('Build'));
    double reel(String name) => tester.widget<PrecisionReel>(find.byKey(Key('config-$name'))).value;

    await _tap(tester, find.text('TZM 150'));
    expect(reel('bore'), 59);
    expect(reel('stroke'), 54);
    expect(reel('rod'), 110);
    expect(reel('compression'), 9.5);
    expect(reel('exhaust'), 95);
    expect(reel('transfer'), 118);
    expect(reel('reed'), 4.5);
    expect(find.text('23.00 mm'), findsOneWidget);
    expect(find.text('Full procedural rebuild'), findsOneWidget);
    await _tap(tester, find.byKey(const Key('config-apply')));
    expect(host.calls.last.method, 'setConfig');
    expect(host.calls.last.arguments, {
      'bore': 59.0, 'stroke': 54.0, 'rod': 110.0, 'compression': 9.5,
      'exhaustTiming': 95.0, 'transferTiming': 118.0, 'reedLift': 4.5,
      'cylinders': 1, 'maxMeanPistonSpeed': 21.0, 'pipeLength': 0.0,
    });

    await _tap(tester, find.text('250 MX'));
    expect(reel('bore'), 66.4);
    expect(reel('stroke'), 72);
    expect(reel('rod'), 130);
    expect(reel('compression'), 9);
    expect(reel('exhaust'), 90);
    expect(reel('transfer'), 120);
    expect(reel('reed'), 5);
    expect(find.text('18.00 mm'), findsOneWidget);
    expect(find.text('184.00 mm'), findsOneWidget);
    await _tap(tester, find.byKey(const Key('config-apply')));
    expect(host.calls.last.arguments, {
      'bore': 66.4, 'stroke': 72.0, 'rod': 130.0, 'compression': 9.0,
      'exhaustTiming': 90.0, 'transferTiming': 120.0, 'reedLift': 5.0,
      'cylinders': 1, 'maxMeanPistonSpeed': 21.0, 'pipeLength': 0.0,
    });
    await tester.pumpWidget(const SizedBox.shrink());
  });

  testWidgets('health warning opens Engine health; rebuild confirms and clears wear', (
    tester,
  ) async {
    final host = await _mount(tester);
    host.snapshot.addAll({
      'headTempK': 460.0,
      'wear': .32,
      'fouling': .56,
      'knockDamage': .4,
      'overRevDamage': .1,
      'heatDamage': .2,
      'knocks': 14,
    });
    await tester.pump(const Duration(milliseconds: 80));
    await tester.pumpAndSettle();
    final warning = find.text('Plug fouling 56% · weak spark');
    expect(warning, findsOneWidget);
    await tester.tap(warning);
    await tester.pumpAndSettle();
    expect(find.text('Health · Worn'), findsOneWidget);
    for (final text in [
      'Head temperature', '460 K', '32%', '56%', '40%', '10%', '20%',
      '14 knock events recorded',
    ]) {
      expect(find.text(text), findsWidgets, reason: text);
    }

    // Health lives in Test; rebuild itself lives in Build.
    await _tap(tester, find.text('Go to Build to rebuild'));
    expect(find.text('Two-stroke configuration · Stock'), findsOneWidget);
    final rebuild = find.text('Rebuild engine…');
    await tester.ensureVisible(rebuild);
    await tester.pumpAndSettle();
    await tester.tap(rebuild);
    await tester.pumpAndSettle();
    expect(find.text('Rebuild engine?'), findsOneWidget);
    await tester.tap(find.text('Cancel'));
    await tester.pumpAndSettle();
    expect(host.calls.where((c) => c.method == 'rebuild'), isEmpty);

    await tester.tap(rebuild);
    await tester.pumpAndSettle();
    await tester.tap(find.widgetWithText(FilledButton, 'Rebuild'));
    await tester.pumpAndSettle();
    expect(host.calls.last.method, 'rebuild');
    await _tap(tester, find.text('Test'));
    await _tap(tester, find.text('Health').first);
    expect(find.text('Health · Healthy'), findsOneWidget);
    expect(find.text('0%'), findsWidgets);
    await _tap(tester, find.text('Run'));
    expect(find.text('Plug fouling 56% · weak spark'), findsNothing);
    expect(find.byKey(const Key('health-warning')), findsNothing);

    // Health failure explains the fault and routes to Test health.
    host.snapshot.addAll({'state': 5, 'rpm': 0.0, 'actualRpm': 0.0, 'reason': 14});
    await tester.pump(const Duration(milliseconds: 80));
    await tester.pumpAndSettle();
    final failed = find.text('Engine failed: Knock damage. Rebuild in Build to clear the damage.');
    expect(failed, findsOneWidget);
    await tester.tap(failed);
    await tester.pumpAndSettle();
    expect(find.text('Health · Failed'), findsOneWidget);
    expect(find.text('Head temperature'), findsOneWidget);
    await _tap(tester, find.text('Go to Build to rebuild'));
    expect(find.text('Two-stroke configuration · Stock'), findsOneWidget);
    expect(find.text('Rebuild engine…'), findsOneWidget);
    await tester.pumpWidget(const SizedBox.shrink());
  });

  testWidgets('Inspect health section reports values and exposes rebuild callback', (
    tester,
  ) async {
    var rebuilt = false;
    final state = EngineControlsState.fromMap({
      ..._twoStrokeSnapshot(),
      'headTempK': 500.0,
      'wear': .72,
      'fouling': .88,
      'knockDamage': .3,
      'overRevDamage': .2,
      'heatDamage': .1,
      'knocks': 5,
    });
    await tester.pumpWidget(MaterialApp(
      home: Scaffold(
        body: SingleChildScrollView(
          child: SizedBox(
            width: 320,
            child: Inspection(state: state, onRebuild: () => rebuilt = true),
          ),
        ),
      ),
    ));
    expect(find.text('Health · Critical'), findsOneWidget);
    for (final text in [
      '500 K · Normal', '72%', '88%', '30%', '20%', '10%',
    ]) {
      expect(find.text(text), findsOneWidget, reason: text);
    }
    expect(find.text('5'), findsOneWidget);
    await tester.ensureVisible(find.text('Rebuild engine…'));
    await tester.pumpAndSettle();
    await tester.tap(find.text('Rebuild engine…'));
    expect(rebuilt, isTrue);

    final hot = EngineControlsState.fromMap({
      ..._twoStrokeSnapshot(),
      'headTempK': 548.0,
      'heatDamage': .7,
    });
    expect(hot.healthSummary, 'Critical');
    expect(hot.healthWarning, 'Head 548 K · overheat, seizure risk');
  });

  testWidgets('Engine tab remains scrollable and operable at 320x568 and 1.8x text', (
    tester,
  ) async {
    final host = await _mount(
      tester,
      size: const Size(320, 568),
      textScale: 1.8,
      compact: true,
    );
    final hostView = find.text('Build');
    expect(hostView.hitTestable(), findsOneWidget);
    await tester.tap(hostView);
    await tester.pumpAndSettle();
    for (final id in ['bore', 'stroke', 'rod', 'compression', 'exhaust', 'transfer', 'reed']) {
      expect(find.byKey(Key('config-$id')), findsOneWidget, reason: id);
    }
    final apply = find.byKey(const Key('config-apply'));
    await tester.ensureVisible(apply);
    await tester.pumpAndSettle();
    expect(apply.hitTestable(), findsOneWidget);
    await _tap(tester, find.widgetWithText(TextButton, 'Race'));
    expect(tester.widget<FilledButton>(apply).onPressed, isNotNull);
    await _tap(tester, apply);
    expect(host.calls.last.method, 'setConfig');
    expect(host.calls.last.arguments['bore'], 58.0);
    final rebuild = find.text('Rebuild engine…');
    await tester.ensureVisible(rebuild);
    await tester.pumpAndSettle();
    expect(rebuild.hitTestable(), findsOneWidget);
    expect(tester.takeException(), isNull);
    await tester.pumpWidget(const SizedBox.shrink());
  });
}
