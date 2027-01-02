"""Synthetic replay fixtures only. Run: python3 -m unittest discover -s scripts"""

import csv
import hashlib
import io
import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch
import zlib

if __package__:
    from . import reference_pack as rp
else:
    import reference_pack as rp


class ReplayTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.source = Path(tmp.name)
        self.asset = self.source / 'camry.cwr.gz'
        self.recordings = []
        self.samples = {}
        self.phases = []
        self.pulls = []
        # Interleave kinds in non-sorted order to catch accidental regrouping.
        for index, test in enumerate(('004', '002', '003', '001')):
            wot = index % 2 == 0
            count = 84 if wot else 8
            rec = dict(test_id=test, file=test + '.csv', rows=count, label='Synthetic °C',
                       first_s=0, last_s=(count - 1) / 10, sheet_rows=[1])
            self.recordings.append(rec)
            samples = []
            self.samples[test] = samples
            for i in range(count):
                row = dict.fromkeys(rp.COLUMNS, 0.)
                row['Time[s]'] = row['Time[s]_RawFacilities'] = i / 10
                row['Trans_gear_CAN2'] = index + .5
                row['Dyno_Spd[mph]'] = 18.
                row['Dyno_TractiveForce[N]'] = 100.
                row['tractive_power_kw_derived'] = .804672
                row['Eng_spd_CAN2__rpm'] = 900 + i
                row['Eng_FuelFlow_Direct3_total[gps]'] = 3.
                row['AMA_Dilute_Fuel[g/s]'] = .744 * 3785.411784 / 200
                row['AMA_Dilute_CO2[mg/s]'] = -5.
                samples.append(row)
            if wot:
                for n in range(5):
                    start = 20 * n
                    # One below-threshold shift sample; peak RPM is not at peak power.
                    samples[start]['Eng_throttle_position_ECM__per'] = 71.
                    samples[start + 1]['Eng_throttle_position_ECM__per'] = 70.
                    samples[start + 2]['Eng_throttle_position_ECM__per'] = 90.
                    samples[start]['Dyno_TractiveForce[N]'] = 200.
                    samples[start]['tractive_power_kw_derived'] = 1.609344
                    self.pulls.append(dict(
                        test_id=test, pull=n + 1, from_index=start, to_exclusive=start + 3,
                        start_s=start / 10, last_s=(start + 2) / 10, peak_kw_derived=1.6093,
                        peak_at_s=start / 10, rpm_at_peak=900 + start, mph_at_peak=18.,
                        force_at_peak_N=200., max_rpm_in_window=902 + start))
            else:
                factor = 3.785411784 * 100 / 1.609344
                rec.update(sheet_rows=[1, 2, 3, 4], sheet_distance_mi=.004,
                           sheet_modal_usgal=.004, sheet_bag_usgal=.008,
                           sheet_modal_L_per_100km=factor, sheet_bag_L_per_100km=2 * factor)
                for n in range(4):
                    self.phases.append(dict(
                        test_id=test, source_row=n + 1, phase=f'Cycle, {n + 1}',
                        from_index=n * 2, to_exclusive=n * 2 + 2,
                        first_s=n / 5, last_s=n / 5 + .1, reported_mi=.001, trace_mi=.001,
                        distance_error_pct=0., reported_modal_usgal=.001, trace_modal_usgal=.001,
                        modal_error_pct=0., reported_bag_usgal=.002, direct_total_g=.6, co2_g=-.001))
        self.save()

    def save(self, columns=rp.COLUMNS):
        def write_csv(name, fields, rows):
            path = self.source / name
            with path.open('w', encoding='utf-8', newline='') as stream:
                writer = csv.DictWriter(stream, fields)
                writer.writeheader()
                writer.writerows(rows)
            return path

        for rec in self.recordings:
            path = write_csv(rec['file'], columns, self.samples[rec['test_id']])
            rec['sha256'] = hashlib.sha256(path.read_bytes()).hexdigest()
        write_csv('wltp_checks.csv', rp.PHASE_FIELDS, self.phases)
        write_csv('wot_windows.csv', rp.PULL_FIELDS, self.pulls)
        manifest = dict(recordings=self.recordings, export_hz_nominal=10, time_column='Time[s]')
        (self.source / 'replay.json').write_text(json.dumps(manifest), encoding='utf-8')

    def test_reproducible_single_member_and_binary_layout(self):
        packed = rp.pack(self.source)
        self.assertEqual(rp.pack(self.source), packed)
        self.assertEqual(packed[4:8], bytes(4))
        decoder = zlib.decompressobj(16 + zlib.MAX_WBITS)
        raw = decoder.decompress(packed)
        self.assertTrue(decoder.eof)
        self.assertFalse(decoder.unused_data)
        size, = struct.unpack_from('<I', raw)
        meta = json.loads(raw[4:4 + size].decode('utf-8'))
        self.assertEqual(meta, dict(version=1, columns=rp.COLUMNS, recordings=self.recordings,
                                    phases=self.phases, pulls=self.pulls))
        for row in meta['phases'] + meta['pulls']:
            for key in ('from_index', 'to_exclusive', 'pull', 'source_row'):
                if key in row:
                    self.assertIs(type(row[key]), int)
        expected = b''.join(struct.pack('<d', sample[column])
                            for samples in self.samples.values() for column in rp.COLUMNS
                            for sample in samples)
        self.assertEqual(raw[4 + size:], expected)

    def test_tampered_recording_or_reordered_header(self):
        with (self.source / '004.csv').open('ab') as file:
            file.write(b'\n')
        with self.assertRaisesRegex(ValueError, 'SHA-256'):
            rp.pack(self.source)
        self.save(rp.COLUMNS[::-1])
        with self.assertRaisesRegex(ValueError, 'header'):
            rp.pack(self.source)

    def test_reject_inconsistent_data_even_with_matching_hash(self):
        sample = self.samples['004'][1]
        for obj, change, reason in [
            (self.recordings[0], {'rows': 83}, 'sample count'),
            (self.recordings[0], {'last_s': 10}, 'last_s'),
            (sample, {'Time[s]': .2}, 'clocks'),
            (sample, {'Time[s]': .2, 'Time[s]_RawFacilities': .2}, 'time step'),
            (sample, {'Trans_gear_CAN2': float('nan')}, 'non-finite'),
            (sample, {'tractive_power_kw_derived': -1}, 'tractive power'),
            (self.phases[0], {'to_exclusive': -1}, 'phase range'),
            (self.phases[0], {'first_s': .1}, 'first_s'),
            (self.phases[0], {'trace_modal_usgal': .1}, 'trace_modal_usgal'),
            (self.recordings[1], {'sheet_distance_mi': 9}, 'sheet_distance_mi'),
            (self.pulls[0], {'from_index': 1}, 'range'),
            (self.pulls[0], {'peak_kw_derived': 0}, 'peak_kw_derived'),
            (self.pulls[0], {'rpm_at_peak': float('inf')}, 'non-finite'),
            (self.pulls[0], {'test_id': '099'}, 'five WOT'),
        ]:
            with self.subTest(change=change), patch.dict(obj, change):
                self.save()
                with self.assertRaisesRegex(ValueError, reason):
                    rp.pack(self.source)

    def test_check_never_creates_asset(self):
        with patch.object(rp, 'ASSET', self.asset), patch('sys.stdout', io.StringIO()), \
                patch.object(rp.os, 'open', side_effect=AssertionError('staged')):
            self.assertEqual(rp.main(['--source', str(self.source)]), 0)
        self.assertFalse(self.asset.exists())

    def test_command_sees_private_asset_then_cleanup_even_on_failure(self):
        child = '''
import gzip, pathlib, sys
path = pathlib.Path(sys.argv[1])
assert gzip.decompress(path.read_bytes())
assert sys.argv[2:] == ['--flag', 'two words']
sys.exit(7)
'''
        with patch.object(rp, 'ASSET', self.asset):
            status = rp.main(['--source', str(self.source), '--', sys.executable, '-c', child,
                              str(self.asset), '--flag', 'two words'])
        self.assertEqual(status, 7)
        self.assertFalse(self.asset.exists())
        with self.assertRaises(FileNotFoundError):
            rp.run(self.source, self.asset, [str(self.source / 'missing')])
        self.assertFalse(self.asset.exists())

    def test_stale_asset_is_not_overwritten_or_removed(self):
        self.asset.write_bytes(b'prior')
        with self.assertRaises(FileExistsError):
            rp.run(self.source, self.asset, [sys.executable, '-V'])
        self.assertEqual(self.asset.read_bytes(), b'prior')


if __name__ == '__main__':
    unittest.main()
