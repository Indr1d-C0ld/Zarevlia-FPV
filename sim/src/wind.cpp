#include "mfm/wind.hpp"

namespace mfm {

double WindField::uniform() {
    rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
    return rng_ / 4294967296.0;
}

double WindField::gaussian() {  // Box–Muller
    const double u1 = std::max(uniform(), 1e-12), u2 = uniform();
    return std::sqrt(-2.0 * std::log(u1)) * std::cos(2.0 * kPi * u2);
}

void WindField::scheduleGust(double now) {
    if (spec_.gustAmplitude <= 0) { gustStart_ = 1e18; return; }
    gustStart_ = now - spec_.gustMeanInterval * std::log(std::max(uniform(), 1e-9));  // arrivi di Poisson
    gustDuration_ = 2.0 + 3.0 * uniform();
    gustAmp_ = spec_.gustAmplitude * (0.4 + 0.6 * uniform());
}

const WakeZone* WindField::wakeAt(const Vec3& p) const {
    for (const auto& w : spec_.wakes)
        if (std::fabs(p.x - w.center.x) <= w.halfSize.x && std::fabs(p.y - w.center.y) <= w.halfSize.y &&
            std::fabs(p.z - w.center.z) <= w.halfSize.z)
            return &w;
    return nullptr;
}

Vec3 WindField::meanWind(double h) const {
    const double z0 = spec_.roughness;
    h = std::max(h, 1.5 * z0);
    const double speed = spec_.speedAt6m * std::log(h / z0) / std::log(6.1 / z0);
    const double a = spec_.directionDeg * kDeg2Rad;
    return {speed * std::cos(a), speed * std::sin(a), 0};
}

Vec3 WindField::step(const Vec3& pos, double heightAgl, const Vec3& vehVel, double dt) {
    t_ += dt;
    const WakeZone* wake = wakeAt(pos);
    Vec3 mean = meanWind(heightAgl);
    double turbGain = 1.0;
    if (wake) { mean = mean * (1.0 - wake->deficit); turbGain = wake->turbulenceGain; }

    // Dryden a bassa quota (MIL-F-8785C), con quota in piedi nelle formule delle scale.
    const double hft = std::clamp(heightAgl, 1.0, 300.0) * 3.28084;
    const double k = 0.177 + 0.000823 * hft;
    const double Luv = hft / std::pow(k, 1.2) / 3.28084, Lw = hft / 3.28084;  // m
    const double sigmaW = spec_.turbulence * spec_.speedAt6m * turbGain;
    const double sigmaUV = sigmaW / std::pow(k, 0.4);
    // Il campo turbolento è trasportato dal vento medio: conta la velocità relativa veicolo–aria.
    const double V = std::max(1.0, (mean - Vec3{vehVel.x, vehVel.y, 0}).norm());
    auto ou = [&](double& x, double L, double sigma) {  // processo di Ornstein–Uhlenbeck discreto
        const double a = std::min(1.0, V * dt / L);
        x = (1.0 - a) * x + std::sqrt(2.0 * a) * sigma * gaussian();
    };
    ou(tu_, Luv, sigmaUV);
    ou(tv_, Luv, sigmaUV);
    ou(tw_, Lw, sigmaW);

    // Assi del vento: u lungo la direzione media, v trasversale, w verticale (attenuata vicino al suolo).
    const double a = spec_.directionDeg * kDeg2Rad;
    const Vec3 dirU{std::cos(a), std::sin(a), 0}, dirV{-std::sin(a), std::cos(a), 0};
    Vec3 w = mean + dirU * tu_ + dirV * tv_ + Vec3{0, 0, tw_ * std::min(1.0, heightAgl / 3.0)};

    // Raffica "1 − coseno" lungo la direzione media.
    if (t_ >= gustStart_) {
        const double tau = (t_ - gustStart_) / gustDuration_;
        if (tau <= 1.0) w += dirU * (0.5 * gustAmp_ * (1.0 - std::cos(2.0 * kPi * tau)) * (wake ? 1.0 - wake->deficit : 1.0));
        else scheduleGust(t_);
    }
    return w;
}

}  // namespace mfm
