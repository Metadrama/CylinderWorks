import 'dart:async';
import 'dart:convert';

import 'package:cylinderworks/rebuild/repair.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';

const _channel = MethodChannel('engine/controls');
final _primary = find.byKey(const Key('repair-primary'));

Map<String, dynamic> _reading(int cylinder, {bool fitted = false}) => {
  'ok': true,
  'valid': true,
  'focusCylinder': cylinder,
  'motoringRpm': 300,
  'compressionBar': fitted ? 7.69 : 3.27,
  'leakDownPct': fitted ? 2.8 : 46.1,
  'ringLeakPct': fitted ? 2.4 : 45.7,
  'headGasketLeakPct': 0.4,
  'coldRingGapMm': fitted ? 0.312 : 1.878,
  'liveRingGapMm': 0.166,
  'ringNominalBoreMm': fitted ? 54.5 : 54,
};

class _Bench {
  final commands = <Map<String, dynamic>>[];
  final jobs = <bool>[];
  final targets = <int>[];
  int closed = 0;
  bool fitted = false;
  Future<Map<String, dynamic>>? nextReply;

  _Bench() {
    final messenger = TestDefaultBinaryMessengerBinding.instance.defaultBinaryMessenger;
    messenger.setMockMethodCallHandler(_channel, (call) async {
      expect(call.method, 'benchCommand');
      final command = jsonDecode(call.arguments['json']) as Map<String, dynamic>;
      commands.add(command);
      final reply = nextReply;
      nextReply = null;
      if (reply != null) return jsonEncode(await reply);
      if (command['op'] == 'fit') {
        fitted = true;
        return '{"ok":true,"coldRingGapMm":0.312}';
      }
      if (command['op'] == 'test') {
        return jsonEncode(_reading(command['cylinder'], fitted: fitted));
      }
      return '{"ok":true}';
    });
    addTearDown(() => messenger.setMockMethodCallHandler(_channel, null));
  }

  Future<void> show(
    WidgetTester tester, {
    int cylinder = 2,
    bool canService = true,
    double scale = 1,
    double height = 258,
  }) async {
    await tester.pumpWidget(
      MaterialApp(
        home: MediaQuery(
          data: MediaQueryData(textScaler: TextScaler.linear(scale)),
          child: Center(
            child: SizedBox(
              width: 284,
              height: height,
              child: RepairInspector(
                canService: canService,
                cylinder: cylinder,
                onFocus: targets.add,
                onJobChanged: jobs.add,
                onClose: () => closed++,
              ),
            ),
          ),
        ),
      ),
    );
    await tester.pumpAndSettle();
  }
}

Future<void> _tap(WidgetTester tester, [String? label]) async {
  final button = label == null ? _primary : find.text(label);
  await tester.ensureVisible(button);
  await tester.tap(button);
  await tester.pumpAndSettle();
}

void main() {
  testWidgets('practice guides teardown and retest with measured values', (tester) async {
    final bench = _Bench();
    await bench.show(tester);
    await _tap(tester, 'Start practice');
    expect(bench.jobs, [true]);
    await _tap(tester, 'Run tests');
    expect(find.textContaining('45.7%'), findsOneWidget);
    expect(find.textContaining('3.27 bar'), findsOneWidget);
    expect(find.textContaining('0.166'), findsNothing);
    final footer = tester.getBottomLeft(_primary);
    await tester.drag(find.byType(SingleChildScrollView), const Offset(0, -140));
    await tester.pumpAndSettle();
    expect(tester.getBottomLeft(_primary), footer);
    await _tap(tester, 'Remove head');
    await _tap(tester, 'Lift barrel');
    await _tap(tester, 'Inspect gap');
    expect(find.textContaining('1.878 mm'), findsOneWidget);
    await _tap(tester, 'Fit matching rings');
    expect(find.textContaining('1.878 mm'), findsNothing);
    expect(find.text('Cold end gap: 0.312 mm'), findsOneWidget);
    await _tap(tester, 'Seat rings');
    await _tap(tester, 'Refit barrel');
    await _tap(tester, 'Refit head');
    await _tap(tester, 'Repeat tests');
    expect(find.textContaining('3.27 bar → 7.69 bar'), findsOneWidget);
    expect(find.textContaining('46.1% → 2.8%'), findsOneWidget);
    expect(find.textContaining('1.878 mm → 0.312 mm'), findsOneWidget);
    expect(find.textContaining('Simulated'), findsOneWidget);
    await _tap(tester, 'Finish practice');
    expect(bench.commands.map((c) => c['stage'] ?? c['op']), [
      'practice', 'test', 1, 2, 3, 'fit', 2, 1, 0, 'test', 'finish',
    ]);
    expect(bench.commands.every((c) => c['cylinder'] == 0), isTrue);
    expect(bench.targets, [1, 10, 14, 18, 18, 16, 14, 1]);
    expect(bench.jobs, [true, false]);
    expect(bench.closed, 1);
    expect(find.textContaining('7.69 bar'), findsNothing);
  });

  testWidgets('selected cylinder, invalid tests, save failure and retry', (tester) async {
    final bench = _Bench();
    await bench.show(tester);
    await _tap(tester, 'Cylinder 3');
    await _tap(tester, 'Start repair');
    expect(bench.commands.single, {'op': 'beginRepair', 'cylinder': 2});
    for (final reply in [
      {..._reading(2), 'valid': false},
      _reading(0),
      {..._reading(2), 'compressionBar': null},
    ]) {
      bench.nextReply = Future.value(reply);
      await _tap(tester, 'Run tests');
      expect(find.textContaining('3.27 bar'), findsNothing);
      expect(find.text('Remove head'), findsNothing);
    }
    bench.nextReply = Future.value({
      ..._reading(2), 'ringLeakPct': 0.4, 'headGasketLeakPct': 45.7,
    });
    await _tap(tester);
    expect(find.textContaining('More air escapes at the head gasket'), findsOneWidget);
    for (var i = 0; i < 7; i++) {
      await _tap(tester);
    }
    bench.nextReply = Future.value({'ok': false, 'error': 'Engine locked'});
    await _tap(tester, 'Repeat tests');
    expect(find.text('Engine locked'), findsOneWidget);
    expect(find.text('Save repair'), findsNothing);
    bench.nextReply = Future.value(_reading(2));
    await _tap(tester, 'Repeat tests');
    expect(find.textContaining('Higher compression'), findsNothing);
    bench.nextReply = Future.value({'ok': false, 'error': 'Disk full'});
    await _tap(tester, 'Save repair');
    expect(find.text('Disk full'), findsOneWidget);
    expect(bench.closed, 0);
    expect(bench.jobs, [true]);
    await _tap(tester, 'Save repair');
    expect(bench.commands.last['op'], 'finish');
    expect(bench.commands.every((c) => c['cylinder'] == 2), isTrue);
    expect(bench.jobs, [true, false]);
    expect(bench.closed, 1);
  });

  testWidgets('service lock, pending command and stale cylinder require cancel', (tester) async {
    final bench = _Bench();
    await bench.show(tester, canService: false);
    await _tap(tester);
    expect(bench.commands, isEmpty);
    await bench.show(tester);
    await _tap(tester, 'Cylinder 3');
    await _tap(tester);
    final pending = Completer<Map<String, dynamic>>();
    bench.nextReply = pending.future;
    await tester.tap(_primary);
    await tester.pump();
    await tester.tap(_primary);
    await tester.pump();
    expect(bench.commands.length, 2);
    await bench.show(tester, cylinder: 1);
    pending.complete(_reading(2));
    await tester.pumpAndSettle();
    expect(find.textContaining('Cancel and start a new job'), findsOneWidget);
    expect(find.textContaining('3.27 bar'), findsNothing);
    await _tap(tester);
    expect(bench.commands.length, 2);
    await _tap(tester, 'Cancel');
    expect(bench.commands.last, {'op': 'cancel', 'cylinder': 2});
    expect(bench.jobs, [true, false]);
    expect(bench.closed, 1);
  });

  testWidgets('large text and a short phone panel keep every action reachable', (tester) async {
    final bench = _Bench();
    await bench.show(tester, scale: 2, height: 234);
    for (var i = 0; i < 11; i++) {
      await _tap(tester);
      expect(tester.takeException(), isNull);
    }
    expect(bench.closed, 1);
    await bench.show(tester, scale: 2, height: 126);
    await _tap(tester);
    final cancel = find.byTooltip('Cancel');
    await tester.ensureVisible(cancel);
    await tester.tap(cancel);
    await tester.pumpAndSettle();
    expect(bench.commands.last['op'], 'cancel');
  });
}
