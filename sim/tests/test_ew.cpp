// Test della fase R3 del modello radio: disturbatori, salto di frequenza, doppia banda, GPS, rumore delle
// linee elettriche, analizzatore di spettro e goniometria, localizzazione della stazione da parte del nemico.
#include "test.hpp"
#include "mfm/ew.hpp"

using namespace mfm;
using namespace mfm::radio_presets;
using namespace mfm::ew_presets;

namespace {
Jammer place(const JammerSpec& s, const Vec3& p) {
    Jammer j;
    j.spec = s;
    j.position = p;
    return j;
}
// Fa volare il drone fermo in pos per "seconds": il mondo radio vede le nostre emissioni, poi il sistema radio.
RadioStatus hold(RadioSystem& rs, RadioEnvironment& env, const Vec3& pos, double seconds, double dt = 0.01) {
    RadioStatus st;
    for (double t = 0; t < seconds; t += dt) {
        env.step(dt, rs.emissions(pos, Quat{}, pos.z));
        st = rs.step(pos, Quat{}, pos.z, dt);
    }
    return st;
}
RadioSystem lrSystem(double txDbm = 20, const VideoRadioSpec& v = ondalinkA58()) {
    GroundStation gs = defaultGroundStation({0, 0, 2});
    gs.controlTxPowerDbm = txDbm;
    return RadioSystem(gs, defaultDroneRadio(), ondalinkLR(), 2, v);  // 100 Hz
}
}  // namespace

TEST(ew_bande_e_canali_del_salto) {
    CHECK_NEAR(bandOverlapHz({850e6, 930e6}, {860e6, 870e6}), 10e6, 1);
    CHECK_NEAR(bandOverlapHz({850e6, 930e6}, {930e6, 940e6}), 0, 1e-9);
    const auto ch = controlChannels(ondalinkLR(), 500e3);
    CHECK(ch.size() == 40);
    CHECK_NEAR(ch.front().center(), 855.325e6, 1e3);
    CHECK_NEAR(ch.back().center(), 880.675e6, 1e3);
    CHECK_NEAR(ch[1].center() - ch[0].center(), 650e3, 1);
}

TEST(ew_salto_di_frequenza_contro_spot_e_banda_larga) {
    const Vec3 drone{3000, 0, 50};
    RadioSystem a = lrSystem();
    RadioEnvironment clean;
    a.setEnvironment(&clean);
    const RadioStatus free = hold(a, clean, drone, 2);

    JammerSpec spot = vesskT();
    spot.mode = JammerMode::Spot;
    spot.windowHz = 2e6;
    RadioEnvironment envSpot;
    envSpot.jammers.push_back(place(spot, {3200, 0, 0}));
    envSpot.jammers.back().spotCentersHz = {868e6, 5800e6};
    RadioSystem b = lrSystem();
    b.setEnvironment(&envSpot);
    const RadioStatus s = hold(b, envSpot, drone, 3);

    RadioEnvironment envWide;
    envWide.jammers.push_back(place(vesskT(), {3200, 0, 0}));
    RadioSystem c = lrSystem();
    c.setEnvironment(&envWide);
    const RadioStatus w = hold(c, envWide, drone, 3);
    REPORT("drone a 3 km, Vessk-T a 200 m dal drone: libero LQ %.0f%%; spot di 2 MHz LQ %.0f%% (comando %s); banda larga LQ %.0f%% (comando %s, SINR %.1f dB)\n",
           free.control.lqPercent, s.control.lqPercent, s.control.valid ? "valido" : "perso", w.control.lqPercent,
           w.control.valid ? "valido" : "perso", w.control.snrDb);
    CHECK(free.control.lqPercent > 98);
    CHECK(s.control.valid && s.control.lqPercent > 80 && s.control.lqPercent < 99);  // il salto evita il canale disturbato
    CHECK(!w.control.valid && w.control.jammed);
}

TEST(ew_distanza_di_bruciatura) {
    auto burn = [](double txDbm, const EwDifficulty& d) {
        RadioEnvironment env;
        env.difficulty = d;
        env.jammers.push_back(place(vesskT(), {3000, 0, 0}));
        RadioSystem rs = lrSystem(txDbm);
        rs.setEnvironment(&env);
        for (double x = 1500; x <= 3000; x += 20)
            if (!hold(rs, env, {x, 0, 30}, 0.5).control.valid) return 3000 - x;
        return 0.0;
    };
    const double low = burn(20, realistico()), high = burn(30, realistico()), easy = burn(20, recluta());
    REPORT("Vessk-T (10 W per banda) sul bersaglio a 3 km: comando perso a %.0f m dal disturbatore con 100 mW, %.0f m con 1 W; livello Recluta %.0f m\n",
           low, high, easy);
    CHECK(low > 100 && low < 1500);
    CHECK(high < low * 0.75);  // più potenza = ci si avvicina di più
    CHECK(easy < low * 0.6);
}

TEST(ew_doppia_banda_resiste_al_disturbo_su_una_banda) {
    const Vec3 drone{3000, 0, 50};
    RadioEnvironment env;
    env.jammers.push_back(place(vesskT(), {3200, 0, 0}));  // 868 MHz e 5,8 GHz, non 2,4 GHz
    RadioSystem single = lrSystem();
    single.setEnvironment(&env);
    RadioSystem dual(defaultGroundStation({0, 0, 2}), defaultDroneRadio(), ondalinkDualLow(), 2, ondalinkA58());
    const AntennaMount st24{arcspireD24(), {0, 0, 1}, {0, 0, 1}, {0, 0, 1}, 0, 0.5};
    const AntennaMount dr24{arcspireD24(), {0, 0, 1}, {0, 0, 1}, {0, 0, 1}, 10, 0.3};
    dual.setSecondaryControl(ondalinkDualHigh(), 1, st24, 27, dr24);
    dual.setEnvironment(&env);
    const RadioStatus s = hold(single, env, drone, 3), d = hold(dual, env, drone, 3);
    REPORT("disturbo su 868 MHz: solo LR comando %s; Dual 868 LQ %.0f%%, 2,4 GHz LQ %.0f%% → comando %s\n",
           s.control.valid ? "valido" : "perso", d.controlLinks[0].lqPercent, d.controlLinks[1].lqPercent,
           d.control.valid ? "valido" : "perso");
    CHECK(!s.control.valid);
    CHECK(d.controlLinks.size() == 2 && !d.controlLinks[0].valid && d.controlLinks[1].valid && d.control.valid);
}

TEST(ew_il_video_si_disturba_alla_stazione) {
    const Vec3 drone{3000, 0, 50};
    RadioEnvironment nearTarget, nearStation;
    nearTarget.jammers.push_back(place(vesskT(), {3200, 0, 0}));
    nearStation.jammers.push_back(place(vesskT(), {0, 300, 0}));
    RadioSystem a = lrSystem(), b = lrSystem();
    a.setEnvironment(&nearTarget);
    b.setEnvironment(&nearStation);
    const RadioStatus t = hold(a, nearTarget, drone, 1), s = hold(b, nearStation, drone, 1);
    REPORT("Vessk-T vicino al bersaglio: video SNR %.1f dB, comando %s; vicino alla stazione: video SNR %.1f dB (%s), comando %s\n",
           t.video.snrDb, t.control.valid ? "valido" : "perso", s.video.snrDb, s.video.lost ? "perso" : "visibile",
           s.control.valid ? "valido" : "perso");
    CHECK(!t.video.lost && !t.control.valid);  // il video arriva alla stazione, il comando al drone no
    CHECK(s.video.lost && s.control.valid);
}

TEST(ew_disturbatore_a_scansione_intermittente) {
    RadioEnvironment env;
    env.jammers.push_back(place(ostrelS(), {3200, 0, 0}));
    RadioSystem rs = lrSystem();
    rs.setEnvironment(&env);
    double minLq = 100, maxLq = 0;
    int invalid = 0;
    RadioStatus st;
    for (int k = 0; k < 40; ++k) {
        st = hold(rs, env, {3000, 0, 50}, 0.1);
        if (k > 10) { minLq = std::min(minLq, st.control.lqPercent); maxLq = std::max(maxLq, st.control.lqPercent); }
        invalid += !st.control.valid;
    }
    REPORT("Ostrel-S a scansione (finestra 20 MHz, 0,25 s): LQ fra %.0f%% e %.0f%%, comando non valido in %d campioni su 40\n", minLq, maxLq, invalid);
    CHECK(minLq > 20 && maxLq < 95);
    CHECK(invalid <= 4);
}

TEST(ew_disturbatore_reattivo) {
    RadioEnvironment env;
    env.jammers.push_back(place(dravoR(), {3000, 0, 0}));
    RadioSystem rs = lrSystem();
    rs.setEnvironment(&env);
    const RadioStatus far = hold(rs, env, {500, 0, 50}, 2);
    const bool farOn = env.jammers[0].transmitting;
    hold(rs, env, {2700, 0, 30}, 0.2);
    const bool quickOn = env.jammers[0].transmitting;
    const RadioStatus near = hold(rs, env, {2700, 0, 30}, 1.5);
    const bool nearOn = env.jammers[0].transmitting;
    hold(rs, env, {500, 0, 50}, 8);  // il drone torna lontano: dopo il mantenimento il disturbatore tace
    REPORT("Dravo-R: drone a 2,5 km acceso %d (comando %s); a 300 m acceso dopo 0,2 s %d, dopo 1,7 s %d (comando %s); tornato lontano acceso %d\n",
           farOn, far.control.valid ? "valido" : "perso", quickOn, nearOn, near.control.valid ? "valido" : "perso", env.jammers[0].transmitting);
    CHECK(!farOn && far.control.valid);
    CHECK(!quickOn);                     // tempo di reazione
    CHECK(nearOn && !near.control.valid);
    CHECK(!env.jammers[0].transmitting);
}

TEST(ew_disturbo_e_falsificazione_gps) {
    RadioEnvironment env;
    env.jammers.push_back(place(sordakG(), {0, 0, 0}));
    env.jammers[0].transmitting = true;
    env.step(0.01, {});
    const GnssEw at1 = env.gnssAt({1000, 0, 50}, Quat{}, 50), at10 = env.gnssAt({10000, 0, 50}, Quat{}, 50),
                 at40 = env.gnssAt({40000, 0, 50}, Quat{}, 50);
    REPORT("Sordak-G: J/S %.0f dB a 1 km (disturbo %.2f), %.0f dB a 10 km (%.2f), %.0f dB a 40 km (%.2f)\n", at1.jsDb, at1.jamming,
           at10.jsDb, at10.jamming, at40.jsDb, at40.jamming);
    CHECK(at1.jamming > 1);
    CHECK(at10.jamming > 0 && at10.jamming < 1);
    CHECK(at40.jamming == 0);

    RadioEnvironment spoof;
    spoof.spoofers.push_back(lunevG({0, 0, 0}, {350, -120, 0}));
    const GnssEw s2 = spoof.gnssAt({2000, 0, 60}, Quat{}, 60), s15 = spoof.gnssAt({15000, 0, 60}, Quat{}, 60);
    SensorEnvironment se;
    s2.applyTo(se);
    REPORT("Lunev-G: a 2 km falsifica %d (scostamento %.0f m), a 15 km %d\n", s2.spoofing, s2.spoofOffset.norm(), s15.spoofing);
    CHECK(s2.spoofing && se.gpsSpoofing && (se.gpsSpoofOffset - Vec3{350, -120, 0}).norm() < 1e-9);
    CHECK(!s15.spoofing);
    // Insieme: il disturbo forte sommerge anche il falso segnale.
    spoof.jammers.push_back(place(sordakG(), {2000, 300, 0}));
    spoof.step(0.01, {});
    CHECK(!spoof.gnssAt({2000, 0, 60}, Quat{}, 60).spoofing);
}

TEST(ew_rumore_delle_linee_elettriche) {
    RadioEnvironment env;
    env.noiseLines.push_back({{-500, 20, 10}, {500, 20, 10}});
    const LinkEnd rx{{0, 0, 2}, Quat{}, 2, {arcspireD868()}};
    const double i868 = env.interferenceDbm(rx, Band::around(868e6, 500e3)), t868 = thermalNoiseDbm(500e3, 6);
    const double i58 = env.interferenceDbm(rx, Band::around(5.8e9, 20e6)), t58 = thermalNoiseDbm(20e6, 8);
    LinkEnd far = rx;
    far.position = {0, -400, 2};
    const double f868 = env.interferenceDbm(far, Band::around(868e6, 500e3));
    REPORT("linea elettrica a 22 m: a 868 MHz +%.1f dB sul rumore termico, a 5,8 GHz %.1f dB; a 420 m a 868 MHz %.1f dB\n", i868 - t868,
           i58 - t58, f868 - t868);
    CHECK(i868 > t868 + 6);
    CHECK(i58 < t58 - 3);
    CHECK(f868 < i868 - 10);
}

TEST(ew_analizzatore_di_spettro_e_goniometria) {
    RadioEnvironment env;
    const Vec3 jammerPos{2000, 1000, 0};
    env.jammers.push_back(place(vesskT(), jammerPos));
    env.step(0.01, {});
    RadioSystem rs = lrSystem();
    const auto ours = rs.emissions({1500, 0, 60}, Quat{}, 60);
    const SpectrumTrace tr = sweepSpectrum(env, orvelOmni(), {0, 0, 2}, Quat{}, 2, ours);
    const auto peaks = findPeaks(tr, 6);
    bool p868 = false, p58 = false;
    for (const auto& p : peaks) {
        p868 |= p.centerHz > 850e6 && p.centerHz < 930e6;
        p58 |= p.centerHz > 5650e6 && p.centerHz < 5950e6;
    }
    const Band b868{850e6, 930e6};
    const BearingScan s1 = scanBearing(env, orvelDirectional(), {0, 0, 2}, 2, b868, 2);
    const BearingScan s2 = scanBearing(env, orvelDirectional(), {0, 2000, 2}, 2, b868, 2);
    const auto fix = intersectBearings({0, 0, 2}, s1.bestAzimuthRad, {0, 2000, 2}, s2.bestAzimuthRad);
    const double err = fix ? std::hypot(fix->x - jammerPos.x, fix->y - jammerPos.y) : 1e9;
    REPORT("spettro 0,4–6 GHz: %zu picchi (disturbatore a 868 MHz %d, nostro video a 5,8 GHz %d); rilevamenti %.0f° e %.0f°, incrocio a %.0f m dal disturbatore\n",
           peaks.size(), p868, p58, s1.bestAzimuthRad * kRad2Deg, s2.bestAzimuthRad * kRad2Deg, err);
    CHECK(p868 && p58);
    CHECK_NEAR(s1.bestAzimuthRad * kRad2Deg, 26.6, 4);
    CHECK(err < 250);
}

TEST(ew_il_nemico_localizza_la_stazione) {
    auto timeToLocate = [](double txDbm, const EwDifficulty& d) {
        RadioEnvironment env;
        env.difficulty = d;
        env.dfSensors.push_back(pelkDF("Pelk-DF nord", {5000, 2000, 0}));
        env.dfSensors.push_back(pelkDF("Pelk-DF sud", {5000, -2000, 0}));
        RadioSystem rs = lrSystem(txDbm);
        const std::string name = "stazione: comando Ondalink LR";
        for (double t = 0; t < 3600; t += 1.0) {
            env.step(1.0, rs.emissions({3000, 0, 60}, Quat{}, 60));
            if (const EmitterTrack* tr = env.track(name); tr && tr->located) return tr->locatedAtS;
        }
        return 1e9;
    };
    const double w1 = timeToLocate(30, realistico()), w01 = timeToLocate(20, realistico()), easy = timeToLocate(30, recluta());
    REPORT("due goniometri Pelk-DF a 5,4 km: stazione individuata in %.0f s con 1 W, %.0f s con 100 mW; livello Recluta con 1 W: %s\n", w1,
           w01, easy > 1e8 ? "mai in un'ora" : std::to_string(static_cast<int>(easy)).append(" s").c_str());
    CHECK(w1 > 120 && w1 < 900);
    CHECK(w01 > 2 * w1);
    CHECK(easy > 3 * w1);

    // Spostare la stazione azzera le misure del nemico.
    RadioEnvironment env;
    env.dfSensors.push_back(pelkDF("Pelk-DF nord", {5000, 2000, 0}));
    env.dfSensors.push_back(pelkDF("Pelk-DF sud", {5000, -2000, 0}));
    RadioSystem rs = lrSystem(30);
    for (int t = 0; t < 200; ++t) env.step(1.0, rs.emissions({3000, 0, 60}, Quat{}, 60));
    const double before = env.track("stazione: comando Ondalink LR")->errorM;
    rs.station().position = {-300, 400, 2};
    env.step(1.0, rs.emissions({3000, 0, 60}, Quat{}, 60));
    const double after = env.track("stazione: comando Ondalink LR")->errorM;
    REPORT("dopo 200 s l'errore del nemico è %.0f m; spostata la stazione di 500 m riparte da %.0f m\n", before, after);
    CHECK(after > 3 * before);
}

TEST(ew_ciclo_di_lavoro_e_autonomia) {
    RadioEnvironment env;
    JammerSpec duty = vesskT();
    duty.dutyCycle = 0.5;
    env.jammers.push_back(place(duty, {0, 0, 0}));
    env.jammers.push_back(place(skell(), {0, 0, 0}));
    int on = 0;
    for (int k = 0; k < 1000; ++k) {
        env.step(0.01, {});
        on += env.jammers[0].transmitting;
    }
    for (int k = 0; k < 1900; ++k) env.step(1.0, {});
    REPORT("ciclo di lavoro 50%%: in trasmissione %d campioni su 1000; Skell scarico dopo %.0f s di trasmissione: %d\n", on,
           env.jammers[1].onTime, env.jammers[1].batteryEmpty);
    CHECK_RANGE(on, 450, 550);
    CHECK(env.jammers[1].batteryEmpty && !env.jammers[1].transmitting);
    for (const auto& e : env.activeEmissions()) CHECK(e.name.rfind("Skell", 0) != 0);  // lo Skell scarico non emette più
}
