// Test della fase 6: danni parziali dei componenti, colpi d'elica, distruzione, riparazione, eventi.
#include "test.hpp"
#include "mfm/presets.hpp"
#include "mfm/virtual_pilot.hpp"

using namespace mfm;

namespace {
constexpr double kDt = 0.001;

void run(Drone& d, const Environment& env, const PilotInput& in, double seconds) {
    for (int i = 0; i < int(seconds / kDt); ++i) d.step(in, env, kDt);
}

PilotInput hold(FlightMode mode, double thr) {
    PilotInput in;
    in.armSwitch = true;
    in.mode = mode;
    in.throttle = thr;
    return in;
}

// Caduta da ferma, disarmato, con assetto dato; restituisce gli eventi di danno.
std::vector<DamageEvent> drop(Drone& d, double height, double rollRad, double pitchRad = 0) {
    Environment env;
    d.reset({0, 0, height});
    d.body().state().orientation = Quat::fromEuler(rollRad, pitchRad, 0);
    run(d, env, PilotInput{}, 3.0);
    return d.drainDamageEvents();
}

double gyroErrorRms(Drone& d, const Environment& env, double seconds) {
    double s = 0;
    int n = 0;
    for (int i = 0; i < int(seconds / kDt); ++i) {
        d.step(hold(FlightMode::AltHold, 0.5), env, kDt);
        const double e = d.telemetry().gyroMeasuredDps.x - d.telemetry().gyroDps.x;
        s += e * e; ++n;
    }
    return std::sqrt(s / n);
}
}  // namespace

TEST(appoggio_dolce_senza_danni) {
    Drone d(presets::vespra7(0.6));
    const auto ev = drop(d, 0.35, 0);  // circa 1,2 m/s all'impatto (baricentro a ~0,24 m da fermo)
    CHECK(ev.empty());
    CHECK(d.damage().severityScore() == 0.0);
}

TEST(atterraggio_duro_piega_i_bracci) {
    Drone d(presets::vespra7(0.6));
    const auto ev = drop(d, 1.5, 0);  // circa 4,9 m/s
    double maxBend = 0;
    for (double b : d.damage().armBendDeg) maxBend = std::max(maxBend, b);
    REPORT("caduta da 1,5 m: %zu eventi, piegatura massima dei bracci %.1f°, distrutto %d\n", ev.size(), maxBend, d.damage().destroyed);
    CHECK(!ev.empty());
    CHECK_RANGE(maxBend, 1.0, 14.9);
    CHECK(!d.damage().destroyed);
    // Si vola ancora: il controllore compensa la spinta deviata.
    Environment env;
    d.resetInFlight({0, 0, 30});
    PilotInput in = hold(FlightMode::AltHold, 0);
    d.step(in, env, kDt);
    run(d, env, hold(FlightMode::AltHold, 0.5), 8.0);
    REPORT("in volo con i bracci piegati: inclinazione %.1f°, imbardata %.0f°/s, quota %.1f m\n", d.telemetry().tilt, d.telemetry().gyroDps.z, d.telemetry().position.z);
    CHECK(d.telemetry().tilt < 8.0);
    CHECK(std::fabs(d.telemetry().gyroDps.z) < 30.0);
}

TEST(colpo_d_elica_vicino_al_suolo) {
    Environment env;
    Drone d(presets::vespra7(0.0));
    d.resetInFlight({0, 0, 0.12});
    d.body().state().orientation = Quat::fromEuler(40 * kDeg2Rad, 0, 0);
    PilotInput in = hold(FlightMode::Acro, 0);
    d.step(in, env, kDt);
    run(d, env, hold(FlightMode::Acro, 0.22), 0.6);  // gas sotto l'hovering: scende inclinato verso il suolo
    const auto ev = d.drainDamageEvents();
    double maxChip = 0;
    int propEvents = 0;
    for (double c : d.damage().propChip) maxChip = std::max(maxChip, c);
    for (const auto& e : ev) propEvents += e.part == DamagePart::Prop;
    REPORT("eliche contro il suolo: %d eventi d'elica, scheggiatura massima %.2f\n", propEvents, maxChip);
    CHECK(propEvents >= 1);
    CHECK(maxChip > 0.05);
}

TEST(elica_scheggiata_vibra_ma_vola) {
    Environment env;
    auto fly = [&](double chip, double& tilt) {
        Drone d(presets::vespra7(0.6));
        DamageState ds;
        ds.resize(4);
        ds.propChip[0] = chip;
        d.setDamage(ds);
        d.resetInFlight({0, 0, 30});
        d.step(hold(FlightMode::AltHold, 0), env, kDt);
        run(d, env, hold(FlightMode::AltHold, 0.5), 3.0);
        const double rms = gyroErrorRms(d, env, 5.0);
        tilt = d.telemetry().tilt;
        return rms;
    };
    double tiltOk, tiltChip;
    const double ok = fly(0.0, tiltOk), chipped = fly(0.5, tiltChip);
    REPORT("errore del giroscopio: eliche integre %.2f °/s, un'elica scheggiata al 50%% %.2f °/s; inclinazione %.1f°\n", ok, chipped, tiltChip);
    CHECK(chipped > 2.0 * ok);
    CHECK(tiltChip < 8.0);
}

TEST(elica_spezzata_perdita_di_controllo) {
    Environment env;
    Drone d(presets::vespra7(0.6));
    DamageState ds;
    ds.resize(4);
    ds.propChip[1] = 1.0;
    d.setDamage(ds);
    d.resetInFlight({0, 0, 60});
    d.step(hold(FlightMode::AltHold, 0), env, kDt);
    double maxTilt = 0, maxYaw = 0;
    for (int i = 0; i < 3000; ++i) {
        d.step(hold(FlightMode::AltHold, 0.5), env, kDt);
        maxTilt = std::max(maxTilt, d.telemetry().tilt);
        maxYaw = std::max(maxYaw, std::fabs(d.telemetry().gyroDps.z));
    }
    REPORT("quadricottero con un'elica spezzata: inclinazione massima %.0f°, imbardata massima %.0f°/s\n", maxTilt, maxYaw);
    CHECK(maxTilt > 60 || maxYaw > 300);
}

TEST(schianto_in_picchiata_distrugge) {
    Environment env;
    Drone d(presets::vespra7(0.6));
    d.resetInFlight({0, 0, 3}, {8, 0, -15});
    d.step(hold(FlightMode::Acro, 0), env, kDt);
    run(d, env, hold(FlightMode::Acro, 0.3), 1.5);
    const auto ev = d.drainDamageEvents();
    bool destroyedEvent = false;
    for (const auto& e : ev) destroyedEvent |= e.destroyedPart && e.severity >= 1.0;
    REPORT("picchiata a 17 m/s contro il suolo: distrutto %d, %zu eventi, motore 0 a %.0f rpm\n", d.telemetry().destroyed, ev.size(), d.telemetry().motorRpm[0]);
    CHECK(d.telemetry().destroyed);
    CHECK(destroyedEvent);
    CHECK(std::fabs(d.telemetry().motorRpm[0]) < 3000);
}

TEST(telecamera_e_antenne) {
    Drone a(presets::vespra7(0.0));
    drop(a, 0.6, 0, 70 * kDeg2Rad);  // atterra sul muso: colpisce la telecamera
    Drone b(presets::vespra7(0.0));
    drop(b, 0.6, kPi);                // capovolto: colpiscono le antenne
    REPORT("sul muso: telecamera spostata di %.1f° (rotta %d); capovolto: antenna VTX −%.0f dB, ricevitore −%.0f dB\n",
           a.damage().cameraTiltShiftDeg, a.damage().cameraBroken, b.damage().vtxAntennaLossDb, b.damage().rxAntennaLossDb);
    CHECK(a.damage().cameraTiltShiftDeg > 0 || a.damage().cameraBroken);
    CHECK(b.damage().vtxAntennaLossDb > 0 || b.damage().rxAntennaLossDb > 0);
}

TEST(usura_del_motore_scalda_di_piu) {
    Environment env;
    auto temp = [&](double wear) {
        Drone d(presets::vespra7(0.6));
        DamageState ds;
        ds.resize(4);
        ds.motorWear.assign(4, wear);
        d.setDamage(ds);
        d.soakTemperature(15, 15);
        d.resetInFlight({0, 0, 30});
        d.step(hold(FlightMode::AltHold, 0), env, kDt);
        run(d, env, hold(FlightMode::AltHold, 0.5), 90.0);
        return d.telemetry().motorTempC[0];
    };
    const double fresh = temp(0.0), worn = temp(1.0);
    REPORT("motore dopo 90 s di hovering: nuovo %.1f °C, cuscinetti consumati %.1f °C\n", fresh, worn);
    CHECK(worn > fresh + 3.0);
}

TEST(danni_persistenti_e_riparazione) {
    Drone d(presets::vespra7(0.6));
    drop(d, 1.5, 0);
    const double before = d.damage().severityScore();
    d.reset({0, 0, 10});                 // nuova sortita: i danni restano
    CHECK_NEAR(d.damage().severityScore(), before, 1e-12);
    d.repair();                          // officina
    CHECK(d.damage().severityScore() == 0.0);
    CHECK(before > 0);
}

TEST(strisciamento_piega_i_bracci_in_versi_opposti) {
    // Atterraggio strisciando in avanti: bracci anteriori destro e sinistro piegati in versi opposti,
    // così le spinte deviate non creano una coppia d'imbardata netta.
    Environment env;
    Drone d(presets::vespra7(0.6));
    d.reset({0, 0, 0.9});
    d.body().state().velocity = {7, 0, -3};
    run(d, env, PilotInput{}, 2.0);
    const auto& tw = d.damage().armTwistDeg;
    double net = 0;
    for (double t : tw) net += t;
    REPORT("torsione dei bracci dopo lo strisciamento: %.1f / %.1f / %.1f / %.1f° (somma %.1f°)\n", tw[0], tw[1], tw[2], tw[3], net);
    CHECK(tw[0] * tw[1] < 0);
    CHECK(std::fabs(net) < 0.5 * (std::fabs(tw[0]) + std::fabs(tw[1]) + std::fabs(tw[2]) + std::fabs(tw[3])) + 0.1);
}
