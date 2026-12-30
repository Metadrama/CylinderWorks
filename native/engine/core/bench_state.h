#pragma once

#include "engine/core/cold_start.h"
#include <iomanip>
#include <locale>
#include <sstream>

namespace engine::bench {

// Flat, numeric wire format shared with the Flutter precision reels. Health
// snapshots live in separate flat objects, never inside the editable spec.
inline size_t Value(const std::string& json, const std::string& key) {
    const auto needle = '"' + key + '"';
    size_t pos = 0;
    while ((pos = json.find(needle, pos)) != std::string::npos) {
        pos = json.find_first_not_of(" \t\r\n", pos + needle.size());
        if (pos == std::string::npos) break;
        if (json[pos] == ':') return json.find_first_not_of(" \t\r\n", pos + 1);
    }
    return std::string::npos;
}
inline std::string Op(const std::string& json) {
    const auto pos = Value(json, "op");
    if (pos == std::string::npos || json[pos] != '"') return {};
    const auto end = json.find('"', pos + 1);
    return json.substr(pos + 1, end - pos - 1);
}
inline std::string Object(const std::string& json, const std::string& key) {
    const auto pos = Value(json, key);
    if (pos == std::string::npos || json[pos] != '{') return {};
    const auto end = json.find('}', pos);
    if (end == std::string::npos || json.find('{', pos + 1) < end) return {};
    return json.substr(pos, end - pos + 1);
}
inline bool Number(const std::string& json, const char* key, double& out) {
    const auto pos = Value(json, key);
    if (pos == std::string::npos) return false;
    const auto start = json.c_str() + pos;
    char* end = nullptr;
    const double n = std::strtod(start, &end);
    if (end == start || !std::isfinite(n) || std::abs(n) > 1e8) return false;
    const auto delim = json.find_first_not_of(" \t\r\n", end - json.c_str());
    if (delim == std::string::npos || (json[delim] != ',' && json[delim] != '}')) return false;
    out = n;
    return true;
}
inline int Integer(const std::string& json, const char* key, int fallback) {
    double n;
    return Number(json, key, n) && n == std::floor(n) ? static_cast<int>(n) : fallback;
}
inline std::string Success(const std::string& object) {
    return "{\"ok\":true," + object.substr(1);
}

struct Build {
    EngineConfig config;
    EngineTune tune;
    EngineAssemblySpec spec;

    bool Read(const std::string& json) {
        // Validate the entire record before touching the installed engine.
        config.cylinders = Integer(json, "cylinders", -1);
        if (config.cylinders < 1 || config.cylinders > ColdStart::kMaxCylinders ||
            !Number(json,"bore",config.bore) || !Number(json,"stroke",config.stroke) ||
            !Number(json,"rod",config.rod) || !Number(json,"compression",config.compression) ||
            !Number(json,"exhaustTiming",config.exhaustTiming) ||
            !Number(json,"transferTiming",config.transferTiming) ||
            !Number(json,"reedLift",config.reedLift) ||
            !Number(json,"maxMeanPistonSpeed",config.maxMeanPistonSpeed) ||
            !Number(json,"pipeLength",config.pipeLength) ||
            !Number(json,"carbMm",tune.carbMm) || !Number(json,"pilotPct",tune.pilotPct) ||
            !Number(json,"mainPct",tune.mainPct) || !Number(json,"advanceDeg",tune.advanceDeg) ||
            !Number(json,"flywheelKg",tune.flywheelKg) || !Number(json,"reedPct",tune.reedPct) ||
            !Number(json,"coolingPct",tune.coolingPct)) return false;
        for (const auto key : {"fuelPreset", "ron", "ethanolPct", "oilType", "oilRatio", "crankSeal",
                "baseGasketMm", "headGasketMm", "baseMaterial", "headMaterial", "headTorqueNm",
                "headTorqueSpreadPct", "borePlating", "pistonAlloy", "coldClearanceMm", "ringCount",
                "ringProfile", "ringCoating", "ringNominalBoreMm", "coldEndGapMm"}) {
            double value;
            if (!Number(json, key, value)) return false;
        }
        config = config.Clamped();
        tune = tune.Clamped();
        spec = EngineAssemblySpec::FromJson(json);
        return true;
    }
    std::string Json() const {
        std::ostringstream out;
        out.imbue(std::locale::classic());
        out << std::setprecision(17) << "{\"bore\":" << config.bore << ",\"stroke\":" << config.stroke
            << ",\"rod\":" << config.rod << ",\"compression\":" << config.compression
            << ",\"exhaustTiming\":" << config.exhaustTiming << ",\"transferTiming\":" << config.transferTiming
            << ",\"reedLift\":" << config.reedLift << ",\"cylinders\":" << config.cylinders
            << ",\"maxMeanPistonSpeed\":" << config.maxMeanPistonSpeed << ",\"pipeLength\":" << config.pipeLength
            << ",\"carbMm\":" << tune.carbMm << ",\"pilotPct\":" << tune.pilotPct << ",\"mainPct\":" << tune.mainPct
            << ",\"advanceDeg\":" << tune.advanceDeg << ",\"flywheelKg\":" << tune.flywheelKg
            << ",\"reedPct\":" << tune.reedPct << ",\"coolingPct\":" << tune.coolingPct
            << ',' << spec.ToJson().substr(1);
        return out.str();
    }
};
} // namespace engine::bench
