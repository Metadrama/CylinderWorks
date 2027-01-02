import 'dart:io';
import 'dart:typed_data';

import 'package:cylinderworks/reference/reference_lab.dart';
import 'package:cylinderworks/reference/replay.dart';
import 'package:cylinderworks/reference/trace_plot.dart';
import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';

ReplayPack fixture() {
  Recording sample(int n) {
    final t = Float64List.fromList(List.generate(80, (i) => (i - 20) / 10));
    final columns = {
      'Time[s]':t,
      for(final s in Signal.values) s.key:Float64List.fromList(List.generate(80,(i) => i<2?0.0:(10*n+i).toDouble())),
    };
    return Recording('test-$n', columns, [
      for (int i=0;i<(n<2?4:5);i++) {
        'from_index':i*12, 'to_exclusive':i*12+(n==3?8:12),
        'peak_at_s':t[i*12+5], 'peak_kw_derived':55.0, 'max_rpm_in_window':2000,
        'reported_mi':2.0,'reported_modal_usgal':.06+n*.01, 'reported_bag_usgal':.05+n*.01,
      }
    ]);
  }
  return ReplayPack(List.generate(4,sample));
}

void main() {
  test('inactive ECM pre-roll is a gap, not a measured zero', () {
    final run=fixture().compare().a;
    expect(run.raw(Signal.coolant,0),0);
    expect(run.read(Signal.coolant,0),isNull);
    expect(run.series(Signal.coolant)[1].isNaN,isTrue);
    expect(run.read(Signal.speed,0),0);
    expect(run.read(Signal.coolant,2),2);
    expect(Signal.gear.format(3.047),'Transition');
  });

  test('absolute and elapsed clocks preserve exclusive intervals and unequal ends', () {
    final data=fixture();
    final full=data.compare();
    expect(full.indexAt(-1.11),9);
    expect(full.indexAt(500),full.last);
    final w=data.compare(pulls:true,segment:5);
    expect(w.a.start,48);
    expect(w.seconds(0),0);
    expect(w.a.peakIndex,5);
    expect(w.b.read(Signal.power,8),isNull);
    expect(w.a.read(Signal.power,8),76);
    expect(w.seconds(w.last),closeTo(1.1,1e-9));
  });

  test('bad compressed payload is rejected', () {
    expect(()=>ReplayPack.decode(Uint8List.fromList(gzip.encode([0,0,0,0]))),throwsFormatException);
  });

  // A public checkout needs no private files. The optional run validates the
  // real binary against all audited windows through the production decoder.
  final file = File(referenceAsset);
  if (file.existsSync()) {
    test('private pack: 46,869 rows, WLTP checks and 10 measured pull windows', () {
      final data = ReplayPack.decode(file.readAsBytesSync());
      expect(data.recordings.fold<int>(0,(n,r)=>n+r.time.length),46869);
      final w=data.compare();
      expect(data.recordings.last.columns[Signal.battery.key]!.where((v)=>v<5).length,407);
      expect(w.a.read(Signal.coolant,0), isNull);
      expect(w.b.read(Signal.coolant,0), isNull);
      expect(w.a.read(Signal.coolant,w.indexAt(2)),23);
      expect(w.b.read(Signal.coolant,w.indexAt(2)),83);
      expect(w.a.consumption(false),closeTo(6.31215,.00001));
      expect(w.b.consumption(true),closeTo(5.96443,.00001));
      for(int i=1;i<=4;i++) {
        final phase=data.compare(segment:i);
        for(final r in [phase.a,phase.b]) {
          expect(r.fileTime(0),r.total('first_s'));
          expect(r.fileTime(r.length-1),r.total('last_s'));
          final fuel=r.series(Signal.modal).reduce((a,b)=>a+b)*.1/.744/3785.411784;
          expect(fuel,closeTo(r.total('trace_modal_usgal'),1e-9));
        }
      }
      for(int i=1;i<=5;i++) {
        final pull=data.compare(pulls:true,segment:i);
        for(final r in [pull.a,pull.b]) {
          expect(r.read(Signal.power,r.peakIndex),closeTo(r.total('peak_kw_derived'),.000051));
          expect(r.fileTime(r.peakIndex),r.total('peak_at_s'));
        }
      }
    });
  }

  Future<void> mount(WidgetTester t, Future<ReplayPack?> Function() load, {double scale=1}) async {
    t.view.devicePixelRatio=1;
    t.view.physicalSize=const Size(320,568);
    addTearDown(t.view.resetPhysicalSize);
    addTearDown(t.view.resetDevicePixelRatio);
    await t.pumpWidget(MaterialApp(theme:ThemeData.dark(), home: MediaQuery(
      data:MediaQueryData(textScaler:TextScaler.linear(scale)),child:ReferenceLabScreen(load:load))));
    await t.pumpAndSettle();
  }

  testWidgets('missing and invalid packs never launch mock readings', (t) async {
    await mount(t, () async=>null);
    expect(find.text('No recordings installed'),findsOneWidget);
    await t.pumpWidget(const SizedBox.shrink());
    await mount(t, () async=>throw const FormatException());
    expect(find.textContaining('Could not read'),findsOneWidget);
    expect(find.byType(TracePlot),findsNothing);
  });

  testWidgets('play, scrub, toggle instruments, switch windows and handle a short recording', (t) async {
    await mount(t,() async=>fixture());
    final toggle=find.byKey(const Key('replay-toggle'));
    TracePlot plot()=>t.widget<TracePlot>(find.byType(TracePlot));
    expect(plot().cursor,40);
    await t.tap(toggle);await t.pump();await t.pump(const Duration(milliseconds:500));
    expect(plot().cursor,45);
    await t.tap(find.byTooltip('Next sample'));await t.pumpAndSettle();
    expect(plot().cursor,46);
    expect(find.byTooltip('Play replay'),findsOneWidget);
    await t.tap(find.byKey(const Key('mode-wot')));await t.pumpAndSettle();
    expect(plot().cursor,0);
    expect(plot().unit,'kW');
    await t.tap(find.byKey(const Key('window-5')));await t.pumpAndSettle();
    expect(plot().a.length,12);
    await t.tap(toggle);await t.pump();await t.pump(const Duration(seconds:2));
    expect(plot().cursor,11);
    expect(find.byTooltip('Play replay'),findsOneWidget);
    await t.tap(find.byTooltip('Show samples'));await t.pumpAndSettle();
    expect(find.text('Seconds'),findsOneWidget);
    await t.tap(find.byKey(const Key('select-metric')));await t.pumpAndSettle();
    await t.tap(find.byKey(const Key('signal-oil')));await t.pumpAndSettle();
    expect(plot().unit,'°C');
    expect(t.takeException(),isNull);
  });

  testWidgets('large text, rotation, source notes and lifecycle pause', (t) async {
    await mount(t,() async=>fixture(),scale:1.8);
    await t.tap(find.byKey(const Key('replay-toggle')));await t.pump();
    t.binding.handleAppLifecycleStateChanged(AppLifecycleState.inactive);
    await t.pump();
    expect(find.byTooltip('Play replay'),findsOneWidget);
    t.binding.handleAppLifecycleStateChanged(AppLifecycleState.resumed);
    for(final size in [const Size(568,320),const Size(900,600),const Size(320,568)]) {
      t.view.physicalSize=size;await t.pumpAndSettle();
      expect(t.takeException(),isNull);
    }
    await t.tap(find.byTooltip('Sources and conditions'));await t.pumpAndSettle();
    expect(find.text('Separate engine study'),findsOneWidget);
    expect(t.takeException(),isNull);
  });
}
