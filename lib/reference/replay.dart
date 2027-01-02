import 'dart:convert';
import 'dart:io';
import 'dart:math' as math;

import 'package:flutter/foundation.dart';
import 'package:flutter/services.dart';

const referenceAsset = 'assets/reference/camry.cwr.gz';

/// Labels describe the source, not a guess at a sensor's meaning. In particular
/// the ECU's equivalence command isn't measured lambda, and gear is resampled.
enum Signal {
  coolant('Eng_coolant_temp_ECM__C', 'Coolant', '°C', 1, 'ECM'),
  oil('Engine_Oil_Dipstick_Temp[C]', 'Oil at dipstick', '°C', 1, 'Instrument'),
  cell('Cell_Temp[C]', 'Test cell', '°C', 1, 'Facility'),
  intake('Eng_intakeair_temp_ECM__C', 'Intake air', '°C', 1, 'ECM'),
  rpm('Eng_spd_CAN2__rpm', 'Engine speed', 'rpm', 0, 'CAN'),
  ecmRpm('Eng_spd_ECM__rpm', 'Engine speed · ECM', 'rpm', 0, 'ECM'),
  speed('Dyno_Spd[mph]', 'Roller speed', 'mph', 1, 'Dyno'),
  schedule('Drive_Trace_Schedule[mph]', 'Target speed', 'mph', 1, 'Schedule'),
  distance('Distance[mi]', 'Distance', 'mi', 3, 'Facility'),
  turbine('Trans_turbine_spd_CAN2__rpm', 'Turbine speed', 'rpm', 0, 'CAN'),
  gear('Trans_gear_CAN2', 'Gear', '', 3, 'CAN · raw code'),
  throttle('Eng_throttle_position_ECM__per', 'Throttle position', '%', 1, 'ECM'),
  load('Eng_load_calculated_ECM__per', 'Calculated load', '%', 1, 'ECM'),
  force('Dyno_TractiveForce[N]', 'Tractive force', 'N', 1, 'Dyno'),
  power('tractive_power_kw_derived', 'Tractive power', 'kW', 2, 'Derived · chassis'),
  fuel('Eng_FuelFlow_Direct3_total[gps]', 'Direct total fuel flow', 'g/s', 3, 'Fuel meter'),
  modal('AMA_Dilute_Fuel[g/s]', 'Modal fuel rate', 'g/s', 3, 'Exhaust-derived'),
  pfi('Eng_FuelFlow_Direct2_PFI[ccps]', 'Port injection flow', 'cm³/s', 3, 'Fuel meter'),
  di('Eng_FuelFlow_Direct_DI[ccps]', 'Direct injection flow', 'cm³/s', 3, 'Fuel meter'),
  injection('Eng_injection_mode_ECM', 'Injection mode', '', 3, 'ECM · raw code'),
  cut('Eng_fuel_cut_DFCO_ECM', 'Fuel cut', '', 3, 'ECM · raw code'),
  ratio('Eng_equiv_ratio_commanded_ECM', 'Commanded equivalence', '', 3, 'ECM'),
  timing('Eng_timing_advance_cyl_1_ECM__deg', 'C1 spark advance', '°', 1, 'ECM'),
  knock('Eng_knock_feedback_ECM__degCA', 'Knock feedback', '°CA', 2, 'ECM'),
  co2('AMA_Dilute_CO2[mg/s]', 'Dilute CO₂', 'mg/s', 1, 'Exhaust'),
  battery('12VBatt_Volt_Hioki_U1[V]', 'Battery voltage', 'V', 2, 'Instrument'),
  alternator('Alternator_Power_Hioki_P1[W]', 'Alternator power', 'W', 0, 'Instrument');

  const Signal(this.key, this.label, this.unit, this.decimals, this.source);
  final String key, label, unit, source;
  final int decimals;

  bool get coded => this == gear || this == injection || this == cut;
  String format(double? value) {
    if (value == null) return '—';
    if (coded) {
      if (value != value.roundToDouble()) return 'Transition';
      if (this == gear && value < 1) return '—';
      return value.toInt().toString();
    }
    return (value == 0 ? 0 : value).toStringAsFixed(decimals);
  }
}

typedef Json = Map<String, dynamic>;

class Recording {
  Recording(this.id, this.columns, this.windows);
  final String id;
  final Map<String, Float64List> columns;
  final List<Json> windows;
  Float64List get time => columns['Time[s]']!;

  // The two WLTP exports begin with an all-zero block of ECM channels.
  // Preserve it in the raw table, but don't plot a cold engine as 0 °C.
  late final int ecmStart = _firstEcmSample();
  int _firstEcmSample() {
    final ecm = Signal.values.where((s) => s.key.contains('_ECM'));
    int i = 0;
    while (i < time.length && ecm.every((s) => columns[s.key]![i] == 0)) {
      i++;
    }
    while (i < time.length && time[i] < 0 && columns[Signal.coolant.key]![i] == 0) {
      i++;
    }
    return i;
  }
}

/// A zero-copy interval. End boundaries in the audit are exclusive.
class RunSlice {
  RunSlice(this.run, this.label, this.start, this.end, this.stats);
  final Recording run;
  final String label;
  final int start, end;
  final List<Json> stats;
  int get length => end - start;
  Float64List series(Signal s) {
    final values = Float64List.sublistView(run.columns[s.key]!, start, end);
    if (!s.key.contains('_ECM') || start >= run.ecmStart) return values;
    return Float64List.fromList(values)
      ..fillRange(0, math.min(length, run.ecmStart-start), double.nan);
  }
  double? raw(Signal s, int i) => i < 0 || i >= length ? null : run.columns[s.key]![start + i];
  double? read(Signal s, int i) => s.key.contains('_ECM') && start+i < run.ecmStart ? null : raw(s,i);
  double? fileTime(int i) => i < 0 || i >= length ? null : run.time[start+i];
  double total(String key) => stats.fold<double>(0, (v, row) => v + (row[key] as num).toDouble());
  double consumption(bool bag) => total(bag ? 'reported_bag_usgal' : 'reported_modal_usgal') *
      3.785411784 * 100 / (total('reported_mi') * 1.609344);
  int get peakIndex => ((total('peak_at_s') - run.time[start]) * 10).round();
}

class Comparison {
  Comparison(this.a, this.b, this.isPull, this.segment);
  final RunSlice a, b;
  final bool isPull;
  final int segment;
  int get last => math.max(a.length,b.length) - 1;
  double get startSeconds => isPull ? 0 : a.run.time[a.start];
  double seconds(int i) {
    final run = i < a.length ? a : b;
    return run.fileTime(i)! - (isPull ? run.run.time[run.start] : 0);
  }

  // Find the closest actual sample. The export clocks differ from nominal
  // ticks by up to 2 ms; never drift by rounding every frame separately.
  int indexAt(double time) {
    int lo = 0, hi = last;
    while (lo < hi) {
      final mid = (lo + hi) ~/ 2;
      if (seconds(mid) < time) {
        lo = mid + 1;
      } else {
        hi = mid;
      }
    }
    return lo > 0 && time - seconds(lo-1) < seconds(lo) - time ? lo-1 : lo;
  }
}

class ReplayPack {
  const ReplayPack(this.recordings);
  final List<Recording> recordings;

  /// 0 is the complete WLTP export (including pre/post-roll), 1..4 are
  /// phases. WOT 1..5 use each run's own onset and never stretch the tails.
  Comparison compare({bool pulls = false, int segment = 0}) {
    RangeError.checkValueInInterval(segment, pulls ? 1 : 0, pulls ? 5 : 4);
    RunSlice side(int n, String label) {
      final run = recordings[n];
      if (segment == 0) return RunSlice(run,label,0,run.time.length,run.windows);
      final w = run.windows[segment-1];
      return RunSlice(run,label,w['from_index'],w['to_exclusive'],[w]);
    }
    return pulls
        ? Comparison(side(2,'Original'),side(3,'HF0437'),true,segment)
        : Comparison(side(0,'Cold'),side(1,'Hot'),false,segment);
  }

  static Future<ReplayPack?> load() async {
    final manifest = await AssetManifest.loadFromAssetBundle(rootBundle);
    if (!manifest.listAssets().contains(referenceAsset)) return null;
    final bytes = await rootBundle.load(referenceAsset);
    return compute(decode, Uint8List.sublistView(bytes));
  }

  static ReplayPack decode(Uint8List compressed) {
    final bytes = Uint8List.fromList(gzip.decode(compressed));
    final data = ByteData.sublistView(bytes);
    void require(bool valid) {
      if (!valid) throw const FormatException('Inconsistent Camry reference pack.');
    }
    require(bytes.length >= 4);
    int offset = 4 + data.getUint32(0, Endian.little);
    require(offset <= bytes.length);
    final meta = jsonDecode(utf8.decode(bytes.sublist(4,offset))) as Json;
    final names = (meta['columns'] as List).cast<String>();
    final records = (meta['recordings'] as List).cast<Json>();
    const ids = ['61808015','61808016','61808023','61808044'];
    require(meta['version'] == 1 && records.length == 4 && names.toSet().length == names.length);
    require(names.contains('Time[s]') && Signal.values.every((s) => names.contains(s.key)));
    final runs = <String,Recording>{};
    for (final entry in records) {
      final id = entry['test_id'] as String;
      final size = entry['rows'] as int;
      require(ids.contains(id) && !runs.containsKey(id) && size > 0 &&
          offset + size * 8 * names.length <= bytes.length);
      final columns = <String,Float64List>{};
      for (final name in names) {
        final samples = Float64List(size);
        for (int i=0;i<size;i++,offset+=8) {
          final value = data.getFloat64(offset,Endian.little);
          require(value.isFinite);
          samples[i] = value;
        }
        columns[name] = samples;
      }
      final times = columns['Time[s]']!;
      for (int i=0;i<size;i++) {
        require((times[i] - times.first - i * .1).abs() < .005);
      }
      final pulls = ids.indexOf(id) >= 2;
      final windows = (meta[pulls ? 'pulls' : 'phases'] as List).cast<Json>()
          .where((w) => w['test_id'] == id).toList();
      require(windows.length == (pulls ? 5 : 4));
      int previous = 0;
      for (final (i,w) in windows.indexed) {
        final start = w['from_index'] as int, end = w['to_exclusive'] as int;
        require(start >= previous && start < end && end <= size);
        require(times[start] == w[pulls ? 'start_s' : 'first_s'] && times[end-1] == w['last_s']);
        if (pulls) {
          final peak = w['peak_at_s'] as num;
          require(w['pull'] == i+1 && peak >= times[start] && peak <= times[end-1] &&
              w['peak_kw_derived'] is num && w['max_rpm_in_window'] is num);
        } else {
          require((w['reported_mi'] as num)>0 && (w['reported_modal_usgal'] as num)>0 &&
              (w['reported_bag_usgal'] as num)>0);
        }
        previous = end;
      }
      runs[id] = Recording(id,columns,windows);
    }
    require(offset == bytes.length);
    final result = ReplayPack([for(final id in ids) runs[id]!]);
    for (int i=0;i<=4;i++) {
      final cmp = result.compare(segment:i);
      require(cmp.a.length == cmp.b.length);
      for(int j=0;j<cmp.a.length;j++) {
        require((cmp.a.fileTime(j)!-cmp.b.fileTime(j)!).abs() < .005);
      }
    }
    return result;
  }
}
