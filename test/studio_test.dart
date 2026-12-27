import 'dart:typed_data';

import 'package:cylinderworks/main.dart';
import 'package:cylinderworks/native/engine_renderer_view.dart';
import 'package:cylinderworks/ui/engine_controls.dart';
import 'package:cylinderworks/ui/monitoring_overlay.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';

class _Engine {
  final calls = <MethodCall>[];
  final snapshot = <String, Object>{
    'state': 2,
    'audioEnabled': true,
    'audioAvailable': true,
    'rpm': 1350.0,
    'actualRpm': 1324.0,
    'meanRpm': 1300.0,
    'busVolts': 12.45,
    'currentAmps': 3.2,
    'pressureBar': 11.23,
    'temperatureK': 818.0,
    'volumeCc': 51.43,
    'intakeMm': 0.0,
    'exhaustMm': 0.2,
    'angleDeg': 330.0,
    'quality': 2,
    'timeScale': 1.0,
    'visibleMask': 127,
    'cameraPreset': -1,
    'cylinders': 1,
    'configCylinders': 1,
    'pressureTrace': Float64List.fromList(List.generate(145, (i) => i / 10)),
  };

  Future<Object?> respond(MethodCall call) async {
    if (call.method != 'getControls') calls.add(call);
    final args = call.arguments;
    switch (call.method) {
      case 'getWorkshop':
        return '';
      case 'saveWorkshop':
        return true;
      case 'setIdle':
        snapshot['mechanicalIdle'] = args['mechanical'] as bool;
        snapshot['idleScrew'] = args['screw'] as double;
      case 'setAssembled':
        snapshot['assembled'] = args['assembled'] as bool;
      case 'setEngine':
        snapshot.addAll({
          'engineId': args['engineId'] as int,
          'mechanicalIdle': true, 'idleScrew': .5, 'assembled': false,
          'rpm': 0.0, 'state': 0, 'actualRpm': 0.0,
        });
      case 'setThrottle':
        return null;
      case 'setRpm':
        final rpm = args['rpm'] as double;
        snapshot['rpm'] = rpm;
        if (args['activeOnly'] != true) {
          snapshot['state'] = rpm == 0 ? 0 : 1;
          snapshot['reason'] = 0;
        }
      case 'setTimeScale':
        snapshot['timeScale'] = args['scale'] as double;
      case 'setAudioEnabled':
        snapshot['audioEnabled'] = args['enabled'] as bool;
      case 'setPaused':
        snapshot['paused'] = args['paused'] as bool;
        if (args['paused'] == false) snapshot['angleDeg'] = 330.0;
      case 'setAngleDegrees':
        snapshot['angleDeg'] = args['degrees'] as double;
        snapshot['volumeCc'] = 30.16;
        snapshot['intakeMm'] = 1.24;
      case 'setCylinderAngleDegrees':
        snapshot['angleDeg'] = args['degrees'] as double;
        snapshot['focusedAngleDeg'] = args['degrees'] as double;
      case 'setCameraPreset':
        snapshot['cameraPreset'] = args['preset'] as int;
      case 'setPartVisible':
        final bit = 1 << (args['part'] as int);
        final mask = snapshot['visibleMask'] as int;
        snapshot['visibleMask'] = args['visible'] ? mask | bit : mask & ~bit;
      case 'setResolutionScaleLocked':
        snapshot['resolutionScaleLocked'] = args['locked'] as bool;
      case 'resetCold':
        snapshot.addAll({'state': 0, 'rpm': 0.0, 'paused': false});
        snapshot.remove('pressureTrace');
    }
    return snapshot;
  }
}

Future<_Engine> _mount(WidgetTester tester, {bool mechanical = false}) async {
  final engine = _Engine();
  if (mechanical) {
    engine.snapshot.addAll({
      'mechanicalIdle': true,
      'idleScrew': .5,
      'assembled': false,
      'engineId': 1,
      'throttleEpoch': 17,
      'throttleOpening': .27,
      'throttleDemand': .33,
      'pressureTrace': Float64List.fromList(List.generate(73, (i) => i / 10)),
      'caseTrace': Float64List.fromList(List.generate(73, (i) => 1 + i / 100)),
    });
  }
  const controls = MethodChannel('engine/controls');
  const diagnostics = MethodChannel('engine/diagnostics');
  final messenger = tester.binding.defaultBinaryMessenger;
  messenger.setMockMethodCallHandler(controls, engine.respond);
  messenger.setMockMethodCallHandler(diagnostics, (call) async {
    if (call.method == 'getTextureId') return 1;
    return {'fps': 59.8, 'eglReady': true};
  });
  addTearDown(() {
    messenger.setMockMethodCallHandler(controls, null);
    messenger.setMockMethodCallHandler(diagnostics, null);
    tester.view.resetPhysicalSize();
    tester.view.resetDevicePixelRatio();
  });
  tester.view.devicePixelRatio = 1;
  tester.view.physicalSize = const Size(320, 568);
  await tester.pumpWidget(const MainApp());
  await tester.pumpAndSettle();
  return engine;
}

Future<void> _tap(WidgetTester tester, Finder finder) async {
  await tester.ensureVisible(finder);
  await tester.pumpAndSettle();
  await tester.tap(finder);
  await tester.pumpAndSettle();
}

void main() {
  test('new idle fields are bounded and legacy governors remain distinct', () {
    final legacy = EngineControlsState.fromMap({'engineId': 1});
    expect(legacy.mechanicalIdle, isNull);
    expect(legacy.assembled, isFalse);
    expect(legacy.idleScrew, .5);
    for (final (raw, expected) in [(-1, 0), (double.nan, .5), (1.25, 1)]) {
      final state = EngineControlsState.fromMap({
        'mechanicalIdle': false, 'idleScrew': raw, 'assembled': true,
      });
      expect(state.mechanicalIdle, isFalse);
      expect(state.idleScrew, expected);
      expect(state.assembled, isFalse); // 4T
    }
    expect(EngineControlsState.fromMap({'state': 5, 'reason': 2}).stateName, 'Failed');
  });

  for (final scale in [1.0, 1.8]) {
    testWidgets('full Run dock is operable before scrolling at ${scale}x text', (tester) async {
      tester.platformDispatcher.textScaleFactorTestValue = scale;
      addTearDown(tester.platformDispatcher.clearTextScaleFactorTestValue);
      final engine = await _mount(tester, mechanical: true);
      final view = find.byType(EngineRendererView);
      final renderer = tester.state(view);
      final strip = find.byKey(const Key('throttle-strip'));
      final mute = find.byTooltip('Mute engine sound');
      for (final size in const [Size(320, 568), Size(568, 320), Size(384, 854), Size(854, 384)]) {
        tester.view.physicalSize = size;
        await tester.pumpAndSettle();
        expect(tester.state(view), same(renderer));
        final rect = tester.getRect(view);
        expect(rect.overlaps(tester.getRect(find.byType(EngineControlsPanel))), isFalse);
        for (final target in [
          strip, mute, find.text('Pause'), find.text('Stop'), find.text('Start'),
          for (final name in ['Run', 'Explore', 'Build', 'Test']) find.text(name),
          for (final name in ['Zoom in', 'Zoom out', 'Reset view', 'Move assembly']) find.byTooltip(name),
        ]) {
          expect(target.hitTestable(), findsOneWidget, reason: '$target on $size');
        }
        expect(tester.getSize(strip).height, greaterThanOrEqualTo(54));
        expect(tester.getSize(mute).height, greaterThanOrEqualTo(48));
        expect(tester.getBottomLeft(strip).dy, lessThanOrEqualTo(tester.getRect(find.text('Run')).top));
        final touch = await tester.startGesture(tester.getCenter(strip));
        await tester.pump();
        expect(engine.calls.last.arguments, {'demand': .5, 'epoch': 17});
        expect(find.text('Pull 50%'), findsOneWidget);
        expect(find.text('27%'), findsOneWidget); // measured, not the finger or demand
        await touch.moveBy(const Offset(400, -100));
        await tester.pump(const Duration(milliseconds: 20));
        expect(engine.calls.last.arguments['demand'], 1.0);
        await touch.cancel();
        expect(engine.calls.last.arguments['demand'], 0.0);
        await tester.tap(mute);
        await tester.pumpAndSettle();
        expect(engine.calls.last.arguments, {'enabled': false});
        await tester.tap(find.byTooltip('Unmute engine sound'));
        await tester.pumpAndSettle();
        expect(tester.getRect(view), rect);
        await tester.tap(find.text('Pause'));
        await tester.pumpAndSettle();
        expect(find.text('Pose only'), findsOneWidget);
        expect(find.byKey(const Key('pose')), findsNothing);
        expect(strip, findsNothing);
        await tester.tap(find.text('Explore'));
        await tester.pumpAndSettle();
        final pose = find.byKey(const Key('pose'));
        await tester.ensureVisible(pose);
        await tester.pumpAndSettle();
        expect(pose.hitTestable(), findsOneWidget);
        await tester.tap(find.text('Run'));
        await tester.pumpAndSettle();
        await tester.tap(find.text('Resume'));
        await tester.pumpAndSettle();
        await tester.tap(find.text('Stop'));
        await tester.pumpAndSettle();
        expect(engine.calls.last.arguments, {'rpm': 0.0});
        await tester.tap(find.text('Start'));
        await tester.pumpAndSettle();
        expect(engine.calls.last.arguments, {'rpm': 1200.0});
        engine.snapshot['state'] = 2;
        await tester.pump(const Duration(milliseconds: 80));
        await tester.pumpAndSettle();
      }
      for (final tab in ['Explore', 'Build', 'Test']) {
        await _tap(tester, find.text(tab));
        expect(find.text('Stop').hitTestable(), findsOneWidget);
      }
      expect(tester.state(view), same(renderer));
      await tester.pumpWidget(const SizedBox.shrink());
    });
  }

  testWidgets('tablet adds live fitted/draft comparison without replacing the renderer', (tester) async {
    final engine = await _mount(tester, mechanical: true);
    final view = find.byType(EngineRendererView);
    final renderer = tester.state(view);
    await _tap(tester, find.text('Build'));
    tester.view.physicalSize = const Size(1024, 768);
    await tester.pumpAndSettle();
    expect(tester.getRect(view).right, tester.getRect(find.byType(EngineControlsPanel)).left);
    await tester.drag(find.byKey(const Key('config-bore')), const Offset(-36, 0));
    await tester.pumpAndSettle();
    expect(find.text('54.01'), findsWidgets);
    tester.view.physicalSize = const Size(1366, 1024);
    await tester.pumpAndSettle();
    expect(find.text('Changes  /  1').hitTestable(), findsOneWidget);
    expect(find.text('Pin depth mm').hitTestable(), findsOneWidget);
    expect(tester.getRect(view).left, greaterThan(250));
    expect(tester.state(view), same(renderer));
    expect(engine.calls.where((call) => call.method == 'setConfig'), isEmpty);
    await tester.pumpWidget(const SizedBox.shrink());
  });

  testWidgets('idle adjustment cannot crank; stall guides recovery and restart', (tester) async {
    final engine = await _mount(tester, mechanical: true);
    final screw = find.byKey(const Key('idle-screw'));
    await tester.ensureVisible(screw);
    await tester.pumpAndSettle();
    await tester.drag(screw, const Offset(-200, 0));
    await tester.pumpAndSettle();
    expect(engine.calls.last.method, 'setIdle');
    expect(engine.calls.last.arguments, {'mechanical': true, 'screw': 0.0});
    engine.snapshot.addAll({'state': 5, 'rpm': 0.0, 'actualRpm': 0.0, 'reason': 10});
    await tester.pump(const Duration(milliseconds: 100));
    await tester.pumpAndSettle();
    expect(find.text('Stalled'), findsOneWidget);
    final help = find.textContaining('Open the idle screw');
    expect(help.hitTestable(), findsOneWidget);
    await tester.tap(help);
    await tester.pumpAndSettle();
    await _tap(tester, find.text('Nominal'));
    expect(engine.calls.last.arguments, {'mechanical': true, 'screw': .5});
    expect(engine.calls.where((c) => c.method == 'setRpm'), isEmpty);
    await tester.tap(find.text('Start'));
    await tester.pumpAndSettle();
    expect(engine.calls.last.arguments, {'rpm': 1200.0});
    expect(find.text('Cranking'), findsOneWidget);
    expect(help, findsNothing);
    await tester.pumpWidget(const SizedBox.shrink());
  });

  testWidgets('active lab switch restores only a differing staged RPM, never starts', (tester) async {
    final engine = await _mount(tester, mechanical: true);
    engine.calls.clear();
    await _tap(tester, find.text('Lab governor'));
    expect(engine.calls.map((c) => c.method), ['setIdle', 'setRpm']);
    expect(engine.calls.first.arguments, {'mechanical': false, 'screw': .5});
    expect(engine.calls.last.arguments, {'rpm': 1200.0, 'activeOnly': true});
    await _tap(tester, find.text('Mechanical'));
    await _tap(tester, find.text('Lab governor'));
    expect(engine.calls.last.method, 'setIdle');
    await _tap(tester, find.text('Stop'));
    await _tap(tester, find.text('Mechanical'));
    engine.calls.clear();
    await _tap(tester, find.text('Lab governor'));
    final slider = find.byKey(const Key('lab-target'));
    await _tap(tester, slider);
    final staged = tester.widget<Slider>(slider).value;
    expect(staged, greaterThan(1200));
    await _tap(tester, find.text('Mechanical'));
    await _tap(tester, find.text('Test'));
    await _tap(tester, find.byKey(const Key('test-faults')));
    await _tap(tester, find.text('Cold reset'));
    expect(engine.calls.where((c) => c.method == 'setRpm'), isEmpty);
    await _tap(tester, find.text('Run'));
    await _tap(tester, find.text('Start'));
    expect(engine.calls.last.arguments, {'rpm': staged});
    await tester.pumpWidget(const SizedBox.shrink());
  });

  testWidgets('shell is selectable only on 2T without resetting pose or renderer', (tester) async {
    final engine = await _mount(tester, mechanical: true);
    final renderer = tester.state(find.byType(EngineRendererView));
    await _tap(tester, find.text('Pause'));
    await _tap(tester, find.text('Explore'));
    await _tap(tester, find.byKey(const Key('explore-layers')));
    for (final (name, assembled) in [('Assembled shell', true), ('Cutaway shell', false)]) {
      await tester.ensureVisible(find.text(name));
      await tester.pumpAndSettle();
      expect(find.text(name).hitTestable(), findsOneWidget);
      await tester.tap(find.text(name));
      await tester.pumpAndSettle();
      expect(engine.calls.last.method, 'setAssembled');
      expect(engine.calls.last.arguments, {'assembled': assembled});
      expect(engine.snapshot['paused'], true);
      expect(engine.snapshot['angleDeg'], 330.0);
      expect(tester.state(find.byType(EngineRendererView)), same(renderer));
    }
    await _tap(tester, find.text('Build'));
    await _tap(tester, find.text('Four-stroke'));
    await _tap(tester, find.text('Explore'));
    await _tap(tester, find.byKey(const Key('explore-layers')));
    expect(find.text('Assembled shell'), findsNothing);
    expect(find.text('Cutaway shell'), findsNothing);
    await tester.pumpWidget(const SizedBox.shrink());
  });

  testWidgets('compact dock preserves 3D, playback changes only time scale', (tester) async {
    final engine = await _mount(tester);
    final view = find.byType(EngineRendererView);
    final panel = find.byType(EngineControlsPanel);
    final initial = tester.getRect(view);
    expect(initial.height, greaterThan(284));
    expect(initial.overlaps(tester.getRect(panel)), isFalse);
    expect(find.byType(MonitoringOverlay), findsNothing);
    expect(find.text('Compression  330°'), findsOneWidget);
    expect(find.text('1324 rpm'), findsOneWidget);
    await _tap(tester, find.text('Explore'));
    for (final (label, scale) in [
      ('¼×', .25), ('⅒×', .1), ('1/40×', .025), ('1×', 1.0),
    ]) {
      await _tap(tester, find.text(label));
      expect(engine.calls.last.method, 'setTimeScale');
      expect(engine.calls.last.arguments, {'scale': scale});
      expect(engine.snapshot['rpm'], 1350.0);
    }
    expect(engine.calls.where((c) => c.method == 'setRpm'), isEmpty);
    await tester.tap(find.byTooltip('Expand controls'));
    await tester.pumpAndSettle();
    expect(tester.getSize(view).height, lessThan(initial.height));
    await tester.tap(find.byTooltip('Shrink controls'));
    await tester.pumpAndSettle();
    expect(tester.getRect(view), initial);
    await _tap(tester, find.byKey(const Key('explore-readings')));
    for (final text in ['1300 rpm', '12.45 V', '3.2 A', '11.23 bar abs', '818 K',
      '51.43 cc', '0.20 mm', '60 × 80 mm', '226.19 cc', '8.5:1 assumed']) {
      expect(find.text(text), findsOneWidget);
    }
    await tester.pumpWidget(const SizedBox.shrink());
  });

  testWidgets('Run mute survives rotation and cold reset without resizing 3D', (
    tester,
  ) async {
    final engine = await _mount(tester);
    final view = find.byType(EngineRendererView);
    final portrait = tester.getRect(view);
    final mute = find.byTooltip('Mute engine sound');
    final unmute = find.byTooltip('Unmute engine sound');
    expect(find.byIcon(Icons.volume_up), findsOneWidget);
    expect(
      tester.getSemantics(mute),
      isSemantics(
        tooltip: 'Mute engine sound',
        isButton: true,
        hasTapAction: true,
      ),
    );
    engine.calls.clear();
    await tester.tap(mute);
    await tester.pumpAndSettle();
    expect(engine.calls.single.method, 'setAudioEnabled');
    expect(engine.calls.single.arguments, {'enabled': false});
    expect(find.byIcon(Icons.volume_off), findsOneWidget);
    expect(tester.getRect(view), portrait);

    tester.view.physicalSize = const Size(568, 320);
    await tester.pumpAndSettle();
    final landscape = tester.getRect(view);
    await _tap(tester, find.text('Test'));
    await _tap(tester, find.byKey(const Key('test-faults')));
    await _tap(tester, find.text('Cold reset'));
    expect(engine.calls.last.method, 'resetCold');
    await _tap(tester, find.text('Run'));
    expect(unmute.hitTestable(), findsOneWidget);
    await _tap(tester, unmute);
    expect(engine.calls.last.method, 'setAudioEnabled');
    expect(engine.calls.last.arguments, {'enabled': true});
    expect(mute, findsOneWidget);
    expect(tester.getRect(view), landscape);
    await _tap(tester, find.text('Explore'));
    expect(mute, findsNothing);
    await tester.pumpWidget(const SizedBox.shrink());
  });

  testWidgets('unavailable audio retries enabling and follows backend recovery', (
    tester,
  ) async {
    final engine = await _mount(tester);
    engine.snapshot['audioAvailable'] = false;
    engine.snapshot['audioEnabled'] = false;
    await tester.pump(const Duration(milliseconds: 80));
    await tester.pumpAndSettle();
    expect(find.byIcon(Icons.volume_off), findsOneWidget);
    await tester.tap(find.byTooltip('Engine audio unavailable. Unmute and retry'));
    await tester.pumpAndSettle();
    expect(engine.calls.last.arguments, {'enabled': true});
    final retry = find.byTooltip('Engine audio unavailable. Retry');
    expect(find.byIcon(Icons.volume_off), findsNothing);
    engine.calls.clear();
    await tester.tap(retry);
    await tester.pumpAndSettle();
    expect(engine.calls.single.method, 'setAudioEnabled');
    expect(engine.calls.single.arguments, {'enabled': true});
    expect(retry, findsOneWidget);
    engine.snapshot['audioAvailable'] = true;
    await tester.pump(const Duration(milliseconds: 80));
    await tester.pumpAndSettle();
    expect(find.byTooltip('Mute engine sound'), findsOneWidget);
    expect(retry, findsNothing);
    await tester.pumpWidget(const SizedBox.shrink());
  });

  testWidgets('manual pose displays geometry, not frozen live thermodynamics', (tester) async {
    final engine = await _mount(tester);
    await _tap(tester, find.text('Pause'));
    expect(find.text('Pose only'), findsOneWidget);
    expect(find.byKey(const Key('pose')), findsNothing);
    await _tap(tester, find.text('Explore'));
    final slider = find.byKey(const Key('pose'));
    await tester.ensureVisible(slider);
    await tester.pumpAndSettle();
    expect(tester.widget<Slider>(slider).max, 720);
    await tester.drag(slider, const Offset(260, 0));
    await tester.pumpAndSettle();
    expect(engine.calls.last.method, 'setAngleDegrees');
    expect(engine.calls.last.arguments, {'degrees': 720.0});
    await _tap(tester, find.byKey(const Key('explore-readings')));
    expect(find.text('30.16 cc'), findsOneWidget);
    expect(find.text('1.24 mm'), findsOneWidget);
    expect(find.text('11.23 bar abs'), findsNothing);
    expect(find.text('818 K'), findsNothing);
    expect(find.textContaining('Thermodynamics frozen'), findsOneWidget);
    await _tap(tester, find.byKey(const Key('explore-trace')));
    expect(find.text('Last complete cycle · Frozen'), findsOneWidget);
    await tester.ensureVisible(find.byKey(const Key('pressure-plot')));
    await tester.pumpAndSettle();
    await tester.tap(find.byKey(const Key('pressure-plot')));
    await tester.pumpAndSettle();
    expect(engine.snapshot['angleDeg'], 720);
    await _tap(tester, find.text('Run'));
    await _tap(tester, find.text('Resume'));
    expect(find.text('Compression  330°'), findsOneWidget);
    expect(find.byKey(const Key('pose')), findsNothing);
    await tester.pumpWidget(const SizedBox.shrink());
  });

  testWidgets('all cameras, visibility bits and diagnostics stay in the rail', (tester) async {
    final engine = await _mount(tester);
    await _tap(tester, find.text('Explore'));
    await _tap(tester, find.byKey(const Key('explore-layers')));
    expect(find.text('Camera · Custom'), findsOneWidget);
    for (final (preset, label) in ['Whole', 'Chamber', 'Crank', 'Valvetrain', 'Timing'].indexed) {
      await _tap(tester, find.text(label).first);
      expect(engine.calls.last.method, 'setCameraPreset');
      expect(engine.calls.last.arguments, {'preset': preset});
      expect(find.text('Camera · $label'), findsOneWidget);
    }
    for (final (id, label) in ['Crank', 'Rod', 'Piston', 'Housing', 'Valvetrain', 'Gears', 'Gas'].indexed) {
      await _tap(tester, find.widgetWithText(FilterChip, label));
      expect(engine.calls.last.method, 'setPartVisible');
      expect(engine.calls.last.arguments, {'part': id, 'visible': false});
    }
    expect(engine.snapshot['visibleMask'], 0);
    await tester.tap(find.byKey(const Key('open-settings')));
    await tester.pumpAndSettle();
    expect(find.text('Render quality · Autophagy'), findsOneWidget);
    await tester.tap(find.text('Adaptive resolution'));
    await tester.pumpAndSettle();
    expect(engine.snapshot['resolutionScaleLocked'], true);
    await tester.tap(find.text('Done'));
    await tester.pumpAndSettle();
    await _tap(tester, find.text('Test'));
    await _tap(tester, find.byKey(const Key('test-device')));
    await _tap(tester, find.text('Show diagnostics'));
    expect(find.text('60 fps'), findsOneWidget);
    expect(find.descendant(of: find.byType(EngineControlsPanel), matching: find.byType(MonitoringOverlay)), findsOneWidget);
    final view = find.byType(EngineRendererView);
    final before = tester.state(view);
    tester.view.physicalSize = const Size(568, 320);
    await tester.pumpAndSettle();
    expect(tester.state(view), same(before));
    expect(tester.getRect(view).overlaps(tester.getRect(find.byType(EngineControlsPanel))), isFalse);
    await tester.pumpWidget(const SizedBox.shrink());
  });

  testWidgets('idle commits only when active; cold reset clears last trace', (tester) async {
    final engine = await _mount(tester);
    await _tap(tester, find.byType(Slider));
    expect(engine.calls.last.method, 'setRpm');
    expect(engine.calls.last.arguments['activeOnly'], isTrue);
    await _tap(tester, find.text('Test'));
    await _tap(tester, find.byKey(const Key('test-faults')));
    await _tap(tester, find.text('Cold reset'));
    expect(engine.calls.last.method, 'resetCold');
    await _tap(tester, find.text('Explore'));
    await _tap(tester, find.byKey(const Key('explore-trace')));
    expect(find.textContaining('Waiting for a complete'), findsOneWidget);
    await _tap(tester, find.text('Run'));
    await tester.ensureVisible(find.byType(Slider));
    await tester.pumpAndSettle();
    await tester.drag(find.byType(Slider), const Offset(50, 0));
    await tester.pumpAndSettle();
    expect(engine.calls.last.method, 'resetCold');
    final target = tester.widget<Slider>(find.byType(Slider)).value;
    await _tap(tester, find.text('Start'));
    expect(engine.calls.last.arguments, {'rpm': target});
    await tester.pumpWidget(const SizedBox.shrink());
  });
}
