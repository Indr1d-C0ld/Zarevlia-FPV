// Test degli urti con gli ostacoli: distanze delle primitive, muro, tronco vicino senza contatto, chioma.
#include "test.hpp"
#include "mfm/presets.hpp"

using namespace mfm;

namespace {
constexpr double kDt = 0.001;

PilotInput hold(double thr) {
    PilotInput in;
    in.armSwitch = true;
    in.mode = FlightMode::AltHold;
    in.throttle = thr;
    return in;
}

// Drone in volo a 5 m di quota con la velocità data, armato in QUOTA e con i comandi al centro.
Drone flying(const Vec3& velocity, const Environment& env) {
    Drone d(presets::vespra7(0.6));
    d.resetInFlight({0, 0, 5}, velocity);
    d.step(hold(0), env, kDt);
    return d;
}

void run(Drone& d, const Environment& env, double seconds) {
    for (int i = 0; i < int(seconds / kDt); ++i) d.step(hold(0.5), env, kDt);
}

Obstacle box(const Vec3& c, const Vec3& h, double yawRad = 0) {
    Obstacle o;
    o.center = c;
    o.halfExtents = h;
    o.orientation = Quat::fromEuler(0, 0, yawRad);
    return o;
}
}  // namespace

TEST(ostacoli_distanze_delle_primitive) {
    Vec3 n;
    const Obstacle b = box({0, 0, 0}, {1, 1, 1});
    CHECK_NEAR(obstacleDistance(b, {2, 0, 0}, &n), 1.0, 1e-9);
    CHECK_NEAR(n.x, 1.0, 1e-3);
    CHECK_NEAR(obstacleDistance(b, {0, 0, 0}), -1.0, 1e-9);
    CHECK_NEAR(obstacleDistance(b, {2, 2, 0}), std::sqrt(2.0), 1e-9);
    // Scatola lunga ruotata di 90°: la dimensione lunga va lungo y.
    const Obstacle r = box({0, 0, 0}, {3, 0.5, 1}, kPi / 2);
    CHECK_NEAR(obstacleDistance(r, {0, 4, 0}), 1.0, 1e-9);
    CHECK_NEAR(obstacleDistance(r, {2, 0, 0}), 1.5, 1e-9);
    Obstacle cyl;
    cyl.shape = ObstacleShape::Cylinder;
    cyl.halfExtents = {0.5, 0.5, 5};
    CHECK_NEAR(obstacleDistance(cyl, {1, 0, 0}, &n), 0.5, 1e-9);
    CHECK_NEAR(n.x, 1.0, 1e-3);
    CHECK_NEAR(obstacleDistance(cyl, {0, 0, 6}), 1.0, 1e-9);
    Obstacle cone;
    cone.shape = ObstacleShape::Cone;
    cone.halfExtents = {2, 2, 3};          // base di raggio 2 a z = −3, punta a z = +3
    CHECK_NEAR(obstacleDistance(cone, {0, 0, 4}), 1.0, 1e-9);
    CHECK(obstacleDistance(cone, {0, 0, 0}) < 0);
    CHECK(obstacleDistance(cone, {1.5, 0, 2}) > 0);   // a z = 2 il raggio è 1/3 di metro
    CHECK(obstacleDistance(cone, {0.9, 0, -2}) < 0);  // a z = −2 il raggio è 1,67 m
}

TEST(ostacoli_il_muro_ferma_il_drone) {
    std::vector<Obstacle> obs{box({3, 0, 5}, {0.25, 5, 5})};   // faccia del muro a x = 2,75
    Environment env;
    env.obstacles = &obs;
    Drone d = flying({10, 0, 0}, env);
    double maxX = 0;
    int contacts = 0;
    for (int i = 0; i < 1500; ++i) {
        d.step(hold(0.5), env, kDt);
        maxX = std::max(maxX, d.telemetry().position.x);
        contacts = std::max(contacts, d.telemetry().obstacleContacts);
    }
    const auto ev = d.drainDamageEvents();
    REPORT("muro a 10 m/s: x massima %.2f m (faccia a 2,75), %d punti a contatto, %zu eventi di danno, punteggio %.2f\n", maxX,
           contacts, ev.size(), d.damage().severityScore());
    CHECK(maxX < 2.75);                // il baricentro resta davanti alla faccia: il telaio non la attraversa
    CHECK(contacts > 0);
    CHECK(!ev.empty());
    CHECK(d.telemetry().position.x < 2.7);
}

TEST(ostacoli_tronco_vicino_senza_contatto) {
    Obstacle trunk;
    trunk.shape = ObstacleShape::Cylinder;
    trunk.center = {0.8, 0, 5};
    trunk.halfExtents = {0.2, 0.2, 6};   // superficie a 0,6 m dal drone: più del raggio del telaio con le eliche
    std::vector<Obstacle> obs{trunk};
    Environment env;
    env.obstacles = &obs;
    Drone d = flying({}, env);
    run(d, env, 3.0);
    CHECK(d.drainDamageEvents().empty());
    CHECK(d.telemetry().obstacleContacts == 0);
    CHECK(d.damage().severityScore() == 0.0);
    CHECK_NEAR(d.telemetry().position.x, 0.0, 0.3);
}

TEST(ostacoli_la_chioma_frena_e_scheggia_le_eliche) {
    Obstacle crown;
    crown.shape = ObstacleShape::Cone;
    crown.material = ObstacleMaterial::Foliage;
    crown.center = {6, 0, 6};
    crown.halfExtents = {3, 3, 5};       // a quota 5 m (1 m sotto il centro) il raggio è 1,8 m: si entra a x ≈ 4,2
    std::vector<Obstacle> obs{crown};
    Environment env;
    env.obstacles = &obs;
    Drone d = flying({10, 0, 0}, env);
    bool entered = false;
    double speedInside = 1e9;
    for (int i = 0; i < 2000; ++i) {
        d.step(hold(0.5), env, kDt);
        if (d.telemetry().inFoliage) {
            entered = true;
            speedInside = std::min(speedInside, std::hypot(d.telemetry().velocity.x, d.telemetry().velocity.y));
        }
    }
    double chip = 0;
    for (double c : d.damage().propChip) chip = std::max(chip, c);
    REPORT("chioma a 10 m/s: velocità minima dentro %.1f m/s, x finale %.1f m, scheggiatura massima delle eliche %.2f\n", speedInside,
           d.telemetry().position.x, chip);
    CHECK(entered);
    CHECK(speedInside < 3.0);
    CHECK(chip > 0.1);
    CHECK(d.telemetry().position.x > 4.0);    // non rimbalza indietro come contro un muro
}
