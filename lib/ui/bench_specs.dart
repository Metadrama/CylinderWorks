import 'dart:math' as math;

import 'package:flutter/material.dart';

import 'inspection.dart';
import 'instruments.dart';
import 'precision_reel.dart';

/// EngineAssemblySpec wire names. Only these values belong in a build; never
/// persist acknowledgements or derived measurements returned by the bench.
enum SpecField {
  fuelPreset('Fuel grade', choices: ['95 RON E0', '91 RON E0', '98 RON E5', '102 Race', 'Avgas 100LL', 'E85']),
  ron('Octane', unit: 'RON', min: 87, max: 110, step: 1, decimals: 0),
  ethanolPct('Ethanol', unit: '%', min: 0, max: 85, step: 1, decimals: 0),
  oilType('Premix oil', choices: ['Semi-synth FD', 'Mineral TC', 'Full-synth ester', 'Castor']),
  oilRatio('Premix ratio', unit: ':1', min: 16, max: 100, step: 1, decimals: 0),
  crankSeal('Crank seals', choices: ['NBR', 'Viton (FKM)', 'Silicone', 'PTFE']),
  baseGasketMm('Base thickness', min: .2, max: 1.2),
  headGasketMm('Head thickness', min: 0, max: 1.5),
  baseMaterial('Base material', choices: ['Composite', 'Paper', 'Copper']),
  headMaterial('Head material', choices: ['Copper', 'MLS steel', 'Viton O-ring']),
  headTorqueNm('Head nut torque', unit: 'N·m', min: 5, max: 35, step: .1, decimals: 1),
  headTorqueSpreadPct('Torque spread', unit: '%', min: 0, max: 60, step: 1, decimals: 0),
  borePlating('Bore surface', choices: ['Cast iron', 'Nikasil', 'Hard chrome']),
  pistonAlloy('Piston alloy', choices: ['Cast 4032', 'Forged 2618']),
  coldClearanceMm('Cold piston clearance', min: .020, max: .150, step: .001, decimals: 3),
  ringCount('Ring pack', min: 1, choices: ['1 ring', '2 rings']),
  ringProfile('Profile', choices: ['Plain 1.0 mm', 'Race 0.8 mm', 'Keystone 1.2 mm', 'L-ring']),
  ringCoating('Ring face', choices: ['Ductile iron', 'Hard chrome', 'Moly', 'TiN / DLC']),
  ringNominalBoreMm('Ring size', min: 40, max: 90),
  coldEndGapMm('Filed gap', min: .08, max: 2.5);

  const SpecField(this.label, {this.choices, this.unit = 'mm', this.min = 0,
    this.max = 0, this.step = .01, this.decimals = 2});

  final String label, unit;
  final List<String>? choices;
  final double min, max, step;
  final int decimals;

  String format(num value) {
    if (choices != null) return choices![value.toInt() - min.toInt()];
    if (this == oilRatio && value == 0) return 'Dry';
    if (this == ringNominalBoreMm && value == 0) return 'Matched kit';
    return '${value.toStringAsFixed(decimals)} $unit';
  }
}

const fluidFields = [SpecField.fuelPreset, SpecField.ron, SpecField.ethanolPct,
  SpecField.oilType, SpecField.oilRatio];
const ringFields = [SpecField.ringNominalBoreMm, SpecField.coldEndGapMm,
  SpecField.ringCount, SpecField.ringProfile, SpecField.ringCoating];

@immutable
class BenchSpec {
  const BenchSpec._(this.values);
  final Map<String, num> values;

  factory BenchSpec.fromMap(Map map) {
    final fields = <String, num>{};
    for (final f in SpecField.values) {
      final v = map[f.name];
      final labels = f.choices;
      final zeroAllowed = f == SpecField.oilRatio || f == SpecField.ringNominalBoreMm;
      if (v is! num || !v.isFinite ||
          (!(zeroAllowed && v == 0) && v < f.min) ||
          (labels != null ? v != v.round() || v >= f.min + labels.length : v > f.max)) {
        throw FormatException('Invalid ${f.label.toLowerCase()} in assembly.');
      }
      fields[f.name] = labels == null ? v : v.toInt();
    }
    return BenchSpec._(Map.unmodifiable(fields));
  }

  num operator [](SpecField field) => values[field.name]!;

  BenchSpec edit(SpecField field, num value) {
    final next = {...values, field.name: value};
    if (field == SpecField.fuelPreset) {
      const fuels = [(95, 0), (91, 0), (98, 5), (102, 0), (100, 0), (105, 85)];
      final (ron, ethanol) = fuels[value.toInt()];
      next['ron'] = ron;
      next['ethanolPct'] = ethanol;
    }
    return BenchSpec.fromMap(next);
  }

  Iterable<SpecField> changes(BenchSpec other) =>
      SpecField.values.where((f) => this[f] != other[f]);

  double nominal(double bore) => this[SpecField.ringNominalBoreMm] == 0
      ? bore : this[SpecField.ringNominalBoreMm].toDouble();

  // Match EffectiveColdEndGapMm while waiting for the render preview.
  double gap(double bore) => math.max(0, this[SpecField.coldEndGapMm] + math.pi * (bore - nominal(bore)));
}

/// Controlled fields: neither the choice buttons nor the reels write live state.
class BenchFields extends StatelessWidget {
  const BenchFields({super.key, required this.fields, required this.spec,
    required this.fitted, required this.bore, required this.onChanged,
    required this.onFocus});

  final List<SpecField> fields;
  final BenchSpec spec, fitted;
  final double bore;
  final ValueChanged<BenchSpec> onChanged;
  final VoidCallback onFocus;

  void _choose(SpecField field, num value) {
    onFocus();
    onChanged(spec.edit(field, value));
  }

  Widget _field(SpecField f) {
    final choices = f.choices;
    final changed = spec[f] != fitted[f];
    final key = Key('spec-${f.name}');
    if (choices != null) {
      return Column(key: key, crossAxisAlignment: CrossAxisAlignment.stretch, children: [
        Text('${changed ? '• ' : ''}${f.label}', style: TextStyle(
          fontSize: 12, color: changed ? InkTone.warning : InkTone.muted)),
        const SizedBox(height: 4),
        Wrap(spacing: 6, runSpacing: 6, children: [
          for (final (index, label) in choices.indexed)
            ConsoleChoice(label, key: Key('spec-${f.name}-$index'),
              selected: spec[f] == index + f.min,
              onPressed: () => _choose(f, index + f.min.toInt())),
        ]),
      ]);
    }
    final ring = f == SpecField.ringNominalBoreMm;
    final oil = f == SpecField.oilRatio;
    return Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
      if (!oil || spec[f] != 0)
        PrecisionReel(key: key, label: f.label, unit: f.unit,
          value: ring ? spec.nominal(bore) : spec[f].toDouble(),
          applied: fitted[f].toDouble(), min: f.min, max: f.max,
          decimals: f.decimals, step: f.step, onFocus: onFocus,
          onChanged: (v) => onChanged(spec.edit(f, v))),
      if (oil)
        ConsoleChoice('Straight gas · no oil', selected: spec[f] == 0,
          onPressed: () => _choose(f, spec[f] == 0 ? 40 : 0)),
      if (ring && spec.nominal(bore) != bore)
        OutlinedButton(key: const Key('match-rings'),
          onPressed: () => _choose(f, bore),
          child: Text('Match draft bore · ${bore.toStringAsFixed(2)} mm')),
    ]);
  }

  @override
  Widget build(BuildContext context) {
    final plating = spec[SpecField.borePlating];
    final eth = spec[SpecField.ethanolPct];
    const warning = TextStyle(fontSize: 12, color: InkTone.warning);
    return Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
      for (final f in fields) ...[
        const SizedBox(height: 10),
        _field(f),
        if (f == SpecField.ethanolPct)
          Text('Stoichiometric mix ${(14.7 - 4.9 * eth / 85).toStringAsFixed(1)}:1 · More ethanol leans stock jetting.'),
        if (f == SpecField.oilRatio && spec[f] == 0)
          const Text('No lubrication. Rapid wear and seizure likely.', style: warning),
        if (f == SpecField.crankSeal && (spec[f] == 2 || (spec[f] == 0 && eth > 10)))
          const Text('Fuel attacks this seal. Expect crankcase air leaks.', style: warning),
        if (f == SpecField.coldClearanceMm && spec[f] < (spec[SpecField.pistonAlloy] == 1 ? .065 : .045))
          const Text('Low clearance for this alloy. The piston may seize as it warms.', style: warning),
        if ((f == SpecField.ringCoating || f == SpecField.borePlating) && plating != 0 && spec[SpecField.ringCoating] == 1)
          Text('Chrome ring on ${SpecField.borePlating.format(plating)} · ${plating == 2 ? 18 : 6}× galling wear.', style: warning),
        if (f == SpecField.headTorqueSpreadPct && (spec[f] > 18 || spec[SpecField.headTorqueNm] < 18))
          const Text('Uneven or low torque may leak at the head gasket.', style: warning),
      ],
    ]);
  }
}

class ShopResults extends StatelessWidget {
  const ShopResults(this.data, {super.key});
  final Map<String, dynamic> data;

  @override
  Widget build(BuildContext context) {
    String reading(String key, int digits, String unit) {
      final value = data[key];
      return value is num && value.isFinite ? '${value.toStringAsFixed(digits)}$unit' : '—';
    }
    return Readings({
      'Motoring speed': reading('motoringRpm', 0, ' rpm'),
      'Compression (gauge)': '${reading('compressionBar', 2, ' bar')} · ${reading('compressionPsi', 0, ' psi')}',
      'Leak-down': reading('leakDownPct', 1, '%'),
      'Past rings': reading('ringLeakPct', 1, '%'),
      'Head gasket': reading('headGasketLeakPct', 1, '%'),
      'Case hold': '${reading('caseHoldSec', 1, ' s')} · ${data['casePass'] == true ? 'Pass' : 'Fail'}',
      'Seal leak area': reading('caseLeakAreaMm2', 3, ' mm²'),
      'Piston crown': reading('pistonTempK', 0, ' K'),
      'Live wall clearance': reading('livePtwClearanceMm', 3, ' mm'),
      'Cold ring gap': reading('coldRingGapMm', 2, ' mm'),
      'Live ring gap': reading('liveRingGapMm', 2, ' mm'),
      if (data['sealWear'] case num wear) 'Crank seal wear': '${(wear * 100).round()}%',
      'Seizure': switch (data['seizureCause']) {
        1 => 'Cold piston', 2 => 'Overheat', 3 => 'Ring ends butted', _ => 'None',
      },
    });
  }
}
