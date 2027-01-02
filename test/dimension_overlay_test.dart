import 'dart:typed_data';

import 'package:cylinderworks/main.dart';
import 'package:cylinderworks/native/engine_renderer_view.dart';
import 'package:cylinderworks/ui/camera_controls.dart';
import 'package:flutter/gestures.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';

/// Minimal two-stroke host for full-screen workbench mounts.
class _Host {
  final calls = <MethodCall>[];
  final snapshot = <String, Object>{
    'engineId': 1,
    'engineAvailable': 3,
    'state': 0,
    'rpm': 0.0,
    'actualRpm': 0.0,
    'angleDeg': 0.0,
    'paused': false,
    'audioEnabled': true,
    'audioAvailable': true,
    'mechanicalIdle': true,
    'idleScrew': .5,
    'assembled': false,
    'cylinders': 2,
    'configCylinders': 2,
    'focusCylinder': 0,
    'visibleMask': 0x3f,
    'cameraPreset': 0,
    'quality': 0,
    'timeScale': 1.0,
    'pressureTrace': Float64List.fromList(List.generate(73, (i) => 1.0)),
    'caseTrace': Float64List.fromList(List.generate(73, (i) => 1.0)),
    'partAnchors': [for (var i = 0; i < 7; i++) ...[.2 + i * .08, .3]],
    'partAnchorMask': 0x7f,
  };

  Future<Object?> respond(MethodCall call) async {
    if (call.method != 'getControls') calls.add(call);
    final args = call.arguments;
    switch (call.method) {
      case 'getWorkshop':
        return '';
      case 'saveWorkshop':
        return true;
      case 'benchCommand':
        return '{"ok":true}';
      case 'setCameraPreset':
        snapshot['cameraPreset'] = args['preset'] as int;
      case 'setPaused':
        snapshot['paused'] = args['paused'] as bool;
    }
    return snapshot;
  }
}

Future<_Host> _mountScreen(
  WidgetTester tester, {
  bool workbench = true,
  Size size = const Size(900, 600),
}) async {
  final host = _Host();
  const controls = MethodChannel('engine/controls');
  const diagnostics = MethodChannel('engine/diagnostics');
  final messenger = tester.binding.defaultBinaryMessenger;
  messenger.setMockMethodCallHandler(controls, host.respond);
  messenger.setMockMethodCallHandler(diagnostics, (call) async {
    if (call.method == 'getTextureId') return 1;
    return {'fps': 60.0, 'eglReady': true};
  });
  addTearDown(() {
    messenger.setMockMethodCallHandler(controls, null);
    messenger.setMockMethodCallHandler(diagnostics, null);
    tester.view.resetPhysicalSize();
    tester.view.resetDevicePixelRatio();
  });
  tester.view.devicePixelRatio = 1;
  tester.view.physicalSize = size;
  await tester.pumpWidget(MainApp(initialWorkbench: workbench));
  await tester.pumpAndSettle();
  return host;
}

void _pick(WidgetTester tester, int raw) {
  tester.widget<EngineRendererView>(find.byType(EngineRendererView))
      .onPartPicked!(raw);
}

void main() {
  group('DimensionOverlay painter', () {
    Future<void> pumpOverlay(
      WidgetTester tester, {
      required List<double> endpoints,
      required double valueMm,
      bool valid = true,
      Size size = const Size(400, 300),
    }) => tester.pumpWidget(MaterialApp(
          home: Scaffold(
            body: Center(
              child: SizedBox(
                width: size.width,
                height: size.height,
                child: DimensionOverlay(
                    endpoints: endpoints, valueMm: valueMm, valid: valid),
              ),
            ),
          ),
        ));

    testWidgets('paints extension lines, dimension and ticks when valid',
        (tester) async {
      await pumpOverlay(tester, endpoints: [.3, .4, .6, .4], valueMm: .25);
      expect(
        find.descendant(
            of: find.byType(DimensionOverlay),
            matching: find.byType(CustomPaint)),
        findsOneWidget,
      );
      // Two extension lines, the dimension line and two end ticks, then the
      // two cut-face dots and the label plate (fill + border).
      expect(
        find.byType(DimensionOverlay),
        paints
          ..line()
          ..line()
          ..line()
          ..line()
          ..line()
          ..circle()
          ..circle()
          ..rrect()
          ..rrect(),
      );
      expect(tester.takeException(), isNull);
    });

    testWidgets('exposes the measured value as accessible semantics',
        (tester) async {
      await pumpOverlay(tester, endpoints: [.3, .4, .6, .4], valueMm: .25);
      final semantics =
          tester.getSemantics(find.byKey(const Key('dimension-overlay-label')));
      expect(semantics.label, 'Ring end gap 0.250 mm');
    });

    testWidgets('label keeps three decimals', (tester) async {
      await pumpOverlay(tester, endpoints: [.3, .4, .6, .4], valueMm: .1);
      expect(
        tester
            .getSemantics(find.byKey(const Key('dimension-overlay-label')))
            .label,
        'Ring end gap 0.100 mm',
      );
      await pumpOverlay(tester, endpoints: [.3, .4, .6, .4], valueMm: 12.3456);
      expect(
        tester
            .getSemantics(find.byKey(const Key('dimension-overlay-label')))
            .label,
        'Ring end gap 12.346 mm',
      );
    });

    testWidgets('hides when dimValid is false or endpoints are malformed',
        (tester) async {
      for (final (endpoints, valid) in <(List<double>, bool)>[
        ([.3, .4, .6, .4], false),
        ([.3, .4, .6], true),
        ([.3, .4, double.nan, .4], true),
        ([], true),
      ]) {
        await pumpOverlay(tester,
            endpoints: endpoints, valueMm: .25, valid: valid);
        expect(
          find.descendant(
              of: find.byType(DimensionOverlay),
              matching: find.byType(CustomPaint)),
          findsNothing,
          reason: '$endpoints valid=$valid',
        );
        expect(find.byKey(const Key('dimension-overlay-label')), findsNothing);
        expect(tester.takeException(), isNull);
      }
    });

    testWidgets('never clips near edges or on tiny surfaces', (tester) async {
      for (final size in [const Size(400, 300), const Size(60, 40)]) {
        await pumpOverlay(tester,
            endpoints: [.02, .03, .98, .97], valueMm: .312, size: size);
        expect(tester.takeException(), isNull, reason: '$size');
        expect(find.byKey(const Key('dimension-overlay-label')), findsOneWidget);
      }
      // Degenerate projection draws nothing but must not throw.
      await pumpOverlay(tester, endpoints: [.5, .5, .5, .5], valueMm: .25);
      expect(tester.takeException(), isNull);
    });
  });

  group('Workbench chrome', () {
    testWidgets('camera tools auto-hide after idle and wake on pointer move',
        (tester) async {
      await _mountScreen(tester);
      final camera = find.byType(CameraControls);
      expect(camera, findsOneWidget);
      double opacity() => tester
          .widget<AnimatedOpacity>(
              find.ancestor(of: camera, matching: find.byType(AnimatedOpacity)))
          .opacity;
      expect(opacity(), 1);
      await tester.pump(const Duration(milliseconds: 2600));
      await tester.pumpAndSettle();
      expect(opacity(), 0);
      // Framing stays available while the strip is faded.
      expect(find.byKey(const Key('workbench-whole')).hitTestable(), findsOneWidget);
      expect(
          find.byKey(const Key('workbench-reframe')).hitTestable(), findsOneWidget);
      final mouse = await tester.createGesture(kind: PointerDeviceKind.mouse);
      await mouse.addPointer(location: const Offset(450, 200));
      addTearDown(mouse.removePointer);
      await mouse.moveTo(const Offset(460, 210));
      await tester.pumpAndSettle();
      expect(opacity(), 1);
      await tester.pumpWidget(const SizedBox.shrink());
    });

    testWidgets('console mode never hides the camera tools', (tester) async {
      await _mountScreen(tester, workbench: false);
      final camera = find.byType(CameraControls);
      expect(camera, findsOneWidget);
      expect(
        find.ancestor(of: camera, matching: find.byType(AnimatedOpacity)),
        findsNothing,
      );
      await tester.pump(const Duration(seconds: 3));
      await tester.pumpAndSettle();
      for (final name in ['Zoom in', 'Zoom out', 'Reset view', 'Move assembly']) {
        expect(find.byTooltip(name).hitTestable(), findsOneWidget, reason: name);
      }
      await tester.pumpWidget(const SizedBox.shrink());
    });

    testWidgets('no dimension overlay outside the repair macro', (tester) async {
      await _mountScreen(tester);
      expect(find.byType(DimensionOverlay), findsNothing);
      await tester.pumpWidget(const SizedBox.shrink());
    });

    testWidgets('repair macro shows the ring dimension only while dimValid',
        (tester) async {
      final host = await _mountScreen(tester);
      host.snapshot.addAll({
        'dimValid': true,
        'dimEndpoints': [.42, .38, .5, .38],
        'dimValueMm': .312,
        'selectedPart': 2,
        'selectedCylinder': 0,
        'selectionGroupMask': 0,
      });
      await tester.pump(const Duration(milliseconds: 100));
      await tester.pumpAndSettle();
      // Valid data alone is not enough: the gap must be exposed by repair.
      expect(find.byType(DimensionOverlay), findsNothing);
      await tester.tap(find.byKey(const Key('workbench-open-repair')));
      await tester.pumpAndSettle();
      expect(find.byType(DimensionOverlay), findsOneWidget);
      expect(
        tester
            .getSemantics(find.byKey(const Key('dimension-overlay-label')))
            .label,
        'Ring end gap 0.312 mm',
      );
      host.snapshot['dimValid'] = false;
      await tester.pump(const Duration(milliseconds: 100));
      await tester.pumpAndSettle();
      expect(find.byType(DimensionOverlay), findsNothing);
      await tester.pumpWidget(const SizedBox.shrink());
    });
  });

  group('Selection bridge', () {
    testWidgets('pick sends setSelection and dismiss clears it', (tester) async {
      final host = await _mountScreen(tester);
      host.calls.clear();
      _pick(tester, 202); // piston on cylinder 2
      await tester.pumpAndSettle();
      final selections =
          host.calls.where((c) => c.method == 'setSelection').toList();
      expect(selections, isNotEmpty);
      expect(selections.last.arguments, {'part': 2, 'cylinder': 1, 'group': 0});
      // Group-aware part card: name, role and assembly context.
      expect(find.text('Piston'), findsOneWidget);
      expect(find.textContaining('Assembly · Two-stroke'), findsOneWidget);
      await tester.tap(find.byTooltip('Dismiss'));
      await tester.pumpAndSettle();
      expect(
        host.calls.where((c) => c.method == 'setSelection').last.arguments,
        {'part': -1, 'cylinder': 0, 'group': 0},
      );
      expect(find.textContaining('Assembly · Two-stroke'), findsNothing);
      await tester.pumpWidget(const SizedBox.shrink());
    });

    testWidgets('frame bar reframes the selection and the whole engine',
        (tester) async {
      final host = await _mountScreen(tester);
      host.calls.clear();
      await tester.tap(find.byKey(const Key('workbench-whole')));
      await tester.pumpAndSettle();
      expect(host.calls.last.method, 'resetCamera');
      // Without a selection, reframe falls back to the whole engine.
      await tester.tap(find.byKey(const Key('workbench-reframe')));
      await tester.pumpAndSettle();
      expect(host.calls.last.method, 'resetCamera');
      _pick(tester, 202);
      await tester.pumpAndSettle();
      host.calls.clear();
      await tester.tap(find.byKey(const Key('workbench-reframe')));
      await tester.pumpAndSettle();
      expect(host.calls.last.method, 'setCameraPreset');
      expect(host.calls.last.arguments, {'preset': 1}); // chamber framing
      await tester.pumpWidget(const SizedBox.shrink());
    });
  });
}