import 'dart:io';
import 'dart:math' as math;
import 'dart:typed_data';
import 'dart:ui' as ui;

import 'package:cylinderworks/ui/engine_state.dart';
import 'package:cylinderworks/ui/pressure_trace.dart';
import 'package:flutter/material.dart';
import 'package:flutter/rendering.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';

void main() {
  test('decodes both codec representations and rejects incomplete traces', () {
    final doubles = Float64List.fromList(List.generate(145, (i) => i / 10));
    for (final data in [doubles, doubles.toList()]) {
      final state = EngineControlsState.fromMap({'pressureTrace': data});
      expect(state.pressureTrace, orderedEquals(doubles));
    }
    for (final data in [
      null,
      [],
      doubles.sublist(1),
      [...doubles, 1],
      doubles.toList()..[5] = double.nan,
      doubles.toList()..[1] = -1,
    ]) {
      expect(EngineControlsState.fromMap({'pressureTrace': data}).pressureTrace, isEmpty);
    }
    expect(EngineControlsState.fromMap({}).timeScale, 1);
    expect(EngineControlsState.fromMap({}).cameraName, 'Custom');
    expect([0, 180, 360, 540, 720].map(strokeAt), [
      'Intake', 'Compression', 'Power', 'Exhaust', 'Intake',
    ]);
  });

  testWidgets('touch, keyboard and table inspect the same complete cycle', (tester) async {
    final samples = List.generate(145, (i) => i / 10);
    Future<void> show(List<double> values) => tester.pumpWidget(
      MaterialApp(
        home: Scaffold(
          body: SizedBox(
            width: 296,
            child: PressureTrace(samples: values, compact: true, paused: true),
          ),
        ),
      ),
    );
    await show([]);
    expect(find.textContaining('Waiting for a complete'), findsOneWidget);
    await show(samples);
    expect(find.text('Last complete cycle · Frozen'), findsOneWidget);
    expect(find.text('14.40 bar abs'), findsOneWidget);
    final plot = find.byKey(const Key('pressure-plot'));
    final rect = tester.getRect(plot);
    await tester.tapAt(rect.centerLeft);
    await tester.pump();
    expect(find.text('0.00 bar abs'), findsOneWidget);
    await tester.sendKeyEvent(LogicalKeyboardKey.arrowRight);
    await tester.pump();
    expect(find.text('5° · Intake'), findsOneWidget);
    expect(find.text('0.10 bar abs'), findsOneWidget);
    await tester.dragFrom(rect.center, Offset(rect.width, 0));
    await tester.pump();
    expect(find.text('720° · Intake'), findsOneWidget);
    await tester.tap(find.byTooltip('Show samples'));
    await tester.pumpAndSettle();
    expect(find.text('720°'), findsOneWidget);
    expect(find.text('14.40'), findsOneWidget);
    await tester.tap(find.byTooltip('Show plot'));
    await tester.pumpAndSettle();
    await show([]);
    expect(plot, findsNothing);
  });

  testWidgets('rasterizes a compact pressure plot with a selected sample', (tester) async {
    // Opt in to a readable PNG for visual review; normal CI needs no font files.
    const capture = bool.fromEnvironment('CAPTURE_CHART');
    if (capture) {
      await tester.runAsync(() async {
        final root = Platform.environment['FLUTTER_ROOT'];
        final fonts = '$root/bin/cache/artifacts/material_fonts';
        for (final (family, file) in [
          ('Roboto', 'Roboto-Regular.ttf'),
          ('MaterialIcons', 'MaterialIcons-Regular.otf'),
        ]) {
          final bytes = await File('$fonts/$file').readAsBytes();
          await (FontLoader(family)..addFont(Future.value(ByteData.sublistView(bytes)))).load();
        }
      });
    }
    final key = GlobalKey();
    final samples = List.generate(145, (i) {
      final x = i * 5 - 385;
      return 1.0 + 8 * math.exp(-math.pow(x + 20, 2) / 4000) +
          25 * math.exp(-math.pow(x, 2) / 500);
    });
    await tester.pumpWidget(
      MaterialApp(
        theme: ThemeData(brightness: Brightness.dark, fontFamily: 'Roboto'),
        home: Scaffold(
          body: RepaintBoundary(
            key: key,
            child: Container(
              width: 320,
              padding: const EdgeInsets.all(12),
              color: const Color(0xff131b24),
              child: PressureTrace(samples: samples, compact: true),
            ),
          ),
        ),
      ),
    );
    await tester.tap(find.byKey(const Key('pressure-plot')));
    await tester.pumpAndSettle();
    final boundary = key.currentContext!.findRenderObject()! as RenderRepaintBoundary;
    final length = await tester.runAsync(() async {
      final image = await boundary.toImage(pixelRatio: 2);
      final png = await image.toByteData(format: ui.ImageByteFormat.png);
      image.dispose();
      if (capture) {
        await File('build/pressure_trace.png').writeAsBytes(png!.buffer.asUint8List());
      }
      return png?.lengthInBytes;
    });
    expect(length, greaterThan(1000));
  });
}
