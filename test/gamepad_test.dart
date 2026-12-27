import 'package:cylinderworks/ui/gamepad.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';

void main() {
  const pad = MethodChannel('engine/gamepad');
  const engine = MethodChannel('engine/controls');
  final calls = <MethodCall>[];
  final actions = <String>[];
  String? saved;

  setUp(() {
    calls.clear();
    actions.clear();
    saved = null;
    final messenger =
        TestDefaultBinaryMessengerBinding.instance.defaultBinaryMessenger;
    messenger.setMockMethodCallHandler(pad, (call) async {
      if (call.method == 'open') return {'generation': 7, 'bindings': saved};
      expect(call.method, 'save');
      saved = call.arguments as String;
      return true;
    });
    messenger.setMockMethodCallHandler(engine, (call) async {
      calls.add(call);
      return null;
    });
  });

  Future<void> show(
    WidgetTester tester, {
    int epoch = 12,
    bool pulling = false,
    bool running = true,
  }) async {
    await tester.pumpWidget(
      MaterialApp(
        home: Scaffold(
          body: GamepadControls(
            connected: true,
            epoch: epoch,
            pulling: pulling,
            paused: false,
            running: running,
            onStartStop: () => actions.add('start'),
            onPause: () => actions.add('pause'),
            onCamera: () => actions.add('camera'),
            onAudio: () => actions.add('sound'),
            child: const Column(
              children: [GamepadSettingsButton(), TextField()],
            ),
          ),
        ),
      ),
    );
    await tester.pump();
  }

  Future<void> event(WidgetTester tester, String method, Object args) async {
    await tester.binding.defaultBinaryMessenger.handlePlatformMessage(
      pad.name,
      pad.codec.encodeMethodCall(MethodCall(method, args)),
      (_) {},
    );
    await tester.pump();
  }

  Future<void> input(
    WidgetTester tester,
    Map<String, double> buttons, {
    int generation = 7,
    int age = 0,
  }) => event(tester, 'input', {
    'generation': generation,
    'buttons': buttons,
    'sent': DateTime.now().millisecondsSinceEpoch - age,
  });

  testWidgets('proportional pedals renew, release and fence off late packets', (
    tester,
  ) async {
    await show(tester);
    await input(tester, {'R2': .43, 'L2': .25});
    expect(calls.map((c) => c.method), ['setThrottle', 'setBrake']);
    expect(calls.first.arguments, containsPair('demand', .43));
    expect(calls.first.arguments, containsPair('epoch', 12));
    expect(calls.last.arguments, containsPair('nm', 4.0));
    await tester.pump(const Duration(milliseconds: 105));
    expect(calls.length, 4);
    await event(tester, 'cancel', 8);
    expect(calls[4].arguments['demand'], 0);
    expect(calls[5].arguments['nm'], 0);
    await input(tester, {'R2': 1});
    await input(tester, {'A': 1}, generation: 8, age: 950);
    await tester.pump(const Duration(seconds: 1));
    expect(calls.length, 6);
    expect(actions, isEmpty);
    await input(tester, {'R2': .3}, generation: 8);
    await tester.pump(const Duration(milliseconds: 355));
    expect(calls.last.arguments['demand'], 0);
    final n = calls.length;
    await input(tester, {'R2': .42}, generation: 8);
    expect(calls.length, n);
  });

  testWidgets('manual controls do not leak across epochs, touch or pulls', (
    tester,
  ) async {
    await show(tester);
    await input(tester, {'R2': .2});
    await show(tester, epoch: 13);
    expect(calls.last.arguments['epoch'], 12);
    expect(calls.last.arguments['demand'], 0);
    calls.clear();
    await input(tester, {'R2': .7});
    await show(tester, pulling: true);
    await input(tester, {'L2': 1, 'A': 1, 'START': 1});
    await show(tester);
    await input(tester, {'L2': .4});
    await input(tester, {});
    expect(actions, isEmpty);
    expect(calls, isEmpty);
    final touch = await tester.startGesture(
      tester.getCenter(find.byType(TextField)),
    );
    await input(tester, {'R2': .6});
    await touch.cancel();
    await input(tester, {'R2': .9});
    expect(calls, isEmpty);
    await input(tester, {});
    await input(tester, {'R2': .6});
    expect(calls.single.arguments['demand'], .6);
    await input(tester, {});
    expect(calls.last.arguments['demand'], 0);
  });

  testWidgets(
    'keyboard shortcuts are momentary and preserve text and navigation',
    (tester) async {
      await show(tester);
      await tester.sendKeyDownEvent(LogicalKeyboardKey.keyE);
      await tester.sendKeyRepeatEvent(LogicalKeyboardKey.keyE);
      await tester.sendKeyUpEvent(LogicalKeyboardKey.keyE);
      await tester.sendKeyEvent(LogicalKeyboardKey.keyC);
      await tester.sendKeyEvent(LogicalKeyboardKey.keyM);
      await tester.sendKeyEvent(LogicalKeyboardKey.keyP);
      expect(actions, ['start', 'camera', 'sound', 'pause']);
      await tester.sendKeyDownEvent(LogicalKeyboardKey.keyW);
      await tester.sendKeyDownEvent(LogicalKeyboardKey.keyS);
      expect(calls.first.arguments['demand'], 1);
      expect(calls.last.arguments['nm'], 16);
      tester.binding.handleAppLifecycleStateChanged(AppLifecycleState.inactive);
      expect(calls[2].arguments['demand'], 0);
      expect(calls[3].arguments['nm'], 0);
      tester.binding.handleAppLifecycleStateChanged(AppLifecycleState.resumed);
      await tester.sendKeyUpEvent(LogicalKeyboardKey.keyW);
      await tester.sendKeyUpEvent(LogicalKeyboardKey.keyS);
      await tester.tap(find.byType(TextField));
      await tester.pump();
      await tester.sendKeyEvent(LogicalKeyboardKey.keyW);
      await tester.sendKeyEvent(LogicalKeyboardKey.keyE);
      await tester.sendKeyEvent(LogicalKeyboardKey.arrowRight);
      expect(calls.length, 4);
      expect(actions.length, 4);
    },
  );

  testWidgets(
    'compact dialog captures without firing, swaps, saves and reloads',
    (tester) async {
      await tester.binding.setSurfaceSize(const Size(320, 290));
      addTearDown(() => tester.binding.setSurfaceSize(null));
      await show(tester);
      await tester.tap(find.byTooltip('Controller & keyboard'));
      await tester.pumpAndSettle();
      await tester.tap(find.byKey(const Key('throttle-key')));
      await tester.sendKeyEvent(LogicalKeyboardKey.keyS);
      await tester.pump();
      await tester.tap(find.byKey(const Key('brake-pad')));
      await input(tester, {'A': 1});
      await input(tester, {});
      expect(calls, isEmpty);
      expect(actions, isEmpty);
      await tester.tap(find.text('Save'));
      await tester.pumpAndSettle();
      expect(saved, isNotNull);
      await tester.pumpWidget(const SizedBox.shrink());
      await show(tester);
      await tester.sendKeyEvent(LogicalKeyboardKey.keyS);
      await input(tester, {'A': 1});
      expect(calls.map((c) => c.method), [
        'setThrottle',
        'setThrottle',
        'setBrake',
      ]);
      await input(tester, {'L2': .4});
      await input(tester, {'L2': .8});
      expect(actions, ['start']);
      await input(tester, {});
    },
  );
}
