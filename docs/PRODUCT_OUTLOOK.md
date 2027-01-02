# CylinderWorks · Product outlook

> Committed copy of the product mental map (originally `workspace/CylinderWorks-Product-Outlook.md`).
> See `CHRONOLOGY.md` for the decision timeline and `../HANDOVER.md` for delivery state.

**Design proposal · 2 January 2027 · Baseline: v2.0.0-alpha.3**  
Reference: `CylinderWorks-2.0.0-alpha.3-preview.png` in workspace Files. These are Linux captures, not an S21 Ultra assessment. The changes below are recommendations, not shipped features.

## Product promise

**Target: a granular, near-1:1 mechanical simulator with usable diagnostic instruments.** A builder should be able to fit parts, run the engine, diagnose an unknown problem from evidence, verify the cause by inspection, repair it and repeat the test. Start with one well-documented public dyno dataset and its exact tested configuration, regardless of engine cycle. Keep unrestricted custom builds available but distinguish them from a validated reference.

Near-1:1 means correspondence in parts, fit, behaviour and test procedure. Numerical accuracy is a separate claim to earn for each output, engine and operating range. A beginner can turn guidance on; an experienced builder should be able to diagnose without being given the answer.

## What counts as fidelity

- **Parts and interfaces:** Give each fitted item a cylinder, identity, dimensions, material, orientation, condition and service history where these affect behaviour. Model the joint between parts: e.g. ring end gap in a particular bore at a specified depth and temperature. Two independently selectable rings should eventually have independent fits and condition. Never present a shared setting as individual control.
- **Causality:** A wrong fit must affect the relevant physical process. Worn or incorrectly fitted rings affect leakage and trapped pressure. A head joint can cause a similar symptom by a different route. Both faults can coexist. Replacing the rings must not fix a leaking head. Reject impossible assemblies explicitly; permit plausible poor fits and model their consequences.
- **Instruments:** Workshop mode exposes what the selected tool can observe. Model the tool and procedure, including limits and response. Engineering mode can overlay internal variables such as calculated leak paths, gas temperature or actual spark events. Label those as solver data, never as independent sensor readings.
- **Visual evidence:** The highlighted part, dimension endpoints, adjustment, solver input and test record must refer to the same item. A 3D close-up should show where to measure. A service action should name what will be replaced and what will remain worn.

## First diagnostic instruments

| Question | Workshop evidence | How to distinguish causes |
|---|---|---|
| Is the cylinder building pressure? | Cranking speed, pressure buildup by cycle, final gauge pressure in bar(g) or psi(g), test temperature and inlet position | Compare to the same build under matching conditions. Separate a slow starter from a sealing problem with a controlled-speed repeat. |
| Where is compression being lost? | Leak-down at a specified crank angle, regulated supply and cylinder pressure, tester restriction and percent loss | Check for escaping air at the head joint and into the crankcase. Confirm by inspection. Do not infer a particular ring from the total alone. |
| Is the two-stroke crankcase sealed? | Separate pressure and vacuum decay tests, start/end pressure, elapsed time, temperature, isolated openings | Check crank seals, base gasket and intake joint separately. Report a hold longer than the observation window as a lower bound. |
| Does the top end physically fit? | Bore at multiple depths and axes, piston diameter at its gauge point, piston-to-wall clearance, each ring's squared end gap and groove side clearance in mm | Locate the surfaces in 3D. Compare cold measurements to documented reference limits when available; keep predicted hot fit separate. |
| Did the repair restore operation? | Repeat the same test and compare starting behaviour, idle stability and loaded torque at matched conditions | Keep unresolved symptoms visible. Distinguish acceleration pulls from steady-state readings. |

**Result record:** engine and build revision, cylinder, tool, procedure, operating conditions, units and pressure reference, raw readings, result validity, comparison source, supported interpretation and next discriminating test. Save repeat runs and allow export. If there is no applicable reference, report the change, not an invented pass/fail threshold.

**Alpha.3 limitations to address first:** `native/engine/core/cold_start.cpp:777–873` uses a cold fixed-speed probe (300 rpm, open inlet, fuel and spark off), not a starter-driven compression gauge. It derives leak-down from modelled areas with a 1.5% floor; the ring/head split is internal attribution. Crankcase hold is derived from seal wear alone and capped at 60 s. The existing 7.41 → 14.18 bar(g) example proves a simulation response, not accuracy on a physical engine.

**Reference and calibration:** Name the engine, year, modifications, instrument and procedure. Record repeated healthy runs and independently confirmed fault cases. Fit on one set, reserve separate runs for validation, and publish per-metric errors, repeatability, uncertainty and range. No service-limit claims outside documented conditions. Keep detailed offline analysis separate from real-time work if the phone cannot sustain it.

Use one engine as the user's point of reference. The camera, tools and readouts should all be talking about the same physical thing. A successful session ends with a finding the user can explain, not just a running engine or a higher number.

## Where alpha.3 stands

| Area | What to keep | What still gets in the way |
|---|---|---|
| Simulation | Running engines, fitted parts, persistent wear, tuning, pipe response and repeatable shop tests | A simulated result can look as authoritative as a real measurement. Distinguish entered dimensions, calculated values, simulated results and measured references. |
| Workshop | Separate installed, draft and practice state; targeted ring service; direct 3D picking | The same object can be approached as a model, a menu entry or a repair step without a consistent visual identity. |
| Navigation | Start/stop, throttle and brake are familiar; deep controls exist | The home dock offers Run, Lab, Build and Repair. The console changes that set. Build also offers Shop tests and Ring repair beside configuration categories. These are different kinds of choices. |
| Camera | Smooth focus, gesture interruption, reframe and return | A well-centred object can still be ambiguous. In Fasteners, the plug dominates the frame. In the ring macro, two dark bands compete and the measured edges are unmarked. |
| Presentation | Technical cutaway and compact dark surfaces | Flat metal, hard edges and broad orange sections obscure material differences. Controls occupy the model even when idle. The inspector can use half the phone for two values. |
| Proof | A 54.50 mm rebore with 54.00 mm rings produces a visible, testable mismatch | Users can finish a sequence by tapping Next without learning which surfaces leak or why the result changed. Tests passing is not evidence that people understand the repair. |

## A simpler mental model

**One bench, three persistent destinations.** Preserve the engine, selected cylinder, part and camera context when switching tasks. Keep the same order and names on phone, landscape and desktop.

- **Run** — Start/stop, throttle and brake. Show the most useful live readings and the reason for a failure. Put idle, starter and advanced controls one level down. A symptom can open a relevant test directly.
- **Build** — Select a physical system, then a part, then its fit or tuning controls. The model and the parts list select the same object. Keep an expert route for dimensions and presets. Give draft changes one review/apply surface, visible only when needed.
- **Test** — Compression, leak-down, crankcase hold and dyno, plus live traces and comparison history. Put simulation-only faults under Experiments. Each result names its conditions, cylinder and build, and links to likely causes without claiming certainty.

**Inspect** works everywhere by tapping a part. **Repair** is a job opened from that part or a test result, not a fourth place to find the same tools. A clearly marked Practice entry starts a safe example. **My engines** in the header owns switching, presets and saved builds. **View** owns section, isolate, hide, exploded view and camera options. **Settings** owns device, graphics, input and accessibility. Collapse the timing roll until requested.

On a phone, use a short selection bar, a half-height editor and a deliberate full-height detail view. On wide screens, use a side inspector. Keep a visible route such as `C1 › Top end › Top ring` and a short state label (`Installed`, `Draft`, `Practice`). Back reverses exactly one level. Leaving a job with changes offers a clear choice; it never silently edits the installed engine.

## What a good selection feels like

1. **Acknowledge before moving.** Tap a head nut. The exact nut gets a crisp amber edge and a short anchored label. If the setting applies to a group, show the other affected nuts with a lighter outline and say “All head nuts.” Do not outline the entire housing or imply individual torque control when only the group is editable.
2. **Keep orientation.** A tap selects; opening the editor or choosing Focus moves closer if necessary. Move from engine to assembly to detail. Keep a nearby landmark in frame and preserve the viewing side when possible. If the view is blocked, offer a temporary cut or ghost only the obstruction. Restore it on return.
3. **Show the evidence on the metal.** For a ring, show the ring seated in the bore before going macro. Mark both cut faces with extension lines and a dimension, e.g. `1.851 mm · cold`. Use an anchored local detail view or locator inset at extreme zoom. Show which ring and cylinder are under inspection. Do not enlarge the physical gap for readability.
4. **Respect manual input.** Orbit around the selected part; pinch around the fingers. Touch interrupts motion. Do not reframe on every edit, sensor update or panel resize. Offer one visible Fit selection action and one Whole engine action. Back returns to the prior view, not a generic preset. Reduced motion snaps to the same useful framing.
5. **Make the change legible.** Preview the old and proposed fit at the same scale from the same viewpoint. Retest under matching conditions and show what changed and what did not. Label the result as simulated. If compression stays poor, direct attention to remaining leakage instead of showing an automatic success message.

## Visual and mechanical standards

- **Opening scene:** deliberately compose the first view. Show an assembled engine with a readable silhouette, grounded stand and intentional pipe framing. Make Cutaway an obvious action. Use a closer sectional composition for inspection; don't shrink the engine to fit every centimetre of exhaust in every shot.
- **Materials:** distinguish cast aluminium, turned steel, honed liner, ceramic, copper and rubber through roughness, edge treatment and restrained lighting. Add bevels and contact shadows where they explain joins. Give section faces their own subtle finish; keep saturated color available for selection and faults.
- **Motion:** a removed head should travel along its fasteners and settle clear of the barrel. Keep orientation and mating surfaces visible. Reverse the same path on reassembly. Separate part motion from camera travel so the eye can follow it.
- **Interface:** reduce permanently floating tool groups, redundant headers and inactive footers. Keep one primary action. Use readable units, aligned numbers, clear touch targets and a consistent hierarchy of part name, condition, editable value and consequence. Color must never be the only cue.
- **Sound and response:** use subtle, distinct feedback for selection, seating, refusal and test completion. Preserve engine sound as evidence. Avoid reward jingles or generic success effects.
- **Performance:** maintain interaction and simulation timing before adding detail. Compare the same shots under sustained load on the S21 Ultra. Reduce background detail before sacrificing the selected edge, labels or measurement legibility.

## Recommended sequence

### 1 · Select a public dynamometer dataset first, then build its preset

Choose the reference by the quality of the test evidence, not by a favourite engine or access to a donor. Keep the TZM as a sandbox preset. The first candidate is Argonne's [D3 database](https://www.anl.gov/taps/downloadable-dynamometer-database), specifically the [2018 Toyota Camry XLE](https://www.anl.gov/taps/d3-2018-toyota-camry-xle). The uploaded package is now audited. See the Camry source audit and replay pack in workspace Files. Keep the first preset read-only and local until redistribution rights are confirmed. Do not infer the powertrain from the trim name.

- **Vehicle reference:** inspect one original run and its signal dictionary. Retain time, units, sampling, test conditions, road load and exact vehicle identity. Reproduce the cycle at the wheels; label measured, controller-reported and calculated channels separately. Never pass off roller force times speed as crankshaft power. Vehicle prediction requires a drivetrain, shift strategy and road load.
- **Engine reference:** seek a matching engine dynamometer benchmark, e.g. US EPA engine benchmarking and ALPHA maps. Require engine code and variant, speed, brake torque, fuel rate and test conditions. Distinguish measured operating points from fitted, interpolated or extrapolated map cells. A matched four-stroke data viewer is useful before a runnable four-stroke replica is ready; do not calibrate the two-stroke solver from it.
- **Two uses, separate records:** preserve an immutable source record with citation, test ID, checksum, channel definitions and usage rights. Link it to an editable preset. Permit replay, duplicate for changes, and compare against a locked reference under matched conditions. If redistribution is unclear, keep source files user-supplied rather than bundling them. Reserve independent runs for validation, never use the same trace to tune and score the solver.
- **Diagnostic evidence:** healthy dyno data anchors performance, not component failure thresholds. Obtain independent compression, leak-down and dimensional measurements before claiming diagnostic accuracy. Prepare an unlabeled healthy control, ring leakage, head-joint leakage and a combined fault. Add a slow-starter case for the starter-driven test. Until supported by matching measurements, label fault cases simulated.

#### First source audit · Camry · 2 January 2027

The XLE archive and [US EPA / Kargul et al., SAE 2019-01-0249](https://doi.org/10.4271/2019-01-0249) concern **different cars**. The EPA LE's A25A-FKS is an engine research reference; the Argonne XLE is the first vehicle replay candidate. Do not combine the two as a calibrated engine.

| Record | Evidence | Recommended use |
|---|---|---|
| Argonne XLE chassis | 62 traces, 1,271,071 rows, six layouts, nominal 10 Hz. The 3,625 lb WLTP pair reproduces workbook distance and modal fuel within 0.01% at run level. | First local replay: cold 61808015 vs hot 61808016. Follow with five acceleration events each in 61808023 and 61808044. Not crankshaft torque. |
| EPA LE engine | Published 39.8% peak brake thermal efficiency near 2,500 rpm and 7 bar BMEP. The 3,500 lb vehicle example is separate from the bench setup. | Plausibility anchors only. Obtain production shaft torque, fuel-rate points and conditions before fitting a predictive solver. |

**First import checks:** preserve original filenames and file digests; identify units, time bases and sign conventions; count missing values, duplicate timestamps, gaps and resets. Keep target cycle speed separate from actual speed. Do not replace missing readings with zeros. For synchronous measurements use `roller kW = force N × speed m/s ÷ 1000` or `shaft kW = torque N·m × rpm × 2π ÷ 60000`, never interchange them. Only calculate brake-specific fuel consumption at stable positive brake power above the instrument noise floor. Compare integrated distance and fuel to reported totals where available. Record deviations before permitting replay.

**Preset decision:** offer a read-only vehicle run first if it passes the replay checks. Link an engine record only after matching engine code, calibration, fuel, vehicle variant and test conditions. If the match fails, keep the records independent. For validation, explicitly identify which channels drive the simulation and which are predictions: a prescribed speed trace cannot count as a successful speed prediction.

### 2 · Build one complete production-quality path

Use the existing low-compression case: Run → Test → identify the likely leak → inspect C1 top ring → fit the matching set in a safe copy → reassemble → retest → choose whether to save. Implement shared selection, reversible camera, responsive inspector and job state here first. Keep the physical solver and existing regression tests as the baseline.

### 3 · Validate, then extend

Test the same interaction rules on three different problems: fasteners as a group, a hidden reed, and a long pipe that needs a wide shot. Then apply them to remaining systems, saved builds and comparisons. Defer additional engine families, new lessons and more simulation depth unless they unblock this path.

## Proposed acceptance checks

- **Five-second recognition:** show the Fasteners and ring screens without their bottom panels. At least four of five first-time testers should point to the selected object and, for the ring, both measured edges.
- **Unaided use:** four of five should find the compression test, inspect the relevant part and return to the engine without coaching. Ask what changed and why. Record the wrong turns, not just completion.
- **Camera control:** no jump on a numeric edit; no continued flight after a deliberate gesture; prior selection, section state and viewing angle restored on Back. Test narrow portrait, landscape, larger text and reduced motion.
- **Trust:** cancel leaves the installed build unchanged. Saving a targeted job changes only the intended part. Every comparison identifies the build, cylinder and test conditions. Practice stays explicitly separate.
- **Device:** run the path on an S21 Ultra with touch and controller, check speaker response, sustained frame pacing and thermal behaviour. Record real measurements before claiming device readiness or real-engine accuracy.

**Next milestone:** prototype a read-only WLTP cold/hot replay from the local pack in Test. Keep recorded and predicted values separate and confirm reuse terms before bundling. Independently, keep the two-stroke repair workflow as the test for diagnostic clarity.
