import 'dart:async';

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

const _kControlsChannel = MethodChannel('engine/controls');

/// Mirrors the native EngineCore control state.
class EngineControlsState {
  EngineControlsState({
    this.rpm = 0.0,
    this.actualRpm = 0.0,
    this.state = 0,
    this.paused = false,
    this.visibleMask = 7,
    this.angleDeg = 0.0,
  });

  /// Governor setpoint (what the slider asks for).
  final double rpm;
  /// What the shaft is actually doing right now.
  final double actualRpm;
  /// 0 stopped, 1 cranking, 2 running.
  final int state;
  final bool paused;
  final int visibleMask; // bit0 crank, bit1 rod, bit2 piston
  final double angleDeg;

  bool visible(int part) => (visibleMask & (1 << part)) != 0;
  String get stateName => const ['Stopped', 'Cranking', 'Running'][state.clamp(0, 2)];

  static EngineControlsState fromMap(Object? map) {
    if (map is! Map) return EngineControlsState();
    double asDouble(Object? v) => v is num ? v.toDouble() : 0.0;
    int asInt(Object? v) => v is num ? v.toInt() : 0;
    return EngineControlsState(
      rpm: asDouble(map['rpm'] ?? 0.0),
      actualRpm: asDouble(map['actualRpm'] ?? map['rpm'] ?? 0.0),
      state: asInt(map['state'] ?? 0),
      paused: map['paused'] == true,
      visibleMask: asInt(map['visibleMask'] ?? 7),
      angleDeg: asDouble(map['angleDeg']),
    );
  }
}

/// Interactive evaluation panel: part visibility, crank speed, pause, angle.
class EngineControlsPanel extends StatefulWidget {
  const EngineControlsPanel({super.key, this.onStateChanged, this.compact = false});

  final ValueChanged<EngineControlsState>? onStateChanged;

  /// Compact mode is the phone layout: the panel spans the dock width instead
  /// of a fixed 300 px card, and secondary help text is dropped.
  final bool compact;

  @override
  State<EngineControlsPanel> createState() => _EngineControlsPanelState();
}

class _EngineControlsPanelState extends State<EngineControlsPanel> {
  EngineControlsState _state = EngineControlsState();
  bool _draggingSpeed = false;
  bool _draggingAngle = false;
  bool _adaptiveResolution = true;
  double _sliderRpm = 0.0;
  double _sliderAngle = 0.0;
  Timer? _poll;

  @override
  void initState() {
    super.initState();
    _poll = Timer.periodic(const Duration(milliseconds: 250), (_) => _refresh());
    _refresh();
  }

  @override
  void dispose() {
    _poll?.cancel();
    super.dispose();
  }

  Future<void> _refresh() async {
    if (_draggingSpeed || _draggingAngle) return;
    try {
      final res = await _kControlsChannel.invokeMethod('getControls');
      if (!mounted || res == null) return;
      final s = EngineControlsState.fromMap(res);
      setState(() {
        _state = s;
        _sliderRpm = s.rpm;
        _sliderAngle = s.angleDeg;
      });
      widget.onStateChanged?.call(s);
    } on MissingPluginException {
      // Non-Android or channel not ready; ignore.
    } catch (_) {}
  }

  Future<void> _send(String method, Map<String, Object?> args) async {
    try {
      final res = await _kControlsChannel.invokeMethod(method, args);
      if (!mounted) return;
      if (res != null) {
        final s = EngineControlsState.fromMap(res);
        setState(() => _state = s);
        widget.onStateChanged?.call(s);
      }
    } on MissingPluginException {
    } catch (_) {}
  }

  Future<void> _setRpm(double rpm) async {
    setState(() {
      _sliderRpm = rpm;
      _state = EngineControlsState(
        rpm: rpm,
        actualRpm: _state.actualRpm,
        state: _state.state,
        paused: _state.paused,
        visibleMask: _state.visibleMask,
        angleDeg: _state.angleDeg,
      );
    });
    await _send('setRpm', {'rpm': rpm});
  }

  Future<void> _setPaused(bool paused) async {
    setState(() => _state = EngineControlsState(
          rpm: _state.rpm,
          actualRpm: _state.actualRpm,
          state: _state.state,
          paused: paused,
          visibleMask: _state.visibleMask,
          angleDeg: _state.angleDeg,
        ));
    await _send('setPaused', {'paused': paused});
  }

  Future<void> _setVisible(int part, bool visible) async {
    await _send('setPartVisible', {'part': part, 'visible': visible});
  }

  Future<void> _setAdaptiveResolution(bool adaptive) async {
    setState(() => _adaptiveResolution = adaptive);
    await _send('setResolutionScaleLocked', {'locked': !adaptive});
  }

  Future<void> _setAngle(double deg) async {
    setState(() {
      _sliderAngle = deg;
      _state = EngineControlsState(
        rpm: _state.rpm,
        actualRpm: _state.actualRpm,
        state: _state.state,
        paused: _state.paused,
        visibleMask: _state.visibleMask,
        angleDeg: deg,
      );
    });
    await _send('setAngleDegrees', {'degrees': deg});
  }

  @override
  Widget build(BuildContext context) {
    final s = _state;
    final compact = widget.compact;
    return Container(
      width: compact ? null : 300,
      decoration: BoxDecoration(
        color: compact ? Colors.transparent : Colors.black.withOpacity(0.55),
        borderRadius: BorderRadius.circular(12),
      ),
      padding: compact ? EdgeInsets.zero : const EdgeInsets.fromLTRB(12, 10, 12, 12),
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        mainAxisSize: MainAxisSize.min,
        children: [
          Row(
            children: [
              const Text('Controls', style: TextStyle(fontSize: 14, fontWeight: FontWeight.bold)),
              const Spacer(),
              Text('${s.angleDeg.toStringAsFixed(0)}°',
                  style: const TextStyle(fontSize: 12, color: Colors.white70)),
            ],
          ),
          const SizedBox(height: 8),

          // ---- part visibility -------------------------------------------
          Wrap(
            spacing: 6,
            children: [
              _partChip(0, 'Crank', s.visible(0)),
              _partChip(1, 'Rod', s.visible(1)),
              _partChip(2, 'Piston', s.visible(2)),
              _partChip(
                -1,
                'Adaptive res',
                _adaptiveResolution,
                onTap: () => _setAdaptiveResolution(!_adaptiveResolution),
              ),
            ],
          ),
          const SizedBox(height: 10),

          // ---- speed ------------------------------------------------------
          Row(
            children: [
              const Text('Speed', style: TextStyle(fontSize: 12)),
              const Spacer(),
              Text('${_state.actualRpm.toStringAsFixed(0)} rpm  ${_state.stateName}',
                  style: const TextStyle(fontSize: 12, color: Colors.white70)),
            ],
          ),
          SliderTheme(
            data: SliderThemeData(
              trackHeight: 2,
              thumbShape: const RoundSliderThumbShape(enabledThumbRadius: 7),
              overlayShape: const RoundSliderOverlayShape(overlayRadius: 14),
            ),
            child: Slider(
              min: 0,
              max: 1500,
              divisions: 150,
              value: _sliderRpm.clamp(0, 1500).toDouble(),
              onChanged: (v) {
                _draggingSpeed = true;
                setState(() => _sliderRpm = v);
              },
              onChangeEnd: (v) {
                _draggingSpeed = false;
                _setRpm(v);
              },
            ),
          ),

          // ---- pause + angle scrub ---------------------------------------
          Row(
            children: [
              _iconButton(
                s.paused ? Icons.play_arrow : Icons.pause,
                s.paused ? 'Play' : 'Pause',
                () => _setPaused(!s.paused),
              ),
              const SizedBox(width: 6),
              const Text('Angle', style: TextStyle(fontSize: 12)),
              Expanded(
                child: SliderTheme(
                  data: SliderThemeData(
                    trackHeight: 2,
                    thumbShape: const RoundSliderThumbShape(enabledThumbRadius: 6),
                    overlayShape: const RoundSliderOverlayShape(overlayRadius: 12),
                  ),
                  child: Slider(
                    min: 0,
                    max: 360,
                    value: _sliderAngle.clamp(0, 360).toDouble(),
                    onChanged: (v) {
                      _draggingAngle = true;
                      setState(() => _sliderAngle = v);
                    },
                    onChangeEnd: (v) {
                      _draggingAngle = false;
                      _setAngle(v);
                    },
                  ),
                ),
              ),
            ],
          ),
          if (!compact) ...[
            const SizedBox(height: 2),
            const Text('Drag to scrub the crank angle (auto-pauses for inspection)',
                style: TextStyle(fontSize: 10, color: Colors.white54)),
          ],
        ],
      ),
    );
  }

  Widget _partChip(int part, String label, bool on, {VoidCallback? onTap}) {
    return InkWell(
      borderRadius: BorderRadius.circular(20),
      onTap: onTap ?? () => _setVisible(part, !on),
      child: Container(
        padding: const EdgeInsets.symmetric(horizontal: 10, vertical: 5),
        decoration: BoxDecoration(
          color: on ? const Color(0xFF2E7D32) : Colors.white12,
          borderRadius: BorderRadius.circular(20),
          border: Border.all(color: on ? const Color(0xFF66BB6A) : Colors.white24),
        ),
        child: Text(
          label,
          style: TextStyle(fontSize: 12, color: on ? Colors.white : Colors.white60),
        ),
      ),
    );
  }

  Widget _iconButton(IconData icon, String tooltip, VoidCallback onTap) {
    return Tooltip(
      message: tooltip,
      child: InkWell(
        borderRadius: BorderRadius.circular(20),
        onTap: onTap,
        child: Container(
          width: 34,
          height: 34,
          decoration: BoxDecoration(
            color: Colors.white12,
            borderRadius: BorderRadius.circular(20),
            border: Border.all(color: Colors.white24),
          ),
          child: Icon(icon, size: 18),
        ),
      ),
    );
  }
}
