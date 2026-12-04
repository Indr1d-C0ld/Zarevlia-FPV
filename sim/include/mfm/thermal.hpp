// Termica dei dispositivi di bordo (motori, ESC, VTX): un nodo termico per dispositivo con
// capacità termica, conduttanza verso l'aria che cresce con il flusso, soglie di avviso e di guasto.
#pragma once
#include <cmath>

namespace mfm {

struct ThermalSpec {
    double heatCapacity = 25;     // J/K
    double conductanceStill = 0.15;  // W/K in aria ferma
    double airflowGain = 0.7;     // conduttanza = still · (1 + gain · √v)
    double warnC = 100;           // soglia di avviso
    double limitC = 150;          // soglia di guasto
};

class ThermalNode {
public:
    ThermalNode() = default;
    explicit ThermalNode(const ThermalSpec& s, double startC = 20) : spec_(s), t_(startC) {}
    void setTemperature(double c) { t_ = c; }
    double temperature() const { return t_; }
    double conductance(double airflow) const { return spec_.conductanceStill * (1.0 + spec_.airflowGain * std::sqrt(std::fmax(airflow, 0.0))); }
    // Avanza di dt con potenza termica dissipata heatW, aria a ambientC con velocità airflow (m/s).
    void step(double heatW, double ambientC, double airflow, double dt) {
        lastHeat_ = heatW;
        t_ += (heatW - conductance(airflow) * (t_ - ambientC)) / spec_.heatCapacity * dt;
        if (!warned_ && t_ >= spec_.warnC) { warned_ = true; ++warnEvents_; }
        else if (warned_ && t_ < spec_.warnC - 5.0) warned_ = false;
        if (t_ >= spec_.limitC) failed_ = true;
        maxC_ = std::fmax(maxC_, t_);
    }
    bool overWarning() const { return t_ >= spec_.warnC; }
    bool failed() const { return failed_; }
    int warnEvents() const { return warnEvents_; }  // ingressi nella zona d'avviso (con isteresi di 5 °C)
    double maxTemperature() const { return maxC_; }
    double lastHeat() const { return lastHeat_; }
    const ThermalSpec& spec() const { return spec_; }

private:
    ThermalSpec spec_;
    double t_ = 20, maxC_ = -99, lastHeat_ = 0;
    bool warned_ = false, failed_ = false;
    int warnEvents_ = 0;
};

}  // namespace mfm
