// Capture one settled firing cycle. No instrumentation or changes to the app.
#include "../../native/engine/core/cold_start.h"
#include <cstdio>
#include <cmath>

int main() {
    engine::ColdStart sim;
    sim.SetRpm(1200);
    for (int i=0; i<30000; ++i) sim.Advance(0.0005);
    if (sim.State()!=engine::RunState::Running) return 1;
    int cycles=0;
    for (int i=0; i<1000; ++i) {
        const double last=sim.Angle();
        sim.Advance(0.0005);
        if (sim.Angle()<last) ++cycles;
        const auto t=sim.Telemetry();
        const double degrees=sim.Angle()*180/std::acos(-1.0);
        std::printf("%.6f %.6f %.6f %d\n", degrees+720*(cycles-1),t.pressureBar,sim.ActualRpm(),t.fires);
        if (cycles==2) return 0;
    }
    return 2;
}
