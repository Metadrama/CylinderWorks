# CylinderWorks

A real-time internal-combustion engine simulator and mechanical workshop for Android and Linux.

Current version: **2.0.0-alpha.5** (Flutter build 19, ARM64, offline).

## Visual clarity (alpha.5)

The selected part gets a crisp amber edge highlight (group siblings fainter), and the ring end gap is dimensioned on the metal between its two cut faces during the repair macro. Cut faces now read as a calm warm-gray machined section instead of a saturated orange wash; machined, cast and dielectric materials are differentiated. Workbench camera tools auto-hide when idle and wake on touch; a compact reframe/whole control stays available.

## Reference Lab

Open **Reference Lab** on the bench or inside **Lab**. The private research build compares recorded Camry XLE cold and hot WLTP cycles and five pairs of wide-open-throttle pulls. Tap the channel name, drag across a trace, step through individual samples or switch to the numerical table. These recordings do not drive or calibrate the engine solver. [Data boundaries, checks and local build instructions](docs/REFERENCE_LAB.md).

## What it does

- **Live running model** — two-stroke (1–5 inline cylinders on one crankshaft) and four-stroke single, with starting, idle, throttle, brake, loaded dyno pulls, coast-down, health and faults.
- **Spatial workbench** — full-screen 3D bench with CPU ray-picked parts, floating dock, section cut, DAW-style cycle timing roll, and a studio floor.
- **Mechanical 3D cutaway** — OpenGL ES renderer with GLB reference assembly, runtime-parametric moving parts, procedural full-shell castings for oversized two-strokes, and procedural expansion chambers.
- **Auto-framing Build camera** — selecting a part or field smoothly frames its region (chamber, crank, reed, ports, pipe, or a macro ring-gap view); any manual gesture takes over instantly, with reframe, whole-engine and reduced-motion support.
- **Part-level top end** — head, plug, fasteners, gaskets, barrel, liner, piston, pin and individually selectable rings, with mechanically ordered teardown/reassembly and a true-scale ring end gap.
- **Assembly-driven physics** — fitted ring bore vs. cylinder bore, filed end gap, cold clearance, gasket stack, seals, fuel and oil choices feed blow-by, compression, knock, seizure and wear. A rebore keeps the old rings: fit a matched set through ring service.
- **Guided ring repair** — compression and leak-down tests on an isolated copy, trace the leak, strip the top end, inspect the gap, fit matching rings, reassemble, retest and compare before/after; practice mode never touches your build.
- **Two-stroke configuration** — bore, stroke, rod, compression, port timings and reed lift; TZM 150 and 250 MX presets; crank-angle previews before applying.
- **Expansion chamber & scavenging** — mean-piston-speed rev limiter, automatic or editable tuned pipe length, finite-volume 1D wave solver coupled to the exhaust port, procedural 3D chamber, dimension-matched procedural audio, and pipe-pressure / delivery-ratio / trapped-charge telemetry.
- **Run, Lab and Build pages, plus a View sheet** — streamlined three-page navigation with `Lab` merging Cycle, Gauges, Dyno, Health (+ Rebuild), and What-if; global `View` sheet for modes, part labels, camera, shell and layers; `Device & simulation` in Settings.

## Building

Prerequisites: Flutter SDK, Android SDK/NDK, CMake/Clang for the native engine.

```bash
export ANDROID_HOME=/path/to/android-sdk
export ANDROID_SDK_ROOT=/path/to/android-sdk
flutter test --no-pub
flutter analyze --no-pub --no-fatal-infos
flutter build apk --release --split-per-abi --target-platform android-arm64 --no-pub
flutter build linux --release --no-pub
```

The Android build is offline (`--no-pub`) and requests no `INTERNET` permission. Native physics, renderer and audio sources live under `native/engine/`; tests live under `native/tests/` and `test/`. On Linux with Mesa, `bash scripts/test_native.sh` builds and runs every native suite (pass `san` for AddressSanitizer + UndefinedBehaviorSanitizer).

## Physics documentation

The equations, calibration assumptions, validation numbers and honest limits are documented in `docs/PHYSICS.md` in the delivery workspace.

## Notes

- TZM 150 and 250 MX dimensions are user-requested reference dimensions, not manufacturer-validated engine maps.
- The stock two-stroke dyno baseline was intentionally re-baselined in v0.13 by the coupled pipe and scavenging model; the four-stroke model is unchanged.
- Physical Galaxy S21 Ultra thermal, speaker and controller testing remains with the operator.
