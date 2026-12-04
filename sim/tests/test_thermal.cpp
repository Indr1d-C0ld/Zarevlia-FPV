// Test della fase 4: batteria con temperatura, isolamento e usura; termica di motori, ESC e VTX;
// brownout e limitatore di corrente.
#include "test.hpp"
#include "mfm/presets.hpp"
#include "mfm/virtual_pilot.hpp"

using namespace mfm;

namespace {
constexpr double kDt = 0.001;

// Hovering a 50 m con il pilota virtuale fino a 3,2 V per cella (o al tempo massimo); restituisce i minuti.
double hoverEndurance(DroneConfig c, double ambientC, double batteryC, double maxMinutes = 40) {
    Environment env;
    env.temperatureC = ambientC;
    Drone d(c);
    d.soakTemperature(ambientC, batteryC);
    d.resetInFlight({0, 0, 50});
    armDrone(d, env, kDt);
    VirtualPilot p;
    p.baseThrottle = 0.37;
    double t = 0;
    while (d.battery().cellVoltage() > 3.2 && t < maxMinutes * 60) { d.step(p.command(d.telemetry(), kDt), env, kDt); t += kDt; }
    return t / 60.0;
}

Drone hoveringDrone(DroneConfig c, Environment& env, double seconds) {
    Drone d(c);
    d.soakTemperature(env.temperatureC, env.temperatureC);
    d.resetInFlight({0, 0, 50});
    armDrone(d, env, kDt);
    VirtualPilot p;
    p.baseThrottle = 0.37;
    for (int i = 0; i < int(seconds / kDt); ++i) d.step(p.command(d.telemetry(), kDt), env, kDt);
    return d;
}

// Gas pieno in verticale per "seconds" partendo dall'hovering; restituisce la corrente media dell'ultimo secondo.
double punch(Drone& d, Environment& env, double seconds) {
    VirtualPilot full;
    full.throttleOverride = 1.0;
    double sum = 0;
    int n = 0;
    for (int i = 0; i < int(seconds / kDt); ++i) {
        d.step(full.command(d.telemetry(), kDt), env, kDt);
        if (i >= int((seconds - 1.0) / kDt)) { sum += d.telemetry().batteryCurrent; ++n; }
    }
    return n ? sum / n : 0;
}
}  // namespace

TEST(batteria_resistenza_e_capacita_col_freddo) {
    Battery b(presets::celdra6s2p());
    b.setTemperature(25);
    const double r25 = b.cellResistance(), c25 = b.capacityFactor();
    b.setTemperature(-15);
    const double rCold = b.cellResistance(), cCold = b.capacityFactor();
    b.setTemperature(45);
    const double rHot = b.cellResistance();
    REPORT("R0 cella: 25 °C %.1f mΩ, −15 °C %.1f mΩ (×%.1f), 45 °C %.1f mΩ; capacità disponibile a −15 °C %.0f%%\n",
           r25 * 1000, rCold * 1000, rCold / r25, rHot * 1000, cCold / c25 * 100);
    CHECK_RANGE(rCold / r25, 2.8, 4.5);
    CHECK(rHot < r25);
    CHECK_RANGE(cCold, 0.70, 0.82);
}

TEST(autonomia_col_freddo_e_preriscaldo) {
    DroneConfig warm = presets::vespra7(0.6);
    DroneConfig insulated = warm;
    insulated.battery.insulation = insulation(InsulationType::Polyethylene);
    // Calo di tensione a inizio volo: è l'effetto del freddo che il pilota vede subito.
    auto sagAfter30s = [](DroneConfig c, double amb, double bat, double& tempAfter) {
        Environment env;
        env.temperatureC = amb;
        Drone d(c);
        d.soakTemperature(amb, bat);
        d.resetInFlight({0, 0, 50});
        armDrone(d, env, kDt);
        VirtualPilot p;
        p.baseThrottle = 0.37;
        for (int i = 0; i < 30000; ++i) d.step(p.command(d.telemetry(), kDt), env, kDt);
        tempAfter = d.telemetry().batteryTempC;
        return d.battery().cellVoltage();
    };
    double tW, tC;
    const double vWarm = sagAfter30s(warm, 20, 20, tW), vCold = sagAfter30s(warm, -15, -15, tC);
    const double tWarm = hoverEndurance(warm, 20, 20);
    const double tCold = hoverEndurance(warm, -15, -15);
    const double tPre = hoverEndurance(insulated, -15, 30);
    REPORT("dopo 30 s di hovering: cella a 20 °C %.2f V, a −15 °C %.2f V (pacco già salito a %.1f °C)\n", vWarm, vCold, tC);
    REPORT("autonomia in hovering: 20 °C %.1f min; −15 °C fredda %.1f min; −15 °C preriscaldata a 30 °C e isolata %.1f min\n",
           tWarm, tCold, tPre);
    CHECK(vWarm - vCold > 0.15);
    CHECK(tC > -15 + 1);          // il pacco freddo si scalda da solo in volo
    CHECK(tCold < tWarm);
    CHECK(tPre > tCold);
}

TEST(isolamento_rallenta_il_raffreddamento) {
    BatterySpec bare = presets::celdra6s2p(), insul = bare;
    insul.insulation = insulation(InsulationType::Polyethylene);
    Battery a(bare), b(insul);
    a.setTemperature(30);
    b.setTemperature(30);
    for (int i = 0; i < 600; ++i) { a.step(0, 1.0, -15, 0); b.step(0, 1.0, -15, 0); }
    const double stillA = a.state().temperatureC, stillB = b.state().temperatureC;
    a.setTemperature(30);
    b.setTemperature(30);
    for (int i = 0; i < 600; ++i) { a.step(0, 1.0, -15, 10); b.step(0, 1.0, -15, 10); }  // aria a 10 m/s, come in volo
    REPORT("pacco da 30 °C dopo 10 min a −15 °C: aria ferma nudo %.1f / isolato %.1f °C; aria a 10 m/s nudo %.1f / isolato %.1f °C\n",
           stillA, stillB, a.state().temperatureC, b.state().temperatureC);
    CHECK(stillB > stillA);                                     // in aria ferma conta poco
    CHECK(b.state().temperatureC > a.state().temperatureC + 10);  // in volo conta molto
}

TEST(riscaldamento_in_volo_e_a_gas_pieno) {
    Environment env;
    env.temperatureC = 15;
    Drone d = hoveringDrone(presets::vespra7(0.6), env, 120);
    const double motorHover = d.telemetry().motorTempC[0], escHover = d.telemetry().escTempC, batHover = d.telemetry().batteryTempC;
    punch(d, env, 6.0);
    const auto& t = d.telemetry();
    REPORT("dopo 120 s di hovering: motore %.0f °C, ESC %.0f °C, batteria %.1f °C; dopo 6 s a gas pieno: %.0f / %.0f / %.1f °C\n",
           motorHover, escHover, batHover, t.motorTempC[0], t.escTempC, t.batteryTempC);
    CHECK_RANGE(motorHover, 30, 80);
    CHECK(t.motorTempC[0] > motorHover + 10);
    CHECK(t.escTempC > escHover + 5);
    CHECK(t.batteryTempC > batHover + 2);
}

TEST(vtx_si_surriscalda_a_terra) {
    Environment env;
    env.temperatureC = 20;
    DroneConfig c = presets::vespra7(0.6);
    c.vtxPowerW = 1.0;
    Drone ground(c);
    ground.soakTemperature(20, 20);
    for (int i = 0; i < 400000; ++i) ground.step(PilotInput{}, env, kDt);  // 400 s acceso a terra, disarmato
    Drone air = hoveringDrone(c, env, 300);
    REPORT("VTX da 1 W: a terra dopo 400 s %.0f °C (potenza ridotta al %.0f%%); in hovering dopo 300 s %.0f °C\n",
           ground.telemetry().vtxTempC, ground.telemetry().vtxPowerFactor * 100, air.telemetry().vtxTempC);
    CHECK(ground.telemetry().vtxTempC > 85);
    CHECK(ground.telemetry().vtxPowerFactor < 1.0);
    CHECK(air.telemetry().vtxTempC < 70);
}

TEST(limitatore_di_corrente) {
    Environment env;
    Drone free = hoveringDrone(presets::vespra7(0.6), env, 3);
    const double iFree = punch(free, env, 3.0);
    DroneConfig c = presets::vespra7(0.6);
    c.fc.currentLimitA = 70;
    Drone lim = hoveringDrone(c, env, 3);
    const double iLim = punch(lim, env, 3.0);
    REPORT("gas pieno in salita: senza limite %.0f A; con limite a 70 A %.0f A (scala %.2f)\n", iFree, iLim, lim.telemetry().currentLimitScale);
    CHECK(iFree > 95);
    CHECK_RANGE(iLim, 60, 80);
}

TEST(brownout_al_decollo_col_freddo) {
    // Pacco usurato e gelato, gas spalancato da terra: con i motori quasi fermi non c'è forza
    // controelettromotrice a sostenere il bus, la tensione crolla e il controllore si riavvia.
    auto takeoff = [](double limitA, double rampSeconds, double& minCell) {
        Environment env;
        env.temperatureC = -25;
        DroneConfig c = presets::vespra7(0.6);
        c.fc.currentLimitA = limitA;
        Drone d(c);
        d.battery().setHealth({200, 0.10, 1.5, false});
        d.soakTemperature(-25, -25);
        armDrone(d, env, kDt);
        VirtualPilot p;
        for (int i = 0; i < 2000; ++i) {
            const double t = i * kDt;
            p.throttleOverride = rampSeconds > 0 ? std::min(1.0, t / rampSeconds) : 1.0;
            d.step(p.command(d.telemetry(), kDt), env, kDt);
        }
        minCell = d.battery().state().minCellVoltage;
        return d;
    };
    double minHard, minSoft;
    Drone hard = takeoff(0, 0, minHard);
    Drone soft = takeoff(40, 0.5, minSoft);
    REPORT("−25 °C, pacco usurato: gas spalancato → brownout=%d (cella min %.2f V); limite 40 A e gas in 0,5 s → brownout=%d, quota %.1f m (cella min %.2f V)\n",
           hard.telemetry().brownout, minHard, soft.telemetry().brownout, soft.telemetry().position.z, minSoft);
    CHECK(hard.telemetry().brownout && !hard.telemetry().armed);
    CHECK(!soft.telemetry().brownout && soft.telemetry().armed);
    CHECK(soft.telemetry().position.z > 1.0);
}

TEST(usura_della_batteria) {
    Battery deep(presets::celdra6s2p()), shallow(presets::celdra6s2p());
    deep.setTemperature(25);
    shallow.setTemperature(25);
    while (deep.cellVoltage() > 2.95) deep.step(9.0, 1.0, 25, 0);
    for (int i = 0; i < 1200; ++i) shallow.step(9.0, 1.0, 25, 0);  // circa un terzo della capacità
    const double cyclesDeep = deep.state().consumedMah / 9000.0, cyclesShallow = shallow.state().consumedMah / 9000.0;
    const BatteryHealth hd = deep.endFlight(), hs = shallow.endFlight();
    const double perCycleDeep = hd.capacityFade / cyclesDeep, perCycleShallow = hs.capacityFade / cyclesShallow;
    REPORT("perdita di capacità per ciclo: scarica profonda %.3f%%, parziale %.3f%%; resistenza ×%.4f\n",
           perCycleDeep * 100, perCycleShallow * 100, hd.resistanceGrowth);
    CHECK(perCycleDeep > 2.5 * perCycleShallow);
    CHECK(hd.resistanceGrowth > 1.0);
    // Una batteria usurata dura meno.
    Battery fresh(presets::celdra6s2p()), worn(presets::celdra6s2p());
    worn.setHealth({300, 0.15, 1.4, false});
    fresh.setTemperature(25);
    worn.setTemperature(25);
    while (fresh.cellVoltage() > 3.2) fresh.step(18.0, 1.0, 25, 0);
    while (worn.cellVoltage() > 3.2) worn.step(18.0, 1.0, 25, 0);
    REPORT("a 2C fino a 3,2 V: nuova %.0f mAh, usurata (−15%%, R ×1,4) %.0f mAh\n", fresh.state().consumedMah, worn.state().consumedMah);
    CHECK(worn.state().consumedMah < 0.85 * fresh.state().consumedMah);
}

TEST(danno_termico_della_batteria) {
    Battery b(presets::celdra6s2p());
    b.setTemperature(78);
    for (int i = 0; i < 20000; ++i) b.step(200, 0.001, 30, 0);
    CHECK(b.health().damaged);
    const BatteryHealth h = b.endFlight();
    REPORT("dopo il surriscaldamento oltre 80 °C: capacità persa %.1f%%, resistenza ×%.2f\n", h.capacityFade * 100, h.resistanceGrowth);
    CHECK(h.capacityFade >= 0.10);
}

TEST(motore_bruciato) {
    Environment env;
    DroneConfig c = presets::vespra7(0.6);
    c.motor.thermal.limitC = 65;  // limite basso per provocare il guasto: in hovering ~52 °C, a gas pieno oltre 65
    Drone d = hoveringDrone(c, env, 120);
    punch(d, env, 8.0);
    bool anyFailed = false;
    for (bool f : d.telemetry().motorFailed) anyFailed |= f;
    REPORT("motore oltre il limite termico: guasto=%d, giri del motore 0: %.0f rpm\n", anyFailed, d.telemetry().motorRpm[0]);
    CHECK(anyFailed);
}
