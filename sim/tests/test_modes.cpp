// Test della fase 2: modalità livellate, quota, posizione, failsafe, tartaruga, contatto col suolo.
#include "test.hpp"
#include "mfm/presets.hpp"
#include "mfm/virtual_pilot.hpp"

using namespace mfm;

namespace {
constexpr double kDt = 0.001;
constexpr double kHover = 0.364;  // Vespra-7 con carico (dal banco prova)

DroneConfig cfgLoaded() {
    DroneConfig c = presets::vespra7(0.6);
    c.fc.hoverThrottle = kHover;
    return c;
}

// Arma in volo alla posizione data (punto di casa = posizione d'armamento) e porta il gas al valore dato.
void armInAir(Drone& d, const Environment& env, const Vec3& pos, FlightMode mode) {
    d.reset(pos);
    PilotInput in;
    in.armSwitch = true;
    in.throttle = 0;
    in.mode = mode;
    d.step(in, env, kDt);
}

void run(Drone& d, const Environment& env, PilotInput in, double seconds) {
    for (int i = 0; i < int(seconds / kDt); ++i) d.step(in, env, kDt);
}

PilotInput sticks(FlightMode mode, double thr, double roll = 0, double pitch = 0, double yaw = 0) {
    PilotInput in;
    in.armSwitch = true;
    in.mode = mode;
    in.throttle = thr;
    in.roll = roll; in.pitch = pitch; in.yaw = yaw;
    return in;
}

double horiz(const Vec3& a, const Vec3& b) { return std::hypot(a.x - b.x, a.y - b.y); }
}  // namespace

TEST(gas_del_gamepad_con_frizione) {
    CHECK_NEAR(gamepadThrottle(0.0, FlightMode::Angle, 0.36), 0.36, 1e-12);   // centro = hovering
    CHECK_NEAR(gamepadThrottle(1.0, FlightMode::Angle, 0.36), 1.0, 1e-12);
    CHECK_NEAR(gamepadThrottle(-1.0, FlightMode::Angle, 0.36), 0.0, 1e-12);
    CHECK_NEAR(gamepadThrottle(0.0, FlightMode::AltHold, 0.36), 0.5, 1e-12);  // centro = quota mantenuta
}

TEST(tpa_attenua_il_termine_d) {
    FlightController fc(cfgLoaded().fc, presets::quadX(0.15));
    CHECK_NEAR(fc.tpaFactor(0.30), 1.0, 1e-12);
    CHECK_NEAR(fc.tpaFactor(1.0), 0.35, 1e-12);
    CHECK_NEAR(fc.tpaFactor(0.675), 0.675, 1e-12);
}

TEST(appoggio_a_terra_in_quiete) {
    Environment env;
    Drone d(cfgLoaded());
    run(d, env, PilotInput{}, 3.0);
    const auto& t = d.telemetry();
    REPORT("a terra dopo 3 s: vz %.4f m/s, inclinazione %.2f°, contatto %d\n", t.velocity.z, t.tilt, t.onGround);
    CHECK(t.onGround);
    CHECK_NEAR(t.velocity.z, 0, 0.01);
    CHECK(t.tilt < 1.0);
}

TEST(armamento_bloccato_se_inclinato) {
    Environment env;
    Drone d(cfgLoaded());
    d.reset({0, 0, 10}, 0, 40 * kDeg2Rad);
    PilotInput in;
    in.armSwitch = true;
    d.step(in, env, kDt);
    CHECK(!d.telemetry().armed);
}

TEST(modalita_angolo) {
    Environment env;
    Drone d(cfgLoaded());
    armInAir(d, env, {0, 0, 50}, FlightMode::Angle);
    run(d, env, sticks(FlightMode::Angle, kHover, 0.5), 2.0);
    const double rollHeld = d.telemetry().roll;
    run(d, env, sticks(FlightMode::Angle, kHover), 1.0);
    REPORT("stick 50%%: rollio %.1f° (atteso 30°); rilasciato: %.2f°\n", rollHeld, d.telemetry().roll);
    CHECK_NEAR(rollHeld, 30.0, 2.0);
    CHECK_NEAR(d.telemetry().roll, 0, 2.0);
}

TEST(modalita_orizzonte) {
    Environment env;
    Drone d(cfgLoaded());
    d.reset({0, 0, 50}, 0, 20 * kDeg2Rad);
    PilotInput in = sticks(FlightMode::Horizon, 0);
    d.step(in, env, kDt);  // armamento (inclinazione 20° < 25°)
    run(d, env, sticks(FlightMode::Horizon, kHover), 1.0);
    const double leveled = d.telemetry().roll;
    double turned = 0;
    for (int i = 0; i < 1000; ++i) { d.step(sticks(FlightMode::Horizon, 0.4, 1.0), env, kDt); turned += d.telemetry().gyroDps.x * kDt; }
    REPORT("orizzonte: livellato a %.2f°; a stick pieno ruota di %.0f° in 1 s\n", leveled, turned);
    CHECK(d.telemetry().armed);
    CHECK_NEAR(leveled, 0, 2.0);
    CHECK(turned > 360);
}

TEST(mantenimento_di_quota) {
    Environment env;
    Drone d(cfgLoaded());
    armInAir(d, env, {0, 0, 50}, FlightMode::AltHold);
    run(d, env, sticks(FlightMode::AltHold, 0.5), 15.0);
    const double z1 = d.telemetry().position.z;
    run(d, env, sticks(FlightMode::AltHold, 1.0), 3.0);
    const double climb = d.telemetry().velocity.z;
    run(d, env, sticks(FlightMode::AltHold, 0.5), 3.0);
    const double z2 = d.telemetry().position.z;
    run(d, env, sticks(FlightMode::AltHold, 0.5), 5.0);
    const auto& t = d.telemetry();
    REPORT("quota dopo 15 s %.2f m; salita a stick pieno %.2f m/s; nuova quota %.2f → %.2f m; hovering stimato %.3f\n",
           z1, climb, z2, t.position.z, t.hoverEstimate);
    CHECK_NEAR(z1, 50, 0.5);
    CHECK_NEAR(climb, 5.0, 1.0);
    CHECK_NEAR(t.position.z, z2, 0.5);
    CHECK_NEAR(t.velocity.z, 0, 0.3);
    CHECK_NEAR(t.hoverEstimate, kHover, 0.06);
}

TEST(mantenimento_di_posizione_nel_vento) {
    Environment env;
    env.windWorld = {5, 0, 0};
    Drone d(cfgLoaded());
    armInAir(d, env, {0, 0, 50}, FlightMode::Position);
    run(d, env, sticks(FlightMode::Position, 0.5), 20.0);
    const double drift = horiz(d.telemetry().position, {0, 0, 0});
    run(d, env, sticks(FlightMode::Position, 0.5, 0, 0.5), 6.0);
    const double speed = d.telemetry().velocity.x;
    REPORT("vento 5 m/s: scostamento dopo 20 s %.2f m, quota %.2f m; stick avanti 50%%: %.1f m/s (atteso 6)\n",
           drift, d.telemetry().position.z, speed);
    CHECK(drift < 2.0);
    CHECK_NEAR(speed, 6.0, 1.5);
}

TEST(posizione_senza_gps_ripiega_sulla_quota) {
    Environment env;
    env.windWorld = {5, 0, 0};
    env.gpsAvailable = false;
    Drone d(cfgLoaded());
    armInAir(d, env, {0, 0, 50}, FlightMode::Position);
    run(d, env, sticks(FlightMode::Position, 0.5), 10.0);
    const auto& t = d.telemetry();
    REPORT("senza GPS: modalità effettiva %s, deriva %.1f m in 10 s, quota %.2f m\n",
           t.activeMode == FlightMode::AltHold ? "QUOTA" : "altro", horiz(t.position, {0, 0, 0}), t.position.z);
    CHECK(t.gpsFallback);
    CHECK(t.activeMode == FlightMode::AltHold);
    CHECK(horiz(t.position, {0, 0, 0}) > 10.0);
    CHECK_NEAR(t.position.z, 50, 1.0);
}

TEST(failsafe_ripristino_nel_primo_stadio) {
    Environment env;
    Drone d(cfgLoaded());
    armInAir(d, env, {0, 0, 30}, FlightMode::AltHold);
    run(d, env, sticks(FlightMode::AltHold, 0.5), 2.0);
    PilotInput lost = sticks(FlightMode::AltHold, 0.5);
    lost.linkValid = false;
    run(d, env, lost, 0.5);
    CHECK(d.telemetry().failsafe == FailsafeStage::Guard);
    run(d, env, sticks(FlightMode::AltHold, 0.5), 0.1);
    CHECK(d.telemetry().failsafe == FailsafeStage::None);
    CHECK(d.telemetry().armed);
}

TEST(failsafe_atterraggio) {
    Environment env;
    Drone d(cfgLoaded());
    armInAir(d, env, {0, 0, 20}, FlightMode::AltHold);
    run(d, env, sticks(FlightMode::AltHold, 0.5), 2.0);
    PilotInput lost = sticks(FlightMode::AltHold, 0.5);
    lost.linkValid = false;
    double t = 0;
    bool sawProcedure = false;
    while (d.telemetry().armed && t < 40) { d.step(lost, env, kDt); t += kDt; sawProcedure |= d.telemetry().failsafe == FailsafeStage::Procedure; }
    REPORT("atterraggio da 20 m: disarmato dopo %.1f s, a terra %d, inclinazione %.1f°\n", t, d.telemetry().onGround, d.telemetry().tilt);
    CHECK(sawProcedure);
    CHECK(!d.telemetry().armed);
    CHECK(d.telemetry().onGround);
    CHECK_RANGE(t, 12, 25);
}

TEST(failsafe_caduta) {
    Environment env;
    DroneConfig c = cfgLoaded();
    c.fc.failsafe.procedure = FailsafeProcedure::Drop;
    Drone d(c);
    armInAir(d, env, {0, 0, 20}, FlightMode::Angle);
    PilotInput lost = sticks(FlightMode::Angle, kHover);
    lost.linkValid = false;
    run(d, env, lost, 0.9);
    CHECK(d.telemetry().armed);
    run(d, env, lost, 0.2);
    CHECK(!d.telemetry().armed);
}

TEST(failsafe_rientro_automatico) {
    Environment env;
    env.windWorld = {3, 2, 0};
    DroneConfig c = cfgLoaded();
    c.fc.failsafe.procedure = FailsafeProcedure::Rescue;
    Drone d(c);
    armInAir(d, env, {0, 0, 20}, FlightMode::Position);  // casa = (0, 0, 20)
    run(d, env, sticks(FlightMode::Position, 0.5), 1.0);
    d.body().state().position = {120, 60, 25};          // il drone si è allontanato
    PilotInput lost = sticks(FlightMode::Position, 0.5);
    lost.linkValid = false;
    double t = 0, maxAlt = 0;
    while (d.telemetry().armed && t < 90) { d.step(lost, env, kDt); t += kDt; maxAlt = std::max(maxAlt, d.telemetry().position.z); }
    const double dist = horiz(d.telemetry().position, {0, 0, 0});
    REPORT("rientro da 134 m: disarmato dopo %.1f s a %.1f m da casa, quota massima %.1f m\n", t, dist, maxAlt);
    CHECK(!d.telemetry().armed);
    CHECK(dist < 6.0);
    CHECK(maxAlt > 45.0);
}

TEST(rientro_senza_gps_diventa_atterraggio) {
    Environment env;
    env.gpsAvailable = false;
    DroneConfig c = cfgLoaded();
    c.fc.failsafe.procedure = FailsafeProcedure::Rescue;
    Drone d(c);
    armInAir(d, env, {0, 0, 15}, FlightMode::AltHold);
    run(d, env, sticks(FlightMode::AltHold, 0.5), 1.0);
    PilotInput lost = sticks(FlightMode::AltHold, 0.5);
    lost.linkValid = false;
    double t = 0, maxAlt = 0;
    while (d.telemetry().armed && t < 40) { d.step(lost, env, kDt); t += kDt; maxAlt = std::max(maxAlt, d.telemetry().position.z); }
    CHECK(!d.telemetry().armed);
    CHECK(maxAlt < 16.0);  // nessuna salita di rientro
}

TEST(modalita_tartaruga) {
    Environment env;
    Drone d(cfgLoaded());
    d.placeOnGround(0, 0, kPi);  // capovolto
    run(d, env, PilotInput{}, 1.0);
    const double tilt0 = d.telemetry().tilt;
    PilotInput in;
    in.armSwitch = true;
    in.turtleSwitch = true;
    d.step(in, env, kDt);
    CHECK(d.telemetry().armed && d.telemetry().turtle);
    // Tecnica del pilota: stick finché il drone è sul fianco (90°), poi rilascio; se ricade, si riprova.
    double t = 0;
    int attempts = 0;
    for (; attempts < 3 && d.telemetry().tilt > 20; ++attempts) {
        in.roll = 1.0;
        while (d.telemetry().tilt > 90 && t < 10) { d.step(in, env, kDt); t += kDt; }
        in.roll = 0;
        run(d, env, in, 1.5);
    }
    REPORT("tartaruga: raddrizzato in %d tentativo/i, %.2f s di stick; inclinazione finale %.1f° (partenza %.0f°)\n", attempts, t, d.telemetry().tilt, tilt0);
    CHECK(tilt0 > 150);
    CHECK(attempts <= 2);
    CHECK(d.telemetry().tilt < 20);
}
