// Test della fase R2 del modello radio: profilo del percorso, diffrazione, vegetazione, edifici.
#include "test.hpp"
#include "mfm/radio_path.hpp"

using namespace mfm;
using namespace mfm::radio_presets;

namespace {
SyntheticWorld hillWorld(double x0, double height, double sigma) {
    SyntheticWorld w;
    w.terrain = [=](double x, double) { return height * std::exp(-(x - x0) * (x - x0) / (2 * sigma * sigma)); };
    return w;
}
double loss(const SyntheticWorld& w, const Vec3& a, const Vec3& b, double f, Season s = Season::Summer, PathLoss* out = nullptr) {
    const PathLoss pl = profileLoss(w.sample(a, b, 5.0), f, s);
    if (out) *out = pl;
    return pl.totalDb;
}
}  // namespace

TEST(radio_diffrazione_spigolo_singolo) {
    CHECK_NEAR(knifeEdgeLossDb(0.0), 6.03, 0.02);
    CHECK_NEAR(knifeEdgeLossDb(-0.78), 0.0, 1e-9);
    CHECK_NEAR(knifeEdgeLossDb(2.4), 20.5, 0.1);
    CHECK(knifeEdgeLossDb(-0.5) > 0 && knifeEdgeLossDb(-0.5) < 6);  // zona di Fresnel parzialmente ostruita
}

TEST(radio_profilo_libero_come_suolo_piatto) {
    SyntheticWorld flat;
    PathLoss pl;
    const double l = loss(flat, {0, 0, 2}, {5000, 0, 50}, 868e6, Season::Summer, &pl);
    REPORT("percorso libero di 5 km a 868 MHz: profilo %.1f dB, suolo piatto %.1f dB, linea di vista %d\n", l, flatEarthPathLossDb(5000, 868e6, 2, 50), pl.lineOfSight);
    CHECK_NEAR(l, flatEarthPathLossDb(5000, 868e6, 2, 50), 1.0);
    CHECK(pl.lineOfSight);
}

TEST(radio_collina_e_quota) {
    const SyntheticWorld flat, hill = hillWorld(1500, 60, 200);
    const double base = loss(flat, {0, 0, 2}, {3000, 0, 20}, 868e6);
    PathLoss pl;
    const double behind = loss(hill, {0, 0, 2}, {3000, 0, 20}, 868e6, Season::Summer, &pl);
    const double above = loss(hill, {0, 0, 2}, {3000, 0, 250}, 868e6) - loss(flat, {0, 0, 2}, {3000, 0, 250}, 868e6);
    const double v58 = loss(hill, {0, 0, 2}, {3000, 0, 20}, 5.8e9) - loss(flat, {0, 0, 2}, {3000, 0, 20}, 5.8e9);
    REPORT("collina di 60 m a metà strada, drone a 20 m: +%.1f dB a 868 MHz (diffrazione %.1f dB), +%.1f dB a 5,8 GHz; drone a 250 m: +%.1f dB\n",
           behind - base, pl.diffractionDb, v58, above);
    CHECK(behind - base > 15);
    CHECK(v58 > behind - base + 3);   // a frequenza più alta la diffrazione costa di più
    CHECK(above < 3);                  // salendo si torna in vista
}

TEST(radio_vegetazione_e_stagioni) {
    SyntheticWorld forest;
    forest.boxes.push_back({{400, -500, 0}, {550, 500, 20}, Clutter::Vegetation});  // filare/bosco profondo 150 m, alto 20 m
    const SyntheticWorld flat;
    auto extra = [&](double f, Season s, double alt) {
        return loss(forest, {0, 0, 2}, {1000, 0, alt}, f, s) - loss(flat, {0, 0, 2}, {1000, 0, alt}, f, s);
    };
    const double s868 = extra(868e6, Season::Summer, 8), s58 = extra(5.8e9, Season::Summer, 8), w58 = extra(5.8e9, Season::Winter, 8);
    const double high = extra(5.8e9, Season::Summer, 150);
    REPORT("bosco di 150 m, drone a 8 m: +%.1f dB a 868 MHz, +%.1f dB a 5,8 GHz d'estate, +%.1f dB d'inverno; drone a 150 m: +%.1f dB\n",
           s868, s58, w58, high);
    CHECK(s58 > s868);
    CHECK(w58 < s58);
    CHECK(high < 3);
}

TEST(radio_edifici_e_materiali) {
    auto building = [](WallMaterial m) {
        SyntheticWorld w;
        w.boxes.push_back({{300, -15, 0}, {330, 15, 25}, Clutter::Building, m});  // edificio di 30 m, alto 25 m
        return w;
    };
    const SyntheticWorld flat;
    auto extra = [&](WallMaterial m, double f) {
        return loss(building(m), {0, 0, 2}, {600, 0, 5}, f) - loss(flat, {0, 0, 2}, {600, 0, 5}, f);
    };
    const double glass = extra(WallMaterial::Glass, 5.8e9), concrete = extra(WallMaterial::ReinforcedConcrete, 5.8e9);
    const double concrete868 = extra(WallMaterial::ReinforcedConcrete, 868e6);
    REPORT("edificio di 30 m fra stazione e drone basso: vetro +%.1f dB, cemento armato +%.1f dB a 5,8 GHz; cemento armato a 868 MHz +%.1f dB\n",
           glass, concrete, concrete868);
    CHECK(concrete > glass + 5);
    CHECK(concrete868 < concrete);
}

TEST(radio_curvatura_terrestre) {
    const SyntheticWorld flat;
    PathLoss near, far;
    loss(flat, {0, 0, 2}, {5000, 0, 5}, 868e6, Season::Summer, &near);
    loss(flat, {0, 0, 2}, {30000, 0, 5}, 868e6, Season::Summer, &far);
    REPORT("antenne a 2 m e 5 m: a 5 km %.1f dB (suolo piatto %.1f), a 30 km %.1f dB (suolo piatto %.1f, orizzonte radio %.1f km), vista %d/%d\n",
           near.totalDb, flatEarthPathLossDb(5000, 868e6, 2, 5), far.totalDb, flatEarthPathLossDb(30000, 868e6, 2, 5),
           radioHorizonM(2, 5) / 1000, near.lineOfSight, far.lineOfSight);
    CHECK(near.diffractionDb < 3);
    CHECK(near.lineOfSight);
    CHECK(!far.lineOfSight);  // il rigonfiamento terrestre taglia il raggio diretto
    CHECK(far.totalDb >= flatEarthPathLossDb(30000, 868e6, 2, 5) - 0.5);
    // Una cresta di 20 m a metà di 30 km resterebbe sotto la linea diretta (31 m); la curvatura (+13 m) la porta sopra.
    PathLoss ridgeFar;
    SyntheticWorld ridge;
    ridge.boxes.push_back({{14990, -100, 0}, {15010, 100, 20}, Clutter::Building, WallMaterial::Metal});
    loss(ridge, {0, 0, 2}, {30000, 0, 60}, 868e6, Season::Summer, &ridgeFar);
    PathLoss flatFar;
    loss(flat, {0, 0, 2}, {30000, 0, 60}, 868e6, Season::Summer, &flatFar);
    REPORT("cresta di 20 m a metà di 30 km, drone a 60 m: nu %.2f, vista %d, +%.1f dB sul suolo liscio (domina la riflessione)\n",
           ridgeFar.worstNu, ridgeFar.lineOfSight, ridgeFar.totalDb - flatFar.totalDb);
    CHECK(!ridgeFar.lineOfSight);
    CHECK(flatFar.lineOfSight);
}

TEST(radio_dietro_la_collina_cede_prima_il_video) {
    SyntheticWorld world = hillWorld(800, 45, 120);
    GroundStation gs = defaultGroundStation({0, 0, 2});
    RadioSystem rs(gs, defaultDroneRadio(), ondalinkLR(), 2, ondalinkD58());
    rs.setPathLossProvider(makePathLossProvider(world));
    auto at = [&](double alt) {
        RadioStatus st;
        for (int i = 0; i < 1500; ++i) st = rs.step({1800, 0, alt}, Quat{}, alt, 0.001);
        return st;
    };
    const RadioStatus low = at(12), high = at(150);
    REPORT("drone a 1,8 km dietro una collina di 45 m: a 12 m comando LQ %.0f%%, video %s (SNR %.1f dB); a 150 m comando %.0f%%, video %s (SNR %.1f dB)\n",
           low.control.lqPercent, low.video.lost ? "perso" : (low.video.frozen ? "congelato" : "ok"), low.video.snrDb,
           high.control.lqPercent, high.video.lost ? "perso" : "ok", high.video.snrDb);
    CHECK(low.control.valid);
    CHECK(low.video.lost || low.video.frozen);
    CHECK(!high.video.lost && !high.video.frozen);
}
