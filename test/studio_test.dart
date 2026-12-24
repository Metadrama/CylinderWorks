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
    'pressureTrace': Float64List.fromList(List.generate(145, (i) => i / 10)),
  };

  Future<Object?> respond(MethodCall call) async {
    if (call.method != 'getControls') calls.add(call);
    final args = call.arguments;
    switch (call.method) {
      case 'setRpm':
        final rpm = args['rpm'] as double;
        snapshot['rpm'] = rpm;
        snapshot['state'] = rpm == 0 ? 0 : 1;
      case 'setTimeScale':
        snapshot['timeScale'] = args['scale'] as double;
      case 'setPaused':
        snapshot['paused'] = args['paused'] as bool;
        if (args['paused'] == false) snapshot['angleDeg'] = 330.0;
      case 'setAngleDegrees':
        snapshot['angleDeg'] = args['degrees'] as double;
        snapshot['volumeCc'] = 30.16;
        snapshot['intakeMm'] = 1.24;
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

Future<_Engine> _mount(WidgetTester tester) async {
  final engine = _Engine();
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
    for (final (label, scale) in [
      ('0.25×', .25), ('0.1×', .1), ('0.025×', .025), ('1×', 1.0),
    ]) {
      await tester.tap(find.text(label));
      await tester.pumpAndSettle();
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
    await _tap(tester, find.text('Inspect'));
    for (final text in ['1300 rpm', '12.45 V', '3.2 A', '11.23 bar abs', '818 K',
      '51.43 cc', '0.20 mm', '60 × 80 mm', '226.19 cc', '8.5:1 assumed']) {
      expect(find.text(text), findsOneWidget);
    }
    await tester.pumpWidget(const SizedBox.shrink());
  });

  testWidgets('manual pose displays geometry, not frozen live thermodynamics', (tester) async {
    final engine = await _mount(tester);
    await _tap(tester, find.text('Pause'));
    expect(find.text('Pose only'), findsOneWidget);
    final slider = find.byType(Slider);
    expect(tester.widget<Slider>(slider).max, 720);
    await tester.drag(slider, const Offset(260, 0));
    await tester.pumpAndSettle();
    expect(engine.calls.last.method, 'setAngleDegrees');
    expect(engine.calls.last.arguments, {'degrees': 720.0});
    expect(find.text('30.16 cc'), findsOneWidget);
    expect(find.text('1.24 mm'), findsOneWidget);
    await _tap(tester, find.text('Inspect'));
    expect(find.text('30.16 cc'), findsOneWidget);
    expect(find.text('11.23 bar abs'), findsNothing);
    expect(find.text('818 K'), findsNothing);
    expect(find.textContaining('Thermodynamics frozen'), findsOneWidget);
    await _tap(tester, find.text('Trace'));
    expect(find.text('Last complete cycle · Frozen'), findsOneWidget);
    await tester.tap(find.byKey(const Key('pressure-plot')));
    await tester.pumpAndSettle();
    expect(engine.snapshot['angleDeg'], 720);
    await _tap(tester, find.text('Run'));
    await _tap(tester, find.text('Resume'));
    expect(find.text('Compression  330°'), findsOneWidget);
    expect(find.text('Pose'), findsNothing);
    await tester.pumpWidget(const SizedBox.shrink());
  });

  testWidgets('all cameras, visibility bits and diagnostics stay in the rail', (tester) async {
    final engine = await _mount(tester);
    await _tap(tester, find.text('View'));
    expect(find.text('Camera · Custom'), findsOneWidget);
    expect(find.text('Render quality · Autophagy'), findsOneWidget);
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
    await _tap(tester, find.text('Adaptive res'));
    expect(engine.snapshot['resolutionScaleLocked'], true);
    await _tap(tester, find.text('Diagnostics'));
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
    await _tap(tester, find.text('Cold reset'));
    expect(engine.calls.last.method, 'resetCold');
    await _tap(tester, find.text('Trace'));
    expect(find.textContaining('Waiting for a complete'), findsOneWidget);
    await _tap(tester, find.text('Run'));
    await tester.drag(find.byType(Slider), const Offset(50, 0));
    await tester.pumpAndSettle();
    expect(engine.calls.last.method, 'resetCold');
    final target = tester.widget<Slider>(find.byType(Slider)).value;
    await _tap(tester, find.text('Start'));
    expect(engine.calls.last.arguments, {'rpm': target});
    await tester.pumpWidget(const SizedBox.shrink());
  });
}
