import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

const _kControlsChannel = MethodChannel('engine/controls');

/// Visible camera buttons: zoom in / out, reset view.
/// Also documents the touch gestures so the viewport reads as interactive.
class CameraControls extends StatelessWidget {
  const CameraControls({super.key});

  static Future<void> _send(String method, [Map<String, Object?>? args]) async {
    try {
      await _kControlsChannel.invokeMethod(method, args ?? const {});
    } on MissingPluginException {
      // Not on Android / channel not ready.
    } catch (_) {}
  }

  @override
  Widget build(BuildContext context) {
    return Column(
      mainAxisSize: MainAxisSize.min,
      children: [
        _roundButton(Icons.add, 'Zoom in', () => _send('zoom', {'delta': 0.55})),
        const SizedBox(height: 10),
        _roundButton(Icons.remove, 'Zoom out', () => _send('zoom', {'delta': -0.55})),
        const SizedBox(height: 10),
        _roundButton(Icons.center_focus_strong, 'Reset view', () => _send('resetCamera')),
      ],
    );
  }

  Widget _roundButton(IconData icon, String tooltip, VoidCallback onTap) {
    return Tooltip(
      message: tooltip,
      child: InkWell(
        borderRadius: BorderRadius.circular(24),
        onTap: onTap,
        child: Container(
          width: 44,
          height: 44,
          decoration: BoxDecoration(
            color: Colors.black.withOpacity(0.55),
            borderRadius: BorderRadius.circular(24),
            border: Border.all(color: Colors.white24),
          ),
          child: Icon(icon, size: 20, color: Colors.white),
        ),
      ),
    );
  }
}
