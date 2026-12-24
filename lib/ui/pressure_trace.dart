import 'dart:math' as math;

import 'package:flutter/foundation.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import 'engine_state.dart';

const _surface = Color(0xff131b24);
const _series = Color(0xff3987e5);
const _secondary = Color(0xffb5c3d3);
const _tickStyle = TextStyle(
  fontSize: 11,
  color: _secondary,
  fontFeatures: [FontFeature.tabularFigures()],
);

/// A cursor on the previous cycle, independent of the engine's current pose.
class PressureTrace extends StatefulWidget {
  const PressureTrace({
    super.key,
    required this.samples,
    this.compact = false,
    this.paused = false,
  });

  final List<double> samples;
  final bool compact, paused;

  @override
  State<PressureTrace> createState() => _PressureTraceState();
}

class _PressureTraceState extends State<PressureTrace> {
  final _focus = FocusNode();
  int? _cursor;
  bool _table = false;

  @override
  void dispose() {
    _focus.dispose();
    super.dispose();
  }

  @override
  void didUpdateWidget(PressureTrace oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (widget.samples.isEmpty) {
      _cursor = null;
      _table = false;
    }
  }

  void _select(int? index) {
    if (index != _cursor) setState(() => _cursor = index);
  }

  @override
  Widget build(BuildContext context) {
    final samples = widget.samples;
    if (samples.length != traceLength) {
      return const Padding(
        padding: EdgeInsets.symmetric(vertical: 16),
        child: Text('Cylinder pressure\nWaiting for a complete 720° cycle…'),
      );
    }
    final peak = samples.reduce(math.max);
    final index = _cursor ?? samples.indexOf(peak);
    final angle = index * traceStep;
    final value = '${samples[index].toStringAsFixed(2)} bar abs';
    final label = '$angle° · ${strokeAt(angle)}';
    return ColoredBox(
      color: _surface,
      child: Column(
        mainAxisSize: MainAxisSize.min,
        crossAxisAlignment: CrossAxisAlignment.stretch,
        children: [
          Row(
            children: [
              Expanded(
                child: Column(
                  crossAxisAlignment: CrossAxisAlignment.start,
                  children: [
                    const Text(
                      'Cylinder pressure',
                      style: TextStyle(fontSize: 14, fontWeight: FontWeight.w600),
                    ),
                    Text(
                      widget.paused ? 'Last complete cycle · Frozen' : 'Last complete cycle',
                      style: const TextStyle(fontSize: 12, color: _secondary),
                    ),
                  ],
                ),
              ),
              if (_cursor != null && !_table)
                IconButton(
                  tooltip: 'Return to sampled peak',
                  icon: const Icon(Icons.restart_alt, size: 19),
                  onPressed: () => _select(null),
                ),
              IconButton(
                tooltip: _table ? 'Show plot' : 'Show samples',
                icon: Icon(_table ? Icons.show_chart : Icons.table_rows_outlined, size: 19),
                onPressed: () => setState(() => _table = !_table),
              ),
            ],
          ),
          if (_table)
            _SampleTable(samples: samples, initialIndex: index)
          else ...[
            // Keep the readout out of the plot, above the user's finger.
            Row(
              spacing: 6,
              children: [
                const SizedBox(width: 12, height: 2, child: ColoredBox(color: _series)),
                Expanded(
                  child: FittedBox(
                    alignment: Alignment.centerLeft,
                    fit: BoxFit.scaleDown,
                    child: Text(value, style: const TextStyle(fontWeight: FontWeight.w600)),
                  ),
                ),
                Flexible(
                  flex: 2,
                  child: FittedBox(
                    fit: BoxFit.scaleDown,
                    child: Text(
                      '${_cursor == null ? 'Peak · ' : ''}$label',
                      style: const TextStyle(color: _secondary),
                    ),
                  ),
                ),
              ],
            ),
            LayoutBuilder(
              builder: (context, constraints) {
                final height = widget.compact ? 104.0 : 190.0;
                final size = Size(constraints.maxWidth, height);
                final plot = Rect.fromLTRB(32, 12, size.width - 23, height - 24);
                void inspect(Offset point) {
                  final x = ((point.dx - plot.left) / plot.width).clamp(0.0, 1.0);
                  _select((x * (traceLength - 1)).round());
                }

                int offset(int delta) => (index + delta).clamp(0, traceLength - 1);
                void step(int delta) => _select(offset(delta));
                String describe(int i) => '${i * traceStep}°, ${strokeAt(i * traceStep)}, '
                    '${samples[i].toStringAsFixed(2)} bar abs';
                return Semantics(
                  label: 'Pressure at crank angle',
                  value: describe(index),
                  increasedValue: describe(offset(1)),
                  decreasedValue: describe(offset(-1)),
                  onIncrease: () => step(1),
                  onDecrease: () => step(-1),
                  child: Focus(
                    focusNode: _focus,
                    onKeyEvent: (_, event) {
                      if (event is KeyUpEvent) return KeyEventResult.ignored;
                      switch (event.logicalKey) {
                        case LogicalKeyboardKey.arrowLeft:
                          step(-1);
                        case LogicalKeyboardKey.arrowRight:
                          step(1);
                        default:
                          return KeyEventResult.ignored;
                      }
                      return KeyEventResult.handled;
                    },
                    child: MouseRegion(
                      cursor: SystemMouseCursors.precise,
                      onHover: (event) => inspect(event.localPosition),
                      child: GestureDetector(
                        behavior: HitTestBehavior.opaque,
                        onTapUp: (event) {
                          _focus.requestFocus();
                          inspect(event.localPosition);
                        },
                        onHorizontalDragUpdate: (event) => inspect(event.localPosition),
                        child: CustomPaint(
                          key: const Key('pressure-plot'),
                          size: size,
                          painter: _PressurePainter(
                            samples,
                            index,
                            peak,
                            plot,
                            DefaultTextStyle.of(context).style.merge(_tickStyle),
                          ),
                        ),
                      ),
                    ),
                  ),
                );
              },
            ),
            const Text(
              'Tap or drag to inspect · 5° steps',
              style: TextStyle(color: _secondary, fontSize: 12),
            ),
          ],
        ],
      ),
    );
  }
}

class _SampleTable extends StatefulWidget {
  const _SampleTable({required this.samples, required this.initialIndex});
  final List<double> samples;
  final int initialIndex;

  @override
  State<_SampleTable> createState() => _SampleTableState();
}

class _SampleTableState extends State<_SampleTable> {
  late final _scroll = ScrollController(
    initialScrollOffset: (widget.initialIndex - 3).clamp(0, traceLength - 7) * 30.0,
  );

  @override
  void dispose() {
    _scroll.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final samples = widget.samples;
    return Column(
      children: [
        const Row(
          children: [
            Expanded(child: Text('Crank')),
            Expanded(flex: 2, child: Text('Stroke')),
            Text('bar abs'),
          ],
        ),
        SizedBox(
          height: 210,
          child: ListView.builder(
            primary: false,
            controller: _scroll,
            itemCount: samples.length,
            itemExtent: 30,
            itemBuilder: (context, i) {
              final degrees = i * traceStep;
              return Row(
                children: [
                  Expanded(child: Text('$degrees°')),
                  Expanded(flex: 2, child: Text(strokeAt(degrees))),
                  Text(samples[i].toStringAsFixed(2)),
                ],
              );
            },
          ),
        ),
      ],
    );
  }
}

class _PressurePainter extends CustomPainter {
  const _PressurePainter(this.samples, this.index, this.peak, this.plot, this.tickStyle);
  final TextStyle tickStyle;
  final List<double> samples;
  final int index;
  final double peak;
  final Rect plot;

  @override
  void paint(Canvas canvas, Size size) {
    if (plot.width <= 0) return;
    final intervals = plot.height < 100 ? 2 : 4;
    final step = peak <= 2 ? .5 : peak <= 10 ? 1.0 : 5.0;
    final tick = math.max(1, (peak / intervals / step).ceil()) * step;
    final ceiling = tick * intervals;
    final grid = Paint()..color = const Color(0xff303e4d);

    void label(String text, Offset anchor, {bool left = false}) {
      final painter = TextPainter(
        text: TextSpan(text: text, style: tickStyle),
        textDirection: TextDirection.ltr,
      )..layout();
      painter.paint(
        canvas,
        anchor - Offset(painter.width * (left ? 1 : .5), painter.height / 2),
      );
      painter.dispose();
    }

    for (var i = 0; i <= intervals; i++) {
      final y = plot.bottom - plot.height * i / intervals;
      canvas.drawLine(Offset(plot.left, y), Offset(plot.right, y), grid);
      label(
        (tick * i).toStringAsFixed(tick % 1 == 0 ? 0 : 1),
        Offset(plot.left - 6, y),
        left: true,
      );
    }
    for (var i = 0; i <= 4; i++) {
      final x = plot.left + plot.width * i / 4;
      canvas.drawLine(Offset(x, plot.top), Offset(x, plot.bottom), grid);
      if (plot.width >= 200 || i.isEven) {
        label('${i * 180}°', Offset(x, plot.bottom + 14));
      }
    }

    Offset point(int i) => Offset(
      plot.left + plot.width * i / (samples.length - 1),
      plot.bottom - plot.height * samples[i] / ceiling,
    );
    final line = Path()..moveTo(point(0).dx, point(0).dy);
    for (var i = 1; i < samples.length; i++) {
      final p = point(i);
      line.lineTo(p.dx, p.dy);
    }
    canvas.drawPath(
      line,
      Paint()
        ..style = PaintingStyle.stroke
        ..strokeCap = StrokeCap.round
        ..strokeJoin = StrokeJoin.round
        ..strokeWidth = 2
        ..color = _series,
    );
    final cursor = point(index);
    canvas.drawLine(
      Offset(cursor.dx, plot.top),
      Offset(cursor.dx, plot.bottom),
      Paint()..color = _secondary,
    );
    canvas.drawCircle(cursor, 6, Paint()..color = _surface);
    canvas.drawCircle(cursor, 4, Paint()..color = _series);
  }

  @override
  bool shouldRepaint(_PressurePainter oldDelegate) =>
      oldDelegate.index != index ||
      oldDelegate.plot != plot ||
      oldDelegate.tickStyle != tickStyle ||
      !listEquals(oldDelegate.samples, samples);
}
