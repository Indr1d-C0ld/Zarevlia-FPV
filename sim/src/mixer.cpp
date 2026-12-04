#include "mfm/control.hpp"

namespace mfm {

std::vector<MixerRule> buildMixer(const std::vector<MotorGeometry>& motors) {
    double maxX = 1e-9, maxY = 1e-9;
    for (const auto& m : motors) { maxX = std::max(maxX, std::fabs(m.position.x)); maxY = std::max(maxY, std::fabs(m.position.y)); }
    std::vector<MixerRule> rules;
    for (const auto& m : motors) {
        // Coppia +x (rollio a destra) dai motori a sinistra (y>0); coppia +y (muso giù) dai motori posteriori (x<0);
        // coppia +z dai motori orari (spin = -1), per reazione.
        rules.push_back({m.position.y / maxY, -m.position.x / maxX, m.spin > 0 ? -1.0 : 1.0});
    }
    return rules;
}

MixerResult mix(const std::vector<MixerRule>& rules, double throttle, double roll, double pitch, double yaw,
                bool airmode) {
    MixerResult r;
    r.motors.resize(rules.size());
    std::vector<double> rpy(rules.size());
    double mn = 1e9, mx = -1e9;
    for (size_t i = 0; i < rules.size(); ++i) {
        rpy[i] = rules[i].roll * roll + rules[i].pitch * pitch + rules[i].yaw * yaw;
        mn = std::min(mn, rpy[i]);
        mx = std::max(mx, rpy[i]);
    }
    const double range = mx - mn;
    if (range > 1.0) {  // desaturazione: si riduce la correzione in proporzione
        for (auto& v : rpy) v /= range;
        mn /= range; mx /= range;
        r.saturated = true;
    }
    // Airmode: il gas si sposta quanto serve perché nessun motore esca da [0, 1].
    if (airmode || r.saturated) throttle = std::clamp(throttle, -mn, 1.0 - mx);
    for (size_t i = 0; i < rules.size(); ++i) r.motors[i] = std::clamp(throttle + rpy[i], 0.0, 1.0);
    return r;
}

}  // namespace mfm
