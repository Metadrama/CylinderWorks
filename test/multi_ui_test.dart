import 'dart:convert';
import 'dart:typed_data';

import 'package:cylinderworks/main.dart';
import 'package:cylinderworks/ui/engine_controls.dart';
import 'package:cylinderworks/ui/engine_state.dart';
import 'package:cylinderworks/native/engine_renderer_view.dart';
import 'package:cylinderworks/ui/workshop.dart'
    show EngineTuneValues, WorkshopPanel, workshopBuildName;
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';

class _Host {
  _Host({
    int cylinders = 2,
    double angle = 78,
    bool paused = false,
    int camera = 0,
    int mask = 0x3f,
    bool assembled = false,
    bool stockConfig = true,
  }) {
    _configCount = cylinders.clamp(configCylindersMin, configCylindersMax);
    snapshot.addAll({
      'engineId': 1,
      'engineAvailable': 3,
      'focusCylinder': 0,
      'cycleDeg': 360,
      'rpm': 1200.0,
      'actualRpm': 1150.0,
      'meanRpm': 1180.0,
      'state': 2,
      'angleDeg': angle,
      'paused': paused,
      'audioEnabled': true,
      'audioAvailable': true,
      'mechanicalIdle': true,
      'idleScrew': .5,
      'assembled': assembled,
      'throttleEpoch': 3,
      'throttleOpening': .1,
      'throttleDemand': .1,
      'visibleMask': mask,
      'timeScale': 1.0,
      'busVolts': 12.4,
      'currentAmps': 2.1,
      'peakBar': 21.0,
      'fault': 0,
      'fires': 10,
      'misses': 0,
      'reason': 0,
      'cameraPreset': camera,
      'quality': 0,
      'boreMm': 54.0,
      'strokeMm': 54.5,
      'rodMm': 105.0,
      'compression': 11.853656254212979,
      'trappedCompression': 7.610739046096411,
      'minIdle': 1000.0,
      'maxIdle': 3000.0,
      'reedMm': .1,
      'reedFlow': 0.0,
      'transferFlow': 0.0,
      'intakeFlow': 0.0,
      'exhaustFlow': 0.0,
      'transferAreaMm2': 0.0,
      'exhaustAreaMm2': 0.0,
      'exhaustTiming': 95.0,
      'transferTiming': 118.0,
      'reedLiftMax': 4.0,
      'configCustom': !stockConfig,
      'configStock': stockConfig && _configCount == 1,
      'configBore': 54.0,
      'configStroke': 54.5,
      'configRod': 105.0,
      'configCompression': 11.853656254212979,
      'configExhaustTiming': 95.0,
      'configTransferTiming': 118.0,
      'configReedLift': 4.0,
      'headTempK': 293.15,
      'pullStatus': 0,
      'pullBrakeNm': 2.0,
      'pullElapsed': 0.0,
      'partAnchors': [
        0.18, 0.28, 0.38, 0.28, 0.58, 0.28, 0.78, 0.28,
        0.18, 0.68, 0.38, 0.68, 0.58, 0.68,
      ],
      'partAnchorMask': 0x7f,
      'pressureTrace': Float64List.fromList(List.generate(73, (i) => 1.0)),
      'caseTrace': Float64List.fromList(List.generate(73, (i) => 1.0)),
    });
    _sync();
  }

  final Map<String, Object?> snapshot = {};
  final List<MethodCall> calls = [];
  List<MethodCall> get sent => calls
      .where((c) =>
          c.method.startsWith('set') || c.method == 'rebuild' || c.method == 'resetCold')
      .toList();
  void clearSent() => calls.removeWhere((c) => !c.method.startsWith('get'));

  int _configCount = 1;
  final List<double> _slotWear = [0, 0, 0, 0, 0];
  final List<double> _slotFouling = [0, 0, 0, 0, 0];
  final List<double> _slotKnock = [0, 0, 0, 0, 0];
  final List<double> _slotOverRev = [0, 0, 0, 0, 0];
  final List<double> _slotHeat = [0, 0, 0, 0, 0];
  final List<int> _slotKnocks = [0, 0, 0, 0, 0];

  void armSlot(int i,
      {double? wear,
      double? fouling,
      double? knock,
      double? overRev,
      double? heat,
      int? knocks}) {
    if (wear != null) _slotWear[i] = wear;
    if (fouling != null) _slotFouling[i] = fouling;
    if (knock != null) _slotKnock[i] = knock;
    if (overRev != null) _slotOverRev[i] = overRev;
    if (heat != null) _slotHeat[i] = heat;
    if (knocks != null) _slotKnocks[i] = knocks;
    _sync();
  }

  void _sync() {
    final engineId = (snapshot['engineId'] as num?)?.toInt() ?? 1;
    final shaft = (snapshot['angleDeg'] as num?)?.toDouble() ?? 0;
    if (engineId != 1) {
      for (final key in snapshot.keys.where((k) => k.startsWith('cylinder')).toList()) {
        snapshot.remove(key);
      }
      snapshot['cylinders'] = 1;
      snapshot['focusCylinder'] = 0;
      snapshot['cycleDeg'] = 720;
      snapshot['configCylinders'] = _configCount;
      return;
    }
    final n = _configCount;
    final focus =
        ((snapshot['focusCylinder'] as num?)?.toInt() ?? 0).clamp(0, n - 1);
    snapshot['cylinders'] = n;
    snapshot['configCylinders'] = n;
    snapshot['focusCylinder'] = focus;
    snapshot['cycleDeg'] = 360;
    final angles = [
      for (var i = 0; i < n; i++) ((shaft + i * 360.0 / n) % 360.0 + 360.0) % 360.0,
    ];
    snapshot['cylinderAngles'] = angles;
    snapshot['focusedAngleDeg'] = angles[focus];
    snapshot['pressureBar'] = 10.0 + focus;
    snapshot['cylinderPressureBar'] = [for (var i = 0; i < n; i++) 10.0 + i];
    snapshot['caseBar'] = .9 + focus * .1;
    snapshot['cylinderCaseBar'] = [for (var i = 0; i < n; i++) .9 + i * .1];
    snapshot['temperatureK'] = 600.0 + focus * 10;
    snapshot['cylinderTemperatureK'] = [for (var i = 0; i < n; i++) 600.0 + i * 10];
    snapshot['volumeCc'] = 64.0 + focus;
    snapshot['cylinderVolumeCc'] = [for (var i = 0; i < n; i++) 64.0 + i];
    snapshot['caseCc'] = 389.0 + focus;
    snapshot['cylinderCaseCc'] = [for (var i = 0; i < n; i++) 389.0 + i];
    snapshot['reedMm'] = .1;
    snapshot['cylinderReedMm'] = [for (var i = 0; i < n; i++) .1 + i * .01];
    snapshot['reedFlow'] = 0.0;
    snapshot['cylinderReedFlow'] = [for (var i = 0; i < n; i++) 0.0];
    snapshot['transferFlow'] = 0.0;
    snapshot['cylinderTransferFlow'] = [for (var i = 0; i < n; i++) 0.0];
    snapshot['exhaustFlow'] = 0.0;
    snapshot['cylinderExhaustFlow'] = [for (var i = 0; i < n; i++) 0.0];
    snapshot['cylinderSpark'] = [for (var i = 0; i < n; i++) 0.0];
    snapshot['cylinderBurn'] = [for (var i = 0; i < n; i++) 0.0];
    snapshot['wear'] = _slotWear[focus];
    snapshot['cylinderWear'] = [for (var i = 0; i < n; i++) _slotWear[i]];
    snapshot['fouling'] = _slotFouling[focus];
    snapshot['cylinderFouling'] = [for (var i = 0; i < n; i++) _slotFouling[i]];
    snapshot['knockDamage'] = _slotKnock[focus];
    snapshot['cylinderKnockDamage'] = [for (var i = 0; i < n; i++) _slotKnock[i]];
    snapshot['overRevDamage'] = _slotOverRev[focus];
    snapshot['cylinderOverRevDamage'] = [for (var i = 0; i < n; i++) _slotOverRev[i]];
    snapshot['heatDamage'] = _slotHeat[focus];
    snapshot['cylinderHeatDamage'] = [for (var i = 0; i < n; i++) _slotHeat[i]];
    snapshot['knocks'] = _slotKnocks[focus];
    snapshot['cylinderKnocks'] = [for (var i = 0; i < n; i++) _slotKnocks[i]];
    snapshot['pressureTrace'] = Float64List.fromList(List.generate(73, (i) => 1.0));
    snapshot['caseTrace'] = Float64List.fromList(List.generate(73, (i) => 1.0));
  }

  EngineConfigValues _configFromSnapshot() => EngineConfigValues(
        bore: (snapshot['configBore'] as num).toDouble(),
        stroke: (snapshot['configStroke'] as num).toDouble(),
        rod: (snapshot['configRod'] as num).toDouble(),
        compression: (snapshot['configCompression'] as num).toDouble(),
        exhaustTiming: (snapshot['configExhaustTiming'] as num).toDouble(),
        transferTiming: (snapshot['configTransferTiming'] as num).toDouble(),
        reedLift: (snapshot['configReedLift'] as num).toDouble(),
        cylinders: _configCount,
      ).clamped();

  Future<Object?> respond(MethodCall call) async {
    calls.add(call);
    final args = call.arguments;
    switch (call.method) {
      case 'getWorkshop':
        return '';
      case 'saveWorkshop':
        return true;
      case 'setFocusCylinder':
        final n = (snapshot['engineId'] as int?) == 1 ? _configCount : 1;
        snapshot['focusCylinder'] = (args['slot'] as int).clamp(0, n - 1);
        _sync();
      case 'setCameraPreset':
        snapshot['cameraPreset'] = args['preset'] as int;
      case 'setPaused':
        snapshot['paused'] = args['paused'] as bool;
      case 'setAssembled':
        snapshot['assembled'] = args['assembled'] as bool;
      case 'setPartVisible':
        final bit = 1 << (args['part'] as int);
        final mask = snapshot['visibleMask'] as int;
        snapshot['visibleMask'] =
            args['visible'] == true ? mask | bit : mask & ~bit;
      case 'setCylinderAngleDegrees':
        final n = _configCount;
        final slot = (args['slot'] as int).clamp(0, n - 1);
        final deg = (args['degrees'] as num).toDouble();
        var shaft = (deg - slot * 360.0 / n) % 360.0;
        if (shaft < 0) shaft += 360.0;
        snapshot['angleDeg'] = shaft;
        snapshot['focusCylinder'] = slot;
        snapshot['paused'] = true;
        _sync();
      case 'setConfig':
        final map = Map<String, Object?>.from(args as Map);
        for (final key in [
          'bore', 'stroke', 'rod', 'compression',
          'exhaustTiming', 'transferTiming', 'reedLift',
        ]) {
          snapshot['config${key[0].toUpperCase()}${key.substring(1)}'] = map[key];
        }
        _configCount =
            ((map['cylinders'] as num?)?.toInt() ?? 1).clamp(configCylindersMin, configCylindersMax);
        final cfg = _configFromSnapshot();
        snapshot['configStock'] = cfg.isStock;
        snapshot['configCustom'] = snapshot['engineId'] == 1 && !cfg.isStock;
        if (snapshot['engineId'] == 1) {
          snapshot['boreMm'] = cfg.bore;
          snapshot['strokeMm'] = cfg.stroke;
          snapshot['rodMm'] = cfg.rod;
          snapshot['compression'] = cfg.compression;
          snapshot['exhaustTiming'] = cfg.exhaustTiming;
          snapshot['transferTiming'] = cfg.transferTiming;
          snapshot['reedLiftMax'] = cfg.reedLift;
          snapshot['trappedCompression'] = cfg.trappedCompression;
          _sync();
        }
      case 'setTune':
        snapshot.addAll(Map<String, Object?>.from(args as Map));
      case 'setPull':
        snapshot['pullStatus'] = args['active'] == true ? 1 : 4;
        snapshot['pullBrakeNm'] = args['nm'];
      case 'setEngine':
        final id = args['engineId'] as int;
        snapshot['engineId'] = id;
        snapshot['paused'] = false;
        snapshot['reason'] = 0;
        if (id == 0) {
          snapshot.addAll({
            'cycleDeg': 720,
            'rpm': 0.0,
            'actualRpm': 0.0,
            'meanRpm': 0.0,
            'state': 0,
            'angleDeg': 0.0,
            'boreMm': 60.0,
            'strokeMm': 80.0,
            'rodMm': 120.4,
            'compression': 8.5,
            'trappedCompression': 8.5,
            'pressureBar': 1.0,
            'pressureTrace': Float64List.fromList(List.generate(145, (i) => 1.0)),
            'caseTrace': Float64List(0),
            'assembled': false,
            'cameraPreset': 0,
          });
        } else {
          final cfg = _configFromSnapshot();
          snapshot.addAll({
            'rpm': 1200.0,
            'actualRpm': 1150.0,
            'meanRpm': 1180.0,
            'state': 2,
            'angleDeg': 78.0,
            'boreMm': cfg.bore,
            'strokeMm': cfg.stroke,
            'rodMm': cfg.rod,
            'compression': cfg.compression,
            'trappedCompression': cfg.trappedCompression,
            'exhaustTiming': cfg.exhaustTiming,
            'transferTiming': cfg.transferTiming,
            'reedLiftMax': cfg.reedLift,
            'assembled': false,
          });
        }
        _sync();
      case 'rebuild':
        for (var i = 0; i < 5; i++) {
          _slotWear[i] = 0;
          _slotFouling[i] = 0;
          _slotKnock[i] = 0;
          _slotOverRev[i] = 0;
          _slotHeat[i] = 0;
          _slotKnocks[i] = 0;
        }
        snapshot.addAll({
          'headTempK': 300.0,
          'state': 0,
          'rpm': 0.0,
          'actualRpm': 0.0,
          'reason': 0,
        });
        _sync();
      case 'setHealth':
        snapshot.addAll({
          'wear': args['wear'],
          'fouling': args['fouling'],
          'knocks': args['knocks'],
          'knockDamage': args['knockDamage'],
          'overRevDamage': args['overRevDamage'],
          'heatDamage': args['heatDamage'],
        });
      case 'setRpm':
        final rpm = (args['rpm'] as num).toDouble();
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
  _Host? host,
  Size size = const Size(360, 640),
  double textScale = 1.0,
  bool compact = false,
  ValueNotifier<int?>? selectedPart,
  ValueNotifier<bool>? partLabels,
}) async {
  tester.platformDispatcher.textScaleFactorTestValue = textScale;
  addTearDown(tester.platformDispatcher.clearTextScaleFactorTestValue);
  final engine = host ?? _Host();
  const channel = MethodChannel('engine/controls');
  final messenger = tester.binding.defaultBinaryMessenger;
  messenger.setMockMethodCallHandler(channel, engine.respond);
  addTearDown(() => messenger.setMockMethodCallHandler(channel, null));
  await tester.pumpWidget(MaterialApp(
    theme: ThemeData.dark(),
    home: Scaffold(
      body: SizedBox(
        width: size.width,
        height: size.height,
        child: EngineControlsPanel(
          compact: compact,
          selectedPart: selectedPart,
          partLabels: partLabels,
        ),
      ),
    ),
  ));
  await tester.pumpAndSettle();
  return engine;
}

Future<void> _tap(WidgetTester tester, Finder finder) async {
  await tester.ensureVisible(finder);
  await tester.pumpAndSettle();
  await tester.tap(finder);
  await tester.pump(const Duration(milliseconds: 20));
  await tester.pumpAndSettle();
}

void main() {
  group('multi-cylinder state parsing', () {
    Map<String, Object?> base() => {
          'engineId': 1,
          'angleDeg': 78.0,
          'pressureBar': 4.2,
          'temperatureK': 640.0,
          'volumeCc': 64.0,
          'wear': .11,
          'knocks': 3,
        };

    test('missing count and focus default to a single cylinder', () {
      final legacy = EngineControlsState.fromMap(base());
      expect(legacy.cylinders, 1);
      expect(legacy.configCylinders, 1);
      expect(legacy.focusCylinder, 0);
      expect(legacy.cylinderReadings, hasLength(1));
      expect(legacy.cylinderReadings.single.angleDeg, 78);
      expect(legacy.totalDisplacementCc, legacy.displacementCc);
      expect(legacy.focusedReading, isNotNull);
      expect(legacy.focusedAngleDeg, 78);
      expect(legacy.partAnchors, isEmpty);
      expect(legacy.partAnchorMask, 0);
      expect(legacy.partHasAnchor(0), isFalse);
    });

    test('counts and focus clamp, columns fall back to even spacing', () {
      final low = EngineControlsState.fromMap({
        ...base(),
        'engineId': 1,
        'cylinders': 0,
        'configCylinders': -4,
        'focusCylinder': -9,
      });
      expect(low.cylinders, 1);
      expect(low.configCylinders, 1);
      expect(low.focusCylinder, 0);

      final high = EngineControlsState.fromMap({
        ...base(),
        'engineId': 1,
        'cylinders': 9,
        'configCylinders': 12,
        'focusCylinder': 99,
        'cylinderAngles': [78.0, 150.0],
      });
      expect(high.cylinders, 5);
      expect(high.configCylinders, 5);
      expect(high.focusCylinder, 4);
      // A short/missing column falls back to even spacing, not partial data.
      expect(high.cylinderReadings, hasLength(5));
      expect(high.cylinderReadings[0].angleDeg, 78);
      expect(high.cylinderReadings[1].angleDeg, closeTo(150, 1e-9));
      expect(high.cylinderReadings[2].angleDeg, closeTo(222, 1e-9));
      expect(high.cylinderReadings[4].angleDeg, closeTo(6, 1e-9));
      expect(high.cylinderReadings[1].pressureBar, 0);
      expect(high.cylinderReadings[0].pressureBar, 4.2);
      expect(high.cylinderReadings[0].wear, .11);
      expect(high.cylinderReadings[0].knocks, 3);
      expect(high.focusedAngleDeg, closeTo(6, 1e-9));
      expect(high.focusedReading!.angleDeg, closeTo(6, 1e-9));
      expect(high.totalDisplacementCc, closeTo(high.displacementCc * 5, 1e-9));
    });

    test('per-cylinder columns parse and focus selects its reading', () {
      final state = EngineControlsState.fromMap({
        ...base(),
        'engineId': 1,
        'cylinders': 3,
        'focusCylinder': 2,
        'focusedAngleDeg': 318.0,
        'cylinderAngles': [78.0, 198.0, 318.0],
        'cylinderPressureBar': [10.0, 20.0, 30.0],
        'cylinderCaseBar': [1.0, 2.0, 3.0],
        'cylinderTemperatureK': [500.0, 600.0, 700.0],
        'cylinderVolumeCc': [11.0, 22.0, 33.0],
        'cylinderCaseCc': [101.0, 202.0, 303.0],
        'cylinderReedMm': [.1, .2, .3],
        'cylinderReedFlow': [.01, .02, .03],
        'cylinderTransferFlow': [.04, .05, .06],
        'cylinderExhaustFlow': [.07, .08, .09],
        'cylinderSpark': [0.0, 1.0, 0.0],
        'cylinderBurn': [.1, .5, .9],
        'cylinderWear': [.05, .25, .55],
        'cylinderFouling': [.01, .02, .03],
        'cylinderKnockDamage': [.02, .04, .06],
        'cylinderOverRevDamage': [.03, .06, .09],
        'cylinderHeatDamage': [.04, .08, .12],
        'cylinderKnocks': [1, 2, 3],
        'wear': .55,
      });
      expect(state.cylinderReadings, hasLength(3));
      final last = state.cylinderReadings[2];
      expect(last.angleDeg, 318);
      expect(last.pressureBar, 30);
      expect(last.caseBar, 3);
      expect(last.temperatureK, 700);
      expect(last.volumeCc, 33);
      expect(last.caseCc, 303);
      expect(last.reedMm, .3);
      expect(last.reedFlow, .06 - .03);
      expect(last.wear, .55);
      expect(last.fouling, .03);
      expect(last.knockDamage, .06);
      expect(last.overRevDamage, .09);
      expect(last.heatDamage, .12);
      expect(last.knocks, 3);
      expect(last.worstDamage, .55);
      expect(state.focusedReading, same(last));
      expect(state.focusedAngle, 318);
      expect(state.focusedReading!.pressureBar, 30);
      expect(state.cylinderReadings[0].pressureBar, 10);
      expect(state.cylinderReadings[1].temperatureK, 600);

      final four = EngineControlsState.fromMap({
        ...base(),
        'engineId': 0,
        'cylinders': 5,
        'configCylinders': 4,
        'focusCylinder': 3,
        'angleDeg': 360.0,
        'cylinderPressureBar': [99.0],
      });
      expect(four.cylinders, 1);
      expect(four.configCylinders, 4);
      expect(four.focusCylinder, 0);
      expect(four.cylinderReadings, hasLength(1));
      expect(four.cylinderReadings.single.pressureBar, 4.2);
      expect(four.focusedAngle, 360);
      expect(four.totalDisplacementCc, four.displacementCc);
    });

    test('part anchors require exactly 14 finite normalized pairs', () {
      final valid = EngineControlsState.fromMap({
        ...base(),
        'partAnchors': [for (var i = 0; i < 14; i++) i / 20.0],
        'partAnchorMask': 0x29,
      });
      expect(valid.partAnchors, hasLength(7));
      expect(valid.partAnchors[3], const Offset(.3, .35));
      expect(valid.partAnchorMask, 0x29);
      expect(valid.partHasAnchor(0), isTrue);
      expect(valid.partHasAnchor(1), isFalse);
      expect(valid.partHasAnchor(4), isFalse);
      expect(valid.partHasAnchor(3), isTrue);
      expect(valid.partAnchor(3), const Offset(.3, .35));
      expect(valid.partAnchor(1), isNull);
      expect(valid.partAnchor(-1), isNull);
      expect(valid.partAnchor(7), isNull);

      for (final bad in [
        [for (var i = 0; i < 12; i++) .1],
        [for (var i = 0; i < 16; i++) .1],
        [for (var i = 0; i < 14; i++) i == 5 ? double.nan : .1],
        [for (var i = 0; i < 14; i++) i == 8 ? 'x' : .1],
        null,
        'anchors',
      ]) {
        final s = EngineControlsState.fromMap({
          ...base(),
          'partAnchors': bad,
          'partAnchorMask': 0x7f,
        });
        expect(s.partAnchors, isEmpty, reason: '$bad');
        expect(s.partAnchorMask, 0, reason: '$bad');
        expect(s.partHasAnchor(0), isFalse);
      }
    });
  });

  group('Explore guidance, focus and modes', () {
    testWidgets('stepping pauses first, previews real port timing and locks during pulls', (
      tester,
    ) async {
      final host = await _mount(tester);
      await _tap(tester, find.text('Explore'));
      expect(find.textContaining('Closed shell.'), findsOneWidget);
      host.clearSent();
      expect(find.text('2T ×2'), findsOneWidget);
      expect(find.text('Power stroke'), findsOneWidget);
      expect(find.text('Next · Exhaust opens at 95°'), findsOneWidget);
      expect(find.text('Step to exhaust opening →'), findsOneWidget);
      expect(find.textContaining('Showing all 2 cylinders on one crankshaft'), findsOneWidget);

      await _tap(tester, find.byKey(const Key('step-next')));
      expect(host.sent.map((c) => c.method).toList(),
          ['setPaused', 'setCylinderAngleDegrees']);
      expect(host.sent[0].arguments, {'paused': true});
      expect(host.sent[1].arguments, {'slot': 0, 'degrees': 95.0});
      expect(find.text('Paused · geometry preview'), findsOneWidget);
      expect(find.text('Exhaust blowdown'), findsOneWidget);
      expect(find.text('Next · Transfer opens at 118°'), findsOneWidget);
      expect(find.textContaining('Paused pose is geometry only'), findsOneWidget);
      expect(host.snapshot['paused'], isTrue);
      expect(host.snapshot['focusCylinder'], 0);
      expect(host.snapshot['cylinders'], 2);

      // A second step only previews; it does not re-send pause or tune.
      await _tap(tester, find.byKey(const Key('step-next')));
      expect(host.sent.map((c) => c.method).toList(),
          ['setPaused', 'setCylinderAngleDegrees', 'setCylinderAngleDegrees']);
      expect(host.sent.last.arguments, {'slot': 0, 'degrees': 118.0});
      expect(find.text('Transfer / scavenging'), findsOneWidget);

      await _tap(tester, find.text('Resume'));
      expect(host.sent.last.method, 'setPaused');
      expect(host.sent.last.arguments, {'paused': false});
      expect(find.textContaining('Resume restores the real state'), findsNothing);
      expect(host.sent.where((c) =>
          c.method == 'setConfig' || c.method == 'setRpm' ||
          c.method == 'setTune' || c.method == 'setFocusCylinder'), isEmpty);

      host.snapshot['pullStatus'] = 1;
      await tester.pump(const Duration(milliseconds: 150));
      await tester.pumpAndSettle();
      final step = tester.widget<FilledButton>(find.byKey(const Key('step-next')));
      expect(step.onPressed, isNull);
      expect(find.text('Stepping is locked during a dyno pull.'), findsOneWidget);
      final before = host.sent.length;
      await tester.tap(find.byKey(const Key('step-next')), warnIfMissed: false);
      await tester.pumpAndSettle();
      expect(host.sent.length, before);
      await tester.pumpWidget(const SizedBox.shrink());
    });

    testWidgets('focus chips change inspection only and frame camera outside All', (
      tester,
    ) async {
      final host = _Host(cylinders: 3, angle: 78, camera: 0);
      await _mount(tester, host: host);
      await _tap(tester, find.text('Explore'));
      host.clearSent();
      for (final key in ['focus-all', 'focus-c1', 'focus-c2', 'focus-c3']) {
        expect(find.byKey(Key(key)), findsOneWidget, reason: key);
      }
      expect(find.byKey(const Key('focus-c4')), findsNothing);
      expect(find.textContaining('Showing all 3 cylinders on one crankshaft'), findsOneWidget);
      expect(find.textContaining('Choose C1–C3 to change focus'), findsOneWidget);

      await _tap(tester, find.byKey(const Key('focus-c2')));
      expect(host.sent.map((c) => c.method).toList(),
          ['setFocusCylinder', 'setCameraPreset']);
      expect(host.sent[0].arguments, {'slot': 1});
      expect(host.sent[1].arguments, {'preset': 1});
      expect(host.snapshot['focusCylinder'], 1);
      expect(find.textContaining('C2 at 198° local · 78° shaft'), findsOneWidget);
      expect(find.textContaining('Focus changes inspection, trace and camera only'), findsOneWidget);
      expect(find.text('Transfer / scavenging'), findsOneWidget);
      expect(find.textContaining('2T ×3'), findsOneWidget);

      host.clearSent();
      await _tap(tester, find.byKey(const Key('focus-c3')));
      expect(host.sent.map((c) => c.method).toList(), ['setFocusCylinder']);
      expect(host.sent.single.arguments, {'slot': 2});
      expect(find.textContaining('C3 at 318° local'), findsOneWidget);
      expect(find.text('Compression'), findsOneWidget);

      host.clearSent();
      await _tap(tester, find.byKey(const Key('focus-all')));
      expect(host.sent.map((c) => c.method).toList(),
          ['setFocusCylinder', 'setCameraPreset']);
      expect(host.sent[0].arguments, {'slot': 0});
      expect(host.sent[1].arguments, {'preset': 0});
      expect(find.textContaining('Showing all 3 cylinders on one crankshaft'), findsOneWidget);
      expect(host.sent.where((c) =>
          c.method == 'setConfig' || c.method == 'setPaused' ||
          c.method == 'setRpm' || c.method == 'setTune'), isEmpty);
      await tester.pumpWidget(const SizedBox.shrink());
    });

    testWidgets('a single cylinder shows no focus controls', (tester) async {
      await _mount(tester, host: _Host(cylinders: 1));
      await _tap(tester, find.text('Explore'));
      expect(find.byKey(const Key('focus-all')), findsNothing);
      expect(find.byKey(const Key('focus-c1')), findsNothing);
      expect(find.textContaining('Showing all'), findsNothing);
      await tester.pumpWidget(const SizedBox.shrink());
    });

    testWidgets('modes set physical masks, shell and camera with honest notes', (
      tester,
    ) async {
      final host = _Host(cylinders: 2, camera: 0);
      host.snapshot['visibleMask'] = 0x3f;
      host.snapshot['assembled'] = false;
      await _mount(tester, host: host);
      await _tap(tester, find.text('Explore'));
      expect(find.byKey(const Key('mode-outside')), findsOneWidget);

      await _tap(tester, find.byKey(const Key('mode-outside')));
      expect(host.sent.map((c) => c.method).toList(), ['setAssembled']);
      expect(host.sent.last.arguments, {'assembled': true});
      expect(find.textContaining('Closed shell.'), findsOneWidget);

      host.clearSent();
      await _tap(tester, find.byKey(const Key('mode-cutaway')));
      expect(host.sent.map((c) => c.method).toList(), ['setAssembled']);
      expect(host.sent.last.arguments, {'assembled': false});
      expect(find.textContaining('Sectioned castings expose the gas path'), findsOneWidget);

      host.clearSent();
      await _tap(tester, find.byKey(const Key('mode-motion')));
      expect(host.sent.map((c) => c.method).toSet(), {'setPartVisible'});
      expect(host.snapshot['visibleMask'], 0x07);
      for (final c in host.sent.where((c) => c.method == 'setPartVisible')) {
        expect(c.arguments, {'part': c.arguments['part'], 'visible': false});
      }
      expect(find.textContaining('Only the crank, connecting rod and piston'), findsOneWidget);

      host.clearSent();
      await _tap(tester, find.byKey(const Key('mode-flow')));
      expect(host.sent.where((c) => c.method == 'setCameraPreset'), isEmpty);
      expect(host.snapshot['cameraPreset'], 0);
      expect(host.snapshot['visibleMask'], 0x7f);
      expect(find.textContaining('crankcase blue'), findsOneWidget);
      expect(find.textContaining('not CFD'), findsOneWidget);

      host.clearSent();
      await _tap(tester, find.byKey(const Key('mode-combustion')));
      expect(host.sent.where((c) => c.method == 'setCameraPreset'), isEmpty);
      expect(host.snapshot['cameraPreset'], 0);
      expect(host.snapshot['visibleMask'], 0x7f);
      expect(find.textContaining('chamber is framed'), findsOneWidget);

      host.clearSent();
      await _tap(tester, find.byKey(const Key('mode-parts')));
      expect(host.sent.map((c) => c.method).toSet(), {'setPartVisible'});
      expect(host.snapshot['cameraPreset'], 0);
      expect(host.snapshot['visibleMask'], 0x3f);
      expect(find.textContaining('Solid part groups only'), findsOneWidget);

      host.clearSent();
      await _tap(tester, find.byKey(const Key('mode-heat')));
      expect(host.sent.where((c) => c.method == 'setCameraPreset'), isEmpty);
      expect(host.snapshot['cameraPreset'], 0);
      expect(find.textContaining('Head 293 K'), findsOneWidget);
      expect(find.textContaining('no local thermal texture'), findsOneWidget);

      host.clearSent();
      await _tap(tester, find.byKey(const Key('mode-wear')));
      expect(host.sent, isEmpty);
      expect(find.textContaining('C1 condition Healthy'), findsOneWidget);
      expect(find.textContaining('no local damage texture'), findsOneWidget);
      expect(host.sent.where((c) =>
          c.method == 'setConfig' || c.method == 'setPaused' ||
          c.method == 'setRpm' || c.method == 'setFocusCylinder'), isEmpty);
      await tester.pumpWidget(const SizedBox.shrink());
    });

    testWidgets('four-stroke hides Outside and uses its own flow camera', (tester) async {
      final host = _Host(cylinders: 3, stockConfig: false);
      host.snapshot['configCustom'] = true;
      await _mount(tester, host: host);
      await _tap(tester, find.text('Build'));
      await _tap(tester, find.text('Four-stroke'));
      expect(find.text('Four-stroke geometry'), findsOneWidget);
      expect(
        find.text('The four-stroke is a single-cylinder reference assembly. '
            'Parameter configuration and cylinder count apply to the two-stroke.'),
        findsOneWidget,
      );
      expect(
        find.text('Staged two-stroke configuration: 54 × 54.5 mm, 11.85:1, 3 cylinders.'),
        findsOneWidget,
      );
      expect(host.sent.map((c) => c.method), contains('setEngine'));
      expect(host.sent.firstWhere((c) => c.method == 'setEngine').arguments,
          {'engineId': 0});
      await _tap(tester, find.text('Configure two-stroke'));
      expect(host.sent.where((c) => c.method == 'setEngine').last.arguments,
          {'engineId': 1});

      await _tap(tester, find.text('Four-stroke'));
      host.clearSent();
      await _tap(tester, find.text('Explore'));
      expect(find.byKey(const Key('mode-outside')), findsNothing);
      expect(host.snapshot['engineId'], 0);
      await _tap(tester, find.byKey(const Key('mode-flow')));
      expect(host.sent.last.method, 'setCameraPreset');
      expect(host.sent.last.arguments, {'preset': 1});
      expect(find.text('4T'), findsOneWidget);
      await tester.pumpWidget(const SizedBox.shrink());
    });
  });

  group('Part isolation and labels', () {
    testWidgets('isolating a part restores the saved view and follows shared notifiers', (
      tester,
    ) async {
      final selected = ValueNotifier<int?>(null);
      final labels = ValueNotifier<bool>(false);
      addTearDown(selected.dispose);
      addTearDown(labels.dispose);
      final host = await _mount(tester, selectedPart: selected, partLabels: labels);
      expect(labels.value, isFalse);

      await _tap(tester, find.text('Explore'));
      expect(labels.value, isTrue);
      expect(find.textContaining('Closed shell.'), findsOneWidget);
      host.clearSent();
      await _tap(tester, find.byKey(const Key('part-2')));
      expect(selected.value, 2);
      expect(host.snapshot['visibleMask'], 0x04);
      expect(host.sent.map((c) => c.method).toSet(),
          {'setAssembled', 'setPartVisible', 'setCameraPreset'});
      expect(host.sent.last.arguments, {'preset': 1});
      expect(find.text('Selected part · Piston'), findsOneWidget);
      expect(find.textContaining('Sliding plug that seals the bore'), findsOneWidget);

      host.clearSent();
      await _tap(tester, find.byKey(const Key('part-show-all')));
      expect(selected.value, isNull);
      expect(host.snapshot['visibleMask'], 0x3f);
      expect(find.text('Selected part · Piston'), findsNothing);
      expect(host.sent.last.arguments, {'preset': 0});
      expect(host.sent.where((c) => c.method == 'setPartVisible'), hasLength(5));

      // External overlay selections drive isolation and keep the original view.
      host.clearSent();
      selected.value = 4;
      await tester.pumpAndSettle();
      expect(host.snapshot['visibleMask'], 0x10);
      expect(find.text('Selected part · Reed'), findsOneWidget);
      expect(host.sent.last.arguments, {'preset': 3});

      host.clearSent();
      selected.value = 5;
      await tester.pumpAndSettle();
      expect(host.snapshot['visibleMask'], 0x20);
      expect(find.text('Selected part · Ports'), findsOneWidget);
      expect(host.sent.map((c) => c.method).toSet(), {'setPartVisible', 'setCameraPreset'});
      expect(host.sent.last.arguments, {'preset': 4});

      host.clearSent();
      selected.value = null;
      await tester.pumpAndSettle();
      expect(host.snapshot['visibleMask'], 0x3f);
      expect(find.text('Selected part · Ports'), findsNothing);
      expect(host.sent.last.arguments, {'preset': 0});

      // Labels are only overlaid in Explore; returning restores the choice.
      labels.value = false;
      await tester.pumpAndSettle();
      await _tap(tester, find.byKey(const Key('part-labels-toggle')));
      expect(labels.value, isFalse);
      expect(find.text('Show part labels'), findsOneWidget);
      await _tap(tester, find.byKey(const Key('part-labels-toggle')));
      expect(labels.value, isTrue);
      expect(find.text('Hide part labels'), findsOneWidget);
      await _tap(tester, find.text('Build'));
      expect(labels.value, isFalse);
      await _tap(tester, find.text('Explore'));
      expect(labels.value, isTrue);
      await tester.pumpWidget(const SizedBox.shrink());
    });
  });

  group('Build multi-cylinder', () {
    testWidgets('cylinder count stages with geometry, derives totals and applies', (
      tester,
    ) async {
      final host = await _mount(tester, host: _Host(cylinders: 1));
      await _tap(tester, find.text('Build'));
      expect(find.text('Two-stroke configuration · Stock'), findsOneWidget);
      expect(tester.widget<FilledButton>(find.byKey(const Key('config-apply'))).onPressed,
          isNull);

      await _tap(tester, find.byKey(const Key('config-cylinders-2')));
      expect(host.sent, isEmpty);
      expect(find.text('Two-stroke configuration · Stock × 2'), findsOneWidget);
      expect(
        find.text('2 identical cylinders on one crankshaft · 124.82 × 2 = 249.63 cc · '
            'even firing every 180°'),
        findsOneWidget,
      );
      expect(tester.widget<Text>(find.byKey(const Key('draft-displacement'))).data,
          '249.63');
      expect(find.text('249.63 cc (2 × 124.82)'), findsOneWidget);
      expect(find.text('Changes  /  1'), findsOneWidget);
      expect(find.text('Draft · Stock × 2 · Apply stops engine'), findsOneWidget);
      expect(tester.widget<FilledButton>(find.byKey(const Key('config-apply'))).onPressed,
          isNotNull);

      await _tap(tester, find.widgetWithText(TextButton, 'Road'));
      expect(host.sent, isEmpty);
      const road = EngineConfigValues(
        bore: 56, stroke: 53, rod: 103, compression: 12.2,
        exhaustTiming: 97, transferTiming: 120, reedLift: 4,
      );
      expect(find.text('Two-stroke configuration · Custom × 2'), findsOneWidget);
      expect(find.text('249.63 cc (2 × 124.82)'), findsNothing);
      expect(
        find.text('${road.displacementCc.toStringAsFixed(2)} cc '
            '(${road.cylinders} × ${road.displacementCc.toStringAsFixed(2)})'),
        findsNothing,
      );
      expect(
        find.text('${(road.displacementCc * 2).toStringAsFixed(2)} cc '
            '(2 × ${road.displacementCc.toStringAsFixed(2)})'),
        findsOneWidget,
      );

      await _tap(tester, find.byKey(const Key('config-cylinders-5')));
      expect(host.sent, isEmpty);
      expect(find.textContaining('5 identical cylinders on one crankshaft'), findsOneWidget);
      expect(find.textContaining('even firing every 72°'), findsOneWidget);
      expect(
        find.text('${(road.displacementCc * 5).toStringAsFixed(2)} cc '
            '(5 × ${road.displacementCc.toStringAsFixed(2)})'),
        findsOneWidget,
      );
      expect(tester.widget<Text>(find.byKey(const Key('draft-displacement'))).data,
          (road.displacementCc * 5).toStringAsFixed(2));

      await _tap(tester, find.byKey(const Key('config-reset')));
      expect(find.text('Two-stroke configuration · Stock'), findsOneWidget);
      expect(find.text('Draft · Stock × 2 · Apply stops engine'), findsNothing);
      expect(tester.widget<FilledButton>(find.byKey(const Key('config-apply'))).onPressed,
          isNull);
      expect(host.sent, isEmpty);

      await _tap(tester, find.widgetWithText(TextButton, 'Road'));
      await _tap(tester, find.byKey(const Key('config-cylinders-5')));
      await _tap(tester, find.byKey(const Key('config-apply')));
      expect(host.sent.map((c) => c.method).toList(), ['setConfig']);
      expect(host.sent.single.arguments,
          road.copyWith(cylinders: 5).toMap());
      expect(host.snapshot['cylinders'], 5);
      expect(host.snapshot['configCylinders'], 5);
      expect(find.text('Two-stroke configuration · Custom × 5'), findsOneWidget);
      expect(find.text('Applied · Road × 5'), findsOneWidget);
      expect(tester.widget<FilledButton>(find.byKey(const Key('config-apply'))).onPressed,
          isNull);
      await tester.pumpWidget(const SizedBox.shrink());
    });

    testWidgets('a running pull locks Apply but not draft staging', (tester) async {
      final host = await _mount(tester, host: _Host(cylinders: 2));
      host.snapshot['pullStatus'] = 1;
      host.snapshot['pullElapsed'] = 1.5;
      await tester.pump(const Duration(milliseconds: 150));
      await tester.pumpAndSettle();
      await _tap(tester, find.text('Build'));
      await _tap(tester, find.byKey(const Key('config-cylinders-3')));
      expect(find.text('Pull active · Locked'), findsOneWidget);
      final apply = find.byKey(const Key('config-apply'));
      expect(tester.widget<FilledButton>(apply).onPressed, isNull);
      await tester.ensureVisible(apply);
      await tester.pumpAndSettle();
      await tester.tap(apply, warnIfMissed: false);
      await tester.pumpAndSettle();
      expect(host.sent.where((c) => c.method == 'setConfig'), isEmpty);
      expect(find.text('Two-stroke configuration · Stock × 3'), findsOneWidget);
      await tester.pumpWidget(const SizedBox.shrink());
    });
  });

  group('Test health for multiple cylinders', () {
    testWidgets('rows show each cylinder, focus switches read-only and rebuild copy names all', (
      tester,
    ) async {
      final host = _Host(cylinders: 3, angle: 78, camera: 1);
      host.armSlot(0, wear: .05, fouling: .01, knock: .02, overRev: .005, heat: 0, knocks: 1);
      host.armSlot(1, wear: .3, fouling: .01, knock: .02, overRev: .005, heat: 0, knocks: 2);
      host.armSlot(2, wear: .6, fouling: .01, knock: .02, overRev: .005, heat: 0, knocks: 3);
      await _mount(tester, host: host);
      await _tap(tester, find.text('Test'));
      await _tap(tester, find.byKey(const Key('test-health')));
      expect(find.text('Health · C1 · Healthy'), findsOneWidget);
      expect(find.textContaining('All cylinders'), findsOneWidget);
      for (final i in [0, 1, 2]) {
        expect(find.byKey(Key('health-cylinder-$i')), findsOneWidget);
      }
      expect(find.text('78° · 600 K · wear 5% · damage 5%'), findsOneWidget);
      expect(find.text('198° · 610 K · wear 30% · damage 30%'), findsOneWidget);
      expect(find.text('318° · 620 K · wear 60% · damage 60%'), findsOneWidget);
      expect(find.textContaining('Damage and wear are kept per cylinder slot'), findsOneWidget);

      host.clearSent();
      await _tap(tester, find.byKey(const Key('health-cylinder-1')));
      expect(host.sent.map((c) => c.method).toList(), ['setFocusCylinder']);
      expect(host.sent.single.arguments, {'slot': 1});
      expect(find.text('Health · C2 · Worn'), findsOneWidget);
      expect(host.sent.where((c) =>
          c.method == 'setConfig' || c.method == 'setPaused' ||
          c.method == 'setRpm' || c.method == 'setTune'), isEmpty);

      await _tap(tester, find.text('Go to Build to rebuild'));
      expect(
        find.textContaining('Condition · Worn · each cylinder keeps its own wear and damage'),
        findsOneWidget,
      );
      final rebuild = find.byKey(const Key('build-rebuild'));
      await tester.ensureVisible(rebuild);
      await tester.pumpAndSettle();
      await tester.tap(rebuild);
      await tester.pumpAndSettle();
      expect(find.text('Rebuild engine?'), findsOneWidget);
      expect(
        find.text('Clears wear, fouling and damage on the all 3 cylinders of the '
            'two-stroke engine. Removes the bench fault. Geometry and tune are kept.'),
        findsOneWidget,
      );
      await tester.tap(find.text('Cancel'));
      await tester.pumpAndSettle();
      expect(host.sent.where((c) => c.method == 'rebuild'), isEmpty);

      await tester.tap(rebuild);
      await tester.pumpAndSettle();
      await tester.tap(find.widgetWithText(FilledButton, 'Rebuild'));
      await tester.pump(const Duration(milliseconds: 20));
      await tester.pumpAndSettle();
      expect(host.sent.where((c) => c.method == 'rebuild'), hasLength(1));
      expect(host.snapshot['cylinderWear'], [0.0, 0.0, 0.0]);
      expect(find.textContaining('Condition · Healthy · each cylinder keeps its own wear'),
          findsOneWidget);
      await tester.pumpWidget(const SizedBox.shrink());
    });
  });

  group('Layout smoke', () {
    testWidgets('320 × 568 at 1.8× explores, builds and tests a five-cylinder engine', (
      tester,
    ) async {
      final host = _Host(cylinders: 5, angle: 78, camera: 0);
      await _mount(
        tester,
        host: host,
        size: const Size(320, 568),
        textScale: 1.8,
        compact: true,
      );
      expect(tester.takeException(), isNull);
      await _tap(tester, find.text('Explore'));
      expect(tester.takeException(), isNull);
      for (final key in ['focus-all', 'focus-c1', 'focus-c5', 'mode-wear']) {
        expect(find.byKey(Key(key)), findsOneWidget, reason: key);
      }
      await _tap(tester, find.byKey(const Key('focus-c4')));
      await _tap(tester, find.byKey(const Key('mode-wear')));
      expect(tester.takeException(), isNull);
      expect(find.text('Wear'), findsOneWidget);
      expect(find.byKey(const Key('part-labels-toggle')), findsOneWidget);

      await _tap(tester, find.text('Build'));
      expect(tester.takeException(), isNull);
      await _tap(tester, find.byKey(const Key('config-cylinders-4')));
      expect(tester.takeException(), isNull);
      expect(find.textContaining('4 identical cylinders on one crankshaft'), findsOneWidget);
      expect(find.byKey(const Key('config-apply')).hitTestable(), findsOneWidget);
      await _tap(tester, find.byKey(const Key('config-reset')));

      await _tap(tester, find.text('Test'));
      await _tap(tester, find.byKey(const Key('test-health')));
      expect(tester.takeException(), isNull);
      expect(find.byKey(const Key('health-cylinder-4')), findsOneWidget);
      await _tap(tester, find.byKey(const Key('health-cylinder-4')));
      expect(find.textContaining('C5'), findsWidgets);
      expect(tester.takeException(), isNull);

      await _tap(tester, find.byKey(const Key('open-settings')));
      expect(find.text('Settings'), findsOneWidget);
      expect(find.byKey(const Key('settings-adaptive')), findsOneWidget);
      expect(tester.takeException(), isNull);
      await tester.tapAt(const Offset(4, 4));
      await tester.pumpAndSettle();
      await tester.pumpWidget(const SizedBox.shrink());
    });
  });

  group('Workshop migration', () {
    Widget host({
      required EngineConfigValues geometry,
      required String library,
      required void Function(EngineConfigValues) onLoad,
    }) =>
        MaterialApp(
          theme: ThemeData.dark(),
          home: Scaffold(
            body: SingleChildScrollView(
              padding: const EdgeInsets.symmetric(horizontal: 12),
              child: StatefulBuilder(
                builder: (context, update) => WorkshopPanel(
                  geometry: geometry,
                  library: library,
                  tune: const EngineTuneValues(),
                  onTune: (_) {},
                  onLibrary: (_) => update(() {}),
                  onLoad: (g, t) => update(() => onLoad(g)),
                  geometryEditor: const Text('Geometry editor'),
                ),
              ),
            ),
          ),
        );

    testWidgets('v0.10 builds without a count load as single; new counts round-trip', (
      tester,
    ) async {
      const tune = <String, Object>{
        'carbMm': 28, 'pilotPct': 100, 'mainPct': 100, 'advanceDeg': 0,
        'flywheelKg': 0, 'reedPct': 100, 'coolingPct': 100,
      };
      const stockGeometry = <String, Object>{
        'bore': 54.0, 'stroke': 54.5, 'rod': 105.0,
        'compression': 11.853656254212979,
        'exhaustTiming': 95.0, 'transferTiming': 118.0, 'reedLift': 4.0,
      };
      final library = jsonEncode([
        {'name': 'Old v0.10', 'geometry': stockGeometry, 'tune': tune},
        {'name': 'Too many', 'geometry': {...stockGeometry, 'cylinders': 99}, 'tune': tune},
        {'name': 'Five', 'geometry': {...stockGeometry, 'cylinders': 5}, 'tune': tune},
        {'name': 'Broken', 'geometry': {'bore': 54}, 'tune': tune},
      ]);
      EngineConfigValues draft = const EngineConfigValues();
      await tester.pumpWidget(host(
        geometry: draft,
        library: library,
        onLoad: (g) => draft = g,
      ));
      await _tap(tester, find.byKey(const Key('workshop-builds')));
      expect(find.text('Builds (3)'), findsOneWidget);
      expect(find.text('Broken'), findsNothing);
      expect(find.text('Old v0.10'), findsOneWidget);
      expect(find.text('Five'), findsOneWidget);
      expect(find.text('Too many'), findsOneWidget);

      await _tap(tester, find.byTooltip('Load Old v0.10'));
      expect(draft.sameAs(const EngineConfigValues()), isTrue);
      expect(draft.cylinders, 1);
      await _tap(tester, find.byTooltip('Load Five'));
      expect(draft.cylinders, 5);
      expect(draft.sameAs(const EngineConfigValues().copyWith(cylinders: 5)), isTrue);
      expect(draft.totalDisplacementCc, closeTo(draft.displacementCc * 5, 1e-9));
      await _tap(tester, find.byTooltip('Load Too many'));
      expect(draft.cylinders, 5);
      expect(workshopBuildName(library, draft, const EngineTuneValues()), 'Too many');
      expect(workshopBuildName(library, const EngineConfigValues(), const EngineTuneValues()),
          'Old v0.10');
      expect(workshopBuildName(library, const EngineConfigValues().copyWith(cylinders: 3),
          const EngineTuneValues()), 'Stock × 3');
      await tester.pumpWidget(const SizedBox.shrink());
    });
  });

  group('Viewport part labels', () {
    Future<_Host> mountScreen(
      WidgetTester tester, {
      _Host? host,
      Size size = const Size(360, 640),
    }) async {
      final engine = host ?? _Host();
      tester.view.devicePixelRatio = 1;
      tester.view.physicalSize = size;
      addTearDown(tester.view.resetPhysicalSize);
      addTearDown(tester.view.resetDevicePixelRatio);
      const controls = MethodChannel('engine/controls');
      const diagnostics = MethodChannel('engine/diagnostics');
      final messenger = tester.binding.defaultBinaryMessenger;
      messenger.setMockMethodCallHandler(controls, engine.respond);
      messenger.setMockMethodCallHandler(diagnostics, (call) async {
        if (call.method == 'getTextureId') return 1;
        return {'fps': 60.0, 'eglReady': true};
      });
      addTearDown(() {
        messenger.setMockMethodCallHandler(controls, null);
        messenger.setMockMethodCallHandler(diagnostics, null);
      });
      await tester.pumpWidget(const MaterialApp(
        home: EngineRendererScreen(),
      ));
      await tester.pumpAndSettle();
      return engine;
    }

    testWidgets('labels appear only in Explore, tap to isolate and restore', (tester) async {
      final host = await mountScreen(tester);
      expect(find.byType(EngineRendererView), findsOneWidget);
      for (var i = 0; i < 7; i++) {
        expect(find.byKey(Key('part-label-$i')), findsNothing);
      }
      await _tap(tester, find.text('Explore'));
      for (var i = 0; i < 7; i++) {
        expect(find.byKey(Key('part-label-$i')), findsOneWidget, reason: 'part $i');
      }
      // Non-selected labels are laid out without overlaps.
      final rects = [
        for (var i = 0; i < 7; i++) tester.getRect(find.byKey(Key('part-label-$i'))),
      ];
      for (var i = 0; i < rects.length; i++) {
        for (var j = i + 1; j < rects.length; j++) {
          expect(rects[i].overlaps(rects[j]), isFalse, reason: '$i/$j');
        }
      }
      final viewport = tester.getRect(find.byType(EngineRendererView));
      for (final rect in rects) {
        expect(viewport.contains(rect.center), isTrue);
      }

      host.clearSent();
      await tester.tap(find.byKey(const Key('part-label-2')));
      await tester.pump(const Duration(milliseconds: 20));
      await tester.pumpAndSettle();
      expect(host.snapshot['visibleMask'], 0x04);
      expect(host.sent.last.arguments, {'preset': 1});
      expect(find.text('Selected part · Piston'), findsOneWidget);

      await tester.tap(find.byKey(const Key('part-label-2')));
      await tester.pump(const Duration(milliseconds: 20));
      await tester.pumpAndSettle();
      expect(host.snapshot['visibleMask'], 0x3f);
      expect(find.text('Selected part · Piston'), findsNothing);
      for (var i = 0; i < 7; i++) {
        expect(find.byKey(Key('part-label-$i')), findsOneWidget, reason: 'restored $i');
      }

      await _tap(tester, find.byKey(const Key('part-labels-toggle')));
      for (var i = 0; i < 7; i++) {
        expect(find.byKey(Key('part-label-$i')), findsNothing);
      }
      await _tap(tester, find.byKey(const Key('part-labels-toggle')));
      for (var i = 0; i < 7; i++) {
        expect(find.byKey(Key('part-label-$i')), findsOneWidget);
      }
      await tester.pumpWidget(const SizedBox.shrink());
    });

    testWidgets('overlapping anchors skip labels unless that part is selected', (
      tester,
    ) async {
      final host = _Host();
      host.snapshot['partAnchors'] = [
        for (var i = 0; i < 7; i++) ...[.5, .5],
      ];
      host.snapshot['partAnchorMask'] = 0x7f;
      await mountScreen(tester, host: host);
      await _tap(tester, find.text('Explore'));
      int visibleLabels() => [
            for (var i = 0; i < 7; i++)
              if (find.byKey(Key('part-label-$i')).evaluate().isNotEmpty) i,
          ].length;
      expect(visibleLabels(), inInclusiveRange(1, 6));
      expect(find.byKey(const Key('part-label-0')), findsOneWidget);

      await _tap(tester, find.byKey(const Key('part-3')));
      expect(find.byKey(const Key('part-label-3')), findsOneWidget);
      expect(visibleLabels(), inInclusiveRange(2, 6));
      final three = tester.getRect(find.byKey(const Key('part-label-3')));
      for (var i = 0; i < 7; i++) {
        if (i == 3 || find.byKey(Key('part-label-$i')).evaluate().isEmpty) continue;
        expect(three.overlaps(tester.getRect(find.byKey(Key('part-label-$i')))), isFalse,
            reason: 'selected label overlaps part $i');
      }

      await tester.tap(find.byKey(const Key('part-label-3')));
      await tester.pump(const Duration(milliseconds: 20));
      await tester.pumpAndSettle();
      expect(find.text('Selected part · Housing'), findsNothing);
      expect(find.byKey(const Key('part-label-3')), findsNothing);
      expect(visibleLabels(), inInclusiveRange(1, 6));
      await tester.pumpWidget(const SizedBox.shrink());
    });
  });
}
