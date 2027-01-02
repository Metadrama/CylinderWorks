import 'dart:async';
import 'dart:convert';

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import '../reference/reference_lab.dart';
import 'bench_channel.dart';
import 'bench_specs.dart';
import 'parts_editor.dart';
import 'console_companion.dart';
import 'cycle_timeline.dart';
import 'dyno.dart';
import 'engine_state.dart';
import 'explore_model.dart';
import 'gamepad.dart';
import 'workshop.dart';
import 'inspection.dart';
import 'instruments.dart';
import 'monitoring_overlay.dart';
import 'pressure_trace.dart';
import 'precision_reel.dart';
import 'throttle.dart';

export 'engine_state.dart' show EngineControlsState;

const _controls = MethodChannel('engine/controls');
const _faults = [
  'Healthy',
  'Weak battery',
  'No spark',
  'Rich / flooded',
  'Fuel starvation',
  'Blocked cooling',
  'Fouled plug',
  'Worn rings',
];
final _speeds = {1.0: '1×', .25: '¼×', .1: '⅒×', .025: '1/40×'};

enum _BuildPage {
  home('Build'), parts('Parts'), geometry('Geometry'), tuner('Tune'),
  fluids('Fuel & oil'), builds('Saved builds');
  const _BuildPage(this.title);
  final String title;
}

enum _Page { run, lab, build }
const _pageLabels = ['Run', 'Lab', 'Build'];
enum _LabTab { cycle, gauges, dyno, health, whatIf }
const _labLabels = ['Cycle', 'Gauges', 'Dyno', 'Health', 'What-if'];
enum _Mode { outside, cutaway, motion, flow, combustion, parts, heat, wear }
const _modeLabels = {
  _Mode.outside: 'Outside',
  _Mode.cutaway: 'Cutaway',
  _Mode.motion: 'Mechanism',
  _Mode.flow: 'Gas flow',
  _Mode.combustion: 'Combustion',
  _Mode.parts: 'Parts',
  _Mode.heat: 'Heat',
  _Mode.wear: 'Wear',
};

String _trimmed(double value, int digits) {
  final text = value.toStringAsFixed(digits);
  return text.contains('.') ? text.replaceFirst(RegExp(r'\.?0+$'), '') : text;
}

class ReferenceLabButton extends StatelessWidget {
  const ReferenceLabButton({super.key, required this.onPressed});
  final VoidCallback onPressed;

  @override
  Widget build(BuildContext context) => TextButton(
    onPressed: onPressed,
    style: TextButton.styleFrom(
      foregroundColor: InkTone.accent, backgroundColor: InkTone.selected,
      shape: keyShape, padding: const EdgeInsets.symmetric(horizontal: 8),
      minimumSize: const Size(0, 40), visualDensity: VisualDensity.standard,
    ),
    child: const FittedBox(fit: BoxFit.scaleDown, child: Row(spacing: 6, children: [
      Icon(Icons.menu_book_outlined, size: 16),
      Text('Reference Lab', style: TextStyle(fontSize: 12, fontWeight: FontWeight.w600)),
    ])),
  );
}

class EngineControlsPanel extends StatefulWidget {
  const EngineControlsPanel({
    super.key,
    this.onStateChanged,
    this.onSnapshot,
    this.compact = false,
    this.expanded = false,
    this.onToggleSize,
    this.onCollapse,
    this.onPartPicked,
    this.selectedPart,
    this.partLabels,
    this.spatial = false,
    this.onPageChanged,
    this.onBenchFocus,
    this.onBenchBack,
    this.onRepair,
  });

  final bool spatial;
  final ValueChanged<int>? onPageChanged, onBenchFocus;
  final VoidCallback? onBenchBack, onRepair;

  final ValueChanged<EngineControlsState>? onStateChanged;
  final ValueChanged<ConsoleSnapshot?>? onSnapshot;
  final bool compact, expanded;
  final VoidCallback? onToggleSize;
  final VoidCallback? onCollapse;
  final ValueChanged<int>? onPartPicked;
  // Optional shared state for the viewport part-label overlay.
  final ValueNotifier<int?>? selectedPart;
  final ValueNotifier<bool>? partLabels;

  @override
  State<EngineControlsPanel> createState() => EngineControlsPanelState();
}

class EngineControlsPanelState extends State<EngineControlsPanel> {
  EngineControlsState _state = const EngineControlsState();
  bool _connected = false;
  _Page _page = _Page.run;
  _LabTab _labTab = _LabTab.cycle;
  _Mode _mode = _Mode.cutaway;
  double _clipZ = 2.0; // >= 1.9 disables section plane
  final _stateNotifier = ValueNotifier<EngineControlsState>(const EngineControlsState());
  final _rawNotifier = ValueNotifier<Map<String, Object?>?>(null);

  double get clipZ => _clipZ;
  void openPage(int index) => _select(_Page.values[index.clamp(0, _Page.values.length - 1)]);
  void inspectPart(int part, int cylinder) {
    final selected = BenchPart.fromPick(part);
    if (!widget.spatial || selected == null || _applying || _shopBusy) return;
    if (_connected && !_state.isTwoStroke) return;
    final slot = cylinder.clamp(0, _config.cylinders - 1);
    if (_configDirty && slot != _benchCylinder) {
      _storageWarning('Apply or reset the draft before changing cylinder.');
      return;
    }
    final changed = slot != _benchCylinder;
    _pickBenchCylinder(slot);
    final entering = !_inBuild;
    if (entering) _select(_Page.build, picked: true);
    if (!entering && changed) _readSpec();
    _showBuildPage(_BuildPage.parts, part: selected);
  }

  void _pickBenchCylinder(int slot) {
    final changed = slot != _benchCylinder;
    _benchCylinder = slot;
    if (slot < _state.cylinders && (changed || slot != _state.focusCylinder)) {
      _focusAll = false;
      _send('setFocusCylinder', {'slot': slot});
    }
  }

  bool backInBuild() {
    if (!_inBuild || _buildPage == _BuildPage.home) return false;
    _showBuildPage(_part != null ? _BuildPage.parts : _BuildPage.home);
    return true;
  }

  void _showBuildPage(_BuildPage page, {BenchPart? part}) {
    if (_scroll.hasClients) _scroll.jumpTo(0);
    setState(() {
      _buildPage = page;
      _part = part;
    });
    widget.onBenchFocus?.call(part?.target ?? 0);
  }

  /// The shell owns enter/exit. Repost the retained visual draft only once
  /// the native bench is open again; values are never applied on navigation.
  void resumeBuildPreview() {
    if (_inBuild && _spec != null && !_applying) _previewBuild();
  }

  void refreshBench() {
    if (!widget.spatial) return;
    _invalidateShop();
    _send('getControls');
    if (!_configDirty && !_applying) _readSpec();
  }

  void openViewSheet() => _openViewSheet();
  void openSettingsDialog() => _openSettingsDialog();

  bool _referenceOpen = false;

  Future<void> openReferenceLab() async {
    final bench = ModalRoute.of(context);
    if (_referenceOpen || bench == null || !bench.isCurrent) return;
    if (_applying || _shopBusy) {
      _storageWarning('Finish the current workshop operation first.');
      return;
    }
    setState(() => _referenceOpen = true);
    var resume = false;
    try {
      // Drain any pending start/pull before deciding whether we own a pause.
      // Ordinary commands and polling stay gated through the return transition.
      await _tail;
      if (!mounted || !bench.isCurrent) return;
      await _enqueue('getControls');
      if (!mounted || !bench.isCurrent) return;
      if (!_connected) {
        _storageWarning('Could not check engine status. Try again in a moment.');
        return;
      }
      if (_dyno.pulling) {
        _storageWarning('Finish the dyno pull before opening Reference Lab.');
        return;
      }
      if ((_state.active || _state.state == 4) && !_state.paused) {
        await _enqueue('setPaused', {'paused': true});
        if (!mounted) return;
        if (!_connected || !_state.paused || _dyno.pulling) {
          _storageWarning('Could not pause the engine. Reference Lab stayed closed.');
          return;
        }
        resume = true;
      }
      if (!bench.isCurrent) return;
      final route = MaterialPageRoute<void>(builder: (_) => const ReferenceLabScreen());
      await Navigator.of(context).push(route);
      await route.completed;
    } finally {
      if (mounted && resume) {
        await _enqueue('setPaused', {'paused': false});
        if (mounted && (!_connected || _state.paused)) {
          _storageWarning('Could not resume the engine. Check Run controls.');
        }
      }
      if (mounted) setState(() => _referenceOpen = false);
    }
  }

  void toggleStartStop() {
    if (!_connected) return;
    _send('setRpm', {'rpm': _state.active ? 0.0 : _idle});
  }
  void setClipZ(double z) {
    setState(() => _clipZ = z);
    _send('setClipZ', {'z': z});
  }
  void handCrank(double deltaDeg) {
    if (!_connected) return;
    _send('handCrank', {'deltaDeg': deltaDeg});
  }
  void scrubAngle(double degrees) {
    if (!_connected) return;
    _sendPreview(degrees);
  }
  void setTimeScale(double scale) {
    if (!_connected) return;
    _send('setTimeScale', {'scale': scale});
  }
  void isolatePart(int? part) {
    if (part == null) {
      _clearIsolation();
    } else {
      _selectPart(part);
    }
  }
  bool _diagnostics = false;
  // The next lab target survives stops, cold resets and mechanical operation.
  double _idle = 1200;
  EngineConfigValues _config = const EngineConfigValues();
  EngineTuneValues _tune = const EngineTuneValues();
  EngineTuneValues _appliedTune = const EngineTuneValues();
  DynoState _dyno = const DynoState();
  _BuildPage _buildPage = _BuildPage.home;
  BenchPart? _part;
  BenchSpec? _spec, _fittedSpec;
  int _benchCylinder = 0;
  int get benchCylinder => _benchCylinder;
  bool get hasDraft => _configDirty;
  bool get _inBuild => widget.spatial && _page == _Page.build && _state.isTwoStroke;
  bool _applying = false, _awaitingControls = false, _shopBusy = false;
  int _specRequest = 0, _previewRequest = 0, _shopRequest = 0;
  String? _benchError, _shopError;
  Map<String, dynamic> _previewData = const {};
  Map<String, dynamic>? _results;
  Iterable<SpecField> get _specChanges => _spec == null || _fittedSpec == null
      ? const [] : _spec!.changes(_fittedSpec!);
  bool get _configDirty => !_config.sameAs(_state.configValues) ||
      !_tune.sameAs(_appliedTune) || _specChanges.isNotEmpty;
  String _library = '', _savedRun = '';
  String? _pullConditions;
  double _pullLoad = 2;
  bool _loadingWorkshop = false, _libraryReady = false;
  String? _libraryError;
  int _draftRevision = 0;
  double? _dragIdle, _dragAngle, _dragScrew;
  final _scroll = ScrollController(keepScrollOffset: false);
  final _settings = GlobalKey();
  final _gamepad = GlobalKey<GamepadControlsState>();
  Timer? _poll;
  Future<void> _tail = Future.value();
  int _revision = 0;
  bool _busy = false;

  // Multi-cylinder inspection focus. Count is fitted; focus is immediate.
  bool _focusAll = true;
  bool _labelsOn = true;
  int? _isolatedPart;
  int? _savedMask;
  bool _savedAssembled = false;
  int? _savedCamera;
  _Mode _savedMode = _Mode.cutaway;
  late final ValueNotifier<int?> _partNotifier;
  late final ValueNotifier<bool> _labelsNotifier;
  bool _ownsPartNotifier = false, _ownsLabelsNotifier = false;

  ConsoleSnapshot get _snapshot => ConsoleSnapshot(_state, _config, _appliedTune, _tune);

  void _stepPage(int delta) {
    // PageSequence steps the four primary workspaces.
    _select(_Page.values[(_page.index + delta) % _Page.values.length]);
  }

  @override
  void initState() {
    super.initState();
    _partNotifier = widget.selectedPart ?? ValueNotifier<int?>(null);
    _ownsPartNotifier = widget.selectedPart == null;
    _labelsNotifier = widget.partLabels ?? ValueNotifier<bool>(false);
    _ownsLabelsNotifier = widget.partLabels == null;
    _partNotifier.addListener(_onPartNotifier);
    _controls.setMethodCallHandler((call) async {
      if (call.method == 'partPicked') {
        final args = call.arguments;
        final part = args is Map ? (args['part'] as num?)?.toInt() : null;
        if (mounted && part != null) widget.onPartPicked?.call(part);
      }
      return null;
    });
    _send('getControls');
    // Avoid sampling the same crank angle every cycle at 1,200 rpm (100 ms).
    _poll = Timer.periodic(const Duration(milliseconds: 73), (_) {
      if (!_busy) _send('getControls');
    });
  }

  @override
  void dispose() {
    _controls.setMethodCallHandler(null);
    _poll?.cancel();
    _scroll.dispose();
    _stateNotifier.dispose();
    _rawNotifier.dispose();
    _partNotifier.removeListener(_onPartNotifier);
    if (_ownsPartNotifier) _partNotifier.dispose();
    if (_ownsLabelsNotifier) _labelsNotifier.dispose();
    super.dispose();
  }

  void _syncPartValue(int? part) {
    if (_partNotifier.value == part) return;
    _partNotifier.value = part;
  }

  void _onPartNotifier() {
    final part = _partNotifier.value;
    if (part == null) {
      if (_isolatedPart != null) _clearIsolation();
    } else if (part != _isolatedPart) {
      _selectPart(part);
    }
  }

  void _send(String method, [Map<String, Object?>? args, EngineTuneValues? followTune]) {
    if (!_referenceOpen) _enqueue(method, args, followTune);
  }

  // Serialize complete operations, including resume after a paused Start/Stop
  // and restoring the lab governor. No stale poll can overwrite a command.
  Future<void> _enqueue(String method, [Map<String, Object?>? args, EngineTuneValues? followTune]) {
    final revision = ++_revision;
    final draft = _draftRevision;
    _busy = true;
    _tail = _tail.then((_) async {
      if (!mounted) return;
      Map<String, Object?>? result;
      try {
        result = await _controls.invokeMapMethod<String, Object?>(method, args);
        if (!mounted) return;
        if (followTune != null && result != null && result.isNotEmpty) {
          result = await _controls.invokeMapMethod<String, Object?>('setTune', followTune.toMap());
        } else if (method == 'setRpm' && args?['activeOnly'] != true && result?['paused'] == true) {
          result = await _controls.invokeMapMethod<String, Object?>(
            'setPaused', {'paused': false},
          );
        } else if (method == 'setIdle' && args?['mechanical'] == false) {
          final switched = EngineControlsState.fromMap(result);
          if (switched.mechanicalIdle == false && switched.active && switched.rpm != _idle) {
            result = await _controls.invokeMapMethod<String, Object?>(
              'setRpm', {'rpm': _idle, 'activeOnly': true},
            );
          }
        }
      } on MissingPluginException {
        // The platform view may still be attaching.
        result = null;
      } on PlatformException {
        result = null;
      } finally {
        if (revision == _revision) _busy = false;
      }
      if (!mounted || revision != _revision) return;
      if (result == null || result.isEmpty) {
        if (_connected) {
          setState(() => _connected = false);
          widget.onSnapshot?.call(null);
        }
        return;
      }
      final next = EngineControlsState.fromMap(result);
      if (!_loadingWorkshop && (widget.spatial || result.containsKey('pullStatus'))) _readWorkshop();
      final newEngine = _state.engineId != next.engineId || !_connected;
      final adopt = _awaitingControls || !_configDirty || (draft == _draftRevision &&
          (method == 'setConfig' || method == 'setTune'));
      bool resetPart = false;
      var stalledNow = false;
      setState(() {
        final old = _state;
        final changedEngine = old.engineId != next.engineId;
        final changedCount = old.cylinders != next.cylinders;
        final changedFocus = old.focusCylinder != next.focusCylinder;
        stalledNow = next.stalled && !old.stalled;
        if (changedEngine || method == 'resetCold' || next.paused != old.paused ||
            next.mechanicalIdle != old.mechanicalIdle || changedCount || changedFocus) {
          _clearDrag();
        }
        if (changedEngine) {
          _mode = _Mode.cutaway;
          _focusAll = true;
          if (_isolatedPart != null) {
            _isolatedPart = null;
            _savedMask = null;
            resetPart = true;
          }
        } else if (changedCount) {
          _focusAll = true;
          if (_isolatedPart != null) {
            _isolatedPart = null;
            _savedMask = null;
            resetPart = true;
          }
        }
        _state = next;
        _stateNotifier.value = next;
        _rawNotifier.value = result;
        _connected = true;
        if (next.active && next.mechanicalIdle != true) _idle = next.rpm;
        _idle = _idle.clamp(next.minIdle, _maxIdle);
        _dyno = DynoState.fromMap(result);
        _appliedTune = EngineTuneValues.fromMap(result);
        if (adopt) {
          _config = next.configValues;
          _tune = _appliedTune;
        }
        if (_awaitingControls) {
          _awaitingControls = _applying = false;
          _benchCylinder = next.focusCylinder;
        }
        if (widget.spatial) {
          if (changedFocus || changedEngine || changedCount || next.active || next.state != old.state ||
              next.fault != old.fault || method == 'resetCold' || method == 'rebuild') {
            _invalidateShop();
          }
          if (changedEngine && !next.isTwoStroke) {
            _specRequest++;
            _spec = _fittedSpec = null;
            _part = null;
            _buildPage = _BuildPage.home;
          }
        }
      });
      if (_inBuild && newEngine && !_configDirty && !_applying) {
        _benchCylinder = next.focusCylinder;
        _readSpec();
      }
      if (resetPart) _syncPartValue(null);
      if (stalledNow && _scroll.hasClients) {
        WidgetsBinding.instance.addPostFrameCallback((_) {
          if (mounted && _scroll.hasClients) _scroll.jumpTo(0);
        });
      }
      widget.onStateChanged?.call(next);
      widget.onSnapshot?.call(_snapshot);
    });
    return _tail;
  }

  double get _maxIdle => _state.maxIdle > _state.minIdle ? _state.maxIdle : _state.minIdle + 1000;

  void _clearDrag() {
    _dragAngle = null;
    _dragIdle = null;
    _dragScrew = null;
  }

  void _commitIdle(double value) {
    setState(() {
      _idle = value.roundToDouble();
      _dragIdle = null;
    });
    // Native rechecks this condition in case a start failed during the drag.
    if (_state.active) _send('setRpm', {'rpm': _idle, 'activeOnly': true});
  }

  void _setIdle(bool mechanical, double screw) {
    setState(_clearDrag);
    _send('setIdle', {'mechanical': mechanical, 'screw': screw});
  }

  double get _angle =>
      (_dragAngle ?? _state.focusedAngle).clamp(0.0, _state.cycleDeg.toDouble());

  void _sendPreview(double degrees) {
    if (_state.isTwoStroke) {
      _send('setCylinderAngleDegrees', {
        'slot': _state.focusCylinder,
        'degrees': degrees,
      });
    } else {
      _send('setAngleDegrees', {'degrees': degrees});
    }
  }

  void _preview(double degrees) {
    setState(() => _dragAngle = degrees);
    // Drop intermediate poses if the renderer is busy. Always send the final one.
    if (!_busy) _sendPreview(degrees);
  }

  void _stepTo(double target) {
    if (!_connected || _dyno.pulling) return;
    // Stepping is an explicitly paused geometry preview; the running physics
    // state is kept and restored on Resume.
    if (!_state.paused) _send('setPaused', {'paused': true});
    _sendPreview(target);
  }

  void _selectEngine(int id) {
    if (id == _state.engineId) return;
    if (widget.spatial && (_configDirty || _applying || _shopBusy)) {
      _storageWarning('Finish the current build before changing engine.');
      return;
    }
    if (_isolatedPart != null) _clearIsolation();
    setState(() {
      _clearDrag();
      _mode = _Mode.cutaway;
      _focusAll = true;
    });
    _send('setEngine', {'engineId': id});
    _applyMode(_Mode.cutaway, force: true);
    _scroll.jumpTo(0);
  }

  void _select(_Page page, {bool picked = false}) {
    if (_scroll.hasClients) _scroll.jumpTo(0);
    final entering = _page != page;
    setState(() {
      _clearDrag();
      _page = page;
      if (widget.spatial && entering) {
        _invalidateShop();
        _previewRequest++;
        _part = null;
        _buildPage = _BuildPage.home;
      }
    });
    _labelsNotifier.value = page == _Page.lab && _labelsOn;
    if (_inBuild && !_configDirty && !_applying && (entering || _spec == null)) {
      if (!picked) _benchCylinder = _state.focusCylinder;
      _readSpec();
    }
    widget.onPageChanged?.call(page.index);
  }

  void _invalidateShop() {
    _shopRequest++;
    _results = null;
    _shopError = null;
  }

  Future<void> _readSpec() async {
    if (!widget.spatial || !_state.isTwoStroke || _configDirty) return;
    final request = ++_specRequest;
    _previewRequest++;
    setState(() {
      _spec = _fittedSpec = null;
      _previewData = const {};
      _benchError = null;
    });
    try {
      final result = await benchCommand('spec', {'cylinder': _benchCylinder});
      final spec = BenchSpec.fromMap(result);
      if (!mounted || request != _specRequest) return;
      setState(() => _spec = _fittedSpec = spec);
      if (_inBuild) _previewBuild();
    } catch (error) {
      if (mounted && request == _specRequest) setState(() => _benchError = 'Cannot read parts. $error');
    }
  }

  Map<String, dynamic> get _draftArgs => {
    ..._config.toMap(), ..._tune.toMap(), ..._spec!.values, 'cylinder': _benchCylinder,
  };

  Future<void> _previewBuild() async {
    if (!_inBuild || _spec == null || _applying) return;
    final request = ++_previewRequest;
    try {
      final result = await benchCommand('preview', _draftArgs);
      if (!mounted || request != _previewRequest) return;
      setState(() {
        _previewData = result;
        _benchError = null;
      });
    } catch (error) {
      if (mounted && request == _previewRequest) setState(() => _benchError = 'Preview unavailable. $error');
    }
  }

  Future<void> _applyBuild() async {
    if (!_inBuild || _applying || _spec == null || _shopBusy) return;
    _previewRequest++;
    setState(() {
      _applying = true;
      _benchError = null;
      _invalidateShop();
    });
    try {
      final result = await benchCommand('apply', _draftArgs);
      if (!mounted) return;
      final spec = BenchSpec.fromMap(result);
      // The next fresh controls snapshot is authoritative, even if native
      // clamped a value. A poll already in flight is superseded by _send.
      setState(() {
        _spec = _fittedSpec = spec;
        _awaitingControls = true;
      });
      _send('getControls');
    } catch (error) {
      if (!mounted) return;
      setState(() {
        _applying = false;
        _benchError = 'Not applied. $error';
      });
      if (_scroll.hasClients) _scroll.jumpTo(0);
    }
  }

  void _repair() {
    if (_configDirty || _applying || _shopBusy) {
      _storageWarning('Apply or reset your draft in Build before starting a repair.');
      return;
    }
    _previewRequest++;
    _specRequest++;
    setState(_invalidateShop);
    widget.onRepair?.call();
  }

  Future<void> _shop([int? action]) async {
    if (!widget.spatial || _shopBusy || _applying || !_connected || _state.active ||
        _dyno.pulling || (action != null && _configDirty)) {
      return;
    }
    final request = ++_shopRequest;
    final cylinder = _state.focusCylinder;
    setState(() {
      _results = null;
      _shopError = null;
      _shopBusy = true;
    });
    try {
      final result = await benchCommand(action == null ? 'test' : 'service', {
        'cylinder': cylinder, if (action != null) 'action': action,
      });
      if (!mounted) return;
      if (action != null) {
        _send('getControls');
        if (request == _shopRequest) {
          _benchCylinder = cylinder;
          _readSpec();
          _storageWarning('Service complete. Retest the fitted engine.');
        }
      } else if (request == _shopRequest) {
        if (result['valid'] != true) throw StateError('No complete cycle. Check for seizure.');
        setState(() => _results = result);
      }
    } catch (error) {
      if (mounted && request == _shopRequest) setState(() => _shopError = '$error');
    } finally {
      if (mounted) setState(() => _shopBusy = false);
    }
  }

  Future<void> _readWorkshop() async {
    _loadingWorkshop = true;
    _libraryError = null;
    try {
      final raw = await _controls.invokeMethod<String>('getWorkshop');
      if (!mounted) return;
      final data = jsonDecode(raw == null || raw.isEmpty ? '{}' : raw);
      if (data is! Map || (data['library'] != null && data['library'] is! String)) {
        throw const FormatException('Unexpected workshop data.');
      }
      setState(() {
        if (data['library'] is String) _library = data['library'];
        if (data['reference'] is String) _savedRun = data['reference'];
        _libraryReady = true;
      });
    } on Exception {
      if (!mounted) return;
      setState(() => _libraryError = 'Could not load the workshop.');
      _storageWarning(_libraryError!);
    }
  }

  void _storageWarning(String message) {
    if (!mounted) return;
    ScaffoldMessenger.maybeOf(context)?.showSnackBar(SnackBar(content: Text(message)));
  }

  Future<void> _saveWorkshop({String? library, String? reference}) async {
    setState(() {
      _library = library ?? _library;
      _savedRun = reference ?? _savedRun;
    });
    final data = jsonEncode({
      if (!widget.spatial || library != null) 'library': _library,
      if (!widget.spatial || reference != null) 'reference': _savedRun,
    });
    try {
      if (await _controls.invokeMethod<bool>('saveWorkshop', {'data': data}) == true) return;
    } on Exception {
      // Keep the in-memory copy if local storage is unavailable.
    }
    _storageWarning('Workshop changes saved for this session only.');
  }

  void _stage(EngineConfigValues geometry, EngineTuneValues tune, [BenchSpec? spec]) {
    if (_applying || (widget.spatial && (_spec == null || _shopBusy))) return;
    setState(() {
      _draftRevision++;
      // A kit can request matching rings (0). A subsequent manual rebore
      // must keep that kit's size, not silently supply another set.
      if (spec == null && _spec?[SpecField.ringNominalBoreMm] == 0 && geometry.bore != _config.bore) {
        spec = _spec!.edit(SpecField.ringNominalBoreMm, _config.bore);
      }
      _spec = spec ?? _spec;
      _config = geometry.clamped();
      _tune = tune;
      _previewData = const {};
      _benchError = null;
      if (_part == BenchPart.secondRing && _spec?[SpecField.ringCount] == 1) {
        _part = BenchPart.topRing;
      }
    });
    if (_inBuild) _previewBuild();
    widget.onSnapshot?.call(_snapshot);
  }

  void _editConfig(EngineConfigValues next) => _stage(next, _tune);
  void _stagePreset(EnginePreset preset) {
    if (_inBuild) widget.onBenchFocus?.call(0);
    _stage(preset.values.copyWith(cylinders: _config.cylinders), _tune,
        _spec?.edit(SpecField.ringNominalBoreMm, 0));
  }
  void _resetConfig() {
    _stage(_state.configValues, _appliedTune, _fittedSpec);
    if (_inBuild) widget.onBenchFocus?.call(_part?.target ?? 0);
  }

  void _applyConfig() {
    if (!_connected || !_configDirty || _dyno.pulling) return;
    if (widget.spatial) {
      _applyBuild();
    } else if (_config.sameAs(_state.configValues)) {
      _send('setTune', _tune.toMap());
    } else {
      _send('setConfig', _config.toMap(), _tune.sameAs(_appliedTune) ? null : _tune);
    }
  }

  void _openHealth() {
    if (_page != _Page.lab || _labTab != _LabTab.health) {
      _labTab = _LabTab.health;
      _select(_Page.lab);
    }
  }

  void _openDyno() {
    if (_page != _Page.lab || _labTab != _LabTab.dyno) {
      _labTab = _LabTab.dyno;
      _select(_Page.lab);
    }
  }

  Future<void> _confirmRebuild() async {
    if (!_connected) return;
    final engine = _state.engineName.toLowerCase();
    final confirmed = await showDialog<bool>(
      context: context,
      builder: (dialogContext) => AlertDialog(
        backgroundColor: InkTone.panel,
        scrollable: true,
        title: const Text('Rebuild engine?'),
        content: Text(
          'Clears wear, fouling and damage on the ${_state.isTwoStroke && _state.cylinders > 1 ? 'all ${_state.cylinders} cylinders of the ' : ''}'
          '$engine engine. Removes the bench fault. Geometry and tune are kept.',
        ),
        actions: [
          TextButton(
            onPressed: () => Navigator.pop(dialogContext, false),
            child: const Text('Cancel'),
          ),
          FilledButton(
            onPressed: () => Navigator.pop(dialogContext, true),
            child: const Text('Rebuild'),
          ),
        ],
      ),
    );
    if (confirmed == true && mounted) _send('rebuild');
  }

  // --- Focus, representation modes and part isolation -----------------------

  void _selectFocus(int? slot) {
    if (!_connected) return;
    if (slot == null) {
      setState(() {
        _focusAll = true;
        _clearDrag();
      });
      _send('setFocusCylinder', {'slot': 0});
      if (_state.cameraPreset != 0) _send('setCameraPreset', {'preset': 0});
      return;
    }
    setState(() {
      _focusAll = false;
      _clearDrag();
    });
    _send('setFocusCylinder', {'slot': slot});
    if (_state.cameraPreset == 0 || _state.cameraPreset < 0) {
      _send('setCameraPreset', {'preset': 1});
    }
  }

  List<_Mode> get _modes {
    final shell = _state.isTwoStroke && _state.mechanicalIdle != null;
    return [
      if (shell) _Mode.outside,
      _Mode.cutaway,
      _Mode.motion,
      _Mode.flow,
      _Mode.combustion,
      _Mode.parts,
      _Mode.heat,
      _Mode.wear,
    ];
  }

  int _modeCamera(_Mode mode) {
    // Whole-bank modes keep the full-span framing; a focused cylinder gets
    // the close inspection cameras instead.
    if (_state.isTwoStroke && _state.cylinders > 1 && _focusAll) return 0;
    return switch (mode) {
      _Mode.outside || _Mode.cutaway || _Mode.parts => 0,
      _Mode.motion => 2,
      _Mode.flow => _state.isTwoStroke ? 4 : 1,
      _Mode.combustion || _Mode.heat || _Mode.wear => 1,
    };
  }

  String _modeNote(EngineControlsState s) => switch (_mode) {
    _Mode.outside =>
      'Closed shell. Cutaway or Motion shows the moving parts inside; the outside view keeps the housing intact.',
    _Mode.cutaway =>
      'Sectioned castings expose the gas path and moving parts together. Gas is hidden so the metal reads clearly.',
    _Mode.motion =>
      'Only the crank, connecting rod and piston are shown. Castings and gas are hidden so the mechanism reads clearly.',
    _Mode.flow =>
      'Flow layer on: crankcase blue, reed intake cyan, transfer teal and exhaust orange. Blue-white marks spark. Illustrates the single-zone model, not CFD.',
    _Mode.combustion =>
      'Combustion layer on: the chamber is framed so spark and heat release are visible. Orange glow is the single-zone burn, not CFD.',
    _Mode.parts =>
      'Solid part groups only. Tap a label over the engine or a part below to isolate and explain it. Show whole engine returns.',
    _Mode.heat =>
      'Head ${s.headTempK.round()} K · ${thermalStatusFor(s.headTempK)}. Temperature is modelled per cylinder gas volume; no local thermal texture is drawn.',
    _Mode.wear =>
      '${_focusLabel(s) ?? 'Engine'} condition ${s.healthSummary} · wear ${(s.wear * 100).round()}% · fouling ${(s.fouling * 100).round()}% · damage ${(s.worstDamage * 100).round()}%. Stored per cylinder; no local damage texture is drawn.',
  };

  void _applyMode(_Mode mode, {bool force = false}) {
    if (!_connected) return;
    if (mode == _Mode.outside && !(_state.isTwoStroke && _state.mechanicalIdle != null)) return;
    if (_isolatedPart != null) {
      _isolatedPart = null;
      _savedMask = null;
      _syncPartValue(null);
    }
    setState(() => _mode = mode);
    final s = _state;
    final shell = s.isTwoStroke && s.mechanicalIdle != null;
    final mask = switch (mode) {
      _Mode.motion => 0x07,
      _Mode.flow || _Mode.combustion => 0x7f,
      _ => 0x3f,
    };
    final assembled = mode == _Mode.outside;
    if (shell && (force || s.assembled != assembled)) {
      _send('setAssembled', {'assembled': assembled});
    }
    for (var part = 0; part < 7; part++) {
      final want = (mask & (1 << part)) != 0;
      if (force || s.visible(part) != want) {
        _send('setPartVisible', {'part': part, 'visible': want});
      }
    }
    final camera = _modeCamera(mode);
    if (force || s.cameraPreset != camera) _send('setCameraPreset', {'preset': camera});
  }

  void _selectPart(int part) {
    if (!_connected || part < 0 || part >= 7) return;
    final s = _state;
    if (_isolatedPart == null) {
      _savedMask = (s.visibleMask & 0x7f);
      _savedAssembled = s.assembled;
      _savedCamera = s.cameraPreset;
      _savedMode = _mode;
    }
    setState(() {
      _isolatedPart = part;
      _mode = _Mode.parts;
    });
    _syncPartValue(part);
    if (s.isTwoStroke && s.mechanicalIdle != null && s.assembled) {
      _send('setAssembled', {'assembled': false});
    }
    for (var i = 0; i < 7; i++) {
      final want = i == part;
      if (s.visible(i) != want) _send('setPartVisible', {'part': i, 'visible': want});
    }
    final camera = partCameraPreset(s, part);
    if (s.cameraPreset != camera) _send('setCameraPreset', {'preset': camera});
  }

  void _clearIsolation() {
    final s = _state;
    final wasIsolated = _isolatedPart != null;
    final mask = _savedMask ?? 0x3f;
    final assembled = _savedAssembled;
    final camera = _savedCamera;
    final mode = _savedMode;
    setState(() {
      _isolatedPart = null;
      _savedMask = null;
      _mode = mode;
    });
    _syncPartValue(null);
    if (!wasIsolated || !_connected) return;
    if (s.isTwoStroke && s.mechanicalIdle != null && s.assembled != assembled) {
      _send('setAssembled', {'assembled': assembled});
    }
    for (var i = 0; i < 7; i++) {
      final want = (mask & (1 << i)) != 0;
      if (s.visible(i) != want) _send('setPartVisible', {'part': i, 'visible': want});
    }
    if (camera != null && camera >= 0 && s.cameraPreset != camera) {
      _send('setCameraPreset', {'preset': camera});
    }
  }

  void _toggleLayerPart(int part, bool visible) {
    if (_isolatedPart != null) _clearIsolation();
    _send('setPartVisible', {'part': part, 'visible': visible});
  }

  void _setLabels(bool visible) {
    setState(() => _labelsOn = visible);
    _labelsNotifier.value = _page == _Page.lab && visible;
  }

  Future<void> _openViewSheet() async {
    await showModalBottomSheet<void>(
      context: context,
      isScrollControlled: true,
      backgroundColor: InkTone.panel,
      shape: keyShape,
      builder: (sheetContext) => SafeArea(
        child: DraggableScrollableSheet(
          expand: false,
          initialChildSize: 0.62,
          minChildSize: 0.35,
          maxChildSize: 0.9,
          builder: (_, controller) => StatefulBuilder(
            builder: (_, setSheetState) => ValueListenableBuilder<EngineControlsState>(
              valueListenable: _stateNotifier,
              builder: (_, s, __) => SingleChildScrollView(
                controller: controller,
                padding: const EdgeInsets.fromLTRB(14, 12, 14, 18),
                child: Column(
                  crossAxisAlignment: CrossAxisAlignment.stretch,
                  children: [
                    const SectionTitle('View'),
                    Wrap(spacing: 5, runSpacing: 4, children: [
                      for (final mode in _modes)
                        _choice(
                          _modeLabels[mode]!,
                          _mode == mode,
                          () {
                            _applyMode(mode);
                            setSheetState(() {});
                          },
                          key: Key('mode-${mode.name}'),
                        ),
                    ]),
                    const SizedBox(height: 6),
                    Text(_modeNote(s), style: const TextStyle(color: InkTone.muted, fontSize: 12)),
                    const SizedBox(height: 8),
                    Row(children: [
                      const Expanded(child: Text('Section plane (X-Ray cut)',
                          style: TextStyle(color: InkTone.ink, fontWeight: FontWeight.w600))),
                      TextButton(
                        onPressed: _clipZ >= 1.9 ? null : () {
                          setClipZ(2.0);
                          setSheetState(() {});
                        },
                        child: Text(_clipZ >= 1.9 ? 'Off' : 'Reset'),
                      ),
                    ]),
                    Slider(
                      key: const Key('view-clip-z'),
                      min: -0.75,
                      max: 2.0,
                      value: _clipZ.clamp(-0.75, 2.0),
                      onChanged: !_connected ? null : (v) {
                        setClipZ(v > 1.85 ? 2.0 : v);
                        setSheetState(() {});
                      },
                    ),
                    const SizedBox(height: 4),
                    Wrap(spacing: 6, crossAxisAlignment: WrapCrossAlignment.center, children: [
                      FilterChip(
                        key: const Key('view-labels-toggle'),
                        label: const Text('Part labels'),
                        selected: _labelsOn,
                        onSelected: (v) {
                          _setLabels(v);
                          setSheetState(() {});
                        },
                      ),
                      const Text('Shown over the engine in Lab.',
                          style: TextStyle(color: InkTone.muted, fontSize: 12)),
                    ]),
                    const SizedBox(height: 8),
                    ExpansionTile(
                      tilePadding: EdgeInsets.zero,
                      childrenPadding: const EdgeInsets.only(bottom: 8),
                      title: const Text('Advanced: camera, shell, layers',
                          style: TextStyle(color: InkTone.ink, fontSize: 13, fontWeight: FontWeight.w600)),
                      children: [_layers(s)],
                    ),
                  ],
                ),
              ),
            ),
          ),
        ),
      ),
    );
  }

  Future<void> _openDeviceSheet() async {
    await showModalBottomSheet<void>(
      context: context,
      isScrollControlled: true,
      backgroundColor: InkTone.panel,
      shape: keyShape,
      builder: (_) => SafeArea(
        child: DraggableScrollableSheet(
          expand: false,
          initialChildSize: 0.55,
          minChildSize: 0.35,
          maxChildSize: 0.9,
          builder: (_, controller) => StatefulBuilder(
            builder: (_, setSheetState) => ValueListenableBuilder<Map<String, Object?>?>(
              valueListenable: _rawNotifier,
              builder: (_, snapshot, __) => ListView(
                controller: controller,
                padding: const EdgeInsets.fromLTRB(14, 12, 14, 18),
                children: [
                  if (snapshot != null)
                    PerformanceReadings(snapshot)
                  else
                    const Text('Waiting for device measurements…'),
                  const SizedBox(height: 8),
                  if (_diagnostics)
                    MonitoringOverlay(
                      expanded: true,
                      onClose: () {
                        setState(() => _diagnostics = false);
                        setSheetState(() {});
                      },
                    )
                  else
                    Align(
                      alignment: Alignment.centerLeft,
                      child: OutlinedButton(
                        key: const Key('show-diagnostics'),
                        onPressed: () {
                          setState(() => _diagnostics = true);
                          setSheetState(() {});
                        },
                        child: const Text('Show diagnostics'),
                      ),
                    ),
                  const SizedBox(height: 8),
                  const Text(
                    'Simulation runs on a fixed clock independent of the renderer. Adaptive resolution changes only '
                    'drawing detail; combustion is never skipped for display speed.',
                    style: TextStyle(color: InkTone.muted, fontSize: 12),
                  ),
                ],
              ),
            ),
          ),
        ),
      ),
    );
  }

  Future<void> _openSettingsDialog() async {
    await showDialog<void>(
      context: context,
      builder: (dialogContext) {
        var locked = _state.resolutionScaleLocked;
        return StatefulBuilder(
          builder: (dialogContext, setDialogState) => AlertDialog(
            backgroundColor: InkTone.panel,
            scrollable: true,
            insetPadding: const EdgeInsets.symmetric(horizontal: 16, vertical: 12),
            title: const Text('Settings', style: TextStyle(color: InkTone.ink, fontSize: 18)),
            content: Column(
              crossAxisAlignment: CrossAxisAlignment.stretch,
              mainAxisSize: MainAxisSize.min,
              children: [
                const SectionTitle('Graphics'),
                Text('Render quality · ${_state.qualityName}',
                    style: const TextStyle(color: InkTone.ink)),
                const SizedBox(height: 6),
                Wrap(spacing: 6, children: [
                  FilterChip(
                    key: const Key('settings-adaptive'),
                    label: const Text('Adaptive resolution'),
                    selected: !locked,
                    onSelected: !_connected
                        ? null
                        : (adaptive) {
                            setDialogState(() => locked = !adaptive);
                            _send('setResolutionScaleLocked', {'locked': !adaptive});
                          },
                  ),
                ]),
                const Text(
                  'The renderer lowers resolution and shading detail when frame time rises. '
                  'Physics step and timing never change.',
                  style: TextStyle(color: InkTone.muted, fontSize: 12),
                ),
                const SectionTitle('Controls'),
                OutlinedButton.icon(
                  key: const Key('settings-bindings'),
                  style: OutlinedButton.styleFrom(
                    minimumSize: const Size(48, 48),
                    foregroundColor: InkTone.ink,
                    side: const BorderSide(color: InkTone.edge),
                    shape: keyShape,
                  ),
                  onPressed: () {
                    Navigator.pop(dialogContext);
                    _gamepad.currentState?.openSettings();
                  },
                  icon: const Icon(Icons.sports_esports_outlined, size: 20),
                  label: const Text('Controller & keyboard bindings…'),
                ),
                const SizedBox(height: 6),
                const Text(
                  'Drag to orbit · two fingers to pan · pinch to zoom · Move repositions the assembly. '
                  'Gamepad and keyboard follow the bindings above.',
                  style: TextStyle(color: InkTone.muted, fontSize: 12),
                ),
                const SectionTitle('Labels'),
                Wrap(spacing: 6, crossAxisAlignment: WrapCrossAlignment.center, children: [
                  FilterChip(
                    key: const Key('settings-labels'),
                    label: const Text('Part labels in Lab'),
                    selected: _labelsOn,
                    onSelected: (visible) {
                      setDialogState(() {});
                      _setLabels(visible);
                    },
                  ),
                ]),
                const Text(
                  'Part labels appear over the engine on the Lab page and can also be toggled from View.',
                  style: TextStyle(color: InkTone.muted, fontSize: 12),
                ),
                const SectionTitle('Device & simulation'),
                OutlinedButton.icon(
                  key: const Key('settings-device'),
                  style: OutlinedButton.styleFrom(
                    minimumSize: const Size(48, 48),
                    foregroundColor: InkTone.ink,
                    side: const BorderSide(color: InkTone.edge),
                    shape: keyShape,
                  ),
                  onPressed: () {
                    Navigator.pop(dialogContext);
                    _openDeviceSheet();
                  },
                  icon: const Icon(Icons.memory_outlined, size: 20),
                  label: const Text('Device & simulation…'),
                ),
              ],
            ),
            actions: [
              FilledButton(
                onPressed: () => Navigator.pop(dialogContext),
                child: const Text('Done'),
              ),
            ],
          ),
        );
      },
    );
  }

  @override
  Widget build(BuildContext context) {
    final s = _state;
    return GamepadControls(
      key: _gamepad,
      connected: _connected && !_referenceOpen, epoch: s.throttleEpoch, paused: s.paused,
      pulling: _dyno.pulling, running: s.state == 2,
      onStartStop: () => _send('setRpm', {'rpm': s.active ? 0.0 : _idle}),
      onPause: () => _send('setPaused', {'paused': !s.paused}),
      onCamera: () => _send('setCameraPreset', {'preset': (s.cameraPreset + 1) % s.cameraNames.length}),
      onAudio: () { if (s.audioSupported) _toggleAudio(); },
      child: PageSequence(onStep: _stepPage, child: _console()),
    );
  }

  void _toggleAudio() => _send('setAudioEnabled', {
    'enabled': !_state.audioEnabled || !_state.audioAvailable,
  });

  Widget _console() {
    return Material(
      color: InkTone.panel,
      child: DefaultTextStyle.merge(
        style: const TextStyle(color: InkTone.ink, fontSize: 13, fontFeatures: digits),
        child: LayoutBuilder(builder: (context, constraints) {
          final height = constraints.maxHeight;
          final inset = constraints.maxWidth < 350 ? 8.0 : 12.0;
          final run = _page == _Page.run;
          final s = _state;
          final statusHeight = height < 390 ? 40.0 : 48.0;
          final gripHeight = (height * .17).clamp(54.0, 68.0);
          final pinnedGrip = ((height - statusHeight - 48 - 36 - 32) * .35).clamp(54.0, 60.0);
          final showThrottle = run && _connected && s.throttleEpoch >= 0 && !s.paused &&
              !s.stalled && s.state != 5 && !_dyno.pulling;
          return Column(
            crossAxisAlignment: CrossAxisAlignment.stretch,
            children: [
              SizedBox(
                height: statusHeight,
                child: Padding(
                  padding: EdgeInsets.symmetric(horizontal: inset),
                  child: _status(run),
                ),
              ),
              if (run)
                Padding(
                  padding: EdgeInsets.symmetric(horizontal: inset),
                  child: _transport(),
                ),
              if (run && _connected) ...[
                Padding(
                  padding: const EdgeInsets.fromLTRB(0, 4, 0, 0),
                  child: _brakeBar(),
                ),
                if (showThrottle)
                  Padding(
                    padding: const EdgeInsets.symmetric(horizontal: 6, vertical: 4),
                    child: Throttle(
                      channel: _controls,
                      epoch: s.throttleEpoch,
                      opening: s.throttleOpening,
                      enabled: !_referenceOpen && s.state == 2,
                      height: pinnedGrip,
                    ),
                  ),
              ],
              Expanded(
                child: Scrollbar(
                  controller: _scroll,
                  child: ScrollConfiguration(
                    behavior: ScrollConfiguration.of(context).copyWith(scrollbars: false),
                    child: SingleChildScrollView(
                      controller: _scroll,
                      padding: EdgeInsets.fromLTRB(inset, run ? 6 : 0, inset, 16),
                      child: switch (_page) {
                        _Page.run => _run(),
                        _Page.lab => _lab(gripHeight),
                        _Page.build => _build(),
                      },
                    ),
                  ),
                ),
              ),
              if (_page == _Page.build && _state.isTwoStroke && _connected)
                Padding(
                  padding: EdgeInsets.symmetric(horizontal: inset, vertical: 4),
                  child: _draftActions(),
                ),
              _navigation(),
            ],
          );
        }),
      ),
    );
  }

  Widget _status(bool run) {
    final s = _state;
    if (_inBuild && _connected) {
      return Row(spacing: 6, children: [
        if (_buildPage != _BuildPage.home || widget.onBenchBack != null)
          IconButton(
            key: const Key('build-back'),
            tooltip: _part != null ? 'Back to parts' : _buildPage == _BuildPage.home ? 'Back' : 'Back to Build',
            onPressed: () { if (!backInBuild()) widget.onBenchBack?.call(); },
            icon: const Icon(Icons.arrow_back, size: 20, color: InkTone.warning))
        else
          const Icon(Icons.handyman_outlined, size: 18, color: InkTone.warning),
        Expanded(child: Semantics(header: true, child: FittedBox(
          fit: BoxFit.scaleDown, alignment: Alignment.centerLeft,
          child: Text(_part?.label ?? _buildPage.title,
            style: const TextStyle(fontSize: 17, fontWeight: FontWeight.w700))))),
        if (s.cylinders > 1) Text('C${_benchCylinder + 1}', style: instrumentStyle),
        if (s.active || _dyno.pulling) SizedBox(width: 70, child: _stop())
        else Flexible(child: FittedBox(fit: BoxFit.scaleDown, child: Text(
          '${_config.totalDisplacementCc.toStringAsFixed(1)} cc',
          style: instrumentStyle.copyWith(color: InkTone.muted)))),
      ]);
    }
    final warning = s.state == 5 || (s.reason != 0 && s.reason != 9);
    final color = !_connected || s.paused ? InkTone.muted
        : warning ? InkTone.warning : s.active ? InkTone.running : InkTone.muted;
    final label = !_connected ? 'Connecting…' : s.paused ? 'Paused' : s.stateName;
    final engineTag = s.isTwoStroke
        ? (s.cylinders > 1 ? '2T ×${s.cylinders}' : '2T')
        : '4T';
    final focus = _focusLabel(s);
    final subtitle = _dyno.pulling
        ? 'Dyno · ${_dyno.pullElapsed.toStringAsFixed(1)} s'
        : _dyno.brakeNm > 0
            ? 'Brake · ${_dyno.brakeNm.toStringAsFixed(1)} N·m'
            : '${focus == null ? '' : '$focus · '}${strokeAt(_angle, s.cycleDeg)}  ${_angle.floor()}°';
    return Row(
      spacing: 8,
      children: [
        Expanded(
          flex: 5,
          child: FittedBox(
            alignment: Alignment.centerLeft,
            fit: BoxFit.scaleDown,
            child: !_connected || s.paused
                ? Text(_connected ? 'Paused' : '—',
                    style: const TextStyle(fontSize: 23, fontWeight: FontWeight.bold))
                : Text.rich(
                    TextSpan(
                      text: '${s.actualRpm.round()}',
                      style: instrumentStyle.copyWith(fontSize: 25, height: 1.1, fontWeight: FontWeight.w600),
                      children: const [
                        TextSpan(text: ' rpm', style: TextStyle(fontSize: 16, color: InkTone.muted, fontWeight: FontWeight.w500)),
                      ],
                    ),
                    semanticsLabel: 'Actual speed ${s.actualRpm.round()} rpm',
                  ),
          ),
        ),
        Expanded(
          flex: 6,
          child: Column(
            crossAxisAlignment: CrossAxisAlignment.end,
            mainAxisAlignment: MainAxisAlignment.center,
            children: [
              Flexible(
                child: FittedBox(
                  fit: BoxFit.scaleDown,
                  child: Row(
                    spacing: 5,
                    children: [
                      if (_connected) Text(engineTag,
                          style: const TextStyle(color: InkTone.muted, fontWeight: FontWeight.w600)),
                      Icon(s.paused ? Icons.pause_circle_outline : warning ? Icons.warning_amber : Icons.circle,
                          size: s.paused || warning ? 16 : 8, color: color),
                      Text(label, style: const TextStyle(fontSize: 15, fontWeight: FontWeight.w700)),
                    ],
                  ),
                ),
              ),
              if (_connected)
                Flexible(
                  child: FittedBox(
                    fit: BoxFit.scaleDown,
                    child: Text(subtitle,
                        style: const TextStyle(color: InkTone.muted, fontSize: 13)),
                  ),
                ),
            ],
          ),
        ),
        if (!run) SizedBox(width: 70, child: _stop()),
      ],
    );
  }

  Widget _navigation() {
    return Material(
      color: InkTone.bed,
      child: Row(
        children: [
          for (final page in _Page.values)
            Expanded(
              child: Semantics(
                selected: page == _page,
                button: true,
                child: InkWell(
                  onTap: () => _select(page),
                  child: Container(
                    alignment: Alignment.center,
                    height: 48,
                    padding: const EdgeInsets.symmetric(horizontal: 4),
                    decoration: BoxDecoration(
                      border: Border(top: BorderSide(
                        width: 2, color: page == _page ? InkTone.accent : Colors.transparent,
                      )),
                    ),
                    child: FittedBox(
                      fit: BoxFit.scaleDown,
                      child: Text(_pageLabels[page.index], style: TextStyle(
                        fontWeight: FontWeight.w600,
                        color: page == _page ? InkTone.accent : InkTone.muted,
                      )),
                    ),
                  ),
                ),
              ),
            ),
          Tooltip(
            message: 'View',
            child: InkWell(
              key: const Key('open-view'),
              onTap: _openViewSheet,
              child: const SizedBox(
                height: 48, width: 40,
                child: Icon(Icons.visibility_outlined, size: 20, color: InkTone.muted),
              ),
            ),
          ),
          Tooltip(
            message: 'Settings',
            child: InkWell(
              key: const Key('open-settings'),
              onTap: _openSettingsDialog,
              child: const SizedBox(
                height: 48, width: 40,
                child: Icon(Icons.settings_outlined, size: 20, color: InkTone.muted),
              ),
            ),
          ),
          if (widget.onCollapse != null)
            Tooltip(
              message: 'Full-screen 3D bench',
              child: InkWell(
                key: const Key('collapse-panel'),
                onTap: widget.onCollapse,
                child: const SizedBox(
                  height: 48, width: 40,
                  child: Icon(Icons.close_fullscreen_rounded, size: 19, color: InkTone.muted),
                ),
              ),
            ),
          if (widget.onToggleSize != null)
            IconButton(
              tooltip: widget.expanded ? 'Shrink controls' : 'Expand controls',
              onPressed: () {
                if (widget.expanded && _scroll.hasClients) _scroll.jumpTo(0);
                widget.onToggleSize!();
              },
              icon: Icon(widget.expanded ? Icons.expand_more : Icons.expand_less),
            ),
        ],
      ),
    );
  }

  Widget _transportKey(String label, IconData icon, VoidCallback? action, {
    Color fill = InkTone.key, Color ink = InkTone.ink,
  }) {
    return SizedBox(
      height: 36,
      child: FilledButton(
        style: FilledButton.styleFrom(
          shape: keyShape,
          backgroundColor: fill,
          foregroundColor: ink,
          disabledForegroundColor: InkTone.muted,
          disabledBackgroundColor: InkTone.key,
          padding: const EdgeInsets.symmetric(horizontal: 6),
        ),
        onPressed: _connected ? action : null,
        child: FittedBox(
          fit: BoxFit.scaleDown,
          child: Row(spacing: 3, children: [
            Icon(icon, size: 18),
            Text(label, style: const TextStyle(fontSize: 15, fontWeight: FontWeight.w700)),
          ]),
        ),
      ),
    );
  }

  Widget _stop() => _transportKey(
    'Stop', Icons.stop_rounded, () => _send('setRpm', {'rpm': 0.0}),
    fill: InkTone.key, ink: InkTone.ink,
  );

  Widget _transport() {
    final s = _state;
    return Row(
      spacing: 6,
      children: [
        Expanded(child: _transportKey(
          'Start', Icons.power_settings_new,
          s.active ? null : () => _send('setRpm', {'rpm': _idle}),
          fill: InkTone.accent, ink: InkTone.bed,
        )),
        Expanded(child: _stop()),
        Expanded(child: _transportKey(
          s.paused ? 'Resume' : 'Pause',
          s.paused ? Icons.play_arrow_rounded : Icons.pause_rounded,
          () {
            if (_scroll.hasClients) _scroll.jumpTo(0);
            _send('setPaused', {'paused': !s.paused});
          },
        )),
        if (s.audioSupported) _audioButton(),
      ],
    );
  }

  Widget _brakeBar() {
    final nm = _dyno.brakeNm;
    final enabled = _connected && !_dyno.pulling;
    Widget step(String label, Key key, double delta, String tooltip) => TextButton(
      key: key,
      onPressed: enabled ? () => _send('setBrake', {'nm': (nm + delta).clamp(0.0, _state.brakeLimit).toDouble()}) : null,
      style: TextButton.styleFrom(
        minimumSize: const Size(40, 30),
        padding: EdgeInsets.zero,
        foregroundColor: InkTone.ink,
        backgroundColor: InkTone.key,
        shape: keyShape,
        textStyle: const TextStyle(fontSize: 17, fontWeight: FontWeight.w700),
      ),
      child: Tooltip(message: tooltip, child: Text(label)),
    );
    return SizedBox(
      height: 32,
      child: Row(spacing: 6, children: [
        Expanded(
          child: FittedBox(
            alignment: Alignment.centerLeft,
            fit: BoxFit.scaleDown,
            child: Text(
              _dyno.pulling
                  ? 'Brake · dyno pull active'
                  : 'Brake load · ${nm.toStringAsFixed(1)} N·m${nm == 0 ? ' (free)' : ''}',
              style: const TextStyle(color: InkTone.muted, fontSize: 12),
            ),
          ),
        ),
        step('−', const Key('brake-less'), -.5, 'Less brake load'),
        step('+', const Key('brake-more'), .5, 'More brake load'),
      ]),
    );
  }

  Widget _audioButton() {
    final s = _state;
    final (action, icon) = switch ((s.audioEnabled, s.audioAvailable)) {
      (true, true) => ('Mute engine sound', Icons.volume_up),
      (false, true) => ('Unmute engine sound', Icons.volume_off),
      (true, false) => ('Engine audio unavailable. Retry', Icons.volume_mute),
      (false, false) => ('Engine audio unavailable. Unmute and retry', Icons.volume_off),
    };
    return SizedBox.square(
      dimension: 48,
      child: IconButton(
        style: IconButton.styleFrom(shape: keyShape, backgroundColor: InkTone.key),
        tooltip: action,
        onPressed: !_connected ? null : _toggleAudio,
        icon: Badge(
          isLabelVisible: !s.audioAvailable,
          backgroundColor: InkTone.warning,
          label: const Icon(Icons.refresh, size: 12, color: Colors.black),
          child: Icon(icon, size: 21),
        ),
      ),
    );
  }

  void _openSettings() {
    final context = _settings.currentContext;
    if (context != null) Scrollable.ensureVisible(context, duration: const Duration(milliseconds: 200));
  }

  // --- Run workspace --------------------------------------------------------

  Widget _run() {
    final s = _state;
    final mechanical = s.mechanicalIdle == true;
    final screw = _dragScrew ?? s.idleScrew;
    final idle = (_dragIdle ?? _idle).clamp(s.minIdle, _maxIdle);
    final setting = mechanical ? 'Screw ${(screw * 100).round()}%' : 'Hold ${idle.round()} rpm';
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: [
        if (s.paused)
          const Text(
            'Paused · thermodynamics frozen. Resume above, or open Lab to scrub and step through the cycle.',
            style: TextStyle(color: InkTone.muted),
          )
        else if (s.stalled)
          InkWell(
            onTap: _openSettings,
            child: const Padding(
              padding: EdgeInsets.symmetric(vertical: 8),
              child: Row(spacing: 8, children: [
                Icon(Icons.warning_amber, color: InkTone.warning),
                Expanded(child: Text('Stalled. Brake released. Press Start to retry. Open the idle screw if it stalls at idle.')),
                Icon(Icons.tune, color: InkTone.accent),
              ]),
            ),
          )
        else if (_dyno.pulling)
          TextButton(
            onPressed: _openDyno,
            child: const Text('Dyno pull active · View run'),
          ),
        if (!s.paused && !s.stalled && s.state != 5 && _connected && s.healthWarning != null)
          InkWell(
            key: const Key('health-warning'),
            onTap: _openHealth,
            child: Padding(
              padding: const EdgeInsets.symmetric(vertical: 6),
              child: Row(spacing: 6, children: [
                Icon(
                  Icons.warning_amber,
                  size: 18,
                  color: s.headTempK > 543.15 || s.worstDamage >= 0.6
                      ? InkTone.stop
                      : InkTone.warning,
                ),
                Expanded(child: Text(s.healthWarning!)),
                const Icon(Icons.chevron_right, size: 18, color: InkTone.muted),
              ]),
            ),
          ),
        if (s.reason >= 11 && s.reason <= 15)
          InkWell(
            key: const Key('health-failure'),
            onTap: _openHealth,
            child: Padding(
              padding: const EdgeInsets.symmetric(vertical: 8),
              child: Row(spacing: 8, children: [
                const Icon(Icons.warning_amber, color: InkTone.stop),
                Expanded(
                  child: Text('Engine failed: ${s.reasonName}. Open Lab → Health to rebuild.'),
                ),
                const Icon(Icons.chevron_right, color: InkTone.muted),
              ]),
            ),
          )
        else if (s.reason != 0 && !s.stalled)
          Padding(
            padding: const EdgeInsets.only(top: 6),
            child: Row(spacing: 6, children: [
              if (s.reason == 9)
                const Icon(Icons.info_outline, color: InkTone.muted, size: 18)
              else
                const Icon(Icons.warning_amber, color: InkTone.warning, size: 18),
              Expanded(child: Text(s.reason == 9 ? s.reasonName : 'Reason: ${s.reasonName}')),
            ]),
          ),
        if (!s.active && s.state == 0 && !s.paused)
          const Padding(
            padding: EdgeInsets.only(top: 4, bottom: 2),
            child: Text(
              'Press Start to crank the engine, then pull the throttle grip. '
              'Lab shows how it works and measures it; Build changes the engine.',
              style: TextStyle(color: InkTone.muted, fontSize: 12),
            ),
          ),
        Divider(key: _settings, height: 1),
        if (!s.paused) ...[
          if (s.mechanicalIdle != null) ...[
            const SectionTitle('Idle control'),
            Row(spacing: 6, children: [
              Expanded(child: _choice('Idle screw', mechanical, () => _setIdle(true, screw))),
              Expanded(child: _choice('Hold rpm', !mechanical, () => _setIdle(false, screw))),
            ]),
            Text(setting, style: const TextStyle(color: InkTone.muted, fontSize: 12)),
          ],
          if (mechanical) _screw(screw) else _labTarget(idle),
          const SizedBox(height: 8),
        ],
        if (_connected && !s.paused)
          s.active
              ? ExpansionTile(
                  tilePadding: EdgeInsets.zero,
                  childrenPadding: const EdgeInsets.only(bottom: 6),
                  title: const Text('Starting system',
                      style: TextStyle(color: InkTone.muted, fontSize: 13, fontWeight: FontWeight.w600)),
                  children: [StartReadings(state: s)],
                )
              : Column(
                  crossAxisAlignment: CrossAxisAlignment.stretch,
                  children: [
                    const SectionTitle('Starting system'),
                    StartReadings(state: s),
                  ],
                ),
        if (!s.isTwoStroke)
          Padding(
            padding: const EdgeInsets.only(top: 8),
            child: Text(
              'Four-stroke reference · ${s.displacementCc.toStringAsFixed(1)} cc single',
              style: const TextStyle(color: InkTone.muted, fontSize: 12),
            ),
          ),
      ],
    );
  }

  Widget _screw(double value) {
    return Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
      Row(children: [
        Expanded(child: Text('Idle screw · ${(value * 100).round()}%')),
        TextButton(
          onPressed: _connected ? () => _setIdle(true, .5) : null,
          child: const Text('Nominal'),
        ),
      ]),
      Slider(
        key: const Key('idle-screw'),
        value: value,
        divisions: 100,
        semanticFormatterCallback: (v) => '${(v * 100).round()}% of idle screw range',
        onChanged: _connected ? (v) => setState(() => _dragScrew = v) : null,
        onChangeEnd: (v) => _setIdle(true, v),
      ),
      const Text('Fixed air opening. Slide right to open. Nominal is 50% of the adjustment range.',
          style: TextStyle(color: InkTone.muted)),
    ]);
  }

  Widget _labTarget(double value) {
    return Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
      SectionTitle('Hold at · ${value.round()} rpm'),
      Slider(
        key: const Key('lab-target'),
        min: _state.minIdle,
        max: _maxIdle,
        divisions: ((_maxIdle - _state.minIdle) / 50).round().clamp(1, 1000),
        value: value,
        semanticFormatterCallback: (v) => '${v.round()} rpm',
        onChanged: _connected ? (v) => setState(() => _dragIdle = v) : null,
        onChangeEnd: _commitIdle,
      ),
      Text(_state.active ? 'Governor adjusts airflow to hold idle speed.' : 'Staged for the next start.',
          style: const TextStyle(color: InkTone.muted)),
    ]);
  }

  // --- Explore workspace ----------------------------------------------------

  String? _focusLabel(EngineControlsState s) =>
      s.isTwoStroke && s.cylinders > 1 ? 'C${s.focusCylinder + 1}' : null;

  Widget _focusChips() {
    final s = _state;
    if (!s.isTwoStroke || s.cylinders <= 1) return const SizedBox.shrink();
    return Padding(
      padding: const EdgeInsets.only(bottom: 6),
      child: Wrap(spacing: 6, runSpacing: 4, crossAxisAlignment: WrapCrossAlignment.center, children: [
        const Text('Focus', style: TextStyle(color: InkTone.muted, fontSize: 12)),
        _choice('All', _focusAll, () => _selectFocus(null), key: const Key('focus-all')),
        for (var i = 0; i < s.cylinders; i++)
          _choice('C${i + 1}', !_focusAll && s.focusCylinder == i,
              () => _selectFocus(i), key: Key('focus-c${i + 1}')),
      ]),
    );
  }

  Widget _subTabs<T>(List<T> values, List<String> labels, T current,
      ValueChanged<T> onSelect, String prefix) {
    return Padding(
      padding: const EdgeInsets.only(bottom: 8),
      child: Row(
        children: [
          for (var i = 0; i < values.length; i++)
            Expanded(
              child: Padding(
                padding: const EdgeInsets.symmetric(horizontal: 2),
                child: _choice(
                  labels[i],
                  current == values[i],
                  () => onSelect(values[i]),
                  key: Key('$prefix-${labels[i].toLowerCase()}'),
                ),
              ),
            ),
        ],
      ),
    );
  }

  Widget _lab(double gripHeight) {
    final s = _state;
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: [
        ReferenceLabButton(key: const Key('lab-open-reference'), onPressed: openReferenceLab),
        _focusChips(),
        _subTabs(_LabTab.values, _labLabels, _labTab,
            (tab) {
              if (_scroll.hasClients) _scroll.jumpTo(0);
              setState(() => _labTab = tab);
            }, 'lab'),
        if (widget.spatial && s.isTwoStroke && _labTab == _LabTab.cycle)
          Wrap(spacing: 6, children: [
            TextButton.icon(onPressed: _openHealth, icon: const Icon(Icons.speed, size: 16),
              label: const Text('Shop tests')),
            if (widget.onRepair != null)
              TextButton.icon(onPressed: _repair, icon: const Icon(Icons.build_outlined, size: 16),
                label: const Text('Ring repair')),
          ]),
        switch (_labTab) {
          _LabTab.cycle => _guide(),
          _LabTab.gauges => Column(
              crossAxisAlignment: CrossAxisAlignment.stretch,
              children: [
                _trace(),
                const SizedBox(height: 8),
                Inspection(
                  state: s,
                  subject: _focusLabel(s),
                  showHealth: false,
                  showPerformance: false,
                ),
              ],
            ),
          _LabTab.dyno => !_connected
              ? const Text('Waiting for engine measurements…')
              : DynoPanel(
                  state: _state,
                  dyno: _dyno,
                  buildName: workshopBuildName(_library, _state.configValues, _appliedTune),
                  savedRun: _savedRun,
                  draftPending: _configDirty,
                  initialLoad: _pullLoad,
                  onLoadChanged: (value) => _pullLoad = value,
                  initialConditions: _pullConditions,
                  onConditions: (value) => _pullConditions = value,
                  onSaveRun: (value) => _saveWorkshop(reference: value),
                  onPull: (active, nm) => _send('setPull', {'active': active, 'nm': nm}),
                  onBrake: (nm) => _send('setBrake', {'nm': nm}),
                  onStop: () => _send('setRpm', {'rpm': 0.0}),
                  throttle: Throttle(
                    channel: _controls,
                    epoch: _state.throttleEpoch,
                    opening: _state.throttleOpening,
                    enabled: !_referenceOpen && _state.throttleEpoch >= 0 && !_dyno.pulling,
                    height: gripHeight,
                  ),
                ),
          _LabTab.health => _healthTab(),
          _LabTab.whatIf => _faultsTab(),
        },
      ],
    );
  }

  Widget _guide() {
    final s = _state;
    final g = guidanceFor(s);
    final focus = _focusLabel(s);
    final part = _isolatedPart;
    final canStep = _connected && !_dyno.pulling;
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: [
        CycleTimelineRoll(
          state: s,
          tune: _appliedTune,
          compact: false,
          onScrubAngle: _connected ? _sendPreview : null,
          onHandCrankDelta: _connected ? handCrank : null,
        ),
        const SizedBox(height: 8),
        Container(
          padding: const EdgeInsets.all(10),
          decoration: BoxDecoration(
            color: InkTone.bed,
            border: Border.all(color: InkTone.edge),
            borderRadius: const BorderRadius.all(Radius.circular(4)),
          ),
          child: Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
            Row(spacing: 6, children: [
              Expanded(child: Text(g.phase,
                  style: const TextStyle(fontWeight: FontWeight.w700, fontSize: 15))),
              if (s.paused)
                Flexible(
                  child: FittedBox(
                    alignment: Alignment.centerRight,
                    fit: BoxFit.scaleDown,
                    child: const Text('Paused',
                        style: TextStyle(color: InkTone.warning, fontSize: 11)),
                  ),
                ),
            ]),
            const SizedBox(height: 3),
            Text(g.detail, style: const TextStyle(color: InkTone.muted, fontSize: 12)),
            const SizedBox(height: 6),
            Text('Next · ${g.nextLabel}', style: const TextStyle(fontWeight: FontWeight.w600, fontSize: 12)),
            const SizedBox(height: 6),
            Align(
              alignment: Alignment.centerLeft,
              child: FilledButton(
                key: const Key('step-next'),
                style: FilledButton.styleFrom(
                  backgroundColor: InkTone.accent,
                  foregroundColor: InkTone.bed,
                  minimumSize: const Size(48, 36),
                  shape: keyShape,
                ),
                onPressed: canStep ? () => _stepTo(g.targetAngle) : null,
                child: FittedBox(fit: BoxFit.scaleDown, child: Text(g.stepLabel)),
              ),
            ),
            if (_dyno.pulling)
              const Padding(
                padding: EdgeInsets.only(top: 4),
                child: Text('Stepping is locked during a dyno pull.', style: TextStyle(color: InkTone.muted, fontSize: 11)),
              ),
          ]),
        ),
        if (s.isTwoStroke && s.cylinders > 1) ...[
          const SizedBox(height: 6),
          Text(
            _focusAll
                ? 'Showing all ${s.cylinders} cylinders on one crankshaft. Guide follows C${s.focusCylinder + 1} at '
                    '${s.focusedAngle.round()}° local (${s.angleDeg.floor()}° shaft). Choose C1–C${s.cylinders} to change focus.'
                : '$focus at ${s.focusedAngle.round()}° local · ${s.angleDeg.floor()}° shaft. '
                    'Even firing every ${(360 / s.cylinders).round()}°. Focus changes inspection, trace and camera only.',
            style: const TextStyle(color: InkTone.muted, fontSize: 12),
          ),
        ],
        const SizedBox(height: 6),
        Row(spacing: 6, children: [
          Expanded(child: _choice(s.paused ? 'Resume' : 'Pause', false,
              _connected ? () => _send('setPaused', {'paused': !s.paused}) : null)),
          Expanded(child: FittedBox(
            alignment: Alignment.centerRight,
            fit: BoxFit.scaleDown,
            child: Text(
              s.paused ? '${_angle.floor()}° · geometry only' : 'Live · ${s.actualRpm.round()} rpm',
              style: const TextStyle(color: InkTone.muted, fontSize: 12),
            ),
          )),
        ]),
        if (s.paused) ...[
          const SizedBox(height: 4),
          _pose(),
          const Text(
            'Paused pose is geometry only: pressure, combustion and wear stay frozen. '
            'Resume restores the real state.',
            style: TextStyle(color: InkTone.muted, fontSize: 12),
          ),
        ] else
          const Padding(
            padding: EdgeInsets.only(top: 4, bottom: 2),
            child: Text(
              'Pause to freeze the crank and scrub, or step to the next event. Stepping pauses first and '
              'leaves the real engine state ready for Resume.',
              style: TextStyle(color: InkTone.muted, fontSize: 12),
            ),
          ),
        if (part != null && part >= 0 && part < 7) ...[
          const SizedBox(height: 8),
          Container(
            padding: const EdgeInsets.all(10),
            decoration: BoxDecoration(
              color: InkTone.selected,
              border: Border.all(color: InkTone.muted),
              borderRadius: const BorderRadius.all(Radius.circular(4)),
            ),
            child: Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
              Text('Selected part · ${s.partLabels[part]}',
                  style: const TextStyle(fontWeight: FontWeight.w700, fontSize: 14)),
              const SizedBox(height: 3),
              Text(partRole(s, part), style: const TextStyle(color: InkTone.muted, fontSize: 12)),
              const SizedBox(height: 4),
              Align(
                alignment: Alignment.centerLeft,
                child: TextButton(
                  key: const Key('part-show-all'),
                  onPressed: _connected ? _clearIsolation : null,
                  child: const Text('Show whole engine'),
                ),
              ),
            ]),
          ),
        ],
        const SectionTitle('Parts · tap to isolate'),
        Wrap(spacing: 6, runSpacing: 5, children: [
          for (var i = 0; i < 7; i++)
            FilterChip(
              key: Key('part-$i'),
              label: Text(s.partLabels[i]),
              selected: part == i,
              onSelected: !_connected
                  ? null
                  : (selected) => selected ? _selectPart(i) : _clearIsolation(),
            ),
        ]),
        const SizedBox(height: 6),
        Wrap(spacing: 6, crossAxisAlignment: WrapCrossAlignment.center, children: [
          TextButton(
            key: const Key('part-labels-toggle'),
            onPressed: () => _setLabels(!_labelsOn),
            child: Text(_labelsOn ? 'Hide part labels' : 'Show part labels'),
          ),
          const Text('Tappable labels sit over the engine view.',
              style: TextStyle(color: InkTone.muted, fontSize: 12)),
        ]),
        const SectionTitle('Playback'),
        _playback(),
        const Text(
          'Playback changes simulation time, not RPM. 1× is real time; slower speeds make each stroke inspectable. '
          'Leaving Lab never resets, restarts or retunes the engine.',
          style: TextStyle(color: InkTone.muted, fontSize: 12),
        ),
      ],
    );
  }

  Widget _pose() {
    return Row(children: [
      const Text('Pose'),
      Expanded(child: Slider(
        key: const Key('pose'),
        max: _state.cycleDeg.toDouble(),
        value: _angle,
        semanticFormatterCallback: (v) => '${v.round()} degrees',
        onChanged: _connected ? _preview : null,
        onChangeEnd: (degrees) {
          setState(() => _dragAngle = null);
          _sendPreview(degrees);
        },
      )),
      Text('${_angle.floor()}°'),
    ]);
  }

  Widget _trace() {
    final s = _state;
    final focus = _focusLabel(s);
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: [
        if (focus != null)
          Padding(
            padding: const EdgeInsets.only(bottom: 5),
            child: Text(
              'Trace shows focused cylinder $focus · local ${s.focusedAngle.round()}° · shaft ${s.angleDeg.floor()}°.',
              style: const TextStyle(color: InkTone.muted, fontSize: 12),
            ),
          ),
        PressureTrace(
          samples: _connected ? s.pressureTrace : const [],
          caseSamples: _connected ? s.caseTrace : const [],
          cycleDeg: s.cycleDeg,
          paused: s.paused,
          subject: focus == null ? null : 'Cylinder $focus',
        ),
        if (s.isTwoStroke)
          const Padding(
            padding: EdgeInsets.only(top: 6),
            child: Text(
              'Cylinder and crankcase pressure are recorded once per 5° for the focused cylinder. '
              'Switching focus changes which cylinder is shown, never the simulation.',
              style: TextStyle(color: InkTone.muted, fontSize: 12),
            ),
          ),
      ],
    );
  }

  Widget _layers(EngineControlsState s) {
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: [
        if (s.isTwoStroke && s.mechanicalIdle != null) ...[
          const SectionTitle('Two-stroke shell'),
          Row(spacing: 6, children: [
            for (final assembled in [false, true])
              Expanded(child: _choice(
                assembled ? 'Assembled shell' : 'Cutaway shell',
                s.assembled == assembled,
                () => _send('setAssembled', {'assembled': assembled}),
              )),
          ]),
        ],
        SectionTitle('Camera · ${s.cameraName}'),
        Wrap(
          spacing: 6,
          runSpacing: 4,
          children: [
            for (final (id, name) in s.cameraNames.indexed)
              _choice(name, s.cameraPreset == id, () => _send('setCameraPreset', {'preset': id})),
          ],
        ),
        const SectionTitle('Visible parts'),
        Wrap(
          spacing: 6,
          runSpacing: 4,
          children: [
            for (final (part, label) in s.partLabels.indexed)
              FilterChip(
                label: Text(label),
                selected: s.visible(part),
                onSelected: !_connected ? null : (visible) => _toggleLayerPart(part, visible),
              ),
          ],
        ),
        const SizedBox(height: 8),
        Text(
          s.isTwoStroke
              ? 'Blue shows crankcase mixture, cyan reed intake, teal transfer flow and orange exhaust. '
                    'A blue-white flash marks spark; orange glow shows heat release. The cutaway and gas motion '
                    'illustrate the single-zone model, not 3D CFD.'
              : 'Blue shows intake flow, a blue-white flash marks spark, and orange shows heat release and exhaust. '
                    'Gas motion illustrates the single-zone model, not 3D CFD.',
          style: const TextStyle(color: InkTone.muted, fontSize: 12),
        ),
      ],
    );
  }

  Widget _playback() {
    return Row(spacing: 4, children: [
      for (final entry in _speeds.entries)
        Expanded(child: _choice(
          entry.value,
          (_state.timeScale - entry.key).abs() < .0001,
          () => _send('setTimeScale', {'scale': entry.key}),
        )),
    ]);
  }

  // --- Build workspace ------------------------------------------------------

  Widget _repairLink() => FilledButton.icon(
    key: const Key('bench-repair'),
    style: FilledButton.styleFrom(backgroundColor: InkTone.warning, foregroundColor: InkTone.bed),
    icon: const Icon(Icons.build_outlined, size: 18),
    label: const Text('Ring repair'),
    onPressed: _repair,
  );

  Widget _buildHome() {
    final fitted = workshopBuildName(_library, _state.configValues, _appliedTune, _fittedSpec);
    final menu = [
      (_BuildPage.parts, Icons.layers_outlined),
      (_BuildPage.geometry, Icons.straighten),
      (_BuildPage.tuner, Icons.tune),
      (_BuildPage.fluids, Icons.water_drop_outlined),
      (_BuildPage.builds, Icons.folder_outlined),
    ];
    return Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
      Padding(padding: const EdgeInsets.only(bottom: 8), child: Text(
        'Fitted · $fitted   /   ${_state.configBore.toStringAsFixed(2)} × ${_state.configStroke.toStringAsFixed(2)} mm',
        style: const TextStyle(color: InkTone.muted))),
      BenchMenu([
        for (final (page, icon) in menu)
          (key: 'workshop-${page.name}', label: page.title, icon: icon, open: () => _showBuildPage(page)),
        (key: 'build-health-link', label: 'Shop tests', icon: Icons.speed, open: _openHealth),
      ]),
      const SizedBox(height: 6),
      if (widget.onRepair != null) _repairLink(),
      const Text('Tap the engine to inspect a part. Changes stay in the draft until you apply them.',
        style: TextStyle(color: InkTone.muted, fontSize: 12)),
      const SectionTitle('Engine'),
      Row(spacing: 6, children: [
        for (final (id, label) in [(1, 'Two-stroke'), (0, 'Four-stroke')])
          Expanded(child: _choice(label, _state.engineId == id,
              _state.engineIsAvailable(id) ? () => _selectEngine(id) : null)),
      ]),
    ]);
  }

  Widget _spatialEditor() {
    final spec = _spec;
    final fitted = _fittedSpec;
    final part = _part;
    if (spec == null || fitted == null) {
      return _benchError == null ? const LinearProgressIndicator(color: InkTone.warning)
          : Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
              Text(_benchError!, style: const TextStyle(color: InkTone.stop)),
              OutlinedButton(onPressed: _readSpec, child: const Text('Retry')),
            ]);
    }
    void edit(BenchSpec value) => _stage(_config, _tune, value);
    void focus(int target) => widget.onBenchFocus?.call(target);
    WorkshopPanel workshop(WorkshopPane pane, {List<String>? dials}) => WorkshopPanel(
      pane: pane, dials: dials, spec: spec,
      geometry: _config, tune: _tune, library: _library,
      onLibrary: (value) => _saveWorkshop(library: value),
      onLoad: _stage, onLoadBuild: _stage, onFocus: focus,
      onTune: (tune) => _stage(_config, tune),
    );
    return Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
      if (_benchError != null)
        Semantics(liveRegion: true, child: Text(_benchError!, style: const TextStyle(color: InkTone.stop))),
      if (_shopBusy) const LinearProgressIndicator(color: InkTone.warning),
      if (_buildPage == _BuildPage.parts && _state.cylinders > 1 && part == null) ...[
          Wrap(spacing: 5, runSpacing: 4, children: [
            for (var i = 0; i < _state.cylinders; i++)
              _choice('C${i + 1}', _benchCylinder == i,
                _configDirty || _applying || _shopBusy || _benchCylinder == i ? null : () {
                  _pickBenchCylinder(i);
                  _readSpec();
                }, key: Key('bench-cylinder-$i')),
          ]),
        const Padding(padding: EdgeInsets.symmetric(vertical: 4), child: Text(
          'Build edits apply across the bank. Use Ring repair to service one cylinder.',
          style: TextStyle(color: InkTone.muted, fontSize: 12))),
      ],
      AbsorbPointer(absorbing: _applying || _shopBusy, child: switch (_buildPage) {
        _BuildPage.home => _buildHome(),
        _BuildPage.geometry => _configEditor(_state),
        _BuildPage.tuner => workshop(WorkshopPane.tuner),
        _BuildPage.builds when !_libraryReady => _libraryError == null
            ? const LinearProgressIndicator(color: InkTone.warning)
            : OutlinedButton(onPressed: _readWorkshop, child: Text('$_libraryError Retry')),
        _BuildPage.builds => workshop(WorkshopPane.builds),
        _BuildPage.fluids => BenchFields(fields: fluidFields, spec: spec, fitted: fitted,
            bore: _config.bore, onChanged: edit, onFocus: () => focus(3)),
        _BuildPage.parts => PartsEditor(
          part: part, spec: spec, fitted: fitted, bore: _config.bore,
          preview: _previewData, onChanged: edit, onFocus: focus,
          onInspect: (p) => inspectPart(p.id, _benchCylinder),
          geometry: part == null || part.geometry.isEmpty ? null : _configEditor(_state, only: part.geometry),
          tune: part == null || part.tune.isEmpty ? null : workshop(WorkshopPane.tuner, dials: part.tune),
          repair: widget.onRepair == null ? null : _repairLink(),
        ),
      }),
      if (_specChanges.isNotEmpty) ...[
        const SectionTitle('Parts & fluids · fitted → draft'),
        Readings({for (final f in _specChanges) f.label: '${f.format(fitted[f])} → ${f.format(spec[f])}'}),
      ],
      if (_snapshot.differences.isNotEmpty) DraftComparison(_snapshot),
    ]);
  }

  Widget _build() {
    final s = _state;
    if (!_connected) return const Text('Waiting for engine measurements…');
    if (_inBuild) return _spatialEditor();
    final draftName = workshopBuildName(_library, _config, _tune);
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: [
        SectionTitle('Engine · ${s.isTwoStroke ? (s.cylinders > 1 ? '${s.cylinders} × ${s.displacementCc.toStringAsFixed(1)} = ${s.totalDisplacementCc.toStringAsFixed(1)} cc' : '${s.displacementCc.toStringAsFixed(1)} cc') : '${s.displacementCc.toStringAsFixed(1)} cc'}'),
        Row(spacing: 6, children: [
          for (final (id, label) in [(1, 'Two-stroke'), (0, 'Four-stroke')])
            Expanded(child: _choice(label, s.engineId == id,
                s.engineIsAvailable(id) ? () => _selectEngine(id) : null)),
        ]),
        const SizedBox(height: 4),
        if (s.isTwoStroke) ...[
          WorkshopPanel(
            geometryEditor: _configEditor(s),
            onPageChanged: () { if (_scroll.hasClients) _scroll.jumpTo(0); },
            geometry: _config,
            tune: _tune,
            library: _library,
            onLibrary: (value) => _saveWorkshop(library: value),
            onLoad: _stage,
            onTune: (tune) => _stage(_config, tune),
          ),
          Text('Applied · ${workshopBuildName(_library, s.configValues, _appliedTune)}',
              style: const TextStyle(color: InkTone.muted)),
          if (_configDirty) ...[
            Text('Not applied yet · $draftName',
                style: const TextStyle(color: InkTone.warning)),
            if (MediaQuery.sizeOf(context).width < 1180 || MediaQuery.sizeOf(context).height < 560)
              DraftComparison(_snapshot),
          ],
        ] else
          _fourStrokeConfig(s),
        const SizedBox(height: 8),
        Wrap(spacing: 4, crossAxisAlignment: WrapCrossAlignment.center, children: [
          Text('Condition · ${s.healthSummary}',
              style: const TextStyle(color: InkTone.muted, fontSize: 12)),
          TextButton(
            key: const Key('build-health-link'),
            onPressed: _connected ? _openHealth : null,
            child: const Text('Lab → Health'),
          ),
        ]),
      ],
    );
  }

  Widget _configEditor(EngineControlsState s, {List<String>? only}) {
    final c = _config;
    final fitted = s.configValues;
    MapEntry<String, PrecisionReel> reel(String id, String label, String unit, double value,
        double applied, double min, double max, EngineConfigValues Function(double) edit,
        {double step = .01, int decimals = 2, String? description}) => MapEntry(id, PrecisionReel(
      key: Key('config-$id'), label: label, unit: unit, value: value, applied: applied,
      min: min, max: max, step: step, decimals: decimals, description: description,
      onFocus: !widget.spatial ? null : () => widget.onBenchFocus?.call(switch (id) {
        'stroke' || 'rod' || 'mps' => 2,
        'reed' => 3,
        'exhaust' || 'transfer' => 4,
        'pipe' => 5,
        _ => 1,
      }),
      onChanged: (v) => _editConfig(edit(v)),
    ));
    final shapeStock = sameGeometryShape(c, const EngineConfigValues());
    final configLabel = shapeStock
        ? 'Stock${c.cylinders > 1 ? ' × ${c.cylinders}' : ''}'
        : 'Custom${c.cylinders > 1 ? ' × ${c.cylinders}' : ''}';
    final reels = Map.fromEntries([
          reel('bore', 'Bore', 'mm', c.bore, fitted.bore, configBoreMin, configBoreMax,
              (v) => _config.copyWith(bore: v)),
          reel('stroke', 'Stroke', 'mm', c.stroke, fitted.stroke, configStrokeMin, configStrokeMax,
              (v) => _config.copyWith(stroke: v)),
          reel('rod', 'Rod length', 'mm', c.rod, fitted.rod, configRodMin, c.maxRod,
              (v) => _config.copyWith(rod: v)),
          reel('compression', 'Compression', ':1', c.compression, fitted.compression,
              configCompressionMin, configCompressionMax, (v) => _config.copyWith(compression: v)),
          reel('exhaust', 'Exhaust', '° ATDC', c.exhaustTiming, fitted.exhaustTiming,
              configExhaustMin, configExhaustMax, (v) => _config.copyWith(exhaustTiming: v)),
          reel('transfer', 'Transfer', '° ATDC', c.transferTiming, fitted.transferTiming,
              c.minTransfer, configTransferMax, (v) => _config.copyWith(transferTiming: v)),
          reel('reed', 'Reed stop', 'mm', c.reedLift, fitted.reedLift, configReedMin, configReedMax,
              (v) => _config.copyWith(reedLift: v)),
          reel('mps', 'MPS limit', 'm/s', c.maxMeanPistonSpeed, fitted.maxMeanPistonSpeed,
              configMpsMin, configMpsMax, (v) => _config.copyWith(maxMeanPistonSpeed: v),
              step: .5, decimals: 1,
              description: 'Mean piston speed ceiling; the rev limiter follows the stroke.'),
          reel('pipe', 'Pipe length', 'mm', c.pipeLength, fitted.pipeLength,
              0, configPipeMax, (v) => _config.copyWith(pipeLength: v),
              step: 5, decimals: 0,
              description: '0 = automatic tuned length. Otherwise 300–1800 mm from exhaust face to baffle midpoint.'),
    ]);
    if (only != null) {
      return Column(children: [for (final id in only) reels[id]!]);
    }
    final trapped = _previewData['trappedCompression'] as num? ?? c.trappedCompression;
    final exhaust = _previewData['exhaustTiming'] as num? ?? c.exhaustTiming;
    final transfer = _previewData['transferTiming'] as num? ?? c.transferTiming;
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: [
        const SectionTitle('Cylinders'),
        Row(spacing: 4, children: [
          for (var n = configCylindersMin; n <= configCylindersMax; n++)
            Expanded(
              child: _choice(
                '$n',
                c.cylinders == n,
                () {
                  if (widget.spatial) widget.onBenchFocus?.call(0);
                  _editConfig(c.copyWith(cylinders: n));
                },
                key: Key('config-cylinders-$n'),
              ),
            ),
        ]),
        Text(
          c.cylinders > 1
              ? '${c.cylinders} identical cylinders on one crankshaft · ${c.displacementCc.toStringAsFixed(2)} × ${c.cylinders} = '
                  '${c.totalDisplacementCc.toStringAsFixed(2)} cc · even firing every ${_trimmed(360 / c.cylinders, 1)}°'
              : 'Single cylinder. Each added cylinder shares the crankshaft and fires evenly every 360°/N.',
          style: const TextStyle(color: InkTone.muted, fontSize: 12),
        ),
        const SizedBox(height: 2),
        InstrumentGrid(children: [
          ...reels.values,
          InstrumentField(label: 'Displacement   cc', readOnly: true,
            changed: fitted.displacementCc != c.displacementCc || fitted.cylinders != c.cylinders,
            child: FittedBox(fit: BoxFit.scaleDown, child: Text(
              c.cylinders > 1 ? c.totalDisplacementCc.toStringAsFixed(2) : c.displacementCc.toStringAsFixed(2),
              key: const Key('draft-displacement'),
              style: instrumentStyle.copyWith(fontSize: 13, fontWeight: FontWeight.w600)))),
        ]),
        const Text('Drag to scrub · Tap to type · 0.01 mm', style: TextStyle(color: InkTone.muted, fontSize: 11)),
        SectionTitle('Two-stroke configuration · $configLabel'),
        Row(spacing: 4, children: [
          for (final preset in enginePresets)
            Expanded(child: _choice(preset.name, sameGeometryShape(c, preset.values),
                () => _stagePreset(preset))),
        ]),
        const SectionTitle('Derived geometry'),
        Readings({
          'Displacement': '${c.displacementCc.toStringAsFixed(2)} cc',
          if (c.cylinders > 1)
            'Total displacement': '${c.totalDisplacementCc.toStringAsFixed(2)} cc (${c.cylinders} × ${c.displacementCc.toStringAsFixed(2)})',
          'Trapped compression': '${trapped.toStringAsFixed(2)}:1',
          'Exhaust duration': '${_trimmed(360.0 - 2 * exhaust, 2)}°',
          'Transfer duration': '${_trimmed(360.0 - 2 * transfer, 2)}°',
          'Rev limit': '${c.cutRpm.round()} rpm at ${c.maxMeanPistonSpeed.toStringAsFixed(1)} m/s',
          'Pipe resonance': '${c.pipePeakRpm.round()} rpm · total ${c.pipeTotalMm.round()} mm',
        }),
        ExpansionTile(
          tilePadding: EdgeInsets.zero,
          childrenPadding: const EdgeInsets.only(bottom: 8),
          title: const Text('More derived values',
              style: TextStyle(color: InkTone.muted, fontSize: 13, fontWeight: FontWeight.w600)),
          children: [
            Readings({
              'Clearance volume': '${c.clearanceCc.toStringAsFixed(2)} cc per cylinder',
              'Port gap': '${_trimmed(c.portGap, 2)}°',
              'Rod / stroke': c.rodRatio.toStringAsFixed(3),
              'Pin depth': '${c.pinDepthMm.toStringAsFixed(2)} mm',
              'Crown height': '${c.crownY.toStringAsFixed(2)} mm',
              'Piston height': '${c.pistonHeightMm.toStringAsFixed(2)} mm',
              'Chamber height': '${c.chamberHeightMm.toStringAsFixed(3)} mm',
              'Pipe tuned length': c.pipeIsAuto
                  ? '${c.resolvedPipeLengthMm.round()} mm (auto)'
                  : '${c.resolvedPipeLengthMm.round()} mm',
              'Chamber diameters': 'H ${c.pipeHeaderDiameterMm.toStringAsFixed(1)} · '
                  'B ${c.pipeBellyDiameterMm.toStringAsFixed(1)} · '
                  'S ${c.pipeStingerDiameterMm.toStringAsFixed(1)} mm',
              'Outer shell': c.fullShell ? 'Oversize casting' : 'Stock casting',
            }),
            const SizedBox(height: 6),
            const Text(
              'Longer rods and more stroke raise the crown above 160 mm to keep at least 18 mm pin depth. '
              'Bore over 58 mm, stroke over 64 mm or a raised crown rebuilds the oversize outer shell. '
              'Transfer opens at least 12° after exhaust. Pipe length 0 auto-tunes to 78% of the '
              'mean-piston-speed rev ceiling; a shorter pipe peaks higher. Cylinder count and pipe '
              'are staged with the geometry until Apply.',
              style: TextStyle(color: InkTone.muted, fontSize: 12),
            ),
          ],
        ),
        const SizedBox(height: 8),
        const Text('Apply stops the engine and fits the draft geometry, cylinder count and tune. Wear and damage are kept per cylinder.',
            style: TextStyle(color: InkTone.muted, fontSize: 12)),
      ],
    );
  }

  Widget _draftActions() {
    if (widget.spatial) {
      final locked = _applying || _shopBusy || !_configDirty || _spec == null;
      final count = _snapshot.differences.length + _specChanges.length;
      final text = _applying ? 'Applying…' : _dyno.pulling ? 'Pull active · Locked'
          : count == 0 ? 'No changes' : '$count staged · Apply stops engine';
      return Row(spacing: 6, children: [
        Expanded(child: FittedBox(fit: BoxFit.scaleDown, alignment: Alignment.centerLeft,
          child: Text(text, style: TextStyle(color: _configDirty ? InkTone.warning : InkTone.muted)))),
        Flexible(child: KeyedSubtree(key: const Key('config-reset'),
            child: _transportKey('Reset', Icons.undo, locked ? null : _resetConfig))),
        Flexible(child: FilledButton(
          key: const Key('config-apply'),
          style: FilledButton.styleFrom(backgroundColor: InkTone.warning, foregroundColor: InkTone.bed,
              minimumSize: const Size(90, 36), shape: keyShape, padding: const EdgeInsets.symmetric(horizontal: 6)),
          onPressed: locked || _dyno.pulling ? null : _applyConfig,
          child: const FittedBox(fit: BoxFit.scaleDown, child: Text('Apply')))),
      ]);
    }
    return Row(spacing: 6, children: [
        Expanded(flex: 2, child: FittedBox(fit: BoxFit.scaleDown, alignment: Alignment.centerLeft,
          child: Text(_dyno.pulling ? 'Pull active · Locked' : _configDirty
            ? '${_snapshot.differences.length} changes · Apply stops engine'
            : 'Applied · ${_config.totalDisplacementCc.toStringAsFixed(2)} cc',
            style: TextStyle(fontSize: 12, color: _configDirty ? InkTone.warning : InkTone.muted)))),
        Expanded(
          child: SizedBox(
            height: 36,
            child: FilledButton(
              key: const Key('config-apply'),
              style: FilledButton.styleFrom(
                backgroundColor: InkTone.accent,
                foregroundColor: InkTone.bed,
                disabledBackgroundColor: InkTone.key,
                disabledForegroundColor: InkTone.muted,
                shape: keyShape,
              ),
              onPressed: _connected && _configDirty && !_dyno.pulling ? _applyConfig : null,
              child: const FittedBox(
                fit: BoxFit.scaleDown,
                child: Text('Apply', style: TextStyle(fontWeight: FontWeight.w700)),
              ),
            ),
          ),
        ),
        Expanded(
          child: SizedBox(
            height: 36,
            child: OutlinedButton(
              key: const Key('config-reset'),
              style: OutlinedButton.styleFrom(
                foregroundColor: InkTone.ink,
                side: const BorderSide(color: InkTone.edge),
                shape: keyShape,
              ),
              onPressed: _connected && _configDirty ? _resetConfig : null,
              child: const FittedBox(
                fit: BoxFit.scaleDown,
                child: Text('Reset', style: TextStyle(fontWeight: FontWeight.w600)),
              ),
            ),
          ),
        ),
      ]);
  }

  Widget _fourStrokeConfig(EngineControlsState s) {
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: [
        const SectionTitle('Four-stroke geometry'),
        Readings({
          'Bore × stroke': '${_trimmed(s.boreMm, 2)} × ${_trimmed(s.strokeMm, 2)} mm',
          'Rod length': '${_trimmed(s.rodMm, 2)} mm',
          'Displacement': '${s.displacementCc.toStringAsFixed(2)} cc',
          'Compression': '${s.compression.toStringAsFixed(2)}:1 assumed',
        }),
        const SizedBox(height: 4),
        const Text(
          'The four-stroke is a single-cylinder reference assembly. Parameter configuration and '
          'cylinder count apply to the two-stroke.',
          style: TextStyle(color: InkTone.muted, fontSize: 12),
        ),
        if (s.engineIsAvailable(1))
          Align(
            alignment: Alignment.centerRight,
            child: TextButton(
              onPressed: _connected ? () => _selectEngine(1) : null,
              child: const Text('Configure two-stroke'),
            ),
          ),
        if (!s.configStock)
          Text(
            'Staged two-stroke configuration: ${_trimmed(s.configBore, 2)} × '
            '${_trimmed(s.configStroke, 2)} mm, ${s.configCompression.toStringAsFixed(2)}:1'
            '${s.configCylinders > 1 ? ', ${s.configCylinders} cylinders' : ''}.',
            style: const TextStyle(color: InkTone.muted, fontSize: 12),
          ),
      ],
    );
  }

  Widget _shopTools() {
    final stopped = !_state.active && !_dyno.pulling && _state.actualRpm.abs() < 1;
    final ready = stopped && !_shopBusy && !_applying;
    return Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
      const SectionTitle('Shop tests · simulated'),
      const Text('Fitted engine only. Air-only motoring, closed-TDC leak-down and crankcase hold.',
          style: TextStyle(color: InkTone.muted, fontSize: 12)),
      if (!stopped)
        const Text('Stop the engine and finish any pull first.', style: TextStyle(color: InkTone.warning)),
      if (_configDirty)
        const Text('Apply or reset in Build before service.', style: TextStyle(color: InkTone.warning)),
      FilledButton(
        key: const Key('shop-run-diagnostics'),
        style: FilledButton.styleFrom(backgroundColor: InkTone.warning, foregroundColor: InkTone.bed),
        onPressed: ready ? () => _shop() : null,
        child: Text(_shopBusy ? 'Working…' : 'Test compression & leaks')),
      if (_shopError != null) Semantics(liveRegion: true, child: Text(_shopError!,
          style: const TextStyle(color: InkTone.stop))),
      if (_results != null) ShopResults(_results!),
      if (widget.onRepair != null) _repairLink(),
      ExpansionTile(tilePadding: EdgeInsets.zero, title: const Text('Other service', style: TextStyle(fontSize: 14)),
        children: [
          const Text('Service changes the fitted engine immediately.',
            style: TextStyle(color: InkTone.muted, fontSize: 12)),
          Wrap(spacing: 6, children: [
            for (final (action, label) in [(2, 'Hone bore'), (3, 'New piston'),
                (4, 'New crank seals'), (5, 'New gaskets + torque'), (6, 'Clean plug'), (7, 'Age +10 h soak')])
              OutlinedButton(onPressed: ready && !_configDirty ? () => _shop(action) : null,
                child: Text(label)),
          ]),
        ]),
    ]);
  }

  Widget _healthTab() {
    final s = _state;
    if (!_connected) return const Text('Waiting for engine measurements…');
    final focus = _focusLabel(s);
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: [
        if (widget.spatial && s.isTwoStroke) _shopTools(),
        HealthPanel(
          state: s,
          subject: focus,
          rebuildLabel: 'Rebuild engine…',
          onRebuild: _connected && (!widget.spatial ||
              (!_configDirty && !s.active && !_dyno.pulling && !_shopBusy && !_applying)) ? _confirmRebuild : null,
        ),
        if (s.isTwoStroke && s.cylinders > 1) ...[
          const SectionTitle('All cylinders'),
          for (var i = 0; i < s.cylinderReadings.length; i++)
            InkWell(
              key: Key('health-cylinder-$i'),
              onTap: _connected ? () => _selectFocus(i) : null,
              child: Padding(
                padding: const EdgeInsets.symmetric(vertical: 5),
                child: Row(spacing: 6, children: [
                  SizedBox(width: 26, child: Text('C${i + 1}',
                      style: TextStyle(fontWeight: FontWeight.w700,
                          color: s.focusCylinder == i ? InkTone.accent : InkTone.ink))),
                  Expanded(child: Text(
                    '${s.cylinderReadings[i].angleDeg.round()}° · '
                    '${s.cylinderReadings[i].temperatureK.round()} K · '
                    'wear ${(s.cylinderReadings[i].wear * 100).round()}% · '
                    'damage ${(s.cylinderReadings[i].worstDamage * 100).round()}%',
                    style: const TextStyle(color: InkTone.muted, fontSize: 12),
                  )),
                ]),
              ),
            ),
          const Text(
            'Health gauges above show the focused cylinder. Damage and wear are kept per cylinder slot '
            'across cylinder-count changes and cleared only by Rebuild below.',
            style: TextStyle(color: InkTone.muted, fontSize: 12),
          ),
        ],
      ],
    );
  }

  Widget _faultsTab() {
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: [
        const SectionTitle('Inject a fault'),
        _faultSelector(),
        const SizedBox(height: 6),
        Text(
          _state.fault == 0
              ? 'Break one thing on purpose to see its symptoms: starting, mixture, cooling or wear. Rebuild in Health clears it.'
              : 'Injected fault: ${_faults[_state.fault.clamp(0, _faults.length - 1)]}. '
                  'Cold reset restores a cold engine without clearing stored damage. Rebuild in Health clears it.',
          style: const TextStyle(color: InkTone.muted, fontSize: 12),
        ),
        if (_state.reason != 0)
          Padding(
            padding: const EdgeInsets.only(top: 8),
            child: Text('Last stop reason: ${_state.reasonName}',
                style: const TextStyle(color: InkTone.muted, fontSize: 12)),
          ),
      ],
    );
  }

  Widget _faultSelector() {
    final fault = _state.fault;
    return Row(spacing: 8, children: [
      Expanded(child: DropdownButton<int>(
        isExpanded: true,
        value: fault >= 0 && fault < _faults.length ? fault : null,
        hint: const Text('Fault'),
        style: Theme.of(context).textTheme.bodyMedium,
        selectedItemBuilder: (context) => [
          for (final name in _faults)
            Align(
              alignment: Alignment.centerLeft,
              child: FittedBox(fit: BoxFit.scaleDown, child: Text('Fault: $name')),
            ),
        ],
        items: [
          for (final (id, name) in _faults.indexed)
            DropdownMenuItem(value: id, child: FittedBox(fit: BoxFit.scaleDown, child: Text(name))),
        ],
        onChanged: !_connected ? null : (fault) {
          if (fault != null) _send('setFault', {'fault': fault});
        },
      )),
      Flexible(
        child: TextButton(
          onPressed: !_connected ? null : () => _send('resetCold'),
          child: const FittedBox(fit: BoxFit.scaleDown, child: Text('Cold reset')),
        ),
      ),
    ]);
  }

  Widget _choice(String label, bool selected, VoidCallback? choose, {Key? key}) =>
      ConsoleChoice(label, key: key, selected: selected, onPressed: _connected ? choose : null);
}
