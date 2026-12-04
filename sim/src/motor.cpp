#include "mfm/powertrain.hpp"

namespace mfm {

void Motor::step(double appliedVoltage, double loadTorque, double loadInertia, double dt) {
    const double k = kt();  // costante di coppia = costante di forza controelettromotrice (SI)
    st_.voltage = appliedVoltage;
    // Corrente dalla legge di Ohm sugli avvolgimenti: V = R·I + k·ω (ω con segno: rotazione inversa ammessa).
    const double i = std::clamp((appliedVoltage - k * st_.omega) / resistance(), -spec_.maxCurrent, spec_.maxCurrent);
    st_.current = i;
    // Attrito con segno "morbido" per evitare oscillazioni attorno a ω = 0.
    const double friction = k * noLoad() * std::tanh(st_.omega / 20.0) + spec_.viscousFriction * st_.omega;
    const double inertia = spec_.rotorInertia + loadInertia;
    const double prev = st_.omega;
    st_.omega += (k * i - friction - loadTorque) / inertia * dt;
    // Senza tensione il rotore si ferma, non inverte da solo.
    if (std::fabs(appliedVoltage) < 1e-9 && prev * st_.omega < 0) st_.omega = 0;
}

void Motor::freewheel(double loadTorque, double loadInertia, double dt) {
    st_.voltage = 0;
    st_.current = 0;
    const double k = kt();
    const double friction = k * noLoad() * std::tanh(st_.omega / 20.0) + spec_.viscousFriction * st_.omega;
    const double prev = st_.omega;
    st_.omega -= (friction + loadTorque) / (spec_.rotorInertia + loadInertia) * dt;
    if (prev * st_.omega < 0) st_.omega = 0;
}

}  // namespace mfm
