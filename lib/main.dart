import 'dart:math' as math;

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import 'native/engine_renderer_bindings.dart';
import 'native/engine_renderer_view.dart';
import 'ui/bench_specs.dart';
import 'ui/camera_controls.dart';
import 'ui/console_companion.dart';
import 'ui/cycle_timeline.dart';
import 'ui/engine_controls.dart';
import 'ui/explore_model.dart';
import 'ui/instruments.dart';

const _viewportChannel = MethodChannel('engine/controls');

void main() {
  WidgetsFlutterBinding.ensureInitialized();
  EngineRendererBindings.instance.loadIfNeeded();
  runApp(const MainApp(initialWorkbench: true));
}

class MainApp extends StatelessWidget {
  const MainApp({super.key, this.initialWorkbench = false});

  /// When true (default app launch), opens directly into the full-screen 3D
  /// spatial workbench with a minimal floating bottom dock. Widget tests that
  /// expect the classic panel open immediately can leave this false.
  final bool initialWorkbench;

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
      home: EngineRendererScreen(initialWorkbench: initialWorkbench),
    );
  }
}

class EngineRendererScreen extends StatefulWidget {
  const EngineRendererScreen({super.key, this.initialWorkbench = false});

  final bool initialWorkbench;

  @override
  State<EngineRendererScreen> createState() => _EngineRendererScreenState();
}

class _EngineRendererScreenState extends State<EngineRendererScreen> {
  late bool _workbench = widget.initialWorkbench;
  bool _expanded = false;
  bool _cutSliderOpen = false;
  bool _timelineOpen = true;
  double _lastInsetL = -1, _lastInsetT = -1, _lastInsetR = -1, _lastInsetB = -1;
  final _controlsKey = GlobalKey<EngineControlsPanelState>();
  final _monitor = ValueNotifier<ConsoleSnapshot?>(null);
  final _selectedPart = ValueNotifier<int?>(null);
  final _pickedPart = ValueNotifier<int?>(null);
  final _partLabels = ValueNotifier<bool>(false);

  @override
  void dispose() {
    _monitor.dispose();
    _selectedPart.dispose();
    _pickedPart.dispose();
    _partLabels.dispose();
    super.dispose();
  }

  void _syncInsets(double left, double top, double right, double bottom) {
    if ((left - _lastInsetL).abs() < 0.005 &&
        (top - _lastInsetT).abs() < 0.005 &&
        (right - _lastInsetR).abs() < 0.005 &&
        (bottom - _lastInsetB).abs() < 0.005) {
      return;
    }
    _lastInsetL = left;
    _lastInsetT = top;
    _lastInsetR = right;
    _lastInsetB = bottom;
    _viewportChannel.invokeMethod('setViewportInsets', {
      'left': left, 'top': top, 'right': right, 'bottom': bottom,
    }).catchError((_) {});
  }

  void _handlePartPicked(int part) {
    if (part < 0) {
      _pickedPart.value = null;
      return;
    }
    _pickedPart.value = _pickedPart.value == part ? null : part;
  }

  void _openConsolePage(int pageIndex) {
    setState(() {
      _workbench = false;
      _cutSliderOpen = false;
    });
    _controlsKey.currentState?.openPage(pageIndex);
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
            final companion = !_workbench && wide ? (width * .245).clamp(280.0, 360.0) : 0.0;
            final rail = _workbench || docked ? 0.0 : (width * (wide ? .32 : .44)).clamp(280.0, 448.0);
            final landing = (height * .46).clamp(272.0, 380.0);
            final dock = _workbench || !docked
                ? 0.0
                : _expanded ? math.max(landing, height * .71) : landing;
            final bottom = math.min(dock, math.max(0.0, height - 64));
            final shortView = height - bottom < 212;

            // Keep camera framed into the unobstructed viewport area when
            // operating in full-screen workbench mode.
            if (width > 0 && height > 0) {
              if (_workbench) {
                final bottomInset = _timelineOpen ? 0.25 : (_cutSliderOpen ? 0.19 : 0.12);
                WidgetsBinding.instance.addPostFrameCallback((_) {
                  if (mounted) _syncInsets(0.0, 0.05, 0.0, bottomInset);
                });
              } else {
                WidgetsBinding.instance.addPostFrameCallback((_) {
                  if (mounted) _syncInsets(0.0, 0.0, 0.0, 0.0);
                });
              }
            }

            // Keep both renderer and controls at stable stack indices so the
            // native SurfaceView and 73 ms polling loop stay alive when toggling
            // between full-screen 3D workbench and console panels.
            return Stack(children: [
              Positioned.fill(
                left: companion,
                right: rail,
                bottom: bottom,
                child: EngineRendererView(onPartPicked: _handlePartPicked),
              ),
              Positioned(
                left: companion, top: 0, right: rail, bottom: bottom,
                child: _PartLabelOverlay(
                  monitor: _monitor,
                  labels: _partLabels,
                  selected: _selectedPart,
                ),
              ),
              // Keep EngineControlsPanel mounted even in full-screen workbench
              // mode (via Offstage) so live polling, audio and gamepads stay active.
              Positioned(
                right: 0,
                bottom: 0,
                width: docked ? width : (rail > 0 ? rail : 360.0),
                height: docked ? (bottom > 0 ? bottom : landing) : height,
                child: Offstage(
                  offstage: _workbench,
                  child: EngineControlsPanel(
                    key: _controlsKey,
                    compact: docked,
                    expanded: docked && _expanded,
                    selectedPart: _selectedPart,
                    partLabels: _partLabels,
                    onPartPicked: _handlePartPicked,
                    onCollapse: () => setState(() => _workbench = true),
                    onSnapshot: (snapshot) => _monitor.value = snapshot,
                    onToggleSize: docked ? () => setState(() => _expanded = !_expanded) : null,
                  ),
                ),
              ),
              if (height - bottom >= 128 && width - rail - companion >= 220)
                Positioned(
                  top: 10, left: companion + 10, right: rail + 10,
                  child: IgnorePointer(
                    child: ValueListenableBuilder<ConsoleSnapshot?>(
                      valueListenable: _monitor,
                      builder: (context, data, _) => Row(children: [
                        const Expanded(child: Text('CylinderWorks', maxLines: 1, overflow: TextOverflow.ellipsis,
                          style: TextStyle(color: InkTone.ink, fontWeight: FontWeight.w700, fontSize: 14))),
                        if (data != null)
                          Expanded(child: FittedBox(alignment: Alignment.centerRight, fit: BoxFit.scaleDown, child: Text(
                            _titleTag(data),
                            style: instrumentStyle.copyWith(color: InkTone.muted)))),
                      ]),
                    ),
                  ),
                ),
              // Floating contextual Part Card when tapping directly on 3D metal.
              Positioned(
                top: 40,
                left: companion + 10,
                right: rail + 64,
                child: ValueListenableBuilder<int?>(
                  valueListenable: _pickedPart,
                  builder: (context, part, _) => ValueListenableBuilder<ConsoleSnapshot?>(
                    valueListenable: _monitor,
                    builder: (context, data, _) {
                      final s = data?.state;
                      if (part == null || s == null || part < 0 || part >= 7) {
                        return const SizedBox.shrink();
                      }
                      final isolated = _selectedPart.value == part;
                      return Align(
                        alignment: Alignment.topLeft,
                        child: ConstrainedBox(
                          constraints: const BoxConstraints(maxWidth: 340),
                          child: Material(
                            color: const Color(0xE6191B1C),
                            shape: const RoundedRectangleBorder(
                              borderRadius: BorderRadius.all(Radius.circular(4)),
                              side: BorderSide(color: InkTone.accent),
                            ),
                            child: Padding(
                              padding: const EdgeInsets.fromLTRB(12, 8, 8, 8),
                              child: Column(
                                mainAxisSize: MainAxisSize.min,
                                crossAxisAlignment: CrossAxisAlignment.stretch,
                                children: [
                                  Row(children: [
                                    Expanded(child: Text(
                                      partName(s, part),
                                      style: const TextStyle(
                                        color: InkTone.ink, fontWeight: FontWeight.w700, fontSize: 14),
                                    )),
                                    TextButton(
                                      onPressed: () {
                                        final tab = switch (part) {
                                          0 || 4 => 1, // Crank / Reed -> Seals & Gaskets
                                          6 => 2,      // Gas -> Fuel & Oil
                                          _ => 0,      // Piston / Rod / Housing / Ports -> Top-End
                                        };
                                        showBenchSpecsSheet(context, initialTab: tab);
                                      },
                                      child: const Text('Specs'),
                                    ),
                                    TextButton(
                                      onPressed: () {
                                        _controlsKey.currentState?.isolatePart(isolated ? null : part);
                                        setState(() {});
                                      },
                                      child: Text(isolated ? 'Show all' : 'Isolate'),
                                    ),
                                    IconButton(
                                      tooltip: 'Dismiss',
                                      visualDensity: VisualDensity.compact,
                                      onPressed: () => _pickedPart.value = null,
                                      icon: const Icon(Icons.close, size: 18, color: InkTone.muted),
                                    ),
                                  ]),
                                  Text(
                                    partRole(s, part),
                                    style: const TextStyle(color: InkTone.muted, fontSize: 12, height: 1.3),
                                  ),
                                ],
                              ),
                            ),
                          ),
                        ),
                      );
                    },
                  ),
                ),
              ),
              Positioned(
                right: rail + 8,
                bottom: (_workbench ? (_timelineOpen ? 196.0 : (_cutSliderOpen ? 124.0 : 74.0)) : bottom) + 8,
                child: CameraControls(compact: shortView && !_workbench),
              ),
              if (!_workbench && wide)
                Positioned(
                  left: 0, top: 0, bottom: 0, width: companion,
                  child: ValueListenableBuilder<ConsoleSnapshot?>(
                    valueListenable: _monitor,
                    builder: (context, data, _) => data == null ? const SizedBox.shrink() : ConsoleCompanion(data),
                  ),
                ),
              if (_workbench)
                Positioned(
                  left: 10,
                  right: 10,
                  bottom: 10,
                  child: _SpatialWorkbenchDock(
                    monitor: _monitor,
                    controlsKey: _controlsKey,
                    cutSliderOpen: _cutSliderOpen,
                    timelineOpen: _timelineOpen,
                    onToggleCut: () => setState(() {
                      _cutSliderOpen = !_cutSliderOpen;
                      if (_cutSliderOpen) _timelineOpen = false;
                    }),
                    onToggleTimeline: () => setState(() {
                      _timelineOpen = !_timelineOpen;
                      if (_timelineOpen) _cutSliderOpen = false;
                    }),
                    onOpenPage: _openConsolePage,
                  ),
                ),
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

/// Minimal floating bottom workbench dock for full-screen 3D mode: Start/Stop,
/// live RPM, thumb hand-crank (when stopped/paused), interactive X-Ray section
/// cut slider, and one-tap drawers into Run / Lab / Build / View / Settings.
class _SpatialWorkbenchDock extends StatelessWidget {
  const _SpatialWorkbenchDock({
    required this.monitor,
    required this.controlsKey,
    required this.cutSliderOpen,
    required this.timelineOpen,
    required this.onToggleCut,
    required this.onToggleTimeline,
    required this.onOpenPage,
  });

  final ValueNotifier<ConsoleSnapshot?> monitor;
  final GlobalKey<EngineControlsPanelState> controlsKey;
  final bool cutSliderOpen;
  final bool timelineOpen;
  final VoidCallback onToggleCut;
  final VoidCallback onToggleTimeline;
  final ValueChanged<int> onOpenPage;

  @override
  Widget build(BuildContext context) {
    return ValueListenableBuilder<ConsoleSnapshot?>(
      valueListenable: monitor,
      builder: (context, data, _) {
        final s = data?.state;
        final active = s?.active ?? false;
        final canCrank = s != null && (!s.active || s.paused);
        final clipZ = controlsKey.currentState?.clipZ ?? 2.0;
        final cutActive = clipZ < 1.9;
        return Center(
          child: ConstrainedBox(
            constraints: const BoxConstraints(maxWidth: 680),
            child: Column(
              mainAxisSize: MainAxisSize.min,
              crossAxisAlignment: CrossAxisAlignment.stretch,
              children: [
                if (timelineOpen && s != null)
                  Padding(
                    padding: const EdgeInsets.only(bottom: 6),
                    child: CycleTimelineRoll(
                      state: s,
                      tune: data!.appliedTune,
                      compact: true,
                      onScrubAngle: (deg) => controlsKey.currentState?.scrubAngle(deg),
                      onHandCrankDelta: (delta) => controlsKey.currentState?.handCrank(delta),
                      onSetTimeScale: (scale) => controlsKey.currentState?.setTimeScale(scale),
                    ),
                  ),
                if (cutSliderOpen)
                  Padding(
                    padding: const EdgeInsets.only(bottom: 6),
                    child: Material(
                      color: const Color(0xE6191B1C),
                      shape: const RoundedRectangleBorder(
                        borderRadius: BorderRadius.all(Radius.circular(4)),
                        side: BorderSide(color: InkTone.edge),
                      ),
                      child: Padding(
                        padding: const EdgeInsets.symmetric(horizontal: 12, vertical: 6),
                        child: Row(spacing: 8, children: [
                          const Text('Section cut', style: TextStyle(color: InkTone.ink, fontSize: 12, fontWeight: FontWeight.w600)),
                          Expanded(
                            child: Slider(
                              key: const Key('workbench-clip-slider'),
                              min: -0.75,
                              max: 2.0,
                              value: clipZ.clamp(-0.75, 2.0),
                              onChanged: (v) => controlsKey.currentState?.setClipZ(v > 1.85 ? 2.0 : v),
                            ),
                          ),
                          TextButton(
                            onPressed: cutActive ? () => controlsKey.currentState?.setClipZ(2.0) : null,
                            child: Text(cutActive ? 'Reset' : 'Off'),
                          ),
                        ]),
                      ),
                    ),
                  ),
                Material(
                  color: const Color(0xE6191B1C),
                  shape: const RoundedRectangleBorder(
                    borderRadius: BorderRadius.all(Radius.circular(4)),
                    side: BorderSide(color: InkTone.edge),
                  ),
                  child: Padding(
                    padding: const EdgeInsets.symmetric(horizontal: 8, vertical: 6),
                    child: SingleChildScrollView(
                      scrollDirection: Axis.horizontal,
                      child: Row(spacing: 4, children: [
                      SizedBox(
                        height: 40,
                        child: FilledButton.icon(
                          key: const Key('workbench-start-stop'),
                          style: FilledButton.styleFrom(
                            shape: keyShape,
                            backgroundColor: active ? InkTone.key : InkTone.accent,
                            foregroundColor: active ? InkTone.ink : InkTone.bed,
                            padding: const EdgeInsets.symmetric(horizontal: 12),
                          ),
                          onPressed: () => controlsKey.currentState?.toggleStartStop(),
                          icon: Icon(active ? Icons.stop_rounded : Icons.power_settings_new, size: 18),
                          label: Text(
                            active ? '${s!.actualRpm.round()} rpm' : 'Start',
                            style: const TextStyle(fontWeight: FontWeight.w700, fontFeatures: digits),
                          ),
                        ),
                      ),
                      if (canCrank)
                        Tooltip(
                          message: 'Drag sideways to hand-crank',
                          child: GestureDetector(
                            key: const Key('workbench-hand-crank'),
                            onHorizontalDragUpdate: (d) =>
                                controlsKey.currentState?.handCrank(d.delta.dx * 1.4),
                            child: Container(
                              height: 40,
                              padding: const EdgeInsets.symmetric(horizontal: 10),
                              alignment: Alignment.center,
                              decoration: BoxDecoration(
                                color: InkTone.key,
                                border: Border.all(color: InkTone.edge),
                                borderRadius: const BorderRadius.all(Radius.circular(3)),
                              ),
                              child: Row(spacing: 4, children: [
                                const Icon(Icons.rotate_right_rounded, size: 16, color: InkTone.accent),
                                Text('${s.angleDeg.floor()}°',
                                    style: instrumentStyle.copyWith(fontSize: 12, color: InkTone.ink)),
                              ]),
                            ),
                          ),
                        ),
                      Tooltip(
                        message: 'DAW Timing Roll (cycle chronology)',
                        child: IconButton(
                          key: const Key('workbench-timeline-toggle'),
                          onPressed: onToggleTimeline,
                          style: IconButton.styleFrom(
                            shape: keyShape,
                            backgroundColor: timelineOpen ? InkTone.selected : null,
                            foregroundColor: timelineOpen ? InkTone.accent : InkTone.ink,
                          ),
                          icon: const Icon(Icons.graphic_eq_rounded, size: 19),
                        ),
                      ),
                      Tooltip(
                        message: 'Section cut plane',
                        child: IconButton(
                          key: const Key('workbench-cut-toggle'),
                          onPressed: onToggleCut,
                          style: IconButton.styleFrom(
                            shape: keyShape,
                            backgroundColor: cutActive || cutSliderOpen ? InkTone.selected : null,
                            foregroundColor: cutActive || cutSliderOpen ? InkTone.accent : InkTone.ink,
                          ),
                          icon: const Icon(Icons.content_cut_rounded, size: 19),
                        ),
                      ),
                      Tooltip(
                        message: 'Parts, rubber seals, fuel RON & 2T oil',
                        child: IconButton(
                          key: const Key('workbench-parts-specs'),
                          onPressed: () => showBenchSpecsSheet(context, initialTab: 0),
                          icon: const Icon(Icons.handyman_outlined, size: 19, color: InkTone.ink),
                        ),
                      ),
                      Tooltip(
                        message: 'Shop diagnostics (compression, leak-down, case test)',
                        child: IconButton(
                          key: const Key('workbench-shop-tools'),
                          onPressed: () => showBenchSpecsSheet(context, initialTab: 3),
                          icon: const Icon(Icons.speed_rounded, size: 19, color: InkTone.accent),
                        ),
                      ),
                      Container(
                        width: 1,
                        height: 22,
                        margin: const EdgeInsets.symmetric(horizontal: 4),
                        color: InkTone.edge,
                      ),
                      for (final (idx, label) in const [(0, 'Run'), (1, 'Lab'), (2, 'Build')])
                        TextButton(
                          key: Key('workbench-open-${label.toLowerCase()}'),
                          style: TextButton.styleFrom(
                            foregroundColor: InkTone.ink,
                            padding: const EdgeInsets.symmetric(horizontal: 10),
                            minimumSize: const Size(44, 40),
                          ),
                          onPressed: () => onOpenPage(idx),
                          child: Text(label, style: const TextStyle(fontWeight: FontWeight.w600)),
                        ),
                      IconButton(
                        tooltip: 'View',
                        onPressed: () => controlsKey.currentState?.openViewSheet(),
                        icon: const Icon(Icons.visibility_outlined, size: 20, color: InkTone.muted),
                      ),
                      IconButton(
                        tooltip: 'Settings',
                        onPressed: () => controlsKey.currentState?.openSettingsDialog(),
                        icon: const Icon(Icons.settings_outlined, size: 20, color: InkTone.muted),
                      ),
                    ]),
                    ),
                  ),
                ),
              ],
            ),
          ),
        );
      },
    );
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
