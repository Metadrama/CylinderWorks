import 'package:flutter/material.dart';

import 'bench_specs.dart';
import 'inspection.dart';
import 'instruments.dart';

/// Group picks are not camera IDs. Keep the same route for a mesh pick and
/// the keyboard-accessible inventory. Pipe is list-only on older renderers.
enum BenchPart {
  head(10, 'Cylinder head', 10, 'The head closes the chamber. Compression sets its nominal volume.', geometry: ['compression'], tune: ['coolingPct']),
  plug(11, 'Spark plug', 11, 'Advance moves the spark earlier. Clean a fouled plug in Lab → Health.', tune: ['advanceDeg']),
  nuts(12, 'Fasteners', 12, 'A uniform 24 N·m pattern clamps the gasket evenly.', fields: [SpecField.headTorqueNm, SpecField.headTorqueSpreadPct]),
  headGasket(13, 'Head gasket', 13, 'Thickness changes compression without moving the ports.', fields: [SpecField.headGasketMm, SpecField.headMaterial]),
  barrel(14, 'Barrel', 14, 'Changing bore does not resize existing rings.', geometry: ['bore'], fields: [SpecField.borePlating]),
  liner(15, 'Liner', 15, 'Match the ring face to the bore surface to limit wear.', geometry: ['bore'], fields: [SpecField.borePlating, SpecField.coldClearanceMm]),
  piston(16, 'Piston', 16, 'Forged alloy expands more than cast. Allow extra cold clearance.', fields: [SpecField.pistonAlloy, SpecField.coldClearanceMm]),
  pin(17, 'Wrist pin', 17, 'The pin joins the piston to the small end of the rod.', geometry: ['rod', 'stroke']),
  topRing(18, 'Top ring', 18, 'Both rings share the pack specification. Filing changes the gap at nominal bore.', fields: ringFields),
  secondRing(19, 'Second ring', 19, 'The lower ring helps seal the cylinder. These settings affect the pack.', fields: ringFields),
  base(20, 'Base gasket', 20, 'Raising the barrel changes port timing and chamber volume.', fields: [SpecField.baseGasketMm, SpecField.baseMaterial]),
  crank(0, 'Crankshaft', 2, 'Stroke sets crank throw. Added flywheel mass slows changes in speed.', geometry: ['stroke', 'mps'], tune: ['flywheelKg']),
  rod(1, 'Connecting rod', 2, 'The rod transfers piston force to the crankshaft.', geometry: ['rod', 'stroke']),
  housing(3, 'Crank seals', 2, 'Air leaks here lean the mixture. Check case hold in Lab → Health.', fields: [SpecField.crankSeal]),
  reed(4, 'Reed valve', 3, 'Lift limits opening. Stiffer petals need more pressure to open.', geometry: ['reed'], tune: ['reedPct', 'carbMm']),
  ports(5, 'Ports', 4, 'Exhaust opens before transfer. Angles are nominal, after top dead centre.', geometry: ['exhaust', 'transfer']),
  pipe(7, 'Exhaust pipe', 5, 'Shorten the pipe to raise its tuned speed. Zero selects automatic length.', geometry: ['pipe']),
  chamber(6, 'Charge', 1, 'The carburettor meters fuel into the incoming charge.', tune: ['pilotPct', 'mainPct']);

  const BenchPart(this.id, this.label, this.target, this.hint,
      {this.geometry = const [], this.fields = const [], this.tune = const []});
  final int id, target;
  final String label, hint;
  final List<String> geometry, tune;
  final List<SpecField> fields;

  static BenchPart? fromPick(int id) {
    if (id == 2) return piston;
    for (final part in values) {
      if (part.id == id) return part;
    }
    return null;
  }
}

/// Compact two-column menu, falling back to one column for large text. Labels
/// can wrap; the whole cell is a focusable Material button.
class BenchMenu extends StatelessWidget {
  const BenchMenu(this.items, {super.key});
  final List<({String key, String label, IconData icon, VoidCallback open})> items;

  @override
  Widget build(BuildContext context) => LayoutBuilder(builder: (context, box) {
    final two = box.maxWidth >= MediaQuery.textScalerOf(context).scale(12) * 22;
    return Wrap(spacing: 6, runSpacing: 6, children: [
      for (final item in items)
        SizedBox(width: two ? (box.maxWidth - 6) / 2 : box.maxWidth,
          child: TextButton(
            key: Key(item.key), onPressed: item.open,
            style: TextButton.styleFrom(
              foregroundColor: InkTone.ink, backgroundColor: InkTone.key,
              shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(6)),
              padding: const EdgeInsets.symmetric(horizontal: 10, vertical: 8),
              minimumSize: const Size(48, 48)),
            child: Row(spacing: 8, children: [
              Icon(item.icon, color: InkTone.warning, size: 17),
              Expanded(child: Text(item.label, style: const TextStyle(fontSize: 13, fontWeight: FontWeight.w600))),
            ]))),
    ]);
  });
}

class PartsEditor extends StatelessWidget {
  const PartsEditor({super.key, required this.part, required this.spec,
    required this.fitted, required this.bore, required this.preview,
    required this.onChanged, required this.onInspect, required this.onFocus,
    required this.geometry, required this.tune, this.repair});

  final BenchPart? part;
  final BenchSpec spec, fitted;
  final double bore;
  final Map<String, dynamic> preview;
  final ValueChanged<BenchSpec> onChanged;
  final ValueChanged<BenchPart> onInspect;
  final ValueChanged<int> onFocus;
  final Widget? geometry, tune, repair;

  @override
  Widget build(BuildContext context) {
    final selected = part;
    final pair = spec[SpecField.ringCount] == 2;
    if (selected == null) {
      return Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
        for (final top in [true, false]) ...[
          SectionTitle(top ? 'Top end' : 'Bottom end & gas path'),
          BenchMenu([
            for (final p in BenchPart.values)
              if ((p.id >= 10) == top && (pair || p != BenchPart.secondRing))
                (key: 'inspect-${p.id}', label: p.label,
                 icon: p.fields == ringFields ? Icons.radio_button_unchecked : Icons.chevron_right,
                 open: () => onInspect(p)),
          ]),
        ],
      ]);
    }
    final gap = (preview['coldRingGapMm'] as num?)?.toDouble() ?? spec.gap(bore);
    final isRing = selected.fields == ringFields;
    return Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
      if (isRing || selected == BenchPart.liner || selected == BenchPart.barrel) ...[
        Container(
          padding: const EdgeInsets.all(10),
          decoration: BoxDecoration(color: InkTone.bed, borderRadius: BorderRadius.circular(6)),
          child: Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
            Text('Cold end gap   ${gap.toStringAsFixed(2)} mm', key: const Key('cold-gap'),
              style: instrumentStyle.copyWith(fontSize: 16, color: InkTone.warning, fontWeight: FontWeight.w700)),
            Text('Bore ${bore.toStringAsFixed(2)} mm  /  Ring ${spec.nominal(bore).toStringAsFixed(2)} mm'),
            if (gap < .15 || gap > .30)
              Text(gap < .15 ? 'Ends may butt as the ring heats.' : 'Gas can escape past the rings.',
                style: const TextStyle(color: InkTone.warning)),
          ])),
        const SizedBox(height: 8),
      ],
      Text(selected.hint, style: const TextStyle(color: InkTone.muted, fontSize: 12)),
      if (geometry != null) geometry!,
      if (selected.fields.isNotEmpty)
        BenchFields(fields: selected.fields, spec: spec, fitted: fitted, bore: bore,
          onFocus: () => onFocus(selected.target), onChanged: onChanged),
      if (tune != null) tune!,
      if (selected == BenchPart.head || selected == BenchPart.base || selected == BenchPart.headGasket || selected == BenchPart.ports)
        Readings({
          if (preview['trappedCompression'] case num ratio) 'Trapped compression': '${ratio.toStringAsFixed(2)}:1',
          if (preview['exhaustTiming'] case num angle) 'Exhaust opens': '${angle.toStringAsFixed(2)}° ATDC',
          if (preview['transferTiming'] case num angle) 'Transfer opens': '${angle.toStringAsFixed(2)}° ATDC',
        }),
      if (isRing && repair != null) repair!,
    ]);
  }
}
