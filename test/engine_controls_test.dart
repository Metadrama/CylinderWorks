import 'package:cylinderworks/ui/engine_controls.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';

void main() {
  testWidgets('Phone dock starts at 1200, previews, cuts and selects a fault', (
    tester,
  ) async {
    const channel = MethodChannel('engine/controls');
    final messenger = tester.binding.defaultBinaryMessenger;
    final snapshot = <String, Object>{'rpm': 0.0, 'state': 0, 'fault': 0};
    messenger.setMockMethodCallHandler(channel, (call) async {
      switch (call.method) {
        case 'setRpm':
          final rpm = call.arguments['rpm'] as double;
          snapshot['rpm'] = rpm;
          snapshot['state'] = rpm > 0 ? 1 : 0;
        case 'setPaused':
          snapshot['paused'] = call.arguments['paused'] as bool;
        case 'setFault':
          snapshot['fault'] = call.arguments['fault'] as int;
      }
      return snapshot;
    });
    addTearDown(() => messenger.setMockMethodCallHandler(channel, null));
    await tester.pumpWidget(
      const MaterialApp(
        home: Scaffold(
          body: SizedBox(
            width: 320,
            height: 300,
            child: EngineControlsPanel(compact: true),
          ),
        ),
      ),
    );
    await tester.pumpAndSettle();
    expect(find.text('Stopped'), findsOneWidget);
    await tester.tap(find.text('Start'));
    await tester.pumpAndSettle();
    expect(snapshot['rpm'], 1200);
    expect(find.text('Cranking'), findsOneWidget);
    await tester.tap(find.text('Pause'));
    await tester.pumpAndSettle();
    expect(find.text('Pose'), findsOneWidget);
    expect(tester.widget<Slider>(find.byType(Slider).last).max, 720);
    await tester.tap(find.text('Stop'));
    await tester.pumpAndSettle();
    expect(snapshot['rpm'], 0);
    expect(snapshot['paused'], false);
    await tester.ensureVisible(find.text('Fault: Healthy'));
    await tester.tap(find.text('Fault: Healthy'));
    await tester.pumpAndSettle();
    await tester.tap(find.text('No spark').last);
    await tester.pumpAndSettle();
    expect(snapshot['fault'], 2);
    await tester.pumpWidget(const SizedBox.shrink());
  });
}
