import 'dart:math' as math;

import 'package:flutter/services.dart';
import 'package:flutter/widgets.dart';

import '../ui/instruments.dart';

const _blue = Color(0xff3987e5);
const _orange = Color(0xffd95926);
const _tick = TextStyle(fontSize: 11, color: InkTone.muted, fontFeatures: digits);
const _value = TextStyle(
  color: InkTone.ink,
  fontSize: 12,
  fontWeight: FontWeight.w600,
  fontFeatures: digits,
);

/// Two recordings on one clock. Keep lists stable while seeking and replace
/// them when samples change: the static plot is cached by identity and size.
class TracePlot extends StatefulWidget {
  const TracePlot({
    super.key,
    required this.a,
    required this.b,
    required this.labelA,
    required this.labelB,
    required this.unit,
    required this.decimals,
    required this.tickSeconds,
    required this.startSeconds,
    required this.cursor,
    required this.onSeek,
  }) : assert(tickSeconds > 0),
       assert(decimals >= 0 && decimals <= 20);

  final List<double> a, b;
  final String labelA, labelB, unit;
  final int decimals, cursor;
  final double tickSeconds, startSeconds;
  final ValueChanged<int> onSeek;

  @override
  State<TracePlot> createState() => _TracePlotState();
}

class _TracePlotState extends State<TracePlot> {
  final _focus = FocusNode();
  bool _hovering = false;
  _Plot? _plot;

  @override
  void dispose() {
    _focus.dispose();
    super.dispose();
  }

  @override
  void didUpdateWidget(TracePlot oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (!identical(widget.a, oldWidget.a) ||
        !identical(widget.b, oldWidget.b) ||
        widget.tickSeconds != oldWidget.tickSeconds ||
        widget.startSeconds != oldWidget.startSeconds ||
        widget.unit != oldWidget.unit ||
        widget.decimals != oldWidget.decimals) {
      _plot = null;
    }
  }

  @override
  Widget build(BuildContext context) {
    final last = math.max(widget.a.length, widget.b.length) - 1;
    if (last < 0) {
      return const ColoredBox(
        color: InkTone.panel,
        child: Center(child: Text('No samples', style: _tick)),
      );
    }
    final index = widget.cursor.clamp(0, last);
    return LayoutBuilder(
      builder: (context, constraints) {
        final size = constraints.biggest;
        if (_plot?.size != size) _plot = _Plot(size, widget, last);
        final plot = _plot!;
        final rect = plot.rect;
        void inspect(Offset point) {
          final fraction = ((point.dx - rect.left) / rect.width).clamp(0.0, 1.0);
          widget.onSeek((fraction * last).round());
        }

        void select(Offset point) {
          _focus.requestFocus();
          inspect(point);
        }

        String describe(int i) => '${plot.time(i)}, '
            '${widget.labelA}: ${plot.value(widget.a, i)}, '
            '${widget.labelB}: ${plot.value(widget.b, i)}';

        return Semantics(
          slider: true,
          label: 'Recording comparison',
          value: describe(index),
          increasedValue: index < last ? describe(index + 1) : null,
          decreasedValue: index > 0 ? describe(index - 1) : null,
          onIncrease: index < last ? () => widget.onSeek(index + 1) : null,
          onDecrease: index > 0 ? () => widget.onSeek(index - 1) : null,
          child: Focus(
            focusNode: _focus,
            onFocusChange: (_) => setState(() {}),
            onKeyEvent: (_, event) {
              if (event is KeyUpEvent) return KeyEventResult.ignored;
              final target = switch (event.logicalKey) {
                LogicalKeyboardKey.arrowLeft => index - 1,
                LogicalKeyboardKey.arrowRight => index + 1,
                LogicalKeyboardKey.home => 0,
                LogicalKeyboardKey.end => last,
                _ => null,
              };
              if (target == null) return KeyEventResult.ignored;
              widget.onSeek(target.clamp(0, last));
              return KeyEventResult.handled;
            },
            child: MouseRegion(
              cursor: SystemMouseCursors.precise,
              onHover: (event) {
                if (!_hovering) setState(() => _hovering = true);
                inspect(event.localPosition);
              },
              onExit: (_) => setState(() => _hovering = false),
              child: GestureDetector(
                behavior: HitTestBehavior.opaque,
                excludeFromSemantics: true,
                onTapUp: (event) => select(event.localPosition),
                onHorizontalDragStart: (event) => select(event.localPosition),
                onHorizontalDragUpdate: (event) => inspect(event.localPosition),
                child: Stack(
                  fit: StackFit.expand,
                  children: [
                    RepaintBoundary(child: CustomPaint(painter: plot)),
                    CustomPaint(painter: _Cursor(plot, index, _focus.hasFocus)),
                    if (_hovering || _focus.hasFocus) _readout(plot, index),
                  ],
                ),
              ),
            ),
          ),
        );
      },
    );
  }

  // Use the roomier side of the cursor. Stack names over numbers when the
  // two-column form would obscure a point or run into the axis labels.
  Widget _readout(_Plot plot, int index) {
    final rect = plot.rect;
    final x = plot.x(index);
    final onRight = x <= rect.center.dx;
    final room = onRight ? rect.right - x : x - rect.left;
    final width = math.min(220.0, room - 10);
    final narrow = width < 160;
    Widget row(bool second, String name, List<double> data) {
      final label = Text(name, style: _tick, maxLines: 1, overflow: TextOverflow.ellipsis);
      final number = FittedBox(
        fit: BoxFit.scaleDown,
        alignment: Alignment.centerLeft,
        child: Text(plot.value(data, index), style: _value),
      );
      final key = CustomPaint(size: const Size(16, 12), painter: _KeyStroke(second));
      if (narrow) {
        return Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Row(spacing: 4, children: [key, Expanded(child: label)]),
            number,
          ],
        );
      }
      return Row(
        spacing: 5,
        children: [key, Expanded(child: label), Flexible(child: number)],
      );
    }

    return Positioned(
      left: onRight ? x + 10 : x - width - 10,
      top: rect.top,
      width: width,
      child: ExcludeSemantics(
        child: ConstrainedBox(
          constraints: BoxConstraints(maxHeight: rect.height),
          child: FittedBox(
            alignment: Alignment.topLeft,
            fit: BoxFit.scaleDown,
            child: Container(
              width: width,
              padding: const EdgeInsets.symmetric(horizontal: 6, vertical: 5),
              decoration: BoxDecoration(
                color: InkTone.bed,
                borderRadius: BorderRadius.circular(5),
                border: Border.all(color: InkTone.edge),
              ),
              child: Column(
                mainAxisSize: MainAxisSize.min,
                crossAxisAlignment: CrossAxisAlignment.start,
                spacing: 4,
                children: [
                  FittedBox(fit: BoxFit.scaleDown, child: Text(plot.time(index), style: _value)),
                  row(false, widget.labelA, widget.a),
                  row(true, widget.labelB, widget.b),
                ],
              ),
            ),
          ),
        ),
      ),
    );
  }
}

/// Keep the entry, extrema (in time order) and exit of each pixel column.
/// A nonfinite sample breaks the line, even within one column. All indices
/// are original ticks, and [last] is shared, not the end of this series.
@visibleForTesting
List<int> traceSampleIndices(List<double> data, int last, int columns) {
  final result = <int>[];
  int column(int i) => last == 0 ? 0 : i * columns ~/ last;
  var i = 0;
  while (i < data.length) {
    if (!data[i].isFinite) {
      result.add(i++);
      while (i < data.length && !data[i].isFinite) {
        i++;
      }
      continue;
    }
    final first = i;
    final bucket = column(i);
    var low = i, high = i;
    i++;
    while (i < data.length && column(i) == bucket && data[i].isFinite) {
      if (data[i] < data[low]) low = i;
      if (data[i] > data[high]) high = i;
      i++;
    }
    result.add(first);
    final earlier = math.min(low, high);
    final later = math.max(low, high);
    if (earlier > first) result.add(earlier);
    if (later > result.last) result.add(later);
    if (i - 1 > result.last) result.add(i - 1);
  }
  return result;
}

String _fixed(double value, int places) {
  final text = value.toStringAsFixed(places);
  return text.startsWith('-') && double.parse(text) == 0 ? text.substring(1) : text;
}

String _axisNumber(double value, int places) {
  final parts = _fixed(value, places).split('.');
  parts[0] = parts[0].replaceAllMapped(
    RegExp(r'\d(?=(\d{3})+$)'),
    (match) => '${match[0]},',
  );
  return parts.join('.');
}

// A separate repaint boundary keeps paths (including dash extraction), axes
// and text off the cursor's repaint path during playback and scrubbing.
class _Plot extends CustomPainter {
  _Plot(this.size, TracePlot source, this.last)
    : a = source.a,
      b = source.b,
      start = source.startSeconds,
      tick = source.tickSeconds,
      unit = source.unit,
      decimals = source.decimals {
    final columns = size.width.ceil();
    final ia = traceSampleIndices(a, last, columns);
    final ib = traceSampleIndices(b, last, columns);
    var low = double.infinity, high = double.negativeInfinity;
    void include(List<double> data, List<int> indices) {
      for (final i in indices) {
        if (!data[i].isFinite) continue;
        low = math.min(low, data[i]);
        high = math.max(high, data[i]);
      }
    }

    include(a, ia);
    include(b, ib);
    if (!low.isFinite) low = high = 0;
    if (low == high) {
      final pad = math.max(low.abs() * 0.05, math.pow(10.0, -decimals).toDouble());
      low -= pad;
      high += pad;
    }
    final raw = (high - low) / 5;
    final exponent = (math.log(raw) / math.ln10).floor();
    final magnitude = math.pow(10.0, exponent).toDouble();
    final step = [1, 2, 5, 10].firstWhere((n) => n * magnitude >= raw) * magnitude;
    final first = (low / step).floor();
    final end = (high / step).ceil();
    bottom = first * step;
    span = (end - first) * step;
    final places = (-exponent).clamp(0, 20);
    levels = [for (var i = first; i <= end; i++) _axisNumber(i * step, places)];
    final gutter = levels.map(_measure).reduce(math.max) + 12;
    rect = Rect.fromLTRB(math.min(size.width * .32, gutter), 26, size.width - 11, size.height - 29);
    lineA = _line(a, ia, false);
    lineB = _dashed(_line(b, ib, true));
  }

  final Size size;
  final int last, decimals;
  final List<double> a, b;
  final double start, tick;
  final String unit;
  late final double bottom, span;
  late final List<String> levels;
  late final Rect rect;
  late final Path lineA, lineB;
  final List<(Offset, bool)> isolated = [];

  double x(int i) => last == 0 ? rect.center.dx : rect.left + i / last * rect.width;
  double y(double v) => rect.bottom - (v - bottom) / span * rect.height;
  String time(int i) => '${_fixed(start + i * tick, 1)} s';
  String value(List<double> data, int i) => i >= data.length || !data[i].isFinite
      ? '—'
      : '${_fixed(data[i], decimals)} $unit'.trimRight();

  Path _line(List<double> data, List<int> indices, bool second) {
    final path = Path();
    var run = 0;
    for (final i in indices) {
      if (!data[i].isFinite) {
        run = 0;
        continue;
      }
      final point = Offset(x(i), y(data[i]));
      if (run++ == 0) {
        path.moveTo(point.dx, point.dy);
        if (i + 1 == data.length || !data[i + 1].isFinite) {
          isolated.add((point, second));
        }
      } else {
        path.lineTo(point.dx, point.dy);
      }
    }
    return path;
  }

  @override
  void paint(Canvas canvas, Size size) {
    canvas.drawRect(Offset.zero & size, Paint()..color = InkTone.panel);
    final grid = Paint()..color = InkTone.edge;
    _label(canvas, unit, 5, 10, rect.width);
    for (var i = 0; i < levels.length; i++) {
      final dy = rect.bottom - rect.height * i / (levels.length - 1);
      canvas.drawLine(Offset(rect.left, dy), Offset(rect.right, dy), grid);
      _label(canvas, levels[i], 3, dy, rect.left - 10, align: 1);
    }
    final labelWidth = math.max(_measure(time(0)), _measure(time(last)));
    final width = math.min(labelWidth + 1, rect.width / 2 - 6);
    final intervals = math.min(last, math.max(1, (rect.width / (width + 14)).floor()));
    final rightmost = size.width - width - 3;
    var freeFrom = 0.0;
    for (var n = 0; n <= intervals; n++) {
      final i = intervals == 0 ? 0 : (last * n / intervals).round();
      final dx = x(i);
      final left = (dx - width / 2).clamp(3.0, rightmost);
      if (n > 0 && n < intervals &&
          (left < freeFrom || left + width + 8 > rightmost)) {
        continue;
      }
      canvas.drawLine(Offset(dx, rect.top), Offset(dx, rect.bottom), grid);
      _label(canvas, time(i), left, size.height - 11, width, align: .5);
      freeFrom = left + width + 8;
    }
    canvas.drawPath(lineA, _stroke(_blue));
    canvas.drawPath(lineB, _stroke(_orange));
    for (final (point, second) in isolated) {
      _marker(canvas, point, second);
    }
  }

  @override
  bool shouldRepaint(_Plot oldDelegate) => true;
}

class _Cursor extends CustomPainter {
  _Cursor(this.plot, this.index, this.focused);
  final _Plot plot;
  final int index;
  final bool focused;

  @override
  void paint(Canvas canvas, Size size) {
    final x = plot.x(index);
    final paint = Paint()..color = focused ? InkTone.accent : InkTone.muted;
    canvas.drawLine(Offset(x, plot.rect.top - 6), Offset(x, plot.rect.bottom + 6), paint);
    for (final second in [false, true]) {
      final data = second ? plot.b : plot.a;
      if (index < data.length && data[index].isFinite) {
        _marker(canvas, Offset(x, plot.y(data[index])), second);
      }
    }
  }

  @override
  bool shouldRepaint(_Cursor old) => plot != old.plot || index != old.index || focused != old.focused;
}

Paint _stroke(Color color) => Paint()
  ..color = color
  ..style = PaintingStyle.stroke
  ..strokeWidth = 2
  ..strokeCap = StrokeCap.round
  ..strokeJoin = StrokeJoin.round;

Path _dashed(Path path) {
  final dashed = Path();
  for (final metric in path.computeMetrics()) {
    for (var d = 0.0; d < metric.length; d += 11) {
      dashed.addPath(metric.extractPath(d, d + 6), Offset.zero);
    }
  }
  return dashed;
}

void _marker(Canvas canvas, Offset point, bool second) {
  final paint = Paint()..color = InkTone.panel;
  if (!second) {
    canvas.drawCircle(point, 8, paint);
    canvas.drawCircle(point, 6, paint..color = _blue);
  } else {
    canvas.save();
    canvas.translate(point.dx, point.dy);
    canvas.rotate(math.pi / 4);
    canvas.drawRect(Rect.fromCenter(center: Offset.zero, width: 10, height: 10), paint);
    canvas.drawRect(Rect.fromCenter(center: Offset.zero, width: 6, height: 6), paint..color = _orange);
    canvas.restore();
  }
}

class _KeyStroke extends CustomPainter {
  const _KeyStroke(this.second);
  final bool second;

  @override
  void paint(Canvas canvas, Size size) {
    final path = Path()..moveTo(0, 6)..lineTo(size.width, 6);
    canvas.drawPath(second ? _dashed(path) : path, _stroke(second ? _orange : _blue));
  }

  @override
  bool shouldRepaint(_KeyStroke old) => second != old.second;
}

TextPainter _text(String text) => TextPainter(
  text: TextSpan(text: text, style: _tick),
  textDirection: TextDirection.ltr,
  maxLines: 1,
)..layout();

double _measure(String text) {
  final painter = _text(text);
  final width = painter.width;
  painter.dispose();
  return width;
}

void _label(Canvas canvas, String text, double x, double y, double width, {double align = 0}) {
  final painter = _text(text);
  final scale = math.min(1.0, width / painter.width);
  canvas.save();
  canvas.translate(x + align * (width - painter.width * scale), y - painter.height * scale / 2);
  canvas.scale(scale);
  painter.paint(canvas, Offset.zero);
  canvas.restore();
  painter.dispose();
}
