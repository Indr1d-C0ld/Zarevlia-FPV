#include "mfm/powertrain.hpp"

namespace mfm {

double ocvCell(Chemistry c, double soc) {
    // Curve tipiche (25 °C). Li-ion 21700 ad alta corrente; LiPo standard.
    static const double s[] = {0.00, 0.05, 0.10, 0.20, 0.30, 0.40, 0.50, 0.60, 0.70, 0.80, 0.90, 1.00};
    static const double liion[] = {2.80, 3.20, 3.36, 3.50, 3.58, 3.65, 3.72, 3.80, 3.88, 3.97, 4.07, 4.18};
    static const double lipo[] = {3.30, 3.55, 3.65, 3.72, 3.76, 3.80, 3.84, 3.88, 3.94, 4.02, 4.10, 4.20};
    return c == Chemistry::LiIon ? interp(s, liion, soc) : interp(s, lipo, soc);
}

double capacityTemperatureFactor(Chemistry c, double t) {
    static const double temps[] = {-30, -20, -10, 0, 10, 25, 45};
    static const double liion[] = {0.55, 0.70, 0.82, 0.91, 0.96, 1.00, 1.02};
    static const double lipo[] = {0.60, 0.75, 0.86, 0.93, 0.97, 1.00, 1.01};
    return c == Chemistry::LiIon ? interp(temps, liion, t) : interp(temps, lipo, t);
}

double convectionCoefficient(double v) {
    // Convezione naturale (~5 W/m²K) più forzata, crescente con la velocità dell'aria.
    return 5.0 + 7.5 * std::pow(std::max(v, 0.0), 0.75);
}

InsulationSpec insulation(InsulationType t) {
    switch (t) {
    case InsulationType::FabricTape: return {t, 0.19, 0.0002, 1};
    case InsulationType::Polyethylene: return {t, 0.035, 0.003, 1};
    case InsulationType::Reflective: return {t, 0.03, 0.001, 1};
    default: return {};
    }
}

Battery::Battery(const BatterySpec& s) : spec_(s) { setSoc(1.0); }

double Battery::capacityFactor() const {
    return capacityTemperatureFactor(spec_.cell.chemistry, st_.temperatureC) * (1.0 - health_.capacityFade);
}

double Battery::cellResistance() const {
    const double tk = st_.temperatureC + 273.15;
    return spec_.cell.r0 * std::exp(spec_.cell.arrheniusB * (1.0 / tk - 1.0 / 298.15)) * health_.resistanceGrowth;
}

double Battery::openCircuitCellVoltage() const {
    // Il freddo rende indisponibile parte della carica: la cella "sembra" più scarica (effetto reversibile).
    // Con fattore f < 1 l'ultima frazione (1 − f) di carica non è raggiungibile: SoC efficace = (SoC − (1 − f)) / f.
    const double f = std::min(1.0, capacityTemperatureFactor(spec_.cell.chemistry, st_.temperatureC));
    const double socEff = std::clamp((st_.soc - (1.0 - f)) / f, 0.0, 1.0);
    return ocvCell(spec_.cell.chemistry, socEff);
}

void Battery::setSoc(double soc) {
    st_.soc = std::clamp(soc, 0.0, 1.0);
    st_.vPolarization = 0;
    st_.voltage = openCircuitCellVoltage() * spec_.series;
}

void Battery::setTemperature(double c) {
    st_.temperatureC = c;
    st_.voltage = openCircuitCellVoltage() * spec_.series;
}

void Battery::step(double packCurrent, double dt, double ambientC, double airspeed) {
    const CellSpec& c = spec_.cell;
    const int cells = spec_.series * spec_.parallel;
    const double iCell = packCurrent / spec_.parallel;
    st_.current = packCurrent;
    const double capacityAs = c.capacityAh * (1.0 - health_.capacityFade) * 3600.0;
    st_.soc = std::clamp(st_.soc - iCell * dt / capacityAs, 0.0, 1.0);

    // Resistenze dipendenti da temperatura (Arrhenius) e usura.
    const double tk = st_.temperatureC + 273.15;
    const double rMult = std::exp(c.arrheniusB * (1.0 / tk - 1.0 / 298.15)) * health_.resistanceGrowth;
    const double r0 = c.r0 * rMult, r1 = c.r1 * rMult;
    st_.vPolarization += (iCell / c.c1 - st_.vPolarization / (r1 * c.c1)) * dt;
    const double vCell = openCircuitCellVoltage() - iCell * r0 - st_.vPolarization;
    st_.voltage = std::max(0.0, vCell * spec_.series - packCurrent * spec_.connectorResistance);

    // Termica: calore da perdite resistive e di polarizzazione, scambio convettivo attraverso l'isolamento.
    st_.heatW = (iCell * iCell * r0 + iCell * st_.vPolarization) * cells + packCurrent * packCurrent * spec_.connectorResistance;
    const Vec3& s = spec_.size;
    const double area = 2.0 * (s.x * s.y + s.y * s.z + s.x * s.z) * spec_.exposedFraction;
    const InsulationSpec& ins = spec_.insulation;
    double rth = 1.0 / (convectionCoefficient(airspeed) * area);
    if (ins.layers > 0 && ins.conductivity > 0) rth += ins.layers * ins.thickness / (ins.conductivity * area);
    st_.coolW = (st_.temperatureC - ambientC) / rth;
    const double heatCapacity = cells * c.mass * c.specificHeat + spec_.extraMass * 900.0;
    st_.temperatureC += (st_.heatW - st_.coolW) / heatCapacity * dt;

    st_.consumedMah += packCurrent * dt / 3.6;
    st_.consumedWh += packCurrent * st_.voltage * dt / 3600.0;
    st_.minCellVoltage = std::min(st_.minCellVoltage, cellVoltage());
    st_.maxCurrent = std::max(st_.maxCurrent, packCurrent);
    st_.maxTemperatureC = std::max(st_.maxTemperatureC, st_.temperatureC);
    if (st_.temperatureC > c.safeMaxC) st_.timeOverSafeTemp += dt;
    if (st_.temperatureC > c.damageC) health_.damaged = true;
}

BatteryHealth Battery::endFlight() {
    const double cycles = st_.consumedMah / 1000.0 / spec_.capacityAh();
    double stress = 1.0;
    if (st_.minCellVoltage < 3.0) stress *= 3.0;          // scarica profonda
    else if (st_.minCellVoltage < 3.3) stress *= 1.5;
    if (st_.maxTemperatureC > 45) stress *= 1.0 + (st_.maxTemperatureC - 45.0) / 15.0;  // calore
    if (st_.maxCurrent / spec_.capacityAh() > 10) stress *= 1.5;                           // correnti molto alte
    const bool wasDamaged = health_.damaged;
    const double fade = std::max(0.0, cycles) * 0.0004 * stress;  // circa 0,04% per ciclo in condizioni ideali
    health_.cycles += std::max(0.0, cycles);
    health_.capacityFade = std::min(0.4, health_.capacityFade + fade);
    health_.resistanceGrowth += fade * 2.5;
    if (wasDamaged && st_.timeOverSafeTemp > 0) {  // danno termico: perdita di capacità permanente
        health_.capacityFade = std::min(0.4, health_.capacityFade + 0.10);
        health_.resistanceGrowth += 0.5;
    }
    st_.consumedMah = st_.consumedWh = 0;
    st_.minCellVoltage = 99;
    st_.maxCurrent = 0;
    st_.maxTemperatureC = -99;
    st_.timeOverSafeTemp = 0;
    return health_;
}

}  // namespace mfm
