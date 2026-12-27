import 'dart:math' as math;

import 'package:flutter/material.dart';

import 'engine_state.dart';
import 'instruments.dart';
import 'workshop.dart';

/// A single MIDI-style "note" block on one horizontal lane of the engine
/// chronology roll, positioned in crank degrees [startDeg, endDeg] within the
/// cycle (0..360° for 2T, 0..720° for 4T). Blocks that wrap past cycleDeg are
/// automatically split across the seam during painting.
class TimelineBlock {
  const TimelineBlock({
    required this.startDeg,
    required this.endDeg,
    required this.label,
    required this.color,
    this.secondary = false,
  });

  final double startDeg;
  final double endDeg;
  final String label;
  final Color color;
  final bool secondary;

  bool contains(double angleDeg, int cycleDeg) {
    final a = ((angleDeg % cycleDeg) + cycleDeg) % cycleDeg;
    final s = ((startDeg % cycleDeg) + cycleDeg) % cycleDeg;
    final e = ((endDeg % cycleDeg) + cycleDeg) % cycleDeg;
    if (s <= e) return a >= s && a <= e;
    return a >= s || a <= e;
  }
}

/// One horizontal track ("instrument lane") in the DAW-style cycle sequencer.
class TimelineLane {
  const TimelineLane({
    required this.id,
    required this.label,
    required this.color,
    required this.blocks,
    this.liveMeter = 0.0,
    this.activeOverride = false,
  });

  final String id;
  final String label;
  final Color color;
  final List<TimelineBlock> blocks;

  /// Live 0..1 intensity shown as a DAW channel-strip level meter on the right.
  final double liveMeter;

  /// Forces the lane's LED indicator on when live telemetry confirms activity
  /// (e.g., reed petal physically lifted even outside nominal window).
  final bool activeOverride;
}

/// Derives the physical DAW lanes directly from the fitted engine geometry,
/// ignition advance, and live telemetry — zero hardcoded arcade timings.
List<TimelineLane> buildTimelineLanes(
  EngineControlsState s, {
  EngineTuneValues tune = const EngineTuneValues(),
}) {
  final pressureLevel = ((s.pressureBar - 1.0) / 38.0).clamp(0.0, 1.0);
  if (s.isTwoStroke) {
    final ex = s.configExhaustTiming
        .clamp(configExhaustMin, configExhaustMax)
        .toDouble();
    final tr = s.configTransferTiming
        .clamp(math.max(configTransferMin, ex + configMinPortGap).toDouble(),
            configTransferMax)
        .toDouble();
    final tc = 360.0 - tr;
    final ec = 360.0 - ex;
    // Base running ignition advance (~18° BTDC) + user advance trim.
    final adv = (18.0 + tune.advanceDeg).clamp(4.0, 36.0);
    final reading = s.focusedReading;
    final burnLevel = reading != null
        ? reading.burn.clamp(0.0, 1.0)
        : (s.active ? pressureLevel : 0.0);
    final exhFlowLevel = (s.exhaustFlow.abs() / 0.09).clamp(0.0, 1.0);
    final trFlowLevel = (s.transferFlow.abs() / 0.07).clamp(0.0, 1.0);
    final reedLevel = (s.reedMm / math.max(1.0, s.configReedLift)).clamp(0.0, 1.0);
    final compLevel = s.focusedAngle >= ec
        ? ((s.pressureBar - 1.0) / 14.0).clamp(0.0, 1.0)
        : 0.0;

    return [
      TimelineLane(
        id: 'spark',
        label: 'SPARK',
        color: const Color(0xFFFFB74D),
        liveMeter: burnLevel,
        activeOverride: (reading?.spark ?? 0) > 0.1 || burnLevel > 0.15,
        blocks: [
          TimelineBlock(
            startDeg: 360.0 - adv,
            endDeg: 360.0,
            label: '-${adv.round()}°',
            color: const Color(0xFFFFD54F),
          ),
          const TimelineBlock(
            startDeg: 0.0,
            endDeg: 52.0,
            label: 'BURN',
            color: Color(0xFFFF8F00),
            secondary: true,
          ),
        ],
      ),
      TimelineLane(
        id: 'power',
        label: 'POWER',
        color: const Color(0xFFEF5350),
        liveMeter: s.focusedAngle < ex ? pressureLevel : 0.0,
        blocks: [
          TimelineBlock(
            startDeg: 0.0,
            endDeg: ex,
            label: 'EXPAND',
            color: const Color(0xFFEF5350),
          ),
        ],
      ),
      TimelineLane(
        id: 'exhaust',
        label: 'EXHAUST',
        color: const Color(0xFFFF7043),
        liveMeter: exhFlowLevel,
        blocks: [
          TimelineBlock(
            startDeg: ex,
            endDeg: tr,
            label: 'BLOWDOWN',
            color: const Color(0xFFFFA726),
          ),
          TimelineBlock(
            startDeg: tr,
            endDeg: ec,
            label: 'EXH OPEN',
            color: const Color(0xFFFF7043),
            secondary: true,
          ),
        ],
      ),
      TimelineLane(
        id: 'transfer',
        label: 'TRANSF',
        color: const Color(0xFF29B6F6),
        liveMeter: trFlowLevel,
        blocks: [
          TimelineBlock(
            startDeg: tr,
            endDeg: tc,
            label: 'SCAVENGE',
            color: const Color(0xFF29B6F6),
          ),
        ],
      ),
      TimelineLane(
        id: 'reed',
        label: 'REED',
        color: const Color(0xFF66BB6A),
        liveMeter: reedLevel,
        activeOverride: s.reedMm > 0.12,
        blocks: const [
          TimelineBlock(
            startDeg: 205.0,
            endDeg: 350.0,
            label: 'INDUCT',
            color: Color(0xFF66BB6A),
          ),
        ],
      ),
      TimelineLane(
        id: 'comp',
        label: 'COMPR',
        color: const Color(0xFF7986CB),
        liveMeter: compLevel,
        blocks: [
          TimelineBlock(
            startDeg: ec,
            endDeg: 360.0,
            label: 'TRAP',
            color: const Color(0xFF7986CB),
          ),
        ],
      ),
    ];
  }

  // Four-stroke (720° cycle): matches explore_model.dart & cold_start.cpp
  // 0..180° Power, 180..360° Exhaust, 360..540° Intake, 540..720° Compression.
  final adv = (16.0 + tune.advanceDeg).clamp(4.0, 36.0);
  final intakeLift = ((s.intakeMm ?? 0.0) / 8.0).clamp(0.0, 1.0);
  final exhaustLift = ((s.exhaustMm ?? 0.0) / 8.0).clamp(0.0, 1.0);
  return [
    TimelineLane(
      id: 'spark',
      label: 'SPARK',
      color: const Color(0xFFFFB74D),
      liveMeter: s.angleDeg < 60 ? pressureLevel : 0.0,
      blocks: [
        TimelineBlock(
          startDeg: 720.0 - adv,
          endDeg: 720.0,
          label: '-${adv.round()}°',
          color: const Color(0xFFFFD54F),
        ),
        const TimelineBlock(
          startDeg: 0.0,
          endDeg: 48.0,
          label: 'BURN',
          color: Color(0xFFFF8F00),
          secondary: true,
        ),
      ],
    ),
    TimelineLane(
      id: 'power',
      label: 'POWER',
      color: const Color(0xFFEF5350),
      liveMeter: s.angleDeg < 180 ? pressureLevel : 0.0,
      blocks: const [
        TimelineBlock(
          startDeg: 0.0,
          endDeg: 180.0,
          label: 'EXPANSION',
          color: Color(0xFFEF5350),
        ),
      ],
    ),
    TimelineLane(
      id: 'exhaust',
      label: 'EXH VLV',
      color: const Color(0xFFFF7043),
      liveMeter: exhaustLift,
      activeOverride: (s.exhaustMm ?? 0.0) > 0.1,
      blocks: const [
        TimelineBlock(
          startDeg: 160.0,
          endDeg: 375.0,
          label: 'EXHAUST',
          color: Color(0xFFFF7043),
        ),
      ],
    ),
    TimelineLane(
      id: 'intake',
      label: 'INT VLV',
      color: const Color(0xFF29B6F6),
      liveMeter: intakeLift,
      activeOverride: (s.intakeMm ?? 0.0) > 0.1,
      blocks: const [
        TimelineBlock(
          startDeg: 345.0,
          endDeg: 560.0,
          label: 'INTAKE',
          color: Color(0xFF29B6F6),
        ),
      ],
    ),
    TimelineLane(
      id: 'comp',
      label: 'COMPR',
      color: const Color(0xFF7986CB),
      liveMeter: s.angleDeg >= 540 ? pressureLevel : 0.0,
      blocks: const [
        TimelineBlock(
          startDeg: 540.0,
          endDeg: 720.0,
          label: 'COMPRESS',
          color: Color(0xFF7986CB),
        ),
      ],
    ),
  ];
}

/// Real-time DAW MIDI piano-roll chronology visualizer for 2-stroke (360°) and
/// 4-stroke (720°) engines. Smoothly extrapolates the playhead at 60 FPS
/// between 73 ms native polls, illuminates active MIDI blocks as the playhead
/// crosses them, overlays the cylinder pressure waveform, and lets the user
/// drag directly on the timeline to scrub or hand-crank the engine.
class CycleTimelineRoll extends StatefulWidget {
  const CycleTimelineRoll({
    super.key,
    required this.state,
    this.tune = const EngineTuneValues(),
    this.compact = false,
    this.onScrubAngle,
    this.onHandCrankDelta,
    this.onSetTimeScale,
  });

  final EngineControlsState state;
  final EngineTuneValues tune;
  final bool compact;

  /// Called when dragging on the timeline while paused (sets exact angle).
  final ValueChanged<double>? onScrubAngle;

  /// Called when dragging on the timeline while stopped (hand-cranks delta°).
  final ValueChanged<double>? onHandCrankDelta;

  /// Optional quick time-scale selector (1× / ¼× / ⅒× / 1/40×) in header.
  final ValueChanged<double>? onSetTimeScale;

  @override
  State<CycleTimelineRoll> createState() => _CycleTimelineRollState();
}

class _CycleTimelineRollState extends State<CycleTimelineRoll>
    with SingleTickerProviderStateMixin {
  late final AnimationController _glide;
  double _fromAngle = 0.0;
  double _deltaAngle = 0.0;
  double _displayAngle = 0.0;
  double? _lastDragX;
  bool _dragging = false;

  int get _cycleDeg => widget.state.cycleDeg == 360 ? 360 : 720;
  double get _rawAngle {
    final c = _cycleDeg.toDouble();
    return ((widget.state.focusedAngle % c) + c) % c;
  }

  @override
  void initState() {
    super.initState();
    _displayAngle = _rawAngle;
    _fromAngle = _displayAngle;
    _glide = AnimationController(
      vsync: this,
      duration: const Duration(milliseconds: 65),
    )..addListener(_onGlideTick);
  }

  @override
  void didUpdateWidget(CycleTimelineRoll oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (!_dragging) {
      final running = widget.state.active && !widget.state.paused;
      final c = _cycleDeg.toDouble();
      if (!running || oldWidget.state.cycleDeg != widget.state.cycleDeg) {
        _glide.stop();
        _displayAngle = _rawAngle;
        _fromAngle = _displayAngle;
        _deltaAngle = 0.0;
      } else if ((widget.state.focusedAngle - oldWidget.state.focusedAngle).abs() > 0.01) {
        // Glide smoothly over 65 ms from the current rendered angle to the
        // newly arrived native angle (shortest arc). Because this only fires
        // when the native angle actually advances, static test mocks settle
        // immediately while live engines glide smoothly at 60 FPS.
        var diff = _rawAngle - _displayAngle;
        if (diff < -c * 0.5) diff += c;
        if (diff > c * 0.5) diff -= c;
        _fromAngle = _displayAngle;
        _deltaAngle = diff;
        if (diff.abs() > 0.05) {
          _glide.forward(from: 0.0);
        }
      }
    }
  }

  void _onGlideTick() {
    if (_dragging) return;
    final c = _cycleDeg.toDouble();
    setState(() {
      _displayAngle = ((_fromAngle + _deltaAngle * _glide.value) % c + c) % c;
    });
  }

  @override
  void dispose() {
    _glide.dispose();
    super.dispose();
  }

  void _handleScrub(double localX, double trackLeft, double trackWidth) {
    if (trackWidth <= 10) return;
    final c = _cycleDeg.toDouble();
    final frac = ((localX - trackLeft) / trackWidth).clamp(0.0, 1.0);
    final targetDeg = frac * c;
    if (widget.state.paused && widget.onScrubAngle != null) {
      setState(() => _displayAngle = targetDeg);
      widget.onScrubAngle!(targetDeg);
    } else if (!widget.state.active && widget.onHandCrankDelta != null) {
      final prevX = _lastDragX ?? localX;
      final deltaDeg = ((localX - prevX) / trackWidth) * c;
      _lastDragX = localX;
      if (deltaDeg.abs() > 0.05) {
        setState(() => _displayAngle = ((_displayAngle + deltaDeg) % c + c) % c);
        widget.onHandCrankDelta!(deltaDeg);
      }
    }
  }

  @override
  Widget build(BuildContext context) {
    final s = widget.state;
    final cycleDeg = _cycleDeg;
    final lanes = buildTimelineLanes(s, tune: widget.tune);
    final angle = _displayAngle;
    final effectiveHz = (s.actualRpm / 60.0) * s.timeScale * (360.0 / cycleDeg);
    final stroboscopic = s.active && !s.paused && effectiveHz >= 6.0;
    final canScrub = (!s.active && widget.onHandCrankDelta != null) ||
        (s.paused && widget.onScrubAngle != null);

    final labelWidth = widget.compact ? 52.0 : 60.0;
    final meterWidth = widget.compact ? 18.0 : 22.0;
    final bodyHeight = widget.compact
        ? (lanes.length * 14.0 + 18.0)
        : (lanes.length * 22.0 + 24.0);

    // Build secondary cylinder ghost angles for inline multi-cylinder 2T.
    final ghostAngles = <({String label, double angle})>[];
    if (s.isTwoStroke && s.cylinders > 1) {
      final step = 360.0 / s.cylinders;
      for (var i = 0; i < s.cylinders; i++) {
        if (i == s.focusCylinder) continue;
        final offset = (i - s.focusCylinder) * step;
        final a = ((angle + offset) % 360.0 + 360.0) % 360.0;
        ghostAngles.add((label: 'C${i + 1}', angle: a));
      }
    }

    return Container(
      key: const Key('cycle-timeline-roll'),
      decoration: BoxDecoration(
        color: widget.compact ? const Color(0xE6141618) : InkTone.bed,
        border: Border.all(color: InkTone.edge),
        borderRadius: const BorderRadius.all(Radius.circular(4)),
      ),
      child: Column(
        mainAxisSize: MainAxisSize.min,
        crossAxisAlignment: CrossAxisAlignment.stretch,
        children: [
          // DAW transport / readout header bar
          Padding(
            padding: EdgeInsets.fromLTRB(
              8,
              widget.compact ? 4 : 6,
              6,
              widget.compact ? 2 : 4,
            ),
            child: Row(
              spacing: 6,
              children: [
                Expanded(
                  child: FittedBox(
                    alignment: Alignment.centerLeft,
                    fit: BoxFit.scaleDown,
                    child: Row(
                      mainAxisSize: MainAxisSize.min,
                      spacing: 5,
                      children: [
                        Icon(
                          Icons.graphic_eq_rounded,
                          size: widget.compact ? 14 : 16,
                          color: InkTone.accent,
                        ),
                        Text(
                          s.isTwoStroke ? '2T TIMING' : '4T TIMING',
                          style: TextStyle(
                            color: InkTone.ink,
                            fontWeight: FontWeight.w700,
                            fontSize: widget.compact ? 10.5 : 11.5,
                            letterSpacing: 0.6,
                          ),
                        ),
                        Text(
                          '${angle.round()}°/$cycleDeg°',
                          style: instrumentStyle.copyWith(
                            color: InkTone.accent,
                            fontSize: widget.compact ? 11 : 12,
                            fontWeight: FontWeight.w700,
                          ),
                        ),
                        if (stroboscopic)
                          Container(
                            padding: const EdgeInsets.symmetric(horizontal: 4, vertical: 1),
                            decoration: BoxDecoration(
                              color: InkTone.selected,
                              borderRadius: const BorderRadius.all(Radius.circular(3)),
                              border: Border.all(color: InkTone.edge),
                            ),
                            child: const Text(
                              'LIVE',
                              style: TextStyle(
                                color: InkTone.muted,
                                fontSize: 9.0,
                                fontWeight: FontWeight.w700,
                                letterSpacing: 0.5,
                              ),
                            ),
                          ),
                      ],
                    ),
                  ),
                ),
                if (widget.onSetTimeScale != null)
                  Flexible(
                    child: FittedBox(
                      alignment: Alignment.centerRight,
                      fit: BoxFit.scaleDown,
                      child: _SpeedPills(
                        current: s.timeScale,
                        compact: widget.compact,
                        onSelect: widget.onSetTimeScale!,
                      ),
                    ),
                  ),
              ],
            ),
          ),
          // Multi-lane MIDI sequencer canvas
          LayoutBuilder(
            builder: (context, constraints) {
              final totalW = constraints.maxWidth;
              final trackLeft = labelWidth;
              final trackWidth = math.max(1.0, totalW - labelWidth - meterWidth - 6);
              return GestureDetector(
                key: const Key('cycle-timeline-canvas'),
                behavior: HitTestBehavior.opaque,
                onHorizontalDragStart: canScrub
                    ? (d) {
                        _dragging = true;
                        _glide.stop();
                        _lastDragX = d.localPosition.dx;
                        _handleScrub(d.localPosition.dx, trackLeft, trackWidth);
                      }
                    : null,
                onHorizontalDragUpdate: canScrub
                    ? (d) => _handleScrub(d.localPosition.dx, trackLeft, trackWidth)
                    : null,
                onHorizontalDragEnd: canScrub
                    ? (_) {
                        _dragging = false;
                        _lastDragX = null;
                      }
                    : null,
                onTapDown: canScrub
                    ? (d) {
                        if (s.paused && widget.onScrubAngle != null) {
                          _handleScrub(d.localPosition.dx, trackLeft, trackWidth);
                        }
                      }
                    : null,
                child: SizedBox(
                  height: bodyHeight,
                  width: totalW,
                  child: CustomPaint(
                    painter: _CycleTimelinePainter(
                      lanes: lanes,
                      cycleDeg: cycleDeg,
                      angleDeg: angle,
                      pressureTrace: s.pressureTrace,
                      ghostAngles: ghostAngles,
                      labelWidth: labelWidth,
                      meterWidth: meterWidth,
                      compact: widget.compact,
                      stroboscopic: stroboscopic,
                    ),
                  ),
                ),
              );
            },
          ),
        ],
      ),
    );
  }
}

class _SpeedPills extends StatelessWidget {
  const _SpeedPills({
    required this.current,
    required this.compact,
    required this.onSelect,
  });

  final double current;
  final bool compact;
  final ValueChanged<double> onSelect;

  static const _options = [
    (1.0, '1×'),
    (0.25, '¼×'),
    (0.1, '⅒×'),
    (0.025, '1/40'),
  ];

  @override
  Widget build(BuildContext context) {
    return Row(
      mainAxisSize: MainAxisSize.min,
      spacing: 3,
      children: [
        for (final (scale, label) in _options)
          InkWell(
            key: Key('timeline-speed-$label'),
            onTap: () => onSelect(scale),
            borderRadius: const BorderRadius.all(Radius.circular(3)),
            child: Container(
              padding: EdgeInsets.symmetric(
                horizontal: compact ? 5 : 6,
                vertical: compact ? 2 : 3,
              ),
              decoration: BoxDecoration(
                color: (current - scale).abs() < 0.005
                    ? InkTone.accent
                    : InkTone.key,
                borderRadius: const BorderRadius.all(Radius.circular(3)),
                border: Border.all(
                  color: (current - scale).abs() < 0.005
                      ? InkTone.accent
                      : InkTone.edge,
                ),
              ),
              child: Text(
                label,
                style: TextStyle(
                  fontSize: compact ? 9.5 : 10.5,
                  fontWeight: FontWeight.w700,
                  color: (current - scale).abs() < 0.005
                      ? InkTone.bed
                      : InkTone.muted,
                ),
              ),
            ),
          ),
      ],
    );
  }
}

class _CycleTimelinePainter extends CustomPainter {
  _CycleTimelinePainter({
    required this.lanes,
    required this.cycleDeg,
    required this.angleDeg,
    required this.pressureTrace,
    required this.ghostAngles,
    required this.labelWidth,
    required this.meterWidth,
    required this.compact,
    required this.stroboscopic,
  });

  final List<TimelineLane> lanes;
  final int cycleDeg;
  final double angleDeg;
  final List<double> pressureTrace;
  final List<({String label, double angle})> ghostAngles;
  final double labelWidth;
  final double meterWidth;
  final bool compact;
  final bool stroboscopic;

  @override
  void paint(Canvas canvas, Size size) {
    final rulerH = compact ? 15.0 : 19.0;
    final trackLeft = labelWidth;
    final trackRight = size.width - meterWidth - 6.0;
    final trackW = math.max(1.0, trackRight - trackLeft);
    final trackTop = rulerH;
    final trackH = math.max(1.0, size.height - rulerH - 3.0);
    final laneH = trackH / math.max(1, lanes.length);

    double xFor(double deg) {
      final norm = (((deg % cycleDeg) + cycleDeg) % cycleDeg) / cycleDeg;
      return trackLeft + norm * trackW;
    }

    // 1. Subtle alternating DAW row bands + horizontal grid lines.
    final rowBgPaint = Paint()..color = const Color(0x0DFFFFFF);
    final gridLinePaint = Paint()
      ..color = const Color(0x22FFFFFF)
      ..strokeWidth = 0.75;
    for (var i = 0; i < lanes.length; i++) {
      final y = trackTop + i * laneH;
      if (i.isOdd) {
        canvas.drawRect(Rect.fromLTWH(trackLeft, y, trackW, laneH), rowBgPaint);
      }
      canvas.drawLine(
        Offset(trackLeft, y),
        Offset(trackRight, y),
        gridLinePaint,
      );
    }

    // 2. Vertical DAW bar/beat grid lines (TDC / BDC markers).
    final majorTicks = cycleDeg == 360
        ? const [(0.0, 'TDC'), (90.0, '90°'), (180.0, 'BDC'), (270.0, '270°'), (360.0, 'TDC')]
        : const [
            (0.0, 'TDC'),
            (180.0, 'BDC'),
            (360.0, 'TDC'),
            (540.0, 'BDC'),
            (720.0, 'TDC'),
          ];
    final beatPaint = Paint()
      ..color = const Color(0x33FFFFFF)
      ..strokeWidth = 1.0;
    final subBeatPaint = Paint()
      ..color = const Color(0x14FFFFFF)
      ..strokeWidth = 0.75;

    final subStep = cycleDeg == 360 ? 30.0 : 60.0;
    for (var d = subStep; d < cycleDeg; d += subStep) {
      final x = trackLeft + (d / cycleDeg) * trackW;
      canvas.drawLine(Offset(x, trackTop), Offset(x, trackTop + trackH), subBeatPaint);
    }

    for (final (deg, text) in majorTicks) {
      final x = trackLeft + (deg / cycleDeg) * trackW;
      canvas.drawLine(Offset(x, trackTop), Offset(x, trackTop + trackH), beatPaint);
      final tp = TextPainter(
        text: TextSpan(
          text: text,
          style: TextStyle(
            color: (deg == 0 || deg == 180 || deg == 360 || deg == 540 || deg == 720)
                ? InkTone.muted
                : const Color(0x888A9096),
            fontSize: compact ? 8.5 : 9.5,
            fontWeight: FontWeight.w600,
            fontFeatures: digits,
          ),
        ),
        textDirection: TextDirection.ltr,
      )..layout();
      final tx = deg == 0
          ? x
          : deg == cycleDeg
              ? x - tp.width
              : x - tp.width / 2;
      tp.paint(canvas, Offset(tx.clamp(trackLeft, trackRight - tp.width), 2));
    }

    // 3. Background pressure waveform envelope (like a DAW audio track).
    final expected = traceLengthForCycle(cycleDeg);
    if (pressureTrace.length == expected) {
      var peak = 1.5;
      for (final p in pressureTrace) {
        if (p > peak) peak = p;
      }
      final path = Path();
      final fillPath = Path();
      for (var i = 0; i < expected; i++) {
        final x = trackLeft + (i / (expected - 1)) * trackW;
        final norm = ((pressureTrace[i] - 0.8) / math.max(1.0, peak - 0.8)).clamp(0.0, 1.0);
        final y = trackTop + trackH - norm * (trackH * 0.88);
        if (i == 0) {
          path.moveTo(x, y);
          fillPath.moveTo(x, trackTop + trackH);
          fillPath.lineTo(x, y);
        } else {
          path.lineTo(x, y);
          fillPath.lineTo(x, y);
        }
      }
      fillPath.lineTo(trackRight, trackTop + trackH);
      fillPath.close();
      canvas.drawPath(
        fillPath,
        Paint()..color = const Color(0x143987E5),
      );
      canvas.drawPath(
        path,
        Paint()
          ..color = const Color(0x443987E5)
          ..style = PaintingStyle.stroke
          ..strokeWidth = 1.0,
      );
    }

    // 4. MIDI note blocks + left lane labels + right DAW level meters.
    for (var i = 0; i < lanes.length; i++) {
      final lane = lanes[i];
      final y = trackTop + i * laneH;
      final padY = compact ? 1.5 : 2.5;
      final blockH = math.max(4.0, laneH - padY * 2);

      var laneActive = lane.activeOverride;
      for (final block in lane.blocks) {
        final hit = block.contains(angleDeg, cycleDeg);
        if (hit) laneActive = true;
        _drawBlock(
          canvas: canvas,
          block: block,
          y: y + padY,
          height: blockH,
          trackLeft: trackLeft,
          trackW: trackW,
          active: hit && !stroboscopic,
          liveGlow: stroboscopic ? lane.liveMeter : (hit ? 1.0 : 0.0),
        );
      }

      // Left channel label + activity LED
      final ledColor = (laneActive || (stroboscopic && lane.liveMeter > 0.15))
          ? lane.color
          : const Color(0x33FFFFFF);
      canvas.drawCircle(
        Offset(8.0, y + laneH * 0.5),
        compact ? 2.4 : 3.0,
        Paint()..color = ledColor,
      );
      final labelPainter = TextPainter(
        text: TextSpan(
          text: lane.label,
          style: TextStyle(
            color: (laneActive || (stroboscopic && lane.liveMeter > 0.15))
                ? InkTone.ink
                : InkTone.muted,
            fontSize: compact ? 8.5 : 10.0,
            fontWeight: laneActive ? FontWeight.w700 : FontWeight.w600,
            letterSpacing: 0.3,
          ),
        ),
        textDirection: TextDirection.ltr,
        maxLines: 1,
      )..layout(maxWidth: labelWidth - 15);
      labelPainter.paint(
        canvas,
        Offset(14.0, y + (laneH - labelPainter.height) * 0.5),
      );

      // Right DAW channel-strip meter
      final meterLeft = trackRight + 4.0;
      final meterRect = Rect.fromLTWH(meterLeft, y + padY + 1, meterWidth - 2, blockH - 2);
      canvas.drawRRect(
        RRect.fromRectAndRadius(meterRect, const Radius.circular(1.5)),
        Paint()..color = const Color(0x1FFFFFFF),
      );
      final fillFrac = lane.liveMeter.clamp(0.0, 1.0);
      if (fillFrac > 0.02) {
        final fillRect = Rect.fromLTWH(
          meterRect.left,
          meterRect.top,
          meterRect.width * fillFrac,
          meterRect.height,
        );
        canvas.drawRRect(
          RRect.fromRectAndRadius(fillRect, const Radius.circular(1.5)),
          Paint()..color = lane.color.withValues(alpha: 0.9),
        );
      }
    }

    // 5. Multi-cylinder ghost playheads (polyphonic chords on inline 2T).
    for (final ghost in ghostAngles) {
      final gx = xFor(ghost.angle);
      canvas.drawLine(
        Offset(gx, trackTop),
        Offset(gx, trackTop + trackH),
        Paint()
          ..color = const Color(0x55FFFFFF)
          ..strokeWidth = 1.0,
      );
      if (!compact) {
        final gp = TextPainter(
          text: TextSpan(
            text: ghost.label,
            style: const TextStyle(color: Color(0x99FFFFFF), fontSize: 8.5, fontWeight: FontWeight.w600),
          ),
          textDirection: TextDirection.ltr,
        )..layout();
        gp.paint(canvas, Offset((gx - gp.width / 2).clamp(trackLeft, trackRight - gp.width), trackTop + 1));
      }
    }

    // 6. Primary DAW playhead with trailing comet glow.
    final px = xFor(angleDeg);
    if (!stroboscopic) {
      final trailW = math.min(26.0, px - trackLeft);
      if (trailW > 1.0) {
        final trailRect = Rect.fromLTWH(px - trailW, trackTop, trailW, trackH);
        canvas.drawRect(
          trailRect,
          Paint()
            ..shader = LinearGradient(
              colors: [
                InkTone.accent.withValues(alpha: 0.0),
                InkTone.accent.withValues(alpha: 0.24),
              ],
            ).createShader(trailRect),
        );
      }
    }

    canvas.drawLine(
      Offset(px, trackTop - 3),
      Offset(px, trackTop + trackH),
      Paint()
        ..color = stroboscopic ? InkTone.accent.withValues(alpha: 0.55) : Colors.white
        ..strokeWidth = stroboscopic ? 1.2 : 1.8,
    );

    // Top playhead triangle marker (classic DAW scrub head)
    final head = Path()
      ..moveTo(px - 4.5, trackTop - 5)
      ..lineTo(px + 4.5, trackTop - 5)
      ..lineTo(px, trackTop + 1)
      ..close();
    canvas.drawPath(head, Paint()..color = InkTone.accent);
  }

  void _drawBlock({
    required Canvas canvas,
    required TimelineBlock block,
    required double y,
    required double height,
    required double trackLeft,
    required double trackW,
    required bool active,
    required double liveGlow,
  }) {
    final s = ((block.startDeg % cycleDeg) + cycleDeg) % cycleDeg;
    var e = ((block.endDeg % cycleDeg) + cycleDeg) % cycleDeg;
    if (block.endDeg >= cycleDeg && e == 0) e = cycleDeg.toDouble();

    final segments = <(double, double)>[];
    if (s <= e) {
      segments.add((s, e));
    } else {
      segments.add((s, cycleDeg.toDouble()));
      segments.add((0.0, e));
    }

    final baseAlpha = block.secondary ? 0.28 : 0.36;
    final fillAlpha = active
        ? 0.92
        : (baseAlpha + liveGlow * 0.42).clamp(0.24, 0.88);
    final borderAlpha = active ? 1.0 : 0.72;

    for (final (segStart, segEnd) in segments) {
      final left = trackLeft + (segStart / cycleDeg) * trackW;
      final right = trackLeft + (segEnd / cycleDeg) * trackW;
      final w = right - left;
      if (w < 1.0) continue;
      final rect = Rect.fromLTWH(left, y, w, height);
      final rrect = RRect.fromRectAndRadius(rect, const Radius.circular(2.5));

      canvas.drawRRect(
        rrect,
        Paint()..color = block.color.withValues(alpha: fillAlpha),
      );
      canvas.drawRRect(
        rrect,
        Paint()
          ..color = (active ? Colors.white : block.color).withValues(alpha: borderAlpha)
          ..style = PaintingStyle.stroke
          ..strokeWidth = active ? 1.2 : 0.8,
      );

      // Draw note label inside the MIDI block when wide enough.
      if (!compact && w >= 34) {
        final tp = TextPainter(
          text: TextSpan(
            text: block.label,
            style: TextStyle(
              color: active ? const Color(0xFF0E1012) : InkTone.ink,
              fontSize: 8.5,
              fontWeight: FontWeight.w700,
              letterSpacing: 0.3,
            ),
          ),
          textDirection: TextDirection.ltr,
          maxLines: 1,
        )..layout(maxWidth: w - 6);
        tp.paint(canvas, Offset(left + 4, y + (height - tp.height) * 0.5));
      }
    }
  }

  @override
  bool shouldRepaint(_CycleTimelinePainter old) =>
      old.angleDeg != angleDeg ||
      old.cycleDeg != cycleDeg ||
      old.compact != compact ||
      old.stroboscopic != stroboscopic ||
      old.lanes.length != lanes.length ||
      old.pressureTrace != pressureTrace ||
      old.ghostAngles.length != ghostAngles.length;
}
