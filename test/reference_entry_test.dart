import 'dart:async';

import 'package:cylinderworks/main.dart';
import 'package:cylinderworks/native/engine_renderer_view.dart';
import 'package:cylinderworks/reference/reference_lab.dart';
import 'package:cylinderworks/ui/engine_controls.dart';
import 'package:cylinderworks/ui/gamepad.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';

final _header = find.byKey(const Key('workbench-open-reference'));
final _lab = find.byKey(const Key('lab-open-reference'));
final _screen = find.byType(ReferenceLabScreen);
final _renderer = find.byType(EngineRendererView, skipOffstage: false);
final _pad = find.byType(GamepadControls, skipOffstage: false);

class _Bench {
  final snapshot = <String, Object>{
    'engineId': 1,
    'state': 2,
    'rpm': 1200.0,
    'actualRpm': 1200.0,
    'paused': false,
    'throttleEpoch': 7,
    'pullStatus': 0,
  };
  final commands = <MethodCall>[];
  Completer<void>? pauseGate;
  bool rejectPause = false;

  Iterable<Object?> get pauses => commands
      .where((call) => call.method == 'setPaused')
      .map((call) => call.arguments['paused']);

  Future<Object?> respond(MethodCall call) async {
    switch (call.method) {
      case 'getWorkshop':
        return '';
      case 'getControls':
        return snapshot;
      case 'setViewSize':
      case 'setViewportInsets':
        return null;
      case 'setSelection':
        // UI selection sync, not an engine mutation; like viewport passthrough.
        return snapshot;
    }
    commands.add(call);
    if (call.method == 'setPaused') {
      if (pauseGate != null) await pauseGate!.future;
      if (!rejectPause) snapshot['paused'] = call.arguments['paused'] as bool;
    }
    return snapshot;
  }

  Future<void> mount(WidgetTester tester, {bool fullscreen = true}) async {
    const controls = MethodChannel('engine/controls');
    const diagnostics = MethodChannel('engine/diagnostics');
    const gamepad = MethodChannel('engine/gamepad');
    final messenger = tester.binding.defaultBinaryMessenger;
    messenger.setMockMethodCallHandler(controls, respond);
    messenger.setMockMethodCallHandler(diagnostics, (call) async =>
        call.method == 'getTextureId' ? 1 : <String, Object>{});
    messenger.setMockMethodCallHandler(gamepad, (call) async => {'generation': 1});
    tester.view.devicePixelRatio = 1;
    tester.view.physicalSize = const Size(320, 568);
    addTearDown(() {
      messenger.setMockMethodCallHandler(controls, null);
      messenger.setMockMethodCallHandler(diagnostics, null);
      messenger.setMockMethodCallHandler(gamepad, null);
      tester.view.resetPhysicalSize();
      tester.view.resetDevicePixelRatio();
    });
    await tester.pumpWidget(MainApp(initialWorkbench: fullscreen));
    await tester.pumpAndSettle();
  }
}

// The reference screen may still be loading its assets after the transition.
Future<void> _transition(WidgetTester tester) async {
  await tester.pump(); // Flush the native response.
  await tester.pump(); // Start the route animation.
  await tester.pump(const Duration(milliseconds: 500));
  await tester.pump(); // Apply the restored controls after route disposal.
  await tester.pump();
}

Future<void> _back(WidgetTester tester) async {
  await tester.binding.handlePopRoute();
  await _transition(tester);
  expect(_screen, findsNothing);
}

void main() {
  testWidgets('fullscreen entry pauses once, gates held input and keeps the bench mounted', (tester) async {
    final bench = _Bench()..pauseGate = Completer<void>();
    await bench.mount(tester);
    final renderer = tester.state(_renderer);
    final pad = tester.state(_pad);
    expect(find.text('Reference Lab').hitTestable(), findsOneWidget);
    for (final label in ['Run', 'Lab', 'Build', 'Repair']) {
      expect(find.text(label).hitTestable(), findsOneWidget);
    }
    await tester.sendKeyDownEvent(LogicalKeyboardKey.keyW);
    await tester.pump();
    expect(bench.commands.last.arguments['demand'], 1.0);
    await tester.tap(_header);
    await tester.pump();
    await tester.tap(_header);
    await tester.pump();
    expect(_screen, findsNothing);
    expect(bench.pauses, [true]);
    expect(bench.commands.where((c) => c.method == 'setThrottle').last.arguments['demand'], 0.0);
    bench.pauseGate!.complete();
    await _transition(tester);
    expect(_screen, findsOneWidget);
    expect(tester.state(_renderer), same(renderer));
    expect(tester.state(_pad), same(pad));
    expect(tester.widget<GamepadControls>(_pad).connected, isFalse);
    final before = bench.commands.length;
    await tester.sendKeyUpEvent(LogicalKeyboardKey.keyW);
    await tester.sendKeyEvent(LogicalKeyboardKey.keyE);
    await tester.sendKeyEvent(LogicalKeyboardKey.keyP);
    await tester.sendKeyEvent(LogicalKeyboardKey.keyI);
    await tester.pump(const Duration(milliseconds: 150));
    expect(bench.commands, hasLength(before));
    await _back(tester);
    expect(bench.pauses, [true, false]);
    expect(_header.hitTestable(), findsOneWidget);
    expect(tester.state(_renderer), same(renderer));
    expect(tester.state(_pad), same(pad));
    expect(tester.widget<GamepadControls>(_pad).connected, isTrue);
    await tester.pumpWidget(const SizedBox.shrink());
  });

  testWidgets('four-stroke Lab opens without resuming a user pause', (tester) async {
    final bench = _Bench();
    bench.snapshot.addAll({'engineId': 0, 'paused': true});
    await bench.mount(tester);
    await tester.tap(find.byKey(const Key('workbench-open-lab')));
    await tester.pumpAndSettle();
    expect(_header, findsNothing);
    expect(find.text('Reference Lab').hitTestable(), findsOneWidget);
    await tester.tap(_lab);
    await _transition(tester);
    expect(_screen, findsOneWidget);
    await _back(tester);
    expect(_lab.hitTestable(), findsOneWidget);
    expect(bench.pauses, isEmpty);
    expect(bench.snapshot['paused'], isTrue);
    await tester.pumpWidget(const SizedBox.shrink());
  });

  testWidgets('stopped engine and unapplied Build draft survive a Lab visit', (tester) async {
    final bench = _Bench();
    bench.snapshot.addAll({'state': 0, 'rpm': 0.0, 'actualRpm': 0.0});
    await bench.mount(tester, fullscreen: false);
    final controls = tester.state<EngineControlsPanelState>(find.byType(EngineControlsPanel));
    await tester.tap(find.text('Build'));
    await tester.pumpAndSettle();
    final bore = find.byKey(const Key('config-bore'));
    await tester.ensureVisible(bore);
    await tester.pumpAndSettle();
    await tester.drag(bore, const Offset(-36, 0));
    await tester.pumpAndSettle();
    expect(controls.hasDraft, isTrue);
    await tester.tap(find.text('Lab'));
    await tester.pumpAndSettle();
    await tester.tap(_lab);
    await _transition(tester);
    expect(_screen, findsOneWidget);
    await _back(tester);
    expect(controls.hasDraft, isTrue);
    expect(bench.pauses, isEmpty);
    expect(bench.commands.where((c) => ['setConfig', 'setTune', 'setRpm'].contains(c.method)), isEmpty);
    await tester.pumpWidget(const SizedBox.shrink());
  });

  testWidgets('a pull starting since the last poll blocks entry without interruption', (tester) async {
    final bench = _Bench();
    await bench.mount(tester);
    for (final stage in [1, 2]) {
      bench.snapshot['pullStatus'] = stage;
      await tester.tap(_header);
      await _transition(tester);
      expect(_screen, findsNothing);
      expect(find.textContaining('Finish the dyno pull'), findsOneWidget);
      expect(bench.commands, isEmpty);
    }
    await tester.pumpWidget(const SizedBox.shrink());
  });

  testWidgets('a rejected pause keeps the bench usable and allows retry', (tester) async {
    final bench = _Bench()..rejectPause = true;
    await bench.mount(tester);
    await tester.tap(_header);
    await _transition(tester);
    expect(_screen, findsNothing);
    expect(find.textContaining('Could not pause'), findsOneWidget);
    expect(bench.pauses, [true]);
    expect(tester.widget<GamepadControls>(_pad).connected, isTrue);
    bench.rejectPause = false;
    await tester.tap(_header);
    await _transition(tester);
    expect(_screen, findsOneWidget);
    await _back(tester);
    expect(bench.pauses, [true, true, false]);
    await tester.pumpWidget(const SizedBox.shrink());
  });
}
