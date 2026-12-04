#include "mfm/relay.hpp"

namespace mfm {

double Relay::remainingS() const {
    if (!alive) return 0.0;
    if (spec.batteryWh <= 0 || spec.radioPowerW <= 0) return 1e12;
    return std::max(0.0, spec.batteryWh - energyUsedWh) * 3600.0 / spec.radioPowerW;
}

namespace relay_presets {
namespace {
AntennaMount vertical(const AntennaSpec& a, double extraLossDb = 0.5) { return {a, {0, 0, 1}, {0, 0, 1}, {0, 0, 1}, 0, extraLossDb}; }
AntennaSpec circular33() { return {"Arcspire C33-R", AntennaType::CircularOmni, 2.0, 360, 0, Polarization::RHCP}; }
RelaySpec base(const char* name) {
    using namespace radio_presets;
    RelaySpec r;
    r.name = name;
    r.upControlRx = vertical(arcspireD868());
    r.upVideoTx = vertical(circular33());
    r.downControlTx = vertical(arcspireD868());
    r.downVideoRx = vertical(arcspireC58R());
    r.downControl = ondalinkLRRelay();
    r.upVideo = ondalinkD33();
    return r;
}
}  // namespace

VideoRadioSpec ondalinkD33() { return {"Ondalink D33", VideoSystem::Digital, 3.3e9, 20e6, 6, 28, 8}; }
ControlRadioSpec ondalinkLRRelay() {
    ControlRadioSpec s = radio_presets::ondalinkLR();
    s.name = "Ondalink LR (ripetitore)";
    s.freqHz = 915e6;
    return s;
}
RelaySpec torviR() {
    RelaySpec r = base("Torvi-R");
    r.radioPowerW = 20;
    r.batteryWh = 250;  // ~12 h
    return r;
}
RelaySpec celvoA() {
    RelaySpec r = base("Celvo-A");
    r.downControlPowerDbm = 30;
    r.upVideoPowerDbm = 33;
    r.radioPowerW = 45;
    r.batteryWh = 0;  // alimentato dal cavo
    return r;
}
RelaySpec albatraRelay() {
    RelaySpec r = base("Albatra-M");
    r.upVideoPowerDbm = 33;  // 2 W: tratta lunga verso la stazione
    r.radioPowerW = 35;
    r.batteryWh = 0;  // dalla batteria del velivolo
    return r;
}
}  // namespace relay_presets

// ---------------------------------------------------------------- Drone madre
MotherDrone::MotherDrone(const MotherDroneSpec& s, const Vec3& position, double headingRad)
    : spec_(s), bays_(static_cast<size_t>(std::max(0, s.slots))), pos_(position), target_(position), heading_(headingRad),
      airspeed_(s.cruiseSpeed), targetAlt_(position.z), targetSpeed_(s.cruiseSpeed) {
    relay_.spec = s.relay.name.empty() ? relay_presets::albatraRelay() : s.relay;
    relay_.position = pos_;
    relay_.heightAgl = pos_.z;
    vel_ = Vec3{std::cos(heading_), std::sin(heading_), 0} * airspeed_;
}

double MotherDrone::payloadKg() const {
    double m = 0;
    for (const auto& b : bays_) if (b.loaded) m += b.massKg;
    return m;
}

bool MotherDrone::load(int slot, const std::string& name, double massKg) {
    if (slot < 0 || slot >= static_cast<int>(bays_.size()) || bays_[slot].loaded) return false;
    if (payloadKg() + massKg > spec_.maxPayloadKg) return false;
    bays_[slot] = {name, massKg, true};
    return true;
}

void MotherDrone::goTo(const Vec3& target, double alt, double speed) {
    target_ = target;
    targetAlt_ = alt;
    targetSpeed_ = speed > 0 ? speed : spec_.cruiseSpeed;
    orbiting_ = false;
}

void MotherDrone::orbit(const Vec3& center, double radius, double alt, double speed) {
    goTo(center, alt, speed);
    orbitRadius_ = std::max(radius, 50.0);
    orbiting_ = true;
}

bool MotherDrone::arrived() const { return std::hypot(target_.x - pos_.x, target_.y - pos_.y) < 150.0; }

double MotherDrone::levelPowerW(double v, double m) const {
    // Resistenza di forma ∝ V³, resistenza indotta ∝ peso²/V.
    const double r = std::max(v, 1.0) / spec_.cruiseSpeed, w = m / spec_.emptyMassKg;
    return spec_.cruisePowerW * (spec_.parasiticShare * r * r * r + (1.0 - spec_.parasiticShare) * w * w / r);
}

double MotherDrone::enduranceS() const {
    if (!alive_) return 0.0;
    const double p = power_ > 0 ? power_ : levelPowerW(airspeed_, massKg()) + relay_.spec.radioPowerW;
    return std::max(0.0, spec_.batteryWh - energyWh_) * 3600.0 / p;
}

static double wrapPi(double a) {
    while (a > kPi) a -= 2 * kPi;
    while (a < -kPi) a += 2 * kPi;
    return a;
}

void MotherDrone::step(double dt, const Vec3& wind, double groundHeight) {
    time_ += dt;
    groundHeight_ = groundHeight;
    if (!alive_) {  // batteria esaurita o abbattuto: plana e cade
        airspeed_ = std::max(0.0, airspeed_ - 2.0 * dt);
        vel_ = Vec3{std::cos(heading_) * airspeed_, std::sin(heading_) * airspeed_, -8.0} + Vec3{wind.x, wind.y, 0};
        pos_ = pos_ + vel_ * dt;
        if (pos_.z <= groundHeight) { pos_.z = groundHeight; vel_ = {}; }
        relay_.alive = false;
        relay_.position = pos_;
        relay_.heightAgl = pos_.z - groundHeight;
        return;
    }
    // Guida: verso il punto o lungo l'orbita (antioraria), con correzione radiale.
    Vec3 d{target_.x - pos_.x, target_.y - pos_.y, 0};
    double desired = std::atan2(d.y, d.x);
    if (orbiting_) {
        const double dist = std::max(d.norm(), 1.0);
        const Vec3 out{-d.x / dist, -d.y / dist, 0};  // dal centro verso il velivolo
        const Vec3 tangent{-out.y, out.x, 0};
        const double k = std::clamp((dist - orbitRadius_) / (0.5 * orbitRadius_), -1.0, 1.0);
        const Vec3 dir = tangent - out * k;
        desired = std::atan2(dir.y, dir.x);
    }
    const double err = wrapPi(desired - heading_);
    const double maxBank = spec_.maxBankDeg * kDeg2Rad;
    const double bankCmd = std::clamp(1.5 * err, -maxBank, maxBank);
    const double rr = spec_.rollRateDps * kDeg2Rad * dt;
    bank_ += std::clamp(bankCmd - bank_, -rr, rr);
    airspeed_ += std::clamp(std::clamp(targetSpeed_, spec_.minSpeed, spec_.maxSpeed) - airspeed_, -2.0 * dt, 2.0 * dt);
    heading_ = wrapPi(heading_ + kGravity * std::tan(bank_) / airspeed_ * dt);
    const double vz = std::clamp(0.5 * (groundHeight + targetAlt_ - pos_.z), -spec_.sinkRate, spec_.climbRate);
    vel_ = Vec3{std::cos(heading_) * airspeed_, std::sin(heading_) * airspeed_, vz} + Vec3{wind.x, wind.y, 0};
    pos_ = pos_ + vel_ * dt;

    // Energia: volo livellato con fattore di carico in virata, salita, radio di bordo.
    const double m = massKg(), n = 1.0 / std::cos(bank_);
    const double level = levelPowerW(airspeed_, m * n);
    power_ = level + std::max(0.0, m * kGravity * vz / spec_.propulsiveEfficiency) + relay_.spec.radioPowerW;
    energyWh_ += power_ * dt / 3600.0;
    if (energyWh_ >= spec_.batteryWh) alive_ = false;

    relay_.alive = alive_;
    relay_.position = pos_;
    relay_.attitude = Quat::fromEuler(bank_, -std::atan2(vz, airspeed_), heading_);
    relay_.heightAgl = pos_.z - groundHeight;
}

std::optional<FpvRelease> MotherDrone::release(int slot) {
    if (!alive_ || slot < 0 || slot >= static_cast<int>(bays_.size()) || !bays_[slot].loaded) return std::nullopt;
    if (time_ - lastRelease_ < spec_.releaseIntervalS) return std::nullopt;
    const Quat q = relay_.attitude;
    FpvRelease r;
    r.slot = slot;
    r.name = bays_[slot].name;
    r.position = pos_ + q.rotate(spec_.bayOffset);
    r.velocity = vel_ + q.rotate(Vec3{0, 0, -spec_.ejectSpeed});
    r.yawRad = heading_;
    r.time = time_;
    bays_[slot].loaded = false;
    lastRelease_ = time_;
    releases_.push_back(r);
    return r;
}

}  // namespace mfm
