#include "mfm/estimator.hpp"

namespace mfm {

void StateEstimator::reset(const Quat& q, const Vec3& pos, const Vec3& vel) {
    est_.attitude = q;
    est_.position = pos;
    est_.velocity = vel;
    est_.positionValid = false;
    accBiasZ_ = 0;
    sinceGps_ = 1e9;
    history_.clear();
    for (auto& f : accFilter_) f.reset();
    gpsAcc_ = {};
    havePrevGpsVel_ = false;
    sinceGpsVel_ = 1e9;
}

static double wrapPi(double a) {
    while (a > kPi) a -= 2 * kPi;
    while (a < -kPi) a += 2 * kPi;
    return a;
}

const Estimate& StateEstimator::update(const ImuReading& imu, double baroAlt, bool baroValid, const GpsReading& gps,
                                       double magHeading, bool magValid, bool armed, double gpsLatency, double dt) {
    // ---- Assetto (Mahony): integra il giroscopio, corregge verso la gravità misurata solo se |a| ≈ g.
    Quat& q = est_.attitude;
    Vec3 w = imu.gyroDps * kDeg2Rad;
    // Accelerazione lineare dal GPS (differenza delle velocità fra campioni, smussata): permette di
    // separare la gravità dalle accelerazioni di manovra.
    sinceGpsVel_ += dt;
    if (gps.fix && gps.fresh) {
        if (havePrevGpsVel_ && sinceGpsVel_ > 1e-3) gpsAcc_ += ((gps.velocity - prevGpsVel_) / sinceGpsVel_ - gpsAcc_) * cfg_.gpsAccSmoothing;
        prevGpsVel_ = gps.velocity;
        havePrevGpsVel_ = true;
        sinceGpsVel_ = 0;
    } else if (sinceGpsVel_ > cfg_.gpsTimeout) {
        gpsAcc_ = {};
        havePrevGpsVel_ = false;
    }
    Vec3 aF{accFilter_[0].apply(imu.accel.x, cfg_.accLowpassHz, dt), accFilter_[1].apply(imu.accel.y, cfg_.accLowpassHz, dt),
            accFilter_[2].apply(imu.accel.z, cfg_.accLowpassHz, dt)};
    if (cfg_.gpsAccelCompensation && est_.positionValid) {
        // Solo l'accelerazione di manovra oltre una piccola soglia (il resto è rumore).
        // Solo la componente orizzontale: la velocità verticale del GPS è troppo rumorosa.
        const Vec3 h{gpsAcc_.x, gpsAcc_.y, 0};
        const double m = h.norm(), dead = cfg_.gpsAccDeadband;
        if (m > dead) aF -= q.inverseRotate(h * ((m - dead) / m));
    }
    const double an = aF.norm();
    if (an > 1e-3) {
        const double dev = std::fabs(an / kGravity - 1.0);
        const double weight = std::clamp(1.0 - dev / cfg_.accGate, 0.0, 1.0);
        const Vec3 aMeas = aF / an;
        const Vec3 vEst = q.inverseRotate({0, 0, 1});  // direzione attesa della forza specifica a riposo
        const double kp = armed ? cfg_.kpAccArmed : cfg_.kpAccDisarmed;
        w += cross(aMeas, vEst) * (kp * weight);
    }
    if (magValid) {
        const double err = wrapPi(magHeading - q.yaw());
        w += q.inverseRotate({0, 0, err * cfg_.kpMag});
    }
    q.integrateBody(w, dt);

    // ---- Traslazione: accelerazione lineare stimata nel mondo.
    const Vec3 accWorld = q.rotate(imu.accel) - Vec3{0, 0, kGravity};
    est_.velocity += Vec3{accWorld.x, accWorld.y, accWorld.z - accBiasZ_} * dt;
    est_.position += est_.velocity * dt;

    // Quota: osservatore del secondo ordine sul barometro, con stima della deriva verticale dell'accelerometro.
    est_.altitudeValid = baroValid;
    if (baroValid) {
        const double err = baroAlt - est_.position.z;
        const double kz = 2.0 * cfg_.altDamping * cfg_.altOmega, kv = cfg_.altOmega * cfg_.altOmega;
        est_.position.z += kz * err * dt;
        est_.velocity.z += kv * err * dt;
        accBiasZ_ -= cfg_.altBiasGain * err * dt;
    }

    // Orizzontale: correzioni GPS confrontando il campione con la stima di "latenza" secondi fa.
    history_.emplace_back(est_.position, est_.velocity);
    const size_t delaySteps = static_cast<size_t>(gpsLatency / dt);
    while (history_.size() > delaySteps + 1) history_.pop_front();
    sinceGps_ += dt;
    if (gps.fix && gps.fresh) {
        const auto& past = history_.front();
        const Vec3 eP{gps.position.x - past.first.x, gps.position.y - past.first.y, 0};
        const Vec3 eV{gps.velocity.x - past.second.x, gps.velocity.y - past.second.y, 0};
        est_.gpsInnovationM = sinceGps_ > cfg_.gpsTimeout ? 0.0 : eP.norm();
        // Primo campione dopo un'assenza: si riallinea direttamente.
        const bool snap = sinceGps_ > cfg_.gpsTimeout;
        const double kp = snap ? 1.0 : cfg_.gpsPosGain, kv = snap ? 1.0 : cfg_.gpsVelGain;
        est_.position += eP * kp;
        est_.velocity += eV * kv + eP * (snap ? 0.0 : cfg_.gpsPosToVel);
        for (auto& h : history_) { h.first += eP * kp; h.second += eV * kv; }
        sinceGps_ = 0;
    }
    est_.positionValid = sinceGps_ < cfg_.gpsTimeout;
    return est_;
}

}  // namespace mfm
