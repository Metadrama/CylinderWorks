# CylinderWorks — handover notes (2026-12-27, v0.13.0)

Repo: `github.com/Metadrama/CylinderWorks`, default branch `master`.
Local checkout: `/home/admin/workspace/CylinderWorks`, `master` tracking `origin/master`.
Current version: **0.13.0** (`pubspec.yaml` versionCode 14 / Android versionCode 2014, label `CylinderWorks 0.13.0`).
Delivery directory: `/home/admin/workspace/`.

## What landed in v0.13.0

| area | change |
|---|---|
| Rev limit | Mean-piston-speed ceiling (`maxMeanPistonSpeed`, 14–26 m/s, default 21) replaces the old ~5,400 rpm two-stroke cutoff. Stock 11,560 rpm, TZM 150 11,667 rpm, 250 MX 8,750 rpm. Hysteresis, over-rev damage and limiter reason 8. Four-stroke keeps its fixed 4,200 rpm limit. |
| Exhaust pipe | Quasi-1D finite-volume Euler solver (`ExhaustPipe`, 18–96 cells) with header / diffuser / belly / baffle / stinger, HLL fluxes, wall friction and heat transfer, coupled both ways to the exhaust port through a quasi-steady orifice. Auto tuned length targets 78% of cut rpm; `pipeLength` 0 = auto or 300–1800 mm override. |
| Scavenging | Return-pulse, pipe pressure, delivery ratio and trapped charge telemetry; reverse exhaust and transfer flow included. |
| 3D / audio | Procedural expansion chamber built from the same pipe dimensions, slip-joint collar, cone bands, outlet lip; drawn on Ports layer in cutaway/closed modes; fans out for 2–5 cylinders; new **Pipe** camera preset. Audio uses the exact pipe dimensions in a separate linear acoustic chamber model. |
| UI | Build MPS limit and pipe-length reels, derived rev limit / tuned length / resonance / chamber diameters; Explore live “Exhaust pipe & scavenging” readings; multi-cylinder pipe fanning. |
| Tests | Powerband validation (`native/tests/powerband_test.cpp`), exact pipe audio checks, chamber visibility/camera checks, MPS/pipe UI tests. |

Earlier v0.4–v0.12 work is also in the repo history: cold start/idle governor, loaded dyno pulls, thermal/wear health, runtime-parametric 2T geometry and full-shell castings, TZM 150 / 250 MX presets, 1–5 inline cylinders on one crankshaft, adaptive rendering, Android/Linux bridges, controller input.

## Validation status

- Flutter: `flutter test --no-pub` — **76 passed**. `flutter analyze --no-pub --no-fatal-infos` — clean except 25 pre-existing `material.dart` deprecation infos.
- Native optimized suite (`cutaway`, `dyno`, `health`, `cold_start`, `two_stroke`, `throttle`, `engine_audio`, `multi_cylinder`, `powerband`) — all pass.
- Native ASan/UBSan suite — all 9 pass. Only `multi_cylinder_test.cpp` wall-time limits relax under sanitizers (optimized: 10 s five-cylinder in 2.78 s, 5 s audio in 1.31 s; sanitizer: 25.0 s / 11.3 s).
- Documented validation in `/home/admin/workspace/docs/PHYSICS.md`: shorter pipe moves peak up, longer moves it down; TZM/250 MX torque–BMEP–trapping hump; limiter recovery; extreme 40×40 L300 and 90×90 L1800 stable.
- Physical S21 Ultra test of v0.13.0 APK is still operator-tested only.

## Build / test commands (offline)

```bash
export ANDROID_HOME=/home/admin/android-sdk
export ANDROID_SDK_ROOT=/home/admin/android-sdk
cd /home/admin/workspace/CylinderWorks
/home/admin/flutter/bin/flutter test --no-pub -r expanded
/home/admin/flutter/bin/flutter analyze --no-pub --no-fatal-infos
/home/admin/flutter/bin/flutter build linux --release --no-pub
/home/admin/flutter/bin/flutter build apk --release --split-per-abi --target-platform android-arm64 --no-pub
```

Native tests are built with the source list in `/tmp/cw10-native.sh` (`-pthread -std=c++17 -O3`, or `-O1 -g -fsanitize=address,undefined`). Android build uses the established development debug signing certificate (not a production key). Native files using `-Ofast` need `-fno-fast-math` for finite checks (`cold_start.cpp`, `engine_core.cpp`, `scene_renderer.cpp`, `engine_audio.cpp`, `gltf_model.cpp`, `parametric_2t.cpp`, Android renderer).

## Delivered artefacts

In `/home/admin/workspace/` (not committed to Git):

- `CylinderWorks-0.13.0-arm64.apk` — sha256 `5c5afbdd736192a655b1082ab3dc7fb5a6191644eaabf26c730f8e580a3a6d37`
- `CylinderWorks-0.13.0-preview.png` — 1838×2150 live Linux release captures
- `CylinderWorks-0.13.0-sound.wav` — 27 s 48 kHz mono PCM16, stock / TZM 150 / 250 MX
- `docs/PHYSICS.md` — full physics, validation numbers and honest limits

Do not overwrite older release files; create new versioned files exclusively.

## Known limits / intentional behavior

- Stock two-stroke dyno baseline intentionally changed in v0.13: 2 N·m stall pull now holds 2.3685 s / 49 samples (old 1.663 s / 32); 5 N·m load stays on the pipe. Do not compare pre-v0.13 stock runs as if unchanged. Four-stroke unchanged.
- Pipe geometry fractions, 500 m/s wave speed, 78% ceiling target and loss coefficients are heuristic calibrations for physical trends, not measured data for a named engine.
- Cylinder is single-zone; pipe is 18–96 cells: no 3D CFD, spatial flame, silencer, airbox or variable wall temperature. Delivery ratio/trapping are model bookkeeping, not measured scavenging efficiency.
- Audible chamber shares dimensions with the pipe solver but is a linear acoustic model, not the Euler solution.
- Multi-cylinder pipes are fanned for visibility, not routed plumbing.
- TZM 150 / 250 MX are user-requested reference dimensions, not manufacturer maps.
- Android uses the debug certificate.

## Open / next

- Install and run `CylinderWorks-0.13.0-arm64.apk` on the S21 Ultra; check thermal throttling, speaker output and touch/controller.
- Decide whether to create a GitHub tag/release for v0.13.0.
- Potential future physics work: stronger scavenging model / short-circuiting, richer wave model, calibration against measured traces, silencer/airbox, per-component wear. Keep existing tests and honest limits in sync.
- `HANDOVER.md` was replaced on 2026-12-27; previous 2026-12-22 notes described only the early cold-start prototype.

## Git notes

- Commit `f191ba0` (v0.13.0) and `20a54ae` (v0.3.0 Mechanical Reality checkpoint) are on `origin/master`.
- In this sandbox, direct `git push` to github.com returned HTTP 502 through the egress proxy; GitHub Git Data API (or the GitHub MCP tools) works, and `http://ghp-ro.alibaba-inc.com/github.com/Metadrama/CylinderWorks.git` provides read-only fetch/ls-remote.

## UI reorganisation (unreleased, branch `ui/run-lab-build`, PR #12)

- PR: https://github.com/Metadrama/CylinderWorks/pull/12 (`ui/run-lab-build` → `master`, commit `dfedfd3`; UI-only, version intentionally not bumped).
- Merged `Explore` + `Test` into **Lab** (`Cycle`, `Gauges`, `Dyno`, `Health`, `What-if`). Bottom nav is now `Run | Lab | Build | [View] [Settings] [Expand]`.
- Moved view modes, part-label toggle, shell, camera presets and visible parts into a live-updating global **View** bottom sheet (keeps `Cutaway` on first open of `Lab`).
- Moved `Rebuild engine…` into **Lab → Health** (replacing the bounce from `Health` to `Build → Builds`).
- Moved `Device & simulation` into **Settings** with a live-updating bottom sheet, added a `Part labels in Lab` toggle in Settings, and renamed `Growth / Conserve / Autophagy` to `High / Balanced / Low`.
- Collapsed `Starting system` on `Run` while running, added inline `Stop engine` on `Dyno`, folded secondary `Derived geometry` into `More derived values`, and cleaned up internal jargon (`Lab governor` → `Hold rpm`, `Motion` → `Mechanism`, `Flow` → `Gas flow`, `Pose only` → `Paused`).
- Full map in `docs/UI_MAP.md`.

### Verification & APK (2026-12-27/28)

- `flutter test`: **76/76 passed**.
- `flutter analyze --no-fatal-infos`: **0 errors, 0 warnings** (25 pre-existing `material.dart` infos only).
- Built release APK on Windows: `build/app/outputs/flutter-apk/app-arm64-v8a-release.apk` (**23.67 MB**, SHA-256 `FD469A0D8DF465697AACC1204D9AEB8C3A8B297CB9EB91F5F64A6B5DC062B5B0`).
- Installed and visually verified on **WSA** (`127.0.0.1:58526`, 1920×1080 landscape): `Run`, `Lab` (keeps `Cutaway` + 7 part labels), and global `View` sheet. Old v0.13.0 debug-signed APK had to be uninstalled first due to signature mismatch.
- WSA `wm size 1080x2340` portrait override rendered the Flutter panel black (reset back to `1920×1080` / `200 dpi`); phone portrait ergonomics still need an S21 Ultra check.

### Open / next (updated 2026-12-28)

- Review/merge PR #12 once S21 Ultra portrait feel is checked.
- **4-stroke next:** Currently fixed to `assets/3d/cutaway.glb` (60×80 mm, 226.19 cc, 4,200 rpm limit) with no `parametric_4t.cpp`. Decide between hybrid (keep/upgrade `.glb` castings + procedural moving valvetrain/piston/crank) vs. pure procedural C++.
- **Component layer (top-end slice):** Replace abstract parameters/single wear scalar with real parts (pistons, ring sets, bore classes) and granular service.
- **Visual/native polish noted in WSA walkthrough:** Tone down cutaway combustion glow (washes out metal while running), and check `Step to TDC →` behaviour while stopped.
