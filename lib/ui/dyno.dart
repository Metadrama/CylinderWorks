import 'dart:convert';
import 'dart:math' as math;

import 'package:flutter/foundation.dart' show listEquals;
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import 'engine_state.dart';
import 'inspection.dart';
import 'instruments.dart';

const _stride = 7;
const _blue = Color(0xff3987e5);
const _orange = Color(0xffd95926);
const _note = TextStyle(fontSize: 12, color: InkTone.muted);
const _value = TextStyle(
  fontFeatures: digits,
  fontSize: 13,
  fontWeight: FontWeight.w600,
  color: InkTone.ink,
);

// A sample is one native cycle, not a UI polling interval. Reject incomplete
// buffers rather than shifting the columns or drawing through missing cycles.
List<double> _samples(Object? raw) {
  if (raw is! List || raw.length % _stride != 0 || raw.length > 128 * _stride) {
    return const [];
  }
  final result = <double>[];
  for (final v in raw) {
    if (v is! num || !v.isFinite || v.abs() > 1e9) return const [];
    if (result.length % _stride == 0 && v < 0) return const [];
    result.add(v.toDouble());
  }
  return List.unmodifiable(result);
}

class DynoState {
  const DynoState({
    this.brakeNm = 0,
    this.torqueNm = 0,
    this.powerKw = 0,
    this.bmepBar = 0,
    this.fuelGph = 0,
    this.vePct = 0,
    this.egtK = 0,
    this.lambda = 0,
    this.brakeKw = 0,
    this.dynoReady = false,
    this.pullStatus = 0,
    this.pullElapsed = 0,
    this.pullBrakeNm = 2,
    this.pullSamples = const [],
  });

  final double brakeNm, torqueNm, powerKw, bmepBar, fuelGph, vePct, egtK;
  final double lambda, brakeKw, pullElapsed, pullBrakeNm;
  final bool dynoReady;
  final int pullStatus;
  final List<double> pullSamples;
  bool get pulling => pullStatus == 1 || pullStatus == 2;

  factory DynoState.fromMap(Object? map) {
    if (map is! Map) return const DynoState();
    double read(String key, [double fallback = 0]) {
      final v = map[key];
      return v is num && v.isFinite ? v.toDouble() : fallback;
    }

    final status = read('pullStatus');
    final maxBrake = read('maxBrakeNm', 16).clamp(1.0, 1000.0).toDouble();
    return DynoState(
      brakeNm: read('brakeNm').clamp(0.0, maxBrake),
      torqueNm: read('torqueNm'),
      powerKw: read('powerKw'),
      bmepBar: read('bmepBar'),
      fuelGph: read('fuelGph'),
      vePct: read('vePct'),
      egtK: read('egtK'),
      lambda: read('lambda'),
      brakeKw: read('brakeKw'),
      dynoReady: map['dynoReady'] == true,
      pullStatus: status >= 0 && status <= 4 && status == status.toInt()
          ? status.toInt()
          : 0,
      pullElapsed: math.max(0, read('pullElapsed')),
      pullBrakeNm: read('pullBrakeNm', 2).clamp(0.0, maxBrake),
      pullSamples: _samples(map['pullSamples']),
    );
  }
}

enum _Metric {
  torque('Torque', 'N·m', 2),
  power('Power', 'kW', 2),
  bmep('BMEP', 'bar', 2),
  fuel('Fuel', 'g/h', 1),
  delivery('Delivery ratio', '%', 1),
  egt('EGT', 'K', 0);

  const _Metric(this.label, this.unit, this.places);
  final String label, unit;
  final int places;
  String get title => '$label · $unit';
  String format(double v) => '${v.toStringAsFixed(places)} $unit';
}

typedef _Point = ({double rpm, double value});

class _Run {
  _Run(this.conditions, this.brake, this.samples, this.elapsed);
  final double elapsed;
  final String conditions;
  final double brake;
  final List<double> samples;

  List<_Point> points(_Metric metric) => [
    for (var i = 0; i < samples.length; i += _stride)
      (rpm: samples[i], value: samples[i + 1 + metric.index]),
  ];

  String peak(_Metric metric) {
    final p = points(metric).reduce((a, b) => a.value >= b.value ? a : b);
    return '${metric.format(p.value)} @ ${p.rpm.round()} rpm';
  }

  String encode() => jsonEncode({
    'v': 1,
    'conditions': conditions,
    'brake': brake,
    'elapsed': elapsed,
    'samples': samples,
  });

  static _Run? decode(String text) {
    if (text.isEmpty || text.length > 65536) return null;
    try {
      final data = jsonDecode(text);
      if (data is! Map || data['v'] != 1) return null;
      final conditions = data['conditions'];
      final brake = data['brake'];
      final samples = _samples(data['samples']);
      if (conditions is! String || conditions.isEmpty || samples.isEmpty ||
          brake is! num || !brake.isFinite || brake < 0 || brake > 1000) {
        return null;
      }
      final elapsed = data['elapsed'];
      return _Run(conditions, brake.toDouble(), samples,
          elapsed is num && elapsed.isFinite ? elapsed.toDouble() : 0);
    } on FormatException {
      return null;
    }
  }
}

class DynoPanel extends StatefulWidget {
  const DynoPanel({
    super.key,
    required this.state,
    required this.dyno,
    required this.onBrake,
    required this.onPull,
    required this.throttle,
    required this.buildName,
    required this.savedRun,
    required this.onSaveRun,
    this.initialConditions,
    this.onConditions,
    this.initialLoad = 2,
    this.onLoadChanged,
    this.draftPending = false,
    this.onStop,
  });

  final EngineControlsState state;
  final DynoState dyno;
  final ValueChanged<double> onBrake;
  final void Function(bool active, double nm) onPull;
  final Widget throttle;
  final String buildName, savedRun;
  final double initialLoad;
  final ValueChanged<double>? onLoadChanged;
  final String? initialConditions;
  final ValueChanged<String>? onConditions;
  final bool draftPending;
  final ValueChanged<String> onSaveRun;
  final VoidCallback? onStop;

  @override
  State<DynoPanel> createState() => _DynoPanelState();
}

class _DynoPanelState extends State<DynoPanel> {
  late double _load = widget.initialLoad;
  double? _dragBrake;
  late _Run? _saved = _Run.decode(widget.savedRun);
  String? _conditions;
  String? _pending;

  String _describe() {
    final s = widget.state;
    final fault = switch (s.fault) {
      0 => 'No fault',
      1 => 'Weak battery',
      2 => 'No spark',
      3 => 'Rich / flooded',
      4 => 'Fuel starvation',
      5 => 'Blocked cooling',
      6 => 'Fouled plug',
      7 => 'Worn rings',
      _ => 'Fault ${s.fault}',
    };
    final wear = (100 * s.wear).toStringAsFixed(1);
    return '${widget.buildName} · ${s.totalDisplacementCc.toStringAsFixed(1)} cc'
        '${s.cylinders > 1 ? ' · ${s.cylinders} cyl' : ''}'
        ' · $fault · $wear% wear';
  }

  @override
  void didUpdateWidget(DynoPanel oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (oldWidget.savedRun != widget.savedRun) {
      _saved = _Run.decode(widget.savedRun);
    }
    final d = widget.dyno;
    if (widget.state.state != 2 || d.pulling || widget.state.paused) {
      _dragBrake = null;
    }
    if (d.pullStatus == 0) _conditions = null;
    if ((d.pulling && !oldWidget.dyno.pulling) ||
        (d.pullStatus >= 3 && oldWidget.dyno.pullStatus != d.pullStatus && _pending != null)) {
      _conditions = _pending ?? widget.initialConditions ?? _describe();
      _pending = null;
    }
  }

  Widget _loadSlider(bool manual) {
    final limit = math.max(1.0, widget.state.brakeLimit);
    final nm = (manual ? _dragBrake ?? widget.dyno.brakeNm : _load)
        .clamp(0.0, limit)
        .toDouble();
    final title = manual ? 'Manual brake' : 'Pull brake';
    return Column(
      children: [
        Row(children: [
          Expanded(child: Text(title, style: _value)),
          Text('${nm.toStringAsFixed(1)} N·m', style: _value),
        ]),
        Slider(
          key: Key(manual ? 'dyno-brake' : 'dyno-load'),
          value: nm,
          max: limit,
          divisions: (limit * 10).round(),
          activeColor: InkTone.accent,
          inactiveColor: InkTone.edge,
          semanticFormatterCallback: (v) => '$title ${v.toStringAsFixed(1)} N·m',
          onChanged: (v) {
            if (!manual) {
              setState(() => _load = v);
              widget.onLoadChanged?.call(v);
              return;
            }
            setState(() => _dragBrake = v);
            widget.onBrake(v);
          },
          onChangeEnd: manual ? (_) => setState(() => _dragBrake = null) : null,
        ),
      ],
    );
  }

  Widget _live() {
    final d = widget.dyno;
    final s = widget.state;
    final readings = <String, String>{
      'Shaft torque': _Metric.torque.format(d.torqueNm),
      'Shaft power': _Metric.power.format(d.powerKw),
      'Mean speed': '${s.meanRpm.round()} rpm',
      'Absorbed': _Metric.power.format(d.brakeKw),
      'BMEP': _Metric.bmep.format(d.bmepBar),
      'Fuel': _Metric.fuel.format(d.fuelGph),
      'Delivery ratio': _Metric.delivery.format(d.vePct),
      'EGT': _Metric.egt.format(d.egtK),
      'Lambda': d.lambda.toStringAsFixed(2),
    };
    return Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
      SectionTitle(s.paused ? 'Cycle mean · Frozen' : 'Cycle mean · Before brake'),
      if (!d.dynoReady)
        const Text('Waiting for a complete cycle.', style: _note)
      else
        Container(
          padding: const EdgeInsets.all(10),
          decoration: BoxDecoration(
            color: InkTone.bed,
            borderRadius: BorderRadius.circular(10),
          ),
          child: LayoutBuilder(builder: (context, box) {
            final columns = box.maxWidth >= 246 ? 3 : 2;
            return Wrap(runSpacing: 8, children: [
              for (final r in readings.entries)
                SizedBox(
                  width: box.maxWidth / columns,
                  child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
                    Text(r.key, style: _note),
                    Text(r.value, style: _value),
                  ]),
                ),
            ]);
          }),
        ),
    ]);
  }

  @override
  Widget build(BuildContext context) {
    final s = widget.state;
    final d = widget.dyno;
    final manual = !s.paused && !d.pulling && s.state == 2;
    final canStart = s.isTwoStroke && s.state == 0 && !s.paused && !d.pulling;
    final current = d.pullStatus >= 2 && d.pullSamples.isNotEmpty && s.isTwoStroke
        ? _Run(_conditions ??= widget.initialConditions ?? _describe(), d.pullBrakeNm,
            d.pullSamples, d.pullElapsed)
        : null;
    final stage = const ['Ready', 'Settling', 'Collecting', 'Complete', 'Interrupted'][d.pullStatus];
    return Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
      if (d.pulling) ...[
        SectionTitle('$stage · ${d.pullElapsed.toStringAsFixed(1)} s'),
        Text('2T pull · ${d.pullBrakeNm.toStringAsFixed(1)} N·m · '
            '${d.pullSamples.length ~/ _stride} samples', style: _note),
        FilledButton.icon(
          onPressed: () => widget.onPull(false, d.pullBrakeNm),
          style: FilledButton.styleFrom(backgroundColor: InkTone.stop, foregroundColor: InkTone.bed),
          icon: const Icon(Icons.stop),
          label: const Text('Cancel pull'),
        ),
      ] else if (canStart) ...[
        const SectionTitle('2T acceleration pull'),
        Text('Applied · ${widget.buildName}', style: _note),
        if (widget.draftPending)
          const Text('Unapplied draft · this pull uses the fitted parts.',
              style: TextStyle(color: InkTone.warning, fontSize: 12)),
        const SizedBox(height: 6),
        _loadSlider(false),
        FilledButton.icon(
          style: FilledButton.styleFrom(backgroundColor: InkTone.accent, foregroundColor: InkTone.bed),
          onPressed: () {
            _pending = _describe();
            widget.onConditions?.call(_pending!);
            widget.onPull(true, _load.clamp(0.0, s.brakeLimit).toDouble());
          },
          icon: const Icon(Icons.play_arrow),
          label: const Text('Start pull'),
        ),
        Text('Cold start · 3 s at nominal mechanical idle, then full throttle '
            'at constant load. Stops at ${(0.95 * s.configValues.cutRpm).round()} rpm '
            '(95% of cut) or after 8 s. '
            'Wear and bench faults carry over.', style: _note),
      ],
      if (manual) ...[
        widget.throttle,
        _loadSlider(true),
      ],
      if (!canStart && s.state != 5) _live(),
      if (s.stalled)
        Text(s.isTwoStroke
            ? 'Brake released. Tap Stop to reset, then try a lighter load.'
            : 'Brake released. Restart from Run and try a lighter load.', style: _note)
      else if (!canStart && !d.pulling) ...[
        Text(!s.isTwoStroke
            ? 'Manual brake and throttle while running. Automatic pulls require the two-stroke.'
            : s.paused ? 'Resume and stop the engine before a pull.'
            : 'Stop the engine to start a 2T pull.', style: _note),
        if (s.isTwoStroke && !s.paused && widget.onStop != null)
          Align(
            alignment: Alignment.centerLeft,
            child: OutlinedButton.icon(
              key: const Key('dyno-stop-engine'),
              onPressed: widget.onStop,
              icon: const Icon(Icons.stop_rounded, size: 18),
              label: const Text('Stop engine'),
            ),
          ),
      ],
      if (s.isTwoStroke && d.pullStatus >= 3)
        SectionTitle('$stage · ${d.pullElapsed.toStringAsFixed(1)} s'
            '${d.pullStatus == 4 && s.reason != 0 ? ' · ${s.reasonName}' : ''}'),
      if (s.isTwoStroke && d.pullStatus >= 3 && current == null)
        const Text('No complete samples recorded.', style: _note),
      if (current != null || _saved != null)
        _Comparison(key: const Key('dyno-comparison'), current: current, saved: _saved),
      if (_saved == null && widget.savedRun.isNotEmpty)
        const Text('Saved reference unavailable.', style: _note),
      Wrap(spacing: 6, children: [
        if (current != null && d.pullStatus == 3)
          ConsoleChoice(
            _saved == null ? 'Pin reference' : 'Replace reference',
            selected: false,
            onPressed: () => widget.onSaveRun(current.encode()),
          ),
        if (widget.savedRun.isNotEmpty)
          TextButton(
            onPressed: () => widget.onSaveRun(''),
            child: const Text('Unpin'),
          ),
      ]),
    ]);
  }
}

class _Comparison extends StatefulWidget {
  const _Comparison({super.key, required this.current, required this.saved});
  final _Run? current, saved;

  @override
  State<_Comparison> createState() => _ComparisonState();
}

class _ComparisonState extends State<_Comparison> {
  _Metric _metric = _Metric.torque;
  double? _rpm;
  bool _table = false;
  int _page = 0;
  final _focus = FocusNode();

  @override
  void dispose() {
    _focus.dispose();
    super.dispose();
  }

  Widget _summary(_Run run, bool saved) => Padding(
    padding: const EdgeInsets.only(top: 8),
    child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
      Text('${saved ? 'B · Pinned' : 'A · Current'} · ${run.brake.toStringAsFixed(1)} N·m'
          ' · ${run.samples.length ~/ _stride} samples', style: _value),
      Text(run.conditions, style: _note),
      if (run.elapsed > 3)
        Text('Under load ${(run.elapsed - 3).toStringAsFixed(2)} s', style: _note),
      Text('Peak ${run.peak(_Metric.torque)}\nPeak ${run.peak(_Metric.power)}', style: _note),
    ]),
  );

  Widget _readout(bool saved, _Point? point) => Row(children: [
    CustomPaint(size: const Size(24, 12), painter: _LineKey(saved)),
    const SizedBox(width: 6),
    Expanded(child: Text(saved ? 'B · Pinned' : 'A · Current', style: _note)),
    Flexible(flex: 2, child: Text(
      point == null ? '—' : '${_metric.format(point.value)} @ ${point.rpm.round()} rpm',
      style: _value, textAlign: TextAlign.end,
    )),
  ]);

  Widget _samplesTable(List<_Point> a, List<_Point> b) {
    const count = 8;
    final rows = [
      for (final p in a) ('A', p),
      for (final p in b) ('B', p),
    ]..sort((x, y) => x.$2.rpm.compareTo(y.$2.rpm));
    final last = (rows.length - 1) ~/ count;
    final page = math.min(_page, last);
    TableRow row(String run, String rpm, String value) => TableRow(children: [
      for (final cell in [run, rpm, value])
        Padding(
          padding: const EdgeInsets.symmetric(vertical: 4),
          child: Text(cell, style: _value, textAlign: TextAlign.end),
        ),
    ]);
    return Column(children: [
      Table(
        columnWidths: const {0: FractionColumnWidth(.2)},
        border: const TableBorder(horizontalInside: BorderSide(color: InkTone.key)),
        children: [
          row('Run', 'rpm', _metric.unit),
          for (final (name, p) in rows.skip(page * count).take(count))
            row(name, p.rpm.toStringAsFixed(1), p.value.toStringAsFixed(_metric.places)),
        ],
      ),
      Row(mainAxisAlignment: MainAxisAlignment.spaceBetween, children: [
        IconButton(
          tooltip: 'Previous samples',
          onPressed: page == 0 ? null : () => setState(() => _page = page - 1),
          icon: const Icon(Icons.chevron_left),
        ),
        Text('${page + 1} / ${last + 1}', style: _note),
        IconButton(
          tooltip: 'Next samples',
          onPressed: page == last ? null : () => setState(() => _page = page + 1),
          icon: const Icon(Icons.chevron_right),
        ),
      ]),
    ]);
  }

  Widget _plot(List<_Point> a, List<_Point> b) {
    final all = [...a, ...b]..sort((x, y) => x.rpm.compareTo(y.rpm));
    final xs = all.map((p) => p.rpm).toSet().toList();
    final x = _Axis(xs.first, xs.last, 2, 100);
    final values = all.map((p) => p.value);
    final y = _Axis(values.reduce(math.min), values.reduce(math.max), 4,
        math.pow(10, -_metric.places).toDouble());
    double nearest(double rpm) => xs.reduce((p, q) => (p - rpm).abs() <= (q - rpm).abs() ? p : q);
    final cursor = nearest(_rpm ?? xs.last);
    _Point? at(List<_Point> points) {
      if (points.isEmpty || points.every((p) => p.rpm < cursor) ||
          points.every((p) => p.rpm > cursor)) {
        return null;
      }
      return points.reduce((p, q) => (p.rpm - cursor).abs() <= (q.rpm - cursor).abs() ? p : q);
    }
    final pa = at(a), pb = at(b);
    double adjacent(int step) => xs[(xs.indexOf(cursor) + step).clamp(0, xs.length - 1)];
    void move(int step) => setState(() => _rpm = adjacent(step));

    return Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
      LayoutBuilder(builder: (context, box) {
        final rect = Rect.fromLTRB(48, 14, box.maxWidth - 26, 152);
        void inspect(Offset pos) {
          final target = nearest(x.lo + (pos.dx - rect.left) / rect.width * x.span);
          if (target != _rpm) setState(() => _rpm = target);
        }
        return Semantics(
          label: '${_metric.title} by rpm',
          value: '${cursor.round()} rpm',
          increasedValue: '${adjacent(1).round()} rpm',
          decreasedValue: '${adjacent(-1).round()} rpm',
          onIncrease: cursor == xs.last ? null : () => move(1),
          onDecrease: cursor == xs.first ? null : () => move(-1),
          child: Focus(
            focusNode: _focus,
            onKeyEvent: (_, e) {
              if (e is KeyUpEvent) return KeyEventResult.ignored;
              if (e.logicalKey == LogicalKeyboardKey.arrowLeft) {
                move(-1);
              } else if (e.logicalKey == LogicalKeyboardKey.arrowRight) {
                move(1);
              } else {
                return KeyEventResult.ignored;
              }
              return KeyEventResult.handled;
            },
            child: MouseRegion(
              cursor: SystemMouseCursors.precise,
              onHover: (e) => inspect(e.localPosition),
              child: GestureDetector(
                key: const Key('dyno-plot'),
                behavior: HitTestBehavior.opaque,
                onTapDown: (e) {
                  _focus.requestFocus();
                  inspect(e.localPosition);
                },
                onHorizontalDragUpdate: (e) => inspect(e.localPosition),
                child: RepaintBoundary(
                  child: CustomPaint(
                    size: Size(box.maxWidth, 184),
                    painter: _Plot(rect, x, y, a, b, cursor, pa, pb),
                  ),
                ),
              ),
            ),
          ),
        );
      }),
      if (a.isNotEmpty) _readout(false, pa),
      if (b.isNotEmpty) _readout(true, pb),
      const SizedBox(height: 4),
      const Text('Drag to inspect nearest cycles · — outside run', style: _note),
    ]);
  }

  @override
  Widget build(BuildContext context) {
    final a = widget.current, b = widget.saved;
    final current = a?.points(_metric) ?? const <_Point>[];
    final saved = b?.points(_metric) ?? const <_Point>[];
    return Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
      const SectionTitle('2T acceleration · Not steady state'),
      Row(children: [
        Expanded(
          child: DropdownButton<_Metric>(
            value: _metric,
            isExpanded: true,
            dropdownColor: InkTone.panel,
            style: _value,
            items: [
              for (final m in _Metric.values)
                DropdownMenuItem(value: m, child: Text(m.title)),
            ],
            onChanged: (m) => setState(() => _metric = m!),
          ),
        ),
        IconButton(
          tooltip: _table ? 'Show chart' : 'Show sample table',
          icon: Icon(_table ? Icons.show_chart : Icons.table_rows_outlined),
          onPressed: () => setState(() => _table = !_table),
        ),
      ]),
      Container(
        padding: const EdgeInsets.all(8),
        decoration: BoxDecoration(color: InkTone.bed, borderRadius: BorderRadius.circular(10)),
        child: _table ? _samplesTable(current, saved) : _plot(current, saved),
      ),
      if (a != null) _summary(a, false),
      if (b != null) _summary(b, true),
      if (a != null && b != null && a.brake != b.brake)
        const Text('Different brake loads · compare with care.', style: _note),
    ]);
  }
}

// Round outwards to a 1/2/5 step and always leave room for a flat trace.
class _Axis {
  _Axis(double min, double max, int target, double floor) {
    final raw = math.max(floor, (max - min) / target);
    final scale = math.pow(10, (math.log(raw) / math.ln10).floor()).toDouble();
    step = [1, 2, 5, 10].firstWhere((n) => n * scale >= raw, orElse: () => 10) * scale;
    lo = (min / step).floor() * step;
    hi = (max / step).ceil() * step;
    if (hi <= lo) {
      lo -= step;
      hi += step;
    }
  }
  late double lo, hi, step;
  double get span => hi - lo;
  double fraction(double v) => (v - lo) / span;
}

Paint _line(bool saved) => Paint()
  ..style = PaintingStyle.stroke
  ..strokeWidth = 2
  ..strokeJoin = StrokeJoin.round
  ..strokeCap = StrokeCap.round
  ..color = saved ? _orange : _blue;

class _LineKey extends CustomPainter {
  const _LineKey(this.saved);
  final bool saved;

  @override
  void paint(Canvas canvas, Size size) {
    final paint = _line(saved);
    canvas.drawLine(const Offset(1, 6), Offset(saved ? 9 : 23, 6), paint);
    if (saved) canvas.drawLine(const Offset(15, 6), const Offset(23, 6), paint);
  }

  @override
  bool shouldRepaint(_LineKey old) => old.saved != saved;
}

class _Plot extends CustomPainter {
  _Plot(this.rect, this.x, this.y, this.a, this.b, this.cursor, this.pa, this.pb);
  final Rect rect;
  final _Axis x, y;
  final List<_Point> a, b;
  final double cursor;
  final _Point? pa, pb;

  double dx(double rpm) => rect.left + x.fraction(rpm) * rect.width;
  double dy(double v) => rect.bottom - y.fraction(v) * rect.height;
  Offset pos(_Point p) => Offset(dx(p.rpm), dy(p.value));

  @override
  void paint(Canvas canvas, Size size) {
    if (rect.width < 1) return;
    final grid = Paint()..color = InkTone.key;
    void label(String text, double right, double centerY) {
      final tp = TextPainter(
        textDirection: TextDirection.ltr,
        text: TextSpan(text: text, style: _note.copyWith(fontSize: 11, fontFeatures: digits)),
      )..layout();
      tp.paint(canvas, Offset(right - tp.width, centerY - tp.height / 2));
      tp.dispose();
    }

    for (var i = 0; i <= (y.span / y.step).round(); i++) {
      final v = y.lo + i * y.step;
      final top = dy(v);
      canvas.drawLine(Offset(rect.left, top), Offset(rect.right, top), grid);
      final digits = y.step >= 1 ? 0 : y.step >= .1 ? 1 : 2;
      label(v.toStringAsFixed(digits), rect.left - 8, top);
    }
    for (final v in [x.lo, x.hi]) {
      canvas.drawLine(Offset(dx(v), rect.top), Offset(dx(v), rect.bottom), grid);
      label('${v.round()}', dx(v) + 10, rect.bottom + 18);
    }
    label('rpm', rect.center.dx + 10, rect.bottom + 18);
    canvas.drawLine(Offset(dx(cursor), rect.top), Offset(dx(cursor), rect.bottom),
        Paint()..color = InkTone.muted);

    void trace(List<_Point> points, bool saved) {
      if (points.isEmpty) return;
      final start = pos(points.first);
      final path = Path()..moveTo(start.dx, start.dy);
      for (final p in points.skip(1)) {
        path.lineTo(dx(p.rpm), dy(p.value));
      }
      final paint = _line(saved);
      if (saved) {
        for (final m in path.computeMetrics()) {
          for (double i = 0; i < m.length; i += 12) {
            canvas.drawPath(m.extractPath(i, i + 6), paint);
          }
        }
      } else {
        canvas.drawPath(path, paint);
      }
    }

    void marker(_Point p, bool saved) {
      final center = pos(p);
      canvas.drawCircle(center, 6, Paint()..color = InkTone.bed);
      canvas.drawCircle(center, 4, Paint()..color = saved ? _orange : _blue);
    }

    trace(a, false);
    trace(b, true);
    // Reserve a right gutter for the run IDs. Split colliding endpoints
    // with short leaders instead of placing text over either curve.
    final endA = a.isEmpty ? null : a.reduce((p, q) => p.rpm > q.rpm ? p : q);
    final endB = b.isEmpty ? null : b.reduce((p, q) => p.rpm > q.rpm ? p : q);
    final split = endA != null && endB != null && (dy(endA.value) - dy(endB.value)).abs() < 16;
    void end(_Point p, bool saved) {
      final offset = split ? ((endA.value >= endB.value) == saved ? 9.0 : -9.0) : 0.0;
      final top = dy(p.value) + offset;
      canvas.drawLine(pos(p), Offset(rect.right + 7, top), Paint()..color = InkTone.edge);
      marker(p, saved);
      label(saved ? 'B' : 'A', rect.right + 19, top);
    }
    if (endA != null) end(endA, false);
    if (endB != null) end(endB, true);
    if (pa != null) marker(pa!, false);
    if (pb != null) marker(pb!, true);
  }

  @override
  bool shouldRepaint(_Plot old) => rect != old.rect || cursor != old.cursor ||
      y.step != old.y.step || !listEquals(a, old.a) || !listEquals(b, old.b);
}
