#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace engine {

// Sourced 1:1 physical part, elastomer, gasket, and fluid specifications.
// Default values reproduce the v0.13 stock two-stroke baseline bit-for-bit
// when IsStockDefault() is true, while any non-default choice drives real
// physical mechanisms in ColdStart (knock, blow-by, thermal expansion,
// cold/butt seizure, galling, elastomer air leaks, oil AFR displacement).

struct FuelSpec {
    // 0: Pump 95 E0 (stock ref), 1: Pump 91 E0, 2: Pump 98 E5,
    // 3: Race 102 E0, 4: Avgas 100LL, 5: E85 (105 RON, 85% ethanol)
    int preset = 0;
    double ron = 95.0;          // Research Octane Number (87..110)
    double ethanolPct = 0.0;    // 0..85 % by volume

    double StoichAfr() const {
        // Linear mass-weighted approximation from E0 (14.7) to E85 (9.8).
        const double e = std::clamp(ethanolPct, 0.0, 85.0) / 85.0;
        return 14.7 - 4.9 * e;
    }
    double LhvRatio() const {
        // Gasoline ~43 MJ/kg, ethanol ~26.8 MJ/kg -> ~32% lower at E85.
        const double e = std::clamp(ethanolPct, 0.0, 85.0);
        return 1.0 - 0.00375 * e;
    }
    double DensityRatio() const {
        // Gasoline ~0.745 kg/L, ethanol ~0.789 kg/L.
        const double e = std::clamp(ethanolPct, 0.0, 85.0);
        return 1.0 + 0.0007 * e;
    }
    bool IsStock() const {
        return preset == 0 && std::abs(ron - 95.0) < 1e-6 && std::abs(ethanolPct) < 1e-6;
    }
    FuelSpec Clamped() const {
        FuelSpec f = *this;
        f.preset = std::clamp(f.preset, 0, 5);
        f.ron = std::isfinite(f.ron) ? std::clamp(f.ron, 87.0, 110.0) : 95.0;
        f.ethanolPct = std::isfinite(f.ethanolPct) ? std::clamp(f.ethanolPct, 0.0, 85.0) : 0.0;
        return f;
    }
};

struct OilSpec {
    // 0: Semi-Synth (JASO FD, stock ref), 1: Mineral (TC),
    // 2: Full-Synth Ester (Race), 3: Castor / Bean Oil
    int type = 0;
    // Premix ratio (parts fuel : 1 part oil). 0 = straight gas (dry!).
    double ratio = 40.0;

    double OilFraction() const {
        if (ratio <= 0.5) return 0.0;
        return 1.0 / (ratio + 1.0);
    }
    // More oil displaces combustible fuel through the same main/pilot jet.
    // Anchored at 40:1 = 1.0 so stock jetting stays unchanged.
    double FuelDisplacementFactor() const {
        constexpr double kRefFuelFrac = 40.0 / 41.0;
        return (1.0 - OilFraction()) / kRefFuelFrac;
    }
    double WearMultiplier(double headTempK) const {
        if (ratio <= 0.5) return 28.0; // straight gas: rapid boundary wear/seizure
        const double ratioStress = ratio > 40.0
            ? 1.0 + 0.055 * (ratio - 40.0) + 0.0018 * (ratio - 40.0) * (ratio - 40.0)
            : std::max(0.65, 1.0 - 0.012 * (40.0 - ratio));
        const double hot = std::max(0.0, headTempK - 470.0) / 80.0;
        switch (type) {
            case 1: return ratioStress * (1.25 + 0.55 * hot); // Mineral breaks down hot
            case 2: return ratioStress * (0.72 + 0.12 * hot); // Full-synth ester
            case 3: return ratioStress * (0.62 + 0.05 * hot); // Castor film strength
            default: return ratioStress;                      // Semi-synth stock
        }
    }
    double FrictionMultiplier(double headTempK) const {
        if (ratio <= 0.5) return 2.4;
        const double cold = std::max(0.0, 340.0 - headTempK) / 60.0;
        const double leanOil = ratio > 50.0 ? 1.0 + 0.015 * (ratio - 50.0) : 1.0;
        switch (type) {
            case 1: return leanOil * (1.06 + 0.08 * cold);
            case 2: return leanOil * (0.92 + 0.03 * cold);
            case 3: return leanOil * (0.96 + 0.14 * cold); // Castor is thick cold
            default: return leanOil;
        }
    }
    // Extra carbon/ash fouling per second at low CHT (castor/mineral foul more).
    double FoulingRatePerSec(double headTempK) const {
        if (ratio <= 0.5) return 0.0;
        const double richOil = std::max(0.0, (40.0 / std::max(ratio, 12.0)) - 0.7);
        const double coldFactor = std::clamp((435.0 - headTempK) / 110.0, 0.05, 1.5);
        switch (type) {
            case 1: return 0.0022 * richOil * coldFactor;
            case 2: return 0.0004 * richOil * coldFactor;
            case 3: return 0.0038 * richOil * coldFactor; // Castor gums & sticks rings cold
            default: return 0.0;
        }
    }
    bool IsStock() const {
        return type == 0 && std::abs(ratio - 40.0) < 1e-6;
    }
    OilSpec Clamped() const {
        OilSpec o = *this;
        o.type = std::clamp(o.type, 0, 3);
        if (!std::isfinite(o.ratio)) o.ratio = 40.0;
        else if (o.ratio > 0.0 && o.ratio < 16.0) o.ratio = 16.0;
        else if (o.ratio < 0.0) o.ratio = 0.0;
        else if (o.ratio > 100.0) o.ratio = 100.0;
        return o;
    }
};

struct ElastomerSpec {
    // 0: NBR (Nitrile, stock), 1: Viton (FKM), 2: Silicone (VMQ), 3: PTFE
    int crankSealMaterial = 0;

    // Degradation rate (0..1 per simulated second) at given seal temp, RPM & ethanol %.
    double DegradationPerSec(double sealTempK, double rpm, double ethanolPct) const {
        const double tempC = sealTempK - 273.15;
        const double speed = std::max(0.0, rpm) / 6000.0;
        const double eth = std::clamp(ethanolPct, 0.0, 85.0) / 85.0;
        switch (crankSealMaterial) {
            case 1: { // Viton (FKM): resists heat (~200 C) and ethanol
                const double overT = std::max(0.0, tempC - 185.0) / 40.0;
                return (1.2e-7 * speed + 2.0e-5 * overT * overT) * (1.0 + 0.15 * eth);
            }
            case 2: { // Silicone (VMQ): swells & tears rapidly in gasoline/crankcase vapor
                return 8.5e-4 * (0.4 + 0.6 * speed) * (1.0 + 0.5 * eth);
            }
            case 3: { // PTFE: chemical/heat immune, slight mechanical lip wear
                return 0.8e-7 * speed;
            }
            default: { // NBR (Nitrile): degrades with heat > 105 C and ethanol > E10
                const double overT = std::max(0.0, tempC - 105.0) / 35.0;
                const double ethStress = std::max(0.0, ethanolPct - 10.0) / 75.0;
                return 4.0e-7 * speed + 1.8e-4 * ethStress * (0.5 + speed) + 1.2e-4 * overT * overT;
            }
        }
    }
    // Effective crankcase air-leak area (mm^2) from seal wear (0..1).
    static double AirLeakAreaMm2(double sealWear) {
        const double w = std::clamp(sealWear, 0.0, 1.0);
        if (w <= 0.15) return 0.0;
        const double excess = (w - 0.15) / 0.85;
        return 6.5 * excess * excess;
    }
    bool IsStock() const { return crankSealMaterial == 0; }
    ElastomerSpec Clamped() const {
        ElastomerSpec e = *this;
        e.crankSealMaterial = std::clamp(e.crankSealMaterial, 0, 3);
        return e;
    }
};

struct GasketSpec {
    double baseGasketMm = 0.50;        // 0.20..1.20 mm (nominal 0.50 mm)
    double headGasketMm = 0.50;        // 0.00..1.50 mm (nominal 0.50 mm)
    int baseMaterial = 0;              // 0: Composite, 1: Paper, 2: Copper
    int headMaterial = 0;              // 0: Copper, 1: MLS Steel, 2: Viton O-ring
    double headTorqueNm = 24.0;        // 5..35 N·m (nominal 24 N·m)
    double headTorqueSpreadPct = 0.0;  // 0..60 % unevenness across head nuts

    double BaseDeltaMm() const { return baseGasketMm - 0.50; }
    double HeadDeltaMm() const { return headGasketMm - 0.50; }
    // Head gasket leak area (mm^2) from low/uneven torque or accumulated blowout.
    double HeadLeakAreaMm2(double gasketDamage) const {
        const double underTorque = std::max(0.0, (18.0 - headTorqueNm) / 13.0);
        const double uneven = std::max(0.0, (headTorqueSpreadPct - 18.0) / 42.0);
        const double d = std::clamp(gasketDamage, 0.0, 1.0);
        const double total = std::clamp(underTorque * 0.65 + uneven * 0.55 + d, 0.0, 1.5);
        return total > 0.05 ? 9.0 * (total - 0.05) * (total - 0.05) : 0.0;
    }
    bool IsStock() const {
        return std::abs(baseGasketMm - 0.50) < 1e-6 &&
               std::abs(headGasketMm - 0.50) < 1e-6 &&
               baseMaterial == 0 && headMaterial == 0 &&
               std::abs(headTorqueNm - 24.0) < 1e-6 &&
               std::abs(headTorqueSpreadPct) < 1e-6;
    }
    GasketSpec Clamped() const {
        GasketSpec g = *this;
        g.baseGasketMm = std::isfinite(g.baseGasketMm) ? std::clamp(g.baseGasketMm, 0.20, 1.20) : 0.50;
        g.headGasketMm = std::isfinite(g.headGasketMm) ? std::clamp(g.headGasketMm, 0.00, 1.50) : 0.50;
        g.baseMaterial = std::clamp(g.baseMaterial, 0, 2);
        g.headMaterial = std::clamp(g.headMaterial, 0, 2);
        g.headTorqueNm = std::isfinite(g.headTorqueNm) ? std::clamp(g.headTorqueNm, 5.0, 35.0) : 24.0;
        g.headTorqueSpreadPct = std::isfinite(g.headTorqueSpreadPct)
            ? std::clamp(g.headTorqueSpreadPct, 0.0, 60.0) : 0.0;
        return g;
    }
};

struct TopEndSpec {
    int borePlating = 0;           // 0: Cast Iron, 1: Nikasil (Ni-SiC), 2: Hard Chrome
    int pistonAlloy = 0;           // 0: Cast 4032 (high-Si), 1: Forged 2618 (low-Si)
    double coldClearanceMm = 0.055;// 0.020..0.150 mm piston-to-wall at 20 C
    int ringCount = 2;             // 1 (race) or 2 (road/enduro)
    int ringProfile = 0;           // 0: Plain 1.0mm, 1: Thin Race 0.8mm, 2: Keystone 1.2mm, 3: L-Ring
    int ringCoating = 0;           // 0: Ductile Iron, 1: Hard Chrome, 2: Moly, 3: TiN/DLC
    double ringNominalBoreMm = 0.0;// 0 = size on installation, not automatic resizing after rebore
    double coldEndGapMm = 0.28;    // 0.08..2.50 mm user-filed end-gap at nominal bore

    double BoreCte() const {
        // Cast iron liner ~11.5e-6 /K; Nikasil / Chrome plated aluminum barrel ~22.0e-6 /K.
        return borePlating == 0 ? 11.5e-6 : 22.0e-6;
    }
    double PistonCte() const {
        // Cast 4032 eutectic ~19.5e-6 /K; Forged 2618 ~23.5e-6 /K.
        return pistonAlloy == 0 ? 19.5e-6 : 23.5e-6;
    }
    double RingCte() const {
        return 11.5e-6; // ductile iron / steel ring core
    }
    // Effective cold end-gap in the actual cylinder bore: if old rings from a
    // smaller bore are installed in a rebored cylinder, gap opens by pi * dBore!
    double EffectiveColdEndGapMm(double boreMm) const {
        constexpr double pi = 3.14159265358979323846;
        const double mismatch = (ringNominalBoreMm > 10.0)
            ? (boreMm - ringNominalBoreMm) : 0.0;
        return std::max(0.0, coldEndGapMm + pi * mismatch);
    }
    // Chrome-faced ring running on a Hard Chrome bore galls immediately!
    double GallingWearMultiplier() const {
        if (borePlating == 2 && ringCoating == 1) return 18.0;
        if (borePlating == 1 && ringCoating == 1) return 6.0; // Chrome on Nikasil incompatible
        if (borePlating == 1 && ringCoating == 3) return 0.55; // TiN/DLC on Nikasil
        if (borePlating == 1) return 0.72;                     // Nikasil low wear
        return 1.0;
    }
    double RingFrictionMultiplier() const {
        double m = ringCount == 1 ? 0.84 : 1.0;
        if (ringProfile == 1) m *= 0.92;      // Thin 0.8mm race ring
        else if (ringProfile == 2) m *= 1.08; // Heavy 1.2mm keystone
        if (ringCoating == 3) m *= 0.94;      // TiN/DLC low friction
        if (borePlating == 2 && ringCoating == 1) m *= 1.85; // Galling drag
        return m;
    }
    // Additional ring-pack wear rate multiplier (thin single race ring wears faster).
    double RingWearRateMultiplier() const {
        double m = ringCount == 1 ? 1.85 : 1.0;
        if (ringProfile == 1) m *= 1.35;
        else if (ringProfile == 2) m *= 0.78;
        if (ringCoating == 3) m *= 0.65;
        return m * GallingWearMultiplier();
    }
    // Extra blow-by area (mm^2) from oversized/unswapped ring end-gap beyond nominal 0.28 mm.
    double EndGapBlowbyAreaMm2(double liveRingGapMm) const {
        const double excess = std::max(0.0, liveRingGapMm - 0.30);
        if (excess <= 0.0) return 0.0;
        // Single ring leaks more directly than staggered 2-ring labyrinth.
        const double packScale = ringCount == 1 ? 1.45 : 1.0;
        const double radialClearance = 0.65; // effective orifice height factor (mm)
        return packScale * excess * radialClearance;
    }
    bool IsStock() const {
        return borePlating == 0 && pistonAlloy == 0 &&
               std::abs(coldClearanceMm - 0.055) < 1e-6 &&
               ringCount == 2 && ringProfile == 0 && ringCoating == 0 &&
               std::abs(ringNominalBoreMm) < 1e-6 &&
               std::abs(coldEndGapMm - 0.28) < 1e-6;
    }
    TopEndSpec Clamped() const {
        TopEndSpec t = *this;
        t.borePlating = std::clamp(t.borePlating, 0, 2);
        t.pistonAlloy = std::clamp(t.pistonAlloy, 0, 1);
        t.coldClearanceMm = std::isfinite(t.coldClearanceMm)
            ? std::clamp(t.coldClearanceMm, 0.020, 0.150) : 0.055;
        t.ringCount = std::clamp(t.ringCount, 1, 2);
        t.ringProfile = std::clamp(t.ringProfile, 0, 3);
        t.ringCoating = std::clamp(t.ringCoating, 0, 3);
        t.ringNominalBoreMm = std::isfinite(t.ringNominalBoreMm)
            ? (t.ringNominalBoreMm <= 0.0 ? 0.0 : std::clamp(t.ringNominalBoreMm, 40.0, 90.0))
            : 0.0;
        t.coldEndGapMm = std::isfinite(t.coldEndGapMm)
            ? std::clamp(t.coldEndGapMm, 0.08, 2.50) : 0.28;
        return t;
    }
};

// The native bridge transports specs and individual health slots as flat
// numeric objects. Reject non-finite values before conversions to integers.
inline double FlatJsonNumber(const std::string& json, const char* key, double fallback) {
    const std::string needle = std::string("\"") + key + "\"";
    const size_t pos = json.find(needle);
    if (pos == std::string::npos) return fallback;
    const size_t colon = json.find_first_not_of(" \t\r\n", pos + needle.size());
    if (colon == std::string::npos || json[colon] != ':') return fallback;
    const char* start = json.c_str() + colon + 1;
    char* end = nullptr;
    const double value = std::strtod(start, &end);
    if (end == start || !std::isfinite(value)) return fallback;
    end += std::strspn(end, " \t\r\n");
    return *end == ',' || *end == '}' ? value : fallback;
}

struct EngineAssemblySpec {
    FuelSpec fuel{};
    OilSpec oil{};
    ElastomerSpec seals{};
    GasketSpec gaskets{};
    TopEndSpec topEnd{};

    bool IsStockDefault() const {
        return fuel.IsStock() && oil.IsStock() && seals.IsStock() &&
               gaskets.IsStock() && topEnd.IsStock();
    }
    EngineAssemblySpec Clamped() const {
        return {fuel.Clamped(), oil.Clamped(), seals.Clamped(),
                gaskets.Clamped(), topEnd.Clamped()};
    }

    std::string ToJson() const {
        char buf[1024];
        std::snprintf(buf, sizeof(buf),
            "{\"fuelPreset\":%d,\"ron\":%.2f,\"ethanolPct\":%.1f,"
            "\"oilType\":%d,\"oilRatio\":%.1f,"
            "\"crankSeal\":%d,"
            "\"baseGasketMm\":%.2f,\"headGasketMm\":%.2f,"
            "\"baseMaterial\":%d,\"headMaterial\":%d,"
            "\"headTorqueNm\":%.1f,\"headTorqueSpreadPct\":%.1f,"
            "\"borePlating\":%d,\"pistonAlloy\":%d,\"coldClearanceMm\":%.3f,"
            "\"ringCount\":%d,\"ringProfile\":%d,\"ringCoating\":%d,"
            "\"ringNominalBoreMm\":%.17g,\"coldEndGapMm\":%.17g}",
            fuel.preset, fuel.ron, fuel.ethanolPct,
            oil.type, oil.ratio,
            seals.crankSealMaterial,
            gaskets.baseGasketMm, gaskets.headGasketMm,
            gaskets.baseMaterial, gaskets.headMaterial,
            gaskets.headTorqueNm, gaskets.headTorqueSpreadPct,
            topEnd.borePlating, topEnd.pistonAlloy, topEnd.coldClearanceMm,
            topEnd.ringCount, topEnd.ringProfile, topEnd.ringCoating,
            topEnd.ringNominalBoreMm, topEnd.coldEndGapMm);
        return std::string(buf);
    }

    static EngineAssemblySpec FromJson(const std::string& json) {
        EngineAssemblySpec s{};
        const auto readNum = [&](const char* key, double& out) {
            out = FlatJsonNumber(json, key, out);
        };
        const auto readInt = [&](const char* key, int& out) {
            const double v = FlatJsonNumber(json, key, out);
            out = static_cast<int>(std::round(std::clamp(v, 0.0, 5.0)));
        };
        readInt("fuelPreset", s.fuel.preset);
        readNum("ron", s.fuel.ron);
        readNum("ethanolPct", s.fuel.ethanolPct);
        readInt("oilType", s.oil.type);
        readNum("oilRatio", s.oil.ratio);
        readInt("crankSeal", s.seals.crankSealMaterial);
        readNum("baseGasketMm", s.gaskets.baseGasketMm);
        readNum("headGasketMm", s.gaskets.headGasketMm);
        readInt("baseMaterial", s.gaskets.baseMaterial);
        readInt("headMaterial", s.gaskets.headMaterial);
        readNum("headTorqueNm", s.gaskets.headTorqueNm);
        readNum("headTorqueSpreadPct", s.gaskets.headTorqueSpreadPct);
        readInt("borePlating", s.topEnd.borePlating);
        readInt("pistonAlloy", s.topEnd.pistonAlloy);
        readNum("coldClearanceMm", s.topEnd.coldClearanceMm);
        readInt("ringCount", s.topEnd.ringCount);
        readInt("ringProfile", s.topEnd.ringProfile);
        readInt("ringCoating", s.topEnd.ringCoating);
        readNum("ringNominalBoreMm", s.topEnd.ringNominalBoreMm);
        readNum("coldEndGapMm", s.topEnd.coldEndGapMm);
        return s.Clamped();
    }
};

// Results of native shop diagnostic tests (compression, leak-down, crankcase pressure).
struct ShopDiagnostics {
    bool valid = false;                // no reading until a complete cycle was measured
    int focusCylinder = 0;
    int motoringRpm = 300;
    double coldRingGapMm = .28, ringNominalBoreMm = 0;
    double ringWear = 0, boreWear = 0;
    double compressionBar = 0.0;       // Cranking peak gauge pressure (bar gauge)
    double compressionPsi = 0.0;
    double leakDownPct = 0.0;          // 0..100 % total cylinder leak-down at closed TDC
    double ringLeakPct = 0.0;          // Portion escaping past rings into crankcase
    double headGasketLeakPct = 0.0;    // Portion escaping past head gasket to atmosphere
    double caseLeakAreaMm2 = 0.0;      // Crankcase seal + base gasket air-leak area
    double caseHoldSec = 0.0;          // Seconds to drop from 0.50 to 0.35 bar gauge
    bool casePass = true;
    double pistonTempK = 293.15;
    double livePtwClearanceMm = 0.055;
    double liveRingGapMm = 0.28;
    double sealWear = 0.0;
    double gasketDamage = 0.0;
    int seizureCause = 0; // 0 none, 1 cold seize, 2 hot seize, 3 ring butt-seize

    std::string ToJson() const {
        char buf[768];
        std::snprintf(buf, sizeof(buf),
            "{\"valid\":%s,\"focusCylinder\":%d,\"motoringRpm\":%d,"
            "\"coldRingGapMm\":%.4f,\"ringNominalBoreMm\":%.3f,\"ringWear\":%.6f,\"boreWear\":%.6f,"
            "\"compressionBar\":%.2f,\"compressionPsi\":%.1f,"
            "\"leakDownPct\":%.1f,\"ringLeakPct\":%.1f,\"headGasketLeakPct\":%.1f,"
            "\"caseLeakAreaMm2\":%.3f,\"caseHoldSec\":%.1f,\"casePass\":%s,"
            "\"pistonTempK\":%.1f,\"livePtwClearanceMm\":%.4f,\"liveRingGapMm\":%.3f,"
            "\"sealWear\":%.3f,\"gasketDamage\":%.3f,\"seizureCause\":%d}",
            valid ? "true" : "false", focusCylinder, motoringRpm,
            coldRingGapMm, ringNominalBoreMm, ringWear, boreWear,
            compressionBar, compressionPsi,
            leakDownPct, ringLeakPct, headGasketLeakPct,
            caseLeakAreaMm2, caseHoldSec, casePass ? "true" : "false",
            pistonTempK, livePtwClearanceMm, liveRingGapMm,
            sealWear, gasketDamage, seizureCause);
        return std::string(buf);
    }
};

} // namespace engine
