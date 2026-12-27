import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import 'instruments.dart';
import 'interaction_mode.dart';

const _controls = MethodChannel('engine/controls');

/// Turn the entire tool strip sideways in a shallow viewport. No scrolling
/// or overlapping hit areas between the camera and the console.
class CameraControls extends StatelessWidget {
  const CameraControls({super.key, this.compact = false});

  final bool compact;

  static Future<void> _send(String method, [Map<String, Object?>? args]) async {
    try {
      await _controls.invokeMethod(method, args ?? const {});
    } on MissingPluginException {
      // Not on Android / channel not ready.
    } on PlatformException {
      // The renderer may be detaching.
    }
  }

  @override
  Widget build(BuildContext context) {
    return Material(
      color: const Color(0xd9191b1c),
      shape: const RoundedRectangleBorder(
        borderRadius: BorderRadius.all(Radius.circular(3)),
        side: BorderSide(color: Colors.white12),
      ),
      clipBehavior: Clip.antiAlias,
      child: Flex(
        direction: compact ? Axis.horizontal : Axis.vertical,
        mainAxisSize: MainAxisSize.min,
        children: [
          _tool(Icons.add, 'Zoom in', () => _send('zoom', {'delta': 0.55})),
          _tool(Icons.remove, 'Zoom out', () => _send('zoom', {'delta': -0.55})),
          _tool(Icons.center_focus_strong, 'Reset view', () => _send('resetCamera')),
          ValueListenableBuilder<bool>(
            valueListenable: assemblyMoveMode,
            builder: (context, moving, _) => _tool(
              Icons.open_with,
              moving ? 'Move mode on' : 'Move assembly',
              () {
                assemblyMoveMode.value = !moving;
                _send('setMoveMode', {'on': !moving});
              },
              active: moving,
            ),
          ),
        ],
      ),
    );
  }

  Widget _tool(IconData icon, String tooltip, VoidCallback onTap, {bool active = false}) {
    return SizedBox.square(
      dimension: 48,
      child: IconButton(
        tooltip: tooltip,
        onPressed: onTap,
        style: IconButton.styleFrom(
          shape: keyShape,
          backgroundColor: active ? InkTone.accent : null,
          foregroundColor: active ? InkTone.bed : InkTone.ink,
        ),
        icon: Icon(icon, size: 21),
      ),
    );
  }
}
