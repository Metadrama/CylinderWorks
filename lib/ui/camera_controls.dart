import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import 'interaction_mode.dart';

const _kControlsChannel = MethodChannel('engine/controls');

/// Visible camera buttons: zoom in / out, reset view, and the assembly-move
/// toggle. Also documents the touch gestures so the viewport reads as interactive.
class CameraControls extends StatelessWidget {
  const CameraControls({super.key, this.compact = false});

  /// Phone layout: slightly smaller targets so the column fits above the dock.
  final bool compact;

  static Future<void> _send(String method, [Map<String, Object?>? args]) async {
    try {
      await _kControlsChannel.invokeMethod(method, args ?? const {});
    } on MissingPluginException {
      // Not on Android / channel not ready.
    } catch (_) {}
  }

  @override
  Widget build(BuildContext context) {
    final gap = compact ? 8.0 : 10.0;
    return Column(
      mainAxisSize: MainAxisSize.min,
      children: [
        _roundButton(Icons.add, 'Zoom in', () => _send('zoom', {'delta': 0.55})),
        SizedBox(height: gap),
        _roundButton(Icons.remove, 'Zoom out', () => _send('zoom', {'delta': -0.55})),
        SizedBox(height: gap),
        _roundButton(Icons.center_focus_strong, 'Reset view', () => _send('resetCamera')),
        SizedBox(height: gap),
        ValueListenableBuilder<bool>(
          valueListenable: assemblyMoveMode,
          builder: (context, moving, _) => _roundButton(
            Icons.open_with,
            moving ? 'Move mode on' : 'Move assembly',
            () {
              final next = !moving;
              assemblyMoveMode.value = next;
              _send('setMoveMode', {'on': next});
            },
            active: moving,
          ),
        ),
      ],
    );
  }

  Widget _roundButton(IconData icon, String tooltip, VoidCallback onTap, {bool active = false}) {
    final size = compact ? 40.0 : 44.0;
    return Tooltip(
      message: tooltip,
      child: InkWell(
        borderRadius: BorderRadius.circular(size / 2),
        onTap: onTap,
        child: Container(
          width: size,
          height: size,
          decoration: BoxDecoration(
            color: active ? const Color(0xFF2E7D32) : Colors.black.withOpacity(0.55),
            borderRadius: BorderRadius.circular(size / 2),
            border: Border.all(color: active ? const Color(0xFF66BB6A) : Colors.white24),
          ),
          child: Icon(icon, size: compact ? 18 : 20, color: Colors.white),
        ),
      ),
    );
  }
}
