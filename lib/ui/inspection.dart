import 'package:flutter/material.dart';

import 'engine_state.dart';

class SectionTitle extends StatelessWidget {
  const SectionTitle(this.title, {super.key});
  final String title;

  @override
  Widget build(BuildContext context) {
    return Padding(
      padding: const EdgeInsets.only(top: 10, bottom: 6),
      child: Text(
        title,
        style: const TextStyle(fontWeight: FontWeight.w600, fontSize: 14),
      ),
    );
  }
}

String _reading(double? value, int digits, String unit) =>
    value == null ? '—' : '${value.toStringAsFixed(digits)} $unit';

class _Readings extends StatelessWidget {
  const _Readings(this.values);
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
                  child: Text(entry.key, style: const TextStyle(color: Colors.white70)),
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
    return _Readings({
      'Volume': _reading(state.volumeCc, 2, 'cc'),
      'Intake lift': _reading(state.intakeMm, 2, 'mm'),
      'Exhaust lift': _reading(state.exhaustMm, 2, 'mm'),
    });
  }
}

class StartReadings extends StatelessWidget {
  const StartReadings({super.key, required this.state});
  final EngineControlsState state;

  @override
  Widget build(BuildContext context) {
    return _Readings({
      'Bus voltage': _reading(state.busVolts, 2, 'V'),
      'Starter current': _reading(state.currentAmps, 1, 'A'),
      'Fires / misses': '${state.fires} / ${state.misses}',
      'Reason': state.reasonName,
    });
  }
}

class Inspection extends StatelessWidget {
  const Inspection({super.key, required this.state});
  final EngineControlsState state;

  @override
  Widget build(BuildContext context) {
    final s = state;
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: [
        SectionTitle(s.paused ? 'Manual pose · Geometry only' : 'Cylinder'),
        Geometry(state: s),
        if (s.paused)
          const Text('Thermodynamics frozen. Resume for live measurements.')
        else ...[
          _Readings({
            'Pressure': _reading(s.pressureBar, 2, 'bar abs'),
            'Temp. estimate': _reading(s.temperatureK, 0, 'K'),
            'Actual speed': _reading(s.actualRpm, 0, 'rpm'),
          }),
          const SectionTitle('Electrical & ignition'),
          StartReadings(state: s),
          const SectionTitle('Last complete cycle'),
          _Readings({
            'Mean speed': _reading(s.pressureTrace.isEmpty ? null : s.meanRpm, 0, 'rpm'),
            'Peak pressure': _reading(s.pressureTrace.isEmpty ? null : s.peakBar, 2, 'bar abs'),
          }),
        ],
        const SectionTitle('Nominal geometry'),
        const _Readings({
          'Bore × stroke': '60 × 80 mm',
          'Displacement': '226.19 cc',
          'Compression': '8.5:1 assumed',
        }),
      ],
    );
  }
}
