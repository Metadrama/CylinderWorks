import 'dart:convert';

import 'package:cylinderworks/ui/bench_specs.dart';
import 'package:cylinderworks/ui/engine_controls.dart';
import 'package:cylinderworks/ui/parts_editor.dart';
import 'package:cylinderworks/ui/precision_reel.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';

const _spec = {
  'fuelPreset': 0, 'ron': 95, 'ethanolPct': 0, 'oilType': 0, 'oilRatio': 40,
  'crankSeal': 0, 'baseGasketMm': .5, 'headGasketMm': .5, 'baseMaterial': 0,
  'headMaterial': 0, 'headTorqueNm': 24, 'headTorqueSpreadPct': 0,
  'borePlating': 0, 'pistonAlloy': 0, 'coldClearanceMm': .055,
  'ringCount': 2, 'ringProfile': 0, 'ringCoating': 0,
  'ringNominalBoreMm': 54, 'coldEndGapMm': .28,
};

class _Host {
  final key = GlobalKey<EngineControlsPanelState>();
  EngineControlsPanelState get panel => key.currentState!;
  final calls = <Map<String, dynamic>>[];
  final focus = <int>[], pages = <int>[];
  final controls = <String, dynamic>{'engineId': 1, 'cycleDeg': 360,
    'configBore': 54.5, 'configCylinders': 2, 'cylinders': 2};
  Map<String, dynamic> spec = {..._spec};
  bool failApply = false, validTest = true, failSpec = false;
  int repairs = 0;
  String library = '';

  Future<Object?> handle(MethodCall call) async {
    switch (call.method) {
      case 'getControls':
        return controls;
      case 'setFocusCylinder':
        controls['focusCylinder'] = call.arguments['slot'];
        return controls;
      case 'getWorkshop':
        return jsonEncode({'library': library});
      case 'saveWorkshop':
        final data = jsonDecode(call.arguments['data']) as Map;
        expect(data.keys, ['library']);
        library = data['library'];
        return true;
      case 'benchCommand':
        final args = jsonDecode(call.arguments['json']) as Map<String, dynamic>;
        calls.add(args);
        switch (args['op']) {
          case 'spec':
            if (failSpec) return '{"ok":false,"error":"No parts"}';
            return jsonEncode({'ok': true, ...spec});
          case 'preview':
            return jsonEncode({'ok': true, 'coldRingGapMm': BenchSpec.fromMap(args).gap(args['bore'])});
          case 'apply':
            if (failApply) return '{"ok":false,"error":"Rejected draft"}';
            controls['configBore'] = args['bore'];
            controls['advanceDeg'] = args['advanceDeg'];
            spec = BenchSpec.fromMap(args).values;
            return jsonEncode({'ok': true, ...spec});
          case 'test':
            return jsonEncode({'ok': true, 'valid': validTest, 'compressionBar': 6.2,
              'motoringRpm': 300, 'leakDownPct': 18, 'coldRingGapMm': 1.85});
          case 'service':
            return jsonEncode({'ok': true, ...spec});
        }
    }
    fail('Unexpected ${call.method}');
  }

  Future<void> mount(WidgetTester tester, {bool spatial = true, double scale = 1}) async {
    const channel = MethodChannel('engine/controls');
    final messenger = tester.binding.defaultBinaryMessenger;
    messenger.setMockMethodCallHandler(channel, handle);
    addTearDown(() => messenger.setMockMethodCallHandler(channel, null));
    tester.platformDispatcher.textScaleFactorTestValue = scale;
    addTearDown(tester.platformDispatcher.clearTextScaleFactorTestValue);
    await tester.pumpWidget(MaterialApp(theme: ThemeData.dark(), home: Scaffold(
      body: SizedBox(width: 320, height: 380, child: EngineControlsPanel(
        key: key, spatial: spatial, onBenchFocus: focus.add,
        onPageChanged: pages.add, onRepair: () => repairs++)))));
    await tester.pumpAndSettle();
    panel.openPage(2);
    await tester.pumpAndSettle();
  }
}

Finder _key(String id) => find.byKey(Key(id));

Future<void> _tap(WidgetTester tester, Finder target) async {
  await tester.ensureVisible(target);
  await tester.pumpAndSettle();
  await tester.tap(target);
  await tester.pumpAndSettle();
}

void main() {
  test('wire values reject missing fields; cold gap follows fitted ring size, not bore', () {
    final spec = BenchSpec.fromMap({'ok': true, ..._spec});
    expect(spec.values, _spec);
    expect(spec.gap(54.5), closeTo(1.850796, .00001));
    expect(spec.edit(SpecField.ringNominalBoreMm, 0).gap(54.5), .28);
    expect(() => BenchSpec.fromMap({'ok': true}), throwsFormatException);
    for (final id in [0, 1, 2, 3, 4, 5, 6, for (int i = 10; i <= 20; i++) i]) {
      expect(BenchPart.fromPick(id), isNotNull);
    }
  });

  testWidgets('a mesh pick and the inventory open one inspector; back widens without discarding', (tester) async {
    final host = _Host();
    await host.mount(tester, scale: 1.8);
    host.panel.inspectPart(18, 1);
    await tester.pumpAndSettle();
    expect(host.focus.last, 18);
    expect(host.controls['focusCylinder'], 1);
    expect(find.text('Cold end gap   1.85 mm'), findsOneWidget);
    await _tap(tester, _key('match-rings'));
    expect(host.calls.last['op'], 'preview');
    expect(host.calls.last['cylinder'], 1);
    expect(host.calls.last['ringNominalBoreMm'], 54.5);
    expect(host.panel.hasDraft, isTrue);
    await _tap(tester, _key('bench-repair'));
    expect(host.repairs, 0);
    expect(host.panel.backInBuild(), isTrue);
    await tester.pumpAndSettle();
    expect(host.focus.last, 0);
    await _tap(tester, _key('inspect-18'));
    expect(find.text('Cold end gap   0.28 mm'), findsOneWidget);
    expect(host.panel.backInBuild(), isTrue);
    expect(host.panel.backInBuild(), isTrue);
    expect(host.panel.backInBuild(), isFalse);
    await tester.pumpAndSettle();
    await _tap(tester, _key('config-reset'));
    expect(host.panel.hasDraft, isFalse);
    expect(host.calls.last['ringNominalBoreMm'], 54);
    expect(host.calls.where((c) => c['op'] == 'apply'), isEmpty);
    await _tap(tester, _key('bench-repair'));
    expect(host.repairs, 1);
    expect(tester.takeException(), isNull);
  });

  testWidgets('staged parts, geometry and tune survive polls, reentry and failed apply', (tester) async {
    final host = _Host();
    await host.mount(tester);
    host.panel.inspectPart(16, 0);
    await tester.pumpAndSettle();
    await _tap(tester, find.text('Forged 2618'));
    await _tap(tester, _key('spec-coldClearanceMm'));
    await tester.enterText(find.byType(TextFormField), '0.073');
    await _tap(tester, find.text('Set'));
    host.panel.inspectPart(14, 0);
    await tester.pumpAndSettle();
    host.focus.clear();
    await tester.ensureVisible(_key('config-bore'));
    await tester.pumpAndSettle();
    await tester.drag(_key('config-bore'), const Offset(-120, 0));
    await tester.pumpAndSettle();
    expect(host.focus, [1]);
    expect(host.calls.last['bore'], greaterThan(54.5));
    expect(host.calls.last['ringNominalBoreMm'], 54);
    host.panel.inspectPart(11, 0);
    await tester.pumpAndSettle();
    tester.widget<Slider>(_key('tune-advanceDeg')).onChanged!(2);
    await tester.pump(const Duration(milliseconds: 300));
    host.panel.openPage(0);
    await tester.pumpAndSettle();
    host.panel.openPage(2);
    host.panel.resumeBuildPreview();
    await tester.pumpAndSettle();
    expect(host.pages, [2, 0, 2]);
    final draft = host.calls.last;
    expect(draft['op'], 'preview');
    expect(draft.containsKey('ok'), isFalse);
    expect(draft['advanceDeg'], 2);
    expect(draft['coldClearanceMm'], .073);
    expect(draft['pistonAlloy'], 1);
    expect(draft['bore'], greaterThan(54.5));
    host.failApply = true;
    await _tap(tester, _key('config-apply'));
    expect(find.textContaining('Rejected draft'), findsOneWidget);
    expect(host.panel.hasDraft, isTrue);
    host.failApply = false;
    await _tap(tester, _key('config-apply'));
    expect(host.calls.last, {...draft, 'op': 'apply'});
    expect(host.panel.hasDraft, isFalse);
    expect(host.spec['coldClearanceMm'], .073);
  });

  testWidgets('saved builds include fluids and leave other library records intact', (tester) async {
    final host = _Host()..library = '[{"name":"Newer","version":9}]';
    await host.mount(tester);
    await _tap(tester, _key('workshop-fluids'));
    await _tap(tester, find.text('E85'));
    await _tap(tester, _key('build-back'));
    await _tap(tester, _key('workshop-builds'));
    await _tap(tester, find.text('Save build'));
    await tester.enterText(find.byType(TextFormField), 'Track');
    await _tap(tester, find.text('Save'));
    final records = jsonDecode(host.library);
    expect(records[0]['spec']['ethanolPct'], 85);
    expect(records[1]['version'], 9);
    await _tap(tester, _key('config-reset'));
    await _tap(tester, find.byTooltip('Load Track'));
    expect(host.calls.last['ron'], 105);
    expect(host.panel.hasDraft, isTrue);
  });

  testWidgets('shop failures remove stale results; spec failure cannot overwrite installed parts', (tester) async {
    final host = _Host()..failSpec = true;
    await host.mount(tester);
    expect(find.textContaining('No parts'), findsOneWidget);
    host.failSpec = false;
    await _tap(tester, find.text('Retry'));
    await _tap(tester, _key('build-health-link'));
    expect(host.pages.last, 1);
    await _tap(tester, _key('shop-run-diagnostics'));
    expect(find.textContaining('6.20 bar'), findsOneWidget);
    host.validTest = false;
    await _tap(tester, _key('shop-run-diagnostics'));
    expect(find.textContaining('6.20 bar'), findsNothing);
    expect(find.textContaining('No complete cycle'), findsOneWidget);
  });

  testWidgets('legacy console never enters the native bench', (tester) async {
    final host = _Host();
    await host.mount(tester, spatial: false);
    expect(find.byType(PrecisionReel), findsWidgets);
    host.panel.inspectPart(19, 0);
    host.panel.resumeBuildPreview();
    expect(host.calls, isEmpty);
  });
}
