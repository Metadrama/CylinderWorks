import 'dart:async';
import 'dart:convert';
import 'dart:ui' show ViewFocusEvent, ViewFocusState;

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import 'instruments.dart';

const _pad = MethodChannel('engine/gamepad');
const _engine = MethodChannel('engine/controls');

enum _Action {
  throttle('Throttle', 'R2', 'W'),
  brake('Brake', 'L2', 'S'),
  startStop('Start / stop', 'A', 'E'),
  pause('Pause / resume', 'START', 'P'),
  camera('Next camera', 'Y', 'C'),
  audio('Sound', 'X', 'M'),
  zoomIn('Zoom in', 'R1', 'I'),
  zoomOut('Zoom out', 'L1', 'O'),
  reset('Reset view', 'B', 'R');

  const _Action(this.label, this.button, this.key);
  final String label, button, key;
  bool get pedal => this == throttle || this == brake;
}

typedef _Slot = (_Action, bool); // action, keyboard rather than controller
typedef _Bindings = Map<_Slot, String>;

_Bindings _defaults() => {
  for (final a in _Action.values) ...{(a, false): a.button, (a, true): a.key},
};

String _encode(_Bindings bindings) => jsonEncode({
  for (final a in _Action.values)
    a.name: [bindings[(a, false)], bindings[(a, true)]],
});

_Bindings _decode(String? raw) {
  if (raw == null) return _defaults();
  try {
    final data = jsonDecode(raw);
    if (data is! Map) return _defaults();
    final result = _defaults();
    for (final slot in result.keys) {
      final pair = data[slot.$1.name];
      if (pair is! List || pair.length != 2) return _defaults();
      final value = pair[slot.$2 ? 1 : 0];
      if (value is! String ||
          value.isNotEmpty &&
              !(slot.$2 ? RegExp(r'^[A-Z0-9]$') : RegExp(r'^[A-Z0-9_]{1,12}$'))
                  .hasMatch(value)) {
        return _defaults();
      }
      result[slot] = value;
    }
    for (final keyboard in [true, false]) {
      final assigned = result.entries
          .where((e) => e.key.$2 == keyboard && e.value.isNotEmpty)
          .map((e) => e.value);
      if (assigned.toSet().length != assigned.length) return _defaults();
    }
    return result;
  } on FormatException {
    return _defaults();
  }
}

/// Wrap the controls panel once. Camera and transport callbacks share the same
/// command queue as the touch UI; continuous pedals use the native lease path.
class GamepadControls extends StatefulWidget {
  const GamepadControls({
    super.key,
    required this.connected,
    required this.epoch,
    required this.paused,
    required this.pulling,
    this.running = true,
    required this.onStartStop,
    required this.onPause,
    required this.onCamera,
    required this.onAudio,
    required this.child,
  });

  final bool connected, paused, pulling, running;
  final int epoch;
  final VoidCallback onStartStop, onPause, onCamera, onAudio;
  final Widget child;

  @override
  State<GamepadControls> createState() => GamepadControlsState();
}

class GamepadControlsState extends State<GamepadControls>
    with WidgetsBindingObserver {
  _Bindings _bindings = _defaults();
  int _generation = 0;
  bool _ready = false, _focused = true, _resumed = true, _current = true;
  final _pointers = <int>{};
  final _down = <_Slot, double>{};
  final _buttons = <String>{};
  final _keys = <String>{};
  final _dialog = GlobalKey<_BindingsDialogState>();
  bool _editing = false;
  Timer? _refresh, _silence, _limit;
  int _leaseEpoch = -1;
  final _sent = <_Action, double>{};

  bool get _active =>
      _ready &&
      _current &&
      _focused &&
      _resumed &&
      !_editing &&
      widget.connected;
  bool get _manual =>
      _active &&
      _pointers.isEmpty &&
      !widget.pulling &&
      !widget.paused &&
      widget.running &&
      widget.epoch >= 0;

  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addObserver(this);
    FocusManager.instance.addEarlyKeyEventHandler(_key);
    _pad.setMethodCallHandler(_receive);
    _open();
  }

  Future<void> _open() async {
    try {
      final data = await _pad.invokeMapMethod<String, Object?>('open');
      if (!mounted) return;
      if (data?['generation'] case final int id when id >= _generation) {
        _generation = id;
      }
      if (!_editing) _bindings = _decode(data?['bindings'] as String?);
    } on Exception {
      // No Android bridge on desktop. Keyboard bindings still work in-session.
    } finally {
      _ready = true;
    }
  }

  @override
  void didChangeDependencies() {
    super.didChangeDependencies();
    _current = ModalRoute.isCurrentOf(context) ?? true;
    if (!_current) _release();
  }

  @override
  void didUpdateWidget(GamepadControls oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (!_manual || widget.epoch != oldWidget.epoch) _release();
  }

  @override
  void didChangeAppLifecycleState(AppLifecycleState state) {
    _resumed = state == AppLifecycleState.resumed;
    if (!_resumed) _release();
  }

  @override
  void didChangeViewFocus(ViewFocusEvent event) {
    _focused = event.state == ViewFocusState.focused;
    if (!_focused) _release();
  }

  @override
  void dispose() {
    _pad.setMethodCallHandler(null);
    FocusManager.instance.removeEarlyKeyEventHandler(_key);
    WidgetsBinding.instance.removeObserver(this);
    _silence?.cancel();
    _release();
    super.dispose();
  }

  Future<void> _receive(MethodCall call) async {
    if (!mounted) return;
    final data = call.arguments;
    if (call.method == 'cancel' && data is int && data >= _generation) {
      _generation = data;
      _release();
      _buttons.clear();
      _keys.clear();
      _silence?.cancel();
      return;
    }
    if (call.method != 'input' ||
        data is! Map ||
        data['generation'] != _generation) {
      return;
    }
    final sent = data['sent'];
    final buttons = data['buttons'];
    final age = sent is int ? DateTime.now().millisecondsSinceEpoch - sent : -1;
    if (buttons is! Map || age < 0 || age > 300) {
      // Remember stale downs only to inhibit a subsequent heartbeat until up.
      if (buttons is Map) _buttons.addAll(buttons.keys.whereType<String>());
      _release();
      return;
    }
    _silence?.cancel();
    if (buttons.isNotEmpty) {
      _silence = Timer(const Duration(milliseconds: 320), _release);
    }
    for (final name in _buttons.toList()) {
      if (!buttons.containsKey(name)) {
        _buttons.remove(name);
        _input(name, false, 0, false);
      }
    }
    for (final entry in buttons.entries) {
      final name = entry.key, value = entry.value;
      if (name is! String ||
          value is! num ||
          !value.isFinite ||
          value <= 0 ||
          value > 1) {
        _release();
        return;
      }
      _input(name, false, value.toDouble(), _buttons.add(name));
    }
  }

  KeyEventResult _key(KeyEvent event) {
    final id = event.logicalKey.keyId;
    // Leave navigation, text entry, system shortcuts and chart arrows alone.
    if (!(id >= 0x61 && id <= 0x7a || id >= 0x30 && id <= 0x39)) {
      return KeyEventResult.ignored;
    }
    final name = String.fromCharCode(id).toUpperCase();
    if (event is KeyUpEvent) {
      if (!_keys.remove(name)) return KeyEventResult.ignored;
      _input(name, true, 0, false);
      return KeyEventResult.handled;
    }
    if (_keys.contains(name)) return KeyEventResult.handled;
    final keyboard = HardwareKeyboard.instance;
    final focus = FocusManager.instance.primaryFocus?.context;
    if (event is! KeyDownEvent ||
        event.synthesized ||
        keyboard.isControlPressed ||
        keyboard.isAltPressed ||
        keyboard.isMetaPressed ||
        keyboard.isShiftPressed ||
        focus?.findAncestorWidgetOfExactType<EditableText>() != null ||
        (!_editing && !_active)) {
      return KeyEventResult.ignored;
    }
    if (!_input(name, true, 1, true)) return KeyEventResult.ignored;
    _keys.add(name);
    return KeyEventResult.handled;
  }

  bool _input(String name, bool keyboard, double value, bool fresh) {
    if (_editing) {
      return fresh && (_dialog.currentState?.capture(name, keyboard) ?? false);
    }
    final action = _Action.values
        .where((a) => _bindings[(a, keyboard)] == name)
        .firstOrNull;
    if (action == null || !_active) return false;
    if (action.pedal) {
      final slot = (action, keyboard);
      // A hold dropped by a pull, touch, timeout, dialog or epoch transition
      // cannot re-arm from an axis update or auto-repeat. Require a new edge.
      if (!_manual || (!fresh && !_down.containsKey(slot))) return false;
      if (value == 0) {
        _down.remove(slot);
      } else {
        _down[slot] = value;
      }
      _sync();
    } else if (fresh) {
      if (widget.pulling &&
          (action == _Action.startStop || action == _Action.pause)) {
        return false;
      }
      switch (action) {
        case _Action.startStop:
          _release();
          widget.onStartStop();
        case _Action.pause:
          _release();
          widget.onPause();
        case _Action.camera:
          widget.onCamera();
        case _Action.audio:
          widget.onAudio();
        case _Action.zoomIn:
          _send('zoom', {'delta': .55});
        case _Action.zoomOut:
          _send('zoom', {'delta': -.55});
        case _Action.reset:
          _send('resetCamera', {});
        default:
          break;
      }
    }
    return true;
  }

  void _sync({bool renew = false}) {
    if (_down.isEmpty || !_manual) {
      _release();
      return;
    }
    if (_refresh == null) {
      _leaseEpoch = widget.epoch;
      _refresh = Timer.periodic(
        const Duration(milliseconds: 100),
        (_) => _sync(renew: true),
      );
      // Bound a missing key-up even if the OS still lists the device.
      _limit = Timer(const Duration(seconds: 30), _release);
    }
    for (final action in [_Action.throttle, _Action.brake]) {
      final v = _down[(action, true)] ?? _down[(action, false)] ?? 0.0;
      if (v != (_sent[action] ?? 0) || renew && v > 0) _write(action, v);
    }
  }

  void _release() {
    _refresh?.cancel();
    _limit?.cancel();
    _refresh = null;
    _down.clear();
    for (final action in _sent.keys.toList()) {
      _write(action, 0);
    }
  }

  void _write(_Action action, double value) {
    if (value > 0) {
      _sent[action] = value;
    } else {
      _sent.remove(action);
    }
    final throttle = action == _Action.throttle;
    _send(throttle ? 'setThrottle' : 'setBrake', {
      if (throttle) 'demand': value else 'nm': value * 16,
      'epoch': _leaseEpoch,
      'generation': _generation,
      'sent': DateTime.now().millisecondsSinceEpoch,
    });
  }

  Future<void> _send(String method, Map<String, Object> args) async {
    final gesture = _refresh;
    try {
      await _engine.invokeMethod<void>(method, args);
    } on Exception {
      if (gesture != null && gesture == _refresh) _release();
    }
  }

  Future<void> openSettings() async {
    if (_editing) return;
    _editing = true;
    _release();
    final result = await showDialog<_Bindings>(
      context: context,
      builder: (_) => _BindingsDialog(key: _dialog, initial: _bindings),
    );
    _editing = false;
    if (!mounted || result == null) return;
    _bindings = result;
    try {
      if (await _pad.invokeMethod<bool>('save', _encode(result)) == true) {
        return;
      }
    } on Exception {
      // Keep the in-memory mapping.
    }
    if (mounted) {
      ScaffoldMessenger.maybeOf(context)?.showSnackBar(
        const SnackBar(content: Text('Bindings saved for this session only.')),
      );
    }
  }

  @override
  Widget build(BuildContext context) => Listener(
    onPointerDown: (event) {
      _pointers.add(event.pointer);
      _release();
    },
    onPointerUp: (event) => _pointers.remove(event.pointer),
    onPointerCancel: (event) => _pointers.remove(event.pointer),
    child: widget.child,
  );
}

class GamepadSettingsButton extends StatelessWidget {
  const GamepadSettingsButton({super.key});

  @override
  Widget build(BuildContext context) => Tooltip(
    message: 'Controller & keyboard',
    child: Semantics(
      button: true,
      child: InkWell(
        borderRadius: BorderRadius.circular(10),
        onTap: context
            .findAncestorStateOfType<GamepadControlsState>()
            ?.openSettings,
        child: const SizedBox.square(
          dimension: 40,
          child: Icon(Icons.sports_esports_outlined, size: 22),
        ),
      ),
    ),
  );
}

class _BindingsDialog extends StatefulWidget {
  const _BindingsDialog({super.key, required this.initial});
  final _Bindings initial;
  @override
  State<_BindingsDialog> createState() => _BindingsDialogState();
}

class _BindingsDialogState extends State<_BindingsDialog> {
  late _Bindings _draft = {...widget.initial};
  _Slot? _listening;

  bool capture(String value, bool keyboard) {
    final slot = _listening;
    if (slot == null || slot.$2 != keyboard) return false;
    setState(() {
      // Swap conflicts rather than leaving one button controlling two actions.
      for (final other in _draft.keys) {
        if (other.$2 == keyboard && _draft[other] == value) {
          _draft[other] = _draft[slot]!;
        }
      }
      _draft[slot] = value;
      _listening = null;
    });
    return true;
  }

  Widget _cell(_Slot slot) {
    final label = _draft[slot]!;
    final selected = _listening == slot;
    return Padding(
      padding: const EdgeInsets.all(2),
      child: TextButton(
        key: Key('${slot.$1.name}-${slot.$2 ? 'key' : 'pad'}'),
        style: TextButton.styleFrom(
          backgroundColor: selected ? InkTone.selected : InkTone.key,
          foregroundColor: selected ? InkTone.accent : InkTone.ink,
          minimumSize: const Size(0, 38),
          padding: const EdgeInsets.symmetric(horizontal: 4),
          tapTargetSize: MaterialTapTargetSize.shrinkWrap,
          shape: keyShape,
        ),
        onPressed: () => setState(() => _listening = selected ? null : slot),
        child: FittedBox(
          fit: BoxFit.scaleDown,
          child: Text(
            selected
                ? 'Press…'
                : label.isEmpty
                ? '—'
                : label,
          ),
        ),
      ),
    );
  }

  @override
  Widget build(BuildContext context) => Dialog(
    backgroundColor: InkTone.panel,
    insetPadding: const EdgeInsets.symmetric(horizontal: 12, vertical: 12),
    child: ConstrainedBox(
      constraints: const BoxConstraints(maxWidth: 410),
      child: Padding(
        padding: const EdgeInsets.fromLTRB(14, 12, 14, 6),
        child: Column(
          mainAxisSize: MainAxisSize.min,
          children: [
            const FittedBox(
              fit: BoxFit.scaleDown,
              child: Text(
                'Controller & keyboard',
                style: TextStyle(fontWeight: FontWeight.bold, fontSize: 17),
              ),
            ),
            const SizedBox(height: 6),
            Text(
              _listening == null
                  ? 'Tap a binding, then press its replacement. Conflicts swap.'
                  : 'Press ${_listening!.$2 ? 'A–Z or 0–9' : 'a pad button or trigger'} for ${_listening!.$1.label}.',
              style: const TextStyle(color: InkTone.muted, fontSize: 12),
            ),
            const SizedBox(height: 8),
            const Row(
              children: [
                Expanded(flex: 5, child: Text('Action')),
                Expanded(flex: 3, child: Center(child: Text('Pad'))),
                Expanded(flex: 2, child: Center(child: Text('Key'))),
              ],
            ),
            Flexible(
              child: SingleChildScrollView(
                child: Column(
                  children: [
                    for (final action in _Action.values)
                      Row(
                        children: [
                          Expanded(
                            flex: 5,
                            child: Text(
                              action.label,
                              style: const TextStyle(fontSize: 13),
                            ),
                          ),
                          Expanded(flex: 3, child: _cell((action, false))),
                          Expanded(flex: 2, child: _cell((action, true))),
                        ],
                      ),
                    const Text(
                      'Hold pedals · Brake up to 16 N·m · Release and press again after 30 s.',
                      style: TextStyle(color: InkTone.muted, fontSize: 12),
                    ),
                  ],
                ),
              ),
            ),
            Row(
              spacing: 2,
              children: [
                Expanded(
                  flex: 4,
                  child: TextButton(
                    style: TextButton.styleFrom(padding: EdgeInsets.zero),
                    onPressed: () => setState(() {
                      if (_listening != null) {
                        _draft[_listening!] = '';
                        _listening = null;
                      } else {
                        _draft = _defaults();
                      }
                    }),
                    child: FittedBox(
                      fit: BoxFit.scaleDown,
                      child: Text(_listening != null ? 'Clear' : 'Defaults'),
                    ),
                  ),
                ),
                Expanded(
                  flex: 3,
                  child: TextButton(
                    style: TextButton.styleFrom(padding: EdgeInsets.zero),
                    onPressed: () => Navigator.pop(context),
                    child: const FittedBox(
                      fit: BoxFit.scaleDown,
                      child: Text('Cancel'),
                    ),
                  ),
                ),
                Expanded(
                  flex: 3,
                  child: FilledButton(
                    style: FilledButton.styleFrom(padding: EdgeInsets.zero),
                    onPressed: () => Navigator.pop(context, _draft),
                    child: const FittedBox(
                      fit: BoxFit.scaleDown,
                      child: Text('Save'),
                    ),
                  ),
                ),
              ],
            ),
          ],
        ),
      ),
    ),
  );
}
