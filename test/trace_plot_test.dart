import 'dart:collection';
import 'dart:ui' show PointerDeviceKind;

import 'package:cylinderworks/reference/trace_plot.dart';
import 'package:flutter/services.dart';
import 'package:flutter/widgets.dart';
import 'package:flutter_test/flutter_test.dart';

void main() {
  test('each pixel retains entry, both extrema in time order, and exit', () {
    final values = List<double>.filled(10001, 0);
    values[21] = 100;
    values[22] = -20;
    values[112] = -10;
    values[157] = 12;
    final indices = traceSampleIndices(values, 10000, 100);
    expect(indices.take(8), [0, 21, 22, 99, 100, 112, 157, 199]);
    expect(indices.last, 10000);
    expect(indices.length, lessThanOrEqualTo(401));
  });

  test('short traces use the shared clock and nonfinite ticks break lines', () {
    const short = [0.0, 2.0, 1.0, 1.0, 1.0, double.nan, double.nan, 3.0];
    expect(traceSampleIndices(short, 1000, 100), [0, 1, 4, 5, 7]);
    expect(traceSampleIndices([42], 0, 100), [0]);
    expect(traceSampleIndices([], 20, 100), isEmpty);
  });

  testWidgets('tap, arrows, home/end and drag inspect raw ticks without a tail', (tester) async {
    await tester.pumpWidget(_plot(a: const [10, 20], b: const [7, 8, 9, 10]));
    final rect = tester.getRect(find.byType(TracePlot));
    await tester.tapAt(rect.centerLeft + const Offset(2, 0));
    await tester.pumpAndSettle();
    expect(find.text('-0.2 s'), findsOneWidget);
    expect(find.text('10.00 rpm'), findsOneWidget);
    expect(find.text('7.00 rpm'), findsOneWidget);

    Future<void> key(LogicalKeyboardKey key) async {
      await tester.sendKeyEvent(key);
      await tester.pump();
    }

    await key(LogicalKeyboardKey.arrowRight);
    expect(find.text('20.00 rpm'), findsOneWidget);
    await key(LogicalKeyboardKey.arrowRight);
    expect(find.text('0.0 s'), findsOneWidget);
    expect(find.text('—'), findsOneWidget);
    expect(find.text('9.00 rpm'), findsOneWidget);
    await key(LogicalKeyboardKey.end);
    await key(LogicalKeyboardKey.arrowRight);
    expect(find.text('0.1 s'), findsOneWidget);
    await key(LogicalKeyboardKey.arrowLeft);
    expect(find.text('0.0 s'), findsOneWidget);
    await key(LogicalKeyboardKey.home);
    expect(find.text('-0.2 s'), findsOneWidget);
    await tester.dragFrom(rect.center, Offset(rect.width, 0));
    await tester.pump();
    expect(find.text('0.1 s'), findsOneWidget);
    expect(find.text('—'), findsOneWidget);
  });

  testWidgets('mouse hover reads both named series and hides on exit', (tester) async {
    await tester.pumpWidget(_plot(a: const [1, 2, 3], b: const [4, 5, 6]));
    final rect = tester.getRect(find.byType(TracePlot));
    final mouse = await tester.createGesture(kind: PointerDeviceKind.mouse);
    await mouse.addPointer(location: Offset.zero);
    addTearDown(mouse.removePointer);
    await mouse.moveTo(rect.center + const Offset(15, 0));
    await tester.pump();
    expect(find.text('A'), findsOneWidget);
    expect(find.text('B'), findsOneWidget);
    expect(find.text('2.00 rpm'), findsOneWidget);
    expect(find.text('5.00 rpm'), findsOneWidget);
    final first = tester.getRect(find.text('2.00 rpm'));
    final second = tester.getRect(find.text('5.00 rpm'));
    expect(first.overlaps(second), isFalse);
    expect(rect.contains(first.topLeft) && rect.contains(second.bottomRight), isTrue);
    await mouse.moveTo(Offset.zero);
    await tester.pump();
    expect(find.text('2.00 rpm'), findsNothing);
  });

  testWidgets('cursor changes use exact samples without rescanning recordings', (tester) async {
    final data = _CountingList();
    await tester.pumpWidget(_plot(a: data, cursor: 17));
    expect(data.reads, greaterThanOrEqualTo(data.length));
    final before = data.reads;
    await tester.pumpWidget(_plot(a: data, cursor: 18));
    expect(data.reads - before, lessThan(30));
    final slider = find.bySemanticsLabel('Recording comparison');
    expect(tester.getSemantics(slider).value, contains('A: 18.00 rpm'));

    await tester.pumpWidget(_plot(a: const [5], cursor: 18));
    expect(tester.getSemantics(slider).value, contains('A: 5.00 rpm'));
    await tester.pumpWidget(_plot());
    expect(find.text('No samples'), findsOneWidget);
  });
}

Widget _plot({List<double> a = const [], List<double> b = const [], int cursor = 0}) {
  return Directionality(
    textDirection: TextDirection.ltr,
    child: Center(
      child: SizedBox(
        width: 270,
        height: 220,
        child: StatefulBuilder(
          builder: (context, setState) => TracePlot(
            a: a,
            b: b,
            labelA: 'A',
            labelB: 'B',
            unit: 'rpm',
            decimals: 2,
            tickSeconds: .1,
            startSeconds: -.2,
            cursor: cursor,
            onSeek: (index) => setState(() => cursor = index),
          ),
        ),
      ),
    ),
  );
}

class _CountingList extends ListBase<double> {
  int reads = 0;

  @override
  int get length => 10001;

  @override
  double operator [](int index) {
    reads++;
    return index.toDouble();
  }

  @override
  void operator []=(int index, double value) => throw UnsupportedError('Read only');

  @override
  set length(int value) => throw UnsupportedError('Read only');
}
