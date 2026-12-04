#include "mel/sim_feed.hpp"
#include <algorithm>
#include <cmath>

namespace mel::osd {

namespace {
const char* modeName(mfm::FlightMode m, bool en) {
    switch (m) {
    case mfm::FlightMode::Acro: return "ACRO";
    case mfm::FlightMode::Angle: return en ? "ANGLE" : "ANGOLO";
    case mfm::FlightMode::Horizon: return en ? "HORIZ" : "ORIZZ";
    case mfm::FlightMode::AltHold: return en ? "ALT" : "QUOTA";
    case mfm::FlightMode::Position: return en ? "POS" : "POSIZ";
    }
    return "?";
}
}  // namespace

void SimOsdFeed::sample(const mfm::Drone& d, const FeedInputs& in, double dt) {
    const mfm::DroneTelemetry& t = d.telemetry();
    const mfm::DroneConfig& cfg = d.config();
    const double nan = std::numeric_limits<double>::quiet_NaN();
    OsdData o;
    auto& n = o.num;

    // Armamento: tempo di volo, punto di casa, consumi dall'armamento.
    if (t.armed && !armed_) {
        flightTime_ = 0;
        distance_ = 0;
        mahAtArm_ = t.consumedMah;
        if (t.gpsFix) { home_ = t.estimatedPosition; homeSet_ = true; }
        else if (!homeSet_) home_ = t.estimatedPosition;
    }
    if (t.gpsFix && !homeSet_) { home_ = t.estimatedPosition; homeSet_ = true; }
    armed_ = t.armed;
    if (t.armed) {
        flightTime_ += dt;
        if (t.gpsFix) distance_ += std::hypot(t.estimatedVelocity.x, t.estimatedVelocity.y) * dt;
    }
    n["armato"] = t.armed ? 1 : 0;
    n["tempo_volo"] = flightTime_;
    o.text["modalita"] = modeName(t.activeMode, in.english);
    n["gas_pct"] = in.throttle * 100.0;

    // Energia.
    const int cells = std::max(1, cfg.battery.series);
    n["batt_v"] = t.batteryVoltage;
    n["batt_v_cella"] = t.batteryVoltage / cells;
    n["batt_a"] = t.batteryCurrent;
    n["mah"] = t.consumedMah;
    n["potenza_w"] = t.batteryVoltage * t.batteryCurrent;
    n["batt_temp"] = t.batteryTempC;
    n["brownout"] = t.brownout ? 1 : 0;
    const double k = std::min(1.0, dt / 10.0);
    currentAvg_ += (t.batteryCurrent - currentAvg_) * k;
    const double capMah = cfg.battery.cell.capacityAh * cfg.battery.parallel * 1000.0;
    const double usable = std::max(0.0, t.soc - 0.2) * capMah;  // fino alla riserva del 20%
    n["autonomia_s"] = t.armed && currentAvg_ > 1.0 ? usable / (currentAvg_ * 1000.0 / 3600.0) : nan;
    n["efficienza"] = distance_ > 100 ? (t.consumedMah - mahAtArm_) / (distance_ / 1000.0) : nan;

    // Assetto e navigazione: sempre dalla stima di bordo, con i suoi errori.
    n["rollio"] = t.estimatedRollDeg;
    n["beccheggio"] = -t.estimatedPitchDeg;  // positivo = muso in alto
    const double compass = std::fmod(90.0 - t.estimatedHeadingDeg + 720.0, 360.0);  // x = est, y = nord
    n["prua"] = compass;
    n["satelliti"] = t.gpsSatellites;
    n["gps_fix"] = t.gpsFix ? 1 : 0;
    n["gps_atteso"] = 1;
    n["gps_scarto"] = t.gpsInnovationM;
    n["quota"] = t.estimatedPosition.z - home_.z;
    n["vario"] = t.estimatedVelocity.z;
    if (t.gpsFix) {
        n["velocita_kmh"] = std::hypot(t.estimatedVelocity.x, t.estimatedVelocity.y) * 3.6;
        const double dx = home_.x - t.estimatedPosition.x, dy = home_.y - t.estimatedPosition.y;
        n["casa_distanza"] = std::hypot(dx, dy);
        const double bearing = std::fmod(90.0 - std::atan2(dy, dx) * 180.0 / 3.14159265358979323846 + 720.0, 360.0);
        n["casa_direzione_rel"] = std::fmod(bearing - compass + 720.0, 360.0);  // in senso orario dalla prua
        o.text["coord_zrv"] = zrvCoordinate(t.estimatedPosition.x, t.estimatedPosition.y);
    }
    n["failsafe"] = t.failsafe == mfm::FailsafeStage::None ? 0 : t.failsafe == mfm::FailsafeStage::Guard ? 1 : 2;
    n["failsafe_soccorso"] = cfg.fc.failsafe.procedure == mfm::FailsafeProcedure::Rescue ? 1 : 0;

    // Motori, VTX, vibrazioni.
    double mt = nan;
    for (double c : t.motorTempC) mt = std::isnan(mt) ? c : std::max(mt, c);
    n["motori_temp_max"] = mt;
    n["limitatore"] = t.currentLimitScale < 0.99 ? 1 : 0;
    n["vtx_temp"] = t.vtxTempC;
    n["vtx_riduzione"] = t.vtxPowerFactor < 0.99 ? 1 : 0;
    // Vibrazioni: valore efficace del giroscopio sopra i 20 Hz (le manovre stanno sotto).
    const double a = std::min(1.0, dt * 2.0 * 3.14159265358979323846 * 20.0);
    gyroLp_ = gyroLp_ + (t.gyroMeasuredDps - gyroLp_) * a;
    const mfm::Vec3 hp = t.gyroMeasuredDps - gyroLp_;
    const double kr = std::min(1.0, dt / 0.5);
    vibRms_ = std::sqrt(vibRms_ * vibRms_ + (hp.x * hp.x + hp.y * hp.y + hp.z * hp.z - vibRms_ * vibRms_) * kr);
    // Le vibrazioni di un'elica sana crescono con il quadrato dei giri: il controllore li conosce dalla telemetria degli
    // ESC e normalizza, così un drone carico (giri alti) non sembra danneggiato.
    double rpm2 = 0;
    for (double r : t.motorRpm) rpm2 += (r / 20000.0) * (r / 20000.0);
    rpm2 = t.motorRpm.empty() ? 1.0 : std::max(0.05, rpm2 / static_cast<double>(t.motorRpm.size()));
    vibIndex_ = vibRms_ / rpm2;
    n["vibrazioni"] = t.armed ? vibIndex_ : 0.0;

    // Collegamento.
    if (in.radio) {
        const mfm::ControlStatus& c = in.radio->control;
        n["rssi_dbm"] = c.rssiDbm;
        n["lq"] = c.lqPercent;
        n["snr"] = c.snrDb;
        n["disturbo"] = c.jammed ? 1 : 0;
        if (in.radio->viaRelay) o.text["ripetitore"] = in.radio->relay;
        n["vtx_mw"] = in.vtxPowerMw * t.vtxPowerFactor;
        o.text["canale"] = in.channel;
    }
    if (in.fiber) {
        const mfm::FiberStatus& f = in.fiber->status();
        const double len = in.fiber->spec().lengthM;
        n["fibra_presente"] = 1;
        n["fibra_rimasta_km"] = f.remainingM / 1000.0;
        n["fibra_rimasta_frac"] = len > 0 ? f.remainingM / len : nan;
        n["fibra_tensione_frac"] = f.tensionN / in.fiber->spec().breakTensionN;
        n["fibra_interrotta"] = f.intact ? 0 : 1;
        n["fibra_srotolata_m"] = f.paidOutM;
        if (!in.radio) n["lq"] = f.intact ? 100 : 0;
    }
    if (in.payloadPresent) {
        o.text["spoletta"] = in.fuseArmed ? (in.english ? "ARMED" : "ARMATA") : (in.english ? "SAFE" : "SICURA");
        n["spoletta_armata"] = in.fuseArmed ? 1 : 0;
    }
    o.text["telecamera"] = in.camera;
    n["inclinazione_camera_deg"] = in.cameraUptiltDeg;
    data_ = o;
}

}  // namespace mel::osd
