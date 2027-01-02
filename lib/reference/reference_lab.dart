import 'dart:math' as math;

import 'package:flutter/material.dart';
import 'package:flutter/scheduler.dart';

import '../ui/instruments.dart';
import 'replay.dart';
import 'trace_plot.dart';

const _note = TextStyle(fontSize: 12, height: 1.4, color: InkTone.muted);
const _title = TextStyle(fontSize: 16, fontWeight: FontWeight.w700, color: InkTone.ink);
const _numbers = TextStyle(fontSize: 14, fontFeatures: digits, color: InkTone.ink);

/// This route consumes only reference data. It has no bindings to the engine.
class ReferenceLabScreen extends StatefulWidget {
  const ReferenceLabScreen({super.key, this.load = ReplayPack.load});
  final Future<ReplayPack?> Function() load;

  @override
  State<ReferenceLabScreen> createState() => _ReferenceLabScreenState();
}

class _ReferenceLabScreenState extends State<ReferenceLabScreen> {
  late final _pack = widget.load();

  @override
  Widget build(BuildContext context) => Scaffold(
    body: SafeArea(child: FutureBuilder<ReplayPack?>(future: _pack, builder: (context, snapshot) {
      if (snapshot.hasData) return _Replay(pack: snapshot.data!);
      final loading = snapshot.connectionState != ConnectionState.done;
      return Column(children: [
        const _Header(),
        Expanded(child: Center(child: SingleChildScrollView(padding: const EdgeInsets.all(24),
          child: ConstrainedBox(constraints: const BoxConstraints(maxWidth: 390), child: Column(children: [
            if (loading) const CircularProgressIndicator() else
              Icon(snapshot.hasError ? Icons.error_outline : Icons.folder_open, color: InkTone.accent, size: 36),
            const SizedBox(height: 16),
            Text(loading ? 'Opening recordings…' : snapshot.hasError
                ? 'Could not read the reference pack' : 'No recordings installed',
              style: _title, textAlign: TextAlign.center),
            if (!loading) Padding(padding: const EdgeInsets.only(top: 10), child: Text(snapshot.hasError
                ? 'The recording is incomplete or incompatible. Rebuild with the verified local pack.'
                : 'This build has no private dyno data. Use the local research build for Camry comparisons.',
              textAlign: TextAlign.center, style: _note)),
          ]))))),
      ]);
    })),
  );
}

class _Header extends StatelessWidget {
  const _Header({this.onInfo});
  final VoidCallback? onInfo;

  @override
  Widget build(BuildContext context) => SizedBox(height: 52, child: Row(children: [
    const BackButton(),
    const Expanded(child: FittedBox(fit: BoxFit.scaleDown, alignment: Alignment.centerLeft,
      child: Text('Reference Lab', style: _title))),
    if (onInfo != null) ...[
      const Padding(padding: EdgeInsets.only(left: 6), child: Icon(Icons.history, size: 15, color: InkTone.muted)),
      const SizedBox(width: 5),
      const Text('Recorded',style: _note, textScaler: TextScaler.noScaling),
      IconButton(tooltip: 'Sources and conditions', onPressed: onInfo, icon: const Icon(Icons.info_outline, size: 20)),
    ],
  ]));
}

class _Replay extends StatefulWidget {
  const _Replay({required this.pack});
  final ReplayPack pack;
  @override
  State<_Replay> createState() => _ReplayState();
}

class _ReplayState extends State<_Replay> with SingleTickerProviderStateMixin, WidgetsBindingObserver {
  late Comparison pair;
  Signal metric = Signal.coolant;
  late List<double> a, b;
  late final Ticker _ticker;
  final _scroll = ScrollController();
  bool _bag = false, _table = false;
  double _speed = 1, _origin = 0;
  int _cursor = 0;
  bool get _playing => _ticker.isActive;
  bool get _pulls => pair.isPull;

  @override
  void initState() {
    super.initState();
    _ticker = createTicker(_frame);
    WidgetsBinding.instance.addObserver(this);
    _setRange(false,0);
  }

  @override
  void dispose() {
    WidgetsBinding.instance.removeObserver(this);
    _ticker.dispose();
    _scroll.dispose();
    super.dispose();
  }

  @override
  void didChangeAppLifecycleState(AppLifecycleState state) {
    if (state != AppLifecycleState.resumed) _pause();
  }

  void _frame(Duration elapsed) {
    final time = _origin + elapsed.inMicroseconds * _speed / 1e6;
    final next = pair.indexAt(time);
    if (next == pair.last) _ticker.stop();
    if (next != _cursor) setState(() => _cursor = next);
  }

  void _toggle() => setState(() {
    if (_playing) {
      _ticker.stop();
    } else {
      if (_cursor == pair.last) _cursor = 0;
      _origin = pair.seconds(_cursor);
      _ticker.start();
    }
  });

  void _pause() { if (_playing) _toggle(); }
  void _seek(int index) => setState(() {
    _ticker.stop();
    _cursor = index.clamp(0,pair.last);
  });

  void _setRange(bool pulls, int segment) {
    _ticker.stop();
    pair = widget.pack.compare(pulls: pulls,segment: segment);
    _cursor = segment == 0 ? pair.indexAt(2) : 0;
    _select(metric);
  }

  void _switch(bool pulls) {
    if (pulls == _pulls) return;
    setState(() {
      metric = pulls ? Signal.power : Signal.coolant;
      _speed = 1;
      _table = false;
      _setRange(pulls,pulls ? 1 : 0);
    });
  }

  void _select(Signal signal) {
    metric = signal;
    a = pair.a.series(signal);
    b = pair.b.series(signal);
    // Do not display a line between mode codes as if it were a measurement.
    if (signal.coded) _table = true;
  }

  void _changeSignal(Signal signal) {
    setState(() {
      _table = signal.coded;
      _select(signal);
    });
    if (_scroll.hasClients) _scroll.jumpTo(0);
  }

  Future<void> _choose() async {
    _pause();
    final selected = await showModalBottomSheet<Signal>(context: context,
      isScrollControlled: true, useSafeArea: true, backgroundColor: InkTone.panel,
      builder: (ctx) => FractionallySizedBox(heightFactor: .82, child: Column(children: [
        Padding(padding: const EdgeInsets.fromLTRB(18, 8, 6, 4),child: Row(children: [
          const Expanded(child: Text('Choose a channel', style: _title)),
          IconButton(tooltip: 'Close', onPressed: () => Navigator.pop(ctx), icon: const Icon(Icons.close)),
        ])),
        const Divider(height: 1),
        Expanded(child: ListView(children: [for(final s in Signal.values) ListTile(
          key: Key('signal-${s.name}'), title: Text(s.label), subtitle: Text(s.source,style: _note),
          selected: s == metric, trailing: Text(s.unit, style: instrumentStyle),
          onTap: () => Navigator.pop(ctx,s),
        )])),
      ])));
    if (mounted && selected != null) _changeSignal(selected);
  }

  void _info() {
    _pause();
    showModalBottomSheet<void>(context: context, isScrollControlled: true, useSafeArea: true,
      backgroundColor: InkTone.panel, builder: (ctx) => SafeArea(child: SingleChildScrollView(
        padding: const EdgeInsets.fromLTRB(20,12,20,28), child: Column(
          crossAxisAlignment: CrossAxisAlignment.start, spacing: 10, children: [
          Row(children: [const Expanded(child: Text('Sources & conditions', style: _title)),
            IconButton(tooltip:'Close', onPressed: () => Navigator.pop(ctx), icon: const Icon(Icons.close))]),
          const Text('Argonne D3 · 2018 Toyota Camry XLE', style: _title),
          const Text('Vehicle chassis dynamometer · 3,625 lb test weight · nominal 10 Hz export. Replayed samples are not solver output. Source values can include resampling, zeros and instrument lag.', style: _note),
          for (final run in [pair.a,pair.b]) Text('${run.label}  /  ${run.run.id}  ·  ${run.length} samples',style: _numbers),
          Text(_pulls
            ? 'Wide-open throttle (WOT). Original fuel test vs HF0437. Each window begins at the first qualifying throttle sample (>70%); brief gaps through shifts are included. Elapsed time is relative to each onset. A dash means the shorter pull ended. Frozen facility tails are excluded.'
            : 'WLTP driving cycle. Cold and hot recordings share a file clock. All includes lead-in and run-out. Phases use the audited bag windows. Consumption uses the workbook fuel volume divided by distance over the selected phases. Modal (exhaust-derived), bag and direct meter fuel are distinct methods.',style: _note),
          const Text('Current channel',style: _title),
          SelectableText('${metric.source}  ·  ${metric.key}',style: instrumentStyle),
          const Text('Wheel-side tractive power = dyno tractive force × roller speed. This is not crankshaft power. Fractional mode and gear codes mark uncertain transitions. Commanded mixture is not measured lambda. Differences between runs cannot be attributed to a single cause.',style: _note),
          const Text('Separate engine study',style:_title),
          const Text('EPA tested a different car: a 2018 Camry LE with the A25A-FKS. Its published engine maps are not applied to this XLE. No compression, leak-down or component fault diagnosis can be inferred from these recordings.',style:_note),
          const SelectableText('SAE 2019-01-0249  ·  doi.org/10.4271/2019-01-0249\nwww.anl.gov/taps/d3-2018-toyota-camry-xle',style:_note),
          const Text('Private research build · redistribution not cleared',style:_note),
        ]))));
  }

  Widget _controls() {
    final speeds = _pulls ? [.25,.5,1.0,2.0] : [1.0,5.0,20.0,60.0];
    return Material(color: InkTone.panel, child: Column(mainAxisSize: MainAxisSize.min,children:[
      const Divider(height:1),
      Padding(padding:const EdgeInsets.symmetric(horizontal:16), child: Row(children: [
        Text(_clock(pair.seconds(_cursor)), style: instrumentStyle.copyWith(color: InkTone.ink)),
        Expanded(child: Slider(key:const Key('replay-slider'),min:0,max:pair.last.toDouble(),
          value:_cursor.toDouble(),onChanged:(v)=>_seek(v.round()),
          semanticFormatterCallback: (v)=>_clock(pair.seconds(v.round())))),
        Text(_clock(pair.seconds(pair.last)), style: instrumentStyle.copyWith(color: InkTone.muted)),
      ])),
      Padding(padding:const EdgeInsets.fromLTRB(8,0,8,8),child: Row(mainAxisAlignment:MainAxisAlignment.spaceBetween,children:[
        IconButton(tooltip:'Jump to start',onPressed:()=>_seek(0),icon:const Icon(Icons.first_page)),
        IconButton(tooltip:'Previous sample',onPressed:_cursor>0?()=>_seek(_cursor-1):null,icon:const Icon(Icons.skip_previous_rounded)),
        IconButton.filled(key:const Key('replay-toggle'),tooltip:_playing?'Pause replay':'Play replay',
          onPressed:_toggle,style:IconButton.styleFrom(minimumSize:const Size(64,44),shape:keyShape),
          icon:Icon(_playing?Icons.pause:Icons.play_arrow_rounded,size:26)),
        IconButton(tooltip:'Next sample',onPressed:_cursor<pair.last?()=>_seek(_cursor+1):null,icon:const Icon(Icons.skip_next_rounded)),
        Flexible(child: Tooltip(message:'Change playback speed', child: TextButton(
          key:const Key('replay-speed'),style:TextButton.styleFrom(padding:const EdgeInsets.symmetric(horizontal:5)),
          onPressed:()=>setState(() {
            _speed = speeds[(speeds.indexOf(_speed)+1)%speeds.length];
            if (_playing) { _ticker.stop(); _origin = pair.seconds(_cursor); _ticker.start(); }
          }),child:FittedBox(fit:BoxFit.scaleDown,child:Text('${_speed < 1 ? _speed : _speed.toInt()}×',style:instrumentStyle.copyWith(fontSize:15)))))),
      ])),
    ]));
  }

  Widget _filters() => Column(crossAxisAlignment:CrossAxisAlignment.stretch,children:[
    Row(spacing:6,children:[
      for(final pulls in [false,true]) Expanded(child: ConsoleChoice(pulls?'WOT pulls':'WLTP cycle',
        key:Key(pulls?'mode-wot':'mode-wltp'),selected:pulls==_pulls,onPressed:()=>_switch(pulls))),
    ]),
    const SizedBox(height:8),
    Row(spacing:4,children: [
      for(int i=_pulls?1:0;i<=(_pulls?5:4);i++) Expanded(child: ConsoleChoice(
        _pulls?'Pull $i':i==0?'All':'Phase $i', key:Key('window-$i'),selected:i==pair.segment,
        onPressed:()=>setState(()=>_setRange(_pulls,i)),
      )),
    ]),
  ]);

  Widget _reading(RunSlice run,bool second) {
    final value = run.read(metric,_cursor);
    return Expanded(child: Column(crossAxisAlignment:CrossAxisAlignment.start,children: [
      Row(spacing:6,children:[
        Icon(second?Icons.diamond:Icons.circle,size:11,
          color:second?const Color(0xffd95926):const Color(0xff3987e5)),
        Expanded(child:FittedBox(alignment:Alignment.centerLeft,fit:BoxFit.scaleDown,
          child:Text('${run.label}   ${run.run.id}',style:_note))),
      ]),
      SizedBox(height:38,child:FittedBox(fit:BoxFit.scaleDown,alignment:Alignment.centerLeft,child:Text.rich(
        TextSpan(text:metric.format(value),children:[if(value!=null) TextSpan(text:' ${metric.unit}',style:_note)]),
        style:_numbers.copyWith(fontSize:27,fontWeight:FontWeight.w600)))),
    ]));
  }

  Widget _plot(bool wide) => Material(color:InkTone.panel, shape:keyShape,child:Padding(
    padding:const EdgeInsets.fromLTRB(12,6,12,10),child:Column(crossAxisAlignment:CrossAxisAlignment.stretch,children:[
      Row(children: [Expanded(child:InkWell(key: const Key('select-metric'),onTap:_choose,
        child: Padding(padding:const EdgeInsets.symmetric(vertical:6),child:Row(spacing:6,children:[
          Flexible(child:Text(metric.label,style:_title)),const Icon(Icons.expand_more,color:InkTone.accent),
        ])))),
        if (!metric.coded) IconButton(tooltip:_table?'Show trace':'Show samples',onPressed:()=>setState(()=>_table=!_table),
          icon:Icon(_table?Icons.show_chart:Icons.table_rows_outlined,size:20)),
      ]),
      Text('${metric.source}  ·  ${_pulls ? 'Elapsed from onset' : 'File time'}  ${_clock(pair.seconds(_cursor))}',style:_note),
      const SizedBox(height:14),
      Row(spacing:14,children:[_reading(pair.a,false),_reading(pair.b,true)]),
      const SizedBox(height:6),
      if (_table) _samples() else SizedBox(height:wide?265:210,child:TracePlot(
        a:a,b:b,labelA:pair.a.label,labelB:pair.b.label,unit:metric.unit,decimals:metric.decimals,
        tickSeconds:.1,startSeconds:pair.startSeconds,cursor:_cursor,onSeek:_seek)),
      if (metric.coded) const Text('Raw codes. Fractional values are uncertain transitions.',style:_note),
      if (metric==Signal.power) const Text('Force × roller speed. Not crankshaft power.',style:_note),
      if (_pulls && metric == Signal.schedule) const Text('No speed schedule for these pulls. Both target channels contain only zeros.', style:_note),
      if (_pulls && (metric == Signal.battery || metric == Signal.alternator))
        const Text('Check signal · HF0437 includes near-zero voltage while running. Electrical readings are shown raw, not as a battery diagnosis.',style:TextStyle(color:InkTone.warning,fontSize:12)),
      if (!_pulls && metric.key.contains('_ECM') && pair.segment == 0 &&
          (pair.a.read(metric,_cursor)==null || pair.b.read(metric,_cursor)==null))
        const Text('Leading zero-filled controller samples are omitted from the trace. See the table for raw values.',style:_note),
    ])));

  Widget _samples() {
    final start=(_cursor-3).clamp(0,math.max<int>(0,pair.last-6));
    return Column(children:[
      _row('Seconds',pair.a.label,pair.b.label,header:true),
      for(int i=start;i<=math.min(pair.last,start+6);i++) Material(
        color:i==_cursor?InkTone.selected:Colors.transparent,
        child:InkWell(onTap:()=>_seek(i),child:_row(pair.seconds(i).toStringAsFixed(3),
          _raw(pair.a,i),_raw(pair.b,i)))),
    ]);
  }

  String _raw(RunSlice run,int i) {
    final raw = run.raw(metric,i);
    if (raw == null) return '—';
    if (run.read(metric,i) == null) return '0 · offline';
    return raw.toStringAsFixed(metric==Signal.power ? 8 : 3);
  }

  Widget _row(String name,String first,String second,{bool header=false}) => Padding(
    padding:const EdgeInsets.symmetric(vertical:6),child:Row(spacing:5,children:[
      for(final (n,label) in [name,first,second].indexed) Expanded(flex:n==0?4:3,
        child:FittedBox(fit:BoxFit.scaleDown,alignment:n==0?Alignment.centerLeft:Alignment.centerRight,
          child:Text(label,style:header?_note:_numbers))),
    ]));

  Widget _outcome() {
    String fuel(RunSlice r) => r.consumption(_bag).toStringAsFixed(3);
    final delta = _pulls?0.0:100*(pair.a.consumption(_bag)/pair.b.consumption(_bag)-1);
    return Material(color:InkTone.panel,shape:keyShape,child:Padding(padding:const EdgeInsets.all(12),child:Column(
      crossAxisAlignment:CrossAxisAlignment.stretch,children:[
        if (_pulls) ...[
          Text('Pull ${pair.segment}  /  Peak tractive power',style:_title),
          const SizedBox(height:6),
          _row('Test',pair.a.label,pair.b.label,header:true),
          _row('Peak · kW',pair.a.total('peak_kw_derived').toStringAsFixed(2),pair.b.total('peak_kw_derived').toStringAsFixed(2)),
          _row('Max rpm',pair.a.total('max_rpm_in_window').toStringAsFixed(0),pair.b.total('max_rpm_in_window').toStringAsFixed(0)),
          Row(spacing:6,children:[for(final r in [pair.a,pair.b]) Expanded(child:OutlinedButton(
            onPressed:(){_changeSignal(Signal.power);_seek(r.peakIndex);},
            child:FittedBox(fit:BoxFit.scaleDown,child:Text('${r.label} peak'))))]),
          const Text('Aligned by throttle onset. The shorter trace ends first. These runs do not isolate a fuel effect.',style:_note),
        ] else ...[
          Text(pair.segment==0?'Fuel use  /  All four phases':'Fuel use  /  Phase ${pair.segment}',style:_title),
          const SizedBox(height:10),
          Row(spacing:6,children:[for(final bag in [false,true]) Expanded(child: ConsoleChoice(
            bag?'Emissions bag':'Modal',selected:bag==_bag,onPressed:()=>setState(()=>_bag=bag)))]),
          _row('Source',pair.a.label,pair.b.label,header:true),
          _row('L/100 km',fuel(pair.a),fuel(pair.b)),
          _row('Miles',pair.a.total('reported_mi').toStringAsFixed(3),pair.b.total('reported_mi').toStringAsFixed(3)),
          const Divider(),
          Text('Cold used ${delta.abs().toStringAsFixed(2)}% ${delta<0?'less':'more'} fuel per distance.',style:_numbers),
          const Text('Workbook totals for this selection, not instantaneous fuel flow.',style:_note),
        ],
      ])));
  }

  Widget _channels() => Material(color:InkTone.panel,shape:keyShape,child:Padding(
    padding:const EdgeInsets.all(12),child:Column(crossAxisAlignment:CrossAxisAlignment.stretch,children:[
      const Text('At the cursor',style:_title),
      _row('Reading',pair.a.label,pair.b.label,header:true),
      for(final s in [Signal.rpm,Signal.speed,Signal.gear,Signal.throttle,Signal.fuel,Signal.coolant,Signal.battery])
        InkWell(onTap:()=>_changeSignal(s),child:Padding(padding:const EdgeInsets.symmetric(vertical:4),
          child:_row(switch(s){Signal.rpm=>'Engine · rpm', Signal.speed=>'Roller · mph', Signal.throttle=>'Throttle · %',
            Signal.fuel=>'Fuel · g/s', Signal.coolant=>'Coolant · °C', Signal.battery=>'Battery · V', _=>s.label},
            s.format(pair.a.read(s,_cursor)),s.format(pair.b.read(s,_cursor))))),
      if (_pulls && (pair.b.read(Signal.battery,_cursor) ?? 12) < 5)
        const Text('HF0437 · suspect voltage at this sample',style:TextStyle(color:InkTone.warning,fontSize:12)),
      TextButton(onPressed:_choose,child:Text('All ${Signal.values.length} channels')),
    ])));

  @override
  Widget build(BuildContext context) => Column(children:[
    _Header(onInfo:_info),
    Expanded(child:LayoutBuilder(builder:(context,box){
      final wide = box.maxWidth >= 780;
      final left = Column(crossAxisAlignment:CrossAxisAlignment.stretch,spacing:12,children:[
        const Text('2018 Toyota Camry XLE',style:TextStyle(fontSize:21,fontWeight:FontWeight.bold)),
        const Text('Argonne D3   /   Chassis dyno   /   10 Hz',style:_note),
        _filters(),_plot(wide),
      ]);
      final right=Column(crossAxisAlignment:CrossAxisAlignment.stretch,spacing:12,children:[_outcome(),_channels()]);
      return SingleChildScrollView(controller:_scroll, padding:const EdgeInsets.fromLTRB(12,0,12,18),
        child:Center(child:ConstrainedBox(constraints:const BoxConstraints(maxWidth:1220),child:wide
          ? Row(crossAxisAlignment:CrossAxisAlignment.start,spacing:16,children:[Expanded(flex:3,child:left),Expanded(flex:2,child:right)])
          : Column(spacing:12,children:[left,right]))));
    })),
    _controls(),
  ]);
}

String _clock(double seconds) {
  final ticks=(seconds.abs()*10).round();
  return '${seconds<0?'−':''}${ticks~/600}:${((ticks~/10)%60).toString().padLeft(2,'0')}.${ticks%10}';
}
