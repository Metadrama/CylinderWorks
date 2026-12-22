# CylinderWorks — handover notes (2026-12-22)

Repo: `/root/repos/CylinderWorks` (Metadrama/CylinderWorks), branch `master`.
HEAD `00efb81` == `origin/master`, working tree **clean**.
Skill with all procedures: `skill_view(name='cylinderworks')` (+ `references/engine-dynamics.md`).

## What landed this session

| commit | subject |
|---|---|
| `f753c14` | Auto-frame camera on the full assembly bounds; frame after asset load |
| `dd8305c` | Cold start: starter motor cranking, PI governor, rotational inertia + friction |
| `00efb81` | Fix C ABI get_controls call after FillControls signature change |

## Engine model now (the thing just built)

`EngineCore` integrates a 1-DOF shaft ODE: `I·dω/dt = T_drive − (T_coulomb + b·ω)`
- `I 0.0232 kg·m²`, `T_coulomb 2.2 N·m`, `b 0.002`, `maxTorque_ 12 N·m`, `dt` clamped 0.05 s.
- `RunState { Stopped, Cranking, Running }`. Starts Stopped, ω=0.
- Cranking: starter = torque–speed line `6.0·(1 − ω/40)` (rad/s), fires at `crankTime_ >= 0.8 s`.
- Running: **PI governor** (Kp 2.0, Ki 4.0) on `(target − ω)` → holds exactly, no droop.
- Setpoint 0 → fuel cut → coast-down under friction → Stopped.
- `rpm_` is the **setpoint**; `omega_` / `ActualRpm()` is the shaft.
- `actualRpm` + `state` (0/1/2) ride the controls payload on both platforms; Dart label
  shows `'${actualRpm} rpm ${stateName}'`.

Measured in the native harness (`/tmp/core_test2.cpp` against real `engine_core.cpp`):
- 0 → 99% of 1200 rpm in **1.08 s** (0.8 s cranking)
- settles **1200.00 rpm** at 10 s; 1200→900 step ~900 after 3 s
- coast 1200 → 0 in **1.3 s**, then Stopped

## Verified on device

**S21 Ultra (SM_G998B), release APK built on win11, `adb 100.110.147.98:40117`:**
- fresh launch → **`0 rpm Stopped`**, model auto-framed, **60 fps**
- slider tap → `565 rpm Running`, then `1167 → 1132 → 1130 rpm Running` (governor holding),
  crank angle sweeping, all 7 GLBs loaded (logcat).

**WSA-Next** (win11, serial `127.0.0.1:58526`): installed, reads `0 rpm Stopped` on launch.

Not caught on camera on device: Cranking (0.8 s window vs ~0.3 s screencap latency) and
coast-down (phone re-locked mid-sequence). Both are deterministic and harness-verified.

## Build / sync / install loop (see skill for detail)

- win11 checkout `C:\Users\Aminnur\CylinderWorks` is **not a git repo** → sync by
  `git archive --format=zip -o /tmp/cw_head.zip HEAD`, scp to `C:/Users/Aminnur/cw_head.zip`,
  `Expand-Archive -Force`.
- Build: `ssh win11 'cmd /c C:\Users\Aminnur\cwbuild.bat' > /tmp/cwbuild.log 2>&1` then grep
  the log for `error` (do not trust a tail-only view).
- Install: `ssh win11 'cmd /c C:\Users\Aminnur\cw_install.bat'` (WSA-Next), or on the S21:
  `adb -s 100.110.147.98:40117 install -r <apk>` (uninstall first if signature changed).
- Linux desktop check: `PATH=/opt/flutter/bin:$PATH flutter build linux --debug`, run on
  `Xvfb :99` (llvmpipe ~6 fps — correctness only, never frame-rate judgement).
- Push: `git -c credential.helper='store --file=/root/.git-credentials' push origin master`
  (never echo the token).

## Open / next

- On-device capture of Cranking + coast-down (fast capture path) if it matters.
- Cam/valve train (`asm_cam_train`) is a static mesh — no valve timing animation yet.
- No cylinder bore.
- Pinch/two-finger pan still unverified on device (adb `input` cannot synthesise multi-touch).

## Handover artefacts

- `/root/apk/PHONE_ADB_STATE.md` — S21 wireless-adb state, pair/connect ports, gotchas.
- `/root/apk/cw-release.apk` — release APK copied from win11 build.
- Screens: `/root/apk/cw_s21_f1.png` (launch), `/root/apk/cw_s21_h_strip.png` (running
  readouts), `/root/apk/cw_s21_evidence.png` (composite).
- `/tmp/core_test.cpp`, `/tmp/core_test2.cpp`, `/tmp/stub_gltf.cpp` — native harness.
- Skills updated: `cylinderworks` (S21 verified block + missing list),
  `android-device-maintenance` (pairing port, single-use code, screen sleep, chat-head,
  signature mismatch).
