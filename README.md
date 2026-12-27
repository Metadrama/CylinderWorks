# CylinderWorks

A real-time internal-combustion engine simulator and mechanical workshop for Android and Linux.

Current version: **0.13.0** (Android versionCode 2014, ARM64, offline).

## What it does

- **Live running model** — two-stroke (1–5 inline cylinders on one crankshaft) and four-stroke single, with starting, idle, throttle, brake, loaded dyno pulls, coast-down, health and faults.
- **Mechanical 3D cutaway** — OpenGL ES renderer with GLB reference assembly, runtime-parametric moving parts, procedural full-shell castings for oversized two-strokes, and procedural expansion chambers.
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

The Android build is offline (`--no-pub`) and requests no `INTERNET` permission. Native physics, renderer and audio sources live under `native/engine/`; tests live under `native/tests/` and `test/`.

## Physics documentation

The equations, calibration assumptions, validation numbers and honest limits are documented in `docs/PHYSICS.md` in the delivery workspace.

## Notes

- TZM 150 and 250 MX dimensions are user-requested reference dimensions, not manufacturer-validated engine maps.
- The stock two-stroke dyno baseline was intentionally re-baselined in v0.13 by the coupled pipe and scavenging model; the four-stroke model is unchanged.
- Physical Galaxy S21 Ultra thermal, speaker and controller testing remains with the operator.
