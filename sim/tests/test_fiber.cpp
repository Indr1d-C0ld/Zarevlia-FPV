// Test della fase R5 del modello radio: fibra ottica (bobina, posa, catenaria, rotture, forze sul drone, visibilità).
#include "test.hpp"
#include "mfm/drone.hpp"
#include "mfm/fiber.hpp"
#include "mfm/presets.hpp"

using namespace mfm;
using namespace mfm::fiber_presets;

namespace {
// Volo cinematico rettilineo: dal punto p con velocità v per "seconds" (si ferma alla rottura).
Vec3 cruise(FiberLink& f, Vec3 p, const Vec3& v, double seconds, double dt = 0.02, const Vec3& wind = {}) {
    for (double t = 0; t < seconds && f.status().intact; t += dt) {
        p = p + v * dt;
        f.step(p, v, dt, wind);
    }
    return p;
}
double breakFraction(double speed, FiberBreakCause cause, int seeds = 20) {
    int n = 0;
    for (int s = 0; s < seeds; ++s) {
        FiberLink f(lumafil10(), {0, 0, 1}, 100 + s);
        cruise(f, {0, 0, 40}, {speed, 0, 0}, 9500.0 / speed, 0.05);
        n += !f.status().intact && f.status().cause == cause;
    }
    return static_cast<double>(n) / seeds;
}
}  // namespace

TEST(fibra_posa_catenaria_e_bobina) {
    FiberLink f(lumafil10(), {0, 0, 1});
    const double m0 = f.status().spoolMassKg;
    const Vec3 end = cruise(f, {0, 0, 30}, {20, 0, 0}, 150);
    const FiberStatus& st = f.status();
    REPORT("3 km a 20 m/s e 30 m: srotolati %.0f m, posati %.0f m, sospesi %.0f m (posa a %.0f m dietro), bobina %.3f → %.3f kg, "
           "tensione %.2f N (forza %.2f, %.2f, %.2f N)\n",
           st.paidOutM, f.laidLengthM(), st.suspendedLengthM, st.touchdownDistanceM, m0, st.spoolMassKg, st.tensionN, st.forceOnDrone.x,
           st.forceOnDrone.y, st.forceOnDrone.z);
    CHECK(st.intact);
    CHECK_NEAR(st.paidOutM, end.x + st.suspendedLengthM - st.touchdownDistanceM, 20);
    CHECK_NEAR(m0 - st.spoolMassKg, st.paidOutM * 8e-5, 1e-6);
    CHECK_RANGE(st.touchdownDistanceM, 60, 200);       // catenaria con 0,3 N di tensione orizzontale
    CHECK(st.forceOnDrone.x < 0 && st.forceOnDrone.z < 0);  // tira indietro e in basso
    CHECK(st.tensionN < 1.0);
    for (const auto& p : f.laid()) CHECK(p.z < 1.01);  // posata a terra
    CHECK(f.control().valid && f.control().latencyMs <= 3 && !f.video().lost && f.video().latencyMs <= 5);
}

TEST(fibra_fine_bobina_e_groviglio) {
    FiberLink f(lumafil10(), {0, 0, 1}, 7);
    f.step({0, 0, 30}, {}, 0.02);
    cruise(f, {0, 0, 30}, {20, 0, 0}, 600, 0.05);
    REPORT("Lumafil 10 a 20 m/s: rotta per %s a %.0f m srotolati\n", fiberBreakCauseName(f.status().cause), f.status().paidOutM);
    CHECK(!f.status().intact);
    CHECK(f.status().cause == FiberBreakCause::SpoolEnd || f.status().paidOutM > 9000);
    FiberSpec noStick = lumafil10();
    noStick.stickSpacingM = 1e9;  // senza adesioni: a questa velocità altrimenti si spezza prima per tensione
    FiberLink fast(noStick, {0, 0, 1});
    cruise(fast, {0, 0, 30}, {48, 0, 0}, 20);
    CHECK(!fast.status().intact && fast.status().cause == FiberBreakCause::SpoolTangle);
    CHECK(!fast.control().valid && fast.video().lost);
}

TEST(fibra_la_velocita_spezza_il_cavo) {
    const double f25 = breakFraction(25, FiberBreakCause::Tension), f40 = breakFraction(40, FiberBreakCause::Tension);
    REPORT("9,5 km di fibra: rotture per tensione %.0f%% a 25 m/s (90 km/h), %.0f%% a 40 m/s (144 km/h)\n", 100 * f25, 100 * f40);
    CHECK(f25 <= 0.15);
    CHECK(f40 >= 0.35);
}

TEST(fibra_tornare_sul_proprio_cavo_lo_taglia_con_le_eliche) {
    int back = 0, side = 0;
    for (int s = 0; s < 20; ++s) {
        FiberLink a(lumafil10(), {0, 0, 1}, 300 + s);
        Vec3 p = cruise(a, {0, 0, 20}, {15, 0, 0}, 30);
        cruise(a, p, {-15, 0, 0}, 8);  // inversione: si vola lungo il cavo appena posato
        back += !a.status().intact && a.status().cause == FiberBreakCause::PropCut;
        FiberLink b(lumafil10(), {0, 0, 1}, 300 + s);
        p = cruise(b, {0, 0, 20}, {15, 0, 0}, 30);
        cruise(b, p, {0, 15, 0}, 8);  // virata di 90°: ci si allontana dal cavo
        side += !b.status().intact && b.status().cause == FiberBreakCause::PropCut;
    }
    REPORT("dopo 450 m: tornando indietro eliche sul cavo in %d casi su 20, virando di lato in %d\n", back, side);
    CHECK(back >= 14);
    CHECK(side <= 3);
}

TEST(fibra_impigliamento_negli_alberi) {
    std::vector<SnagObstacle> treeLine{{{1000, -500, 0}, {1012, 500, 14}, SnagType::Tree}};
    int snagged = 0, broken = 0, clean = 0;
    for (int s = 0; s < 30; ++s) {
        FiberLink f(lumafil10(), {0, 0, 1}, 500 + s);
        f.setObstacles(&treeLine);
        cruise(f, {0, 0, 35}, {20, 0, 0}, 100);
        snagged += f.status().snags > 0;
        broken += !f.status().intact && f.status().cause == FiberBreakCause::Snag;
        FiberLink open(lumafil10(), {0, 0, 1}, 500 + s);
        cruise(open, {0, 0, 35}, {20, 0, 0}, 100);
        clean += open.status().intact && open.status().snags == 0;
    }
    REPORT("filare di alberi alto 14 m sorvolato a 35 m: cavo appoggiato sulle chiome in %d casi su 30, spezzato in %d; campo aperto intatto %d su 30\n",
           snagged, broken, clean);
    CHECK(snagged + broken >= 20);
    CHECK(broken <= 15);
    CHECK(clean == 30);
    // Il cavo appoggiato sulle chiome resta in alto: un veicolo che passa sotto non lo trancia.
    FiberLink f(lumafil10(), {0, 0, 1}, 9);
    f.setObstacles(&treeLine);
    for (int s = 0; s < 50 && f.status().snags == 0; ++s) {
        f = FiberLink(lumafil10(), {0, 0, 1}, 900 + s);
        f.setObstacles(&treeLine);
        cruise(f, {0, 0, 35}, {20, 0, 0}, 100);
    }
    bool elevated = false;
    for (const auto& p : f.laid()) elevated |= p.z > 10;
    CHECK(elevated);
}

TEST(fibra_veicoli_colpi_e_tracce) {
    FiberLink f(lumafil10(), {0, 0, 1});
    cruise(f, {0, 0, 30}, {20, 0, 0}, 100);
    CHECK(!f.vehicleCrossing({500, 50, 0}, {520, 60, 0}, 1.0));  // non attraversa il cavo
    CHECK(!f.cutNear({800, 20, 0}, 3));                          // colpo a 20 m dal cavo
    CHECK(f.traceToStation({1200, 0.8, 0}, 2).has_value());
    CHECK(!f.traceToStation({1200, 50, 0}, 2).has_value());
    // Riflessi: il sole a sud-est, alto 44°; un osservatore in quota a nord-ovest del cavo.
    const Vec3 sun{0.5, -0.5, 0.7}, viewer{900, 400, 250};
    const double day = f.glintMeters(sun, viewer), night = f.glintMeters({0.5, -0.5, -0.2}, viewer),
                 far = f.glintMeters(sun, {900, 6000, 250});
    REPORT("cavo di 2 km: %.1f m di riflessi visti da 500 m di giorno, %.1f m di notte, %.1f m da 6 km\n", day, night, far);
    CHECK(day > 1.0 && night == 0 && far < 0.1 * day);
    CHECK(f.vehicleCrossing({600, -30, 0}, {610, 30, 0}, 1.0));
    CHECK(!f.status().intact && f.status().cause == FiberBreakCause::Vehicle && std::fabs(f.status().breakPoint.y) < 2);
    FiberLink g(lumafil10(), {0, 0, 1});
    cruise(g, {0, 0, 30}, {20, 0, 0}, 100);
    CHECK(g.cutNear({1500, 2, 0}, 3) && g.status().cause == FiberBreakCause::Cut);
    CHECK(std::string(fiberBreakCauseName(FiberBreakCause::PropCut)) == "eliche");
}

TEST(fibra_forze_sul_drone_in_volo) {
    FiberLink f(lumafil10(), {0, 0, 1});
    Drone d(presets::vespraF(1.0, f.status().spoolMassKg));
    const double mass0 = d.totalMass();
    d.resetInFlight({0, 0, 30});
    Environment env;
    env.windWorld = {0, 6, 0};  // vento al traverso
    PilotInput in;
    in.armSwitch = true;
    in.mode = FlightMode::AltHold;
    d.step(in, env, 0.001);
    in.throttle = 0.5;
    in.pitch = 0.45;
    double maxTension = 0, minZ = 1e9, maxZ = -1e9;
    for (int i = 0; i < 40000; ++i) {
        const auto& s = d.body().state();
        const Vec3 exitPos = s.position + s.orientation.rotate(d.config().fiberExitPosition - d.body().massProperties().centerOfMass);
        f.step(exitPos, s.velocity, 0.001, env.windWorld);
        env.externalForceWorld = f.status().forceOnDrone;
        env.externalForcePointBody = d.config().fiberExitPosition;
        d.setSpoolMass(f.status().spoolMassKg);
        d.step(in, env, 0.001);
        maxTension = std::max(maxTension, f.status().tensionN);
        if (i > 5000) { minZ = std::min(minZ, s.position.z); maxZ = std::max(maxZ, s.position.z); }
    }
    const auto& t = d.telemetry();
    REPORT("Vespra-F in AltHold per 40 s con vento laterale di 6 m/s: %.0f m srotolati a %.1f m/s, tensione massima %.2f N, quota %.1f–%.1f m, "
           "massa %.3f → %.3f kg, fibra %s\n",
           f.status().paidOutM, f.status().payoutSpeed, maxTension, minZ, maxZ, mass0, d.totalMass(), f.status().intact ? "intatta" : "rotta");
    CHECK(f.status().intact);
    CHECK(f.status().paidOutM > 300);
    CHECK(maxTension < 3.0);
    CHECK(maxZ - minZ < 8);
    CHECK(d.totalMass() < mass0);
    CHECK(!t.destroyed);
}
