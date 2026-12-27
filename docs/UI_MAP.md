# CylinderWorks UI Map (`ui/run-lab-build`)

Menu structure organised by user intent rather than native command boundaries.
Based on the live WSA walkthrough of v0.13.0 (`ux_walkthrough_v013.md`).

## Bottom Navigation

`Run | Lab | Build | [View 👁] [Settings ⚙] [Expand]`

| Surface | Holds |
|---|---|
| **Run** | Start / Stop / Pause / Mute, Brake load, Throttle, Idle control (`Idle screw` / `Hold rpm` + `Hold at · N rpm`), `Starting system` (expanded when stopped/cranking, collapsed while running), health/failure banners routing straight to `Lab → Health` or `Lab → Dyno`. |
| **Lab** | Multi-cylinder focus chips (when > 1 cyl) + 5 subtabs: **Cycle** (guided phase step, pause/pose, part isolation, part labels toggle, playback speed), **Gauges** (pressure trace + live readings), **Dyno** (pull + comparison + inline `Stop engine` button when running), **Health** (wear/damage gauges + `Rebuild engine…`), **What-if** (fault injection + `Cold reset`). Keeps `Cutaway` on first open. |
| **Build** | 2T/4T switch, `Geometry` / `Tune` / `Builds (N)` (no `1/3 ›` pager), key `Derived geometry` values + `More derived values` fold (`Oversize casting` / `Stock casting`), `Apply` / `Reset` draft bar (`N changes · Apply stops engine`), one-line `Condition · … — Lab → Health` link. |
| **View sheet** (global eye icon) | 8 view modes (`Outside`, `Cutaway`, `Mechanism`, `Gas flow`, `Combustion`, `Parts`, `Heat`, `Wear`), `Part labels` toggle, and `Advanced: camera, shell, layers` (shell, camera presets, visible parts). Updates live while open. |
| **Settings** (gear icon) | Graphics (`Render quality · High / Balanced / Low`, `Adaptive resolution`), Controls (`Controller & keyboard bindings…`), Labels (`Part labels in Lab` toggle), and `Device & simulation…` modal bottom sheet (thermal headroom, physics ms, render scale, diagnostics overlay). |

## Before (v0.13.0) → After (`ui/run-lab-build`)

| v0.13.0 | New location |
|---|---|
| `Explore` + `Test` | Merged into **Lab** |
| `Explore → Guide` | **Lab → Cycle** |
| `Explore → Trace` + `Readings` | **Lab → Gauges** |
| `Explore` mode chips + `Layers` | Global **View** sheet (eye icon) |
| `Test → Dyno` | **Lab → Dyno** (adds inline `Stop engine`) |
| `Test → Health` + `Build → Rebuild` | **Lab → Health** (single home for wear + rebuild) |
| `Test → Faults` | **Lab → What-if** (`Inject a fault` + `Cold reset`) |
| `Test → Device` | **Settings → Device & simulation…** |
| `Render quality · Growth / Conserve / Autophagy` | `Render quality · High / Balanced / Low` |
| `Lab governor` / `Lab target` | `Hold rpm` / `Hold at` |
| `Motion` / `Flow` view modes | `Mechanism` / `Gas flow` |
| `Explore` first open forced `Outside` | Keeps `Cutaway` |
