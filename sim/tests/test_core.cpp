// Test dei singoli modelli: matematica, masse, rates, mixer, motore, elica, batteria, aerodinamica.
#include "test.hpp"
#include "mfm/presets.hpp"

using namespace mfm;

TEST(quaternione_rotazione_ed_eulero) {
    const Quat q = Quat::fromEuler(0.3, -0.2, 1.1);
    CHECK_NEAR(q.roll(), 0.3, 1e-9);
    CHECK_NEAR(q.pitch(), -0.2, 1e-9);
    CHECK_NEAR(q.yaw(), 1.1, 1e-9);
    const Vec3 v{1, 2, 3};
    const Vec3 back = q.inverseRotate(q.rotate(v));
    CHECK_NEAR(back.x, 1, 1e-12); CHECK_NEAR(back.y, 2, 1e-12); CHECK_NEAR(back.z, 3, 1e-12);
    // Rollio positivo attorno a +x: il lato sinistro (+y) sale.
    CHECK(Quat::fromEuler(0.2, 0, 0).rotate({0, 1, 0}).z > 0);
    // Beccheggio positivo attorno a +y: il muso (+x) scende.
    CHECK(Quat::fromEuler(0, 0.2, 0).rotate({1, 0, 0}).z < 0);
}

TEST(proprieta_di_massa_quad_simmetrico) {
    const DroneConfig c = presets::vespra7(0);
    Drone d(c);
    const auto& mp = d.body().massProperties();
    CHECK_NEAR(mp.mass, c.frameMass + c.battery.mass() + c.electronicsMass + 4 * (c.motor.mass + c.propeller.mass), 1e-9);
    CHECK_NEAR(mp.centerOfMass.y, 0, 1e-12);
    CHECK_NEAR(mp.inertia.m[0][1], 0, 1e-9);
    CHECK(mp.inertia.m[2][2] > mp.inertia.m[0][0]);  // l'imbardata ha l'inerzia maggiore
    REPORT("massa %.3f kg, Ixx %.5f Iyy %.5f Izz %.5f kg·m²\n", mp.mass, mp.inertia.m[0][0], mp.inertia.m[1][1], mp.inertia.m[2][2]);
}

TEST(rates_betaflight_e_actual) {
    RatesAxis a{1.0, 0.7, 0.0, 70, 670};
    CHECK_NEAR(applyRates(RatesType::Betaflight, a, 1.0), 200.0 / 0.3, 1e-6);
    CHECK_NEAR(applyRates(RatesType::Betaflight, a, 0.5), 100.0 / 0.65, 1e-6);
    CHECK_NEAR(applyRates(RatesType::Betaflight, a, -1.0), -200.0 / 0.3, 1e-6);
    CHECK_NEAR(applyRates(RatesType::Actual, a, 1.0), 670, 1e-9);
    CHECK_NEAR(applyRates(RatesType::Actual, a, 0.0), 0, 1e-9);
    CHECK_NEAR(throttleCurve(0.3, 0.5, 0.0), 0.3, 1e-12);
}

TEST(mixer_segni_e_desaturazione) {
    const auto rules = buildMixer(presets::quadX(0.15));
    // Motori: 0 ant. destro, 1 ant. sinistro, 2 post. destro, 3 post. sinistro.
    auto m = mix(rules, 0.5, 0.1, 0, 0, true).motors;
    CHECK(m[1] > m[0] && m[3] > m[2]);  // rollio a destra: salgono i motori di sinistra
    m = mix(rules, 0.5, 0, 0.1, 0, true).motors;
    CHECK(m[2] > m[0] && m[3] > m[1]);  // muso giù: salgono i posteriori
    m = mix(rules, 0.5, 0, 0, 0.1, true).motors;
    CHECK(m[1] > m[0] && m[2] > m[3]);  // imbardata +z: salgono gli orari (1 e 2)
    const auto sat = mix(rules, 0.9, 0.8, 0.6, 0.3, true);
    CHECK(sat.saturated);
    for (double v : sat.motors) CHECK_RANGE(v, 0.0, 1.0);
}

TEST(motore_regime_e_avvio) {
    const MotorSpec ms = presets::halvoH2807_1300();
    const PropellerSpec p = presets::ferrolume7040x3();
    const double v = 22.2, idleDuty = 0.055;
    auto settle = [&](Motor& m, double volts, int steps) {
        for (int i = 0; i < steps; ++i) {
            const auto f = propellerForces(p, m.state().omega / (2 * kPi), 0, 1.225);
            m.step(volts, f.torque, p.inertia, 0.001);
        }
    };
    Motor full(ms);
    settle(full, v, 3000);
    const double rpmFull = full.state().omega * 60 / (2 * kPi);
    const auto f = propellerForces(p, full.state().omega / (2 * kPi), 0, 1.225);
    // Avvio dal minimo (come in volo) fino al 90% del regime a gas pieno.
    Motor m(ms);
    settle(m, idleDuty * v, 1000);
    double t90 = -1;
    for (int i = 0; i < 1000 && t90 < 0; ++i) {
        settle(m, v, 1);
        if (m.state().omega * 60 / (2 * kPi) >= 0.9 * rpmFull) t90 = (i + 1) * 0.001;
    }
    REPORT("a %.1f V: %.0f rpm, %.1f A, spinta %.1f N (%.0f g), %.1f g/W; dal minimo al 90%% in %.0f ms\n", v, rpmFull,
           full.state().current, f.thrust, f.thrust / kGravity * 1000, f.thrust / kGravity * 1000 / (v * full.state().current), t90 * 1000);
    CHECK_RANGE(rpmFull, 18000, 28000);
    CHECK_RANGE(full.state().current, 30, 50);
    CHECK_RANGE(f.thrust, 16, 26);
    CHECK_RANGE(t90, 0.05, 0.20);  // 7": tipicamente 100–200 ms dal minimo al 90%
}

TEST(elica_avanzamento_riduce_la_spinta) {
    const PropellerSpec p = presets::ferrolume7040x3();
    const double t0 = propellerForces(p, 300, 0, 1.225).thrust;
    const double t20 = propellerForces(p, 300, 20, 1.225).thrust;
    const double tdown = propellerForces(p, 300, -5, 1.225).thrust;
    CHECK(t20 < 0.7 * t0);
    CHECK(tdown > t0);
}

TEST(batteria_scarica_e_calo_di_tensione) {
    Battery b(presets::celdra6s2p());
    const double v0 = b.state().voltage;
    b.step(30, 0.001);
    CHECK(b.state().voltage < v0);  // calo sotto carico
    for (int i = 0; i < 3600; ++i) b.step(9.0, 1.0);  // 1C per un'ora
    CHECK_NEAR(b.state().consumedMah, 9000, 1);
    CHECK(b.state().soc < 0.01);
    CHECK(b.cellVoltage() < 3.0);
    for (double s = 0; s < 1.0; s += 0.05) CHECK(ocvCell(Chemistry::LiIon, s + 0.05) >= ocvCell(Chemistry::LiIon, s));
}

TEST(aerodinamica_densita_ed_effetto_suolo) {
    CHECK_NEAR(airDensity(0, 15), 1.225, 0.002);
    CHECK(airDensity(0, -15) > airDensity(0, 30));  // aria fredda più densa
    CHECK(airDensity(2000, 15) < airDensity(0, 15));
    CHECK_NEAR(groundEffectFactor(0.0889, 0.0889), 1.0 / (1.0 - 1.0 / 16.0), 1e-9);
    CHECK(groundEffectFactor(10, 0.0889) < 1.0001);
}

TEST(corpo_rigido_rotazione_libera_stabile) {
    // Rotazione libera attorno a più assi con inerzie diverse: l'energia non deve crescere (regressione:
    // l'integrazione esplicita delle equazioni di Eulero divergeva con il drone che rotolava).
    RigidBody b;
    MassProperties mp;
    mp.mass = 2.0;
    mp.inertia = Mat3::diag(0.011, 0.013, 0.009);
    b.setMassProperties(mp);
    b.state().angularVelocity = {20, 25, 30};  // rad/s, ~2000 °/s
    auto energy = [&] { const Vec3& w = b.state().angularVelocity; return 0.5 * dot(w, mp.inertia * w); };
    const double e0 = energy();
    for (int i = 0; i < 20000; ++i) b.step({0, 0, 0}, {0, 0, 0}, 0.001);
    const double e1 = energy();
    REPORT("rotazione libera per 20 s a ~2000 °/s: energia %.4f → %.4f J\n", e0, e1);
    CHECK(std::isfinite(e1));
    CHECK(e1 <= e0 * 1.01);
}
