import 'dart:convert';

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import 'inspection.dart';
import 'instruments.dart';

const _channel = MethodChannel('engine/controls');

/// Opens the object-anchored granular workbench sheet (Top-End metallurgy &
/// rings, Gaskets & Elastomer seals, Fuel RON & 2T Oil, and Shop Tools:
/// compression / leak-down / crankcase pressure tests & granular service).
Future<void> showBenchSpecsSheet(BuildContext context, {int initialTab = 0}) {
  return showModalBottomSheet<void>(
    context: context,
    isScrollControlled: true,
    backgroundColor: InkTone.panel,
    shape: keyShape,
    builder: (_) => _BenchSpecsSheet(initialTab: initialTab),
  );
}

class _BenchSpecsSheet extends StatefulWidget {
  const _BenchSpecsSheet({required this.initialTab});
  final int initialTab;

  @override
  State<_BenchSpecsSheet> createState() => _BenchSpecsSheetState();
}

class _BenchSpecsSheetState extends State<_BenchSpecsSheet> {
  static const _tabs = ['Top-End', 'Seals & Gaskets', 'Fuel & Oil', 'Shop Tools'];
  late int _tab = widget.initialTab.clamp(0, _tabs.length - 1);
  bool _loading = true;
  bool _testing = false;
  Map<String, dynamic> _spec = {
    'fuelPreset': 0, 'ron': 95.0, 'ethanolPct': 0.0,
    'oilType': 0, 'oilRatio': 40.0, 'crankSeal': 0,
    'baseGasketMm': 0.50, 'headGasketMm': 0.50,
    'baseMaterial': 0, 'headMaterial': 0,
    'headTorqueNm': 24.0, 'headTorqueSpreadPct': 0.0,
    'borePlating': 0, 'pistonAlloy': 0, 'coldClearanceMm': 0.055,
    'ringCount': 2, 'ringProfile': 0, 'ringCoating': 0,
    'ringNominalBoreMm': 0.0, 'coldEndGapMm': 0.28,
  };
  Map<String, dynamic>? _diag;

  @override
  void initState() {
    super.initState();
    _load();
  }

  Future<void> _load() async {
    try {
      final raw = await _channel.invokeMethod<String>('getAssemblyJson');
      if (mounted && raw != null && raw.isNotEmpty) {
        final decoded = jsonDecode(raw);
        if (decoded is Map) {
          setState(() {
            _spec = {..._spec, ...decoded.cast<String, dynamic>()};
            _loading = false;
          });
          if (_tab == 3) _runDiagnostics();
          return;
        }
      }
    } catch (_) {}
    if (mounted) setState(() => _loading = false);
  }

  Future<void> _commit(Map<String, dynamic> next) async {
    setState(() => _spec = next);
    try {
      final raw = await _channel.invokeMethod<String>(
        'setAssemblyJson', {'json': jsonEncode(next)});
      if (mounted && raw != null && raw.isNotEmpty) {
        final decoded = jsonDecode(raw);
        if (decoded is Map) {
          setState(() => _spec = {..._spec, ...decoded.cast<String, dynamic>()});
        }
      }
    } catch (_) {}
  }

  Future<void> _runDiagnostics() async {
    setState(() => _testing = true);
    try {
      final raw = await _channel.invokeMethod<String>('runShopDiagnostics');
      if (mounted && raw != null && raw.isNotEmpty) {
        final decoded = jsonDecode(raw);
        if (decoded is Map) {
          setState(() {
            _diag = decoded.cast<String, dynamic>();
            _testing = false;
          });
          return;
        }
      }
    } catch (_) {}
    if (mounted) setState(() => _testing = false);
  }

  Future<void> _service(int action) async {
    try {
      await _channel.invokeMethod('servicePart', {'action': action});
      await _load();
      await _runDiagnostics();
    } catch (_) {}
  }

  int _int(String k, int fallback) => (_spec[k] as num?)?.round() ?? fallback;
  double _dbl(String k, double fallback) => (_spec[k] as num?)?.toDouble() ?? fallback;
  void _set(String k, Object v) => _commit({..._spec, k: v});

  Widget _choices(String key, List<String> labels, {void Function(int)? onPick}) {
    final cur = _int(key, 0);
    return Wrap(
      spacing: 6,
      runSpacing: 6,
      children: [
        for (var i = 0; i < labels.length; i++)
          ChoiceChip(
            label: Text(labels[i]),
            selected: cur == i,
            onSelected: (_) => onPick != null ? onPick(i) : _set(key, i),
          ),
      ],
    );
  }

  Widget _slider(String label, String key, double min, double max, int divisions,
      String Function(double) fmt, {String? note}) {
    final val = _dbl(key, min).clamp(min, max);
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: [
        Row(children: [
          Expanded(child: Text(label, style: const TextStyle(color: InkTone.ink, fontWeight: FontWeight.w600))),
          Text(fmt(val), style: instrumentStyle.copyWith(color: InkTone.accent, fontWeight: FontWeight.w700)),
        ]),
        if (note != null) Text(note, style: const TextStyle(color: InkTone.muted, fontSize: 11)),
        Slider(
          min: min,
          max: max,
          divisions: divisions,
          value: val,
          onChanged: (v) => setState(() => _spec = {..._spec, key: v}),
          onChangeEnd: (v) => _set(key, v),
        ),
      ],
    );
  }

  Widget _topEndTab() {
    final plating = _int('borePlating', 0);
    final coating = _int('ringCoating', 0);
    final galling = (plating == 2 && coating == 1) || (plating == 1 && coating == 1);
    final ringBore = _dbl('ringNominalBoreMm', 0.0);
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: [
        const SectionTitle('Cylinder bore plating'),
        _choices('borePlating', const ['Cast Iron', 'Nikasil (Ni-SiC)', 'Hard Chrome']),
        const SectionTitle('Piston alloy & clearance'),
        _choices('pistonAlloy', const ['Cast 4032 (tight)', 'Forged 2618 (high CTE)']),
        const SizedBox(height: 8),
        _slider(
          'Cold piston-to-wall clearance', 'coldClearanceMm', 0.020, 0.120, 100,
          (v) => '${v.toStringAsFixed(3)} mm',
          note: 'Cast 4032: ~0.045–0.055 mm. Forged 2618 expands more: needs ~0.065–0.080 mm or cold-seizes.',
        ),
        const SectionTitle('Piston ring pack'),
        Wrap(spacing: 6, runSpacing: 6, children: [
          for (final n in [1, 2])
            ChoiceChip(
              label: Text(n == 1 ? '1-Ring (Race)' : '2-Ring (Road/Enduro)'),
              selected: _int('ringCount', 2) == n,
              onSelected: (_) => _set('ringCount', n),
            ),
        ]),
        const SizedBox(height: 6),
        _choices('ringProfile', const ['Plain 1.0 mm', 'Thin Race 0.8 mm', 'Keystone 1.2 mm', 'L-Ring']),
        const SizedBox(height: 6),
        _choices('ringCoating', const ['Ductile Iron', 'Hard Chrome', 'Moly', 'TiN / DLC']),
        if (galling)
          Padding(
            padding: const EdgeInsets.only(top: 6),
            child: Text(
              plating == 2
                  ? 'Warning: Chrome-faced ring on Hard Chrome bore causes rapid galling (18× wear)!'
                  : 'Warning: Chrome ring on Nikasil bore is incompatible (6× wear)!',
              style: const TextStyle(color: InkTone.stop, fontSize: 12, fontWeight: FontWeight.w600),
            ),
          ),
        const SizedBox(height: 8),
        _slider(
          'Filed cold ring end-gap', 'coldEndGapMm', 0.08, 1.50, 142,
          (v) => '${v.toStringAsFixed(2)} mm',
          note: 'Too tight (<0.15 mm): thermal butt-seize. Too wide: blow-by & weak compression.',
        ),
        Wrap(spacing: 6, crossAxisAlignment: WrapCrossAlignment.center, children: [
          ChoiceChip(
            label: const Text('Rings match bore'),
            selected: ringBore <= 0.0,
            onSelected: (_) => _set('ringNominalBoreMm', 0.0),
          ),
          ChoiceChip(
            label: const Text('Old 54.00 mm rings (unswapped)'),
            selected: ringBore > 0.0,
            onSelected: (_) => _set('ringNominalBoreMm', 54.0),
          ),
        ]),
      ],
    );
  }

  Widget _sealsGasketsTab() {
    final seal = _int('crankSeal', 0);
    final sealNote = switch (seal) {
      1 => 'Viton (FKM): high-temp (~200 °C) & ethanol/race-fuel resistant.',
      2 => 'Silicone (VMQ): swells & tears rapidly in gasoline crankcase vapor!',
      3 => 'PTFE (Teflon): ultra-low friction, chemical & heat immune.',
      _ => 'NBR (Nitrile): stock rubber; hardens/swells above ~105 °C or >E10 ethanol.',
    };
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: [
        const SectionTitle('Crankcase oil seal rubber'),
        _choices('crankSeal', const ['NBR (Nitrile)', 'Viton (FKM)', 'Silicone (VMQ)', 'PTFE']),
        const SizedBox(height: 4),
        Text(sealNote, style: const TextStyle(color: InkTone.muted, fontSize: 12)),
        const SectionTitle('Base & head gaskets'),
        _slider(
          'Base gasket thickness', 'baseGasketMm', 0.20, 1.20, 20,
          (v) => '${v.toStringAsFixed(2)} mm (${v >= 0.5 ? '+' : ''}${(v - 0.5).toStringAsFixed(2)})',
          note: 'Shifts port timing, squish clearance, trapped CR and crankcase volume together.',
        ),
        _choices('baseMaterial', const ['Composite', 'Paper', 'Copper']),
        const SizedBox(height: 8),
        _slider(
          'Head gasket thickness', 'headGasketMm', 0.00, 1.50, 30,
          (v) => '${v.toStringAsFixed(2)} mm',
          note: 'Shifts squish height and compression ratio without moving ports.',
        ),
        _choices('headMaterial', const ['Copper', 'MLS Steel', 'Viton O-ring']),
        const SizedBox(height: 8),
        _slider(
          'Head nut torque', 'headTorqueNm', 5.0, 35.0, 30,
          (v) => '${v.toStringAsFixed(0)} N·m',
          note: 'Nominal 24 N·m. Under-torqued (<18 N·m) leaks compression to exterior.',
        ),
        _slider(
          'Torque pattern spread', 'headTorqueSpreadPct', 0.0, 60.0, 12,
          (v) => '${v.round()}%',
          note: '0% = even cross-pattern torque. >20% warps head and blows gasket.',
        ),
      ],
    );
  }

  Widget _fuelOilTab() {
    final eth = _dbl('ethanolPct', 0.0);
    final stoich = 14.7 - 4.9 * (eth / 85.0);
    final ratio = _dbl('oilRatio', 40.0);
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: [
        const SectionTitle('Fuel grade & octane'),
        _choices('fuelPreset', const [
          '95 RON (E0)', '91 RON (E0)', '98 RON (E5)', '102 Race', 'Avgas 100LL', 'E85 (105 RON)',
        ], onPick: (idx) {
          const rons = [95.0, 91.0, 98.0, 102.0, 100.0, 105.0];
          const eths = [0.0, 0.0, 5.0, 0.0, 0.0, 85.0];
          _commit({..._spec, 'fuelPreset': idx, 'ron': rons[idx], 'ethanolPct': eths[idx]});
        }),
        const SizedBox(height: 8),
        _slider('Octane (RON)', 'ron', 87.0, 110.0, 23, (v) => '${v.round()} RON'),
        _slider(
          'Ethanol content', 'ethanolPct', 0.0, 85.0, 17,
          (v) => 'E${v.round()} · stoich ${stoich.toStringAsFixed(1)}:1',
          note: 'Higher ethanol cools charge & resists knock, but leans stock jets and attacks NBR rubber.',
        ),
        const SectionTitle('2T premix oil'),
        _choices('oilType', const ['Semi-Synth FD', 'Mineral TC', 'Full-Synth Ester', 'Castor / Bean']),
        const SizedBox(height: 8),
        _slider(
          'Premix ratio', 'oilRatio', 0.0, 80.0, 40,
          (v) => v <= 0.5 ? 'DRY (Straight gas!)' : '${v.round()}:1',
          note: 'Richer oil (e.g. 24:1) protects bearings & displaces fuel (leans AFR); dry gas seizes fast.',
        ),
        if (ratio <= 0.5)
          const Text('Warning: Straight gas with zero 2T oil — 28× wear & rapid seizure!',
              style: TextStyle(color: InkTone.stop, fontSize: 12, fontWeight: FontWeight.w600)),
      ],
    );
  }

  Widget _shopToolsTab() {
    final d = _diag;
    final cause = switch ((d?['seizureCause'] as num?)?.toInt() ?? 0) {
      1 => 'Cold seizure (piston expanded faster than bore)',
      2 => 'Hot overheat seizure',
      3 => 'Ring end-gap butt seizure',
      _ => 'None',
    };
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: [
        const SectionTitle('Shop diagnostic instruments'),
        FilledButton.icon(
          key: const Key('shop-run-diagnostics'),
          onPressed: _testing ? null : _runDiagnostics,
          icon: const Icon(Icons.speed_rounded, size: 18),
          label: Text(_testing ? 'Cranking & testing…' : 'Run Compression + Leak-Down + Case Test'),
        ),
        const SizedBox(height: 8),
        if (d != null)
          Readings({
            'Compression (cranking)':
                '${(d['compressionBar'] as num).toStringAsFixed(2)} bar  (${(d['compressionPsi'] as num).toStringAsFixed(0)} psi)',
            'Cylinder leak-down': '${(d['leakDownPct'] as num).toStringAsFixed(1)}%',
            '  ↳ Past rings (to case)': '${(d['ringLeakPct'] as num).toStringAsFixed(1)}%',
            '  ↳ Head gasket (exterior)': '${(d['headGasketLeakPct'] as num).toStringAsFixed(1)}%',
            'Crankcase pressure test':
                '${d['casePass'] == true ? 'PASS' : 'FAIL'} · ${(d['caseHoldSec'] as num).toStringAsFixed(1)} s hold',
            'Seal air-leak area': '${(d['caseLeakAreaMm2'] as num).toStringAsFixed(2)} mm²',
            'Piston crown temp': '${(d['pistonTempK'] as num).round()} K (${((d['pistonTempK'] as num) - 273.15).round()} °C)',
            'Live PTW clearance': '${(d['livePtwClearanceMm'] as num).toStringAsFixed(4)} mm',
            'Live ring end-gap': '${(d['liveRingGapMm'] as num).toStringAsFixed(2)} mm',
            'Crank seal wear': '${((d['sealWear'] as num) * 100).round()}%',
            'Seizure diagnosis': cause,
          })
        else
          const Text('Tap above to crank a real WOT compression test, closed-TDC leak-down, and crankcase seal hold test.',
              style: TextStyle(color: InkTone.muted, fontSize: 12)),
        const SectionTitle('Granular bench service'),
        Wrap(spacing: 6, runSpacing: 6, children: [
          OutlinedButton(onPressed: () => _service(7), child: const Text('Age +10 h soak')),
          OutlinedButton(onPressed: () => _service(1), child: const Text('Swap rings')),
          OutlinedButton(onPressed: () => _service(2), child: const Text('Hone bore')),
          OutlinedButton(onPressed: () => _service(3), child: const Text('New piston')),
          OutlinedButton(onPressed: () => _service(4), child: const Text('New crank seals')),
          OutlinedButton(onPressed: () => _service(5), child: const Text('New gaskets + torque')),
          OutlinedButton(onPressed: () => _service(6), child: const Text('Clean plug')),
          FilledButton(onPressed: () => _service(0), child: const Text('Full rebuild')),
        ]),
      ],
    );
  }

  @override
  Widget build(BuildContext context) {
    return SafeArea(
      child: DraggableScrollableSheet(
        expand: false,
        initialChildSize: 0.72,
        minChildSize: 0.4,
        maxChildSize: 0.94,
        builder: (_, controller) => Column(
          crossAxisAlignment: CrossAxisAlignment.stretch,
          children: [
            Padding(
              padding: const EdgeInsets.fromLTRB(12, 10, 12, 6),
              child: Row(spacing: 4, children: [
                for (var i = 0; i < _tabs.length; i++)
                  Expanded(
                    child: ConsoleChoice(
                      _tabs[i],
                      key: Key('bench-tab-$i'),
                      selected: _tab == i,
                      onPressed: () {
                        setState(() => _tab = i);
                        if (i == 3 && _diag == null) _runDiagnostics();
                      },
                    ),
                  ),
              ]),
            ),
            const Divider(height: 1),
            Expanded(
              child: _loading
                  ? const Center(child: CircularProgressIndicator())
                  : SingleChildScrollView(
                      controller: controller,
                      padding: const EdgeInsets.fromLTRB(14, 8, 14, 20),
                      child: switch (_tab) {
                        0 => _topEndTab(),
                        1 => _sealsGasketsTab(),
                        2 => _fuelOilTab(),
                        _ => _shopToolsTab(),
                      },
                    ),
            ),
          ],
        ),
      ),
    );
  }
}
