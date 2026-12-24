import 'dart:async';

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import '../native/engine_renderer_bindings.dart';

const _kDiagnosticsChannel = MethodChannel('engine/diagnostics');

class DiagnosticsSnapshot {
  DiagnosticsSnapshot({
    this.fps,
    this.frameTimeMs,
    this.surfaceWidth,
    this.surfaceHeight,
    this.renderWidth,
    this.renderHeight,
    this.renderScale,
    this.frameCount,
    this.gpuRenderer,
    this.gpuVendor,
    this.gpuVersion,
    this.cpuHardware,
    this.socModel,
    this.socManufacturer,
    this.deviceModel,
    this.deviceManufacturer,
    this.eglReady,
  });

  final double? fps;
  final double? frameTimeMs;
  final int? surfaceWidth;
  final int? surfaceHeight;

  /// The size the scene is actually rasterised at (adaptive resolution), plus
  /// the scale that produced it. Equals the surface size when scale is 1.0.
  final int? renderWidth;
  final int? renderHeight;
  final double? renderScale;
  final int? frameCount;
  final String? gpuRenderer;
  final String? gpuVendor;
  final String? gpuVersion;
  final String? cpuHardware;
  final String? socModel;
  final String? socManufacturer;
  final String? deviceModel;
  final String? deviceManufacturer;
  final bool? eglReady;

  String get renderingLabel {
    final String gpu = (gpuRenderer?.isNotEmpty ?? false) ? gpuRenderer! : 'Unknown GPU';
    final String? cpu = (socModel?.isNotEmpty ?? false)
        ? socModel
        : (cpuHardware?.isNotEmpty ?? false)
            ? cpuHardware
            : deviceModel;
    if (cpu == null || cpu.isEmpty) {
      return gpu;
    }
    return '$gpu · $cpu';
  }

  String get fpsLabel {
    if (fps == null || fps!.isNaN) {
      return '-- fps';
    }
    return '${fps!.toStringAsFixed(0)} fps';
  }

  String get frameTimeLabel {
    if (frameTimeMs == null || frameTimeMs!.isNaN) {
      return '-- ms';
    }
    return '${frameTimeMs!.toStringAsFixed(1)} ms';
  }

  String? get frameCountLabel => frameCount?.toString();

  DiagnosticsSnapshot merge(DiagnosticsSnapshot other) {
    return DiagnosticsSnapshot(
      fps: other.fps ?? fps,
      frameTimeMs: other.frameTimeMs ?? frameTimeMs,
      surfaceWidth: other.surfaceWidth ?? surfaceWidth,
      surfaceHeight: other.surfaceHeight ?? surfaceHeight,
      renderWidth: other.renderWidth ?? renderWidth,
      renderHeight: other.renderHeight ?? renderHeight,
      renderScale: other.renderScale ?? renderScale,
      frameCount: other.frameCount ?? frameCount,
      gpuRenderer: other.gpuRenderer ?? gpuRenderer,
      gpuVendor: other.gpuVendor ?? gpuVendor,
      gpuVersion: other.gpuVersion ?? gpuVersion,
      cpuHardware: other.cpuHardware ?? cpuHardware,
      socModel: other.socModel ?? socModel,
      socManufacturer: other.socManufacturer ?? socManufacturer,
      deviceModel: other.deviceModel ?? deviceModel,
      deviceManufacturer: other.deviceManufacturer ?? deviceManufacturer,
      eglReady: other.eglReady ?? eglReady,
    );
  }

  static DiagnosticsSnapshot fromMap(Map<Object?, Object?>? map) {
    if (map == null) {
      return DiagnosticsSnapshot();
    }

    T? _cast<T>(Object? value) => value is T ? value : null;
    double? _asDouble(Object? value) => value is num ? value.toDouble() : null;
    int? _asInt(Object? value) => value is num ? value.toInt() : null;

    return DiagnosticsSnapshot(
      fps: _asDouble(map['fps']),
      frameTimeMs: _asDouble(map['frameTimeMs']),
      surfaceWidth: _asInt(map['surfaceWidth']),
      surfaceHeight: _asInt(map['surfaceHeight']),
      renderWidth: _asInt(map['renderWidth']),
      renderHeight: _asInt(map['renderHeight']),
      renderScale: _asDouble(map['renderScale']),
      frameCount: _asInt(map['frameCount']),
      gpuRenderer: _cast<String>(map['gpuRenderer']),
      gpuVendor: _cast<String>(map['gpuVendor']),
      gpuVersion: _cast<String>(map['gpuVersion']),
      cpuHardware: _cast<String>(map['cpuHardware']),
      socModel: _cast<String>(map['socModel']),
      socManufacturer: _cast<String>(map['socManufacturer']),
      deviceModel: _cast<String>(map['deviceModel']),
      deviceManufacturer: _cast<String>(map['deviceManufacturer']),
      eglReady: _cast<bool>(map['eglReady']),
    );
  }
}

/// A small, quiet perf readout.
///
/// Closed (the default) it is a single chip with just the frame rate, pinned in
/// the top-right corner — no card, no takeover of the viewport. Tapping it opens
/// the full breakdown (render resolution, pipeline, GPU, frame counter); tapping
/// again folds it back. It never opens by itself.
class MonitoringOverlay extends StatefulWidget {
  const MonitoringOverlay({super.key, required this.onClose, this.compact = false, this.expanded = false});

  final VoidCallback onClose;

  /// Phone layout: keep it compact and let the parent control width.
  final bool compact;

  /// Start in the expanded state (the parent remembers the choice).
  final bool expanded;

  @override
  State<MonitoringOverlay> createState() => _MonitoringOverlayState();
}

class _MonitoringOverlayState extends State<MonitoringOverlay> {
  DiagnosticsSnapshot _snapshot = DiagnosticsSnapshot();
  Timer? _timer;
  bool _hasChannel = true;
  late bool _expanded;

  @override
  void initState() {
    super.initState();
    _expanded = widget.expanded;
    _pollDiagnostics();
    _timer = Timer.periodic(const Duration(seconds: 1), (_) => _pollDiagnostics());
  }

  @override
  void dispose() {
    _timer?.cancel();
    super.dispose();
  }

  Future<void> _pollDiagnostics() async {
    try {
      final map = await _kDiagnosticsChannel.invokeMapMethod<Object?, Object?>('getSnapshot');
      if (!mounted) return;
      final incoming = DiagnosticsSnapshot.fromMap(map);
      setState(() {
        _snapshot = _snapshot.merge(incoming);
        _hasChannel = true;
      });
    } on MissingPluginException {
      if (!mounted) return;
      setState(() => _hasChannel = false);
    } catch (_) {
      // Leave previous snapshot untouched to avoid flickering.
    }
  }

  @override
  Widget build(BuildContext context) {
    final theme = Theme.of(context);
    final bool ffiEnabled = EngineRendererBindings.instance.isLoaded;
    final String? renderLabel = _snapshot.renderWidth != null &&
            _snapshot.renderHeight != null &&
            _snapshot.renderScale != null
        ? '${_snapshot.renderWidth}×${_snapshot.renderHeight} '
            '(${(_snapshot.renderScale! * 100).toStringAsFixed(0)}%)'
        : null;
    final String? surfaceLabel = _snapshot.surfaceWidth != null && _snapshot.surfaceHeight != null
        ? '${_snapshot.surfaceWidth}×${_snapshot.surfaceHeight}'
        : null;

    if (!_expanded) {
      return _Pill(
        label: _snapshot.fpsLabel,
        color: theme.colorScheme.surface.withOpacity(0.55),
        onTap: () => setState(() => _expanded = true),
      );
    }

    return Container(
      width: widget.compact ? null : 250,
      decoration: BoxDecoration(
        color: theme.colorScheme.surface.withOpacity(0.88),
        borderRadius: BorderRadius.circular(14),
        border: Border.all(color: Colors.white12),
      ),
      padding: EdgeInsets.symmetric(
          horizontal: widget.compact ? 12 : 14, vertical: widget.compact ? 8 : 10),
      child: Column(
        mainAxisSize: MainAxisSize.min,
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          Row(
            children: [
              Expanded(
                child: Wrap(
                  spacing: 8,
                  crossAxisAlignment: WrapCrossAlignment.center,
                  children: [
                    Text(_snapshot.fpsLabel,
                        style: const TextStyle(fontWeight: FontWeight.w600, fontSize: 13)),
                    Text(_snapshot.frameTimeLabel,
                        style: TextStyle(fontSize: 11, color: theme.colorScheme.onSurface.withValues(alpha: 0.6))),
                  ],
                ),
              ),
              IconButton(
                visualDensity: VisualDensity.compact,
                padding: EdgeInsets.zero,
                constraints: const BoxConstraints(),
                icon: const Icon(Icons.expand_less, size: 18),
                tooltip: 'Fold diagnostics',
                onPressed: () => setState(() => _expanded = false),
              ),
              const SizedBox(width: 4),
              IconButton(
                visualDensity: VisualDensity.compact,
                padding: EdgeInsets.zero,
                constraints: const BoxConstraints(),
                icon: const Icon(Icons.close, size: 16),
                tooltip: 'Hide diagnostics',
                onPressed: widget.onClose,
              ),
            ],
          ),
          const SizedBox(height: 6),
          _InfoLine(label: 'Render', value: renderLabel ?? '--'),
          if (surfaceLabel != null) _InfoLine(label: 'Viewport', value: surfaceLabel),
          _InfoLine(label: 'Pipeline', value: _hasChannel ? (_snapshot.eglReady == true ? 'EGL · active' : 'EGL · standby') : 'unavailable'),
          if (!widget.compact) ...[
            _InfoLine(label: 'Rendering', value: _snapshot.renderingLabel),
            _InfoLine(label: 'FFI', value: ffiEnabled ? 'enabled' : 'disabled'),
            if (_snapshot.frameCountLabel != null) _InfoLine(label: 'Frames', value: _snapshot.frameCountLabel!),
          ],
        ],
      ),
    );
  }
}

/// The collapsed readout: one line, one number, no chrome.
class _Pill extends StatelessWidget {
  const _Pill({required this.label, required this.color, required this.onTap});

  final String label;
  final Color color;
  final VoidCallback onTap;

  @override
  Widget build(BuildContext context) {
    return Material(
      color: Colors.transparent,
      child: InkWell(
        borderRadius: BorderRadius.circular(20),
        onTap: onTap,
        child: Container(
          padding: const EdgeInsets.symmetric(horizontal: 10, vertical: 6),
          decoration: BoxDecoration(
            color: color,
            borderRadius: BorderRadius.circular(20),
            border: Border.all(color: Colors.white12),
          ),
          child: Row(
            mainAxisSize: MainAxisSize.min,
            children: [
              const Icon(Icons.speed, size: 14, color: Colors.white70),
              const SizedBox(width: 5),
              Text(label,
                  style: const TextStyle(fontSize: 12, fontWeight: FontWeight.w600, color: Colors.white)),
            ],
          ),
        ),
      ),
    );
  }
}

class _InfoLine extends StatelessWidget {
  const _InfoLine({required this.label, required this.value});

  final String label;
  final String value;

  @override
  Widget build(BuildContext context) {
    final baseStyle = Theme.of(context).textTheme.bodySmall?.copyWith(fontSize: 11);
    return Padding(
      padding: const EdgeInsets.symmetric(vertical: 1.5),
      child: Row(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          SizedBox(
            width: 60,
            child: Text(label,
                style: baseStyle?.copyWith(
                    fontWeight: FontWeight.w600, color: Colors.white.withOpacity(0.65))),
          ),
          Expanded(
            child: Text(value, style: baseStyle, maxLines: 2, overflow: TextOverflow.ellipsis),
          ),
        ],
      ),
    );
  }
}
