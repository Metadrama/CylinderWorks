import 'package:flutter/material.dart';

import 'engine_state.dart';
import 'instruments.dart';
import 'inspection.dart';
import 'workshop.dart';

/// One source of telemetry and drafts for both rails. No second native poll.
class ConsoleSnapshot {
  const ConsoleSnapshot(this.state, this.draft, this.appliedTune, this.draftTune);
  final EngineControlsState state;
  final EngineConfigValues draft;
  final EngineTuneValues appliedTune, draftTune;

  List<(String, double, double)> get differences {
    final c = state.configValues;
    return [
      ('Bore mm', c.bore, draft.bore),
      ('Stroke mm', c.stroke, draft.stroke),
      ('Rod mm', c.rod, draft.rod),
      ('Ratio :1', c.compression, draft.compression),
      ('Exhaust °', c.exhaustTiming, draft.exhaustTiming),
      ('Transfer °', c.transferTiming, draft.transferTiming),
      ('Reed mm', c.reedLift, draft.reedLift),
      ('Cylinders', c.cylinders.toDouble(), draft.cylinders.toDouble()),
      ('MPS m/s', c.maxMeanPistonSpeed, draft.maxMeanPistonSpeed),
      ('Pipe mm', c.pipeLength, draft.pipeLength),
      ('Carb mm', appliedTune.carbMm, draftTune.carbMm),
      ('Pilot %', appliedTune.pilotPct, draftTune.pilotPct),
      ('Main %', appliedTune.mainPct, draftTune.mainPct),
      ('Advance °', appliedTune.advanceDeg, draftTune.advanceDeg),
      ('Flywheel kg', appliedTune.flywheelKg, draftTune.flywheelKg),
      ('Stiffness %', appliedTune.reedPct, draftTune.reedPct),
      ('Cooling %', appliedTune.coolingPct, draftTune.coolingPct),
    ].where((row) => row.$2 != row.$3).toList();
  }
}

class DraftComparison extends StatelessWidget {
  const DraftComparison(this.data, {super.key});
  final ConsoleSnapshot data;

  Widget _line(String label, String fitted, String draft) => Container(
    padding: const EdgeInsets.symmetric(vertical: 8),
    decoration: const BoxDecoration(border: Border(bottom: BorderSide(color: InkTone.edge))),
    child: Row(spacing: 4, children: [
      Expanded(flex: 3, child: Text(label, style: const TextStyle(color: InkTone.muted))),
      for (final value in [fitted, draft])
        Expanded(flex: 2, child: FittedBox(alignment: Alignment.centerRight, fit: BoxFit.scaleDown,
          child: Text(value, style: instrumentStyle.copyWith(
            color: value == draft && value != fitted && value != 'Draft' ? InkTone.warning : InkTone.ink)))),
    ]),
  );

  @override
  Widget build(BuildContext context) {
    final changes = data.differences;
    final c = data.state.configValues;
    final draft = data.draft;
    return Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
      SectionTitle('Changes  /  ${changes.length}'),
      _line('2T', 'Fitted', 'Draft'),
      for (final (label, old, next) in changes)
        if (label == 'Cylinders')
          _line(label, old.round().toString(), next.round().toString())
        else if (label == 'Pipe mm')
          _line(
            label,
            old <= 0 ? 'Auto' : old.round().toString(),
            next <= 0 ? 'Auto' : next.round().toString(),
          )
        else
          _line(label, old.toStringAsFixed(2), next.toStringAsFixed(2)),
      _line('Displ. cc', c.displacementCc.toStringAsFixed(2), draft.displacementCc.toStringAsFixed(2)),
      if (c.cylinders > 1 || draft.cylinders > 1)
        _line('Total cc', c.totalDisplacementCc.toStringAsFixed(2), draft.totalDisplacementCc.toStringAsFixed(2)),
      _line('Pin depth mm', c.pinDepthMm.toStringAsFixed(2), draft.pinDepthMm.toStringAsFixed(2)),
      _line('Trapped :1', c.trappedCompression.toStringAsFixed(2), draft.trappedCompression.toStringAsFixed(2)),
    ]);
  }
}

class ConsoleCompanion extends StatelessWidget {
  const ConsoleCompanion(this.data, {super.key});
  final ConsoleSnapshot data;

  @override
  Widget build(BuildContext context) {
    final s = data.state;
    final c = s.configValues;
    final draft = data.draft;
    final changes = data.differences;
    final tuned = !data.appliedTune.sameAs(const EngineTuneValues());
    return Material(color: InkTone.panel, child: DefaultTextStyle(
      style: const TextStyle(color: InkTone.ink, fontSize: 13, fontFeatures: digits),
      child: SingleChildScrollView(primary: false, padding: const EdgeInsets.all(14),
        child: Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
          SectionTitle('Fitted engine'),
          if (s.isTwoStroke)
            Readings({
              'Engine': s.cylinders > 1
                  ? 'Two-stroke inline × ${s.cylinders}'
                  : 'Two-stroke single',
              'Bore × stroke': '${c.bore.toStringAsFixed(2)} × ${c.stroke.toStringAsFixed(2)} mm',
              'Displacement': s.cylinders > 1
                  ? '${c.displacementCc.toStringAsFixed(2)} × ${s.cylinders} = '
                      '${c.totalDisplacementCc.toStringAsFixed(2)} cc'
                  : '${c.displacementCc.toStringAsFixed(2)} cc',
              'Port timing': 'Exh ${c.exhaustTiming.toStringAsFixed(1)}° · '
                  'Tr ${c.transferTiming.toStringAsFixed(1)}° ATDC',
              'Rev limit': '${c.cutRpm.round()} rpm · '
                  '${c.maxMeanPistonSpeed.toStringAsFixed(1)} m/s MPS',
              'Exhaust pipe': '${c.resolvedPipeLengthMm.round()} mm tuned '
                  '(${c.pipeIsAuto ? 'auto' : 'set'}) · '
                  'peak ${c.pipePeakRpm.round()} rpm',
              'Tune': tuned ? 'Custom' : 'Stock',
            })
          else
            Readings({
              'Engine': s.engineName,
              'Bore × stroke': '${s.boreMm.toStringAsFixed(2)} × ${s.strokeMm.toStringAsFixed(2)} mm',
              'Displacement': '${s.displacementCc.toStringAsFixed(2)} cc',
              'Compression': '${s.compression.toStringAsFixed(2)}:1 assumed',
            }),
          if (s.isTwoStroke) ...[
            const Divider(),
            if (changes.isNotEmpty)
              DraftComparison(data)
            else
              const Text('No unapplied draft changes. Geometry and tune are fitted.',
                  style: TextStyle(color: InkTone.muted, fontSize: 12)),
            Text(
              changes.isEmpty && draft.cylinders == s.cylinders
                  ? 'Run operates. Explore explains. Build fits. Test measures.'
                  : 'Apply in Build to fit the draft. Pulls use the fitted engine.',
              style: const TextStyle(color: InkTone.muted, fontSize: 12),
            ),
          ],
        ]),
      ),
    ));
  }
}
