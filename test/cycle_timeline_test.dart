import 'package:cylinderworks/ui/cycle_timeline.dart';
import 'package:cylinderworks/ui/engine_state.dart';
import 'package:cylinderworks/ui/workshop.dart';
import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';

void main() {
  group('buildTimelineLanes', () {
    test('2T lanes reflect real port timings and advance', () {
      const state = EngineControlsState(
        engineId: 1,
        cycleDeg: 360,
        configExhaustTiming: 100,
        configTransferTiming: 122,
        focusedAngleDeg: 110,
      );
      final lanes = buildTimelineLanes(state);
      expect(lanes.map((l) => l.id).toList(), [
        'spark',
        'power',
        'exhaust',
        'transfer',
        'reed',
        'comp',
      ]);
      // Exhaust blowdown starts at EPO (100°) and meets transfer at TPO (122°).
      final exhaust = lanes.firstWhere((l) => l.id == 'exhaust');
      expect(exhaust.blocks[0].startDeg, 100);
      expect(exhaust.blocks[0].endDeg, 122);
      expect(exhaust.blocks[1].endDeg, 260); // 360 - 100
      // Transfer runs 122°..238°.
      final transfer = lanes.firstWhere((l) => l.id == 'transfer');
      expect(transfer.blocks[0].startDeg, 122);
      expect(transfer.blocks[0].endDeg, 238);
      // Blowdown block contains 110°, transfer does not.
      expect(exhaust.blocks[0].contains(110, 360), isTrue);
      expect(transfer.blocks[0].contains(110, 360), isFalse);
    });

    test('4T lanes span 720 degrees with valve overlap around 360 TDC', () {
      const state = EngineControlsState(
        engineId: 0,
        cycleDeg: 720,
        angleDeg: 360,
      );
      final lanes = buildTimelineLanes(state);
      expect(lanes.map((l) => l.id).toList(), [
        'spark',
        'power',
        'exhaust',
        'intake',
        'comp',
      ]);
      final exhaust = lanes.firstWhere((l) => l.id == 'exhaust');
      final intake = lanes.firstWhere((l) => l.id == 'intake');
      // Both exhaust and intake valves are open at 360° overlap TDC.
      expect(exhaust.blocks.first.contains(360, 720), isTrue);
      expect(intake.blocks.first.contains(360, 720), isTrue);
    });
  });

  group('CycleTimelineRoll widget', () {
    testWidgets('renders 2T roll, speed pills, and scrubs when paused',
        (tester) async {
      double? scrubbed;
      double? speed;
      const state = EngineControlsState(
        engineId: 1,
        cycleDeg: 360,
        paused: true,
        focusedAngleDeg: 45,
        timeScale: 1.0,
      );

      await tester.pumpWidget(
        MaterialApp(
          home: Scaffold(
            body: Center(
              child: SizedBox(
                width: 360,
                child: CycleTimelineRoll(
                  state: state,
                  tune: const EngineTuneValues(),
                  compact: true,
                  onScrubAngle: (deg) => scrubbed = deg,
                  onSetTimeScale: (s) => speed = s,
                ),
              ),
            ),
          ),
        ),
      );

      expect(find.byKey(const Key('cycle-timeline-roll')), findsOneWidget);
      expect(find.text('2T TIMING'), findsOneWidget);

      // Tap slow-mo pill (1/10x)
      await tester.tap(find.byKey(const Key('timeline-speed-⅒×')));
      expect(speed, 0.1);

      // Tap on canvas while paused -> scrubs angle
      await tester.tap(find.byKey(const Key('cycle-timeline-canvas')));
      expect(scrubbed, isNotNull);
      expect(scrubbed!, inInclusiveRange(0.0, 360.0));
    });

    testWidgets('renders multi-cylinder 2T without overflow on narrow phone',
        (tester) async {
      const state = EngineControlsState(
        engineId: 1,
        cycleDeg: 360,
        cylinders: 3,
        focusCylinder: 0,
        focusedAngleDeg: 120,
      );

      await tester.pumpWidget(
        const MaterialApp(
          home: Scaffold(
            body: Center(
              child: SizedBox(
                width: 340,
                child: CycleTimelineRoll(state: state, compact: false),
              ),
            ),
          ),
        ),
      );

      expect(find.byKey(const Key('cycle-timeline-roll')), findsOneWidget);
      expect(tester.takeException(), isNull);
    });
  });
}
