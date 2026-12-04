// Test della fase R1 del modello radio.
#include "test.hpp"
#include "mfm/presets.hpp"
#include "mfm/radio.hpp"

using namespace mfm;
using namespace mfm::radio_presets;

namespace {
LinkEnd end(const Vec3& pos, const AntennaSpec& a, const Vec3& axis, const Vec3& pol, double h = 2.0, Quat q = {}) {
    LinkEnd e;
    e.position = pos;
    e.orientation = q;
    e.heightAgl = h;
    e.antenna.spec = a;
    e.antenna.axis = axis;
    e.antenna.polarizationAxis = pol;
    return e;
}

// Distanza alla quale la potenza ricevuta scende alla soglia data (ricerca per bisezione in scala logaritmica).
template <class F> double rangeWhere(F&& receivedAt, double thresholdDbm) {
    double lo = 10, hi = 300000;
    for (int i = 0; i < 60; ++i) {
        const double mid = std::sqrt(lo * hi);
        (receivedAt(mid) > thresholdDbm ? lo : hi) = mid;
    }
    return lo;
}

double controlRange(const ControlRadioSpec& spec, size_t mode, double txDbm, double droneAlt, double rxLossDb = 0) {
    GroundStation gs = defaultGroundStation({0, 0, 2});
    DroneRadio dr = defaultDroneRadio();
    dr.controlRx.extraLossDb += rxLossDb;
    return rangeWhere([&](double d) {
        LinkEnd tx{gs.position, Quat{}, gs.heightAgl, gs.controlTx};
        LinkEnd rx{{d, 0, droneAlt}, Quat{}, droneAlt, dr.controlRx};
        return computeLink(tx, txDbm, rx, spec.freqHz).receivedDbm;
    }, spec.modes[mode].sensitivityDbm);
}
}  // namespace

TEST(radio_friis_e_conversioni) {
    CHECK_NEAR(freeSpaceLossDb(1000, 2.4e9), 100.05, 0.05);
    CHECK_NEAR(dbmToMw(30), 1000, 1e-9);
    CHECK_NEAR(mwToDbm(100), 20, 1e-9);
    CHECK_NEAR(sumDbm(-100, -100), -96.99, 0.01);
    CHECK_NEAR(thermalNoiseDbm(20e6, 8), -93.0, 0.1);
}

TEST(radio_diagrammi_d_antenna) {
    CHECK_NEAR(antennaGainDbi(arcspireD868(), {1, 0, 0}), 2.15, 0.01);   // dipolo, di fianco
    CHECK(antennaGainDbi(arcspireD868(), {0, 0, 1}) < -20);             // lungo l'elemento
    CHECK_NEAR(antennaGainDbi(arcspireP58R(), {0, 0, 1}), 8.5, 1e-9);    // pannello in asse
    const double half = 35 * kDeg2Rad;
    CHECK_NEAR(antennaGainDbi(arcspireP58R(), {std::sin(half), 0, std::cos(half)}), 5.5, 0.01);  // −3 dB a metà apertura
    CHECK_NEAR(antennaGainDbi(arcspireP58R(), {0, 0, -1}), 8.5 - 18, 1e-9);  // retro
    CHECK_NEAR(antennaGainDbi(arcspireC58R(), {1, 0, 0}), 1.8, 1e-9);
    CHECK_NEAR(antennaGainDbi(arcspireC58R(), {0, 0, 1}), 1.8 - 6.02, 0.01);
}

TEST(radio_polarizzazione) {
    const LinkEnd a = end({0, 0, 2}, arcspireD868(), {0, 0, 1}, {0, 0, 1});
    const LinkEnd b = end({1000, 0, 2}, arcspireD868(), {0, 0, 1}, {0, 0, 1});
    const LinkEnd bCross = end({1000, 0, 2}, arcspireD868(), {0, 1, 0}, {0, 1, 0});
    const LinkEnd c = end({1000, 0, 2}, arcspireC58R(), {0, 0, 1}, {0, 0, 1});
    LinkEnd l = c;
    l.antenna.spec.polarization = Polarization::LHCP;
    CHECK_NEAR(polarizationLossDb(a, b), 0, 1e-9);
    CHECK(polarizationLossDb(a, bCross) >= 20);
    CHECK_NEAR(polarizationLossDb(a, c), 3, 1e-9);
    CHECK_NEAR(polarizationLossDb(c, l), 22, 1e-9);
}

TEST(radio_riflessione_dal_suolo_e_quota) {
    const double f = 868e6;
    const double bp = 4 * kPi * 2 * 50 / (kLightSpeed / f);
    CHECK_NEAR(flatEarthPathLossDb(bp * 0.999, f, 2, 50), flatEarthPathLossDb(bp * 1.001, f, 2, 50), 0.1);  // continuità
    // 40 dB/decade fra punto di rottura e orizzonte (antenne a 1,5 m: rottura a ~80 m, orizzonte a ~10 km).
    CHECK_NEAR(flatEarthPathLossDb(1000, f, 1.5, 1.5) - flatEarthPathLossDb(100, f, 1.5, 1.5), 40, 0.5);
    CHECK(flatEarthPathLossDb(20000, f, 2, 150) < flatEarthPathLossDb(20000, f, 2, 10) - 20);           // la quota aiuta
    REPORT("868 MHz, stazione a 2 m e drone a 50 m: punto di rottura %.1f km, orizzonte radio %.1f km\n", bp / 1000, radioHorizonM(2, 50) / 1000);
}

TEST(radio_pacchetti_qualita_e_failsafe) {
    ControlLink lnk(ondalinkLR(), 2);  // 100 Hz
    const double req = lnk.requiredSnrDb();
    const double noise = thermalNoiseDbm(500e3, 6);
    for (int i = 0; i < 2000; ++i) lnk.update(noise + req + 10, -200, 0.001);
    const double lqGood = lnk.status().lqPercent;
    for (int i = 0; i < 3000; ++i) lnk.update(noise + req, -200, 0.001);
    const double lqEdge = lnk.status().lqPercent;
    bool validDuring = true;
    double lostAfter = -1;
    for (int i = 0; i < 1000; ++i) {
        lnk.update(noise + req - 15, -200, 0.001);
        if (lostAfter < 0 && !lnk.status().valid) { lostAfter = (i + 1) * 0.001; validDuring = false; }
    }
    REPORT("qualità del comando: con margine +10 dB %.0f%%, al limite %.0f%%; failsafe dopo %.0f ms senza pacchetti\n", lqGood, lqEdge, lostAfter * 1000);
    CHECK(lqGood > 99);
    CHECK_RANGE(lqEdge, 35, 65);
    CHECK(!validDuring);
    CHECK_RANGE(lostAfter, 0.2, 0.3);
}

TEST(radio_portate_in_campo_aperto) {
    const double lr25 = controlRange(ondalinkLR(), 0, 20, 50), lr200 = controlRange(ondalinkLR(), 3, 20, 50);
    const double g500 = controlRange(ondalink2G4(), 3, 20, 50);
    const double lrLow = controlRange(ondalinkLR(), 0, 20, 10), lrHigh = controlRange(ondalinkLR(), 0, 20, 150);
    REPORT("comando a 100 mW, drone a 50 m: LR 25 Hz %.1f km, LR 200 Hz %.1f km, 2G4 500 Hz %.1f km; LR 25 Hz a 10 m %.1f km, a 150 m %.1f km\n",
           lr25 / 1000, lr200 / 1000, g500 / 1000, lrLow / 1000, lrHigh / 1000);
    CHECK(lr25 > lr200 && lr200 > g500);
    CHECK_RANGE(lr25, 15000, 60000);
    CHECK(lrHigh > lr25 && lr25 > lrLow);
}

TEST(radio_video_analogico_graduale_digitale_a_scogliera) {
    GroundStation gs = defaultGroundStation({0, 0, 2});
    DroneRadio dr = defaultDroneRadio();
    auto quality = [&](const VideoRadioSpec& v, double d) {
        RadioSystem rs(gs, dr, ondalinkLR(), 0, v);
        return rs.step({d, 0, 50}, Quat{}, 50, 0.001).video;
    };
    // Distanze alle quali l'analogico passa da poco a molto rumore, e il digitale da perfetto a perso.
    auto firstWhere = [&](auto&& pred) { double d = 100; while (d < 200000 && !pred(d)) d *= 1.01; return d; };
    const double aStart = firstWhere([&](double d) { return quality(ondalinkA58(), d).noise > 0.2; });
    const double aEnd = firstWhere([&](double d) { return quality(ondalinkA58(), d).lost; });
    const double dStart = firstWhere([&](double d) { return quality(ondalinkD58(), d).blocking > 0.0; });
    const double dEnd = firstWhere([&](double d) { return quality(ondalinkD58(), d).lost; });
    REPORT("video a 600 mW: analogico rumoroso da %.1f km, perso a %.1f km (×%.1f); digitale degrada da %.1f km, perso a %.1f km (×%.2f)\n",
           aStart / 1000, aEnd / 1000, aEnd / aStart, dStart / 1000, dEnd / 1000, dEnd / dStart);
    CHECK(aEnd / aStart > 3.0);   // degrado lungo e graduale
    CHECK(dEnd / dStart < 1.7);   // pochi dB fra perfetto e perso (in spazio libero 20 dB/decade)
}

TEST(radio_assetto_ombra_e_danni) {
    GroundStation gs = defaultGroundStation({0, 0, 2});
    RadioSystem rs(gs, defaultDroneRadio(), ondalinkLR(), 0, ondalinkA58());
    // Drone quasi sopra la stazione: l'antenna montata sopra il telaio ha il telaio fra sé e il pilota.
    const double over = rs.step({100, 0, 200}, Quat{}, 200, 0.001).videoBudget.receivedDbm;
    const double overInv = rs.step({100, 0, 200}, Quat::fromEuler(kPi, 0, 0), 200, 0.001).videoBudget.receivedDbm;
    const double level = rs.step({3000, 0, 50}, Quat{}, 50, 0.001).videoBudget.receivedDbm;
    const double hot = rs.step({3000, 0, 50}, Quat{}, 50, 0.001, 0, 0, 0.25).videoBudget.receivedDbm;
    const double r0 = controlRange(ondalinkLR(), 0, 10, 50), rDam = controlRange(ondalinkLR(), 0, 10, 50, 20);
    REPORT("drone sopra la stazione: in piano %.1f dBm, capovolto %.1f dBm (ombra del telaio); VTX caldo al 25%%: −%.1f dB; antenna ricevente danneggiata (−20 dB): portata ÷%.2f\n",
           over, overInv, level - hot, r0 / rDam);
    CHECK(overInv - over >= 6);
    CHECK_NEAR(level - hot, 6.02, 0.05);
    CHECK_RANGE(r0 / rDam, 2.5, 4.0);
}

TEST(radio_fuori_portata_attiva_il_failsafe) {
    // Il drone in POSIZIONE si allontana dalla stazione: quando il comando decade, il failsafe lo fa atterrare.
    GroundStation gs = defaultGroundStation({-40, 0, 2});  // stazione 40 m dietro il punto di partenza
    gs.controlTxPowerDbm = 10;  // 10 mW
    RadioSystem rs(gs, defaultDroneRadio(), ondalinkLR(), 3, ondalinkA58());
    Environment env;
    DroneConfig c = presets::vespra7(0.6);
    Drone d(c);
    d.resetInFlight({0, 0, 8});
    PilotInput in;
    in.armSwitch = true;
    in.mode = FlightMode::Position;
    d.step(in, env, 0.001);
    in.throttle = 0.5;
    in.pitch = 1.0;  // avanti a tutta velocità (verso +x)
    const double extraLoss = 35;  // ostacoli generici, per avere una portata breve nel test
    for (int i = 0; i < 300; ++i) rs.step(d.telemetry().position, d.body().state().orientation, 8, 0.001, 0, 0, 1, extraLoss);  // collegamento già attivo
    double lostAt = -1;
    for (int i = 0; i < 150000 && d.telemetry().armed; ++i) {
        const auto& t = d.telemetry();
        const RadioStatus& r = rs.step(t.position, d.body().state().orientation, t.position.z, 0.001, 0, 0, 1, extraLoss);
        in.linkValid = r.control.valid;
        if (lostAt < 0 && !r.control.valid && i > 0) lostAt = r.distanceM;
        d.step(in, env, 0.001);
    }
    REPORT("comando perso a %.0f m dalla stazione; failsafe: drone disarmato a terra = %d a %.0f m dalla stazione\n",
           lostAt, !d.telemetry().armed && d.telemetry().onGround, std::hypot(d.telemetry().position.x + 40, d.telemetry().position.y));
    CHECK(lostAt > 100);
    CHECK(!d.telemetry().armed);
    CHECK(d.telemetry().onGround);
}
