#pragma once

#include <algorithm>
#include <cmath>

#include "engine/core/geometry_2t.h"

namespace engine {

// User-configurable two-stroke dimensions (millimetres, degrees, ratio).
// The featured two-stroke is rebuilt from these; the four-stroke keeps its
// reference geometry. Validation happens in Clamped(); the UI sends drafts and
// adopts the clamped values returned in the snapshot.
struct EngineConfig {
    double bore = reed::bore;               // mm
    double stroke = reed::stroke;           // mm
    double rod = reed::rod;                 // mm
    double compression = reed::compression; // full-stroke geometric ratio
    double exhaustTiming = reed::exhaustTiming;   // deg ATDC, port opens
    double transferTiming = reed::transferTiming; // deg ATDC, transfer opens
    double reedLift = reed::reedMaxLift;    // mm at the travel stop
    int cylinders = 1;                      // inline modules sharing one crankshaft
    // Rev ceiling as mean piston speed (m/s). For a two-stroke the limiter is
    // derived as MPS * 30 / stroke_m; the four-stroke keeps its fixed ceiling.
    double maxMeanPistonSpeed = 21.0;
    // Tuned exhaust length from the port face to the baffle-cone midpoint (mm).
    // Zero asks the solver to size the pipe from displacement, port timing and
    // the MPS rev ceiling; a positive value overrides that target.
    double pipeLength = 0.0;

    // Bounds span small production singles, 150-class two-strokes such as
    // 59.0 x 54.0 mm, and 250 cc+ / big-bore singles. They are solver and
    // rendering limits, not a validated tuning map.
    static constexpr double kBoreMin = 40.0, kBoreMax = 90.0;
    static constexpr double kStrokeMin = 40.0, kStrokeMax = 90.0;
    static constexpr double kRodMin = 80.0, kRodMax = 160.0;
    static constexpr double kCompressionMin = 6.0, kCompressionMax = 16.0;
    static constexpr double kExhaustMin = 80.0, kExhaustMax = 112.0;
    static constexpr double kTransferMin = 95.0, kTransferMax = 140.0;
    static constexpr double kReedMin = 2.5, kReedMax = 7.0;
    static constexpr double kMpsMin = 14.0, kMpsMax = 26.0;
    static constexpr double kPipeLengthMin = 300.0, kPipeLengthMax = 1800.0;
    // Minimum crown-to-pin-boss depth in mm. The crown rises above its stock
    // 160 mm height when a long rod or stroke needs the clearance.
    static constexpr double kMinPinDepth = 18.0;
    static constexpr double kMinPortGap = 12.0;
    static constexpr int kCylindersMin = 1, kCylindersMax = 5;

    EngineConfig Clamped() const {
        const auto limit = [](double v, double lo, double hi) {
            return std::isfinite(v) ? std::clamp(v, lo, hi) : lo;
        };
        EngineConfig c;
        c.bore = limit(bore, kBoreMin, kBoreMax);
        c.stroke = limit(stroke, kStrokeMin, kStrokeMax);
        c.rod = limit(rod, kRodMin, kRodMax);
        c.compression = limit(compression, kCompressionMin, kCompressionMax);
        c.exhaustTiming = limit(exhaustTiming, kExhaustMin, kExhaustMax);
        c.transferTiming = limit(transferTiming, kTransferMin, kTransferMax);
        if (c.transferTiming < c.exhaustTiming + kMinPortGap) {
            c.transferTiming = std::min(kTransferMax, c.exhaustTiming + kMinPortGap);
            if (c.transferTiming < c.exhaustTiming + kMinPortGap)
                c.exhaustTiming = c.transferTiming - kMinPortGap;
        }
        c.reedLift = limit(reedLift, kReedMin, kReedMax);
        c.cylinders = std::clamp(cylinders, kCylindersMin, kCylindersMax);
        c.maxMeanPistonSpeed = limit(maxMeanPistonSpeed, kMpsMin, kMpsMax);
        c.pipeLength = std::isfinite(pipeLength)
            ? (pipeLength <= 0.0 ? 0.0 : std::clamp(pipeLength, kPipeLengthMin, kPipeLengthMax))
            : 0.0;
        return c;
    }

    bool operator==(const EngineConfig& o) const {
        return bore == o.bore && stroke == o.stroke && rod == o.rod &&
               compression == o.compression && exhaustTiming == o.exhaustTiming &&
               transferTiming == o.transferTiming && reedLift == o.reedLift &&
               cylinders == o.cylinders && maxMeanPistonSpeed == o.maxMeanPistonSpeed &&
               pipeLength == o.pipeLength;
    }
    bool operator!=(const EngineConfig& o) const { return !(*this == o); }

    bool StockDimensions() const {
        return bore == reed::bore && stroke == reed::stroke && rod == reed::rod &&
               compression == reed::compression && exhaustTiming == reed::exhaustTiming &&
               transferTiming == reed::transferTiming && reedLift == reed::reedMaxLift;
    }
    bool IsStock() const { return StockDimensions() && cylinders == 1; }
};

// Everything the solver, renderer and acoustics need for a configured 2T.
// Derived with the same relations as scripts/study/reed.py so the stock
// defaults reproduce geometry_2t.h exactly.
struct Geometry2T {
    // Design values (mm, cc, degrees).
    double bore = reed::bore, stroke = reed::stroke, rod = reed::rod;
    double radius = reed::radius;
    double areaMm2 = reed::bore * reed::bore * 3.14159265358979323846 / 4.0;
    double displacementCc = reed::displacementCc;
    double compression = reed::compression;
    double clearanceCc = reed::clearanceCc;
    double trappedCompression = reed::trappedCompression;
    double crownY = reed::crownY, pinY = reed::pinY;
    double pistonHeight = reed::pistonHeight;
    double chamberRoofY = reed::chamberRoofY;
    double exhaustTiming = reed::exhaustTiming, transferTiming = reed::transferTiming;
    double exhaustRoof = reed::exhaustRoof, transferRoof = reed::transferRoof;
    double exhaustRoofY = reed::exhaustRoofY, transferRoofY = reed::transferRoofY;
    double portBottomY = reed::portBottomY;
    double exhaustWidth = reed::exhaustWidth, transferWidth = reed::transferWidth;
    double caseMinCc = reed::caseMinCc;
    double reedLift = reed::reedMaxLift;
    double chamberHeightMm = reed::chamberRoofY - reed::crownY;
    // Occluded envelope dimensions, derived from the configuration. They
    // preserve the reference casting for stock-sized builds and drive the full
    // procedural shell for oversize bore/stroke/crown builds.
    double crankWebRadius = 40.0;
    double crankcaseRadius = 56.0;
    double linerOuterRadius = 31.0;
    double barrelOuterRadius = 35.5;
    double inlinePitchMm = 102.0;
    double reedWidth = reed::reedWidth;
    double reedLength = reed::reedLength;
    double reedHeight = reed::reedHeight;
    double reedHingeX = reed::reedHingeX;
    double reedHingeZ = reed::reedHingeZ;
    bool fullShell = false;
    // Rev ceiling and exhaust pipe dimensions derived from the configuration.
    double maxMeanPistonSpeed = 21.0;
    double cutRpm = 21.0 * 30.0 / (reed::stroke * 0.001);
    double pipeLengthMm = 0.0, pipeTotalMm = 0.0;
    double pipeHeaderMm = 0.0, pipeDiffuserMm = 0.0, pipeBellyMm = 0.0;
    double pipeBaffleMm = 0.0, pipeStingerMm = 0.0;
    double pipeHeaderDiameterMm = 0.0, pipeBellyDiameterMm = 0.0;
    double pipeStingerDiameterMm = 0.0, pipePeakRpm = 0.0;
    // Solver units.
    double boreM = reed::bore * 0.001, radiusM = reed::radius * 0.001;
    double rodM = reed::rod * 0.001;
    double areaM2 = 3.14159265358979323846 * (reed::bore * 0.001) * (reed::bore * 0.001) / 4.0;
    double clearanceM3 = reed::clearanceCc * 1e-6;
    double caseMinM3 = reed::caseMinCc * 1e-6;
    bool stock = true;

    double Swept(double theta) const {
        const double lateral = radiusM * std::sin(theta);
        return radiusM * (1 - std::cos(theta)) + rodM -
               std::sqrt(std::max(0.0, rodM * rodM - lateral * lateral));
    }
    double Volume(double theta) const { return clearanceM3 + areaM2 * Swept(theta); }
    double CaseVolume(double theta) const {
        return caseMinM3 + areaM2 * (2 * radiusM - Swept(theta));
    }
    void PortAreas(double theta, double* transferMm2, double* exhaustMm2) const {
        const double crown = crownY - Swept(theta) * 1000.0;
        const auto height = [&](double roof) {
            return std::clamp(roof - std::max(crown, portBottomY), 0.0,
                              roof - portBottomY);
        };
        const double exhaust = exhaustWidth * height(exhaustRoofY);
        const double transfer = 2 * transferWidth * height(transferRoofY);
        if (transferMm2) *transferMm2 = transfer;
        if (exhaustMm2) *exhaustMm2 = exhaust;
    }
    // Acoustic scaling relative to the stock pipe: tuned length follows
    // displacement and exhaust duration, area follows the remaining volume.
    double AcousticLengthScale() const {
        constexpr double stockDisp = 124.81704692344927;
        const double duration = (360.0 - 2.0 * exhaustTiming) / 170.0;
        return std::cbrt(displacementCc / stockDisp) * duration;
    }
    double AcousticDiameterScale() const {
        constexpr double stockDisp = 124.81704692344927;
        const double duration = (360.0 - 2.0 * exhaustTiming) / 170.0;
        return std::sqrt((displacementCc / stockDisp) / duration);
    }
    // Crankcase/reed tract scale from the design case volume at TDC.
    double AcousticCaseScale() const {
        constexpr double stockCase = reed::caseMinCc + 124.81704692344927;
        return std::cbrt((caseMinCc + displacementCc) / stockCase);
    }
    bool IsStock() const { return stock; }
};

// Effective wave speed used to size the tuned length: the measured hot-exhaust
// round trip is about 500 m/s, not cold-air 600 m/s. The tuned length runs from
// the port face to the midpoint of the baffle cone.
inline constexpr double kExhaustWaveSpeed = 500.0;
inline constexpr double kPipeHeaderFrac = 0.12, kPipeDiffuserFrac = 0.32;
inline constexpr double kPipeBellyFrac = 0.18, kPipeBaffleFrac = 0.22;
inline constexpr double kPipeStingerFrac = 0.16;
inline constexpr double kPipeTunedFrac = kPipeHeaderFrac + kPipeDiffuserFrac +
    kPipeBellyFrac + 0.5 * kPipeBaffleFrac;

inline Geometry2T MakeGeometry2T(const EngineConfig& config,
                                 double baseDeltaMm = 0.0,
                                 double headDeltaMm = 0.0) {
    const auto cfg = config.Clamped();
    Geometry2T g;
    constexpr double pi = 3.14159265358979323846;
    const bool hasGasketShift = std::abs(baseDeltaMm) > 1e-6 || std::abs(headDeltaMm) > 1e-6;
    // Exact stock values first, so unchanged dimensions stay bit-identical.
    if (!cfg.StockDimensions() || hasGasketShift) {
        g.bore = cfg.bore;
        g.stroke = cfg.stroke;
        g.rod = cfg.rod;
        g.radius = cfg.stroke * 0.5;
        g.areaMm2 = pi * cfg.bore * cfg.bore / 4.0;
        g.displacementCc = g.areaMm2 * cfg.stroke / 1000.0;
        g.compression = cfg.compression;
        g.clearanceCc = g.displacementCc / (cfg.compression - 1.0);
        g.pinY = g.radius + cfg.rod;
        g.crownY = std::max(reed::crownY, g.pinY + EngineConfig::kMinPinDepth);
        // Keep the stock skirt-bottom height at BDC (43.5 mm) while allowing the
        // crown to rise for longer rods/strokes.
        g.pistonHeight = g.crownY - 43.5 - cfg.stroke;
        g.chamberRoofY = g.crownY + g.clearanceCc * 1000.0 / g.areaMm2;
        g.exhaustTiming = cfg.exhaustTiming;
        g.transferTiming = cfg.transferTiming;
        g.exhaustRoof = g.radius * (1 - std::cos(cfg.exhaustTiming * pi / 180.0)) +
                        g.rod - std::sqrt(std::max(0.0, g.rod * g.rod -
                            std::pow(g.radius * std::sin(cfg.exhaustTiming * pi / 180.0), 2)));
        g.transferRoof = g.radius * (1 - std::cos(cfg.transferTiming * pi / 180.0)) +
                         g.rod - std::sqrt(std::max(0.0, g.rod * g.rod -
                             std::pow(g.radius * std::sin(cfg.transferTiming * pi / 180.0), 2)));
        g.exhaustRoofY = g.crownY - g.exhaustRoof;
        g.transferRoofY = g.crownY - g.transferRoof;
        g.portBottomY = g.crownY - cfg.stroke - 4.0;
        g.exhaustWidth = reed::exhaustWidth * (cfg.bore / reed::bore);
        g.transferWidth = reed::transferWidth * (cfg.bore / reed::bore);
        // Keep the modeled primary-compression ratio constant by scaling the
        // crankcase clearance with displaced volume.
        constexpr double stockDisp = 124.81704692344927;
        g.caseMinCc = reed::caseMinCc * g.displacementCc / stockDisp;
        g.reedLift = cfg.reedLift;
        if (hasGasketShift) {
            // Base gasket raises/lowers the entire cylinder barrel: shifts port
            // roofs, squish/chamber roof, clearance volume and crankcase volume.
            // Head gasket shifts only the chamber roof & clearance volume.
            g.exhaustRoofY = std::clamp(g.exhaustRoofY + baseDeltaMm, g.portBottomY + 2.0, g.crownY - 1.5);
            g.transferRoofY = std::clamp(g.transferRoofY + baseDeltaMm, g.portBottomY + 1.0, g.exhaustRoofY - 1.0);
            g.portBottomY += baseDeltaMm;
            g.exhaustRoof = g.crownY - g.exhaustRoofY;
            g.transferRoof = g.crownY - g.transferRoofY;
            const auto invertSweptDeg = [&](double targetMm) {
                double lo = 0.0, hi = pi;
                for (int k = 0; k < 16; ++k) {
                    const double mid = 0.5 * (lo + hi);
                    const double lat = g.radius * std::sin(mid);
                    const double s = g.radius * (1.0 - std::cos(mid)) + g.rod -
                        std::sqrt(std::max(0.0, g.rod * g.rod - lat * lat));
                    if (s < targetMm) lo = mid; else hi = mid;
                }
                return 0.5 * (lo + hi) * 180.0 / pi;
            };
            g.exhaustTiming = invertSweptDeg(g.exhaustRoof);
            g.transferTiming = invertSweptDeg(g.transferRoof);
            g.chamberRoofY = std::max(g.crownY + 0.25, g.chamberRoofY + baseDeltaMm + headDeltaMm);
            g.clearanceCc = std::max(0.5, (g.chamberRoofY - g.crownY) * g.areaMm2 / 1000.0);
            g.compression = (g.displacementCc + g.clearanceCc) / g.clearanceCc;
            g.caseMinCc = std::max(50.0, g.caseMinCc + baseDeltaMm * g.areaMm2 / 1000.0);
        }
        g.chamberHeightMm = g.chamberRoofY - g.crownY;
        // A bore above the reference casting or a raised crown/damper stroke needs
        // a matching procedural outer shell. Smaller customs keep the stock GLB
        // outer castings around the rebuilt moving parts, liner and head.
        g.fullShell = cfg.bore > 58.0 + 1e-9 || cfg.stroke > 64.0 + 1e-9 ||
                      g.crownY > reed::crownY + 1e-9;
        if (g.fullShell) {
            g.linerOuterRadius = cfg.bore * 0.5 + std::max(2.5, 4.0 * cfg.bore / reed::bore);
            g.barrelOuterRadius = g.linerOuterRadius +
                4.5 * std::clamp(cfg.bore / reed::bore, 1.0, 1.5);
            g.crankWebRadius = std::max(40.0, g.radius + 12.75);
            g.crankcaseRadius = std::max({56.0, g.crankWebRadius + 16.0,
                                          g.barrelOuterRadius + 8.0});
            g.inlinePitchMm = std::max(102.0, cfg.bore + 48.0);
            const double reedScale = g.crankcaseRadius / 56.0;
            g.reedWidth = reed::reedWidth * reedScale;
            g.reedLength = reed::reedLength * reedScale;
            g.reedHeight = reed::reedHeight * reedScale;
            g.reedHingeX = reed::reedHingeX * reedScale;
            g.reedHingeZ = reed::reedHingeZ * reedScale;
        }
        g.boreM = cfg.bore * 0.001;
        g.radiusM = g.radius * 0.001;
        g.rodM = cfg.rod * 0.001;
        g.areaM2 = pi * g.boreM * g.boreM / 4.0;
        g.clearanceM3 = g.clearanceCc * 1e-6;
        g.caseMinM3 = g.caseMinCc * 1e-6;
        // Trapped compression from exhaust closure (360 - exhaustTiming) to TDC.
        const double close = (360.0 - cfg.exhaustTiming) * pi / 180.0;
        g.trappedCompression = g.Volume(close) / g.Volume(0);
        g.stock = false;
    }
    // Mean-piston-speed rev ceiling and the coupled expansion chamber. These
    // apply even when the core dimensions stay at the stock reference.
    g.maxMeanPistonSpeed = cfg.maxMeanPistonSpeed;
    g.cutRpm = cfg.maxMeanPistonSpeed * 30.0 / (g.stroke * 0.001);
    const double duration = 360.0 - 2.0 * g.exhaustTiming;
    const double targetRpm = 0.78 * g.cutRpm;
    const double autoLengthMm = kExhaustWaveSpeed * duration / (12.0 * targetRpm) * 1000.0;
    g.pipeLengthMm = cfg.pipeLength > 0.0 ? cfg.pipeLength : autoLengthMm;
    g.pipePeakRpm = kExhaustWaveSpeed * duration / (12.0 * g.pipeLengthMm * 0.001);
    g.pipeTotalMm = g.pipeLengthMm / kPipeTunedFrac;
    g.pipeHeaderMm = g.pipeTotalMm * kPipeHeaderFrac;
    g.pipeDiffuserMm = g.pipeTotalMm * kPipeDiffuserFrac;
    g.pipeBellyMm = g.pipeTotalMm * kPipeBellyFrac;
    g.pipeBaffleMm = g.pipeTotalMm * kPipeBaffleFrac;
    g.pipeStingerMm = g.pipeTotalMm * kPipeStingerFrac;
    const double diameterScale = g.AcousticDiameterScale();
    g.pipeHeaderDiameterMm = 35.0 * diameterScale;
    g.pipeBellyDiameterMm = 105.0 * diameterScale;
    g.pipeStingerDiameterMm = 21.0 * diameterScale;
    return g;
}

inline const Geometry2T& StockGeometry2T() {
    static const Geometry2T stock = MakeGeometry2T(EngineConfig{});
    return stock;
}

} // namespace engine
