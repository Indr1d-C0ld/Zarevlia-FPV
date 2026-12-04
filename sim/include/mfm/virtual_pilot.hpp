// Pilota virtuale per test e banco prova: muove gli stick come un pilota che tiene assetto e quota.
// Non fa parte del controllore di volo: agisce solo sugli stick, in modalità acrobatica.
#pragma once
#include "mfm/drone.hpp"

namespace mfm {

struct VirtualPilot {
    double targetAltitude = 50;   // m (quota del baricentro nel mondo)
    double targetRollDeg = 0, targetPitchDeg = 0;
    double yawStick = 0;
    double baseThrottle = 0.45;
    double integ = 0;
    bool holdAltitude = true;
    double throttleOverride = -1;  // >= 0: gas fisso

    PilotInput command(const DroneTelemetry& t, double dt) {
        PilotInput in;
        in.armSwitch = true;
        // Assetto: velocità desiderata proporzionale all'errore d'angolo (°/s per °), poi stick ≈ rate/200.
        const double rollRate = 6.0 * (targetRollDeg - t.roll);
        const double pitchRate = 6.0 * (targetPitchDeg - t.pitch);
        in.roll = std::clamp(rollRate / 200.0, -1.0, 1.0);
        in.pitch = std::clamp(pitchRate / 200.0, -1.0, 1.0);
        in.yaw = yawStick;
        if (throttleOverride >= 0) { in.throttle = throttleOverride; return in; }
        if (!holdAltitude) { in.throttle = baseThrottle; return in; }
        const double err = targetAltitude - t.position.z;
        integ = std::clamp(integ + 0.02 * err * dt, -0.3, 0.3);
        const double tiltComp = 1.0 / std::max(0.5, std::cos(t.tilt * kDeg2Rad));
        in.throttle = std::clamp((baseThrottle + 0.04 * err - 0.10 * t.velocity.z + integ) * tiltComp, 0.0, 1.0);
        return in;
    }
};

// Arma il drone a gas zero con un primo passo.
inline void armDrone(Drone& d, const Environment& env, double dt) {
    PilotInput in;
    in.armSwitch = true;
    in.throttle = 0;
    d.step(in, env, dt);
}

}  // namespace mfm
