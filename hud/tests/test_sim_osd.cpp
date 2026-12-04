// OSD collegato al simulatore di volo: telemetria vera, GPS ingannato, vibrazioni, fibra, riepilogo.
#include <algorithm>
#include <functional>
#include "test.hpp"
#include "mel/sim_feed.hpp"
#include "mfm/presets.hpp"

using namespace mel::osd;
using namespace mfm;

namespace {
const OsdCatalog& cat() {
    static const OsdCatalog c = OsdCatalog::load(MEL_HUD_DIR);
    return c;
}
struct Flight {
    Drone d;
    Environment env;
    PilotInput in;
    SimOsdFeed feed;
    FeedInputs fi;
    double t = 0;
    explicit Flight(const DroneConfig& c) : d(c) {
        d.resetInFlight({0, 0, 30});
        in.armSwitch = true;
        in.mode = FlightMode::AltHold;
        d.step(in, env, 0.001);
        in.throttle = 0.5;
    }
    void fly(double seconds, OsdRenderer* r = nullptr, const std::function<void(Flight&)>& each = {}) {
        for (int i = 0; i < static_cast<int>(seconds * 1000); ++i) {
            if (each) each(*this);
            d.step(in, env, 0.001);
            fi.throttle = in.throttle;
            feed.sample(d, fi, 0.001);
            t += 0.001;
            if (r && i % 10 == 0) r->update(feed.data(), t);
        }
    }
};
bool has(const OsdRenderer& r, const char* w) {
    const auto a = r.activeWarnings();
    return std::find(a.begin(), a.end(), w) != a.end();
}
}  // namespace

TEST(sim_osd_volo_reale) {
    Flight f(presets::vespra7(1.0));
    f.fi.payloadPresent = true;
    OsdRenderer r(cat(), {});
    f.in.pitch = 0.4;  // avanti
    f.fly(8, &r);
    const OsdData& d = f.feed.data();
    REPORT("dopo 8 s in avanti in QUOTA:\n%s   velocità %.0f km/h, casa a %.0f m in direzione %.0f°, quota %.1f m, prua %.0f°, tensione %.2f V/cella\n",
           r.grid().dump().c_str(), d.get("velocita_kmh"), d.get("casa_distanza"), d.get("casa_direzione_rel"), d.get("quota"), d.get("prua"),
           d.get("batt_v_cella"));
    CHECK(d.text.at("modalita") == "QUOTA");
    CHECK(d.get("velocita_kmh") > 30);
    CHECK(d.get("casa_distanza") > 50);
    CHECK(std::fabs(d.get("casa_direzione_rel") - 180) < 30);  // casa dietro
    CHECK(std::fabs(d.get("quota")) < 5);
    CHECK(std::fabs(d.get("prua") - 90) < 10);  // muso verso x = est
    CHECK(r.grid().dump().find("QUOTA") != std::string::npos);
    CHECK(r.grid().dump().find("SICURA") != std::string::npos);
    for (const auto& w : r.activeWarnings()) std::printf("   avviso attivo: %s (vibrazioni %.1f °/s)\n", w.c_str(), f.feed.vibrationDps());
    CHECK(r.activeWarnings().empty());
}

TEST(sim_osd_gps_falsificato_salto_e_deriva) {
    // Salto improvviso di 300 m: lo stimatore vede lo scarto, l'OSD segnala GPS INCOERENTE.
    Flight jump(presets::vespra7(0));
    OsdRenderer rj(cat(), {});
    jump.fly(3, &rj);
    jump.env.sensorEnv.gpsSpoofing = true;
    jump.env.sensorEnv.gpsSpoofOffset = {300, 0, 0};
    double maxJump = 0;
    jump.fly(2, &rj, [&](Flight& f) { maxJump = std::max(maxJump, f.d.telemetry().gpsInnovationM); });
    const bool warnedJump = has(rj, "gps_incoerente");
    // Deriva lenta di 1 m/s: nessuna incoerenza visibile, la posizione mente in silenzio.
    Flight drift(presets::vespra7(0));
    OsdRenderer rd(cat(), {});
    drift.fly(3, &rd);
    drift.env.sensorEnv.gpsSpoofing = true;
    double maxDrift = 0;
    bool warnedDrift = false;
    drift.fly(30, &rd, [&](Flight& f) {
        f.env.sensorEnv.gpsSpoofOffset.x += 0.001;
        maxDrift = std::max(maxDrift, f.d.telemetry().gpsInnovationM);
        warnedDrift = warnedDrift || has(rd, "gps_incoerente");
    });
    REPORT("GPS falsificato: salto di 300 m → scarto massimo %.0f m, avviso %d; deriva di 30 m in 30 s → scarto massimo %.1f m, avviso %d, "
           "posizione stimata spostata di %.0f m\n",
           maxJump, warnedJump, maxDrift, warnedDrift, drift.d.telemetry().positionErrorM);
    CHECK(warnedJump);
    CHECK(!warnedDrift);
    CHECK(drift.d.telemetry().positionErrorM > 15);
}

TEST(sim_osd_vibrazioni_da_elica_danneggiata) {
    DroneConfig bad = presets::vespra7(0);
    bad.propImbalance = {7, 1, 1, 1};
    Flight a(presets::vespra7(0)), b(bad);
    OsdRenderer ra(cat(), {}), rb(cat(), {});
    a.fly(4, &ra);
    b.fly(4, &rb);
    DroneConfig loadedCfg = presets::vespra7(1.0);
    Flight c(loadedCfg);
    OsdRenderer rc(cat(), {});
    c.fly(4, &rc);
    REPORT("vibrazioni al giroscopio (°/s → indice normalizzato sui giri): eliche nuove %.1f → %.1f, con 1 kg di carico %.1f → %.1f, "
           "elica sbilanciata %.1f → %.1f (soglia %.1f)\n",
           a.feed.vibrationDps(), a.feed.vibrationIndex(), c.feed.vibrationDps(), c.feed.vibrationIndex(), b.feed.vibrationDps(),
           b.feed.vibrationIndex(), OsdSettings{}.vibrationThreshold);
    CHECK(b.feed.vibrationIndex() > 2 * a.feed.vibrationIndex());
    CHECK(!has(rc, "vibrazioni"));
    CHECK(!has(ra, "vibrazioni"));
    CHECK(has(rb, "vibrazioni"));
}

TEST(sim_osd_fibra_e_riepilogo) {
    Flight f(presets::vespraF(1.0, 1.0));
    FiberLink fiber(fiber_presets::lumafil10(), {0, 0, 1});
    f.fi.fiber = &fiber;
    OsdSettings s;
    s.video = VideoKind::Fiber;
    s.preset = "Fibra";
    OsdRenderer r(cat(), s);
    f.in.pitch = 0.45;
    f.fly(15, &r, [&](Flight& fl) {
        const auto& st = fl.d.body().state();
        fiber.step(st.position, st.velocity, 0.001);
    });
    const OsdData& d = f.feed.data();
    REPORT("Vespra-F dopo 15 s: fibra rimasta %.2f km, tensione %.0f%% del carico di rottura\n%s", d.get("fibra_rimasta_km"),
           100 * d.get("fibra_tensione_frac"), r.grid().dump().c_str());
    CHECK(d.get("fibra_rimasta_km") < 10 && d.get("fibra_rimasta_km") > 9.5);
    CHECK(r.grid().dump().find("#") != std::string::npos);  // barra della tensione
    fiber.cutNear(fiber.laid()[fiber.laid().size() / 2], 5);
    f.fly(0.5, &r);
    CHECK(has(r, "fibra_interrotta"));
    // Disarmo: riepilogo con la distanza e la fibra.
    f.in.armSwitch = false;
    f.fly(0.3, &r);
    CHECK(r.showingSummary());
    REPORT("riepilogo:\n%s", r.grid().dump().c_str());
    CHECK(r.summary().distanceM > 100 && r.summary().fiberM > 100);
}
