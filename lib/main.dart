import 'dart:math' as math;

import 'package:flutter/material.dart';

import 'native/engine_renderer_bindings.dart';
import 'native/engine_renderer_view.dart';
import 'ui/camera_controls.dart';
import 'ui/console_companion.dart';
import 'ui/engine_controls.dart';
import 'ui/instruments.dart';

void main() {
  WidgetsFlutterBinding.ensureInitialized();
  EngineRendererBindings.instance.loadIfNeeded();
  runApp(const MainApp());
}

class MainApp extends StatelessWidget {
  const MainApp({super.key});

  @override
  Widget build(BuildContext context) {
    return MaterialApp(
      title: 'CylinderWorks',
      debugShowCheckedModeBanner: false,
      theme: ThemeData(
        colorScheme: const ColorScheme.dark(
          surface: InkTone.panel, primary: InkTone.accent, onPrimary: InkTone.bed,
          secondary: InkTone.ink, secondaryContainer: InkTone.selected,
          surfaceTint: Colors.transparent, outline: InkTone.edge,
        ),
        scaffoldBackgroundColor: InkTone.bed,
        dividerColor: InkTone.edge,
        dividerTheme: const DividerThemeData(color: InkTone.edge, thickness: 1),
        splashFactory: NoSplash.splashFactory,
        visualDensity: VisualDensity.compact,
        sliderTheme: SliderThemeData(
          trackHeight: 2, overlayShape: SliderComponentShape.noOverlay,
          thumbShape: const RoundSliderThumbShape(enabledThumbRadius: 6, elevation: 0, pressedElevation: 0),
          inactiveTrackColor: InkTone.edge,
        ),
        filledButtonTheme: FilledButtonThemeData(style: FilledButton.styleFrom(
          shape: keyShape, elevation: 0, foregroundColor: InkTone.bed, backgroundColor: InkTone.ink)),
        outlinedButtonTheme: OutlinedButtonThemeData(style: OutlinedButton.styleFrom(shape: keyShape)),
        textButtonTheme: TextButtonThemeData(style: TextButton.styleFrom(shape: keyShape)),
        dialogTheme: const DialogThemeData(shape: keyShape, elevation: 0, backgroundColor: InkTone.panel),
        chipTheme: const ChipThemeData(
          shape: keyShape, side: BorderSide(color: InkTone.edge),
          selectedColor: InkTone.selected, checkmarkColor: InkTone.accent,
          padding: EdgeInsets.symmetric(horizontal: 2), labelStyle: TextStyle(fontSize: 12),
        ),
      ),
      home: const EngineRendererScreen(),
    );
  }
}

class EngineRendererScreen extends StatefulWidget {
  const EngineRendererScreen({super.key});

  @override
  State<EngineRendererScreen> createState() => _EngineRendererScreenState();
}

class _EngineRendererScreenState extends State<EngineRendererScreen> {
  bool _expanded = false;
  final _monitor = ValueNotifier<ConsoleSnapshot?>(null);
  final _selectedPart = ValueNotifier<int?>(null);
  final _partLabels = ValueNotifier<bool>(false);

  @override
  void dispose() {
    _monitor.dispose();
    _selectedPart.dispose();
    _partLabels.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      // Numeric entry uses a scrollable dialog. Keep the native camera stable
      // while its keyboard is visible, even on short landscape phones.
      resizeToAvoidBottomInset: false,
      body: SafeArea(
        child: LayoutBuilder(
          builder: (context, constraints) {
            final width = constraints.maxWidth;
            final height = constraints.maxHeight;
            final docked = width < 480 || (width < 720 && height > width);
            final wide = width >= 1180 && height >= 560;
            final companion = wide ? (width * .245).clamp(280.0, 360.0) : 0.0;
            final rail = docked ? 0.0 : (width * (wide ? .32 : .44)).clamp(280.0, 448.0);
            final landing = (height * .46).clamp(272.0, 380.0);
            final dock = !docked ? 0.0 : _expanded ? math.max(landing, height * .71) : landing;
            final bottom = math.min(dock, math.max(0.0, height - 64));
            final shortView = height - bottom < 212;

            // Keep both renderer and controls at stable stack indices. Only
            // report the unobscured rectangle to the native camera.
            return Stack(children: [
              Positioned.fill(left: companion, right: rail, bottom: bottom,
                child: const EngineRendererView()),
              Positioned(left: companion, top: 0, right: rail, bottom: bottom,
                child: _PartLabelOverlay(
                  monitor: _monitor,
                  labels: _partLabels,
                  selected: _selectedPart,
                )),
              Positioned(right: 0, bottom: 0, width: docked ? width : rail,
                height: docked ? bottom : height,
                child: EngineControlsPanel(
                  compact: docked, expanded: docked && _expanded,
                  selectedPart: _selectedPart,
                  partLabels: _partLabels,
                  onSnapshot: (snapshot) => _monitor.value = snapshot,
                  onToggleSize: docked ? () => setState(() => _expanded = !_expanded) : null,
                )),
              if (height - bottom >= 128 && width - rail - companion >= 220)
                Positioned(top: 10, left: companion + 10, right: rail + 10,
                  child: IgnorePointer(child: ValueListenableBuilder<ConsoleSnapshot?>(
                    valueListenable: _monitor,
                    builder: (context, data, _) => Row(children: [
                      const Expanded(child: Text('CylinderWorks', maxLines: 1, overflow: TextOverflow.ellipsis,
                        style: TextStyle(color: InkTone.ink, fontWeight: FontWeight.w700, fontSize: 14))),
                      if (data != null)
                        Expanded(child: FittedBox(alignment: Alignment.centerRight, fit: BoxFit.scaleDown, child: Text(
                          _titleTag(data),
                          style: instrumentStyle.copyWith(color: InkTone.muted)))),
                    ]),
                  ))),
              Positioned(right: rail + 8, bottom: bottom + 8, child: CameraControls(compact: shortView)),
              if (wide)
                Positioned(left: 0, top: 0, bottom: 0, width: companion,
                  child: ValueListenableBuilder<ConsoleSnapshot?>(valueListenable: _monitor,
                    builder: (context, data, _) => data == null ? const SizedBox.shrink() : ConsoleCompanion(data))),
            ]);
          },
        ),
      ),
    );
  }

  static String _titleTag(ConsoleSnapshot data) {
    final s = data.state;
    final engine = s.isTwoStroke
        ? (s.cylinders > 1 ? '2T ×${s.cylinders}' : '2T')
        : '4T';
    final cc = s.isTwoStroke && s.cylinders > 1
        ? s.totalDisplacementCc
        : s.displacementCc;
    return '$engine  /  ${cc.round()} cc';
  }
}

/// Tappable part labels anchored to the projected 3D positions from native.
/// Labels are skipped when they would overlap an already placed label, unless
/// they belong to the selected part.
class _PartLabelOverlay extends StatelessWidget {
  const _PartLabelOverlay({
    required this.monitor,
    required this.labels,
    required this.selected,
  });

  final ValueNotifier<ConsoleSnapshot?> monitor;
  final ValueNotifier<bool> labels;
  final ValueNotifier<int?> selected;

  @override
  Widget build(BuildContext context) {
    return ValueListenableBuilder<ConsoleSnapshot?>(
      valueListenable: monitor,
      builder: (context, data, _) => ValueListenableBuilder<bool>(
        valueListenable: labels,
        builder: (context, show, _) => ValueListenableBuilder<int?>(
          valueListenable: selected,
          builder: (context, chosen, _) {
            final s = data?.state;
            if (s == null || !show || s.partAnchors.length < 7 || s.partAnchorMask == 0) {
              return const SizedBox.shrink();
            }
            return LayoutBuilder(builder: (context, constraints) {
              final w = constraints.maxWidth;
              final h = constraints.maxHeight;
              if (w <= 0 || h <= 0) return const SizedBox.shrink();
              const boxHeight = 22.0;
              final placed = <Rect>[];
              final children = <Widget>[];
              for (var i = 0; i < 7 && i < s.partLabels.length; i++) {
                if (!s.partHasAnchor(i)) continue;
                final anchor = s.partAnchors[i];
                final x = anchor.dx * w;
                final y = anchor.dy * h;
                final painter = TextPainter(
                  text: TextSpan(
                    text: s.partLabels[i],
                    style: TextStyle(
                      fontSize: 11,
                      fontWeight: i == chosen ? FontWeight.w700 : FontWeight.w600,
                      color: InkTone.ink,
                    ),
                  ),
                  textDirection: TextDirection.ltr,
                  maxLines: 1,
                )..layout();
                final boxWidth = painter.width + 16;
                final candidates = <Offset>[
                  Offset(x - boxWidth / 2, y - boxHeight / 2),
                  Offset(x - boxWidth / 2, y - boxHeight - 8),
                  Offset(x - boxWidth / 2, y + 8),
                  Offset(x + 8, y - boxHeight / 2),
                  Offset(x - boxWidth - 8, y - boxHeight / 2),
                  Offset(x - boxWidth / 2, y - boxHeight - 16),
                  Offset(x - boxWidth / 2, y + 16),
                ];
                Rect? rect;
                for (final c in candidates) {
                  final left = c.dx.clamp(2.0, math.max(2.0, w - boxWidth - 2)).toDouble();
                  final top = c.dy.clamp(2.0, math.max(2.0, h - boxHeight - 2)).toDouble();
                  final candidate = Rect.fromLTWH(left, top, boxWidth, boxHeight);
                  if (!placed.any((r) => r.overlaps(candidate.inflate(2)))) {
                    rect = candidate;
                    break;
                  }
                }
                if (rect == null && i == chosen) {
                  // The selected part stays visible even when its anchor is
                  // crowded; search outward for a free slot before overlapping.
                  final left = (x - boxWidth / 2)
                      .clamp(2.0, math.max(2.0, w - boxWidth - 2))
                      .toDouble();
                  for (var dy = 16.0; dy < h; dy += boxHeight + 4) {
                    for (final sign in [-1.0, 1.0]) {
                      final top = (y - boxHeight / 2 + sign * dy)
                          .clamp(2.0, math.max(2.0, h - boxHeight - 2))
                          .toDouble();
                      final candidate = Rect.fromLTWH(left, top, boxWidth, boxHeight);
                      if (!placed.any((r) => r.overlaps(candidate.inflate(2)))) {
                        rect = candidate;
                        break;
                      }
                    }
                    if (rect != null) break;
                  }
                }
                if (rect == null) {
                  if (i != chosen) continue;
                  rect = Rect.fromLTWH(
                    (x - boxWidth / 2).clamp(2.0, math.max(2.0, w - boxWidth - 2)),
                    (y - boxHeight - 8).clamp(2.0, math.max(2.0, h - boxHeight - 2)),
                    boxWidth, boxHeight);
                }
                placed.add(rect);
                children.add(Positioned(
                  left: x - 3, top: y - 3,
                  child: IgnorePointer(child: Container(
                    width: 6, height: 6,
                    decoration: BoxDecoration(
                      color: i == chosen ? InkTone.accent : InkTone.ink,
                      shape: BoxShape.circle,
                      border: Border.all(color: InkTone.bed, width: 1),
                    ),
                  )),
                ));
                children.add(Positioned(
                  left: rect.left, top: rect.top, width: rect.width, height: rect.height,
                  child: Material(
                    color: Colors.transparent,
                    child: InkWell(
                      key: Key('part-label-$i'),
                      onTap: () => selected.value = i == chosen ? null : i,
                      borderRadius: const BorderRadius.all(Radius.circular(3)),
                      child: Container(
                        alignment: Alignment.center,
                        decoration: BoxDecoration(
                          color: i == chosen ? InkTone.selected : InkTone.bed.withValues(alpha: .82),
                          border: Border.all(
                            color: i == chosen ? InkTone.accent : InkTone.muted,
                            width: 1,
                          ),
                          borderRadius: const BorderRadius.all(Radius.circular(3)),
                        ),
                        child: Text(
                          s.partLabels[i],
                          maxLines: 1,
                          overflow: TextOverflow.ellipsis,
                          style: TextStyle(
                            fontSize: 11,
                            fontWeight: i == chosen ? FontWeight.w700 : FontWeight.w600,
                            color: InkTone.ink,
                          ),
                        ),
                      ),
                    ),
                  ),
                ));
              }
              return Stack(clipBehavior: Clip.none, children: children);
            });
          },
        ),
      ),
    );
  }
}
