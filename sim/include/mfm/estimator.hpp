// Stima dello stato a bordo: assetto (filtro di Mahony, come Betaflight), quota e posizione
// (filtri complementari accelerometro + barometro + GPS, con compensazione della latenza del GPS).
#pragma once
#include <deque>
#include "mfm/sensors.hpp"

namespace mfm {

struct EstimatorConfig {
    double kpAccArmed = 0.25;      // guadagno della correzione con l'accelerometro (Betaflight imu_dcm_kp 2500)
    double kpAccDisarmed = 2.5;    // più rapido a terra per allinearsi
    double accGate = 0.10;         // correzione sospesa se |a| si scosta da g più di questa frazione
    double kpMag = 0.15;
    double altOmega = 1.2, altDamping = 0.8;  // osservatore barometrico (rad/s)
    double altBiasGain = 0.02;
    double gpsPosGain = 0.15, gpsVelGain = 0.30, gpsPosToVel = 0.05;  // per campione GPS
    double gpsTimeout = 1.0;       // s senza campioni validi → posizione non affidabile
    double accLowpassHz = 15;      // l'accelerometro è filtrato prima della correzione d'assetto (vibrazioni)
    bool gpsAccelCompensation = true;  // sottrae l'accelerazione ricavata dal GPS (come INAV/ArduPilot)
    double gpsAccSmoothing = 0.5;      // peso per campione GPS del filtro sull'accelerazione
    double gpsAccDeadband = 0.4;       // m/s²: sotto questa soglia è considerata rumore
};

struct Estimate {
    Quat attitude;
    Vec3 position, velocity;
    bool positionValid = false;
    bool altitudeValid = true;
    double gpsInnovationM = 0;   // scarto orizzontale fra l'ultimo campione GPS e la posizione prevista
};

class StateEstimator {
public:
    explicit StateEstimator(const EstimatorConfig& c = {}) : cfg_(c) {}
    void reset(const Quat& q, const Vec3& pos, const Vec3& vel);
    const Estimate& update(const ImuReading& imu, double baroAltitude, bool baroValid, const GpsReading& gps,
                           double magHeadingRad, bool magValid, bool armed, double gpsLatency, double dt);
    const Estimate& estimate() const { return est_; }

private:
    EstimatorConfig cfg_;
    Estimate est_;
    double accBiasZ_ = 0;
    double sinceGps_ = 1e9;
    std::deque<std::pair<Vec3, Vec3>> history_;
    LowPass accFilter_[3];
    Vec3 gpsAcc_, prevGpsVel_;
    double sinceGpsVel_ = 1e9;
    bool havePrevGpsVel_ = false;
};

}  // namespace mfm
