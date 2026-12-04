// Modelli della stazione di terra Orvel GCS.
#include "test.hpp"
#include "mel/gcs.hpp"
#include "mfm/fiber.hpp"
#include "mfm/radio_path.hpp"

using namespace mel::gcs;
using namespace mfm;
using namespace mfm::radio_presets;

namespace {
CoverageRequest baseRequest(const SyntheticWorld* w, double alt) {
    CoverageRequest r;
    r.station = defaultGroundStation({0, 0, 2});
    r.drone = defaultDroneRadio();
    r.control = ondalinkLR();
    r.controlMode = 1;  // 50 Hz
    r.video = ondalinkA58();
    r.altitudeAgl = alt;
    r.minX = -1500; r.maxX = 3500; r.minY = -1500; r.maxY = 1500; r.cellM = 100;
    if (w) {
        r.ground = [w](double x, double y) { return w->groundAt(x, y); };
        r.pathLoss = makePathLossProvider(*w);
    }
    return r;
}
}  // namespace

TEST(gcs_copertura_dietro_la_collina_e_con_la_quota) {
    SyntheticWorld hill;
    hill.terrain = [](double x, double y) { return 45.0 * std::exp(-((x - 800) * (x - 800) + y * y) / (2 * 150.0 * 150.0)); };
    const CoverageMap low = computeCoverage(baseRequest(&hill, 12)), high = computeCoverage(baseRequest(&hill, 150));
    const CoverageMap flat = computeCoverage(baseRequest(nullptr, 12));
    const auto& behind = low.atPos(1800, 0);
    const auto& side = low.atPos(1500, 900);  // la congiungente passa a ~480 m dal centro della collina
    auto unusable = [](const CoverageMap& m) { return m.fraction(CoverageState::VideoLost) + m.fraction(CoverageState::ControlLost); };
    REPORT("copertura a 12 m: dietro la collina comando +%.0f dB, video SNR %.0f dB (stato %d); di lato video SNR %.0f dB (stato %d); "
           "area inutilizzabile %.0f%% (suolo piatto %.0f%%), a 150 m %.0f%%\n",
           behind.controlMarginDb, behind.videoSnrDb, static_cast<int>(behind.state), side.videoSnrDb, static_cast<int>(side.state),
           100 * unusable(low), 100 * unusable(flat), 100 * unusable(high));
    CHECK(behind.state == CoverageState::VideoLost);  // il comando a 868 MHz passa, il video a 5,8 GHz no
    CHECK(side.state != CoverageState::VideoLost && side.state != CoverageState::ControlLost);
    CHECK(unusable(low) > unusable(flat) + 0.03);
    CHECK(unusable(high) < unusable(low));
    CHECK(high.atPos(1800, 0).state != CoverageState::VideoLost && high.atPos(1800, 0).state != CoverageState::ControlLost);
}

TEST(gcs_copertura_segue_il_puntamento_delle_antenne) {
    CoverageRequest r = baseRequest(nullptr, 30);
    r.minX = -6000; r.maxX = 6000; r.minY = -300; r.maxY = 300; r.cellM = 200;
    r.station.videoRx.resize(1);  // solo il pannello (8,5 dBi, 70°) puntato verso +x
    const CoverageMap m = computeCoverage(r);
    REPORT("pannello puntato a est: video a 5 km davanti SNR %.0f dB, dietro %.0f dB\n", m.atPos(5000, 0).videoSnrDb, m.atPos(-5000, 0).videoSnrDb);
    CHECK(m.atPos(5000, 0).videoSnrDb > m.atPos(-5000, 0).videoSnrDb + 15);
}

TEST(gcs_incrocio_dei_rilevamenti) {
    const Vec3 truth{2000, 1000, 0};
    Rng rng(5);
    int inside = 0, trials = 200;
    double errSum = 0;
    for (int k = 0; k < trials; ++k) {
        std::vector<Bearing> bs;
        for (const Vec3 p : {Vec3{0, 0, 0}, Vec3{0, 2500, 0}, Vec3{1200, -800, 0}}) {
            Bearing b;
            b.from = p;
            b.sigmaRad = 2.0 * 3.14159265 / 180;
            b.azimuthRad = std::atan2(truth.y - p.y, truth.x - p.x) + rng.gaussian() * b.sigmaRad;
            bs.push_back(b);
        }
        const Fix f = triangulate(bs);
        CHECK(f.valid && f.used == 3);
        errSum += std::hypot(f.position.x - truth.x, f.position.y - truth.y);
        inside += mahalanobis(f, truth) < 2.45;  // 95% per due dimensioni
    }
    REPORT("3 rilevamenti con 2° di errore a ~2 km: errore medio %.0f m, verità dentro l'ellisse al 95%% in %d casi su %d\n", errSum / trials,
           inside, trials);
    CHECK(errSum / trials < 80);
    CHECK(inside > 0.85 * trials && inside < 0.995 * trials + 1);
    // Due rilevamenti quasi paralleli: nessun incrocio affidabile.
    CHECK(!triangulate({{{0, 0, 0}, 0.3, 0.03}, {{0, 50, 0}, 0.301, 0.03}}).valid);
    // Un rilevamento che punta dalla parte opposta viene scartato.
    const Fix f = triangulate({{{0, 0, 0}, std::atan2(1000.0, 2000.0), 0.03},
                               {{0, 2500, 0}, std::atan2(-1500.0, 2000.0), 0.03},
                               {{4000, 1000, 0}, 0.0, 0.03}});  // punta verso est, lontano dal bersaglio
    CHECK(f.valid && f.used == 2 && std::hypot(f.position.x - 2000, f.position.y - 1000) < 30);
}

TEST(gcs_goniometria_con_l_analizzatore) {
    RadioEnvironment env;
    Jammer j;
    j.spec = ew_presets::vesskT();
    j.position = {2000, 1000, 0};
    env.jammers.push_back(j);
    env.step(0.01, {});
    Rng rng(9);
    std::vector<Bearing> bs;
    for (const Vec3 p : {Vec3{0, 0, 2}, Vec3{0, 2500, 2}, Vec3{900, -900, 2}})
        if (auto b = measureBearing(env, ew_presets::orvelDirectional(), p, 2, {850e6, 930e6}, rng)) bs.push_back(*b);
    const Fix f = triangulate(bs);
    REPORT("Vessk-T goniometrato da 3 punti: %zu rilevamenti (σ %.1f°), posizione stimata a %.0f m dal vero, ellisse %.0f × %.0f m\n",
           bs.size(), bs.empty() ? 0.0 : bs[0].sigmaRad * 57.3, std::hypot(f.position.x - 2000, f.position.y - 1000), f.semiMajorM, f.semiMinorM);
    CHECK(bs.size() == 3 && f.valid);
    CHECK(std::hypot(f.position.x - 2000, f.position.y - 1000) < 250);
    // Nessun segnale in banda: nessun rilevamento.
    CHECK(!measureBearing(env, ew_presets::orvelDirectional(), {0, 0, 2}, 2, {2400e6, 2485e6}, rng));
}

TEST(gcs_stima_del_rischio_di_localizzazione) {
    auto run = [](double txDbm, double seconds, bool move = false) {
        RadioSystem rs(defaultGroundStation({0, 0, 2}), defaultDroneRadio(), ondalinkLR(), 2, ondalinkA58());
        rs.station().controlTxPowerDbm = txDbm;
        RiskEstimator est;
        RiskStatus s;
        for (double t = 0; t < seconds; t += 1.0) {
            if (move && t >= seconds / 2 && t < seconds / 2 + 1) rs.station().position = {200, 300, 2};
            s = est.step(rs.station().position, 0, rs.emissions({3000, 0, 60}, Quat{}, 60), 1.0);
        }
        return s;
    };
    const RiskStatus w1 = run(30, 120), w01 = run(20, 120), moved = run(30, 120, true);
    REPORT("rischio dopo 2 min: con 1 W errore stimato %.0f m, localizzazione fra %.0f s; con 100 mW %.0f m, fra %.0f s; "
           "spostandosi a metà riparte da %.0f s sul posto (errore %.0f m)\n",
           w1.estimatedErrorM, w1.timeToLocateS, w01.estimatedErrorM, w01.timeToLocateS, moved.timeOnPositionS, moved.estimatedErrorM);
    CHECK(w1.heard && w1.timeToLocateS < w01.timeToLocateS);
    CHECK(w1.emittedJ > 9 * w01.emittedJ);
    CHECK(moved.timeOnPositionS <= 61 && moved.estimatedErrorM > w1.estimatedErrorM);
    // Stazione che riceve soltanto (drone in fibra, nessun trasmettitore a terra): nessun rischio.
    RiskEstimator quiet;
    const RiskStatus q = quiet.step({0, 0, 2}, 0, {}, 60);
    CHECK(!q.heard && q.timeToLocateS > 1e8 && q.emittedJ == 0);
}

TEST(gcs_eta_dei_dati_della_telemetria) {
    auto meanAge = [](double lq) {
        TelemetryChannel ch(3);
        double sum = 0, maxAge = 0;
        for (int i = 0; i < 11000; ++i) {  // 1 s di avvio, poi 10 s a 1 kHz
            ch.step(0.001, 100, lq);
            if (i < 1000) continue;
            sum += ch.ageS();
            maxAge = std::max(maxAge, ch.ageS());
        }
        return std::make_pair(sum / 10000, maxAge);
    };
    const auto good = meanAge(100), poor = meanAge(30), lost = meanAge(0);
    REPORT("età dei dati con telemetria 1:8 a 100 Hz: LQ 100%% media %.2f s (max %.2f), LQ 30%% media %.2f s (max %.2f), "
           "collegamento perso: %s\n",
           good.first, good.second, poor.first, poor.second, ageText(lost.second).c_str());
    CHECK(good.second <= 0.081);
    CHECK(poor.first > 2 * good.first);
    CHECK(lost.second > 1e8);
    CHECK(ageText(1e9) == "mai" && ageText(1e9, true) == "never");
    CHECK(ageText(0.4) == "adesso" && ageText(12.7) == "12 s fa" && ageText(190) == "3 min fa" && ageText(12.7, true) == "12 s ago");
}

TEST(gcs_punto_probabile_di_rottura_della_fibra) {
    FiberLink f(fiber_presets::lumafil10(), {0, 0, 1});
    Track track;
    Vec3 p{0, 0, 30};
    double t = 0;
    auto fly = [&](const Vec3& v, double s) {
        for (double k = 0; k < s; k += 0.05) {
            p = p + v * 0.05;
            f.step(p, v, 0.05);
            track.add(p, t += 0.05);
        }
    };
    fly({20, 0, 0}, 50);   // 1 km verso est
    fly({0, 20, 0}, 40);   // 800 m verso nord
    const Vec3 cut = f.laid()[f.laid().size() * 2 / 3];
    f.cutNear(cut, 3);
    // Il riflettometro della stazione misura la fibra fino alla rottura; la GCS la riporta lungo la traccia di volo.
    const Vec3 est = track.pointAt(f.status().breakDistanceM);
    REPORT("fibra tagliata in (%.0f, %.0f) dopo %.0f m srotolati: il riflettometro misura %.0f m, la GCS stima il punto in (%.0f, %.0f), errore %.0f m\n",
           cut.x, cut.y, f.status().paidOutM, f.status().breakDistanceM, est.x, est.y, std::hypot(est.x - cut.x, est.y - cut.y));
    CHECK(!f.status().intact && f.status().cause == FiberBreakCause::Cut);  // la virata di 90° non spezza la fibra
    CHECK(f.status().breakDistanceM < f.status().paidOutM - 500);
    CHECK(std::hypot(est.x - cut.x, est.y - cut.y) < 40);
    CHECK(std::hypot(track.pointAt(1000).x - 1000, track.pointAt(1000).y) < 10);
}
