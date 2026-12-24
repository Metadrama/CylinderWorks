import 'dart:async';

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import 'engine_state.dart';
import 'inspection.dart';
import 'monitoring_overlay.dart';
import 'pressure_trace.dart';

export 'engine_state.dart' show EngineControlsState;

const _controls = MethodChannel('engine/controls');
const _minIdle = 900.0;
const _maxIdle = 3000.0;
const _faults = ['Healthy', 'Weak battery', 'No spark', 'Rich / flooded'];
const _parts = ['Crank', 'Rod', 'Piston', 'Housing', 'Valvetrain', 'Gears', 'Gas'];
final _speeds = {1.0: '1×', .25: '0.25×', .1: '0.1×', .025: '0.025×'};

enum _Page { run, view, inspect, trace }

class EngineControlsPanel extends StatefulWidget {
  const EngineControlsPanel({
    super.key,
    this.onStateChanged,
    this.compact = false,
    this.expanded = false,
    this.onToggleSize,
  });

  final ValueChanged<EngineControlsState>? onStateChanged;
  final bool compact, expanded;
  final VoidCallback? onToggleSize;

  @override
  State<EngineControlsPanel> createState() => _EngineControlsPanelState();
}

class _EngineControlsPanelState extends State<EngineControlsPanel> {
  EngineControlsState _state = const EngineControlsState();
  bool _connected = false;
  _Page _page = _Page.run;
  bool _diagnostics = false;
  // Unlike the engine's setpoint, the next start target survives a cut/reset.
  double _idle = 1200;
  double? _dragIdle, _dragAngle;
  final _scroll = ScrollController(keepScrollOffset: false);
  Timer? _poll;
  Future<void> _tail = Future.value();
  int _revision = 0;
  bool _busy = false;

  @override
  void initState() {
    super.initState();
    _send('getControls');
    // Avoid sampling the same crank angle every cycle at 1,200 rpm (100 ms).
    _poll = Timer.periodic(const Duration(milliseconds: 73), (_) {
      if (!_busy) _send('getControls');
    });
  }

  @override
  void dispose() {
    _poll?.cancel();
    _scroll.dispose();
    super.dispose();
  }

  // Serialize commands (including resume after a paused Start/Stop). A new
  // command invalidates any older reply, even a poll already on the wire.
  void _send(String method, [Map<String, Object?>? args]) {
    final revision = ++_revision;
    _busy = true;
    _tail = _tail.then((_) async {
      if (!mounted) return;
      Map<String, Object?>? result;
      try {
        result = await _controls.invokeMapMethod<String, Object?>(method, args);
        if (!mounted) return;
        if (method == 'setRpm' &&
            args?['activeOnly'] != true &&
            result?['paused'] == true) {
          result = await _controls.invokeMapMethod<String, Object?>(
            'setPaused',
            {'paused': false},
          );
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
        if (_connected) setState(() => _connected = false);
        return;
      }
      final next = EngineControlsState.fromMap(result);
      setState(() {
        _state = next;
        _connected = true;
        if (next.active) _idle = next.rpm.clamp(_minIdle, _maxIdle).toDouble();
        if (!next.paused) _dragAngle = null;
      });
      widget.onStateChanged?.call(next);
    });
  }

  void _commitIdle(double value) {
    setState(() {
      _idle = value.roundToDouble();
      _dragIdle = null;
    });
    // Staging an idle while stopped must never operate the starter. Native
    // rechecks this condition in case a start fails during the drag.
    if (_state.active) _send('setRpm', {'rpm': _idle, 'activeOnly': true});
  }

  void _preview(double degrees) {
    setState(() => _dragAngle = degrees);
    // Drop intermediate poses if the renderer is busy. Always send the final one.
    if (!_busy) _send('setAngleDegrees', {'degrees': degrees});
  }

  double get _angle => (_dragAngle ?? _state.angleDeg).clamp(0.0, 720.0);

  @override
  Widget build(BuildContext context) {
    return Material(
      color: const Color(0xff131b24),
      borderRadius: BorderRadius.circular(widget.compact ? 0 : 16),
      clipBehavior: Clip.antiAlias,
      child: DefaultTextStyle.merge(
        style: const TextStyle(color: Colors.white, fontSize: 13),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.stretch,
          children: [
            _status(),
            _navigation(),
            const Divider(height: 1, color: Colors.white12),
            Expanded(
              child: Scrollbar(
                controller: _scroll,
                child: ScrollConfiguration(
                  behavior: ScrollConfiguration.of(context).copyWith(scrollbars: false),
                  child: SingleChildScrollView(
                    controller: _scroll,
                    padding: const EdgeInsets.fromLTRB(12, 6, 12, 12),
                    child: switch (_page) {
                      _Page.run => _run(),
                      _Page.view => _view(),
                      _Page.inspect => _connected
                          ? Inspection(state: _state)
                          : const Text('Waiting for engine measurements…'),
                      _Page.trace => PressureTrace(
                        samples: _connected ? _state.pressureTrace : const [],
                        paused: _state.paused,
                        compact: widget.compact && !widget.expanded,
                      ),
                    },
                  ),
                ),
              ),
            ),
          ],
        ),
      ),
    );
  }

  Widget _status() {
    final s = _state;
    return Container(
      height: 36,
      padding: const EdgeInsets.symmetric(horizontal: 12),
      color: const Color(0xff1c2835),
      child: Row(
        spacing: 6,
        children: [
          Icon(
            s.paused ? Icons.pause_circle_outline : Icons.circle,
            size: s.paused ? 16 : 9,
            color: !_connected || s.paused
                ? Colors.white70
                : s.reason != 0 || s.state == 5
                ? const Color(0xfffab219)
                : s.active
                ? const Color(0xff5bd3a5)
                : Colors.white60,
          ),
          Flexible(
            flex: 4,
            child: FittedBox(
              fit: BoxFit.scaleDown,
              child: Text(
                !_connected ? 'Connecting…' : s.paused ? 'Paused' : s.stateName,
                style: const TextStyle(fontWeight: FontWeight.bold, fontSize: 14),
              ),
            ),
          ),
          if (_connected) ...[
            Flexible(
              flex: 4,
              child: FittedBox(
                fit: BoxFit.scaleDown,
                child: Text(s.paused ? 'Pose only' : '${s.actualRpm.round()} rpm'),
              ),
            ),
            Expanded(
              flex: 7,
              child: FittedBox(
                alignment: Alignment.centerRight,
                fit: BoxFit.scaleDown,
                child: Text('${strokeAt(_angle)}  ${_angle.floor()}°'),
              ),
            ),
          ],
        ],
      ),
    );
  }

  Widget _navigation() {
    const labels = ['Run', 'View', 'Inspect', 'Trace'];
    return Row(
      children: [
        for (final page in _Page.values)
          Expanded(
            child: Semantics(
              selected: page == _page,
              button: true,
              child: InkWell(
                onTap: () {
                  _scroll.jumpTo(0);
                  setState(() => _page = page);
                },
                child: Container(
                  alignment: Alignment.center,
                  height: 44,
                  padding: const EdgeInsets.symmetric(horizontal: 4),
                  decoration: BoxDecoration(
                    border: Border(
                      bottom: BorderSide(
                        width: 2,
                        color: page == _page
                            ? Theme.of(context).colorScheme.primary
                            : Colors.transparent,
                      ),
                    ),
                  ),
                  child: FittedBox(
                    fit: BoxFit.scaleDown,
                    child: Text(
                      labels[page.index],
                      style: TextStyle(
                        fontWeight: FontWeight.w600,
                        color: page == _page ? Colors.white : Colors.white70,
                      ),
                    ),
                  ),
                ),
              ),
            ),
          ),
        if (widget.onToggleSize != null)
          IconButton(
            visualDensity: VisualDensity.compact,
            tooltip: widget.expanded ? 'Shrink controls' : 'Expand controls',
            onPressed: widget.onToggleSize,
            icon: Icon(widget.expanded ? Icons.expand_more : Icons.expand_less),
          ),
      ],
    );
  }

  Widget _run() {
    final s = _state;
    final idle = _dragIdle ?? _idle;
    const padding = EdgeInsets.symmetric(horizontal: 6);
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: [
        Row(
          spacing: 6,
          children: [
            Expanded(
              child: FilledButton(
                style: FilledButton.styleFrom(padding: padding),
                onPressed: !_connected || s.active
                    ? null
                    : () => _send('setRpm', {'rpm': _idle}),
                child: const FittedBox(child: Text('Start')),
              ),
            ),
            Expanded(
              child: OutlinedButton(
                style: OutlinedButton.styleFrom(padding: padding),
                onPressed: !_connected ? null : () => _send('setRpm', {'rpm': 0.0}),
                child: const FittedBox(child: Text('Stop')),
              ),
            ),
            Expanded(
              child: FilledButton.tonal(
                style: FilledButton.styleFrom(padding: padding),
                onPressed: !_connected
                    ? null
                    : () => _send('setPaused', {'paused': !s.paused}),
                child: FittedBox(child: Text(s.paused ? 'Resume' : 'Pause')),
              ),
            ),
          ],
        ),
        if (s.reason != 0)
          Row(
            spacing: 6,
            children: [
              const Icon(Icons.warning_amber, color: Color(0xfffab219), size: 18),
              Expanded(child: Text('Reason: ${s.reasonName}')),
            ],
          ),
        if (s.paused) ...[
          Row(
            children: [
              const Text('Pose'),
              Expanded(
                child: Slider(
                  max: 720,
                  value: _angle,
                  semanticFormatterCallback: (v) => '${v.round()} degrees',
                  onChanged: _connected ? _preview : null,
                  onChangeEnd: (degrees) {
                    setState(() => _dragAngle = null);
                    _send('setAngleDegrees', {'degrees': degrees});
                  },
                ),
              ),
              Text('${_angle.floor()}°'),
            ],
          ),
          Geometry(state: s),
          const Text('Thermodynamics frozen. Resume returns to the simulation.'),
          const SizedBox(height: 6),
        ],
        Row(
          spacing: 4,
          children: [
            const Tooltip(message: 'Playback speed · RPM unchanged', child: Icon(Icons.slow_motion_video, size: 20)),
            for (final entry in _speeds.entries)
              Expanded(
                child: _choice(
                  entry.value,
                  (s.timeScale - entry.key).abs() < .0001,
                  () => _send('setTimeScale', {'scale': entry.key}),
                ),
              ),
          ],
        ),
        if (!s.paused)
          Row(
            children: [
              const Text('Idle'),
              Expanded(
                child: Slider(
                  min: _minIdle,
                  max: _maxIdle,
                  divisions: 42,
                  value: idle,
                  semanticFormatterCallback: (v) => '${v.round()} rpm',
                  onChanged: (v) => setState(() => _dragIdle = v),
                  onChangeEnd: _commitIdle,
                ),
              ),
              Text('${idle.round()} rpm'),
            ],
          ),
        Row(
          spacing: 8,
          children: [
            Expanded(
              child: DropdownButton<int>(
                isExpanded: true,
                value: s.fault >= 0 && s.fault < _faults.length ? s.fault : null,
                hint: const Text('Fault'),
                style: Theme.of(context).textTheme.bodySmall,
                selectedItemBuilder: (context) => [
                  for (final name in _faults)
                    Align(
                      alignment: Alignment.centerLeft,
                      child: FittedBox(fit: BoxFit.scaleDown, child: Text('Fault: $name')),
                    ),
                ],
                items: [
                  for (final (id, name) in _faults.indexed)
                    DropdownMenuItem(value: id, child: Text(name)),
                ],
                onChanged: !_connected ? null : (fault) {
                  if (fault != null) _send('setFault', {'fault': fault});
                },
              ),
            ),
            TextButton(
              style: TextButton.styleFrom(padding: padding),
              onPressed: !_connected ? null : () => _send('resetCold'),
              child: const Text('Cold reset'),
            ),
          ],
        ),
        const SizedBox(height: 6),
        const Text(
          'Playback changes time, not RPM. Pause to scrub 0–720°.',
          style: TextStyle(color: Colors.white70),
        ),
        if (_connected && !s.paused) ...[
          const Divider(height: 22),
          StartReadings(state: s),
        ],
      ],
    );
  }

  Widget _choice(String label, bool selected, VoidCallback choose) {
    return Semantics(
      selected: selected,
      child: TextButton(
        style: TextButton.styleFrom(
          foregroundColor: selected ? Colors.white : Colors.white70,
          backgroundColor: selected ? const Color(0xff284e75) : Colors.white.withValues(alpha: .05),
          shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(8)),
          padding: const EdgeInsets.symmetric(horizontal: 6),
          textStyle: const TextStyle(fontSize: 13, fontWeight: FontWeight.w600),
        ),
        onPressed: _connected ? choose : null,
        child: FittedBox(fit: BoxFit.scaleDown, child: Text(label)),
      ),
    );
  }

  Widget _view() {
    final s = _state;
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: [
        SectionTitle('Camera · ${s.cameraName}'),
        Wrap(
          spacing: 6,
          children: [
            for (final (id, name) in cameraPresets.indexed)
              _choice(name, s.cameraPreset == id, () => _send('setCameraPreset', {'preset': id})),
          ],
        ),
        const SectionTitle('Visible parts'),
        Wrap(
          spacing: 6,
          children: [
            for (final (part, label) in _parts.indexed)
              FilterChip(
                label: Text(label),
                selected: s.visible(part),
                onSelected: !_connected ? null : (visible) => _send('setPartVisible', {
                  'part': part,
                  'visible': visible,
                }),
              ),
          ],
        ),
        SectionTitle('Render quality · ${s.qualityName}'),
        Wrap(
          spacing: 6,
          crossAxisAlignment: WrapCrossAlignment.center,
          children: [
            FilterChip(
              label: const Text('Adaptive res'),
              selected: !s.resolutionScaleLocked,
              onSelected: !_connected ? null : (adaptive) => _send('setResolutionScaleLocked', {
                'locked': !adaptive,
              }),
            ),
            if (!_diagnostics)
              TextButton(
                onPressed: () => setState(() => _diagnostics = true),
                child: const Text('Diagnostics'),
              ),
          ],
        ),
        if (_diagnostics)
          MonitoringOverlay(
            expanded: true,
            onClose: () => setState(() => _diagnostics = false),
          ),
        const SizedBox(height: 8),
        const Text(
          'Drag to orbit · Two fingers to pan · Pinch to zoom. Use Move to reposition the assembly.\n\n'
          'Blue shows intake flow, a blue-white flash marks spark, and orange shows heat release and exhaust. '
          'Gas motion illustrates the single-zone model, not 3D CFD.',
          style: TextStyle(color: Colors.white70),
        ),
      ],
    );
  }
}
