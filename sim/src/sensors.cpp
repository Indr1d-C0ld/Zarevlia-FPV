#include "mfm/sensors.hpp"

namespace mfm {

SensorSuite::SensorSuite(const SensorSpec& s) : spec_(s), rng_(s.seed) {
    gyroBias_ = rng_.gaussian3(s.imu.gyroBiasDps);
    accelBias_ = rng_.gaussian3(s.imu.accelBias);
    satellites_ = s.gps.satellitesNominal;
}

static Vec3 clampVec(const Vec3& v, double lim) {
    return {std::clamp(v.x, -lim, lim), std::clamp(v.y, -lim, lim), std::clamp(v.z, -lim, lim)};
}

ImuReading SensorSuite::imu(const Vec3& w, const Vec3& accelWorld, const Quat& q, const std::vector<double>& angle,
                            const std::vector<double>& rpm, const std::vector<double>& imbalance, double throttle,
                            double dt) {
    ImuReading r;
    const Vec3 specificForce = q.inverseRotate(accelWorld + Vec3{0, 0, kGravity});
    r.gyroDps = w * kRad2Deg;
    r.accel = specificForce;
    if (spec_.ideal) return r;
    const ImuSpec& s = spec_.imu;
    gyroBias_ += rng_.gaussian3(s.gyroBiasWalkDps * std::sqrt(dt));
    // Vibrazioni dei rotori: componente rotante nel piano dei rotori alla frequenza di rotazione e alla seconda armonica.
    Vec3 vibG, vibA;
    for (size_t i = 0; i < rpm.size(); ++i) {
        const double k = imbalance[i] * (rpm[i] / 20000.0) * (rpm[i] / 20000.0);
        const double c1 = std::cos(angle[i]), s1 = std::sin(angle[i]);
        const double c2 = std::cos(2 * angle[i]), s2 = std::sin(2 * angle[i]);
        vibG += Vec3{c1 + 0.3 * c2, s1 + 0.3 * s2, 0.2 * c1} * (s.vibrationGyroDps * k);
        vibA += Vec3{c1 + 0.3 * c2, s1 + 0.3 * s2, 0.5 * s1} * (s.vibrationAccel * k);
    }
    const double frame = s.frameNoiseDps * std::clamp(throttle, 0.0, 1.0);
    r.gyroDps = clampVec(r.gyroDps + gyroBias_ + vibG + rng_.gaussian3(s.gyroNoiseDps) + rng_.gaussian3(frame), s.gyroRangeDps);
    r.accel = clampVec(r.accel + accelBias_ + vibA + rng_.gaussian3(s.accelNoise), s.accelRange);
    return r;
}

double SensorSuite::baro(double altitude, double heightAgl, double airspeed, double dt, bool& fresh) {
    fresh = false;
    const BaroSpec& b = spec_.baro;
    if (spec_.ideal) { fresh = true; return altitude; }
    baroTimer_ += dt;
    if (baroTimer_ >= 1.0 / b.rateHz) {
        baroTimer_ = 0;
        fresh = true;
        // Pressione statica più bassa con la velocità (legge quota più alta); sovrapressione vicino al suolo.
        baroValue_ = altitude + b.airspeedErrorCoeff * airspeed * airspeed -
                     b.groundEffectM * std::exp(-std::max(heightAgl, 0.0) / 0.5) + rng_.gaussian() * b.noiseM;
    }
    return baroValue_;
}

GpsReading SensorSuite::gps(const Vec3& pos, const Vec3& vel, const SensorEnvironment& env, double dt) {
    const GpsSpec& g = spec_.gps;
    gpsOut_.fresh = false;
    gpsOut_.age += dt;

    // Disturbo: con copertura piena i satelliti si perdono in pochi secondi; alla fine serve tempo per riacquisire.
    if (env.gpsJamming > 1.0) {
        satellites_ = std::max(0, satellites_ - (rng_.uniform() < 4.0 * dt ? 1 : 0));
        gpsReacquire_ = g.reacquireTime * (0.7 + 0.6 * rng_.uniform());
    } else if (satellites_ < g.satellitesNominal) {
        gpsReacquire_ -= dt;
        if (gpsReacquire_ <= 0 && rng_.uniform() < 3.0 * dt) ++satellites_;
    }
    gpsOut_.satellites = satellites_;
    const bool fix = satellites_ >= 5;

    // Latenza: il ricevitore riporta lo stato di latencyS fa.
    gpsHistory_.emplace_back(pos, vel);
    const size_t delaySteps = spec_.ideal ? 0 : static_cast<size_t>(g.latencyS / dt);
    while (gpsHistory_.size() > delaySteps + 1) gpsHistory_.pop_front();
    const auto& delayed = gpsHistory_.front();

    // Errore correlato (Gauss–Markov), amplificato da disturbo parziale e ambiente.
    const double sigmaScale = env.gpsAccuracyFactor * (1.0 + 3.0 * std::clamp(env.gpsJamming, 0.0, 1.0));
    const double a = std::exp(-dt / g.correlationTime), b = std::sqrt(1.0 - a * a);
    gpsErr_ = Vec3{gpsErr_.x * a + b * g.horizontalSigma * rng_.gaussian(), gpsErr_.y * a + b * g.horizontalSigma * rng_.gaussian(),
                   gpsErr_.z * a + b * g.verticalSigma * rng_.gaussian()};

    gpsTimer_ += dt;
    if (gpsTimer_ >= 1.0 / g.rateHz || spec_.ideal) {
        gpsTimer_ = 0;
        gpsOut_.fix = fix;
        if (fix) {
            const Vec3 spoof = env.gpsSpoofing ? env.gpsSpoofOffset : Vec3{};
            const Vec3 err = spec_.ideal ? Vec3{} : gpsErr_ * sigmaScale;
            const Vec3 velErr = spec_.ideal ? Vec3{} : rng_.gaussian3(g.velocityNoise * sigmaScale);
            gpsOut_.position = delayed.first + err + spoof;
            gpsOut_.velocity = delayed.second + velErr;
            gpsOut_.age = spec_.ideal ? 0 : g.latencyS;
            gpsOut_.fresh = true;
        }
    }
    if (!fix) gpsOut_.fix = false;
    return gpsOut_;
}

double SensorSuite::magHeading(double trueYaw, double totalCurrent, const SensorEnvironment& env) {
    double h = trueYaw + env.magneticAnomalyDeg * kDeg2Rad;
    if (!spec_.ideal) h += (spec_.mag.currentDeviationDegPerA * totalCurrent + rng_.gaussian() * spec_.mag.noiseDeg) * kDeg2Rad;
    return h;
}

}  // namespace mfm
