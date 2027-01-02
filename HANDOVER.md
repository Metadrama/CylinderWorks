# CylinderWorks — Visual clarity (2027-01-02, v2.0.0-alpha.5)

Local branch `feature/visual-alpha5` from committed alpha.4 `c87bbae`. Addresses the "still looks like a toy" feedback. No physics changes; Reference Lab and private-data handling unchanged.

**Product mental map (committed):** [`docs/PRODUCT_OUTLOOK.md`](docs/PRODUCT_OUTLOOK.md) is the curated spec (positioning, near-1:1 fidelity, diagnostics, hierarchy, acceptance checks); [`docs/CHRONOLOGY.md`](docs/CHRONOLOGY.md) is the full decision timeline from the "toy" feedback through the data-first pivot to alpha.5.

- **Selection highlight**: `uSelected`/`uGroup` uniforms; the exact picked part gets a crisp amber silhouette edge, group-mask siblings a fainter glow. Selection is pushed to native via `setSelection` (also auto-set on pick) and echoed per frame; Flutter sends it on every pick/isolate change and, during a repair job, on the inspected ring.
- **Ring-gap dimension**: `GltfModel::RingGapEndpoints` reconstructs the two filed cut-face centers from the split-ring math; `ProjectPartAnchors` projects them into `dimEndpoints` with `dimValueMm` = effective cold gap, `dimValid` only when bench stage ≥ 3, a ring is selected and both points are on-screen. Flutter `DimensionOverlay` draws extension lines + dimension + mm label between the cut faces in the repair macro.
- **Materials / cut faces**: refined metal/roughness (machined brighter/smoother, cast duller/rougher, ceramic dielectric); GLB `section`/`cut2t`/`*_section` materials and clip backfaces overridden to a calm warm-gray cut finish; thin machined-edge catch. Saturated colour now reserved for intake/exhaust function and selection.
- **Chrome**: workbench camera tools auto-hide after ~2.5 s idle and wake on touch; console chrome unchanged; compact reframe/whole control stays available; part card shows a group-aware Assembly line.
- Bridge: new `ControlsSnapshot`/map keys `selectedPart`, `selectedCylinder`, `selectionGroupMask`, `dimEndpoints`(4), `dimValueMm`, `dimValid`; additive Kotlin `setSelection` path; Dart `engine_state` parses them.
- Verification: Flutter **117/117**; native optimized **12/12** and ASan/UBSan **12/12**, both on the final delivered tree. Linux release driven under Xvfb: before/after cut faces, the 1.851 mm gap callout between cut faces, piston selection + Assembly card, wide layout.
- Delivery in Files: `CylinderWorks-2.0.0-alpha.5-arm64.apk` (versionCode 2019, SHA-256 `3b212d5ef51f0b1d007e91f41d7cc8a8bc5ac7780908ae93ad38e2aeea7e24f4`, dev cert, replay pack included) and `CylinderWorks-2.0.0-alpha.5-preview.png`. Private; do not publish. S21 Ultra device checks remain with the operator.
- **Pushed to GitHub** via the Git Data API (direct `git push` is DNS-blocked): branch [`feature/visual-alpha5`](https://github.com/Metadrama/CylinderWorks/tree/feature/visual-alpha5) = alpha.3 `1c702be` → alpha.4 `45e7dc3` → alpha.5 `609715c`, verified byte-identical to the local tree (fetch diff = 0). `master` and `feature/workbench-alpha3` (alpha.3) untouched. Local tip `2d5264a`.

---

# Earlier: Reference Lab (2027-01-02, v2.0.0-alpha.4)

Local branch `feature/reference-lab-alpha4`, based on the local alpha.3 tree. See [Reference Lab](docs/REFERENCE_LAB.md) for the offline build wrapper, playback controls and data contract. The existing two-stroke and four-stroke solvers are unchanged.

- Enter **Reference Lab** from the bench header or Lab panel. Playback pauses live operation, rejects active pulls and preserves an existing user pause. Back returns to the bench. Recorded traces are never written to the active engine or its stored build.
- Private pack: Argonne D3 Camry XLE WLTP cold/hot (61808015 / 61808016), plus five WOT pulls per test (61808023 / 61808044). Use the source panel for conditions. These vehicle traces are not engine maps. The EPA LE paper describes a different test article.
- Use `python3 scripts/reference_pack.py -- flutter test --no-pub -r expanded` for the extra real-recording test. A checkout without the recording pack exercises the public no-data state instead. Do not commit data, upload the private APK or include it in CI artifacts. Build a public APK separately and confirm the compressed asset is absent.
- Delivery in workspace Files: `CylinderWorks-2.0.0-alpha.4-arm64.apk` (28,659,754 bytes, versionCode 2018, SHA-256 `0e37207bab0a3fc472d1e1528701ee7343615c2529ca395a4c6e799d3d6808fd`) and `CylinderWorks-2.0.0-alpha.4-preview.png`. The workspace APK is private. The subsequent normal Android build in `build/` was verified to exclude recordings.
- 107 Flutter tests with private data and six Python packer tests passed. Analyzer: 35 deprecation infos, no warnings/errors. Linux release driven under Xvfb; Android APK verified, not run on a phone. No native solver changes; C++ suites not rerun. Future Flutter compatibility: plan migration off the standalone Kotlin Gradle plugin.
- Device QA: verify cold/hot temperature at +2.0 s, phase selection, playback speed, interrupted scrubs, unequal WOT tails, table/trace switching, rotation, and gamepad release on entry. Check return from a running and an already-paused engine. Test phone thermal behaviour under sustained playback. The private ARM64 build uses the development signing identity. Back up data before changing signing keys.

---

# Earlier handover notes (2026-12-28, v2.0.0-alpha.3)

Repo: `github.com/Metadrama/CylinderWorks`, default branch `master`.
Working branch: **`feature/workbench-alpha3`**, cut from `v2/spatial-workbench` `9aa4f03` (which includes PR #12's UI reorganisation). Local checkout: `/home/admin/workspace/CylinderWorks`.
Current version: **2.0.0-alpha.3** (`pubspec.yaml` versionCode 17, label `CylinderWorks 2 α3`, offline).
Delivery directory: `/home/admin/workspace/`.

## What landed in alpha.3 (workbench, auto-framing, ring repair)

| area | change |
|---|---|
| Workbench shell | `lib/main.dart` rewritten: full-screen 3D bench stays mounted; header bar, contextual part card, one inspector surface, `Run / Lab / Build / Repair` dock with hand-crank, timing roll and section cut as collapsible drawers; back navigation pops the job instead of leaving it; keyboard/safe-area-aware viewport insets (`_syncInsets`) measured from the actual dock (`SizeChangedLayoutNotifier`). Dark engineering theme with amber/teal accents in `lib/ui/instruments.dart`. |
| Auto-framing camera | `SceneRenderer::BenchFocus(target, animate)` in `scene_renderer.cpp`/`camera.cpp`: native interpolated framing from real part bounds (`GltfModel::WorkbenchBounds`) including macro ring-gap views; manual orbit/pan/zoom/pick cancels instantly; reframe after inset/viewport changes; `-1` enters without moving, `-2` restores the pre-Bench view; reduced-motion snaps. |
| Top-end model | `parametric_2t.cpp`/`gltf_model.cpp`: head, plug, fasteners, head/base gaskets, barrel, liner, piston, pin and both rings as separately pickable parts (`100*(cylinder+1)+id`, ids 10–20); staged teardown (0 intact → 1 head off → 2 barrel lifted with ports → 3/4 rings squared in the lifted liner at true scale with the effective cold gap, including out-of-range values); wear shading; inline neighbours dimmed; pick/draw/clip share transforms for stock, custom and full-shell builds. |
| Fitted-part physics | `engine_spec.h`/`cold_start.cpp`: per-slot ring fit (nominal bore + filed gap), ring vs. bore wear split, effective cold end gap `EffectiveColdEndGapMm`, blow-by, dual-node thermal, gasket/torque/seal/fuel/oil mechanisms; `HealthState::ToJson/FromJson`; `RestoreHealthAt`, `FittedTopEnd(slot)`, `ColdRingGapMm(slot)`. |
| Shop diagnostics | `RunDiagnostics()` rebuilt as an isolated air-only motored test at 300 rpm, 20 °C, spark and fuel inhibited, 3 settling cycles + 1 measured full cycle; reports gauge pressure, leak-down split (rings vs. head gasket), crankcase hold, live clearances, `valid`/`focusCylinder`/`motoringRpm`; never mutates live state. |
| Repair workflow | `EngineCore::BenchCommand` (flat JSON, `native/engine/core/bench_state.h`): `enter/exit/preview/apply/spec/practice/beginRepair/test/stage/fit/finish/cancel/service`; jobs run on an isolated `ColdStart` copy — only `finish` installs rings on the selected cylinder; practice (54.50 mm rebore with 54.00 mm rings) never touches the build; starting, pulls and engine switches are blocked while a job is open; partial-record validation, atomic apply. `lib/rebuild/repair.dart` is the guided inspector with before/after readings and stale-result invalidation. |
| Machining semantics | A bore change (Build → Apply) **keeps the installed rings** — the gap widens by π × Δbore. A **full rebuild renews parts with rings matched to the bore** (`ColdStart::Rebuild` zeroes the stale fit). Targeted ring service keeps other cylinders' fits and unrelated damage. |
| Persistence | `workshop.json` schema v2 (atomic, versioned, `.bak` recovery, stale-writer rejection) on Android (`WorkshopStore.kt`) and Linux (`workshop_store.h`): installed 2T config/tune/spec + all five health slots + legacy library/reference migration. `EngineCore::WorkshopState/RestoreWorkshopState` round-trips exactly. |
| Flutter Build | Staged parts/fluids editor (`lib/ui/parts_editor.dart`, `bench_specs.dart` rewrite): fitted vs. draft comparison, preview (render-only spec cache, never `SetConfig`), one-shot Apply, per-cylinder inspection focus, contextual camera targets on field focus, Repair link. `bench_channel.dart` is the shared command wrapper. |

## Delivered artefacts (alpha.3)

In `/home/admin/workspace/` (not committed to Git):

- `CylinderWorks-2.0.0-alpha.3-arm64.apk` — versionCode 2017, label `CylinderWorks 2 α3`, sha256 `21ba53fa7318b47ba32b0fac43d0b9cd3624761a58882812065625eccc49165a`, signed with the established development debug certificate (sha256 `38bf4e52f18b32f74ccd201087a024e531eeec8c17bfbff4019cc1fa7e519f06`). The Windows-built v2.0.0-alpha.1/2 pre-releases used a different keystore, so one of them must be uninstalled first.
- `CylinderWorks-2.0.0-alpha.3-preview.png` — six live Linux release captures: workbench, macro ring-gap view, before/after repair report, Build part detail, baseline test, and the wide layout.
- Local commit `4c3cce2` on `feature/workbench-alpha3`.
- **Pushed to GitHub:** branch [`feature/workbench-alpha3`](https://github.com/Metadrama/CylinderWorks/tree/feature/workbench-alpha3) (tip `650b5cb`, fast-forward from `v2/spatial-workbench` `9aa4f03`), verified byte-identical to the local tree via a fetch diff.

Do not overwrite older release files; create new versioned files exclusively.

## Validation status (alpha.3)

- Flutter: `flutter test --no-pub` — **90/90 passed**; `flutter analyze --no-pub --no-fatal-infos` — 0 errors/warnings (pre-existing `material.dart` deprecation infos only).
- Native: all 12 suites (`bench_session`, `cold_start`, `cutaway`, `dyno`, `health`, `two_stroke`, `throttle`, `engine_audio`, `multi_cylinder`, `powerband`, `teardown`, `workbench_physics`) pass **both** optimized (`bash scripts/test_native.sh`) and under AddressSanitizer + UndefinedBehaviorSanitizer (`bash scripts/test_native.sh san`). Sanitizer wall-time gates relax only for the five-cylinder simulations (`multi_cylinder` 25 s; `powerband` high-rpm 25 s, measured 10.3 s under ASan).
- Key numbers: practice 54.50/54.00 → **7.41 bar gauge, 59.3 % leak, 1.851 mm gap**; matched rings → **14.18 bar, 1.5 %, 0.280 mm**; ring-only repair restores compression while preserving unrelated slot damage; `bench_session_test` proves preview isolation, blocked starts/pulls during teardown, finish-only commit, cancel-restore and exact restart round-trip.
- Linux debug app driven under Xvfb through launch → Build → parts → repair flow (screenshots captured; content verified by pixel statistics — the sandbox cannot display images to the operator).
- Physical S21 Ultra test of the alpha.3 APK remains operator-tested only.

## Known limits / intentional behavior

- The rebore-keeps-old-rings semantics is deliberate: build a 90 mm bore from a 54 mm engine and compression collapses until rings are fitted (Build parts editor, ring service, or a full rebuild). This is the product story, not a bug.
- `Invalid mesh 3/5` log lines during bench-mode GLB draws are non-fatal (suppressed stock casting meshes).
- Diagnostics are simulated (air-only model at 20 °C); ring-gap geometry, blow-by and gasket maps remain heuristic calibration, not measured data for a named engine.
- Android still uses the development debug signing certificate.

## Open / next

- S21 Ultra portrait/landscape, thermals, speaker and controller checks of `CylinderWorks-2.0.0-alpha.3-arm64.apk`.
- Review `feature/workbench-alpha3` on GitHub; fast-forward `v2/spatial-workbench` or open a PR, and decide the alpha.3 GitHub pre-release.
- Later: 4-stroke hybrid top end, more lessons (seal aging, detonation, cold seizure), diegetic shop instruments, calibration against a measured engine.

---

# Earlier: handover notes (2026-12-27, v0.13.0)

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
- 2026-12-31: `feature/workbench-alpha3` pushed via the Git Data API using the stored credential (`api.github.com` resolves; `github.com` does not), replaying the three local commits and verified with a fetch diff.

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

---

## v2 Spatial Workbench & 1:1 Physics Lab (branch `v2/spatial-workbench`, 2026-12-28)

Branched off `ui/run-lab-build` (`46b32c2`). Local Windows workspace: `C:\Users\Aminnur\CylinderWorks-ui` (keep `C:\Users\Aminnur\CylinderWorks` untouched).

### What landed so far

| commit | milestone | summary |
|---|---|---|
| `92e26e3` | **M0 + M1** | **GL & solver fixes:** Split `GltfModel::Draw()` into explicit opaque then translucent passes + gated `DrawInline` glow on `gas` (fixes orange washout on solid metal); clamped combustion glow (`uCycle.z`) to chamber interior with normal & AO falloff; refreshed `pCyl`/`pCase` after leak orifices in `Exchange2T` (keeping transfer/exhaust overlap symmetry); smooth implicit exponential relaxation on blow-by leaks. **Spatial workbench:** Revived `grid_plane.cpp` as lit studio floor (`25/100 mm` cutting-mat grid + radial contact AO), added `BuildBenchStand2T()` bolted to crankcase lugs (`parametric_2t.cpp`), analytic cavity AO, `SetViewportInsets()` lens-shift framing, full-screen 3D launch (`MainApp(initialWorkbench: true)` in `main()`, default `false` for legacy tests), floating bottom dock (`Start`, `Hand-crank`, GLES 3.0 `uClipPlane` section cut slider, `Run/Lab/Build/View/Settings`), CPU ray-triangle 3D part picking (`GltfModel::Pick` / `PickInline` → `partPicked` → floating Part Card), `EngineControlsPanel` kept mounted via `Offstage` so 73 ms polling never stops. Wired across Android JNI/Kotlin & Linux `desktop_host.cpp`. |
| `5cb27ed` | **M2** | **Granular parts, elastomers, fluids & shop diagnostics:** Created `native/engine/core/engine_spec.h` (`FuelSpec`, `OilSpec`, `ElastomerSpec`, `GasketSpec`, `TopEndSpec`, `EngineAssemblySpec` with zero-dependency JSON, `ShopDiagnostics`). Updated `MakeGeometry2T(config, baseDeltaMm, headDeltaMm)` for real base/head gasket timing/squish/CR/crankcase shifts. Updated `cold_start.h/.cpp` with dual-node thermal (`pistonTempK` + `headTempK` with `0.55×` skirt / `0.72×` ring `ΔT`), live PTW clearance & ring end-gap, cold/hot/ring-butt seizure (`seizureCause` 1/2/3), ring-pack blow-by & FMEP, fuel RON/ethanol knock & E85 leaning (carb anchored at 14.7), 2T oil displacement/wear/fouling, elastomer crank-seal degradation (NBR vs. Viton vs. Silicone) + bidirectional air-leak orifice, head-gasket torque leak, `ServicePart(0..7)` (incl. `7 = Age +10 h soak`), and `RunDiagnostics()` (cranking WOT compression + closed-TDC leak-down + 2T crankcase pressure hold). Added `native/tests/workbench_physics_test.cpp` and `lib/ui/bench_specs.dart` (`Top-End`, `Seals & Gaskets`, `Fuel & Oil`, `Shop Tools`), linked from bottom dock and 3D Part Card `Specs`. |
| `47ff6f1` | **DAW Roll** | **Real-time DAW MIDI Timing Roll (`lib/ui/cycle_timeline.dart`):** Replaced static/flashing phase text with a positional multi-lane DAW piano-roll (`CycleTimelineRoll`) for 2T (`0..360°`, `SPARK / POWER / EXHAUST (with Blowdown) / TRANSF / REED / COMPR`) and 4T (`0..720°`, `SPARK / POWER / EXH VLV / INT VLV (showing 360° overlap) / COMPR`). Includes 60 FPS finite per-poll playhead glide + comet trail, live DAW channel-strip meters, pressure waveform backdrop, multi-cylinder polyphonic ghost playheads, 1-tap slow-mo pills (`1× / ¼× / ⅒× / 1/40`), and direct touch scrubbing. Wired into Spatial Workbench (open by default above horizontally scrollable phone-safe dock) and `Lab → Cycle`. Added `test/cycle_timeline_test.dart`. |

### Verification & Pre-Releases

- **Native tests:** `workbench_physics_test` + `dyno_test` + `two_stroke_test` pass (stock dyno baseline bit-for-bit intact: `2.3685 s / 49 samples`). On Windows WinLibs `g++`, pass `-static` to avoid DLL entry-point error `-1073741511`.
- **Flutter:** `flutter test` — **80/80 passed**. `flutter analyze --no-fatal-infos` — **0 errors, 0 warnings** (pre-existing `material.dart` infos only).
- **GitHub Pre-Releases (for direct phone download):**
  - `v2.0.0-alpha.1` (`5cb27ed`): https://github.com/Metadrama/CylinderWorks/releases/tag/v2.0.0-alpha.1 (`CylinderWorks-v2-alpha1-arm64.apk`)
  - `v2.0.0-alpha.2` (`47ff6f1`): https://github.com/Metadrama/CylinderWorks/releases/tag/v2.0.0-alpha.2 (`CylinderWorks-v2-alpha2-arm64.apk`)

### Windows Toolchain Notes

- Git: `C:\Program Files\Git\cmd\git.exe` (prepend to `$env:PATH`)
- GitHub CLI: `C:\Program Files\GitHub CLI\gh.exe` (logged in as `Metadrama`)
- Flutter: `C:\Users\Aminnur\flutter\bin\flutter.bat`
- Java 21: `$env:JAVA_HOME = "C:\Program Files\Eclipse Adoptium\jdk-21.0.12.101-hotspot"`
- Android SDK/NDK: `C:\Users\Aminnur\AppData\Local\Android\Sdk` (NDK `28.2.13676358`)
- Note: Android `SurfaceView` does not support `BackdropFilter` blur; keep floating overlays alpha-tinted opaque (`Color(0xE6191B1C)`).

### Remaining Roadmap (`v2/spatial-workbench`)

1. **B1.3 — Persistent `workshop.json` v2:** Migrate Android `WorkshopStore` from `SharedPreferences` to atomic `filesDir/workshop.json` (`schemaVersion: 2`) persisting active assembly/rubbers/fluids/wear across restarts on both Android & Linux.
2. **Milestone 3 (Tracks D + E):**
   - **D1:** Sub-joint split in `Joint2T` (`Head2`, `Barrel2`, `Liner2`, `Plug2`, `Studs2`, `HeadGasket2`, `BaseGasket2`, `TopRing2`, `SecondRing2`, `WristPin2`, `CrankSealL2/R2`, `Flywheel2`) + animated top-end teardown + visually cut real ring end-gap + color-coded elastomer seals/gaskets + thumb-draggable magneto flywheel.
   - **D2:** Visual wear/failure cues (spark plug chop porcelain/strap tint from lambda/CHT/fouling; piston crown carbon & seizure scuff tint).
   - **D3:** Diegetic 3D shop instruments (clip-on degree wheel on crank snout, plug-hole analog compression/leak-down gauge, feeler gauge & solder squish wire).
   - **E1 + E2:** Interactive Mechanic Rebuild Mode (`lib/rebuild/procedure.dart`) + 4 guided diagnostic & rebuild lessons (*Low Compression/Blow-By*, *NBR Crank Seal Lean Idle*, *High-CR Detonation/RON/Base Gasket*, *Forged 2618 Cold Seizure*).
3. **Milestone 4 (Track F — Hybrid 4-Stroke):** Keep sculpted `assets/3d/cutaway.glb` outer casting + procedural moving valvetrain (`joints 7..15`), adjustable valve lash, cam degreeing, spring-rate valve float, and 4T firing-TDC (`360°`) leak-down.
4. **Release Gates:** Run full 10-test native suite under `-O3` and `-fsanitize=address,undefined` on Linux, check S21 Ultra portrait feel on `v2.0.0-alpha.2`, and open/merge the v2 PR when ready.
