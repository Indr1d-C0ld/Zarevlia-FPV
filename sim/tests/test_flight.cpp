// Test di volo a circuito chiuso sul preset di riferimento Vespra-7.
#include "test.hpp"
#include "mfm/presets.hpp"
#include "mfm/virtual_pilot.hpp"

using namespace mfm;

namespace {
constexpr double kDt = 0.001;

// Gas di hovering per bisezione: accelerazione verticale media nulla con assetto piano.
double findHoverThrottle(const DroneConfig& cfg, const Environment& env) {
    double lo = 0.1, hi = 0.95;
    for (int it = 0; it < 22; ++it) {
        const double t = 0.5 * (lo + hi);
        Drone d(cfg);
        d.reset({0, 0, 50});
        armDrone(d, env, kDt);
        VirtualPilot p;
        p.throttleOverride = t;
        for (int i = 0; i < 1500; ++i) d.step(p.command(d.telemetry(), kDt), env, kDt);
        const double v0 = d.telemetry().velocity.z;
        for (int i = 0; i < 500; ++i) d.step(p.command(d.telemetry(), kDt), env, kDt);
        const double acc = (d.telemetry().velocity.z - v0) / 0.5;
        (acc > 0 ? hi : lo) = t;
    }
    return 0.5 * (lo + hi);
}

Drone hoveringDrone(const DroneConfig& cfg, const Environment& env, double hoverThr, VirtualPilot& p, double seconds) {
    Drone d(cfg);
    d.reset({0, 0, 50});
    armDrone(d, env, kDt);
    p.baseThrottle = hoverThr;
    p.targetAltitude = 50;
    for (int i = 0; i < int(seconds / kDt); ++i) d.step(p.command(d.telemetry(), kDt), env, kDt);
    return d;
}
}  // namespace

TEST(armamento_solo_a_gas_basso) {
    Drone d(presets::vespra7(0.6));
    Environment env;
    PilotInput in;
    in.armSwitch = true;
    in.throttle = 0.5;
    d.step(in, env, kDt);
    CHECK(!d.telemetry().armed);
    in.armSwitch = false; d.step(in, env, kDt);
    in.armSwitch = true; in.throttle = 0.0; d.step(in, env, kDt);
    CHECK(d.telemetry().armed);
}

TEST(spinta_peso_e_gas_di_hovering) {
    Environment env;
    for (double payload : {0.0, 0.6}) {
        const DroneConfig cfg = presets::vespra7(payload);
        Drone d(cfg);
        const double tw = d.maxStaticThrust(1.225) / (d.totalMass() * kGravity);
        const double hover = findHoverThrottle(cfg, env);
        REPORT("%s: massa %.3f kg, spinta/peso %.2f, gas di hovering %.1f%%\n", cfg.name.c_str(), d.totalMass(), tw, hover * 100);
        if (payload > 0) { CHECK_RANGE(tw, 2.8, 6.0); CHECK_RANGE(hover, 0.28, 0.55); }
        else { CHECK_RANGE(tw, 4.0, 9.0); CHECK_RANGE(hover, 0.18, 0.45); }
    }
}

TEST(hovering_stabile_10_secondi) {
    Environment env;
    const DroneConfig cfg = presets::vespra7(0.6);
    VirtualPilot p;
    Drone d = hoveringDrone(cfg, env, findHoverThrottle(cfg, env), p, 10.0);
    const auto& t = d.telemetry();
    REPORT("dopo 10 s: quota %.2f m, vz %.3f m/s, rollio %.2f°, beccheggio %.2f°, corrente %.1f A\n", t.position.z, t.velocity.z, t.roll, t.pitch, t.batteryCurrent);
    CHECK_NEAR(t.position.z, 50, 1.0);
    CHECK_NEAR(t.velocity.z, 0, 0.3);
    CHECK_NEAR(t.roll, 0, 2.0);
    CHECK_NEAR(t.pitch, 0, 2.0);
    CHECK_RANGE(t.batteryCurrent, 12, 40);  // 7" da 2,1 kg: circa 4–7 g/W in hovering
}

TEST(risposta_al_gradino_di_rollio) {
    Environment env;
    const DroneConfig cfg = presets::vespra7(0.6);
    VirtualPilot p;
    const double hover = findHoverThrottle(cfg, env);
    Drone d = hoveringDrone(cfg, env, hover, p, 2.0);
    PilotInput in;
    in.armSwitch = true;
    in.throttle = hover;
    in.roll = 0.6;
    const double sp = applyRates(cfg.fc.rates.type, cfg.fc.rates.roll, 0.6);
    double t50 = -1, maxRate = 0, errSum = 0;
    int errN = 0;
    for (int i = 0; i < 400; ++i) {
        d.step(in, env, kDt);
        const double g = d.telemetry().gyroDps.x;
        maxRate = std::max(maxRate, g);
        if (t50 < 0 && g >= 0.5 * sp) t50 = (i + 1) * kDt;
        if (i >= 200) { errSum += std::fabs(g - sp); ++errN; }
    }
    const double meanErr = errSum / errN;
    REPORT("setpoint %.0f°/s: 50%% in %.0f ms, picco %.0f°/s, errore medio a regime %.1f°/s\n", sp, t50 * 1000, maxRate, meanErr);
    CHECK_RANGE(t50, 0.005, 0.08);
    CHECK(maxRate < 1.25 * sp);        // sovraelongazione contenuta
    CHECK(meanErr < 0.08 * sp);
}

TEST(risposta_in_imbardata) {
    Environment env;
    const DroneConfig cfg = presets::vespra7(0.6);
    VirtualPilot p;
    const double hover = findHoverThrottle(cfg, env);
    Drone d = hoveringDrone(cfg, env, hover, p, 2.0);
    p.yawStick = 0.5;
    for (int i = 0; i < 800; ++i) d.step(p.command(d.telemetry(), kDt), env, kDt);
    const double sp = -applyRates(cfg.fc.rates.type, cfg.fc.rates.yaw, 0.5);
    const double g = d.telemetry().gyroDps.z;
    REPORT("imbardata: richiesta %.0f°/s, ottenuta %.0f°/s\n", sp, g);
    CHECK_NEAR(g, sp, 0.15 * std::fabs(sp));
}

TEST(flip_completo_e_recupero) {
    Environment env;
    const DroneConfig cfg = presets::vespra7(0.0);
    VirtualPilot p;
    const double hover = findHoverThrottle(cfg, env);
    Drone d = hoveringDrone(cfg, env, hover, p, 2.0);
    PilotInput in;
    in.armSwitch = true;
    in.throttle = 0.25;
    in.roll = 1.0;
    double turned = 0;
    int steps = 0;
    while (turned < 340.0 && steps < 3000) {
        d.step(in, env, kDt);
        turned += d.telemetry().gyroDps.x * kDt;
        ++steps;
    }
    const double z0 = d.telemetry().position.z;
    p.integ = 0;
    p.targetAltitude = z0;
    for (int i = 0; i < 1500; ++i) d.step(p.command(d.telemetry(), kDt), env, kDt);
    const auto& t = d.telemetry();
    REPORT("flip in %.0f ms, dopo il recupero: inclinazione %.1f°, rollio %.1f°/s, quota persa %.1f m\n", steps * kDt * 1000, t.tilt, t.gyroDps.x, 50 - t.position.z);
    CHECK(steps < 1500);
    CHECK(t.tilt < 10.0);
    CHECK(std::fabs(t.gyroDps.x) < 30.0);
}

TEST(consumo_in_hovering_60_secondi) {
    Environment env;
    const DroneConfig cfg = presets::vespra7(0.6);
    VirtualPilot p;
    Drone d = hoveringDrone(cfg, env, findHoverThrottle(cfg, env), p, 60.0);
    const auto& b = d.battery().state();
    const double avgA = b.consumedMah * 3.6 / 60.0;
    const double estMinutes = cfg.battery.capacityAh() * 1000 * 0.85 / (avgA / 60.0 * 1000) ;
    REPORT("corrente media %.1f A, %.0f mAh in 60 s, cella %.2f V, autonomia stimata in hovering %.1f min (85%% della capacità)\n",
           avgA, b.consumedMah, d.battery().cellVoltage(), estMinutes);
    CHECK_RANGE(avgA, 12, 40);
    CHECK(d.battery().cellVoltage() > 3.5);
    CHECK_RANGE(estMinutes, 8, 30);
}

TEST(nessun_valore_non_numerico) {
    Environment env;
    env.windWorld = {6, -3, 0};
    Drone d(presets::vespra7(0.6));
    d.reset({0, 0, 30});
    armDrone(d, env, kDt);
    PilotInput in;
    in.armSwitch = true;
    for (int i = 0; i < 5000; ++i) {
        in.throttle = 0.5 + 0.5 * std::sin(i * 0.003);
        in.roll = std::sin(i * 0.011);
        in.pitch = std::cos(i * 0.007);
        in.yaw = std::sin(i * 0.005);
        d.step(in, env, kDt);
    }
    const auto& t = d.telemetry();
    CHECK(std::isfinite(t.position.x) && std::isfinite(t.velocity.z) && std::isfinite(t.batteryVoltage) && std::isfinite(t.roll));
}

TEST(sgancio_del_carico_alleggerisce_il_drone) {
    // In QUOTA con 0,6 kg di carico: allo sgancio la massa cala di 0,6 kg, il drone ha un sussulto verso l'alto e la
    // quota mantenuta lo riporta in hovering con meno gas.
    Environment env;
    Drone d(presets::vespra7(0.6));
    d.reset({0, 0, 50});
    armDrone(d, env, kDt);
    PilotInput in;
    in.armSwitch = true;
    in.mode = FlightMode::AltHold;
    in.throttle = 0.5;
    for (int i = 0; i < 6000; ++i) d.step(in, env, kDt);
    const double m0 = d.totalMass(), z0 = d.telemetry().position.z;
    double thr0 = 0;
    for (double c : d.telemetry().motorCommand) thr0 += c / 4;
    CHECK_NEAR(d.releasePayload(), 0.6, 1e-9);
    CHECK_NEAR(d.totalMass(), m0 - 0.6, 1e-6);
    CHECK(d.releasePayload() == 0.0);   // una volta sola
    double zMax = z0;
    for (int i = 0; i < 6000; ++i) { d.step(in, env, kDt); zMax = std::max(zMax, d.telemetry().position.z); }
    double thr1 = 0;
    for (double c : d.telemetry().motorCommand) thr1 += c / 4;
    REPORT("sgancio di 0,6 kg: massa %.2f → %.2f kg, sussulto di %.2f m, gas medio %.0f %% → %.0f %%, velocità verticale finale %.2f m/s\n", m0, d.totalMass(),
           zMax - z0, thr0 * 100, thr1 * 100, d.telemetry().velocity.z);
    CHECK(zMax - z0 > 0.02 && zMax - z0 < 3.0);
    CHECK(thr1 < thr0 - 0.03);
    CHECK(std::fabs(d.telemetry().velocity.z) < 0.3);
    CHECK(d.telemetry().tilt < 2.0);   // gradi: resta in piano
}
