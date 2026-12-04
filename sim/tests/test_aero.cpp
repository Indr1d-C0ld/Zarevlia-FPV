// Test della fase 3: rotore con velocità indotta, portanza traslazionale, anello vorticoso, campo di vento.
#include "test.hpp"
#include "mfm/presets.hpp"
#include "mfm/virtual_pilot.hpp"

using namespace mfm;

namespace {
constexpr double kDt = 0.001;

RotorOutput settle(const PropellerSpec& p, const RotorAeroSpec& a, double n, double Va, double Vt, RotorState& st, int steps = 200) {
    RotorOutput o;
    for (int i = 0; i < steps; ++i) o = rotorForces(p, a, n, Va, Vt, 1.225, st, kDt);
    return o;
}

struct Stats { double mean = 0, stdev = 0, max = -1e9; };
template <class F> Stats sample(int n, F&& f) {
    double s = 0, s2 = 0, mx = -1e9;
    for (int i = 0; i < n; ++i) { const double v = f(); s += v; s2 += v * v; mx = std::max(mx, v); }
    Stats r; r.mean = s / n; r.stdev = std::sqrt(std::max(0.0, s2 / n - r.mean * r.mean)); r.max = mx;
    return r;
}
}  // namespace

TEST(rotore_coerente_a_punto_fisso) {
    const PropellerSpec p = presets::ferrolume7040x3();
    RotorAeroSpec a;
    RotorState st;
    const RotorOutput r = settle(p, a, 200, 0, 0, st);
    const PropellerOutput q = propellerForces(p, 200, 0, 1.225);
    REPORT("200 giri/s: spinta %.3f N (modello statico %.3f), coppia %.4f N·m (%.4f), v_i %.2f m/s\n", r.thrust, q.thrust, r.torque, q.torque, r.inducedVelocity);
    CHECK_NEAR(r.thrust, q.thrust, 0.005 * q.thrust);
    CHECK_NEAR(r.torque, q.torque, 0.005 * q.torque);
}

TEST(portanza_traslazionale) {
    const PropellerSpec p = presets::ferrolume7040x3();
    RotorAeroSpec a;
    RotorState s0, s10, sc;
    const RotorOutput h = settle(p, a, 200, 0, 0, s0);
    const RotorOutput f = settle(p, a, 200, 0, 10, s10);
    const RotorOutput c = settle(p, a, 200, 5, 0, sc);
    REPORT("a giri costanti: hovering %.2f N / %.4f N·m; traslato 10 m/s %.2f N / %.4f N·m; salita 5 m/s %.2f N\n",
           h.thrust, h.torque, f.thrust, f.torque, c.thrust);
    CHECK(f.thrust > 1.05 * h.thrust);   // più spinta in volo traslato
    CHECK(f.torque < h.torque);          // con meno potenza indotta
    CHECK(c.thrust < h.thrust);          // in salita l'afflusso riduce la spinta
}

TEST(anello_vorticoso_in_discesa_verticale) {
    const PropellerSpec p = presets::ferrolume7040x3();
    RotorAeroSpec a;
    RotorState s;
    const RotorOutput h = settle(p, a, 200, 0, 0, s);
    const double vh = h.hoverInducedVelocity;
    RotorState sv, se;
    settle(p, a, 200, -0.75 * vh, 0, sv);
    settle(p, a, 200, -0.75 * vh, 1.5 * vh, se);
    const Stats vert = sample(3000, [&] { return rotorForces(p, a, 200, -0.75 * vh, 0, 1.225, sv, kDt).thrust; });
    const Stats edge = sample(3000, [&] { return rotorForces(p, a, 200, -0.75 * vh, 1.5 * vh, 1.225, se, kDt).thrust; });
    REPORT("v_h %.1f m/s; discesa verticale a 0,75 v_h: spinta %.2f ± %.2f N (intensità %.2f); con avanzamento: %.2f ± %.3f N\n",
           vh, vert.mean, vert.stdev, sv.vrsIntensity, edge.mean, edge.stdev);
    CHECK(sv.vrsIntensity > 0.9);
    CHECK(vert.stdev > 0.10 * vert.mean);
    CHECK(se.vrsIntensity < 0.01);
    CHECK(edge.stdev < 0.01 * edge.mean);
}

TEST(propwash_in_volo) {
    // Discesa controllata a ~7 m/s (spinta vicina al peso) in verticale e in avanzamento:
    // le oscillazioni d'assetto compaiono solo quando il drone scende nella propria scia.
    auto descent = [](double pitchStick, double& vz, double& vrs) {
        Environment env;
        DroneConfig c = presets::vespra7(0.6);
        c.fc.altHold.maxDescent = 7.0;
        Drone d(c);
        d.reset({0, 0, 300});
        PilotInput in;
        in.armSwitch = true;
        in.mode = FlightMode::AltHold;
        d.step(in, env, kDt);
        in.throttle = 0.0;  // stick del gas in basso: discesa alla velocità massima impostata
        in.pitch = pitchStick;
        double s2 = 0;
        int n = 0;
        vrs = 0;
        for (int i = 0; i < 8000; ++i) {
            d.step(in, env, kDt);
            if (i > 3000) {
                const auto& g = d.telemetry().gyroDps;
                s2 += g.x * g.x + g.y * g.y; ++n;
                vrs = std::max(vrs, d.telemetry().vortexRing);
            }
        }
        vz = d.telemetry().velocity.z;
        return std::sqrt(s2 / n);
    };
    double vzV, vrsV, vzF, vrsF;
    const double rmsV = descent(0.0, vzV, vrsV);
    const double rmsF = descent(0.6, vzF, vrsF);
    REPORT("discesa verticale: vz %.1f m/s, oscillazioni %.1f°/s RMS (anello %.2f); in avanzamento: vz %.1f m/s, %.1f°/s RMS (anello %.2f)\n",
           vzV, rmsV, vrsV, vzF, rmsF, vrsF);
    CHECK(vrsV > 0.5);
    CHECK(rmsV > 3.0 * rmsF);
    CHECK(rmsV > 5.0);
}

TEST(vento_profilo_logaritmico) {
    WindSpec ws;
    ws.speedAt6m = 8;
    ws.roughness = 0.1;
    WindField w(ws);
    REPORT("vento medio: 1 m %.1f, 6,1 m %.1f, 30 m %.1f, 100 m %.1f m/s\n", w.meanWind(1).norm(), w.meanWind(6.1).norm(), w.meanWind(30).norm(), w.meanWind(100).norm());
    CHECK_NEAR(w.meanWind(6.1).norm(), 8, 1e-9);
    CHECK(w.meanWind(1).norm() < 0.7 * 8);
    CHECK(w.meanWind(30).norm() > 8);
    CHECK(w.meanWind(100).norm() > w.meanWind(30).norm());
}

TEST(turbolenza_di_dryden) {
    WindSpec ws;
    ws.speedAt6m = 8;
    ws.turbulence = 0.15;
    WindField a(ws), b(ws);
    const double h = 20;
    const double mean = a.meanWind(h).x;
    const double hft = h * 3.28084, k = 0.177 + 0.000823 * hft;
    const double sigmaU = 0.15 * 8 / std::pow(k, 0.4);
    const Stats u = sample(300000, [&] { return a.step({0, 0, h}, h, {}, 0.01).x; });
    REPORT("a 20 m: u medio %.2f (atteso %.2f), σ_u %.2f (atteso %.2f) m/s\n", u.mean, mean, u.stdev, sigmaU);
    CHECK_NEAR(u.mean, mean, 0.1 * mean);
    CHECK_NEAR(u.stdev, sigmaU, 0.3 * sigmaU);
    WindField c(ws);
    for (int i = 0; i < 1000; ++i) CHECK_NEAR(b.step({0, 0, h}, h, {}, 0.01).x, c.step({0, 0, h}, h, {}, 0.01).x, 1e-12);  // ripetibile
}

TEST(scia_dietro_un_filare) {
    WindSpec ws;
    ws.speedAt6m = 8;
    ws.wakes.push_back({{20, 0, 5}, {10, 50, 5}, 0.6, 2.0});
    WindField w(ws);
    const Stats free = sample(60000, [&] { return w.step({-30, 0, 5}, 5, {}, 0.01).x; });
    WindField w2(ws);
    const Stats lee = sample(60000, [&] { return w2.step({20, 0, 5}, 5, {}, 0.01).x; });
    REPORT("a 5 m: aperto %.2f ± %.2f m/s; nella scia del filare %.2f ± %.2f m/s\n", free.mean, free.stdev, lee.mean, lee.stdev);
    CHECK_NEAR(lee.mean, 0.4 * free.mean, 0.15 * free.mean);
    CHECK(lee.stdev > 1.4 * free.stdev);
}

TEST(raffiche) {
    WindSpec ws;
    ws.speedAt6m = 6;
    ws.turbulence = 0.0;
    ws.gustAmplitude = 6;
    ws.gustMeanInterval = 10;
    WindField w(ws);
    const Stats u = sample(12000, [&] { return w.step({0, 0, 6.1}, 6.1, {}, 0.01).x; });
    REPORT("raffiche: vento medio %.1f, massimo %.1f m/s in 120 s\n", u.mean, u.max);
    CHECK(u.max > 6 + 0.6 * 6 * 0.4);
}

TEST(posizione_nel_vento_turbolento) {
    WindSpec ws;
    ws.speedAt6m = 8;
    ws.turbulence = 0.2;
    ws.gustAmplitude = 4;
    ws.roughness = 0.1;
    WindField wind(ws);
    Environment env;
    env.windField = &wind;
    DroneConfig c = presets::vespra7(0.6);
    Drone d(c);
    d.reset({0, 0, 30});
    PilotInput in;
    in.armSwitch = true;
    in.mode = FlightMode::Position;
    d.step(in, env, kDt);
    in.throttle = 0.5;
    double maxDrift = 0;
    for (int i = 0; i < 30000; ++i) {
        d.step(in, env, kDt);
        if (i > 5000) maxDrift = std::max(maxDrift, std::hypot(d.telemetry().position.x, d.telemetry().position.y));
    }
    REPORT("vento 8 m/s con turbolenza e raffiche: scostamento massimo %.2f m, quota %.1f m\n", maxDrift, d.telemetry().position.z);
    CHECK(maxDrift < 4.0);
    // Con sensori realistici il barometro legge più alto con l'aria veloce (raffiche): la quota vera scende un po'.
    CHECK_NEAR(d.telemetry().position.z, 30, 4.0);
}
