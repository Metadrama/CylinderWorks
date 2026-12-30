#include "engine/core/engine_core.h"
#include "engine/core/bench_state.h"

#include <algorithm>
#include <cmath>

namespace engine {

std::string EngineCore::WorkshopState() const {
    const bool live = engineId_ == 1;
    const bench::Build build{config2t_, tune2t_, live ? sim_.Spec() : installedSpec_};
    std::string json = "{\"build\":" + build.Json();
    for (int i = 0; i < ColdStart::kMaxCylinders; ++i) {
        const auto h = live && i < CylinderCount() ? sim_.HealthAt(i) : health_[1][i];
        json += ",\"slot" + std::to_string(i) + "\":" + h.ToJson();
    }
    return json + "}";
}

bool EngineCore::RestoreWorkshopState(const std::string& json) {
    bench::Build build;
    if (job_ || json.empty() || json.back() != '}' || !build.Read(bench::Object(json, "build"))) return false;
    auto slots = health_[1];
    for (int i = 0; i < ColdStart::kMaxCylinders; ++i) {
        const auto slot = bench::Object(json, "slot" + std::to_string(i));
        double wear;
        if (!bench::Number(slot, "wear", wear)) return false;
        slots[i] = HealthState::FromJson(slot);
    }
    health_[1] = slots;
    config2t_ = build.config;
    tune2t_ = build.tune;
    installedSpec_ = build.spec;
    if (engineId_ == 1) {
        sim_ = ColdStart(1, config2t_);
        sim_.SetTune(tune2t_);
        sim_.SetSpec(installedSpec_);
        ApplyAllHealth();
        sim_.SetIdle(true, .5);
        angle_ = 0;
        paused_ = preview_ = false;
    }
    return true;
}

std::string EngineCore::BenchCommand(const std::string& json) {
    const auto op = bench::Op(json);
    constexpr auto ok = R"({"ok":true})";
    constexpr auto busy = R"({"ok":false,"error":"Stop the two-stroke and finish any pull first."})";
    constexpr auto invalid = R"({"ok":false,"error":"Invalid or out-of-order workshop request."})";
    if (op == "exit" || op == "cancel") {
        job_.reset();
        draft_.reset();
        stage_ = op == "exit" ? -1 : 0;
        return ok;
    }
    if (engineId_ != 1) return R"({"ok":false,"error":"Select the two-stroke in Build."})";
    const int slot = std::clamp(bench::Integer(json, "cylinder", FocusCylinder()), 0, CylinderCount()-1);
    const auto specReply = [&]() {
        auto spec = sim_.Spec();
        spec.topEnd = sim_.FittedTopEnd(std::min(slot, CylinderCount()-1));
        return bench::Success(spec.ToJson());
    };
    if (op == "spec") return specReply();
    if (op == "enter") {
        if (!job_) stage_ = 0;
        return ok;
    }
    if (op == "preview" || op == "apply") {
        bench::Build build;
        if (stage_ < 0 || job_ || !build.Read(json)) return invalid;
        auto& top = build.spec.topEnd;
        const auto& gaskets = build.spec.gaskets;
        const auto g = MakeGeometry2T(build.config, gaskets.BaseDeltaMm(), gaskets.HeadDeltaMm());
        if (op == "preview") {
            const int focus = std::clamp(bench::Integer(json, "cylinder", slot), 0, build.config.cylinders-1);
            const double boreWear = focus < CylinderCount() ? sim_.HealthAt(focus).boreWear : 0;
            const double gap = top.EffectiveColdEndGapMm(g.bore + .08 * boreWear);
            // The split mesh uses the effective cold gap, never a hot reading.
            top.coldEndGapMm = gap;
            top.ringNominalBoreMm = g.bore;
            draft_ = std::make_unique<Draft>(Draft{build.config, build.spec, g, focus});
            return "{\"ok\":true,\"coldRingGapMm\":" + std::to_string(gap) +
                   ",\"trappedCompression\":" + std::to_string(g.trappedCompression) +
                   ",\"exhaustTiming\":" + std::to_string(g.exhaustTiming) +
                   ",\"transferTiming\":" + std::to_string(g.transferTiming) + "}";
        }
        if (Pull().Active()) return busy;
        // A tune or gasket edit after a targeted repair must not copy that
        // cylinder's fresh rings into its neighbours.
        const auto fitted = sim_.FittedTopEnd(slot);
        const bool changeFit = std::abs(fitted.ringNominalBoreMm - top.ringNominalBoreMm) > 1e-6 ||
                               std::abs(fitted.coldEndGapMm - top.coldEndGapMm) > 1e-6;
        const auto old = sim_.Telemetry();
        RememberHealth();
        CancelThrottle();
        if (!changeFit) {
            top.ringNominalBoreMm = installedSpec_.topEnd.ringNominalBoreMm;
            top.coldEndGapMm = installedSpec_.topEnd.coldEndGapMm;
        } else {
            for (auto& h : health_[1]) {
                h.ringNominalBoreMm = top.ringNominalBoreMm > 0 ? top.ringNominalBoreMm : g.bore;
                h.coldEndGapMm = top.coldEndGapMm;
            }
        }
        config2t_ = build.config;
        tune2t_ = build.tune;
        sim_ = ColdStart(1, config2t_);
        sim_.SetTune(tune2t_);
        sim_.SetSpec(build.spec);
        sim_.SetFault(old.fault);
        ApplyAllHealth();
        sim_.SetFocusCylinder(slot);
        sim_.SetIdle(old.mechanicalIdle, old.idleScrew);
        RememberHealth();
        draft_.reset();
        angle_ = 0;
        preview_ = paused_ = false;
        return specReply();
    }
    if (!CanService()) return busy;
    if (op == "practice" || op == "beginRepair") {
        if (job_) return invalid;
        practice_ = op == "practice";
        if (practice_) {
            EngineConfig rebore;
            rebore.bore = 54.50;
            job_ = std::make_unique<ColdStart>(1, rebore);
            EngineAssemblySpec oldRings;
            oldRings.topEnd.ringNominalBoreMm = 54.00;
            job_->SetSpec(oldRings);
        } else {
            job_ = std::make_unique<ColdStart>(sim_);
            job_->SetFocusCylinder(slot);
        }
        draft_.reset();
        fitted_ = retested_ = false;
        stage_ = 0;
        return ok;
    }
    if (op == "test") {
        if (stage_ > 0) return invalid;
        ColdStart probe = job_ ? *job_ : sim_;
        if (!job_) probe.SetFocusCylinder(slot);
        const auto result = probe.RunDiagnostics();
        if (job_ && fitted_) retested_ = result.valid;
        return bench::Success(result.ToJson());
    }
    if (op == "service" && !job_) {
        const int action = bench::Integer(json, "action", -1);
        if (action < 0 || action > 7) return invalid;
        sim_.SetFocusCylinder(slot);
        ServicePart(action);
        draft_.reset();
        return specReply();
    }
    if (!job_) return invalid;
    if (op == "stage") {
        const int next = bench::Integer(json, "stage", -1);
        if (next < 0 || next > 3 || !(std::abs(next - stage_) == 1 ||
                (stage_ == 4 && next == 2) || stage_ == next)) return invalid;
        stage_ = next;
        return ok;
    }
    if (op == "fit" && stage_ == 3) {
        job_->ServicePart(1);
        fitted_ = true;
        retested_ = false;
        stage_ = 4;
        return "{\"ok\":true,\"coldRingGapMm\":" + std::to_string(job_->ColdRingGapMm(job_->FocusCylinder())) + "}";
    }
    if (op == "finish" && stage_ == 0 && fitted_ && retested_) {
        if (!practice_) {
            sim_.SetFocusCylinder(job_->FocusCylinder());
            sim_.ServicePart(1);
            RememberHealth();
        }
        job_.reset();
        return ok;
    }
    return invalid;
}

void EngineCore::CancelThrottle() {
    ++throttleEpoch_; // reject refreshes from a gesture before a lifecycle change
    throttleUntil_ = {};
    sim_.SetPull(false, 0);
    sim_.CancelThrottle();
}

void EngineCore::SetThrottle(float demand, int epoch) {
    if (paused_ || Pull().Active() || epoch != throttleEpoch_ || State() != RunState::Running) return;
    sim_.SetThrottle(demand);
    throttleUntil_ = {};
    if (demand > 0 && std::isfinite(demand))
        throttleUntil_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(350);
}

void EngineCore::AdvanceSimulation(double seconds) {
    if (paused_) return;
    if (throttleUntil_ != std::chrono::steady_clock::time_point{} &&
        std::chrono::steady_clock::now() >= throttleUntil_) CancelThrottle();
    const auto before = State();
    sim_.Advance(seconds, audioSink_, timeScale_);
    if (before == RunState::Running && State() != before) {
        CancelThrottle();
        sim_.SetBrake(0);
    }
    angle_ = static_cast<float>(sim_.Angle());
}

const char* EngineCore::StateName() const {
    switch (State()) {
        case RunState::Stopped: return "stopped";
        case RunState::Cranking: return "cranking";
        case RunState::Running: return "running";
        case RunState::Catching: return "catching";
        case RunState::Coasting: return "coasting";
        case RunState::Failed: return "failed";
    }
    return "unknown";
}

bool EngineCore::LoadStaticAssembly(const void* data, size_t size, int engineId) {
    if (engineId < 0 || engineId >= kEngineCount) return false;
    const bool loaded = (engineId == 1 ? assembly2_ : assembly_).Load(data, size, engineId);
    if (loaded && engineId == 1) geometryDirty_ = true;
    available_[engineId] = engineId == 1 ? assembly2_.Ready() : assembly_.Ready();
    return loaded;
}

void EngineCore::ReleaseGraphics() {
    assembly_.Destroy();
    assembly2_.Destroy();
    available_[0] = available_[1] = false;
    geometryDirty_ = true;
}

bool EngineCore::Available(int engineId) const {
    if (engineId < 0 || engineId >= kEngineCount) return false;
    return available_[engineId];
}

bool EngineCore::SetEngine(int engineId) {
    // Never mismatch a live simulation with an unavailable cutaway.
    if (job_ || !Available(engineId)) return false;
    if (engineId == engineId_) return true;
    draft_.reset();
    stage_ = -1;
    CancelThrottle();
    RememberHealth();
    engineId_ = engineId;
    sim_ = ColdStart(engineId, engineId == 1 ? config2t_ : EngineConfig{});
    sim_.SetTune(tune2t_);
    if (engineId_ == 1) sim_.SetSpec(installedSpec_);
    ApplyAllHealth();
    SetIdle(true, .5);
    assembled_ = false;
    angle_ = 0;
    paused_ = false;
    preview_ = false;
    offsetX_ = offsetZ_ = 0;
    return true;
}

void EngineCore::SetInertia(float kgMetresSquared) {
    if (kgMetresSquared > 0.0001f) sim_.inertia = kgMetresSquared;
}

void EngineCore::SetFriction(float coulombTorque, float viscousCoeff) {
    if (coulombTorque >= 0.0f) sim_.dryFriction = coulombTorque;
    if (viscousCoeff >= 0.0f) sim_.viscousFriction = viscousCoeff;
}

void EngineCore::SetPull(bool active, double nm) {
    if (!active) {
        if (Pull().Active()) CancelThrottle();
        return;
    }
    if (job_ || paused_ || engineId_ != 1 || State() != RunState::Stopped || !std::isfinite(nm)) return;
    CancelThrottle();
    sim_.SetPull(true, nm);
    angle_ = 0;
}

void EngineCore::SetTune(const EngineTune& tune) {
    tune2t_ = tune.Clamped();
    if (engineId_ != 1) return;
    ResetCold();
    sim_.SetTune(tune2t_);
}

void EngineCore::SetConfig(const EngineConfig& config) {
    const EngineConfig clamped = config.Clamped();
    if (clamped == config2t_) return;
    config2t_ = clamped;
    if (engineId_ != 1) return;
    RememberHealth();
    const auto t = sim_.Telemetry();
    const int fault = t.fault;
    const bool mech = t.mechanicalIdle;
    const double screw = t.idleScrew;
    const int focus = sim_.FocusCylinder();
    CancelThrottle();
    sim_ = ColdStart(1, config2t_);
    sim_.SetTune(tune2t_);
    if (engineId_ == 1) sim_.SetSpec(installedSpec_);
    sim_.SetFault(fault);
    ApplyAllHealth();
    sim_.SetFocusCylinder(focus);
    sim_.SetIdle(mech, screw);
    angle_ = static_cast<float>(sim_.Angle());
    preview_ = false;
    paused_ = false;
}

void EngineCore::Rebuild() {
    CancelThrottle();
    sim_.Rebuild();
    for (auto& h : health_[engineId_]) h = {};
    // New parts are matched to the bore; refresh the installed snapshot too.
    RememberHealth();
    angle_ = static_cast<float>(sim_.Angle());
    preview_ = false;
    SetPaused(false);
}

void EngineCore::ResetCold() {
    CancelThrottle();
    sim_.ResetCold();
    angle_ = static_cast<float>(sim_.Angle());
    preview_ = false;
    SetPaused(false);
}

void EngineCore::SetTimeScale(float scale) {
    if (scale == 1.f || scale == .25f || scale == .1f || scale == .025f) timeScale_ = scale;
}

void EngineCore::SetPaused(bool paused) {
    if (paused) CancelThrottle();
    paused_ = paused;
    if (!paused) {
        angle_ = static_cast<float>(sim_.Angle());
        preview_ = false;
    }
}

void EngineCore::SetPartVisible(int part, bool visible) {
    if (part < 0 || part >= kPartCount) return;
    if (visible) visible_[engineId_] |= 1u << part;
    else visible_[engineId_] &= ~(1u << part);
}

bool EngineCore::PartVisible(int part) const {
    return part >= 0 && part < kPartCount && (visible_[engineId_] & (1u << part));
}

void EngineCore::SetAngleDegrees(float degrees) {
    if (!paused_) return;
    angle_ = Radians(std::clamp(degrees, 0.f, static_cast<float>(CycleDegrees())));
    preview_ = true;
}

float EngineCore::AngleDegrees() const {
    return angle_ * 57.29577951f;
}

StartTelemetry EngineCore::Telemetry() const {
    auto t = sim_.Telemetry();
    if (preview_) {
        // Manual crank is geometry only: never invent pressure, ignition, reed
        // motion or gas flow. Frozen thermodynamic values are left untouched.
        if (engineId_ == 0) {
            t.volumeCc = 1e6 * ColdStart::Volume(angle_);
            t.intakeMm = ColdStart::LiftMm(angle_, true);
            t.exhaustMm = ColdStart::LiftMm(angle_, false);
        } else {
            double local = angle_;
            if (engineId_ == 1) {
                const int n = sim_.CylinderCount();
                const int focus = sim_.FocusCylinder();
                local = std::fmod(local + focus * 2.0 * 3.14159265358979323846 / n,
                                  2.0 * 3.14159265358979323846);
                if (local < 0) local += 2.0 * 3.14159265358979323846;
            }
            t.volumeCc = 1e6 * sim_.VolumeAt(local);
            t.caseCc = 1e6 * sim_.CaseVolumeAt(local);
            t.intakeMm = t.exhaustMm = 0;
            t.reedMm = 0;
            sim_.PortAreasAt(local, &t.transferAreaMm2, &t.exhaustAreaMm2);
            t.volumeCc = 1e6 * sim_.VolumeAt(local);
        }
        t.spark = t.burn = t.burnProgress = t.intakeFlow = t.exhaustFlow = 0;
        t.reedFlow = t.transferFlow = 0;
    }
    return t;
}

float EngineCore::CylinderAngleDegrees(int slot) const {
    const int n = sim_.CylinderCount();
    const int i = std::clamp(slot, 0, n - 1);
    if (preview_) {
        double local = angle_ + i * 2.0 * 3.14159265358979323846 / n;
        const double cycle = 2.0 * 3.14159265358979323846;
        local = std::fmod(local, cycle);
        if (local < 0) local += cycle;
        return static_cast<float>(local * 57.29577951);
    }
    return static_cast<float>(sim_.LocalAngleFor(i) * 57.29577951);
}

void EngineCore::SetPlaneOffset(float x, float z) {
    offsetX_ = std::clamp(x,-12.f,12.f);
    offsetZ_ = std::clamp(z,-12.f,12.f);
}

EngineCore::Frame EngineCore::Capture() const {
    const bool gas = PartVisible(6) && !preview_ && State() != RunState::Stopped && sim_.Omega() != 0;
    Frame f;
    f.telemetry = Telemetry();
    f.geometry = sim_.Geometry();
    f.config = config2t_;
    f.offset = {offsetX_, 0, offsetZ_};
    f.angle = angle_;
    f.engine = engineId_;
    f.visible = visible_[engineId_];
    f.assembled = assembled_;
    f.gas = gas;
    f.cylinders = CylinderCount();
    f.focusCylinder = FocusCylinder();
    f.clipZ = clipZ_;
    if (engineId_ == 1) {
        const double cycle = 2.0 * 3.14159265358979323846;
        for (int i = 0; i < f.cylinders; ++i) {
            f.cylinderDisplay[i] = sim_.DisplayAt(i);
            if (preview_) {
                double local = angle_ + i * cycle / f.cylinders;
                local = std::fmod(local, cycle);
                if (local < 0) local += cycle;
                f.localAngle[i] = static_cast<float>(local);
                f.cylinderDisplay[i].angleDeg = local * 57.29577951;
                f.cylinderDisplay[i].volumeCc = 1e6 * sim_.VolumeAt(local);
                f.cylinderDisplay[i].caseCc = 1e6 * sim_.CaseVolumeAt(local);
                // Geometry-only scrub: freeze thermodynamics and close the reed.
                f.cylinderDisplay[i].reedMm = 0;
                f.cylinderDisplay[i].reedFlow = 0;
                f.cylinderDisplay[i].transferFlow = 0;
                f.cylinderDisplay[i].exhaustFlow = 0;
                f.cylinderDisplay[i].spark = 0;
                f.cylinderDisplay[i].burn = 0;
                f.cylinderDisplay[i].burnProgress = 0;
            } else {
                f.localAngle[i] = static_cast<float>(sim_.LocalAngleFor(i));
            }
        }
    }
    if (engineId_ == 1) {
        f.benchStage = stage_;
        f.benchPreview = job_ || draft_;
        const auto& source = job_ ? *job_ : sim_;
        f.benchSpec = source.Spec();
        if (stage_ >= 0) {
            if (draft_) {
                f.benchSpec = draft_->spec;
                f.geometry = draft_->geometry;
                f.config = draft_->config;
                f.focusCylinder = draft_->slot;
            } else {
                f.geometry = source.Geometry();
                f.config = source.Config();
                f.focusCylinder = source.FocusCylinder();
                auto& top = f.benchSpec.topEnd;
                top = source.FittedTopEnd(f.focusCylinder);
                top.coldEndGapMm = source.ColdRingGapMm(f.focusCylinder);
                top.ringNominalBoreMm = f.geometry.bore;
            }
            f.wearPercent = static_cast<int>(100 * source.HealthAt(f.focusCylinder).ringWear);
            f.cylinders = f.config.cylinders;
            f.visible = 0x3f;
            f.assembled = false;
            f.gas = false;
            if (job_) f.clipZ = 2.f;
            if (f.benchPreview || CanService()) {
                // Stationary inspection pose, independent of shaft angle and
                // pressure history. Put the selected piston at TDC, not C1.
                f.angle = 0;
                f.telemetry = {};
                f.cylinderDisplay = {};
                for (int i = 0; i < f.cylinders; ++i)
                    f.localAngle[i] = Radians((i - f.focusCylinder) * 360.f / f.cylinders);
            }
        }
    }
    return f;
}

// Only the GL thread touches the meshes and the last uploaded config. Even a
// full procedural rebuild can safely overlap the next simulation tick.
void EngineCore::Render(const Frame& f, const Mat4& viewProj, const Vec3& cameraPos, int quality) {
    const auto& t = f.telemetry;
    if (f.engine == 1) {
        if (geometryDirty_ || drawnConfig_ != f.config ||
            drawnHead_ != f.geometry.chamberHeightMm || drawnExhaust_ != f.geometry.exhaustTiming) {
            assembly2_.SetCustomGeometry(&f.geometry, !f.geometry.IsStock(), f.cylinders);
            drawnConfig_ = f.config;
            drawnHead_ = f.geometry.chamberHeightMm;
            drawnExhaust_ = f.geometry.exhaustTiming;
            geometryDirty_ = false;
        }
        // The model caches just the machined surfaces, so moving between
        // teardown steps doesn't rebuild the pipe or chassis.
        assembly2_.SetWorkbench(f.geometry, f.benchSpec, f.benchStage, f.focusCylinder, f.wearPercent * .01);
        if (f.cylinders <= 1) {
            const auto poses = PositionMechanism2T(f.angle, t, f.gas, quality, f.geometry);
            assembly2_.Draw(viewProj, f.offset, cameraPos, poses.data(), Joint2TCount, f.visible,
                            quality, f.angle, t.temperatureK, f.assembled, f.clipZ);
        } else {
            std::array<Pose, ColdStart::kMaxCylinders * Joint2TCount> poses{};
            std::array<GltfModel::InlineDrawInfo, ColdStart::kMaxCylinders> info{};
            for (int i = 0; i < f.cylinders; ++i) {
                View2T v;
                const auto& d = f.cylinderDisplay[i];
                v.reedMm = float(d.reedMm);
                v.pressureBar = float(d.pressureBar);
                v.caseBar = float(d.caseBar);
                v.reedFlow = float(d.reedFlow);
                v.transferFlow = float(d.transferFlow);
                v.exhaustFlow = float(d.exhaustFlow);
                v.burn = float(d.burn);
                v.burnProgress = float(d.burnProgress);
                v.spark = float(d.spark);
                auto module = PositionMechanism2TView(f.localAngle[i], f.geometry, f.gas, quality, v);
                const float z = (i - (f.cylinders - 1) * 0.5f) *
                                static_cast<float>(f.geometry.inlinePitchMm * 0.01);
                OffsetMechanism2T(module, z);
                for (int j = 0; j < Joint2TCount; ++j)
                    poses[static_cast<size_t>(i * Joint2TCount + j)] = module[j];
                info[i] = {z, float(d.temperatureK)};
            }
            assembly2_.DrawInline(viewProj, f.offset, cameraPos, poses.data(), f.cylinders,
                                  info.data(), f.visible, quality, f.angle, f.assembled, f.clipZ);
        }
    } else {
        const auto poses = PositionMechanism(f.angle, t, f.gas, quality);
        assembly_.Draw(viewProj, f.offset, cameraPos, poses.data(), JointCount, f.visible,
                       quality, f.angle, t.temperatureK, false, f.clipZ);
    }
}

void EngineCore::SetClipZ(float z) {
    if (!std::isfinite(z)) return;
    clipZ_ = std::clamp(z, -1.2f, 2.0f);
}

void EngineCore::HandCrank(float deltaDegrees) {
    if (!std::isfinite(deltaDegrees)) return;
    if (!paused_ && State() != RunState::Stopped) return;
    const float cycle = engineId_ == 1 ? 360.f : 720.f;
    float deg = AngleDegrees() + deltaDegrees;
    deg = std::fmod(deg, cycle);
    if (deg < 0.f) deg += cycle;
    angle_ = Radians(deg);
    preview_ = true;
}

int EngineCore::PickPart(const Vec3& rayOrigin, const Vec3& rayDir) const {
    const Frame f = Capture();
    const auto& t = f.telemetry;
    if (f.engine == 1) {
        if (f.cylinders <= 1) {
            const auto poses = PositionMechanism2T(f.angle, t, false, 0, f.geometry);
            return assembly2_.Pick(rayOrigin, rayDir, f.offset, poses.data(), Joint2TCount,
                                   f.visible, f.assembled, f.clipZ);
        }
        std::array<Pose, ColdStart::kMaxCylinders * Joint2TCount> poses{};
        for (int i = 0; i < f.cylinders; ++i) {
            View2T v;
            const auto& d = f.cylinderDisplay[i];
            v.reedMm = float(d.reedMm);
            auto module = PositionMechanism2TView(f.localAngle[i], f.geometry, false, 0, v);
            const float z = (i - (f.cylinders - 1) * 0.5f) *
                            static_cast<float>(f.geometry.inlinePitchMm * 0.01);
            OffsetMechanism2T(module, z);
            for (int j = 0; j < Joint2TCount; ++j)
                poses[static_cast<size_t>(i * Joint2TCount + j)] = module[j];
        }
        return assembly2_.PickInline(rayOrigin, rayDir, f.offset, poses.data(), f.cylinders,
                                     f.visible, f.assembled, f.clipZ);
    }
    const auto poses = PositionMechanism(f.angle, t, false, 0);
    return assembly_.Pick(rayOrigin, rayDir, f.offset, poses.data(), JointCount,
                          f.visible, false, f.clipZ);
}

} // namespace engine
