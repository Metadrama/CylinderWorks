#pragma once

#include <cstdint>
#include <vector>

#include "engine/core/engine_config.h"
#include "engine/core/engine_spec.h"

namespace engine {

// Runtime-parametric two-stroke geometry (v0.8.0). Built in millimetres with
// the same joint-local conventions as scripts/study/reed.py, then stored in
// metres as the GLB loader expects. Stationary castings stay the reference
// casting for stock-sized builds; the crank, rod, piston, sleeve/liner and head
// casting are rebuilt from the configured dimensions. Oversize bore/stroke or
// raised-crown builds additionally rebuild the barrel, fins, crankcase, ducts
// and reed petal so the outer shell encloses the configured mechanism.
struct ProceduralVertex {
    float position[3];
    float normal[3];
    float ao;
};

// Pick IDs within a two-stroke module. Other solids retain their binding's
// normal control ID (e.g. 3 for the case, 5 for ducts on the barrel).
enum TopPart2T {
    Head2 = 10, Plug2, Fasteners2, HeadGasket2, Barrel2, Liner2,
    PistonBody2, WristPin2, TopRing2, SecondRing2, BaseGasket2
};

struct ProceduralBatch {
    int part = -1;
    int joint = 0;                    // Joint2T index
    unsigned modes = 1u | 2u;         // 1 section, 2 closed assembly
    const char* material = "steel";   // assembly.py palette key
    bool pipe = false;                // exhaust expansion chamber, drawn for stock too
    bool stand = false;               // workshop bench stand bolted to crankcase lugs
    std::vector<ProceduralVertex> vertices;
    std::vector<uint32_t> indices;
};

inline constexpr unsigned kProceduralSection = 1u;
inline constexpr unsigned kProceduralClosed = 2u;

// Returns the procedural batches for a configured two-stroke. Stock geometry
// is handled by the bundled GLB; callers only use this for custom builds.
std::vector<ProceduralBatch> BuildParametric2T(const Geometry2T& geometry);

// Build replaces the combined piston, housing and ducts with separable
// parts. All positions are at TDC; disassembly is a pose, not a mesh rebuild.
std::vector<ProceduralBatch> BuildWorkbench2T(const Geometry2T& g, const EngineAssemblySpec& spec);

// Common cold dimensions in mm for mesh generation, placement and inspection.
struct TopEndLayout2T {
    TopEndLayout2T(const Geometry2T& g, const EngineAssemblySpec& spec);
    double deck, headBase, base, stud, pinHalf;
    double pistonRadius, ringHeight, gap;
    static constexpr double ringDepth = 1.8;
    static double RingOffset(int part) { return part == SecondRing2 ? 7.5 : 3.5; }
    static double GapAngle(int part) { return reed::pi * (part == SecondRing2 ? 1.75 : 1.25); }
};

// Runtime inline chassis for 2..5 cylinders sharing one shaft: base rails,
// boundary crossmembers and intermediate main-bearing pedestals. Empty for a
// single module. Returned vertices follow the same metre/shader conventions.
std::vector<ProceduralBatch> BuildInline2T(int cylinders, const Geometry2T& geometry);

// Exhaust expansion chamber built from the same header / diffuser / belly /
// baffle / stinger dimensions as the 1D pipe solver and audio chamber. One
// module is exported; inline draws it once per cylinder. Built for stock,
// custom and inline two-strokes so the visible pipe always matches the solver.
std::vector<ProceduralBatch> BuildExpansionChamber2T(const Geometry2T& geometry);

// Grounded workshop bench stand bolted to the crankcase mounting lugs
// (x = +-InlineRailX, y = InlineRailY) down to floorYMm = -(crankcaseRadius + 46).
std::vector<ProceduralBatch> BuildBenchStand2T(int cylinders, const Geometry2T& geometry);

inline double BenchFloorYMm2T(const Geometry2T& g) {
    return -(g.crankcaseRadius + 46.0);
}

} // namespace engine
