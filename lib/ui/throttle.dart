import 'dart:async';
import 'dart:ui' show ViewFocusEvent, ViewFocusState;

import 'package:flutter/gestures.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import 'instruments.dart';

/// A momentary grip. The white slide tracks the finger synchronously; only
/// native samples can move the measured travel gauge, including on release.
class Throttle extends StatefulWidget {
  const Throttle({
    super.key,
    required this.channel,
    required this.epoch,
    required this.opening,
    required this.enabled,
    this.height = 72,
  });

  final MethodChannel channel;
  final int epoch;
  final double opening, height;
  final bool enabled;

  @override
  State<Throttle> createState() => _ThrottleState();
}

class _ThrottleState extends State<Throttle> with WidgetsBindingObserver {
  int? _pointer;
  Timer? _refresh, _blip;
  double _travel = 0;
  bool _sending = false;
  int _gesture = 0;

  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addObserver(this);
  }

  @override
  void didUpdateWidget(Throttle oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (!widget.enabled || widget.epoch != oldWidget.epoch || widget.height != oldWidget.height) {
      _release(epoch: oldWidget.epoch, rebuild: false);
    }
  }

  @override
  void didChangeMetrics() => _release();

  @override
  void didChangeViewFocus(ViewFocusEvent event) {
    if (event.state == ViewFocusState.unfocused) _release();
  }

  @override
  void didChangeAppLifecycleState(AppLifecycleState state) {
    if (state != AppLifecycleState.resumed) _release();
  }

  @override
  void dispose() {
    WidgetsBinding.instance.removeObserver(this);
    _release(rebuild: false);
    super.dispose();
  }

  // Acknowledgements are not snapshots. Use channel FIFO without waiting on
  // telemetry or letting an old response drive the next gesture.
  Future<void> _send(double value, int epoch) async {
    final gesture = _gesture;
    _sending = true;
    try {
      await widget.channel.invokeMethod<void>('setThrottle', {
        'demand': value,
        'epoch': epoch,
      });
    } on PlatformException {
      if (mounted && gesture == _gesture) _release();
    } on MissingPluginException {
      if (mounted && gesture == _gesture) _release();
    } finally {
      if (gesture == _gesture) _sending = false;
    }
  }

  void _hold(int pointer, double value) {
    if (_pointer != null || !widget.enabled) return;
    _pointer = pointer;
    ++_gesture;
    setState(() => _travel = value);
    _send(value, widget.epoch);
    double last = value;
    int sent = 0;
    _refresh = Timer.periodic(const Duration(milliseconds: 20), (timer) {
      if (_sending || (_travel == last && timer.tick - sent < 5)) return;
      sent = timer.tick;
      last = _travel;
      _send(last, widget.epoch);
    });
  }

  void _release({int? epoch, bool rebuild = true}) {
    if (_pointer == null) return;
    _pointer = null;
    ++_gesture;
    _refresh?.cancel();
    _blip?.cancel();
    _travel = 0;
    _send(0, epoch ?? widget.epoch);
    if (rebuild) setState(() {});
  }

  @override
  Widget build(BuildContext context) {
    final active = _pointer != null;
    final percent = '${(100 * widget.opening).round()}%';
    final hint = active
        ? 'Pull ${(100 * _travel).round()}%'
        : widget.enabled ? 'Hold & slide' : 'Run to enable';
    return Semantics(
      button: true,
      enabled: widget.enabled,
      label: 'Throttle',
      value: '$percent measured travel',
      hint: widget.enabled ? 'Activate for a short throttle blip' : hint,
      onTap: !widget.enabled ? null : () {
        if (active) return;
        _hold(-1, .6);
        _blip = Timer(const Duration(milliseconds: 350), () => _release());
      },
      excludeSemantics: true,
      child: LayoutBuilder(builder: (context, constraints) {
        // The end stops are inset so both 0 and 100% are reachable with a
        // thumb. A drag outside the grip stays captured and clamps to a stop.
        // Snap to half-percent steps so a centered hold is exactly 0.5 on the
        // wire, not a floating-point neighbour of it.
        double travel(PointerEvent event) {
          final raw =
              ((event.localPosition.dx - 20) / (constraints.maxWidth - 40)).clamp(0.0, 1.0);
          return (raw * 200).round() / 200;
        }
        return Listener(
          key: const Key('throttle-strip'),
          behavior: HitTestBehavior.opaque,
          onPointerDown: (e) => _hold(e.pointer, travel(e)),
          onPointerMove: (e) {
            if (e.pointer == _pointer) setState(() => _travel = travel(e));
          },
          onPointerCancel: (e) { if (e.pointer == _pointer) _release(); },
          onPointerUp: (e) { if (e.pointer == _pointer) _release(); },
          child: RawGestureDetector(
            gestures: {
              if (widget.enabled)
                EagerGestureRecognizer: GestureRecognizerFactoryWithHandlers<EagerGestureRecognizer>(
                  EagerGestureRecognizer.new, (_) {},
                ),
            },
            child: Container(
              height: widget.height,
              padding: const EdgeInsets.symmetric(horizontal: 12, vertical: 6),
              decoration: BoxDecoration(
                color: active ? InkTone.key : InkTone.panel,
                border: const Border(bottom: BorderSide(color: InkTone.edge)),
              ),
              child: Column(
                mainAxisAlignment: MainAxisAlignment.center,
                children: [
                  Expanded(
                    child: Row(
                      spacing: 6,
                      children: [
                        const Flexible(
                          flex: 4,
                          child: FittedBox(
                            fit: BoxFit.scaleDown,
                            child: Text('Throttle', style: TextStyle(fontSize: 15, fontWeight: FontWeight.w700)),
                          ),
                        ),
                        Expanded(
                          flex: 6,
                          child: FittedBox(
                            fit: BoxFit.scaleDown,
                            child: Text(hint, style: TextStyle(color: active ? InkTone.ink : InkTone.muted)),
                          ),
                        ),
                        Flexible(
                          flex: 5,
                          child: FittedBox(
                            fit: BoxFit.scaleDown,
                            child: Row(
                              children: [
                                const Text('Travel  ', style: TextStyle(color: InkTone.muted, fontSize: 12)),
                                Text(percent, style: const TextStyle(fontWeight: FontWeight.bold, fontFeatures: digits)),
                              ],
                            ),
                          ),
                        ),
                      ],
                    ),
                  ),
                  CustomPaint(
                    size: Size(double.infinity, widget.height * .42),
                    painter: _Grip(widget.opening, _travel, widget.enabled),
                  ),
                ],
              ),
            ),
          ),
        );
      }),
    );
  }
}

class _Grip extends CustomPainter {
  const _Grip(this.opening, this.pull, this.enabled);
  final double opening, pull;
  final bool enabled;

  @override
  void paint(Canvas canvas, Size size) {
    final paint = Paint();
    final y = size.height / 2;
    double x(double fraction) => 7 + (size.width - 14) * fraction;
    void rail(double end, Color color) {
      canvas.drawRect(Rect.fromLTRB(x(0), y + 1, x(end), y + 4), paint..color = color);
    }
    rail(1, InkTone.edge);
    rail(opening, InkTone.accent);
    for (int i = 0; i <= 40; i++) {
      final pos = x(i / 40);
      canvas.drawLine(Offset(pos, y - 1), Offset(pos, y - (i % 10 == 0 ? 9 : 5)),
          paint..color = InkTone.muted);
    }
    final thumb = Rect.fromCenter(center: Offset(x(pull), y), width: 6, height: 20);
    canvas.drawRect(thumb.inflate(1), paint..color = InkTone.bed);
    canvas.drawRect(thumb, paint..color = enabled ? InkTone.ink : InkTone.muted);
  }

  @override
  bool shouldRepaint(_Grip old) =>
      old.opening != opening || old.pull != pull || old.enabled != enabled;
}
