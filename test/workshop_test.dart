import 'package:cylinderworks/ui/engine_state.dart';
import 'package:cylinderworks/ui/workshop.dart';
import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';

// Own the draft and the serialized library exactly as the parent panel does.
class _Draft {
  _Draft({
    this.geometry = const EngineConfigValues(),
    this.tune = const EngineTuneValues(),
    this.library = '',
  });

  EngineConfigValues geometry;
  EngineTuneValues tune;
  String library;
  int loads = 0;

  Widget host() => MaterialApp(
    theme: ThemeData.dark(),
    home: Scaffold(
      body: SingleChildScrollView(
        padding: const EdgeInsets.symmetric(horizontal: 12),
        child: Column(
          children: [
            StatefulBuilder(
              builder: (context, update) => WorkshopPanel(
                geometry: geometry,
                tune: tune,
                library: library,
                onTune: (next) => update(() => tune = next),
                onLibrary: (next) => update(() => library = next),
                onLoad: (g, t) => update(() {
                  loads++;
                  geometry = g;
                  tune = t;
                }),
              ),
            ),
            const Text('Geometry editor'),
          ],
        ),
      ),
    ),
  );
}

Future<void> _tap(WidgetTester tester, Finder target) async {
  await tester.ensureVisible(target);
  await tester.pumpAndSettle();
  await tester.tap(target);
  await tester.pumpAndSettle();
}

Future<void> _save(WidgetTester tester, String name) async {
  await _tap(tester, find.text('Save build'));
  await tester.enterText(find.byType(TextFormField), name);
  await _tap(tester, find.text('Save'));
}

void main() {
  const stock = EngineTuneValues();
  final tuner = find.byKey(const Key('workshop-tuner'));
  final builds = find.byKey(const Key('workshop-builds'));

  test('tune map uses stable wire order and finite, independently clamped values', () {
    expect(stock.toMap().keys, [
      'carbMm', 'pilotPct', 'mainPct', 'advanceDeg', 'flywheelKg', 'reedPct', 'coolingPct',
    ]);
    expect(stock.toMap().values, [28, 100, 100, 0, 0, 100, 100]);
    for (final invalid in [null, 'bad', [], {'mainPct': 'rich'}, {'pilotPct': double.nan}]) {
      expect(EngineTuneValues.fromMap(invalid).sameAs(stock), isTrue);
    }
    final tune = EngineTuneValues.fromMap({
      'engineId': 1,
      'carbMm': 50,
      'pilotPct': -10,
      'mainPct': 140,
      'advanceDeg': -7,
      'flywheelKg': double.infinity,
      'reedPct': 20,
      'coolingPct': 200,
    });
    expect(tune.toMap().values, [36, 75, 125, -6, 0, 60, 150]);
    final copy = tune.toMap();
    expect(EngineTuneValues.fromMap(copy).sameAs(tune), isTrue);
    copy['carbMm'] = 28;
    expect(tune.carbMm, 36);
    expect(tune.sameAs(EngineTuneValues.fromMap(copy)), isFalse);
    expect(EngineTuneValues.fromMap({for (final key in copy.keys) key: -999}).toMap().values,
        [22, 75, 75, -6, 0, 60, 50]);
    expect(EngineTuneValues.fromMap({for (final key in copy.keys) key: 999}).toMap().values,
        [36, 125, 125, 6, 2, 150, 150]);
  });

  test('unmatched builds use a geometry signature and mark non-stock tunes', () {
    for (final preset in enginePresets) {
      expect(workshopBuildName('', preset.values, stock), preset.name);
    }
    const custom = EngineConfigValues(bore: 53.5);
    final tune = EngineTuneValues.fromMap({'mainPct': 105});
    expect(workshopBuildName('not json', custom, tune), 'Custom 53.5 × 54.5 mm · Tuned');
    expect(workshopBuildName('[false, {}, {"name":"x"}]', custom, stock), 'Custom 53.5 × 54.5 mm');
  });

  testWidgets('seven discrete controls stage changes; Stock tune leaves geometry alone', (tester) async {
    final geometry = enginePresets.last.values;
    final draft = _Draft(geometry: geometry);
    await tester.pumpWidget(draft.host());
    expect(find.byType(Slider), findsNothing);
    expect(find.text('Geometry editor').hitTestable(), findsOneWidget);
    await _tap(tester, tuner);
    final sliders = tester.widgetList<Slider>(find.byType(Slider));
    expect(sliders.map((s) => s.divisions), [28, 50, 50, 24, 40, 18, 20]);
    expect(sliders.map((s) => s.value), stock.toMap().values);
    final pilot = find.byKey(const Key('tune-pilotPct'));
    await tester.ensureVisible(pilot);
    await tester.pumpAndSettle();
    await tester.drag(pilot, const Offset(800, 0));
    await tester.pumpAndSettle();
    expect(draft.tune.pilotPct, 125);
    expect(draft.tune.mainPct, 100);
    await _tap(tester, find.text('Stock tune'));
    expect(draft.tune.sameAs(stock), isTrue);
    expect(draft.geometry.sameAs(geometry), isTrue);
    expect(draft.library, isEmpty);
    expect(draft.loads, 0);
    await _tap(tester, tuner);
    expect(find.byType(Slider), findsNothing);
  });

  testWidgets('named builds survive remount, load both drafts and delete independently', (tester) async {
    const geometry = EngineConfigValues(
      bore: 55.5, stroke: 51, rod: 102, compression: 12.4,
      exhaustTiming: 97, transferTiming: 121, reedLift: 4.1,
    );
    final tune = EngineTuneValues.fromMap({
      'carbMm': 30.5, 'pilotPct': 99, 'mainPct': 108, 'advanceDeg': -1.5,
      'flywheelKg': .15, 'reedPct': 90, 'coolingPct': 115,
    });
    final first = _Draft(geometry: geometry, tune: tune);
    await tester.pumpWidget(first.host());
    await _tap(tester, builds);
    await _save(tester, '  Trail #1  ');
    expect(first.loads, 0);
    expect(workshopBuildName(first.library, geometry, tune), 'Trail #1 · Tuned');
    expect(workshopBuildName(first.library, geometry, stock), isNot(contains('Trail #1')));
    expect(workshopBuildName(first.library, const EngineConfigValues(), tune), 'Stock · Tuned');

    await tester.pumpWidget(const SizedBox.shrink());
    final second = _Draft(library: first.library);
    await tester.pumpWidget(second.host());
    await _tap(tester, builds);
    await _save(tester, 'Factory');
    await _tap(tester, find.byTooltip('Load Trail #1'));
    expect(second.loads, 1);
    expect(second.geometry.sameAs(geometry), isTrue);
    expect(second.tune.sameAs(tune), isTrue);
    final saved = second.library;
    await _tap(tester, find.byTooltip('Delete Trail #1'));
    await _tap(tester, find.text('Cancel'));
    expect(second.library, saved);
    await _tap(tester, find.byTooltip('Delete Trail #1'));
    await _tap(tester, find.text('Delete'));
    expect(find.text('Trail #1'), findsNothing);
    expect(second.tune.sameAs(tune), isTrue);
    expect(second.geometry.sameAs(geometry), isTrue);
    await _tap(tester, find.byTooltip('Load Factory'));
    expect(second.geometry.isStock, isTrue);
    expect(second.tune.sameAs(stock), isTrue);
    await _tap(tester, find.byTooltip('Delete Factory'));
    await _tap(tester, find.text('Delete'));
    expect(second.library, '');
  });

  testWidgets('duplicate names require confirmation before replacing a snapshot', (tester) async {
    final draft = _Draft();
    await tester.pumpWidget(draft.host());
    await _tap(tester, builds);
    await _save(tester, 'Track');
    final original = draft.library;
    await _tap(tester, tuner);
    await _tap(tester, find.byKey(const Key('tune-value-carbMm')));
    await tester.enterText(find.byType(TextFormField), '29.5');
    await _tap(tester, find.text('Set'));
    await _tap(tester, builds);
    await _save(tester, 'track');
    await _tap(tester, find.text('Cancel'));
    expect(draft.library, original);
    await _save(tester, 'track');
    await _tap(tester, find.text('Replace'));
    expect(find.text('Builds (1)'), findsOneWidget);
    expect(workshopBuildName(draft.library, draft.geometry, stock), 'Stock');
    expect(workshopBuildName(draft.library, draft.geometry, draft.tune), 'track · Tuned');
  });

  testWidgets('320 × 568 at 1.8×: signed entry, step validation, scrolling and long names', (tester) async {
    tester.view.devicePixelRatio = 1;
    tester.view.physicalSize = const Size(320, 568);
    tester.platformDispatcher.textScaleFactorTestValue = 1.8;
    addTearDown(tester.view.resetPhysicalSize);
    addTearDown(tester.view.resetDevicePixelRatio);
    addTearDown(tester.platformDispatcher.clearTextScaleFactorTestValue);
    final draft = _Draft();
    await tester.pumpWidget(draft.host());
    await _tap(tester, tuner);
    await _tap(tester, find.byKey(const Key('tune-value-advanceDeg')));
    final field = find.byType(TextFormField);
    await tester.enterText(field, '-7');
    await _tap(tester, find.text('Set'));
    expect(draft.tune.advanceDeg, 0);
    expect(field, findsOneWidget);
    await tester.enterText(field, '-2.5');
    await _tap(tester, find.text('Set'));
    expect(draft.tune.advanceDeg, -2.5);
    await _tap(tester, find.byKey(const Key('tune-value-flywheelKg')));
    await tester.enterText(field, '0.13');
    await _tap(tester, find.text('Set'));
    expect(draft.tune.flywheelKg, 0);
    await tester.enterText(field, '0,15');
    await _tap(tester, find.text('Set'));
    expect(draft.tune.flywheelKg, .15);
    expect(draft.tune.advanceDeg, -2.5);
    await tester.ensureVisible(find.text('Geometry editor'));
    await tester.pumpAndSettle();
    expect(find.text('Geometry editor').hitTestable(), findsOneWidget);
    await _tap(tester, builds);
    expect(find.byType(Slider), findsNothing);
    await _save(tester, 'LongBuildNameForNarrowScreens');
    expect(find.text('LongBuildNameForNarrowScreens'), findsOneWidget);
    expect(tester.takeException(), isNull);
  });
}
