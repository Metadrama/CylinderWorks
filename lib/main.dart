import 'dart:async';
import 'dart:math' as math;

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import 'native/engine_renderer_bindings.dart';
import 'native/engine_renderer_view.dart';
import 'rebuild/repair.dart';
import 'ui/bench_channel.dart';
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
  final bool initialWorkbench;

  @override
  Widget build(BuildContext context) => MaterialApp(
    title: 'CylinderWorks',
    debugShowCheckedModeBanner: false,
    theme: ThemeData(
      colorScheme: const ColorScheme.dark(
        surface: InkTone.panel, primary: InkTone.accent, onPrimary: InkTone.bed,
        secondary: InkTone.running, secondaryContainer: InkTone.selected,
        surfaceTint: Colors.transparent, outline: InkTone.edge,
      ),
      scaffoldBackgroundColor: InkTone.bed,
      dividerColor: InkTone.edge,
      dividerTheme: const DividerThemeData(color: InkTone.edge, thickness: 1),
      splashFactory: NoSplash.splashFactory,
      visualDensity: VisualDensity.compact,
      sliderTheme: SliderThemeData(
        trackHeight: 3, overlayShape: SliderComponentShape.noOverlay,
        thumbShape: RoundSliderThumbShape(enabledThumbRadius: 6, elevation: 0, pressedElevation: 0),
        inactiveTrackColor: InkTone.edge,
      ),
      filledButtonTheme: FilledButtonThemeData(style: FilledButton.styleFrom(
        shape: keyShape, elevation: 0, foregroundColor: InkTone.bed, backgroundColor: InkTone.accent)),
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

class EngineRendererScreen extends StatefulWidget {
  const EngineRendererScreen({super.key, this.initialWorkbench = false});
  final bool initialWorkbench;

  @override
  State<EngineRendererScreen> createState() => _EngineRendererScreenState();
}

class _EngineRendererScreenState extends State<EngineRendererScreen> {
  late bool _workbench = widget.initialWorkbench;
  bool _expanded = false, _cut = false, _timeline = false;
  bool _repair = false, _job = false, _auto = true;
  int? _repairRing;
  int _page = 0, _target = 0;
  int? _picked;
  int? _pickedCylinder;
  double _dockHeight = 118;
  EdgeInsets? _lastInsets;
  final _dockKey = GlobalKey();
  final _controlsKey = GlobalKey<EngineControlsPanelState>();
  final _monitor = ValueNotifier<ConsoleSnapshot?>(null);
  final _selectedPart = ValueNotifier<int?>(null);
  final _partLabels = ValueNotifier<bool>(false);
  // Workbench chrome fades out after a short pointer idle; console chrome
  // never hides. The compact frame bar stays so framing survives the fade.
  static const _toolsIdle = Duration(milliseconds: 2500);
  bool _toolsVisible = true;
  Timer? _toolsTimer;
  int? _lastSentPart;
  int _lastSentCylinder = -1;
  EngineControlsPanelState? get _controls => _controlsKey.currentState;
  bool get _building => widget.initialWorkbench && !_workbench &&
      (_page == 2 || _repair) && _monitor.value?.state.isTwoStroke == true;
  // The Build console page (not the repair macro, which also tears down).
  bool get _buildConsole => !_workbench && !_repair && _page == 2;

  @override
  void initState() {
    super.initState();
    _selectedPart.addListener(_syncSelection);
    if (_workbench) _startToolsIdle();
  }

  @override
  void dispose() {
    _toolsTimer?.cancel();
    _selectedPart.removeListener(_syncSelection);
    _monitor.dispose();
    _selectedPart.dispose();
    _partLabels.dispose();
    super.dispose();
  }

  /// Echo the UI selection to the renderer so the exact part gets its edge
  /// highlight. part = -1 clears; group stays 0 until group masks are wired.
  void _syncSelection() {
    if (!mounted) return;
    final focus = _monitor.value?.state.focusCylinder ?? 0;
    // During a repair job the inspected ring drives the dimension callout;
    // outside it, the tapped/isolated part drives the edge highlight.
    final part = _repair ? (_repairRing ?? -1) : (_picked ?? _selectedPart.value ?? -1);
    final cylinder = _picked != null ? _pickedCylinder ?? focus : focus;
    if (part == _lastSentPart && cylinder == _lastSentCylinder) return;
    _lastSentPart = part;
    _lastSentCylinder = cylinder;
    _viewportChannel.invokeMethod<void>('setSelection', {
      'part': part, 'cylinder': cylinder, 'group': 0,
    }).catchError((_) {});
  }

  void _startToolsIdle() {
    _toolsTimer?.cancel();
    _toolsTimer = Timer(_toolsIdle, () {
      if (mounted && _workbench) setState(() => _toolsVisible = false);
    });
  }

  void _wakeTools() {
    if (!_workbench) return;
    if (!_toolsVisible) setState(() => _toolsVisible = true);
    _startToolsIdle();
  }

  void _toolsAlwaysOn() {
    _toolsTimer?.cancel();
    _toolsTimer = null;
    _toolsVisible = true;
  }

  void _notify(Object error) {
    if (!mounted) return;
    ScaffoldMessenger.of(context)..hideCurrentSnackBar()
      ..showSnackBar(SnackBar(content: Text('$error')));
  }

  void _syncInsets(EdgeInsets insets) {
    if (_lastInsets == insets) return;
    _lastInsets = insets;
    _viewportChannel.invokeMethod<void>('setViewportInsets', {
      'left': insets.left, 'top': insets.top, 'right': insets.right, 'bottom': insets.bottom,
    }).catchError((_) {});
  }

  void _measureDock() {
    WidgetsBinding.instance.addPostFrameCallback((_) {
      if (!mounted) return;
      final h = _dockKey.currentContext?.size?.height;
      if (h != null && (_dockHeight - h).abs() > .5) setState(() => _dockHeight = h);
    });
  }

  void _focus(int target, {bool force = false}) {
    if (!mounted) return;
    if (_repair) {
      final ring = (target == 18 || target == 19) ? target : null;
      if (ring != _repairRing) {
        _repairRing = ring;
        _syncSelection();
      }
    }
    if (target >= 0) {
      if (!_building) return;
      if (_target != target) setState(() => _target = target);
      if (!_auto && !force) return;
    }
    _viewportChannel.invokeMethod<void>('benchFocus', {
      'target': target, 'animate': !MediaQuery.disableAnimationsOf(context),
    }).catchError(_notify);
  }

  void _changeBench(bool wasBuilding) {
    if (wasBuilding == _building) return;
    final entering = _building;
    if (entering) _target = 0;
    benchCommand(entering ? 'enter' : 'exit').then((_) {
      if (!mounted || _building != entering) return;
      if (entering && !_repair) _controls?.resumeBuildPreview();
    }).catchError(_notify);
    _focus(entering ? (_auto ? 0 : -1) : -2);
  }

  void _snapshot(ConsoleSnapshot? data) {
    final before = _building;
    final engine = _monitor.value?.state.engineId;
    _monitor.value = data;
    if (engine != data?.state.engineId) {
      setState(() => _picked = null);
      _changeBench(before);
    }
    _syncSelection();
  }

  void _pageChanged(int page) {
    if (_page == page) return;
    final before = _building;
    setState(() {
      _page = page;
      _picked = null;
    });
    _changeBench(before);
  }

  void _openConsolePage(int page) {
    final before = _building;
    setState(() {
      _workbench = false;
      _page = page;
      _picked = null;
      _toolsAlwaysOn();
    });
    _changeBench(before);
    _controls?.openPage(page);
  }

  void _collapse() {
    final before = _building;
    setState(() {
      _workbench = true;
      _picked = null;
      _expanded = false;
      _toolsVisible = true;
    });
    _startToolsIdle();
    _changeBench(before);
  }

  void _openRepair() {
    if (_controls?.hasDraft == true) {
      _notify('Apply or discard your Build edits before servicing.');
      return;
    }
    final before = _building;
    setState(() {
      _picked = null;
      _repair = true;
      _repairRing = null;
      _workbench = false;
      _toolsAlwaysOn();
    });
    _changeBench(before);
  }

  void _closeRepair() {
    final before = _building;
    setState(() {
      _repair = false;
      _job = false;
      _repairRing = null;
    });
    _syncSelection();
    _controls?.refreshBench();
    _changeBench(before);
    if (_building) _focus(0);
  }

  Future<void> _back() async {
    if (_repair) {
      if (_job) {
        final discard = await showDialog<bool>(context: context, builder: (ctx) => AlertDialog(
          title: const Text('Leave this repair?'),
          content: const Text('Discard the practice or repair copy. Your installed engine stays as it was.'),
          actions: [
            TextButton(onPressed: () => Navigator.pop(ctx, false), child: const Text('Continue')),
            FilledButton(onPressed: () => Navigator.pop(ctx, true), child: const Text('Discard')),
          ],
        ));
        if (discard != true || !mounted) return;
      }
      try {
        await benchCommand('cancel');
        if (mounted) _closeRepair();
      } catch (error) { _notify(error); }
    } else if (_picked != null) {
      setState(() => _picked = null);
    } else if (_building && _controls?.backInBuild() == true) {
      return;
    } else if (!_workbench) {
      _collapse();
    } else {
      setState(() { _timeline = false; _cut = false; });
    }
  }

  void _handlePartPicked(int raw) {
    if (_repair || raw < 0) {
      if (_picked != null) setState(() => _picked = null);
      return;
    }
    final id = raw >= 100 ? raw % 100 : raw;
    final cylinder = raw >= 100 ? raw ~/ 100 - 1 : _monitor.value?.state.focusCylinder ?? 0;
    if (_building) {
      _controls?.inspectPart(id, cylinder);
    } else if (id < 7) {
      setState(() {
        _picked = id == _picked ? null : id;
        _pickedCylinder = cylinder;
      });
    }
  }

  Widget _partCard(int id) => ValueListenableBuilder<ConsoleSnapshot?>(
    valueListenable: _monitor,
    builder: (context, data, _) {
      final s = data?.state;
      if (s == null) return const SizedBox.shrink();
      final isolated = _selectedPart.value == id;
      return _Plate(child: Padding(padding: const EdgeInsets.fromLTRB(12, 2, 4, 10), child: Column(
        mainAxisSize: MainAxisSize.min, crossAxisAlignment: CrossAxisAlignment.start, children: [
          Row(children: [
            Expanded(child: Text(partName(s, id), overflow: TextOverflow.ellipsis,
              style: const TextStyle(fontWeight: FontWeight.bold))),
            if (s.isTwoStroke) TextButton(onPressed: () {
              _openConsolePage(2);
              _controls?.inspectPart(id, s.focusCylinder);
            }, child: const Text('Edit')),
            TextButton(onPressed: () => _controls?.isolatePart(isolated ? null : id),
              child: Text(isolated ? 'Show all' : 'Isolate')),
            IconButton(tooltip: 'Dismiss', onPressed: () => setState(() => _picked = null), icon: const Icon(Icons.close, size: 18)),
          ]),
          Text(partRole(s, id), style: const TextStyle(fontSize: 12, color: InkTone.muted)),
          const SizedBox(height: 4),
          // Where this group sits in the whole assembly, from the same
          // partInfo table the console uses. No invented measurements.
          Text(
            'Assembly · ${s.engineName} · ${partInfo(s).map((p) => p.name).join(' / ')}',
            maxLines: 2, overflow: TextOverflow.ellipsis,
            style: const TextStyle(fontSize: 11, color: InkTone.muted),
          ),
        ],
      )));
    },
  );

  Widget _header(double width) => ValueListenableBuilder<ConsoleSnapshot?>(
    valueListenable: _monitor,
    builder: (context, data, _) {
      final s = data?.state;
      final draft = _building && _controls?.hasDraft == true;
      final cylinders = draft ? data!.draft.cylinders : s?.cylinders ?? 1;
      final cc = draft ? data!.draft.totalDisplacementCc : s?.totalDisplacementCc ?? 0;
      final label = _job ? 'SERVICE COPY' : s == null ? 'CONNECTING' :
          '${draft ? 'DRAFT  ·  ' : ''}${s.isTwoStroke ? '2T' : '4T'}${cylinders > 1 ? ' ×$cylinders' : ''}  /  ${cc.round()} cc';
      final compact = _workbench && width < 510;
      final title = Text(_repair ? 'Ring service' : _building ? 'Build' : 'CylinderWorks',
        style: const TextStyle(fontSize: 16, fontWeight: FontWeight.w700, letterSpacing: -.35));
      final spec = Text(label, style: instrumentStyle.copyWith(color: draft || _job ? InkTone.accent : InkTone.muted));
      return Row(children: [
        if (compact) ...[
          const SizedBox(width: 8),
          Expanded(child: FittedBox(fit: BoxFit.scaleDown, alignment: Alignment.centerLeft,
            child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [title, spec]))),
        ] else ...[
          if (!_workbench) IconButton(onPressed: _back, tooltip: 'Back', icon: const Icon(Icons.arrow_back_rounded, size: 20))
          else const Padding(padding: EdgeInsets.only(left: 8, right: 7), child: Icon(Icons.settings_input_component, size: 18, color: InkTone.accent)),
          Expanded(child: FittedBox(fit: BoxFit.scaleDown, alignment: Alignment.centerLeft, child: title)),
          Expanded(child: FittedBox(fit: BoxFit.scaleDown, alignment: Alignment.centerRight, child: spec)),
        ],
        const SizedBox(width: 8),
        if (_workbench) ...[
          ConstrainedBox(constraints: BoxConstraints(maxWidth: math.min(160.0, width * .38)),
            child: ReferenceLabButton(key: const Key('workbench-open-reference'),
              onPressed: () => _controls?.openReferenceLab())),
          const SizedBox(width: 4),
          IconButton(tooltip: 'View', onPressed: () => _controls?.openViewSheet(), icon: const Icon(Icons.visibility_outlined, size: 20)),
          IconButton(tooltip: 'Settings', onPressed: () => _controls?.openSettingsDialog(), icon: const Icon(Icons.settings_outlined, size: 20)),
        ] else const SizedBox(width: 12),
      ]);
    },
  );

  /// Compact framing that stays put while the camera strip fades. Reframe
  /// uses the same part-camera mapping as Explore; Whole resets the camera.
  Widget _workbenchFrameBar() => _Plate(child: Row(mainAxisSize: MainAxisSize.min, children: [
    IconButton(
      key: const Key('workbench-reframe'),
      tooltip: 'Reframe selection',
      onPressed: () {
        final s = _monitor.value?.state;
        final part = _picked ?? _selectedPart.value;
        if (s != null && part != null) {
          _viewportChannel.invokeMethod<void>('setCameraPreset',
            {'preset': partCameraPreset(s, part)}).catchError(_notify);
        } else {
          _viewportChannel.invokeMethod<void>('resetCamera').catchError(_notify);
        }
      },
      icon: const Icon(Icons.center_focus_strong, size: 20),
    ),
    IconButton(
      key: const Key('workbench-whole'),
      tooltip: 'Whole engine',
      onPressed: () => _viewportChannel.invokeMethod<void>('resetCamera').catchError(_notify),
      icon: const Icon(Icons.zoom_out_map, size: 19),
    ),
  ]));

  Widget _focusBar() => _Plate(child: Row(mainAxisSize: MainAxisSize.min, children: [
    TextButton.icon(key: const Key('focus-auto'), onPressed: () {
      setState(() => _auto = !_auto);
      _focus(_auto ? _target : -1);
    }, icon: Icon(_auto ? Icons.auto_awesome_motion_outlined : Icons.pan_tool_outlined, size: 16),
       label: Text(_auto ? 'Auto' : 'Manual')),
    IconButton(tooltip: 'Reframe selection', onPressed: () => _focus(_target, force: true), icon: const Icon(Icons.center_focus_strong, size: 20)),
    IconButton(tooltip: 'Whole engine', onPressed: () {
      final selected = _target;
      _focus(0, force: true);
      _target = selected;
    }, icon: const Icon(Icons.zoom_out_map, size: 19)),
  ]));

  @override
  Widget build(BuildContext context) => PopScope(
    canPop: _workbench && _picked == null && !_timeline && !_cut,
    onPopInvokedWithResult: (popped, result) { if (!popped) _back(); },
    child: Scaffold(
      resizeToAvoidBottomInset: false,
      body: SafeArea(child: LayoutBuilder(builder: (context, constraints) {
        final width = constraints.maxWidth, height = constraints.maxHeight;
        final docked = width < 480 || (width < 720 && height > width);
        final wide = width >= 1180 && height >= 560;
        final companion = !_workbench && wide && !_building ? (width * .245).clamp(280.0, 360.0) : 0.0;
        final rail = _workbench || docked ? 0.0 : (width * (wide ? .34 : .45)).clamp(280.0, 470.0);
        final landing = _repair
            ? (height * .39).clamp(262.0, 364.0)
            : (height * (_building ? .50 : .46)).clamp(272.0, _building ? 490.0 : 380.0);
        final dock = _workbench || !docked ? 0.0 : _expanded ? math.max(landing, height * .71) : landing;
        final bottom = math.min(dock, math.max(0.0, height - 64));
        final viewHeight = height - bottom;
        final viewWidth = width - rail - companion;
        final controlsHeight = docked ? (bottom > 0 ? bottom : landing) : height;
        final obstruction = _workbench ? _dockHeight + 10 : 0.0;
        final keyboard = math.max(0.0, MediaQuery.viewInsetsOf(context).bottom - bottom);
        final space = viewHeight - obstruction;
        if (_workbench) _measureDock();
        // The native surface already excludes the rail and the safe area. Only
        // project around elements that actually overlay it, in surface units.
        final insets = EdgeInsets.fromLTRB(0, (44 / viewHeight).clamp(0, .22),
          _building && space > 290 ? 54 / viewWidth : 0,
          (math.max(keyboard, obstruction + (_building && space > 175 ? 52 : 0)) / viewHeight).clamp(0, .66));
        WidgetsBinding.instance.addPostFrameCallback((_) {
          if (mounted) { _syncInsets(insets); _syncSelection(); }
        });
        final content = Stack(children: [
          Positioned.fill(left: companion, right: rail, bottom: bottom,
            child: EngineRendererView(onPartPicked: _handlePartPicked)),
          Positioned.fill(left: companion, right: rail, bottom: bottom,
            child: Offstage(offstage: _building || _workbench,
              child: _PartLabelOverlay(monitor: _monitor, labels: _partLabels, selected: _selectedPart))),
          // Ring end-gap dimension, projected by native between the cut
          // faces. Only meaningful while the repair macro exposes the gap.
          Positioned.fill(left: companion, right: rail, bottom: bottom,
            child: ValueListenableBuilder<ConsoleSnapshot?>(
              valueListenable: _monitor,
              builder: (context, data, _) {
                final dim = _dimensionOf(data?.state);
                if (!dim.valid || !_repair || _buildConsole) return const SizedBox.shrink();
                return IgnorePointer(child: DimensionOverlay(
                  endpoints: dim.endpoints, valueMm: dim.valueMm));
              })),
          Positioned(right: 0, bottom: 0,
            width: docked ? width : (rail > 0 ? rail : 360), height: controlsHeight,
            child: Offstage(offstage: _workbench || _repair,
              child: EngineControlsPanel(
                key: _controlsKey, compact: docked, expanded: docked && _expanded,
                spatial: widget.initialWorkbench, onPageChanged: _pageChanged,
                onBenchFocus: _focus, onRepair: _openRepair,
                selectedPart: _selectedPart, partLabels: _partLabels,
                onPartPicked: _handlePartPicked, onCollapse: _collapse,
                onSnapshot: _snapshot,
                onToggleSize: docked ? () => setState(() => _expanded = !_expanded) : null,
              ))),
          if (_repair) Positioned(right: 0, bottom: 0, width: docked ? width : rail, height: controlsHeight,
            child: ValueListenableBuilder<ConsoleSnapshot?>(valueListenable: _monitor,
              builder: (context, data, _) {
                final s = data?.state;
                return RepairInspector(canService: s != null && s.isTwoStroke && (s.state == 0 || s.state == 5),
                  cylinder: s?.focusCylinder ?? 0, onFocus: _focus, onClose: _closeRepair,
                  onJobChanged: (active) => setState(() => _job = active));
              })),
          if (viewHeight >= 105 && viewWidth >= 200)
            Positioned(top: 0, height: 48, left: companion, right: rail, child: DecoratedBox(
              decoration: const BoxDecoration(gradient: LinearGradient(begin: Alignment.topCenter, end: Alignment.bottomCenter,
                colors: [Color(0xe80d1013), Color(0x000d1013)])),
              child: Padding(padding: const EdgeInsets.symmetric(horizontal: 4), child: _header(viewWidth)))),
          if (_picked != null && space > 140) Positioned(top: 44, left: companion + 8,
            width: math.min(viewWidth - 16, 364),
            child: ConstrainedBox(constraints: BoxConstraints(maxHeight: space - 52),
              child: SingleChildScrollView(child: _partCard(_picked!)))),
          if (space > 290 || (!_building && space > 110 && viewWidth > 215))
            Positioned(right: rail + 8, bottom: bottom + obstruction + 8 + (_building ? 50 : 0),
              child: _workbench
                ? AnimatedOpacity(
                    opacity: _toolsVisible ? 1 : 0,
                    duration: const Duration(milliseconds: 220),
                    child: IgnorePointer(ignoring: !_toolsVisible,
                      child: CameraControls(compact: space <= 290)))
                : CameraControls(compact: space <= 290)),
          if (_workbench && space > 110)
            Positioned(left: 8, bottom: bottom + obstruction + 8, child: _workbenchFrameBar()),
          if (_building && space > 138)
            Positioned(left: companion + 8, bottom: bottom + 8, child: _focusBar()),
          if (companion > 0)
            Positioned(left: 0, top: 0, bottom: 0, width: companion,
              child: ValueListenableBuilder<ConsoleSnapshot?>(valueListenable: _monitor,
                builder: (context, data, _) => data == null ? const SizedBox.shrink() : ConsoleCompanion(data))),
          if (_workbench) Positioned(left: 10, right: 10, bottom: 10,
            child: Center(child: ConstrainedBox(constraints: BoxConstraints(maxWidth: 580, maxHeight: height * .64),
              child: NotificationListener<SizeChangedLayoutNotification>(
                onNotification: (_) { _measureDock(); return true; },
                child: SizeChangedLayoutNotifier(key: _dockKey, child: _SpatialWorkbenchDock(
                  monitor: _monitor, controlsKey: _controlsKey, cut: _cut, timeline: _timeline,
                  onToggleCut: () => setState(() { _cut = !_cut; _timeline = false; }),
                  onToggleTimeline: () => setState(() { _timeline = !_timeline; _cut = false; }),
                  onOpenPage: _openConsolePage, onRepair: _openRepair,
                )),
              )))),
        ]);
        // Any pointer activity over the workbench wakes the faded tools.
        return _workbench
          ? Listener(
              behavior: HitTestBehavior.translucent,
              onPointerDown: (_) => _wakeTools(),
              onPointerMove: (_) => _wakeTools(),
              onPointerHover: (_) => _wakeTools(),
              child: content)
          : content;
      })),
    ),
  );
}

class _Plate extends StatelessWidget {
  const _Plate({required this.child});
  final Widget child;

  @override
  Widget build(BuildContext context) => Material(
    color: const Color(0xf014181b),
    shape: const RoundedRectangleBorder(borderRadius: BorderRadius.all(Radius.circular(12)),
      side: BorderSide(color: InkTone.edge)),
    clipBehavior: Clip.antiAlias, child: child,
  );
}

class _SpatialWorkbenchDock extends StatelessWidget {
  const _SpatialWorkbenchDock({required this.monitor, required this.controlsKey,
    required this.cut, required this.timeline, required this.onToggleCut,
    required this.onToggleTimeline, required this.onOpenPage, required this.onRepair});
  final ValueNotifier<ConsoleSnapshot?> monitor;
  final GlobalKey<EngineControlsPanelState> controlsKey;
  final bool cut, timeline;
  final VoidCallback onToggleCut, onToggleTimeline, onRepair;
  final ValueChanged<int> onOpenPage;

  @override
  Widget build(BuildContext context) => ValueListenableBuilder<ConsoleSnapshot?>(
    valueListenable: monitor, builder: (context, data, _) {
      final s = data?.state;
      final controls = controlsKey.currentState;
      final active = s?.active ?? false;
      final crank = s != null && (!s.active || s.paused);
      final clipZ = controls?.clipZ ?? 2.0;
      return Column(mainAxisSize: MainAxisSize.min, crossAxisAlignment: CrossAxisAlignment.stretch, children: [
        if (timeline && s != null) Flexible(child: SingleChildScrollView(child: CycleTimelineRoll(
          state: s, tune: data!.appliedTune, compact: true,
          onScrubAngle: (deg) => controls?.scrubAngle(deg),
          onHandCrankDelta: (delta) => controls?.handCrank(delta),
          onSetTimeScale: (scale) => controls?.setTimeScale(scale),
        ))),
        if (cut) Flexible(child: SingleChildScrollView(child: _Plate(child: Row(children: [
          const Padding(padding: EdgeInsets.only(left: 12), child: Text('Section', style: TextStyle(fontSize: 12))),
          Expanded(child: Slider(key: const Key('workbench-clip-slider'), min: -.75, max: 2,
            value: clipZ.clamp(-.75, 2.0), onChanged: (z) => controls?.setClipZ(z > 1.85 ? 2 : z))),
          TextButton(onPressed: clipZ < 1.9 ? () => controls?.setClipZ(2) : null, child: Text(clipZ < 1.9 ? 'Reset' : 'Off')),
        ])))),
        if (timeline || cut) const SizedBox(height: 6),
        _Plate(child: Column(mainAxisSize: MainAxisSize.min, children: [
          Padding(padding: const EdgeInsets.fromLTRB(8, 7, 6, 7), child: SizedBox(height: 44,
            child: Row(spacing: 4, children: [
              Expanded(flex: 5, child: FilledButton(key: const Key('workbench-start-stop'),
                style: FilledButton.styleFrom(minimumSize: const Size(0, 44), padding: const EdgeInsets.symmetric(horizontal: 8),
                  backgroundColor: active ? InkTone.stop : InkTone.accent),
                onPressed: s == null ? null : controls?.toggleStartStop,
                child: FittedBox(fit: BoxFit.scaleDown, child: Row(spacing: 7, children: [
                  Icon(active ? Icons.stop_rounded : Icons.power_settings_new, size: 18),
                  Text(active ? 'Stop' : 'Start', style: const TextStyle(fontWeight: FontWeight.w700)),
                ])))),
              Expanded(flex: 5, child: Tooltip(message: crank ? 'Drag to hand-crank' : 'Open Run controls',
                child: GestureDetector(key: const Key('workbench-hand-crank'), behavior: HitTestBehavior.opaque,
                  onTap: () => onOpenPage(0),
                  onHorizontalDragUpdate: crank ? (d) => controls?.handCrank(d.delta.dx * 1.4) : null,
                  child: Center(child: FittedBox(fit: BoxFit.scaleDown, child: Row(spacing: 5, children: [
                    if (crank) const Icon(Icons.rotate_right_rounded, size: 18, color: InkTone.muted),
                    Text(crank ? '${s.angleDeg.floor()}°' : '${s?.actualRpm.round() ?? 0} rpm',
                      style: instrumentStyle.copyWith(fontSize: 15, color: active ? InkTone.running : InkTone.ink)),
                  ])))))),
              IconButton(tooltip: 'Cycle timing', key: const Key('workbench-timeline-toggle'),
                onPressed: onToggleTimeline, color: timeline ? InkTone.accent : InkTone.muted, icon: const Icon(Icons.graphic_eq, size: 21)),
              IconButton(tooltip: 'Section cut', key: const Key('workbench-cut-toggle'),
                onPressed: onToggleCut, color: cut || clipZ < 1.9 ? InkTone.accent : InkTone.muted, icon: const Icon(Icons.content_cut, size: 19)),
            ]))),
          const Divider(height: 1),
          Row(children: [
            for (final (page, title, icon) in const [
              (0, 'Run', Icons.play_circle_outline), (1, 'Lab', Icons.science_outlined),
              (2, 'Build', Icons.tune_rounded), (3, 'Repair', Icons.home_repair_service_outlined),
            ]) if (page != 3 || s?.isTwoStroke == true)
              Expanded(child: InkWell(key: Key('workbench-open-${title.toLowerCase()}'),
                onTap: page == 3 ? onRepair : () => onOpenPage(page),
                child: SizedBox(height: 56, child: Column(mainAxisAlignment: MainAxisAlignment.center, children: [
                  Icon(icon, size: 20, color: page == 3 && s?.state == 5 ? InkTone.warning : InkTone.ink),
                  const SizedBox(height: 3),
                  Flexible(child: FittedBox(fit: BoxFit.scaleDown, child: Text(title, style: const TextStyle(fontWeight: FontWeight.w600, fontSize: 12)))),
                ])))),
          ]),
        ])),
      ]);
    });
}

/// Reserve the chosen label first; other parts can move aside or hide, but
/// their hit targets must never overlap it or each other.
class _PartLabelOverlay extends StatelessWidget {
  const _PartLabelOverlay({required this.monitor, required this.labels, required this.selected});
  final ValueNotifier<ConsoleSnapshot?> monitor;
  final ValueNotifier<bool> labels;
  final ValueNotifier<int?> selected;

  @override
  Widget build(BuildContext context) => ListenableBuilder(
    listenable: Listenable.merge([monitor, labels, selected]), builder: (context, _) {
      final s = monitor.value?.state;
      if (s == null || !labels.value || s.partAnchors.length < 7 || s.partAnchorMask == 0) {
        return const SizedBox.shrink();
      }
      return LayoutBuilder(builder: (context, box) {
        final chosen = selected.value;
        final ids = [if (chosen != null) chosen, for (int i = 0; i < 7; i++) if (i != chosen) i];
        final taken = <Rect>[];
        final children = <Widget>[];
        for (final i in ids) {
          if (!s.partHasAnchor(i) || i >= s.partLabels.length) continue;
          final anchor = s.partAnchors[i];
          final x = anchor.dx * box.maxWidth, y = anchor.dy * box.maxHeight;
          const style = TextStyle(fontSize: 11, fontWeight: FontWeight.w600, color: InkTone.ink);
          final painter = TextPainter(text: TextSpan(text: s.partLabels[i], style: style),
            textDirection: TextDirection.ltr, maxLines: 1)..layout();
          final w = painter.width + 16;
          painter.dispose();
          const h = 22.0;
          for (final point in [Offset(x-w/2,y-h/2), Offset(x-w/2,y-h-8), Offset(x-w/2,y+8),
            Offset(x+8,y-h/2), Offset(x-w-8,y-h/2), Offset(x-w/2,y-h-16), Offset(x-w/2,y+16)]) {
            final rect = Rect.fromLTWH(point.dx.clamp(2.0, math.max(2.0, box.maxWidth-w-2)),
              point.dy.clamp(2.0, math.max(2.0, box.maxHeight-h-2)), w, h);
            if (taken.any((r) => r.overlaps(rect.inflate(2)))) continue;
            taken.add(rect);
            children.add(Positioned.fromRect(rect: rect, child: Material(color: Colors.transparent,
              child: InkWell(key: Key('part-label-$i'), onTap: () => selected.value = chosen == i ? null : i,
                child: Container(alignment: Alignment.center, decoration: BoxDecoration(
                  color: chosen == i ? InkTone.selected : InkTone.bed.withValues(alpha: .86),
                  border: Border.all(color: chosen == i ? InkTone.accent : InkTone.muted),
                  borderRadius: BorderRadius.circular(4)),
                  child: Text(s.partLabels[i], maxLines: 1, overflow: TextOverflow.ellipsis, style: style))))));
            break;
          }
        }
        return Stack(clipBehavior: Clip.none, children: children);
      });
    });
}

/// Ring-gap dimension payload echoed by the renderer. Native only sets
/// dimValid when a ring is selected and both cut-face points project
/// on-screen; malformed values mean "no dimension", never a guess.
({List<double> endpoints, double valueMm, bool valid}) _dimensionOf(
    EngineControlsState? state) {
  const none = (endpoints: <double>[], valueMm: 0.0, valid: false);
  if (state == null || !state.dimValid ||
      state.dimEndpoints.length != 4 || !state.dimValueMm.isFinite) {
    return none;
  }
  for (final v in state.dimEndpoints) {
    if (!v.isFinite) return none;
  }
  return (endpoints: state.dimEndpoints, valueMm: state.dimValueMm, valid: true);
}

/// Drafting-style dimension between the two projected ring cut faces.
/// [endpoints] is [ax, ay, bx, by], normalized 0..1 with origin top-left —
/// the same convention as partAnchors. Draws extension lines from the metal
/// points, a dimension line with end ticks, and the measured value on a dark
/// plate. The label dodges the endpoints and the viewport edges; it is never
/// clipped.
class DimensionOverlay extends StatelessWidget {
  const DimensionOverlay({
    super.key,
    required this.endpoints,
    required this.valueMm,
    this.valid = true,
  });

  final List<double> endpoints;
  final double valueMm;
  final bool valid;

  bool get _usable {
    if (!valid || endpoints.length != 4 || !valueMm.isFinite) return false;
    for (final v in endpoints) {
      if (!v.isFinite) return false;
    }
    return true;
  }

  @override
  Widget build(BuildContext context) {
    if (!_usable) return const SizedBox.shrink();
    return Semantics(
      key: const Key('dimension-overlay-label'),
      container: true,
      readOnly: true,
      label: 'Ring end gap ${valueMm.toStringAsFixed(3)} mm',
      child: CustomPaint(
        painter: _DimensionPainter(endpoints: endpoints, valueMm: valueMm),
        size: Size.infinite,
      ),
    );
  }
}

class _DimensionPainter extends CustomPainter {
  _DimensionPainter({required this.endpoints, required this.valueMm});

  final List<double> endpoints;
  final double valueMm;

  static const _reach = 18.0; // extension-line offset from the metal points
  static const _margin = 4.0;

  @override
  void paint(Canvas canvas, Size size) {
    final a = Offset(endpoints[0] * size.width, endpoints[1] * size.height);
    final b = Offset(endpoints[2] * size.width, endpoints[3] * size.height);
    final delta = b - a;
    final length = delta.distance;
    if (length < 2 || size.width < 24 || size.height < 24) return;
    final dir = delta / length;
    var normal = Offset(-dir.dy, dir.dx);
    final mid = (a + b) / 2;
    // Push the dimension line toward the side with more room.
    if (!_inside(mid + normal * _reach, size)) normal = -normal;
    final ea = a + normal * _reach, eb = b + normal * _reach;

    final line = Paint()
      ..color = InkTone.accent
      ..strokeWidth = 1.4
      ..style = PaintingStyle.stroke
      ..strokeCap = StrokeCap.round;
    final faint = Paint()
      ..color = InkTone.accent.withValues(alpha: .55)
      ..strokeWidth = 1.0
      ..strokeCap = StrokeCap.round;
    final dot = Paint()..color = InkTone.accent;
    // Extension lines run from the cut faces past the dimension line.
    canvas.drawLine(a, ea + normal * 4, faint);
    canvas.drawLine(b, eb + normal * 4, faint);
    canvas.drawLine(ea, eb, line);
    final tick = (dir + normal) * 4.5;
    canvas.drawLine(ea - tick, ea + tick, line);
    canvas.drawLine(eb - tick, eb + tick, line);
    canvas.drawCircle(a, 2, dot);
    canvas.drawCircle(b, 2, dot);

    final text = TextPainter(
      text: TextSpan(
        text: '${valueMm.toStringAsFixed(3)} mm',
        style: instrumentStyle.copyWith(
          color: InkTone.accent, fontSize: 12, fontWeight: FontWeight.w600),
      ),
      textDirection: TextDirection.ltr,
      maxLines: 1,
    )..layout();
    const pad = EdgeInsets.symmetric(horizontal: 7, vertical: 3);
    final w = text.width + pad.horizontal, h = text.height + pad.vertical;
    final rect = _labelRect(mid + normal * _reach, normal, w, h, size, [a, b]);
    final plate = RRect.fromRectAndRadius(rect, const Radius.circular(4));
    canvas.drawRRect(plate, Paint()..color = const Color(0xf00d1013));
    canvas.drawRRect(plate, Paint()
      ..color = InkTone.edge
      ..style = PaintingStyle.stroke
      ..strokeWidth = 1);
    text.paint(canvas, rect.topLeft + Offset(pad.left, pad.top));
    text.dispose();
  }

  bool _inside(Offset p, Size size) =>
      p.dx >= _margin && p.dy >= _margin &&
      p.dx <= size.width - _margin && p.dy <= size.height - _margin;

  /// Prefer a plate clear of the header strip, the endpoints and the edges;
  /// fall back to a clamped position so the value is never clipped.
  Rect _labelRect(Offset center, Offset normal, double w, double h,
      Size size, List<Offset> avoid) {
    Rect at(Offset c) => Rect.fromCenter(center: c, width: w, height: h);
    bool ok(Rect r, {bool clearHeader = true}) =>
        r.left >= _margin && r.top >= (clearHeader ? 52 : _margin) &&
        r.right <= size.width - _margin && r.bottom <= size.height - _margin &&
        avoid.every((p) => !r.inflate(2).contains(p));
    final candidates = [
      center,
      center + normal * (h / 2 + 10),
      center - normal * (h / 2 + 10),
      center + normal * (h + 14),
      center - normal * (h + 14),
    ];
    for (final clearHeader in [true, false]) {
      for (final c in candidates) {
        final r = at(c);
        if (ok(r, clearHeader: clearHeader)) return r;
      }
    }
    return at(Offset(
      center.dx.clamp(w / 2 + _margin, math.max(w / 2 + _margin, size.width - w / 2 - _margin)),
      center.dy.clamp(h / 2 + _margin, math.max(h / 2 + _margin, size.height - h / 2 - _margin)),
    ));
  }

  @override
  bool shouldRepaint(_DimensionPainter oldDelegate) {
    if (oldDelegate.valueMm != valueMm ||
        oldDelegate.endpoints.length != endpoints.length) {
      return true;
    }
    for (var i = 0; i < endpoints.length; i++) {
      if (oldDelegate.endpoints[i] != endpoints[i]) return true;
    }
    return false;
  }
}
