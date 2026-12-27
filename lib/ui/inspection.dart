import 'package:flutter/material.dart';

import 'engine_state.dart';
import 'instruments.dart';

class SectionTitle extends StatelessWidget {
  const SectionTitle(this.title, {super.key});
  final String title;

  @override
  Widget build(BuildContext context) {
    return Padding(
      padding: const EdgeInsets.only(top: 12, bottom: 6),
      child: Semantics(
        header: true,
        child: Text(
          title,
          style: const TextStyle(fontWeight: FontWeight.w700, fontSize: 15, color: InkTone.ink),
        ),
      ),
    );
  }
}

String _reading(double? value, int digits, String unit) =>
    value == null ? '—' : '${value.toStringAsFixed(digits)} $unit';

String _trim(double value, [int digits = 2]) {
  final text = value.toStringAsFixed(digits);
  return text.contains('.') ? text.replaceFirst(RegExp(r'\.?0+$'), '') : text;
}

String _mm(double value) => _trim(value, 2);

String _window(double area) =>
    area <= 0.05 ? 'Closed' : '${area.toStringAsFixed(1)} mm² open';

String pistonDirection(num degrees, int cycleDeg) {
  final angle = ((degrees % cycleDeg) + cycleDeg) % cycleDeg;
  if (cycleDeg == 360) {
    return angle < 180
        ? 'Down · power / exhaust'
        : 'Up · transfer / compression';
  }
  if (angle < 180) return 'Down · intake';
  if (angle < 360) return 'Up · compression';
  if (angle < 540) return 'Down · power';
  return 'Up · exhaust';
}

String _signedFlow(double kgPerSecond) {
  final g = kgPerSecond * 1000;
  final sign = g > 0 ? '+' : '';
  return '$sign${g.toStringAsFixed(2)} g/s';
}

class Readings extends StatelessWidget {
  const Readings(this.values, {super.key});
  final Map<String, String> values;

  @override
  Widget build(BuildContext context) {
    return Column(
      children: [
        for (final entry in values.entries)
          Padding(
            padding: const EdgeInsets.symmetric(vertical: 3),
            child: Row(
              spacing: 8,
              children: [
                Expanded(
                  child: Text(entry.key, style: const TextStyle(color: InkTone.muted)),
                ),
                Flexible(
                  child: Text(
                    entry.value,
                    textAlign: TextAlign.right,
                    style: const TextStyle(
                      fontWeight: FontWeight.w600,
                      fontFeatures: [FontFeature.tabularFigures()],
                    ),
                  ),
                ),
              ],
            ),
          ),
      ],
    );
  }
}

class Geometry extends StatelessWidget {
  const Geometry({super.key, required this.state});
  final EngineControlsState state;

  @override
  Widget build(BuildContext context) {
    if (!state.isTwoStroke) {
      return Readings({
        'Volume': _reading(state.volumeCc, 2, 'cc'),
        'Intake lift': _reading(state.intakeMm, 2, 'mm'),
        'Exhaust lift': _reading(state.exhaustMm, 2, 'mm'),
      });
    }
    return Readings({
      'Volume': _reading(state.volumeCc, 2, 'cc'),
      'Crankcase volume': _reading(state.caseCc, 2, 'cc'),
      'Piston': pistonDirection(state.angleDeg, state.cycleDeg),
      'Exhaust window': _window(state.exhaustAreaMm2),
      'Transfer window': _window(state.transferAreaMm2),
    });
  }
}

class StartReadings extends StatelessWidget {
  const StartReadings({super.key, required this.state});
  final EngineControlsState state;

  @override
  Widget build(BuildContext context) {
    return Readings({
      'Bus voltage': _reading(state.busVolts, 2, 'V'),
      'Starter current': _reading(state.currentAmps, 1, 'A'),
      'Fires / misses': '${state.fires} / ${state.misses}',
      'Reason': state.reasonName,
    });
  }
}

Color healthTone(double value) => value >= 0.6
    ? InkTone.stop
    : value >= 0.25
    ? InkTone.warning
    : InkTone.running;

Color thermalTone(double headTempK) => headTempK > 543.15
    ? InkTone.stop
    : headTempK > 515.0
    ? InkTone.warning
    : headTempK > 330.0
    ? InkTone.running
    : InkTone.accent;

String _percent(double value) => '${(value * 100).round()}%';

class _HealthBar extends StatelessWidget {
  const _HealthBar(this.label, this.value, {this.note});

  final String label;
  final double value;
  final String? note;

  @override
  Widget build(BuildContext context) {
    final clamped = value.clamp(0.0, 1.0).toDouble();
    final text = _percent(clamped);
    return Padding(
      padding: const EdgeInsets.only(bottom: 8),
      child: Semantics(
        label: label,
        value: note == null ? text : '$text, $note',
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.stretch,
          children: [
            Row(
              spacing: 8,
              children: [
                Expanded(child: Text(label, style: const TextStyle(color: InkTone.muted))),
                Text(
                  text,
                  style: const TextStyle(
                    fontWeight: FontWeight.w600,
                    fontFeatures: digits,
                  ),
                ),
              ],
            ),
            const SizedBox(height: 4),
            ClipRRect(
              borderRadius: const BorderRadius.all(Radius.circular(4)),
              child: LinearProgressIndicator(
                value: clamped,
                minHeight: 6,
                backgroundColor: InkTone.key,
                valueColor: AlwaysStoppedAnimation(healthTone(clamped)),
              ),
            ),
            if (note != null)
              Padding(
                padding: const EdgeInsets.only(top: 3),
                child: Text(note!, style: const TextStyle(color: InkTone.muted, fontSize: 12)),
              ),
          ],
        ),
      ),
    );
  }
}

/// Detailed health gauges for the Engine tab.
class HealthPanel extends StatelessWidget {
  const HealthPanel({
    super.key,
    required this.state,
    this.onRebuild,
    this.subject,
    this.rebuildLabel = 'Rebuild engine…',
  });
  final EngineControlsState state;
  final VoidCallback? onRebuild;
  final String? subject;
  final String rebuildLabel;

  @override
  Widget build(BuildContext context) {
    final s = state;
    final tempTone = thermalTone(s.headTempK);
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: [
        SectionTitle('Health${subject == null ? '' : ' · $subject'} · ${s.healthSummary}'),
        Row(
          spacing: 8,
          children: [
            const Expanded(
              child: Text('Head temperature', style: TextStyle(color: InkTone.muted)),
            ),
            Flexible(
              child: Text(
                '${s.headTempK.round()} K',
                textAlign: TextAlign.right,
                style: const TextStyle(fontWeight: FontWeight.w600, fontFeatures: digits),
              ),
            ),
          ],
        ),
        const SizedBox(height: 4),
        ClipRRect(
          borderRadius: const BorderRadius.all(Radius.circular(4)),
          child: LinearProgressIndicator(
            value: ((s.headTempK - 293.15) / (560 - 293.15)).clamp(0.0, 1.0).toDouble(),
            minHeight: 6,
            backgroundColor: InkTone.key,
            valueColor: AlwaysStoppedAnimation(tempTone),
          ),
        ),
        Padding(
          padding: const EdgeInsets.only(top: 3, bottom: 10),
          child: Text(
            '${(s.headTempK - 273.15).round()} °C · ${thermalStatusFor(s.headTempK)}',
            style: TextStyle(color: tempTone, fontSize: 12),
          ),
        ),
        _HealthBar('Ring / bore wear', s.wear),
        _HealthBar('Plug fouling', s.fouling),
        _HealthBar(
          'Knock damage',
          s.knockDamage,
          note: '${s.knocks} knock event${s.knocks == 1 ? '' : 's'} recorded',
        ),
        _HealthBar('Over-rev damage', s.overRevDamage),
        _HealthBar('Heat damage', s.heatDamage),
        const SizedBox(height: 4),
        OutlinedButton.icon(
          style: OutlinedButton.styleFrom(
            minimumSize: const Size(48, 48),
            foregroundColor: InkTone.ink,
            side: const BorderSide(color: InkTone.edge),
            shape: keyShape,
          ),
          onPressed: onRebuild,
          icon: const Icon(Icons.build_outlined, size: 18),
          label: Text(rebuildLabel, style: const TextStyle(fontWeight: FontWeight.w600)),
        ),
        const SizedBox(height: 6),
        const Text(
          'Wear, fouling and damage persist per engine across stops, cold resets '
          'and engine switches until rebuilt. Rebuild keeps the configuration.',
          style: TextStyle(color: InkTone.muted, fontSize: 12),
        ),
      ],
    );
  }
}

/// Compact health readout for the Inspect tab.
class HealthReadings extends StatelessWidget {
  const HealthReadings({super.key, required this.state});
  final EngineControlsState state;

  @override
  Widget build(BuildContext context) {
    final s = state;
    return Readings({
      'Head temperature': '${s.headTempK.round()} K · ${thermalStatusFor(s.headTempK)}',
      'Ring / bore wear': _percent(s.wear),
      'Plug fouling': _percent(s.fouling),
      'Knock events': '${s.knocks}',
      'Knock damage': _percent(s.knockDamage),
      'Over-rev damage': _percent(s.overRevDamage),
      'Heat damage': _percent(s.heatDamage),
    });
  }
}

class PerformanceReadings extends StatelessWidget {
  const PerformanceReadings(this.snapshot, {super.key});
  final Map<Object?, Object?> snapshot;

  static const _keys = [
    'deviceThermal', 'thermalHeadroom', 'physicsMs', 'simBacklogMs',
    'renderScale', 'simRate', 'simLimited',
  ];

  double? _metric(String key) {
    final value = snapshot[key];
    return value is num && value.isFinite && value >= 0 ? value.toDouble() : null;
  }

  @override
  Widget build(BuildContext context) {
    // Older hosts still send engine controls but no performance samples.
    if (!_keys.any(snapshot.containsKey)) return const SizedBox.shrink();
    final thermal = switch (snapshot['deviceThermal']) {
      0 => 'Normal',
      1 => 'Light',
      2 => 'Moderate',
      3 => 'Severe',
      4 => 'Critical',
      5 => 'Emergency',
      6 => 'Shutdown',
      _ => 'Unavailable',
    };
    final headroom = _metric('thermalHeadroom');
    final scale = _metric('renderScale');
    final rate = _metric('simRate');
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: [
        const SectionTitle('Device & simulation'),
        Readings({
          'Device thermal': thermal,
          'Thermal headroom': headroom?.toStringAsFixed(2) ?? 'Unavailable',
          'Physics per batch': _reading(_metric('physicsMs'), 2, 'ms'),
          'Sim backlog': _reading(_metric('simBacklogMs'), 1, 'ms'),
          'Render scale': scale == null ? '—' : _percent(scale),
          'Sim / real time': rate == null ? '—' : '${rate.toStringAsFixed(2)}×',
          'Sim limited': switch (snapshot['simLimited']) {
            true => 'Yes',
            false => 'No',
            _ => '—',
          },
        }),
        Text(
          headroom == null
              ? 'Device heat is separate from the simulated cylinder head temperature.'
              : 'Headroom measures device heat, not simulated cylinder head temperature. '
                  'Higher values mean more heat; 1.0 marks severe throttling.',
          style: const TextStyle(color: InkTone.muted, fontSize: 12),
        ),
      ],
    );
  }
}

class Inspection extends StatelessWidget {
  const Inspection({
    super.key,
    required this.state,
    this.onRebuild,
    this.snapshot,
    this.subject,
    this.showHealth = true,
    this.showPerformance = true,
  });
  final EngineControlsState state;
  final VoidCallback? onRebuild;
  final Map<Object?, Object?>? snapshot;
  final String? subject;
  final bool showHealth, showPerformance;

  Widget _health(EngineControlsState s) => Column(
    crossAxisAlignment: CrossAxisAlignment.stretch,
    children: [
      SectionTitle('Health · ${s.healthSummary}'),
      HealthReadings(state: s),
      if (onRebuild != null)
        Align(
          alignment: Alignment.centerRight,
          child: TextButton.icon(
            onPressed: onRebuild,
            icon: const Icon(Icons.build_outlined, size: 18),
            label: const Text('Rebuild engine…'),
          ),
        ),
    ],
  );

  @override
  Widget build(BuildContext context) {
    final s = state;
    if (s.isTwoStroke) return _twoStroke(s);
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: [
        SectionTitle('${s.paused ? 'Manual pose · Geometry only' : 'Cylinder'}'
            '${subject == null ? '' : ' · $subject'}'),
        Geometry(state: s),
        if (s.paused)
          const Text('Thermodynamics frozen. Resume for live measurements.')
        else ...[
          Readings({
            'Pressure': _reading(s.pressureBar, 2, 'bar abs'),
            'Temp. estimate': _reading(s.temperatureK, 0, 'K'),
            'Actual speed': _reading(s.actualRpm, 0, 'rpm'),
          }),
          const SectionTitle('Electrical & ignition'),
          StartReadings(state: s),
          const SectionTitle('Last complete cycle'),
          Readings({
            'Mean speed': _reading(s.pressureTrace.isEmpty ? null : s.meanRpm, 0, 'rpm'),
            'Peak pressure': _reading(s.pressureTrace.isEmpty ? null : s.peakBar, 2, 'bar abs'),
          }),
        ],
        if (showHealth) _health(s),
        if (showPerformance) if (snapshot case final data?) PerformanceReadings(data),
        const SectionTitle('Nominal geometry'),
        Readings({
          'Bore × stroke': '${_mm(s.boreMm)} × ${_mm(s.strokeMm)} mm',
          'Displacement': '${s.displacementCc.toStringAsFixed(2)} cc',
          'Compression': '${_trim(s.compression)}:1 assumed',
        }),
      ],
    );
  }

  Widget _twoStroke(EngineControlsState s) {
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: [
        SectionTitle('${s.paused ? 'Manual pose · Geometry only' : 'Cylinder & crankcase'}'
            '${subject == null ? '' : ' · $subject'}'),
        Geometry(state: s),
        if (s.paused)
          const Text('Thermodynamics frozen. Resume for live measurements.')
        else ...[
          Readings({
            'Cylinder pressure': _reading(s.pressureBar, 2, 'bar abs'),
            'Crankcase pressure': _reading(s.caseBar, 2, 'bar abs'),
            'Temp. estimate': _reading(s.temperatureK, 0, 'K'),
            'Actual speed': _reading(s.actualRpm, 0, 'rpm'),
          }),
          const SectionTitle('Reed & gas exchange'),
          Readings({
            'Reed lift': _reading(s.reedMm, 2, 'mm'),
            'Reed flow': _signedFlow(s.reedFlow),
            'Transfer flow': _signedFlow(s.transferFlow),
            'Exhaust flow': _signedFlow(s.exhaustFlow),
          }),
          const Text(
            'Flows in g/s. Reed positive into the crankcase; transfer and exhaust '
            'positive into the cylinder (negative when leaving it).',
            style: TextStyle(color: InkTone.muted, fontSize: 12),
          ),
          const SectionTitle('Exhaust pipe & scavenging'),
          Readings({
            'Rev limit': _reading(s.revLimitRpm, 0, 'rpm'),
            'Pipe tuned length': _reading(s.pipeLengthMm, 0, 'mm'),
            'Pipe resonance': _reading(s.pipePeakRpm, 0, 'rpm'),
            'Pipe pressure': _reading(s.pipeBar, 2, 'bar abs'),
            'Return pulse': _reading(s.returnPulseBar, 2, 'bar'),
            'Delivery ratio': _reading(s.deliveryRatio, 2, ''),
            'Trapped charge': _reading(s.trappingPct, 1, '%'),
          }),
          const Text(
            'The pipe is a 1D wave solver coupled to the exhaust port: pressure '
            'pulses travel down the header, expansion chamber and stinger and '
            'return to supercharge or dilute the cylinder.',
            style: TextStyle(color: InkTone.muted, fontSize: 12),
          ),
          const SectionTitle('Electrical & ignition'),
          StartReadings(state: s),
          const SectionTitle('Last complete cycle'),
          Readings({
            'Mean speed': _reading(s.pressureTrace.isEmpty ? null : s.meanRpm, 0, 'rpm'),
            'Peak pressure': _reading(s.pressureTrace.isEmpty ? null : s.peakBar, 2, 'bar abs'),
          }),
        ],
        if (showHealth) _health(s),
        if (showPerformance) if (snapshot case final data?) PerformanceReadings(data),
        SectionTitle(s.configStock ? 'Nominal geometry' : 'Configured geometry'),
        Readings({
          'Bore × stroke': '${_mm(s.boreMm)} × ${_mm(s.strokeMm)} mm',
          'Rod length': '${_mm(s.rodMm)} mm',
          'Displacement': '${s.displacementCc.toStringAsFixed(2)} cc',
          'Full-stroke compression': '${s.compression.toStringAsFixed(2)}:1',
          'Trapped compression': '${s.trappedCompression.toStringAsFixed(2)}:1',
          'Exhaust timing': '${_trim(s.configExhaustTiming, 1)}° ATDC',
          'Transfer timing': '${_trim(s.configTransferTiming, 1)}° ATDC',
          'Reed stop': '${_trim(s.configReedLift, 1)} mm',
          'Rev ceiling': '${s.configValues.cutRpm.round()} rpm at '
              '${_trim(s.configMaxMeanPistonSpeed, 1)} m/s MPS',
          'Tuned pipe': s.configValues.pipeIsAuto
              ? '${s.configValues.resolvedPipeLengthMm.round()} mm (auto)'
              : '${s.configValues.resolvedPipeLengthMm.round()} mm',
        }),
        const Text(
          'Trapped compression uses V(exhaust closure) / V(TDC).',
          style: TextStyle(color: InkTone.muted, fontSize: 12),
        ),
      ],
    );
  }
}
