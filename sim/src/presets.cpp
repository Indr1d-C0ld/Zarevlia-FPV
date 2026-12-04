#include "mfm/presets.hpp"

namespace mfm::presets {

MotorSpec halvoH2807_1300() {
    MotorSpec m;
    m.name = "Halvo Dynamics H2807 1300KV";
    m.kv = 1300;
    m.resistance = 0.045;
    m.noLoadCurrent = 1.2;
    m.rotorInertia = 6.0e-6;  // campana ~20 g, raggio ~17 mm
    m.maxCurrent = 55;
    m.mass = 0.048;
    return m;
}

PropellerSpec ferrolume7040x3() {
    PropellerSpec p;
    p.name = "Ferrolume F7040-3";
    p.diameter = 7 * 0.0254;
    p.pitch = 4 * 0.0254;
    p.blades = 3;
    p.ctStatic = 0.105;
    p.cpStatic = 0.050;
    p.mass = 0.010;
    // Le pale concentrano la massa verso il mozzo: circa metà dell'inerzia di un'asta uniforme.
    p.inertia = p.mass * p.diameter * p.diameter / 24.0;
    return p;
}

CellSpec celdraC45() {
    CellSpec c;
    c.name = "Celdra Power C45 (21700)";
    c.chemistry = Chemistry::LiIon;
    c.capacityAh = 4.5;
    c.r0 = 0.012;
    c.r1 = 0.008;
    c.c1 = 3000;
    c.minVoltage = 2.7;
    c.maxVoltage = 4.2;
    c.mass = 0.068;
    c.maxContinuousA = 45;
    return c;
}

BatterySpec celdra6s2p() {
    BatterySpec b;
    b.name = "Celdra 6S2P C45";
    b.cell = celdraC45();
    b.series = 6;
    b.parallel = 2;
    b.connectorResistance = 0.0015;
    b.extraMass = 0.04;
    return b;
}

std::vector<MotorGeometry> quadX(double h) {
    const double a = h / std::sqrt(2.0);
    // Diagonali con lo stesso verso: anteriore destro e posteriore sinistro antiorari.
    return {{{a, -a, 0}, +1}, {{a, a, 0}, -1}, {{-a, -a, 0}, -1}, {{-a, a, 0}, +1}};
}

DroneConfig vespra7(double payloadKg) {
    DroneConfig c;
    c.name = payloadKg > 0 ? "Vespra-7 (carico)" : "Vespra-7 (addestramento)";
    c.motorLayout = quadX(0.150);
    c.motor = halvoH2807_1300();
    c.propeller = ferrolume7040x3();
    c.battery = celdra6s2p();
    c.frameMass = 0.30;
    c.electronicsMass = 0.12;
    c.payloadMass = payloadKg;
    // Con carico appeso servono gambe più lunghe del carico, altrimenti il drone appoggia sul carico e si ribalta.
    c.legLength = payloadKg > 0 ? 0.17 : 0.015;
    c.aero.area = {0.035, 0.035, 0.070};
    c.aero.cd = {1.0, 1.0, 1.1};
    if (payloadKg > 0) c.aero.area = c.aero.area + Vec3{0.012, 0.012, 0.006};
    // Taratura per questo 7" (trovata con il banco prova: picco ≤ +12% su movimento reale dello stick).
    c.fc.pid.roll = {45, 80, 40, 120};
    c.fc.pid.pitch = {47, 84, 42, 125};
    c.fc.pid.yaw = {45, 80, 0, 120};
    c.fc.rates.type = RatesType::Betaflight;
    c.fc.rates.roll = {1.0, 0.7, 0.0, 70, 670};
    c.fc.rates.pitch = {1.0, 0.7, 0.0, 70, 670};
    c.fc.rates.yaw = {1.0, 0.6, 0.0, 70, 500};
    return c;
}

DroneConfig vespraF(double payloadKg, double spoolMassKg) {
    DroneConfig c = vespra7(payloadKg);
    c.name = "Vespra-F";
    c.spoolMass = spoolMassKg;
    c.vtxPowerW = 0;  // il video passa nella fibra
    return c;
}

}  // namespace mfm::presets
