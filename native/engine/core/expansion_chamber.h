#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace engine {

// Illustrative 125-class pipe, not measured dimensions. Each cone is a
// staircase of three cylindrical slices sampled at their midpoints.
struct ChamberGeometry {
    float header = .270f, diffuser = .330f, belly = .170f, baffle = .210f, stinger = .220f; // m
    float inletDiameter = .035f, bellyDiameter = .105f, outletDiameter = .021f; // m
    float soundSpeed = 500.f; // m/s in hot exhaust
};

class ExpansionChamber {
public:
    struct Waves { float returning, outlet; };

    void Tune(float rate, const ChamberGeometry& g = {}) noexcept {
        float previousDiameter = 0;
        const auto set = [&](int i, float metres, float diameter) {
            auto& s = sections_[i];
            s.cursor = 0;
            s.filtered = {};
            const float samples = std::clamp(rate * metres / g.soundSpeed, 1.f, float(capacity));
            s.delay = static_cast<int>(samples + .5f);
            s.gain = std::exp(-.52f * metres);
            std::fill_n(s.line.begin(), s.delay, Pair{});
            if (i > 0) {
                // Waves are pressure times sqrt(area), so squared amplitude
                // represents power. The junction matrix [r t; t -r] is
                // orthogonal, even across a large change in cross-section.
                const float a = previousDiameter, b = diameter;
                s.r = (a * a - b * b) / (a * a + b * b);
                s.t = 2 * a * b / (a * a + b * b);
            }
            previousDiameter = diameter;
        };
        set(0, g.header, g.inletDiameter);
        for (int i = 0; i < 3; ++i)
            set(1 + i, g.diffuser / 3, g.inletDiameter + (i + .5f) / 3 * (g.bellyDiameter - g.inletDiameter));
        set(4, g.belly, g.bellyDiameter);
        for (int i = 0; i < 3; ++i)
            set(5 + i, g.baffle / 3, g.bellyDiameter + (i + .5f) / 3 * (g.outletDiameter - g.bellyDiameter));
        set(8, g.stinger, g.outletDiameter);
        loss_ = 1 - std::exp(-6.2831853f * 12500 / rate);
    }

    Waves Step(float input) noexcept {
        // Read both incoming waves before replacing either. The port returns
        // a fraction in phase, the open end inverts. This is acoustic only:
        // no pressure is fed back into the gas solver.
        const float back = sections_.front().Read().left;
        float right = input + .48f * back;
        for (int i = 1; i < int(sections_.size()); ++i) {
            auto& before = sections_[i - 1];
            const auto& after = sections_[i];
            const float x = before.Read().right, y = after.Read().left;
            before.Write(right, after.r * x + after.t * y, loss_);
            right = after.t * x - after.r * y;
        }
        auto& end = sections_.back();
        const float out = end.Read().right;
        end.Write(right, -.58f * out, loss_);
        return {back, out};
    }

private:
    static constexpr int capacity = 256; // longest configured section fits through 192 kHz
    struct Pair { float right = 0, left = 0; };
    struct Section {
        std::array<Pair, capacity> line{};
        int cursor = 0, delay = 1;
        float gain = 0, r = 0, t = 0;
        Pair filtered{};
        Pair Read() const noexcept { return line[cursor]; }
        void Write(float right, float left, float loss) noexcept {
            // Distributed wall loss plus a passive low pass in each direction.
            filtered.right += loss * (gain * right - filtered.right);
            filtered.left += loss * (gain * left - filtered.left);
            if (std::abs(filtered.right) < 1.e-20f) filtered.right = 0;
            if (std::abs(filtered.left) < 1.e-20f) filtered.left = 0;
            line[cursor] = filtered;
            if (++cursor == delay) cursor = 0;
        }
    };
    std::array<Section, 9> sections_{};
    float loss_ = 0;
};

} // namespace engine
