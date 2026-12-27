import 'dart:async';
import 'dart:ui' show ViewFocusDirection, ViewFocusEvent, ViewFocusState;

import 'package:cylinderworks/ui/engine_controls.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';

void main() {
  const channel = MethodChannel('engine/controls');
  final strip = find.byKey(const Key('throttle-strip'));
  final sent = <double>[];
  final state = <String, Object>{};
  Completer<void>? pending;

  Future<void> mount(WidgetTester tester) async {
    pending = null;
    state.addAll({'rpm': 1200.0, 'state': 2, 'throttleEpoch': 42, 'throttleOpening': .25});
    sent.clear();
    tester.view.devicePixelRatio = 1;
    tester.view.physicalSize = const Size(320, 568);
    final messenger = tester.binding.defaultBinaryMessenger;
    messenger.setMockMethodCallHandler(channel, (call) async {
      if (call.method == 'setThrottle') {
        expect(call.arguments['epoch'], 42);
        sent.add(call.arguments['demand'] as double);
        await pending?.future;
        return null;
      }
      expect(call.method, 'getControls');
      return state;
    });
    addTearDown(() {
      tester.view.resetPhysicalSize();
      tester.view.resetDevicePixelRatio();
      messenger.setMockMethodCallHandler(channel, null);
    });
    await tester.pumpWidget(const MaterialApp(home: Scaffold(body: EngineControlsPanel(compact: true))));
    await tester.pumpAndSettle();
    expect(find.text('25%'), findsOneWidget);
  }

  testWidgets('hold, coalesce, renew, release ahead of delayed reply', (tester) async {
    await mount(tester);
    final touch = await tester.startGesture(tester.getCenter(strip));
    await tester.pump();
    expect(sent.single, closeTo(.5, .01));
    for (int i = 0; i < 25; i++) {
      await touch.moveBy(const Offset(6, 0));
    }
    await tester.pump(const Duration(milliseconds: 20));
    expect(sent, [.5, 1.0]);
    await tester.pump(const Duration(milliseconds: 100));
    expect(sent.last, 1.0);
    expect(sent.length, 3);
    pending = Completer<void>();
    await touch.moveTo(tester.getCenter(strip));
    await tester.pump(const Duration(milliseconds: 20));
    await touch.moveBy(const Offset(50, 0));
    await tester.pump(const Duration(milliseconds: 60));
    await touch.up();
    expect(sent, [.5, 1.0, 1.0, .5, 0.0]);
    pending!.complete();
    await tester.pump(const Duration(seconds: 1));
    expect(sent.length, 5);
    await tester.pumpWidget(const SizedBox());
  });

  testWidgets('cancel, background, rotation and leaving Run all drop demand', (tester) async {
    await mount(tester);
    var touch = await tester.startGesture(tester.getCenter(strip));
    await touch.cancel();
    expect(sent.last, 0);
    touch = await tester.startGesture(tester.getCenter(strip));
    tester.binding.handleAppLifecycleStateChanged(AppLifecycleState.inactive);
    expect(sent.last, 0);
    tester.binding.handleAppLifecycleStateChanged(AppLifecycleState.resumed);
    await touch.up();
    touch = await tester.startGesture(tester.getCenter(strip));
    tester.view.physicalSize = const Size(568, 320);
    await tester.pump();
    expect(sent.last, 0);
    await touch.up();
    touch = await tester.startGesture(tester.getCenter(strip));
    await tester.tap(find.text('Explore'));
    await tester.pump(); // dispose the Run strip before advancing the heartbeat clock
    await tester.pumpAndSettle();
    expect(sent, [.5, 0, .5, 0, .5, 0, .5, 0]);
    await touch.up();
    await tester.pumpWidget(const SizedBox());
  });

  testWidgets('focus loss cancels only the owning finger and kills the lease', (tester) async {
    await mount(tester);
    final first = await tester.startGesture(tester.getCenter(strip));
    final second = await tester.startGesture(tester.getTopRight(strip) - const Offset(5, -5));
    await second.moveBy(const Offset(-25, 0));
    await second.up();
    expect(sent, [.5]);
    tester.platformDispatcher.onViewFocusChange!(ViewFocusEvent(
      viewId: tester.view.viewId,
      state: ViewFocusState.unfocused,
      direction: ViewFocusDirection.undefined,
    ));
    await first.moveBy(const Offset(80, 0));
    await tester.pump(const Duration(milliseconds: 200));
    await first.up();
    expect(sent, [.5, 0]);
    await tester.pumpWidget(const SizedBox());
  });

  testWidgets('native invalidation cancels a held gesture; stopped input ignored', (tester) async {
    await mount(tester);
    final touch = await tester.startGesture(tester.getCenter(strip));
    state.addAll({'throttleEpoch': 43, 'state': 0, 'rpm': 0.0});
    await tester.pump(const Duration(milliseconds: 75));
    await tester.pump();
    await touch.moveBy(const Offset(55, 0));
    await touch.up();
    await tester.tap(strip);
    await tester.pump(const Duration(milliseconds: 500));
    expect(sent, [.5, 0]);
    await tester.pumpWidget(const SizedBox());
  });
}
