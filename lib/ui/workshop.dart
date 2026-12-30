import 'dart:convert';

import 'package:flutter/material.dart';

import 'bench_specs.dart';
import 'engine_state.dart';
import 'inspection.dart';
import 'instruments.dart';

// Enum names are the wire keys. Keep the slider, keypad and decoder in sync.
enum _Dial {
  carbMm('Carb bore', ' mm', 28, 22, 36, .5,
      'A larger throat trades low-speed air velocity for more flow.'),
  pilotPct('Pilot fuel', '%', 100, 75, 125, 1,
      'Fuel at idle and small openings. Above 100% runs richer.'),
  mainPct('Main fuel', '%', 100, 75, 125, 1,
      'Fuel at wide throttle. Below 100% runs leaner.'),
  advanceDeg('Advance trim', '°', 0, -6, 6, .5,
      'Running spark only. Positive fires earlier, negative later.'),
  flywheelKg('Flywheel mass', ' kg', 0, 0, 2, .05,
      'Adds a solid disk of 90 mm radius. More mass slows RPM changes.'),
  reedPct('Reed stiffness', '%', 100, 60, 150, 5,
      'Stiffer petals need more pressure to open. Travel stays separate.'),
  coolingPct('Cooling', '%', 100, 50, 150, 5,
      'Higher values shed heat faster. 100% is stock cooling.');

  const _Dial(this.label, this.unit, this.stock, this.min, this.max, this.step,
      this.description);

  final String label, unit, description;
  final double stock, min, max, step;
  int get divisions => ((max - min) / step).round();

  double read(Object? value) => value is num && value.isFinite
      ? value.clamp(min, max).toDouble()
      : stock;

  // Divide last so e.g. 3 ticks of flywheel mass compare exactly to 0.15.
  double snap(double value) =>
      min + ((value - min) / step).round() * (max - min) / divisions;

  String format(double value) {
    final sign = this == advanceDeg && value > 0 ? '+' : '';
    return '$sign${_number(value)}$unit';
  }
}

String _number(double value) =>
    value == value.roundToDouble() ? value.toStringAsFixed(0) : value.toString();

@immutable
class EngineTuneValues {
  const EngineTuneValues() : _values = const {};
  EngineTuneValues._(Map<_Dial, double> values) : _values = Map.unmodifiable(values);

  factory EngineTuneValues.fromMap(Object? map) {
    if (map is! Map) return const EngineTuneValues();
    return EngineTuneValues._({
      for (final dial in _Dial.values) dial: dial.read(map[dial.name]),
    });
  }

  final Map<_Dial, double> _values;
  double _get(_Dial dial) => _values[dial] ?? dial.stock;
  double get carbMm => _get(_Dial.carbMm);
  double get pilotPct => _get(_Dial.pilotPct);
  double get mainPct => _get(_Dial.mainPct);
  double get advanceDeg => _get(_Dial.advanceDeg);
  double get flywheelKg => _get(_Dial.flywheelKg);
  double get reedPct => _get(_Dial.reedPct);
  double get coolingPct => _get(_Dial.coolingPct);

  EngineTuneValues _edit(_Dial dial, double value) =>
      EngineTuneValues._({..._values, dial: dial.snap(value)});

  bool sameAs(EngineTuneValues other) =>
      _Dial.values.every((dial) => _get(dial) == other._get(dial));

  Map<String, double> toMap() => {
    for (final dial in _Dial.values) dial.name: _get(dial),
  };
}

class _Build {
  const _Build(this.name, this.geometry, this.tune, this.spec);

  final BenchSpec? spec;

  bool matches(EngineConfigValues g, EngineTuneValues t, BenchSpec? s) =>
      geometry.sameAs(g) && tune.sameAs(t) &&
      (spec == null || (s != null && spec!.changes(s).isEmpty));

  final String name;
  final EngineConfigValues geometry;
  final EngineTuneValues tune;

  Map<String, Object> toJson() => {
    'name': name,
    'geometry': geometry.toMap(),
    'tune': tune.toMap(),
    if (spec != null) 'spec': spec!.values,
  };

  static List<_Build> decode(String library) {
    if (library.isEmpty) return const [];
    final Object? data;
    try {
      data = jsonDecode(library);
    } on FormatException {
      return const [];
    }
    if (data is! List) return const [];

    final builds = <_Build>[];
    final keys = const EngineConfigValues().toMap().keys.where(
      (key) =>
          key != 'cylinders' &&
          key != 'maxMeanPistonSpeed' &&
          key != 'pipeLength',
    );
    for (final item in data) {
      if (item is! Map) continue;
      final name = item['name'];
      final g = item['geometry'];
      if (name is! String || name.trim().isEmpty || g is! Map || item['tune'] is! Map) {
        continue;
      }
      // Reject incomplete geometry without losing unrelated saved builds.
      // Builds saved before v0.11 have no cylinder count (single); before
      // v0.13 have no MPS ceiling or pipe length (21 m/s, automatic pipe).
      if (!keys.every((key) => g[key] is num && (g[key] as num).isFinite)) {
        continue;
      }
      double field(String key) => (g[key] as num).toDouble();
      double optional(String key, double fallback) {
        final value = g[key];
        return value is num && value.isFinite ? value.toDouble() : fallback;
      }
      final count = g['cylinders'];
      final geometry = EngineConfigValues(
        bore: field('bore'),
        stroke: field('stroke'),
        rod: field('rod'),
        compression: field('compression'),
        exhaustTiming: field('exhaustTiming'),
        transferTiming: field('transferTiming'),
        reedLift: field('reedLift'),
        cylinders: count is num && count.isFinite
            ? count.toInt().clamp(configCylindersMin, configCylindersMax)
            : 1,
        maxMeanPistonSpeed: optional('maxMeanPistonSpeed', 21.0),
        pipeLength: optional('pipeLength', 0.0),
      ).clamped();
      BenchSpec? spec;
      if (item.containsKey('spec')) {
        if (item['spec'] is! Map) continue;
        try {
          spec = BenchSpec.fromMap(item['spec']);
        } on FormatException {
          continue;
        }
      }
      builds.add(_Build(name.trim(), geometry, EngineTuneValues.fromMap(item['tune']), spec));
    }
    return builds;
  }
}

bool sameGeometryShape(EngineConfigValues a, EngineConfigValues b) =>
    a.copyWith(cylinders: b.cylinders).sameAs(b);

String _geometryName(EngineConfigValues geometry) {
  final count = geometry.cylinders;
  final suffix = count > 1 ? ' × $count' : '';
  for (final preset in enginePresets) {
    if (sameGeometryShape(geometry, preset.values)) return '${preset.name}$suffix';
  }
  return 'Custom$suffix ${_number(geometry.bore)} × ${_number(geometry.stroke)} mm';
}

String _tuneTag(EngineTuneValues tune) =>
    tune.sameAs(const EngineTuneValues()) ? '' : ' · Tuned';

/// The most recently saved exact match wins when multiple names share a setup.
String workshopBuildName(
  String library,
  EngineConfigValues geometry,
  EngineTuneValues tune, [
  BenchSpec? spec,
]) {
  for (final build in _Build.decode(library)) {
    if (build.matches(geometry, tune, spec)) {
      return '${build.name}${_tuneTag(tune)}';
    }
  }
  return '${_geometryName(geometry)}${_tuneTag(tune)}';
}

enum WorkshopPane { tuner, builds }

const _hint = TextStyle(color: InkTone.muted, fontSize: 12, height: 1.35);

/// Draft controls only. The parent owns scrolling, persistence and applying edits.
class WorkshopPanel extends StatefulWidget {
  const WorkshopPanel({
    super.key,
    required this.geometry,
    required this.tune,
    required this.onTune,
    required this.onLoad,
    required this.library,
    required this.onLibrary,
    this.geometryEditor,
    this.onPageChanged,
    this.pane,
    this.dials,
    this.spec,
    this.onLoadBuild,
    this.onFocus,
  });

  // Spatial navigation is controlled by the enclosing inspector. The legacy
  // console retains its own tabs, including swipe navigation.
  final WorkshopPane? pane;
  final List<String>? dials;
  final BenchSpec? spec;
  final void Function(EngineConfigValues, EngineTuneValues, BenchSpec?)? onLoadBuild;
  final ValueChanged<int>? onFocus;

  final Widget? geometryEditor;
  final VoidCallback? onPageChanged;

  final EngineConfigValues geometry;
  final EngineTuneValues tune;
  final ValueChanged<EngineTuneValues> onTune;
  final void Function(EngineConfigValues, EngineTuneValues) onLoad;
  final String library;
  final ValueChanged<String> onLibrary;

  @override
  State<WorkshopPanel> createState() => _WorkshopPanelState();
}

class _WorkshopPanelState extends State<WorkshopPanel> {
  WorkshopPane? _open;
  late List<_Build> _builds = _Build.decode(widget.library);

  @override
  void didUpdateWidget(WorkshopPanel oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (widget.library != oldWidget.library) {
      _builds = _Build.decode(widget.library);
    }
  }

  Future<String?> _prompt({
    required String title,
    required String hint,
    required String action,
    required String? Function(String) validate,
    String? initial,
    TextInputType? keyboard,
  }) {
    final field = GlobalKey<FormFieldState<String>>();
    return showDialog<String>(
      context: context,
      builder: (context) {
        void submit() {
          final state = field.currentState!;
          if (state.validate()) Navigator.pop(context, state.value!.trim());
        }

        return AlertDialog(
          scrollable: true,
          backgroundColor: InkTone.panel,
          insetPadding: const EdgeInsets.symmetric(horizontal: 16, vertical: 12),
          title: Text(title, style: const TextStyle(color: InkTone.ink, fontSize: 18)),
          content: Column(
            crossAxisAlignment: CrossAxisAlignment.stretch,
            mainAxisSize: MainAxisSize.min,
            children: [
              Text(hint, style: _hint),
              const SizedBox(height: 12),
              TextFormField(
                key: field,
                autofocus: true,
                selectAllOnFocus: true,
                initialValue: initial,
                keyboardType: keyboard,
                textInputAction: TextInputAction.done,
                style: const TextStyle(color: InkTone.ink, fontFeatures: digits),
                decoration: const InputDecoration(
                  border: OutlineInputBorder(),
                  errorMaxLines: 3,
                  isDense: true,
                ),
                validator: (value) => validate(value?.trim() ?? ''),
                onFieldSubmitted: (_) => submit(),
              ),
            ],
          ),
          actions: [
            TextButton(onPressed: () => Navigator.pop(context), child: const Text('Cancel')),
            FilledButton(onPressed: submit, child: Text(action)),
          ],
        );
      },
    );
  }

  Future<void> _enter(_Dial dial) async {
    double? parse(String text) => double.tryParse(text.replaceAll(',', '.'));
    final text = await _prompt(
      title: dial.label,
      hint: '${dial.format(dial.min)} to ${dial.format(dial.max)}'
          ' · Step ${_number(dial.step)}${dial.unit}\nStock ${dial.format(dial.stock)}',
      initial: _number(widget.tune._get(dial)),
      keyboard: TextInputType.numberWithOptions(signed: dial.min < 0, decimal: dial.step < 1),
      action: 'Set',
      validate: (text) {
        final value = parse(text);
        if (value == null || !value.isFinite || value < dial.min || value > dial.max) {
          return 'Enter a number in range.';
        }
        if (value != dial.snap(value)) return 'Use steps of ${_number(dial.step)}.';
        return null;
      },
    );
    if (mounted && text != null) widget.onTune(widget.tune._edit(dial, parse(text)!));
  }

  Future<bool> _confirm(String action, String name, String detail) async {
    final confirmed = await showDialog<bool>(
      context: context,
      builder: (context) => AlertDialog(
        scrollable: true,
        backgroundColor: InkTone.panel,
        title: Text('$action “$name”?', style: const TextStyle(color: InkTone.ink)),
        content: Text(detail, style: const TextStyle(color: InkTone.muted)),
        actions: [
          TextButton(onPressed: () => Navigator.pop(context), child: const Text('Cancel')),
          FilledButton(
            onPressed: () => Navigator.pop(context, true),
            style: FilledButton.styleFrom(backgroundColor: InkTone.stop, foregroundColor: InkTone.bed),
            child: Text(action),
          ),
        ],
      ),
    );
    return confirmed == true;
  }

  // Preserve other records byte-for-value, including newer fields this client
  // doesn't understand. Don't turn a failed load into an empty library.
  void _update(String name, [_Build? replacement]) {
    Object? source;
    try {
      source = widget.library.isEmpty ? [] : jsonDecode(widget.library);
    } on FormatException {
      source = null;
    }
    if (source is! List) {
      ScaffoldMessenger.of(context).showSnackBar(const SnackBar(
        content: Text('Cannot read saved builds. The library was not changed.')));
      return;
    }
    final remaining = [
      if (replacement != null) replacement,
      for (final item in source)
        if (item is! Map || item['name'] is! String ||
            (item['name'] as String).trim().toLowerCase() != name.toLowerCase()) item,
    ];
    widget.onLibrary(remaining.isEmpty ? '' : jsonEncode(remaining));
  }

  Future<void> _save() async {
    final name = await _prompt(
      title: 'Build name',
      hint: widget.spec == null ? 'Save the draft geometry and tune together.'
          : 'Save geometry, parts, tune and fluids. Wear stays with the engine.',
      action: 'Save',
      validate: (value) => value.isEmpty || value.characters.length > 32
          ? 'Use 1 to 32 characters.'
          : null,
    );
    if (!mounted || name == null) return;
    bool matches(_Build build) => build.name.toLowerCase() == name.toLowerCase();
    if (_builds.any(matches)) {
      final replace = await _confirm('Replace', name, 'Overwrite the entire saved build?');
      if (!mounted || !replace) return;
    }
    _update(name, _Build(name, widget.geometry.clamped(), widget.tune, widget.spec));
  }

  Future<void> _delete(_Build build) async {
    final remove = await _confirm('Delete', build.name, 'Your current draft will not change.');
    if (!mounted || !remove) return;
    _update(build.name);
  }

  void _show(WorkshopPane? pane) {
    setState(() => _open = pane);
    widget.onPageChanged?.call();
  }

  Widget _tab(WorkshopPane? pane, String label) => Expanded(
    child: Semantics(
      selected: pane == _open,
      button: true,
      child: InkWell(
        key: Key('workshop-${pane?.name ?? 'geometry'}'),
        onTap: () => _show(pane == _open ? null : pane),
        child: Container(
          height: 34, alignment: Alignment.center,
          decoration: BoxDecoration(border: Border(bottom: BorderSide(
            color: pane == _open ? InkTone.ink : InkTone.edge, width: pane == _open ? 2 : 1))),
          child: FittedBox(fit: BoxFit.scaleDown, child: Text(label,
            style: TextStyle(fontSize: 13, color: pane == _open ? InkTone.ink : InkTone.muted))),
        ),
      ),
    ),
  );

  Widget _control(_Dial dial) {
    final value = widget.tune._get(dial);
    final changed = value != dial.stock;
    void focus() => widget.onFocus?.call(switch (dial) {
      _Dial.advanceDeg => 11,
      _Dial.flywheelKg => 2,
      _Dial.coolingPct => 10,
      _ => 3,
    });
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: [
        Wrap(
          alignment: WrapAlignment.spaceBetween,
          crossAxisAlignment: WrapCrossAlignment.center,
          spacing: 6,
          children: [
            Text(dial.label, style: const TextStyle(color: InkTone.ink, fontWeight: FontWeight.w600)),
            Tooltip(
              message: 'Enter ${dial.label}',
              child: TextButton(
                key: Key('tune-value-${dial.name}'),
                onPressed: () { focus(); _enter(dial); },
                style: TextButton.styleFrom(
                  shape: keyShape,
                  backgroundColor: changed ? InkTone.selected : InkTone.key,
                  foregroundColor: changed ? InkTone.accent : InkTone.ink,
                  minimumSize: const Size(84, 36),
                  padding: const EdgeInsets.symmetric(horizontal: 10, vertical: 6),
                  textStyle: const TextStyle(fontFeatures: digits, fontWeight: FontWeight.w700),
                ),
                child: Text(dial.format(value)),
              ),
            ),
          ],
        ),
        Text(dial.description, style: _hint),
        Slider(
          key: Key('tune-${dial.name}'),
          value: value,
          min: dial.min,
          max: dial.max,
          divisions: dial.divisions,
          onChangeStart: (_) => focus(),
          activeColor: widget.pane != null ? InkTone.warning : changed ? InkTone.running : InkTone.accent,
          inactiveColor: InkTone.edge,
          semanticFormatterCallback: (v) => '${dial.label} ${dial.format(dial.snap(v))}',
          onChanged: (v) => widget.onTune(widget.tune._edit(dial, v)),
        ),
      ],
    );
  }

  Widget _saved(_Build build) {
    final matches = build.matches(widget.geometry, widget.tune, widget.spec);
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: [
        const Divider(color: InkTone.edge),
        Row(
          children: [
            Expanded(
              child: Text(
                build.name,
                style: TextStyle(color: matches ? InkTone.running : InkTone.ink, fontWeight: FontWeight.w700),
              ),
            ),
            IconButton(
              tooltip: 'Load ${build.name}',
              onPressed: () {
                final load = widget.onLoadBuild;
                if (load == null) {
                  widget.onLoad(build.geometry, build.tune);
                } else {
                  load(build.geometry, build.tune, build.spec);
                }
              },
              icon: const Icon(Icons.file_download_outlined, color: InkTone.accent),
            ),
            IconButton(
              tooltip: 'Delete ${build.name}',
              onPressed: () => _delete(build),
              icon: const Icon(Icons.delete_outline, color: InkTone.stop),
            ),
          ],
        ),
        Text(
          '${_geometryName(build.geometry)} · '
          '${build.geometry.cylinders > 1 ? '${build.geometry.totalDisplacementCc.toStringAsFixed(1)} cc total' : '${build.geometry.displacementCc.toStringAsFixed(1)} cc'}'
          '${_tuneTag(build.tune)}${matches ? ' · Current draft' : ''}',
          style: _hint,
        ),
      ],
    );
  }

  @override
  Widget build(BuildContext context) {
    final stock = widget.tune.sameAs(const EngineTuneValues());
    final pages = [if (widget.geometryEditor != null) null, ...WorkshopPane.values];
    final index = pages.indexOf(_open);
    final pane = widget.pane ?? _open;
    final dials = widget.dials;
    if (dials != null) {
      return Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
        for (final dial in _Dial.values)
          if (dials.contains(dial.name)) _control(dial),
      ]);
    }
    final content = Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: [
        if (widget.pane == null) Row(spacing: 6, children: [
          if (widget.geometryEditor != null) _tab(null, 'Geometry'),
          _tab(WorkshopPane.tuner, 'Tune'),
          _tab(WorkshopPane.builds, 'Builds (${_builds.length})'),
        ]),
        if (_open == null && widget.geometryEditor != null) widget.geometryEditor!,
        if (pane == WorkshopPane.tuner) ...[
          Wrap(
            alignment: WrapAlignment.spaceBetween,
            crossAxisAlignment: WrapCrossAlignment.center,
            children: [
              const Text('Tap a value to type.', style: _hint),
              TextButton(
                onPressed: stock ? null : () => widget.onTune(const EngineTuneValues()),
                child: const Text('Stock tune'),
              ),
            ],
          ),
          const SectionTitle('Carburetion'),
          const Text('Jet percentages scale fuel flow, not jet diameter.', style: _hint),
          for (final dial in _Dial.values) ...[
            if (dial == _Dial.advanceDeg) const SectionTitle('Ignition & inertia'),
            if (dial == _Dial.reedPct) const SectionTitle('Reeds & cooling'),
            _control(dial),
          ],
        ] else if (pane == WorkshopPane.builds) ...[
          const SizedBox(height: 8),
          FilledButton(
            style: FilledButton.styleFrom(
              shape: keyShape,
              backgroundColor: InkTone.accent,
              foregroundColor: InkTone.bed,
            ),
            onPressed: _save,
            child: const Text('Save build'),
          ),
          const SizedBox(height: 6),
          Text(widget.spec == null
              ? 'Loading a build replaces the draft geometry and tune without applying them.'
              : 'Load to preview. Older builds without part data keep your draft parts and fluids.',
            style: _hint),
          for (final build in _builds) _saved(build),
        ],
        if (_open != null) const Divider(color: InkTone.edge, height: 10),
      ],
    );
    return widget.pane != null ? content : PageSequence(
      onStep: (delta) => _show(pages[(index + delta) % pages.length]),
      child: content,
    );
  }
}
