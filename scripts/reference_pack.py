"""Check the private Camry replay, or stage it for one command after --."""

import argparse
from array import array
import csv
import gzip
import hashlib
import io
import json
import math
import os
from pathlib import Path
import struct
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT.parent / 'CylinderWorks-Camry-Reference'
ASSET = ROOT / 'assets/reference/camry.cwr.gz'

COLUMNS = '''
Time[s] Time[s]_RawFacilities Dyno_Spd[mph] Drive_Trace_Schedule[mph]
Dyno_TractiveForce[N] Distance[mi] Eng_spd_CAN2__rpm Eng_spd_ECM__rpm
Trans_turbine_spd_CAN2__rpm Trans_gear_CAN2 Eng_throttle_position_ECM__per
Eng_load_calculated_ECM__per Eng_coolant_temp_ECM__C Engine_Oil_Dipstick_Temp[C]
Cell_Temp[C] Eng_intakeair_temp_ECM__C Eng_timing_advance_cyl_1_ECM__deg
Eng_knock_feedback_ECM__degCA Eng_equiv_ratio_commanded_ECM Eng_injection_mode_ECM
Eng_fuel_cut_DFCO_ECM Eng_FuelFlow_Direct3_total[gps] Eng_FuelFlow_Direct2_PFI[ccps]
Eng_FuelFlow_Direct_DI[ccps] AMA_Dilute_Fuel[g/s] AMA_Dilute_CO2[mg/s]
12VBatt_Volt_Hioki_U1[V] Alternator_Power_Hioki_P1[W] Exhaust_Bag tractive_power_kw_derived
'''.split()
PHASE_FIELDS = '''
test_id source_row phase from_index to_exclusive first_s last_s reported_mi trace_mi
 distance_error_pct reported_modal_usgal trace_modal_usgal modal_error_pct
 reported_bag_usgal direct_total_g co2_g
'''.split()
PULL_FIELDS = '''
test_id pull from_index to_exclusive start_s last_s peak_kw_derived peak_at_s
 rpm_at_peak mph_at_peak force_at_peak_N max_rpm_in_window
'''.split()


def require(condition, message):
    if not condition:
        raise ValueError(message)


def check_values(record, **expected):
    for field, value in expected.items():
        require(math.isclose(record[field], value, rel_tol=1e-10, abs_tol=1e-10),
                f"{record['test_id']}: inconsistent {field}")


def csv_rows(stream, fields, name):
    rows = csv.reader(stream, strict=True)
    require(next(rows, None) == fields, f'{name}: unexpected CSV header')
    for row in rows:
        require(len(row) == len(fields), f'{name}:{rows.line_num}: wrong column count')
        yield row


def read_checks(path, fields, count):
    checks = []
    with path.open(encoding='utf-8', newline='') as stream:
        for values in csv_rows(stream, fields, path.name):
            row = dict(zip(fields, values))
            for key, value in row.items():
                if key in ('test_id', 'phase'):
                    require(value.strip(), f'{path.name}: missing {key}')
                elif key in ('source_row', 'pull', 'from_index', 'to_exclusive'):
                    row[key] = int(value)
                else:
                    row[key] = float(value)
                    require(math.isfinite(row[key]), f'{path.name}: non-finite {key}')
            checks.append(row)
    require(len(checks) == count, f'{path.name}: expected {count} rows')
    return checks


def read_trace(source, rec):
    name = rec['file']
    require(name == rec['test_id'] + '.csv', 'Unexpected recording filename')
    # Hash and parse the same bytes, including the original line endings.
    raw = (source / name).read_bytes()
    require(hashlib.sha256(raw).hexdigest() == rec['sha256'], f'{name}: SHA-256 mismatch')
    data = {field: array('d') for field in COLUMNS}
    stream = io.StringIO(raw.decode('utf-8'), newline='')
    for line, row in enumerate(csv_rows(stream, COLUMNS, name), 2):
        values = list(map(float, row))
        require(all(map(math.isfinite, values)), f'{name}:{line}: non-finite sample')
        for column, value in zip(data.values(), values):
            column.append(value)

    times = data['Time[s]']
    require(type(rec['rows']) is int and len(times) == rec['rows'] > 0,
            f'{name}: sample count mismatch')
    check_values(rec, first_s=times[0], last_s=times[-1])
    require(times == data['Time[s]_RawFacilities'], f'{name}: clocks disagree')
    # Exports use millisecond timestamps, occasionally stepping 99 rather than 100 ms.
    for prev, now in zip(times, times[1:]):
        step = now - prev
        require(abs(step - .1) < 1e-9 or abs(step - .099) < 1e-9,
                f'{name}: invalid time step')
    for speed, force, power in zip(data['Dyno_Spd[mph]'], data['Dyno_TractiveForce[N]'],
                                   data['tractive_power_kw_derived']):
        require(abs(speed * force * .00044704 - power) <= 5.01e-9,
                f'{name}: inconsistent tractive power')
    return data


def check_phases(rec, phases, data):
    test = rec['test_id']
    times = data['Time[s]']
    require(len(phases) == 4 and [p['source_row'] for p in phases] == rec['sheet_rows'],
            f'{test}: expected four WLTP worksheet rows')
    previous_end = None
    for p in phases:
        start, end = p['from_index'], p['to_exclusive']
        require(0 <= start < end <= len(times) and previous_end in (None, start),
                f'{test}: invalid phase range')
        previous_end = end

        # Integrate the signed rates on the nominal 10 Hz grid, not the jittered clock.
        def integral(channel):
            return math.fsum(data[channel][start:end]) * .1

        miles = integral('Dyno_Spd[mph]') / 3600
        modal = integral('AMA_Dilute_Fuel[g/s]') / (.744 * 3785.411784)
        require(min(p['reported_mi'], p['reported_modal_usgal'], p['reported_bag_usgal']) > 0,
                f'{test}: invalid worksheet totals')
        check_values(p, first_s=times[start], last_s=times[end - 1],
                     trace_mi=miles, trace_modal_usgal=modal,
                     distance_error_pct=100 * (miles / p['reported_mi'] - 1),
                     modal_error_pct=100 * (modal / p['reported_modal_usgal'] - 1),
                     direct_total_g=integral('Eng_FuelFlow_Direct3_total[gps]'),
                     co2_g=integral('AMA_Dilute_CO2[mg/s]') / 1000)

    distance = math.fsum(p['reported_mi'] for p in phases)
    modal = math.fsum(p['reported_modal_usgal'] for p in phases)
    bag = math.fsum(p['reported_bag_usgal'] for p in phases)
    factor = 3.785411784 * 100 / (distance * 1.609344)
    check_values(rec, sheet_distance_mi=distance, sheet_modal_usgal=modal,
                 sheet_bag_usgal=bag, sheet_modal_L_per_100km=modal * factor,
                 sheet_bag_L_per_100km=bag * factor)


def check_pulls(rec, pulls, data):
    times = data['Time[s]']
    power = data['tractive_power_kw_derived']
    rpm = data['Eng_spd_CAN2__rpm']
    # Bridge shifts only when qualifying samples are at most 15 intervals apart.
    windows = []
    for i, throttle in enumerate(data['Eng_throttle_position_ECM__per']):
        if times[i] >= 0 and throttle > 70:
            if not windows or i - windows[-1][1] > 15:
                windows.append([i, i])
            else:
                windows[-1][1] = i
    test = rec['test_id']
    require(len(windows) == len(pulls) == 5, f'{test}: expected five WOT windows')
    for number, (p, (start, last)) in enumerate(zip(pulls, windows), 1):
        end = last + 1
        require((p['pull'], p['from_index'], p['to_exclusive']) == (number, start, end),
                f'{test}: invalid pull {number} range')
        peak = max(range(start, end), key=power.__getitem__)
        check_values(p, start_s=times[start], last_s=times[last],
                     peak_kw_derived=round(power[peak], 4), peak_at_s=times[peak],
                     rpm_at_peak=rpm[peak], max_rpm_in_window=max(rpm[start:end]),
                     mph_at_peak=data['Dyno_Spd[mph]'][peak],
                     force_at_peak_N=data['Dyno_TractiveForce[N]'][peak])


def pack(source):
    manifest = json.loads((source / 'replay.json').read_text(encoding='utf-8'))
    require(manifest['time_column'] == COLUMNS[0] and manifest['export_hz_nominal'] == 10,
            'Unexpected replay time base')
    recordings = manifest['recordings']
    ids = [r['test_id'] for r in recordings]
    require(len(ids) == len(set(ids)) == 4 and all(isinstance(i, str) and i.isdecimal() for i in ids),
            'Expected four distinct string test IDs')
    phases = read_checks(source / 'wltp_checks.csv', PHASE_FIELDS, 8)
    pulls = read_checks(source / 'wot_windows.csv', PULL_FIELDS, 10)
    metadata = dict(version=1, columns=COLUMNS, recordings=recordings, phases=phases, pulls=pulls)
    header = json.dumps(metadata, ensure_ascii=False, separators=(',', ':'),
                        allow_nan=False).encode('utf-8')
    output = io.BytesIO()
    # Suppress both timestamp and filename so identical inputs give identical bytes.
    with gzip.GzipFile(filename='', mode='wb', fileobj=output, compresslevel=6, mtime=0) as gz:
        gz.write(struct.pack('<I', len(header)))
        gz.write(header)
        for rec in recordings:
            data = read_trace(source, rec)
            test = rec['test_id']
            cycle = [p for p in phases if p['test_id'] == test]
            events = [p for p in pulls if p['test_id'] == test]
            require(bool(cycle) != bool(events), f'{test}: ambiguous or missing checks')
            if cycle:
                check_phases(rec, cycle, data)
            else:
                check_pulls(rec, events, data)
            for column in data.values():
                if sys.byteorder == 'big':
                    column.byteswap()
                gz.write(column)
    return output.getvalue()


def run(source, asset, command):
    if os.path.lexists(asset):
        raise FileExistsError(f'Refusing to overwrite existing or stale asset: {asset}')
    payload = pack(source)
    if not command:
        print(f'Validated private replay in memory ({len(payload)} compressed bytes).')
        return 0

    # Exclusive creation also covers another wrapper starting during validation.
    fd = os.open(asset, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600)
    try:
        with os.fdopen(fd, 'wb') as stream:
            stream.write(payload)
        return subprocess.run(command).returncode
    finally:
        asset.unlink(missing_ok=True)


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__, usage='%(prog)s [--source DIR] [-- COMMAND ...]')
    parser.add_argument('--source', type=Path, default=SOURCE, help='Private replay directory')
    split = argv.index('--') if '--' in argv else len(argv)
    args = parser.parse_args(argv[:split])
    command = argv[split + 1:]
    if split < len(argv) and not command:
        parser.error('expected a command after --')
    try:
        return run(args.source, ASSET, command)
    except (OSError, ValueError, TypeError, KeyError, csv.Error, OverflowError) as exc:
        parser.exit(1, f'reference_pack: {exc}\n')


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
