#include "mfm/control.hpp"

namespace mfm {

// Costanti di scala del firmware Betaflight: rendono i guadagni confrontabili con quelli reali.
static constexpr double kPTermScale = 0.032029;
static constexpr double kITermScale = 0.244381;
static constexpr double kDTermScale = 0.000529;
static constexpr double kFeedforwardScale = 0.013754;

double RatePid::update(const PidGains& g, const PidProfile& prof, double setpoint, double gyro, double dt,
                       double limit, bool allowIntegral, bool relaxAxis) {
    if (!primed_) { prevGyro_ = gyro; prevSetpoint_ = setpoint; primed_ = true; }
    const double error = setpoint - gyro;
    pTerm = g.p * kPTermScale * error;
    double iError = error;
    if (prof.itermRelax && relaxAxis) {
        const double setpointHpf = std::fabs(setpoint - relaxFilter_.apply(setpoint, prof.itermRelaxCutoffHz, dt));
        iError *= std::max(0.0, 1.0 - setpointHpf / prof.itermRelaxThresholdDps);
    }
    if (allowIntegral) iTerm = std::clamp(iTerm + g.i * kITermScale * iError * dt, -prof.iTermLimit, prof.iTermLimit);
    // D sulla misura (niente "calcio" sui cambi di setpoint), filtrato.
    const double gyroRate = -(gyro - prevGyro_) / dt;
    dTerm = g.d * kDTermScale * dFilter_.apply(gyroRate, prof.dtermLowpassHz, dt);
    // Feedforward come in Betaflight: (F/100)·scala·variazione del setpoint per secondo, smussato.
    fTerm = (g.f / 100.0) * kFeedforwardScale * ffFilter_.apply((setpoint - prevSetpoint_) / dt, 40.0, dt);
    prevGyro_ = gyro;
    prevSetpoint_ = setpoint;
    return std::clamp(pTerm + iTerm + dTerm + fTerm, -limit, limit);
}

void RatePid::reset() {
    pTerm = iTerm = dTerm = fTerm = 0;
    primed_ = false;
    dFilter_.reset();
    ffFilter_.reset();
    relaxFilter_.reset();
}

}  // namespace mfm
