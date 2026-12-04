// Banco prova virtuale: caratterizza un preset e registra un volo dimostrativo in formato blackbox.
// Uso: mfm_bench [cartella_output]
#include <cstdio>
#include <string>
#include "mfm/blackbox.hpp"
#include "mfm/presets.hpp"
#include "mfm/virtual_pilot.hpp"

using namespace mfm;
static constexpr double kDt = 0.001;

static double hoverThrottle(const DroneConfig& cfg, const Environment& env) {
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
        ((d.telemetry().velocity.z - v0) > 0 ? hi : lo) = t;
    }
    return 0.5 * (lo + hi);
}

static void characterize(const DroneConfig& cfg, const Environment& env, const char* label) {
    Drone d(cfg);
    const auto& mp = d.body().massProperties();
    const double rho = airDensity(env.altitudeMsl, env.temperatureC);
    const double hover = hoverThrottle(cfg, env);

    // Autonomia in hovering fino a 3,2 V per cella sotto carico (drone e batteria alla temperatura ambiente).
    Drone h(cfg);
    h.soakTemperature(env.temperatureC, env.temperatureC);
    h.resetInFlight({0, 0, 50});
    armDrone(h, env, kDt);
    VirtualPilot p;
    p.baseThrottle = hover;
    double t = 0, hoverAmps = 0;
    while (h.battery().cellVoltage() > 3.2 && t < 3600) {
        h.step(p.command(h.telemetry(), kDt), env, kDt);
        t += kDt;
        if (t > 10 && t <= 20) hoverAmps += h.telemetry().batteryCurrent * kDt / 10.0;
    }
    // Salita verticale a gas pieno per 4 s.
    Drone c(cfg);
    c.soakTemperature(env.temperatureC, env.temperatureC);
    c.resetInFlight({0, 0, 50});
    armDrone(c, env, kDt);
    VirtualPilot full;
    full.throttleOverride = 1.0;
    for (int i = 0; i < 4000; ++i) c.step(full.command(c.telemetry(), kDt), env, kDt);

    std::printf("\n== %s — %s (%.0f °C) ==\n", cfg.name.c_str(), label, env.temperatureC);
    std::printf("  massa al decollo          %8.3f kg\n", mp.mass);
    std::printf("  inerzia Ixx/Iyy/Izz       %8.5f / %.5f / %.5f kg·m²\n", mp.inertia.m[0][0], mp.inertia.m[1][1], mp.inertia.m[2][2]);
    std::printf("  spinta statica massima    %8.1f N  (spinta/peso %.2f)\n", d.maxStaticThrust(rho), d.maxStaticThrust(rho) / (mp.mass * kGravity));
    std::printf("  gas di hovering           %8.1f %%\n", hover * 100);
    std::printf("  corrente di hovering      %8.1f A\n", hoverAmps);
    std::printf("  autonomia in hovering     %8.1f min (fino a 3,2 V/cella, %.0f mAh)\n", t / 60.0, h.battery().state().consumedMah);
    std::printf("  temperature a fine hovering batteria %.0f °C, motore %.0f °C, ESC %.0f °C, VTX %.0f °C\n",
                h.telemetry().batteryTempC, h.telemetry().motorTempC[0], h.telemetry().escTempC, h.telemetry().vtxTempC);
    std::printf("  velocità di salita (4 s)  %8.1f m/s, corrente di picco %.0f A, cella min %.2f V, motore %.0f °C\n",
                c.telemetry().velocity.z, c.battery().state().maxCurrent, c.battery().state().minCellVoltage, c.telemetry().motorTempC[0]);
}

static void demoFlight(const DroneConfig& cfg, const Environment& env, const std::string& path) {
    Drone d(cfg);
    Blackbox bb(2);  // 500 Hz
    armDrone(d, env, kDt);
    VirtualPilot p;
    p.baseThrottle = hoverThrottle(cfg, env);
    p.targetAltitude = 5;
    auto run = [&](double seconds, auto&& inputFn) {
        for (int i = 0; i < int(seconds / kDt); ++i) { d.step(inputFn(), env, kDt); bb.record(d.telemetry()); }
    };
    run(4.0, [&] { return p.command(d.telemetry(), kDt); });                       // decollo e hovering a 5 m
    run(0.6, [&] { PilotInput in = p.command(d.telemetry(), kDt); in.roll = 1.0; in.throttle = 0.3; return in; });  // flip
    run(3.0, [&] { return p.command(d.telemetry(), kDt); });                       // recupero
    p.targetPitchDeg = 25;
    run(4.0, [&] { return p.command(d.telemetry(), kDt); });                       // avanti
    p.targetPitchDeg = 0;
    run(3.0, [&] { return p.command(d.telemetry(), kDt); });
    bb.writeCsv(path);
    std::printf("\n  volo dimostrativo: %zu campioni scritti in %s\n", bb.size(), path.c_str());
}

int main(int argc, char** argv) {
    const std::string out = argc > 1 ? argv[1] : ".";
    Environment mild;
    Environment cold;
    cold.temperatureC = -15;
    characterize(presets::vespra7(0.0), mild, "addestramento");
    characterize(presets::vespra7(0.6), mild, "con carico 0,6 kg");
    characterize(presets::vespra7(0.6), cold, "con carico 0,6 kg");
    demoFlight(presets::vespra7(0.6), mild, out + "/blackbox_vespra7.csv");
    return 0;
}
