# Reference Lab · alpha.4

## Using the recorder

Open **Reference Lab** in the workbench header or the Lab panel. Finish or cancel a dyno pull first. A running engine pauses for the visit; an engine paused by its user stays paused after leaving. The replay clock is independent of the engine and stops on app suspension.

- **WLTP cycle:** Cold and hot follow a common recording clock. All starts at +2 seconds. Jump to start for the lead-in, or choose a phase to focus on the collection window. Fuel use shows the selected phase or all four workbook phases. Toggle Modal (exhaust-derived) vs Emissions bag. The direct meter channel is separate.
- **WOT pulls:** Each selection pairs one acceleration window from each of the two recordings by elapsed time since its own onset. The runs are not stretched. A dash means there is no corresponding sample. Each peak shortcut moves to the peak for that recording, not both maxima at once. The fuel and operating conditions differ; this is not a controlled test of octane alone.
- **Inspect:** Tap the channel name to switch readings. Drag, hover or use arrow keys on the plot. Tap the table icon for individual samples around the cursor. Use the bottom controls to seek, step one sample, play/pause or cycle speed. Step/seek pauses playback. The plot preserves within-pixel extrema; the cursor reads the underlying sample, not a downsampled average.
- **Signal quality:** Gear and mode codes are shown as raw numbers in the table; fractions mark uncertain transitions. Leading simultaneous zero ECM readings before controller activity are masked on the plot. Recorded timestamps are retained; the plot uses the nominal 100 ms grid and values are not interpolated. In `61808044`, 407 recorded voltage samples fall below 5 V. Electrical readings for this run are flagged, not interpreted as a confirmed vehicle fault. Both WOT target-speed channels are zero throughout. A plotted tractive kW sample is the product of the dynamometer's aggregate tractive force and roller speed; it is not crankshaft power. Source details are under the information icon.

## Local-only data build

No recordings, original archive or paper belong in Git. The public checkout builds with a notice only; the lab explains that recordings are unavailable rather than substituting synthetic values. Source: [Argonne D3, 2018 Camry XLE](https://www.anl.gov/taps/d3-2018-toyota-camry-xle). The [EPA engine paper](https://doi.org/10.4271/2019-01-0249) concerns a different Camry LE and is not applied to these data. The resulting private binaries and screenshots contain user-provided data; do not publish them until redistribution rights are established.

From the repo root with Python 3, Flutter and the platform build tools available, place the unpacked research folder `CylinderWorks-Camry-Reference` beside the checkout, or set `--source DIR` before `--`. It contains `replay.json`, four recording CSVs, `wltp_checks.csv` and `wot_windows.csv`.

```sh
python3 scripts/test_reference_pack.py
python3 scripts/reference_pack.py
python3 scripts/reference_pack.py -- flutter test --no-pub -r expanded
python3 scripts/reference_pack.py -- flutter build linux --release --no-pub
python3 scripts/reference_pack.py -- flutter build apk --release --split-per-abi --target-platform android-arm64 --no-pub
```

The packer checks hashes, headers, clocks, sample counts, signed tractive power, phase integrals and all ten peak windows. It stages `assets/reference/camry.cwr.gz` only for the wrapped command, refuses to overwrite an existing pack and cleans up on return, including a failed build. Run commands sequentially. A hard process kill may leave a stale pack; check the directory before building. `.gitignore` prevents tracking, not packaging. For redistribution use a **clean, separate checkout** and check the APK contents for the absence of `camry.cwr.gz`; do not reuse a private output directory.

## Data contract

The single gzip stream contains a little-endian uint32 JSON byte length, UTF-8 metadata (version, column names, recording IDs and windows), then little-endian float64 columns in manifest order. The decoder validates layout, finite values, timing and bounds off the main isolate. All window indices are zero-based and end-exclusive. Zero-copy views keep chart input stable during playback. No new platform permissions, services or native dependencies.

For the audited pack, the asset-enabled test additionally checks 46,869 source rows, both cold/hot coolant samples, the integrated modal fuel across all eight phase windows, and every derived acceleration peak. These are replay integrity checks, not simulation accuracy claims. No physics, mechanical geometry, or active build state is changed by the reference data.