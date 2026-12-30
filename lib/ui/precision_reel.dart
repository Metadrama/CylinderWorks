import 'package:flutter/gestures.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import 'instruments.dart';

/// Each row is a pair of instruments, not a GridView with a fixed aspect ratio:
/// extra horizontal space adds context, not taller controls.
class InstrumentGrid extends StatelessWidget {
  const InstrumentGrid({super.key, required this.children});
  final List<Widget> children;

  @override
  Widget build(BuildContext context) => Column(
    children: [
      for (var i = 0; i < children.length; i += 2)
        Row(spacing: 8, children: [
          Expanded(child: children[i]),
          Expanded(child: children[i + 1]),
        ]),
    ],
  );
}

class InstrumentField extends StatelessWidget {
  const InstrumentField({super.key, required this.label, required this.child,
    this.changed = false, this.focused = false, this.readOnly = false});
  final String label;
  final Widget child;
  final bool changed, focused, readOnly;

  @override
  Widget build(BuildContext context) {
    final scaler = MediaQuery.textScalerOf(context);
    return Padding(
      padding: const EdgeInsets.symmetric(vertical: 2),
      child: Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
        FittedBox(fit: BoxFit.scaleDown, alignment: Alignment.centerLeft,
          child: Text('${changed ? '• ' : ''}$label', style: TextStyle(
            color: changed ? InkTone.warning : InkTone.muted, fontSize: 11, height: 1.35))),
        Container(
          height: scaler.scale(13) + 11,
          alignment: Alignment.center,
          decoration: BoxDecoration(
            color: readOnly ? InkTone.bed : InkTone.key,
            border: Border.all(color: focused ? InkTone.ink : changed ? InkTone.warning : InkTone.edge),
          ),
          child: child,
        ),
      ]),
    );
  }
}

/// All movement is in integer ticks. Do not quantize the underlying applied
/// snapshot (in particular the exact stock compression ratio) just to show it.
class PrecisionReel extends StatefulWidget {
  const PrecisionReel({super.key, required this.label, required this.unit,
    required this.value, required this.applied, required this.min, required this.max,
    required this.onChanged, this.step = .01, this.decimals = 2, this.description,
    this.onFocus});

  /// Called when the control is engaged, never from an individual reel tick.
  final VoidCallback? onFocus;

  final String label, unit;
  final String? description;
  final double value, applied, min, max, step;
  final int decimals;
  final ValueChanged<double> onChanged;

  @override
  State<PrecisionReel> createState() => _PrecisionReelState();
}

class _PrecisionReelState extends State<PrecisionReel> {
  final _focus = FocusNode();
  double? _position;
  bool _highlight = false;
  int get _first => (widget.min / widget.step - 1e-8).ceil();
  int get _last => (widget.max / widget.step + 1e-8).floor();
  int get _tick => (widget.value / widget.step).round().clamp(_first, _last);
  double _value(int tick) => double.parse((tick * widget.step).toStringAsFixed(widget.decimals));

  void _engage() {
    if (_focus.hasFocus) {
      widget.onFocus?.call();
    } else {
      _focus.requestFocus();
    }
  }
  String _text(int tick) => _value(tick).toStringAsFixed(widget.decimals);
  String _reading(int tick) => '${_text(tick)} ${widget.unit}';

  @override
  void dispose() {
    _focus.dispose();
    super.dispose();
  }

  void _move(int tick) {
    final target = tick.clamp(_first, _last);
    if (target == _tick) return;
    final applied = widget.applied;
    widget.onChanged((applied / widget.step).round() == target && applied >= widget.min
        && applied <= widget.max ? applied : _value(target));
  }

  Future<void> _enter() async {
    widget.onFocus?.call();
    final field = GlobalKey<FormFieldState<String>>();
    double? parse(String? text) => double.tryParse((text ?? '').trim().replaceAll(',', '.'));
    final value = await showDialog<double>(
      context: context,
      builder: (context) {
        void submit() {
          if (field.currentState!.validate()) Navigator.pop(context, parse(field.currentState!.value));
        }
        return AlertDialog(
          scrollable: true,
          insetPadding: const EdgeInsets.symmetric(horizontal: 16, vertical: 10),
          title: Text(widget.label),
          content: Column(mainAxisSize: MainAxisSize.min, crossAxisAlignment: CrossAxisAlignment.start, children: [
            Text('${_reading(_first)} – ${_reading(_last)} · Step ${widget.step}'),
            if (widget.description != null) Text(widget.description!),
            const SizedBox(height: 12),
            TextFormField(
              key: field, autofocus: true, selectAllOnFocus: true,
              initialValue: _text(_tick),
              keyboardType: TextInputType.numberWithOptions(decimal: widget.step < 1, signed: widget.min < 0),
              textInputAction: TextInputAction.done,
              decoration: InputDecoration(suffixText: widget.unit, border: const OutlineInputBorder(), errorMaxLines: 3),
              validator: (text) {
                final v = parse(text);
                if (v == null || !v.isFinite || v < widget.min || v > widget.max) return 'Enter a number in range.';
                if (_value((v / widget.step).round()) != v) return 'Use steps of ${widget.step}.';
                return null;
              },
              onFieldSubmitted: (_) => submit(),
            ),
          ]),
          actions: [
            TextButton(onPressed: () => Navigator.pop(context), child: const Text('Cancel')),
            FilledButton(onPressed: submit, child: const Text('Set')),
          ],
        );
      },
    );
    if (mounted && value != null && value != _value(_tick)) widget.onChanged(value);
  }

  void _wheel(PointerSignalEvent event) {
    if (event is! PointerScrollEvent) return;
    GestureBinding.instance.pointerSignalResolver.register(event, (_) {
      if (widget.onFocus != null && !_focus.hasFocus) _focus.requestFocus();
      final delta = event.scrollDelta;
      _move(_tick + (delta.dx.abs() > delta.dy.abs() ? delta.dx : delta.dy).sign.toInt());
    });
  }

  @override
  Widget build(BuildContext context) {
    final current = _tick;
    final position = _position ?? current.toDouble();
    final changed = widget.value != widget.applied;
    final label = widget.label;
    return Semantics(
      slider: true, excludeSemantics: true,
      label: label, value: _reading(current),
      hint: 'Activate to type. Swipe to adjust by ${widget.step}.',
      onTap: _enter,
      increasedValue: current < _last ? _reading(current + 1) : null,
      decreasedValue: current > _first ? _reading(current - 1) : null,
      onIncrease: current < _last ? () => _move(current + 1) : null,
      onDecrease: current > _first ? () => _move(current - 1) : null,
      child: CallbackShortcuts(
        bindings: {
          for (final shift in [false, true])
            for (final (key, sign) in [(LogicalKeyboardKey.arrowLeft, -1), (LogicalKeyboardKey.arrowRight, 1),
              (LogicalKeyboardKey.arrowDown, -1), (LogicalKeyboardKey.arrowUp, 1)])
              SingleActivator(key, shift: shift): () => _move(current + sign * (shift ? 10 : 1)),
          const SingleActivator(LogicalKeyboardKey.enter): _enter,
          const SingleActivator(LogicalKeyboardKey.space): _enter,
        },
        child: FocusableActionDetector(
          focusNode: _focus, mouseCursor: SystemMouseCursors.resizeLeftRight,
          onFocusChange: (focused) { if (focused) widget.onFocus?.call(); },
          onShowFocusHighlight: (value) => setState(() => _highlight = value),
          child: Listener(
            onPointerSignal: _wheel,
            child: GestureDetector(
              behavior: HitTestBehavior.opaque,
              dragStartBehavior: DragStartBehavior.down,
              onHorizontalDragStart: (_) {
                _engage();
                setState(() => _position = current.toDouble());
              },
              onHorizontalDragUpdate: (event) {
                // Move the reel under the finger; beyond one slot accelerate
                // large movements, but never add momentum after release.
                final dx = event.delta.dx;
                final gain = (dx.abs() / 36).clamp(1.0, 12.0);
                setState(() => _position = ((_position ?? position) - dx * gain / 36)
                    .clamp(_first.toDouble(), _last.toDouble()));
                _move(_position!.round());
              },
              onHorizontalDragEnd: (_) => setState(() => _position = null),
              onHorizontalDragCancel: () => setState(() => _position = null),
              onTap: _enter,
              child: InstrumentField(
                label: '$label   ${widget.unit}', changed: changed, focused: _highlight || _position != null,
                child: LayoutBuilder(builder: (context, constraints) {
                  final width = constraints.maxWidth;
                  final count = width >= 300 ? 7 : width >= 218 ? 5 : 3;
                  final slot = width / count;
                  final radius = count ~/ 2;
                  return Stack(fit: StackFit.expand, children: [
                    for (int offset = -radius; offset <= radius; offset++)
                      if (current + offset >= _first && current + offset <= _last)
                        Positioned(left: width / 2 + (current + offset - position - .5) * slot,
                          top: 0, bottom: 0, width: slot,
                          child: Padding(padding: const EdgeInsets.symmetric(horizontal: 2), child: FittedBox(
                            fit: BoxFit.scaleDown,
                            child: Text(_text(current + offset), style: instrumentStyle.copyWith(
                              fontSize: offset == 0 ? 13 : 10,
                              fontWeight: offset == 0 ? FontWeight.w600 : FontWeight.normal,
                              color: offset == 0 ? InkTone.ink : const Color(0xff939599))),
                          ))),
                    for (final sign in [-1, 1])
                      Align(alignment: sign < 0 ? Alignment.centerLeft : Alignment.centerRight,
                        child: Tooltip(message: '${sign < 0 ? 'Decrease' : 'Increase'} $label',
                          child: GestureDetector(behavior: HitTestBehavior.opaque,
                            onTap: () { _engage(); _move(current + sign); },
                            child: SizedBox(width: (width - slot) / 2, height: double.infinity)))),
                  ]);
                }),
              ),
            ),
          ),
        ),
      ),
    );
  }
}
