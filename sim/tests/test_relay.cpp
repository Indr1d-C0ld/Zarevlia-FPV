// Test della fase R4 del modello radio: ripetitori a terra, catena di collegamento, drone madre Albatra-M.
#include "test.hpp"
#include "mfm/drone.hpp"
#include "mfm/ew.hpp"
#include "mfm/presets.hpp"
#include "mfm/radio_path.hpp"
#include "mfm/relay.hpp"

using namespace mfm;
using namespace mfm::radio_presets;
using namespace mfm::relay_presets;

namespace {
SyntheticWorld hill(double x0, double height, double sigma) {
    SyntheticWorld w;
    w.terrain = [=](double x, double) { return height * std::exp(-(x - x0) * (x - x0) / (2 * sigma * sigma)); };
    return w;
}
RadioStatus fly(RadioSystem& rs, const Vec3& pos, double seconds, double dt = 0.01, Relay* relay = nullptr, RadioEnvironment* env = nullptr) {
    RadioStatus st;
    for (double t = 0; t < seconds; t += dt) {
        if (env) env->step(dt, rs.emissions(pos, Quat{}, pos.z));
        if (relay) relay->step(dt);
        st = rs.step(pos, Quat{}, pos.z, dt);
    }
    return st;
}
size_t countRelayEmissions(const std::vector<Emission>& e) {
    size_t n = 0;
    for (const auto& x : e) n += x.name.rfind("ripetitore", 0) == 0;
    return n;
}
const char* videoState(const VideoQuality& q) { return q.lost ? "perso" : (q.frozen ? "congelato" : "visibile"); }
}  // namespace

TEST(relay_ripetitore_a_terra_sulla_collina) {
    const SyntheticWorld world = hill(800, 45, 120);
    const Vec3 drone{1800, 0, 12};
    RadioSystem direct(defaultGroundStation({0, 0, 2}), defaultDroneRadio(), ondalinkLR(), 2, ondalinkA58());
    direct.setPathLossProvider(makePathLossProvider(world));
    const RadioStatus d = fly(direct, drone, 1.5);

    Relay relay;
    relay.spec = torviR();
    relay.position = {800, 0, 45 + 6};  // palo di 6 m sulla cima
    relay.heightAgl = 6;
    RadioSystem chain(defaultGroundStation({0, 0, 2}), defaultDroneRadio(), ondalinkLR(), 2, ondalinkA58());
    chain.setPathLossProvider(makePathLossProvider(world));
    chain.setRelay(&relay);
    const RadioStatus c = fly(chain, drone, 1.5, 0.01, &relay);
    REPORT("drone a 12 m dietro una collina di 45 m: diretto video %s (SNR %.1f dB), latenza comando %.0f ms; con Torvi-R sulla cima video %s "
           "(SNR %.1f dB, latenza %.0f ms), comando LQ %.0f%% latenza %.0f ms\n",
           videoState(d.video), d.video.snrDb, d.control.latencyMs, videoState(c.video), c.video.snrDb, c.video.latencyMs,
           c.control.lqPercent, c.control.latencyMs);
    CHECK(d.video.lost);
    CHECK(c.viaRelay && c.relay == "Torvi-R");
    CHECK(c.control.valid && !c.video.lost && !c.video.frozen);
    CHECK(c.controlLinks.size() == 2 && c.videoHops.size() == 2);
    CHECK_NEAR(c.control.latencyMs, c.controlLinks[0].latencyMs + c.controlLinks[1].latencyMs + relay.spec.controlDelayMs, 1e-9);
    CHECK(c.control.latencyMs > d.control.latencyMs + 15);
    CHECK_NEAR(c.video.latencyMs, c.videoHops[0].latencyMs + c.videoHops[1].latencyMs + relay.spec.videoDelayMs, 1e-9);
}

TEST(relay_la_catena_vale_quanto_le_sue_tratte) {
    // Disturbo a spot vicino al ripetitore sulla prima tratta: la qualità complessiva è il prodotto.
    Relay relay;
    relay.spec = torviR();
    relay.position = {2000, 0, 6};
    relay.heightAgl = 6;
    RadioEnvironment env;
    Jammer j;
    j.spec = ew_presets::vesskT();
    j.spec.mode = JammerMode::Spot;
    j.spec.windowHz = 3e6;
    j.position = {2050, 0, 0};
    j.spotCentersHz = {868e6, 5800e6};
    env.jammers.push_back(j);
    RadioSystem rs(defaultGroundStation({0, 0, 2}), defaultDroneRadio(), ondalinkLR(), 2, ondalinkA58());
    rs.setEnvironment(&env);
    rs.setRelay(&relay);
    const RadioStatus st = fly(rs, {3500, 0, 40}, 3, 0.01, &relay, &env);
    REPORT("spot sulla prima tratta (868 MHz): LQ tratta 1 %.0f%%, tratta 2 (915 MHz) %.0f%%, catena %.0f%%\n", st.controlLinks[0].lqPercent,
           st.controlLinks[1].lqPercent, st.control.lqPercent);
    CHECK(st.controlLinks[0].lqPercent < 97 && st.controlLinks[1].lqPercent > 98);
    CHECK_NEAR(st.control.lqPercent, st.controlLinks[0].lqPercent * st.controlLinks[1].lqPercent / 100.0, 1e-9);
    CHECK(st.control.valid);
}

TEST(relay_se_cade_il_ripetitore_cade_la_catena) {
    Relay relay;
    relay.spec = torviR();
    relay.spec.batteryWh = 0.01;  // 20 W: circa 1,8 s
    relay.position = {2000, 0, 6};
    relay.heightAgl = 6;
    RadioSystem rs(defaultGroundStation({0, 0, 2}), defaultDroneRadio(), ondalinkLR(), 2, ondalinkA58());
    rs.setRelay(&relay);
    const RadioStatus before = fly(rs, {3500, 0, 40}, 1.0, 0.01, &relay);
    const RadioStatus after = fly(rs, {3500, 0, 40}, 1.5, 0.01, &relay);
    REPORT("Torvi-R: con batteria comando %s, video %s; scarico dopo %.1f s: comando %s, video %s, emissioni del ripetitore %zu\n",
           before.control.valid ? "valido" : "perso", videoState(before.video), relay.energyUsedWh * 3600 / relay.spec.radioPowerW,
           after.control.valid ? "valido" : "perso", videoState(after.video),
           countRelayEmissions(rs.emissions({3500, 0, 40}, Quat{}, 40)));
    CHECK(before.control.valid && !before.video.lost);
    CHECK(!relay.working() && !after.control.valid && after.video.lost);
    CHECK(countRelayEmissions(rs.emissions({3500, 0, 40}, Quat{}, 40)) == 0);

    Relay shot;
    shot.spec = torviR();
    shot.position = {2000, 0, 6};
    shot.heightAgl = 6;
    RadioSystem rs2(defaultGroundStation({0, 0, 2}), defaultDroneRadio(), ondalinkLR(), 2, ondalinkA58());
    rs2.setRelay(&shot);
    fly(rs2, {3500, 0, 40}, 1.0, 0.01, &shot);
    shot.alive = false;  // abbattuto
    const RadioStatus down = fly(rs2, {3500, 0, 40}, 0.5, 0.01, &shot);
    CHECK(!down.control.valid && down.video.lost);
    CHECK(Relay{torviR()}.remainingS() > 10 * 3600);
}

TEST(relay_drone_madre_carico_autonomia_e_rilascio) {
    const double fpvMass = Drone(presets::vespra7(1.0)).totalMass();
    MotherDrone m(MotherDroneSpec{}, {200, 0, 300}, 0);
    const double emptyEndurance = m.enduranceS();
    CHECK(!m.load(0, "troppo pesante", 7.0));
    CHECK(m.load(0, "Vespra-7 n.1", fpvMass) && m.load(1, "Vespra-7 n.2", fpvMass));
    CHECK(!m.load(1, "occupato", 1.0));
    const double loadedEndurance = m.enduranceS();
    REPORT("Albatra-M: autonomia %.1f h vuoto, %.1f h con due Vespra-7 da %.2f kg (potenza %.0f W → %.0f W)\n", emptyEndurance / 3600,
           loadedEndurance / 3600, fpvMass, m.levelPowerW(24, m.spec().emptyMassKg), m.levelPowerW(24, m.massKg()));
    CHECK_RANGE(emptyEndurance / 3600, 2.5, 4.5);
    CHECK(loadedEndurance < 0.92 * emptyEndurance);

    m.goTo({15000, 0, 0}, 300);
    double t = 0;
    while (!m.arrived() && t < 1500) { m.step(0.1, {3, 2, 0}); t += 0.1; }
    m.orbit({15000, 0, 0}, 600, 300);
    double maxRadiusErr = 0;
    for (int i = 0; i < 3000; ++i) {
        m.step(0.1, {3, 2, 0});
        if (i > 1500) maxRadiusErr = std::max(maxRadiusErr, std::fabs(std::hypot(m.position().x - 15000, m.position().y) - 600));
    }
    REPORT("arrivato a 15 km in %.0f s (energia %.0f Wh); in orbita di 600 m con vento di 3,6 m/s, scarto massimo dal raggio %.0f m\n", t,
           m.energyUsedWh(), maxRadiusErr);
    CHECK(m.arrived() || std::hypot(m.position().x - 15000, m.position().y) < 800);
    CHECK_RANGE(t, 500, 800);
    CHECK(maxRadiusErr < 150);

    const auto r1 = m.release(0);
    const auto again = m.release(1);  // troppo presto: un rilascio alla volta
    m.step(1.1);
    const auto r2 = m.release(1);
    CHECK(r1 && !again && r2);
    CHECK((r1->velocity - (m.velocity() + Vec3{0, 0, -1})).norm() < 8.0);  // velocità del velivolo (prima della virata successiva)
    CHECK(r1->position.z < 300 && m.payloadKg() == 0);
    CHECK(m.releases().size() == 2 && r1->name == "Vespra-7 n.1");
    REPORT("rilasciati %s a quota %.0f m con velocità %.1f m/s e %s\n", r1->name.c_str(), r1->position.z, r1->velocity.norm(), r2->name.c_str());

    // L'FPV rilasciato si stabilizza in AltHold.
    Drone fpv(presets::vespra7(1.0));
    fpv.resetInFlight(r1->position, r1->velocity, r1->yawRad);
    Environment env;
    PilotInput in;
    in.armSwitch = true;
    in.mode = FlightMode::AltHold;
    fpv.step(in, env, 0.001);
    in.throttle = 0.5;
    for (int i = 0; i < 6000; ++i) fpv.step(in, env, 0.001);
    const auto& tl = fpv.telemetry();
    REPORT("FPV dopo 6 s dal rilascio: armato %d, inclinazione %.1f°, quota %.0f m (persi %.0f m), velocità %.1f m/s\n", tl.armed, tl.tilt,
           tl.position.z, r1->position.z - tl.position.z, tl.velocity.norm());
    CHECK(tl.armed && !tl.destroyed);
    CHECK(tl.tilt < 15);
    CHECK(r1->position.z - tl.position.z < 40);
}

TEST(relay_il_drone_madre_porta_il_collegamento_lontano) {
    MotherDrone m(MotherDroneSpec{}, {25000, -600, 300}, kPi / 2);
    m.orbit({25000, 0, 0}, 600, 300);
    for (int i = 0; i < 600; ++i) m.step(0.1);
    GroundStation gs = defaultGroundStation({0, 0, 2});
    gs.videoRx[0].spec = arcspireH58R();  // elica puntata verso la zona d'operazione
    const Vec3 fpv{25800, 0, 30};
    RadioSystem direct(gs, defaultDroneRadio(), ondalinkLR(), 2, ondalinkA58());
    RadioSystem chain(gs, defaultDroneRadio(), ondalinkLR(), 2, ondalinkA58());
    chain.setRelay(&m.relay());
    RadioStatus d, c;
    for (int i = 0; i < 150; ++i) {
        m.step(0.01);
        d = direct.step(fpv, Quat{}, fpv.z, 0.01);
        c = chain.step(fpv, Quat{}, fpv.z, 0.01);
    }
    REPORT("FPV a 25,8 km e 30 m: diretto comando %s, video %s; tramite Albatra-M a 300 m comando %s (LQ %.0f%%, %.0f ms), video %s "
           "(tratta 1 SNR %.1f dB, tratta 2 SNR %.1f dB, %.0f ms)\n",
           d.control.valid ? "valido" : "perso", videoState(d.video), c.control.valid ? "valido" : "perso", c.control.lqPercent,
           c.control.latencyMs, videoState(c.video), c.videoHops[0].snrDb, c.videoHops[1].snrDb, c.video.latencyMs);
    CHECK(d.video.lost);
    CHECK(c.control.valid && c.control.lqPercent > 90);
    CHECK(!c.video.lost && !c.video.frozen);
}

TEST(relay_il_nemico_trova_il_ripetitore_fermo_non_quello_in_volo) {
    auto located = [](bool airborne) {
        RadioEnvironment env;
        env.dfSensors.push_back(ew_presets::pelkDF("Pelk-DF nord", {16000, 2500, 0}));
        env.dfSensors.push_back(ew_presets::pelkDF("Pelk-DF sud", {16000, -2500, 0}));
        Relay ground;
        ground.spec = torviR();
        ground.position = {12000, 0, 6};
        ground.heightAgl = 6;
        MotherDrone m(MotherDroneSpec{}, {12000, -800, 300}, 0);
        m.orbit({12000, 0, 0}, 800, 300);
        Relay* r = airborne ? &m.relay() : &ground;
        RadioSystem rs(defaultGroundStation({0, 0, 2}), defaultDroneRadio(), ondalinkLR(), 2, ondalinkD58());
        rs.setRelay(r);
        const std::string name = "ripetitore " + r->spec.name + ": video";
        for (double t = 0; t < 1800; t += 0.5) {
            m.step(0.5);
            env.step(0.5, rs.emissions({13500, 0, 40}, Quat{}, 40));
            if (const EmitterTrack* tr = env.track(name); tr && tr->located) return tr->locatedAtS;
        }
        return 1e9;
    };
    const double g = located(false), a = located(true);
    REPORT("goniometri a 4,7 km: ripetitore a terra individuato in %.0f s; Albatra-M in orbita %s\n", g,
           a > 1e8 ? "mai in 30 min" : "individuato");
    CHECK(g < 1800);
    CHECK(a > 1e8);
}
