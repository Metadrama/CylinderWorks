# CylinderWorks · Chronology & mental map

The decision timeline behind the product, in order. Companion to `PRODUCT_OUTLOOK.md`
(the curated spec) and `../HANDOVER.md` (delivery state). The raw conversation is also
preserved in agent-memory. Dates are 2027-01-02 unless noted.

## 1 · Turning point — "it still looks like a toy"

User: the app has grown but still feels like a toy — UI, flow, menu hierarchy, look and
feel, UX, graphics, camera control, parts zooming in/out, lack of highlights or clear
vision. "We're talking about a lot more."

Assessment: the engineering underneath has outgrown its presentation. This is bigger
than a UI refresh.

**Positioning:** a physically grounded, interactive engine workshop where users build,
operate, inspect, diagnose, modify and understand internal-combustion engines. Not a
simulator-only, not a 3D viewer, not a scripted mechanic game. Identity between a
professional engineering application and an immersive mechanical sandbox — accessible
to a novice, deep enough for a professional builder.

Reference influences: Fusion 360 (hierarchy/selection/precision/spatial nav), Shapr3D
(touch + contextual tools), Engine Simulator (behaviour/acoustics/config), Car Mechanic
Simulator (physical interaction/disassembly), Apple product visualisations (materials/
lighting/camera/storytelling), professional diagnostic equipment (instrumentation/
feedback), FL Studio/Ableton (timing/event visualisation/real-time manipulation).

**Subjective maturity vs the vision** (not measured completion): core sim architecture
75%, two-stroke mechanics 65%, combustion/thermo 50%, configurability 55%, diagnostics
55%, audio 40%, physical assembly 30%, 3D modelling 35%, graphics/materials 20%,
camera/spatial nav 35%, UI design 30%, UX/menu hierarchy 25%, product identity 20%,
real-world validation 10%, production readiness 20%. Overall ~35–40% of the vision.

**Why it feels like a toy:** aluminium reads as grey plastic; casting lacks surface
character; orange cutaway dominates; piston over-smooth; fasteners unconvincing; edges
sharp/polygonal; no contact shadows; engine not heavy/metallic; exhaust looks attached.
Geometry says *what* a part is, not *what it's made of / how made / how used*.

**Material direction:** PBR shading, environment lighting/reflections, better AO,
contact shadows, real roughness, machined bevels/edge highlights, anti-aliasing, LOD for
close inspection, wear/failure-dependent appearance, believable cut surfaces. Target a
premium industrial product visualiser, not a colourful educational diagram. Graphics
budget anchored to the S21 Ultra, not desktop assumptions.

**Intelligent camera (not just auto-framing):** every selectable part knows its
assembly, cylinder, obstructors, inspection direction, important features, relevant
measurements, interacting parts, removal/install path. Selection language: available =
normal; selected = fine amber silhouette + anchored name; related = subtle secondary
edge; obstructing = temporary ghost/local section; measurement = dimension lines +
endpoints + units; incompatible fit = red interference; proposed mod = distinct preview;
confirmed = brief confirmation then natural material; damaged = physical evidence. No
glowing rainbow. Camera: orbit around selected part; pinch toward fingers; tap selects,
double-tap focuses; Back returns to prior framing; tap empty deselects; gestures override
automation; preserve orientation; never move camera on a numeric edit; orientation
indicator; locator inset at extreme zoom; avoid flying through solid geometry; expose
hidden parts intelligently. The user must never wonder "where am I inside this engine?"

**Information architecture:** stop organising around programmed systems; organise around
user intent. Three permanent destinations **Run / Build / Test**. Inspect everywhere;
Repair = a job on a part/finding (not a fourth workspace); Learn embedded; Practice
separate from the saved engine. My engines / View / Settings secondary. The engine is the
interface — touch the piston, not a piston submenu. Inspector: collapsed / half / expanded;
3D reclaims unused space; side panel on landscape/tablet.

**Physical modelling evolution:** from configurable parameters to a mechanical assembly
system. Each part has identity, nominal/actual/installed/operating dimensions, condition,
history. Relationships matter more than part count (bore taper/ovality, piston skirt
gauge point, ring end/side clearance, alloy expansion). Wrong fit changes cold/hot
behaviour; replacing one part doesn't restore unrelated parts. Discover consequences,
don't pick a failure from a dropdown.

**Design system:** industrial charcoal/graphite, warm off-white type, restrained amber
for active/selection, teal for success, red for faults/interference, monochrome
engineering icons, no decorative gradients/cards. Tabular numbers, consistent precision,
units separated, measured vs calculated vs configured distinguished. Consistent tap/drag,
predictable nav, undo/redo, before/after, haptics, contextual explanations, accessible
precision editing, clear recovery, no unexplained disabled buttons. Purposeful motion.

**Ownership:** the user should own the engine they built — operating hours, last
modification/test, condition, service records, build versions, notes. Duplicate, modify
one aspect, run controlled comparisons. More compelling than resetting a simulator.

**Roadmap (proposed, freeze new engine families until foundations solid):** M3.5 product
definition; M4 spatial interaction; M5 visual fidelity; M6 experience redesign; M7
mechanical workshop; M8 engineering laboratory; M9 ownership; M10 engine expansion.
Immediate: four high-fidelity design studies (opening, Build, mechanical inspection,
running/diagnostics) then one polished interactive journey. Brutal acceptance: identify
selected part <5 s without the panel; know where it belongs zoomed; return without getting
lost; diagnose low compression unaided; explain the repair; engine convincing with UI hidden.

## 2 · Raised ambition — near-1:1 with usable diagnostics

User: "I want it to be granular almost 1:1 simulator with usable diagnose metrics."

**Six fidelity dimensions:** geometric (dimensions/passages/tolerances/clearances/mating
surfaces), mechanical (mass/inertia/friction/contact/deformation/vibration/interference),
thermodynamic (pressure/temperature/charge/combustion/heat/losses), material (expansion/
hardness/conductivity/finish/lubrication/degradation), assembly (individual parts/sequence/
orientation/torque/preload/compatibility), diagnostic (instruments responding to simulated
condition via recognisable procedures). Not full 3D CFD on a phone — sufficiently detailed
models credible within a documented range. **Accuracy earned per metric.**

**Components as physical entities:** full two-stroke hierarchy (crankcase, crankshaft,
piston assembly, cylinder, head, intake/fuel, exhaust, ignition/electrical, cooling,
lubrication) with nominal/actual/installed/operating dimensions + condition + history.

**Diagnostics as a first-class product — virtual instruments, not internal variables.**
Workshop mode (what a mechanic observes: cranking speed, compression, leak-down, crankcase
hold, idle variation; unknown fault; manual investigation) vs Engineering mode (solver
internals; optional exposed mechanism; causality). Never give the answer and ask to press
repair. Instrument suite: mechanical metrology (caliper, micrometer, dial bore gauge,
feeler, dial indicator, degree wheel, torque wrench, squish, straightedge, volume); engine
health (cranking compression, buildup, leak-down, crankcase pressure/vacuum decay, blow-by,
runout, bearing clearance, friction torque, idle variation, misfire rate, starting time);
combustion analysis (pressure vs crank angle, peak/angle/rise rate, ignition, CA10/50/90,
IMEP, COV, heat release, residuals, trapped AFR, lambda; P-V diagrams; scrub a cycle);
two-stroke-specific (primary/trapped compression, port durations, blowdown, time-area,
delivery/trapping/scavenging/charging efficiency, short-circuit, reed lift/flutter, case
waveform, exhaust return-wave timing/amplitude, EGT); dyno lab (torque/power, indicated,
friction/pumping, BMEP/IMEP, BSFC, thermal efficiency, curves, sweeps, steady-state,
endurance, throttle response, powerband, cylinder contribution, A/B under controlled
conditions). Every result answers what/where/how/conditions/reference/reliability/causes/
next test. Honest about alpha.3 limits (fixed 300 rpm probe, 1.5% leak floor, internal
ring/head split, seal-only crankcase hold, 60 s cap). Reference engines (documented +
measured) vs custom engines (free, flagged outside validated range). First benchmark: five
otherwise-similar engines with hidden conditions (healthy / ring gap / head leak / worn
bore+ring / weak starter) diagnosed blind; replacing rings must not fix a head leak.

## 3 · Data-first pivot — real dyno data as the base

User: the TZM was "just for fun"; look for actual dyno sources as the base and preset,
e.g. Argonne D3 2018 Toyota Camry XLE / Downloadable Dynamometer Database.

**Data-first architecture:** real engine → specs + experimental dyno data → reference
dataset → CylinderWorks model → simulated dyno → compare against real data → calibrate &
validate. Every physics improvement evaluated against real results.

**Critical distinction:** chassis dyno (complete vehicle, wheel power, transmission
included, indirect engine calibration) vs engine dyno (output shaft, crank torque, direct
calibration) vs combustion rig (in-cylinder pressure/phasing). Never treat wheel power as
crank power. Ideally all three for one engine family.

**Camry candidate:** A25A-FKS inline-four 2.5 L, 87.5×103.4 mm, 13.0:1, DOHC 16v, D-4S
port+direct, NA, variable valve timing, Atkinson via LIVC, cooled EGR. Must confirm exact
tested variant; trim alone insufficient. Forces development of multi-cylinder 4T, VVT,
LIVC, dual injection, ECU, electronic throttle, variable ignition, EGR, thermal, pumping,
efficiency, transmission. Existing fixed single-cylinder 4T solver cannot reproduce it yet;
data viewer/benchmark first.

**Three preset categories:** Reference (validated, immutable evidence), Sandbox
(configurable, unvalidated — TZM/250 MX/generic), User-built (from components). Reference
database schema: identification, source (institution/URL/test ID/publication/rights/
checksum), environment, instrumentation (sensor/location/rate/units/uncertainty), results
(time series/steady/transient/maps), simulation (config/calibration/validation/limits).
Channel-level classification: Measured / ECU-reported / Derived / Interpolated / Simulated
/ Assumed. Three sim modes: Reference replay (exact, no predictive claim), Calibrated
simulation, Experimental simulation (flags extrapolation). Validation targets (goals, not
claims): RPM ±1%, torque/power ±5%, fuel ±5–10%, BTE ±2 pp, cranking compression ±10%,
peak pressure ±10%, CA50 ±3°CA, EGT ±30°C, idle ±50 rpm; reserve independent runs.

## 4 · Reference Engine Programme begins

EPA SAE 2019-01-0249 (Kargul et al.) identified: 2018 Camry A25A-FKS engine benchmark,
39.8% peak BTE near 2,500 rpm / 7 bar BMEP, effective compression ~7–11:1, expansion
~12.5–13:1, cooled EGR >24% near 1,750 rpm/150 N·m, dual injection strategy, VVT. Maps on
PDF pp. 26–38 (plotted, not machine-readable). First milestone: Reference Lab (import/
preserve/replay/inspect/derive/compare/duplicate/quantify error). Argonne returned HTTP 403
to research tools; user asked to upload the original package + paper.

## 5 · Dataset audit (uploads received)

`2018_Toyota_Camry_XLE.tar.zst` (233 MB → 898 MB) + `sae-2019-01-0249.pdf`. 62 recordings,
1,271,071 samples, 125,931,419 numeric fields, 105 signals, 10 Hz, 35.31 h, 185 workbook
entries, 62/62 matched. Cold vs hot WLTP (61808015/16): coolant 23/83°C at +2 s; modal
6.312/6.107 L/100 km; bag 6.282/5.964; cold +3.36% modal per distance (+12.23% first phase).
Import reconciles within 0.01%. Ten WOT events (61808023/44): median peak tractive 110.94 /
115.56 kW (vehicle-level, not crank). **Different vehicles:** Argonne XLE (VIN …057338,
3,625 lb, chassis) vs EPA LE (VIN …007695, 3,500 lb, engine dyno) — keep separate. Data
quality: six layouts, 57/105 common signals, 13 frozen-timestamp tails (3,895 repeats),
invalid summary temps (−526.10°C, −62.51°C), fractional gear, no confirmed crank-torque
channel. Prepared `CylinderWorks-Camry-Reference.zip` (12 files, 46,869 replay samples).

## 6 · alpha.4 — Reference Lab (delivered)

Offline Camry chassis replay: cold/hot WLTP synced cursor + five paired WOT pulls, 27
selectable channels, sample table, source/conditions notes, data-integrity flags (407
sub-5 V battery samples flagged; ECM pre-roll zeros masked; fractional gear marked;
scheduled vs measured; modal vs direct; recorded vs simulated). Private gzip pack staged
only for local builds; public builds show honest no-data state. 107 Flutter tests, 6 packer
tests, 46,869 rows / 8 phases / 10 windows validated. Solvers unchanged. versionCode 2018.

## 7 · alpha.5 — visual clarity (delivered)

Addresses the toy feedback: selection edge highlight (uSelected/uGroup, pushed via
setSelection, auto on pick); on-metal ring-gap dimension (RingGapEndpoints → dimEndpoints,
dimValid only stage≥3 + ring selected + on-screen; Flutter DimensionOverlay in repair
macro); calmer cut faces (GLB section/cut2t/*_section + clip backfaces → warm-gray; refined
metal/roughness; machined-edge catch); workbench camera tools auto-hide on idle; group-aware
part card. 117 Flutter tests; native optimized 12/12 + ASan/UBSan 12/12 on final tree.
versionCode 2019. Pushed to GitHub `feature/visual-alpha5`.

## Version timeline

| Version | Focus | State |
|---|---|---|
| v0.1–v0.13 | cold start → 2T config → pipe/scavenging → workbench | shipped earlier |
| alpha.3 | spatial workbench, auto-framing, top-end teardown, guided ring repair | pushed `feature/workbench-alpha3` |
| alpha.4 | Reference Lab (Camry replay) | pushed `feature/visual-alpha5` |
| alpha.5 | selection highlight, on-metal gap dimension, calmer cut faces | pushed `feature/visual-alpha5` |

## Still ahead (proposed, not shipped)

Full Run/Build/Test UX + intelligent camera/occlusion revamp; virtual metrology instruments
and workshop-vs-engineering diagnostic modes; component lifecycle / ownership / service
history; reference-driven four-stroke physics (EPA A25A-FKS); real-world validation. S21
Ultra device pass pending. Recordings private pending redistribution clearance.
