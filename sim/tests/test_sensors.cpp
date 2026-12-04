// Test della fase 5: sensori realistici, vibrazioni e filtro RPM, stima d'assetto, quota e posizione,
// disturbo e falsificazione del GPS, bussola.
#include "test.hpp"
#include "mfm/presets.hpp"
#include "mfm/virtual_pilot.hpp"

using namespace mfm;

namespace {
constexpr double kDt = 0.001;

PilotInput sticks(FlightMode mode, double thr, double roll = 0, double pitch = 0) {
    PilotInput in;
    in.armSwitch = true;
    in.mode = mode;
    in.throttle = thr;
    in.roll = roll;
    in.pitch = pitch;
    return in;
}

void armInFlight(Drone& d, const Environment& env, const Vec3& pos, FlightMode mode) {
    d.resetInFlight(pos);
    PilotInput in = sticks(mode, 0);
    d.step(in, env, kDt);
}

double horiz(const Vec3& a, const Vec3& b) { return std::hypot(a.x - b.x, a.y - b.y); }
}  // namespace

TEST(giroscopio_rumore_e_deriva) {
    Environment env;
    Drone d(presets::vespra7(0.6));
    double sx = 0, sxx = 0;
    const int n = 5000;
    for (int i = 0; i < n; ++i) {
        d.step(PilotInput{}, env, kDt);
        const double g = d.telemetry().gyroMeasuredDps.x - d.telemetry().gyroDps.x;
        sx += g; sxx += g * g;
    }
    const double mean = sx / n, sd = std::sqrt(sxx / n - mean * mean);
    REPORT("giroscopio a terra, asse x: deriva %.2f °/s, rumore %.3f °/s\n", mean, sd);
    CHECK_RANGE(sd, 0.10, 0.20);
    CHECK(std::fabs(mean) < 1.5);
}

TEST(vibrazioni_crescono_con_lo_sbilanciamento) {
    auto vibration = [](double imbalance) {
        Environment env;
        DroneConfig c = presets::vespra7(0.6);
        c.propImbalance.assign(4, imbalance);
        Drone d(c);
        armInFlight(d, env, {0, 0, 50}, FlightMode::AltHold);
        double s = 0;
        int n = 0;
        for (int i = 0; i < 4000; ++i) {
            d.step(sticks(FlightMode::AltHold, 0.5), env, kDt);
            if (i > 2000) { const double e = d.telemetry().gyroMeasuredDps.x - d.telemetry().gyroDps.x; s += e * e; ++n; }
        }
        return std::sqrt(s / n);
    };
    const double a = vibration(1.0), b = vibration(5.0);
    REPORT("errore del giroscopio in hovering: eliche nuove %.2f °/s, eliche sbilanciate ×5 %.2f °/s\n", a, b);
    CHECK(b > 2.5 * a);
}

TEST(filtro_rpm_riduce_rumore_e_calore) {
    auto run = [](bool rpmFilter, double& motorTemp) {
        Environment env;
        DroneConfig c = presets::vespra7(0.6);
        c.propImbalance.assign(4, 4.0);  // eliche visibilmente sbilanciate
        c.fc.rpmFilter.enabled = rpmFilter;
        Drone d(c);
        d.soakTemperature(15, 15);
        armInFlight(d, env, {0, 0, 50}, FlightMode::AltHold);
        LowPass smooth;
        double s = 0;
        int n = 0;
        for (int i = 0; i < 60000; ++i) {
            d.step(sticks(FlightMode::AltHold, 0.5), env, kDt);
            const double cmd = d.telemetry().motorCommand[0];
            const double hf = cmd - smooth.apply(cmd, 20.0, kDt);
            if (i > 10000) { s += hf * hf; ++n; }
        }
        motorTemp = d.telemetry().motorTempC[0];
        return std::sqrt(s / n);
    };
    double tOn, tOff;
    const double on = run(true, tOn), off = run(false, tOff);
    REPORT("rumore sul comando motore (oltre 20 Hz): con filtro RPM %.4f, senza %.4f; motore dopo 60 s %.1f / %.1f °C\n", on, off, tOn, tOff);
    CHECK(off > 1.5 * on);
    CHECK(tOff > tOn);
}

TEST(stima_d_assetto_dopo_manovre) {
    Environment env;
    Drone d(presets::vespra7(0.0));
    armInFlight(d, env, {0, 0, 80}, FlightMode::Acro);
    VirtualPilot p;
    p.targetAltitude = 80;
    p.baseThrottle = 0.30;
    for (int i = 0; i < 3000; ++i) d.step(p.command(d.telemetry(), kDt), env, kDt);
    const double calmTilt = d.telemetry().tiltErrorDeg, calmHead = d.telemetry().headingErrorDeg;
    double worst = 0;
    for (int flip = 0; flip < 3; ++flip) {
        PilotInput in = sticks(FlightMode::Acro, 0.3, 1.0);
        for (int i = 0; i < 560; ++i) { d.step(in, env, kDt); worst = std::max(worst, d.telemetry().tiltErrorDeg); }
        for (int i = 0; i < 1500; ++i) d.step(p.command(d.telemetry(), kDt), env, kDt);
    }
    for (int i = 0; i < 10000; ++i) d.step(p.command(d.telemetry(), kDt), env, kDt);
    const auto& t = d.telemetry();
    REPORT("errore d'inclinazione: hovering %.2f°, massimo nei 3 flip %.2f°, dopo 10 s %.2f°; errore di rotta %.2f° → %.2f°\n",
           calmTilt, worst, t.tiltErrorDeg, calmHead, t.headingErrorDeg);
    CHECK(calmTilt < 1.0);
    CHECK(worst < 6.0);
    // Il rumore della velocità GPS usata per compensare le accelerazioni lascia ~1° che si riassorbe in decine di secondi.
    CHECK(t.tiltErrorDeg < 2.0);
    CHECK(t.headingErrorDeg < 3.0);
}

TEST(deriva_dell_orizzonte_senza_gps) {
    // Senza GPS l'accelerazione laterale inganna l'accelerometro: in ANGOLO il drone si inclina più del richiesto.
    auto hold = [](bool gps) {
        Environment env;
        env.gpsAvailable = gps;
        Drone d(presets::vespra7(0.6));
        armInFlight(d, env, {0, 0, 80}, FlightMode::Angle);
        for (int i = 0; i < 3000; ++i) d.step(sticks(FlightMode::Angle, 0.37), env, kDt);
        for (int i = 0; i < 3000; ++i) d.step(sticks(FlightMode::Angle, 0.40, 0.5), env, kDt);
        return d.telemetry().roll;
    };
    const double withGps = hold(true), noGps = hold(false);
    REPORT("stick 50%% in ANGOLO per 3 s: con GPS %.1f°, senza GPS %.1f° (richiesti 30°)\n", withGps, noGps);
    CHECK_NEAR(withGps, 30, 2.0);
    CHECK(noGps > withGps + 1.5);
}

TEST(quota_stimata_e_errore_del_barometro_in_velocita) {
    Environment env;
    Drone d(presets::vespra7(0.6));
    armInFlight(d, env, {0, 0, 50}, FlightMode::Position);
    for (int i = 0; i < 30000; ++i) d.step(sticks(FlightMode::Position, 0.5), env, kDt);
    const double hold = d.telemetry().position.z;
    for (int i = 0; i < 15000; ++i) d.step(sticks(FlightMode::Position, 0.5, 0, 1.0), env, kDt);  // 12 m/s in avanti
    const auto& t = d.telemetry();
    REPORT("quota vera in hovering %.2f m; in avanti a %.1f m/s %.2f m (il barometro legge alto con l'aria veloce)\n",
           hold, std::hypot(t.velocity.x, t.velocity.y), t.position.z);
    CHECK_NEAR(hold, 50, 0.6);
    CHECK_RANGE(50 - t.position.z, 0.3, 3.0);
}

TEST(posizione_con_gps_reale) {
    Environment env;
    Drone d(presets::vespra7(0.6));
    armInFlight(d, env, {0, 0, 30}, FlightMode::Position);
    double maxDrift = 0, maxEstErr = 0;
    for (int i = 0; i < 60000; ++i) {
        d.step(sticks(FlightMode::Position, 0.5), env, kDt);
        if (i > 3000) { maxDrift = std::max(maxDrift, horiz(d.telemetry().position, {0, 0, 0})); maxEstErr = std::max(maxEstErr, d.telemetry().positionErrorM); }
    }
    REPORT("POSIZIONE per 60 s con GPS reale: scostamento vero massimo %.2f m, errore di stima massimo %.2f m\n", maxDrift, maxEstErr);
    CHECK(maxDrift < 4.0);
    CHECK(maxEstErr < 4.0);
}

TEST(disturbo_gps_e_riacquisizione) {
    Environment env;
    Drone d(presets::vespra7(0.6));
    armInFlight(d, env, {0, 0, 40}, FlightMode::Position);
    for (int i = 0; i < 3000; ++i) d.step(sticks(FlightMode::Position, 0.5), env, kDt);
    env.sensorEnv.gpsJamming = 5.0;
    double lostAt = -1;
    for (int i = 0; i < 15000; ++i) {
        d.step(sticks(FlightMode::Position, 0.5), env, kDt);
        if (lostAt < 0 && d.telemetry().gpsFallback) lostAt = i * kDt;
    }
    env.sensorEnv.gpsJamming = 0;
    double backAt = -1;
    for (int i = 0; i < 40000; ++i) {
        d.step(sticks(FlightMode::Position, 0.5), env, kDt);
        if (backAt < 0 && !d.telemetry().gpsFallback) backAt = i * kDt;
    }
    REPORT("disturbo GPS: fix perso dopo %.1f s (ripiego su QUOTA); tornato %.1f s dopo la fine del disturbo, %d satelliti\n",
           lostAt, backAt, d.telemetry().gpsSatellites);
    CHECK_RANGE(lostAt, 0.5, 6.0);
    CHECK_RANGE(backAt, 3.0, 30.0);
}

TEST(falsificazione_gps_porta_via_il_drone) {
    Environment env;
    Drone d(presets::vespra7(0.6));
    armInFlight(d, env, {0, 0, 40}, FlightMode::Position);
    for (int i = 0; i < 3000; ++i) d.step(sticks(FlightMode::Position, 0.5), env, kDt);
    env.sensorEnv.gpsSpoofing = true;
    for (int i = 0; i < 20000; ++i) {
        env.sensorEnv.gpsSpoofOffset = {i * kDt * 1.0, 0, 0};  // il falsificatore sposta la posizione apparente verso est a 1 m/s
        d.step(sticks(FlightMode::Position, 0.5), env, kDt);
    }
    const auto& t = d.telemetry();
    REPORT("falsificazione per 20 s: posizione vera x = %.1f m, posizione creduta x = %.1f m (il drone crede di essere fermo)\n",
           t.position.x, t.estimatedPosition.x);
    CHECK_RANGE(t.position.x, -25, -14);
    CHECK(std::fabs(t.estimatedPosition.x) < 4.0);
}

TEST(bussola_disturbata_dalla_corrente) {
    SensorSuite s(SensorSpec{});
    SensorEnvironment env;
    double eHover = 0, eFull = 0;
    for (int i = 0; i < 2000; ++i) { eHover += s.magHeading(0, 19, env); eFull += s.magHeading(0, 130, env); }
    eHover = eHover / 2000 * kRad2Deg;
    eFull = eFull / 2000 * kRad2Deg;
    env.magneticAnomalyDeg = 25;
    const double eAnom = s.magHeading(0, 19, env) * kRad2Deg;
    REPORT("errore di rotta della bussola: hovering %.1f°, gas pieno %.1f°, vicino a un'anomalia %.0f°\n", eHover, eFull, eAnom);
    CHECK(eFull > eHover + 4);
    CHECK(eAnom > 20);
}
