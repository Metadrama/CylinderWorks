#pragma once

namespace engine {

constexpr double kAudioTickSeconds = 0.0005;

// Duration-weighted solver values for one tick, except heat which is a total.
struct AudioSource {
    float omega = 0;    // crank rad/s
    float current = 0;  // starter A only
    float pressure = 0; // absolute cylinder Pa
    float intake = 0;   // kg/s through intake valve or reed
    float transfer = 0; // kg/s from crankcase into cylinder (2T only)
    float exhaust = 0;  // kg/s, negative out of cylinder
    float heat = 0;     // J released by combustion
    int engineId = 0;
    float induction = 0; // kg/s admitted at the throttle or reed
    float blowdown = 0;  // outward kg/s weighted by pressure excess / ambient
    float peakJet = 0, jetTime = 0; // substep peak and position within tick [0,1)
    float seating = 0, seatTime = 0; // normalized closing impact and position
    // Two-stroke acoustic scales relative to the stock pipe (1 = stock):
    // tuned lengths, duct diameters and crankcase/reed tract.
    float acousticLength = 1, acousticDiameter = 1, acousticCase = 1;
    // Actual tuned expansion-chamber dimensions (m) from Geometry2T. All zero
    // selects the legacy scaled illustrative chamber above; a live two-stroke
    // populates them so the rendered sound follows the same pipe as the solver.
    float pipeHeader = 0, pipeDiffuser = 0, pipeBelly = 0, pipeBaffle = 0;
    float pipeStinger = 0;
    float pipeInletDiameter = 0, pipeBellyDiameter = 0, pipeOutletDiameter = 0;
};

class AudioSink {
public:
    virtual ~AudioSink() = default;
    virtual void Push(const AudioSource& source, float timeScale) noexcept = 0;
};

} // namespace engine
