import 'package:flutter/material.dart';

import '../ui/bench_channel.dart';

const _background = Color(0xff14181b);
const _ink = Color(0xfff4f1e9);
const _muted = Color(0xffbac2c5);
const _amber = Color(0xffffb653);
const _teal = Color(0xff70dec6);

/// A guided job on the bench's isolated copy. Only `finish` can install a repair.
class RepairInspector extends StatefulWidget {
  const RepairInspector({
    super.key,
    required this.canService,
    required this.cylinder,
    required this.onFocus,
    required this.onJobChanged,
    required this.onClose,
  });

  final bool canService;
  final int cylinder;
  final ValueChanged<int> onFocus;
  final ValueChanged<bool> onJobChanged;
  final VoidCallback onClose;

  @override
  State<RepairInspector> createState() => _RepairInspectorState();
}

// Each action moves forward exactly once, after the bench acknowledges it.
// Stages repeat on the way back; they are not the progress of the guide.
enum _Step {
  choose('Piston ring service', '', 'practice', focus: 1),
  baseline('Compression & leak-down', 'Run tests', 'test'),
  trace('Trace the leak', 'Remove head', 'stage', stage: 1, focus: 10),
  headOff('Head removed', 'Lift barrel', 'stage', stage: 2, focus: 14),
  barrelOff('Barrel removed', 'Inspect gap', 'stage', stage: 3, focus: 18),
  gap('Ring end gap', 'Fit matching rings', 'fit', focus: 18),
  fitted('New rings', 'Seat rings', 'stage', stage: 2, focus: 16),
  seated('Rings seated', 'Refit barrel', 'stage', stage: 1, focus: 14),
  barrelOn('Barrel installed', 'Refit head', 'stage', stage: 0, focus: 1),
  retest('Top end assembled', 'Repeat tests', 'test'),
  review('Before → After', '', 'finish');

  const _Step(this.title, this.action, this.op, {this.stage, this.focus});
  final String title;
  final String action;
  final String op;
  final int? stage;
  final int? focus;
}

class _Reading {
  _Reading(Map<String, dynamic> data, int cylinder) {
    if (data['valid'] != true) {
      throw const FormatException(
        'Test incomplete. Check for a locked crank or a closed ring gap.',
      );
    }
    if (data['focusCylinder'] != cylinder) {
      throw const FormatException('Test returned a different cylinder. Retry.');
    }
    num read(String key, {num? max}) {
      final n = data[key];
      if (n is! num || !n.isFinite || n < 0 || (max != null && n > max)) {
        throw const FormatException('The bench returned incomplete readings.');
      }
      return n;
    }

    pressure = read('compressionBar');
    leak = read('leakDownPct', max: 100);
    rings = read('ringLeakPct', max: 100);
    gasket = read('headGasketLeakPct', max: 100);
    gap = read('coldRingGapMm');
    nominalBore = read('ringNominalBoreMm');
    rpm = read('motoringRpm');
    if (rpm == 0) throw const FormatException('The engine did not turn.');
  }

  late final num pressure, leak, rings, gasket, gap, nominalBore, rpm;

  String get path {
    if (gasket > rings) {
      return 'More air escapes at the head gasket. New rings won’t fix that leak.';
    }
    if (rings > gasket) {
      return 'More air passes the rings into the crankcase. Check the end gap before replacing them.';
    }
    return 'Neither path dominates. Inspect the rings or cancel without changes.';
  }
}

class _RepairInspectorState extends State<RepairInspector> {
  _Step _step = _Step.choose;
  bool _practice = true;
  bool _busy = false;
  bool _stale = false;
  int _cylinder = 0;
  String? _error;
  _Reading? _before, _after;
  num? _fittedGap;

  bool get _active => _step != _Step.choose;
  bool get _canAdvance => widget.canService && !_busy && !_stale;

  @override
  void didUpdateWidget(RepairInspector oldWidget) {
    super.didUpdateWidget(oldWidget);
    if ((_active || _busy) &&
        (!widget.canService || (!_practice && widget.cylinder != _cylinder))) {
      _stale = true;
      _before = _after = null;
    }
  }

  Future<void> _advance({bool cancel = false}) async {
    if (_busy || (!cancel && !_canAdvance)) return;
    final step = _step;
    final op = cancel
        ? 'cancel'
        : !_active && !_practice
        ? 'beginRepair'
        : step.op;
    setState(() {
      _busy = true;
      _error = null;
      if (!_active) _cylinder = _practice ? 0 : widget.cylinder;
    });

    _Reading? result;
    try {
      final response = await benchCommand(op, {
        'cylinder': _cylinder,
        if (op == 'stage') 'stage': step.stage,
      });
      if (!mounted) return;
      final gap = response['coldRingGapMm'];
      _fittedGap = op == 'fit' && !_stale && gap is num && gap.isFinite && gap >= 0
          ? gap
          : null;
      if (op == 'test' && !_stale) {
        result = _Reading(response, _cylinder);
        if (_before != null && _before!.rpm != result.rpm) {
          throw const FormatException('Test speed changed. Repeat the test.');
        }
      }
    } catch (e) {
      if (!mounted) return;
      setState(() {
        _busy = false;
        if (!_active) _stale = false;
        _error = switch (e) {
          StateError() => e.message,
          FormatException() => e.message,
          _ => 'Workshop unavailable: $e',
        };
      });
      return;
    }

    final closing = cancel || step == _Step.review;
    setState(() {
      _busy = false;
      if (closing) {
        _before = _after = null;
        _stale = false;
        _step = _Step.choose;
      } else {
        if (step == _Step.baseline) _before = result;
        if (step == _Step.retest) _after = result;
        _step = _Step.values[step.index + 1];
      }
    });
    if (closing) {
      widget.onJobChanged(false);
      widget.onClose();
    } else {
      if (step == _Step.choose) widget.onJobChanged(true);
      if (!_stale && step.focus != null) widget.onFocus(step.focus!);
    }
  }

  String get _action => switch (_step) {
    _Step.choose => _practice ? 'Start practice' : 'Start repair',
    _Step.review => _practice ? 'Finish practice' : 'Save repair',
    _ => _step.action,
  };

  String get _guide => switch (_step) {
    _Step.choose => _practice
        ? 'A 54.50 mm rebore still has 54.00 mm rings. Find the leak and fit a matching set. Your build stays untouched.'
        : 'Test cylinder ${widget.cylinder + 1} on a copy of your engine. Only its rings change, and only if you save.',
    _Step.baseline =>
      'Measure peak gauge pressure with the inlet open, fuel and spark off. Then check where air escapes at top dead center.',
    _Step.trace => _before!.path,
    _Step.headOff =>
      'The bore is open. Lift the barrel straight off the piston to expose the ring grooves.',
    _Step.barrelOff =>
      'Check the ring in the bore, not loose on the piston. The bore sets the distance between the two ends.',
    _Step.gap =>
      'Old set: ${_before!.nominalBore.toStringAsFixed(2)} mm rings. '
          'An undersized ring leaves a wider path for gas. Heat changes the running gap.',
    _Step.fitted =>
      'The replacement set matches the bore. Align the ends with the locating pins and seat the rings in their grooves.',
    _Step.seated =>
      'Compress the rings as the barrel slides over the piston so the ends don’t catch on a port.',
    _Step.barrelOn =>
      'Refit the head to seal the chamber. The gasket, bore wear and tune are unchanged.',
    _Step.retest =>
      'Run the same cold compression and leak-down tests on the new rings. The previous readings describe the old set only.',
    _Step.review => _practice
        ? 'Finish to return to your build. Practice changes are discarded.'
        : 'Save to install only the new rings on cylinder ${_cylinder + 1}, or cancel to keep the old set.',
  };

  Widget _report() {
    final a = _before!;
    final b = _after;
    final improved = b != null && b.pressure > a.pressure && b.leak < a.leak;
    String compare(num before, num? after, int digits, String unit) {
      String format(num n) => '${n.toStringAsFixed(digits)}$unit';
      return after == null ? format(before) : '${format(before)} → ${format(after)}';
    }

    final readings = {
      'Peak gauge pressure': compare(a.pressure, b?.pressure, 2, ' bar'),
      'Leak-down': compare(a.leak, b?.leak, 1, '%'),
      'Cold end gap': compare(a.gap, b?.gap, 3, ' mm'),
      'Past rings': compare(a.rings, b?.rings, 1, '%'),
      'Head gasket': compare(a.gasket, b?.gasket, 1, '%'),
    };
    return Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
      if (b != null) Text(improved ? 'Higher compression, less leakage.'
          : 'The tests don’t show improvement in both readings.',
        style: TextStyle(color: improved ? _teal : _amber)),
      const SizedBox(height: 4),
      for (final e in readings.entries)
        DecoratedBox(decoration: const BoxDecoration(border: Border(bottom: BorderSide(color: Color(0xff323a3d)))),
          child: Padding(padding: const EdgeInsets.symmetric(vertical: 3), child: Wrap(
            alignment: WrapAlignment.spaceBetween, spacing: 5, children: [
              Text(e.key, style: const TextStyle(fontSize: 13, color: _muted)),
              Text(e.value, style: const TextStyle(fontSize: 14, fontFeatures: [FontFeature.tabularFigures()], fontWeight: FontWeight.w600)),
            ],
          ))),
      const SizedBox(height: 6),
      Text('Simulated · 20 °C · ${a.rpm.round()} rpm · air only',
        style: const TextStyle(color: _muted, fontSize: 12)),
    ]);
  }

  Widget _body() {
    final gap = _step == _Step.gap ? _before?.gap : _fittedGap;
    return Column(
      crossAxisAlignment: CrossAxisAlignment.start,
      spacing: 8,
      children: [
        if (_error != null)
          Semantics(
            liveRegion: true,
            child: Text(_error!, style: const TextStyle(color: Color(0xffffa197))),
          ),
        if (_stale)
          const Text('Engine or cylinder changed. Cancel and start a new job.')
        else ...[
          if (!_active)
            Wrap(
              spacing: 8,
              children: [
                for (final practice in [true, false])
                  ChoiceChip(
                    label: Text(practice ? 'Practice' : 'Cylinder ${widget.cylinder + 1}'),
                    selected: _practice == practice,
                    showCheckmark: false,
                    selectedColor: _amber,
                    backgroundColor: _background,
                    labelStyle: TextStyle(color: _practice == practice ? _background : _ink),
                    onSelected: _busy
                        ? null
                        : (_) => setState(() {
                            _practice = practice;
                            _error = null;
                          }),
                  ),
              ],
            )
          else
            Text(
              '${_practice ? 'PRACTICE' : 'CYL ${_cylinder + 1}'}  /  ${_step.index} of ${_Step.review.index}',
              style: const TextStyle(color: _amber, fontWeight: FontWeight.w600),
            ),
          if (!widget.canService)
            const Text('Stop the engine before servicing.', style: TextStyle(color: _amber)),
          Semantics(
            header: true,
            child: Text(
              _step.title,
              style: const TextStyle(fontSize: 18, fontWeight: FontWeight.w700),
            ),
          ),
          if (gap != null)
            Text(
              'Cold end gap: ${gap.toStringAsFixed(3)} mm',
              style: const TextStyle(color: _amber, fontWeight: FontWeight.w600),
            ),
          if (_step == _Step.review) _report(),
          Text(_guide, style: const TextStyle(color: _muted)),
          if (_step == _Step.trace) _report(),
        ],
      ],
    );
  }

  Widget _actions({required bool compact}) {
    final close = _active ? () => _advance(cancel: true) : widget.onClose;
    final label = _active ? 'Cancel' : 'Close';
    return Row(
      children: [
        if (compact)
          IconButton(
            tooltip: label,
            onPressed: _busy ? null : close,
            icon: const Icon(Icons.close, color: _muted),
          )
        else
          TextButton(
            style: TextButton.styleFrom(
              foregroundColor: _muted,
              minimumSize: const Size(48, 48),
            ),
            onPressed: _busy ? null : close,
            child: Text(label),
          ),
        const SizedBox(width: 8),
        Expanded(
          child: FilledButton(
            key: const Key('repair-primary'),
            style: FilledButton.styleFrom(
              backgroundColor: _amber,
              foregroundColor: _background,
              disabledBackgroundColor: const Color(0xff30373c),
              disabledForegroundColor: _muted,
              minimumSize: const Size(48, 48),
              padding: const EdgeInsets.symmetric(horizontal: 8, vertical: 8),
              shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(8)),
            ),
            onPressed: _canAdvance ? _advance : null,
            child: Text(_busy ? 'Working…' : _action, textAlign: TextAlign.center),
          ),
        ),
      ],
    );
  }

  @override
  Widget build(BuildContext context) {
    return Material(
      color: _background,
      textStyle: const TextStyle(color: _ink, fontSize: 15, height: 1.35),
      child: Padding(
        padding: const EdgeInsets.fromLTRB(12, 6, 12, 8),
        child: LayoutBuilder(
          builder: (context, box) {
            final body = _body();
            final scale = MediaQuery.textScalerOf(context).scale(15) / 15;
            final actions = _actions(compact: box.maxWidth < 230 * scale);
            final key = ValueKey((_step, _error, _stale));
            // If the keyboard or large type leaves no room for a pinned footer,
            // keep both the instructions and the action reachable by scrolling.
            if (!box.hasBoundedHeight || box.maxHeight < 100 * scale) {
              return SingleChildScrollView(
                key: key,
                child: Column(spacing: 8, children: [body, actions]),
              );
            }
            return Column(
              crossAxisAlignment: CrossAxisAlignment.stretch,
              children: [
                Expanded(child: SingleChildScrollView(key: key, child: body)),
                const SizedBox(height: 8),
                actions,
              ],
            );
          },
        ),
      ),
    );
  }
}
