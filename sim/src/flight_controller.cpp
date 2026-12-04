#include "mfm/control.hpp"

namespace mfm {

FlightController::FlightController(const FcConfig& cfg, const std::vector<MotorGeometry>& motors)
    : cfg_(cfg), motors_(motors), mixer_(buildMixer(motors)), hover_(cfg.hoverThrottle) {
    out_.motorCommands.assign(motors.size(), 0.0);
}

double FlightController::tpaFactor(double thr) const {
    if (thr <= cfg_.tpa.breakpoint) return 1.0;
    return 1.0 - cfg_.tpa.rate * (thr - cfg_.tpa.breakpoint) / (1.0 - cfg_.tpa.breakpoint);
}

void FlightController::resetNavigation(const SensorData& s) {
    altHolding_ = posHolding_ = false;
    altI_ = 0;
    velI_ = {};
    altTarget_ = s.altitude;
    posTarget_ = s.position;
}

const FcOutput& FlightController::disarm() {
    armed_ = turtle_ = false;
    for (auto& p : pids_) p.reset();
    std::fill(out_.motorCommands.begin(), out_.motorCommands.end(), 0.0);
    out_.setpointDps = {};
    out_.pidSum = {};
    out_.armed = out_.turtle = out_.saturated = false;
    return out_;
}

Vec3 FlightController::levelRates(double targetRollDeg, double targetPitchDeg, const SensorData& s) const {
    const double lim = cfg_.angleLimitDeg;
    targetRollDeg = std::clamp(targetRollDeg, -lim, lim);
    targetPitchDeg = std::clamp(targetPitchDeg, -lim, lim);
    return {cfg_.levelGain * (targetRollDeg - s.attitude.roll() * kRad2Deg),
            cfg_.levelGain * (targetPitchDeg - s.attitude.pitch() * kRad2Deg), 0.0};
}

double FlightController::altitudeThrottle(double stick, const SensorData& s, double dt, bool forceClimb,
                                          double forcedClimb) {
    const AltHoldConfig& a = cfg_.altHold;
    double climbSp;
    if (forceClimb) {
        altHolding_ = false;
        climbSp = forcedClimb;
    } else if (std::fabs(stick) < a.deadband) {
        if (!altHolding_) { altHolding_ = true; altTarget_ = s.altitude; }
        climbSp = std::clamp(a.kpPos * (altTarget_ - s.altitude), -a.maxDescent, a.maxClimb);
    } else {
        altHolding_ = false;
        const double x = (std::fabs(stick) - a.deadband) / (1.0 - a.deadband);
        climbSp = stick > 0 ? x * a.maxClimb : -x * a.maxDescent;
    }
    const double err = climbSp - s.verticalSpeed;
    altI_ = std::clamp(altI_ + a.kiVel * err * dt, -0.3, 0.3);
    // Apprendimento del gas di hovering: l'integrale stabile si trasferisce nella stima.
    const double tilt = s.attitude.tilt();
    if (altHolding_ && std::fabs(s.verticalSpeed) < 0.3 && tilt < 15 * kDeg2Rad) {
        const double moved = a.hoverLearnRate * altI_ * dt;
        hover_ = std::clamp(hover_ + moved, 0.1, 0.9);
        altI_ -= moved;
    }
    const double base = hover_ + a.kpVel * err + altI_;
    return std::clamp(base / std::max(std::cos(tilt), 0.5), 0.0, 1.0);
}

Vec3 FlightController::positionAngles(const Vec3& velSp, const SensorData& s, double dt) {
    const PositionConfig& p = cfg_.position;
    const Vec3 err{velSp.x - s.velocity.x, velSp.y - s.velocity.y, 0};
    velI_ += err * (p.kiVel * dt);
    const double iMax = 3.0;
    if (velI_.norm() > iMax) velI_ = velI_ * (iMax / velI_.norm());
    Vec3 acc = err * p.kpVel + velI_;
    const double aMax = kGravity * std::tan(p.maxTiltDeg * kDeg2Rad);
    if (acc.norm() > aMax) acc = acc * (aMax / acc.norm());
    const double yaw = s.attitude.yaw();
    const Vec3 fwd{std::cos(yaw), std::sin(yaw), 0}, left{-std::sin(yaw), std::cos(yaw), 0};
    const double aF = dot(acc, fwd), aR = -dot(acc, left);
    return {std::atan2(aR, kGravity) * kRad2Deg, std::atan2(aF, kGravity) * kRad2Deg, 0};
}

Vec3 FlightController::filterGyro(const SensorData& s, double dt) {
    double v[3] = {s.gyroDps.x, s.gyroDps.y, s.gyroDps.z};
    // Filtro RPM: un notch per motore e armonica alla frequenza di rotazione riportata dagli ESC.
    const RpmFilterConfig& rf = cfg_.rpmFilter;
    if (rf.enabled && !s.motorRpm.empty()) {
        const size_t need = s.motorRpm.size() * static_cast<size_t>(rf.harmonics) * 3;
        if (rpmNotch_.size() != need) rpmNotch_.assign(need, Biquad{});
        size_t k = 0;
        for (double rpm : s.motorRpm)
            for (int h = 1; h <= rf.harmonics; ++h) {
                const double f = std::fabs(rpm) / 60.0 * h;
                const double w = std::clamp((f - rf.minHz) / rf.fadeHz, 0.0, 1.0);
                const double fc = std::clamp(f, rf.minHz, 0.45 / dt);
                for (int ax = 0; ax < 3; ++ax, ++k) {
                    rpmNotch_[k].setNotch(fc, rf.q, 1.0 / dt);
                    const double y = rpmNotch_[k].apply(v[ax]);
                    v[ax] = w * y + (1.0 - w) * v[ax];
                }
            }
    }
    return {gyroFilter_[0].apply(v[0], cfg_.gyroLowpassHz, dt), gyroFilter_[1].apply(v[1], cfg_.gyroLowpassHz, dt),
            gyroFilter_[2].apply(v[2], cfg_.gyroLowpassHz, dt)};
}

const FcOutput& FlightController::update(const PilotInput& in, const SensorData& s, double dt) {
    const double tiltDeg = s.attitude.tilt() * kRad2Deg;
    const Vec3 g = filterGyro(s, dt);

    // ---- Collegamento e failsafe (primo stadio: si tengono gli ultimi comandi validi).
    if (in.linkValid) { lastValidInput_ = in; linkLostTime_ = 0; linkOkTime_ += dt; }
    else { linkLostTime_ += dt; linkOkTime_ = 0; }
    const PilotInput& use = in.linkValid ? in : lastValidInput_;

    if (armed_ && !turtle_) {
        if (!in.linkValid) {
            if (fsStage_ == FailsafeStage::None) fsStage_ = FailsafeStage::Guard;
            if (fsStage_ == FailsafeStage::Guard && linkLostTime_ >= cfg_.failsafe.guardTime) {
                fsStage_ = FailsafeStage::Procedure;
                procedureTime_ = landQuietTime_ = 0;
                rescue_ = RescuePhase::Climb;
                resetNavigation(s);
            }
        } else if (fsStage_ == FailsafeStage::Guard) {
            fsStage_ = FailsafeStage::None;
        } else if (fsStage_ == FailsafeStage::Procedure && linkOkTime_ >= cfg_.failsafe.recoveryTime) {
            fsStage_ = FailsafeStage::None;
            resetNavigation(s);
        }
    }

    // ---- Armamento (interruttore sul fronte di salita, gas basso, drone quasi in piano o tartaruga).
    if (in.linkValid) {
        if (in.armSwitch && !lastSwitch_ && !armed_ && in.throttle <= cfg_.maxThrottleToArm) {
            if (in.turtleSwitch) { armed_ = true; turtle_ = true; }
            else if (tiltDeg <= cfg_.smallAngleDeg) { armed_ = true; turtle_ = false; }
            if (armed_) {
                limiterScale_ = 1.0;
                home_ = s.position;
                hover_ = cfg_.hoverThrottle;
                fsStage_ = FailsafeStage::None;
                out_.failsafeDisarmed = false;
                resetNavigation(s);
            }
        }
        if (!in.armSwitch && armed_) disarm();
        lastSwitch_ = in.armSwitch;
    }
    out_.failsafe = fsStage_;
    if (!armed_) { out_.armed = false; out_.activeMode = use.mode; return out_; }  // da disarmati l'OSD mostra la modalità scelta
    out_.armed = true;

    // ---- Tartaruga: i motori dal lato verso cui si spinge lo stick girano al contrario e sollevano quel lato.
    if (turtle_) {
        out_.turtle = true;
        const Vec3 dir{use.pitch, -use.roll, 0};  // avanti = +x, destra = −y
        const double mag = std::min(1.0, dir.norm());
        for (size_t i = 0; i < motors_.size(); ++i) {
            const Vec3 p{motors_[i].position.x, motors_[i].position.y, 0};
            const double proj = mag > 0.05 ? dot(p, dir) / (p.norm() * dir.norm()) : 0.0;
            out_.motorCommands[i] = proj > 0.3 ? -cfg_.turtlePower * mag : 0.0;
        }
        out_.setpointDps = {};
        return out_;
    }

    // ---- Modalità effettiva.
    FlightMode mode = use.mode;
    out_.gpsFallback = false;
    const bool procedure = fsStage_ == FailsafeStage::Procedure;
    FailsafeProcedure proc = cfg_.failsafe.procedure;
    if (procedure) {
        procedureTime_ += dt;
        if (proc == FailsafeProcedure::Drop) { out_.failsafeDisarmed = true; return disarm(); }
        if (proc == FailsafeProcedure::Rescue && (!s.gpsValid || !s.baroValid)) proc = FailsafeProcedure::Land;
        mode = proc == FailsafeProcedure::Rescue ? FlightMode::Position : FlightMode::AltHold;
    }
    if (mode == FlightMode::Position && !s.gpsValid) { mode = FlightMode::AltHold; out_.gpsFallback = true; }
    if ((mode == FlightMode::AltHold || mode == FlightMode::Position) && !s.baroValid) mode = FlightMode::Angle;
    if (mode != lastMode_) {
        // Fra QUOTA e POSIZIONE il controllo di quota è lo stesso: il riferimento si conserva.
        const auto altMode = [](FlightMode m) { return m == FlightMode::AltHold || m == FlightMode::Position; };
        if (!(altMode(mode) && altMode(lastMode_))) altHolding_ = false;
        posHolding_ = false;
        velI_ = {};
    }
    lastMode_ = mode;
    out_.activeMode = mode;

    const RatesProfile& r = cfg_.rates;
    const double yawRate = procedure ? 0.0 : -applyRates(r.type, r.yaw, use.yaw);
    Vec3 sp;
    double thr = throttleCurve(use.throttle, cfg_.throttleMid, cfg_.throttleExpo);
    const double thrStick = 2.0 * use.throttle - 1.0;  // nelle modalità con quota: velocità verticale

    switch (mode) {
    case FlightMode::Acro:
        sp = {applyRates(r.type, r.roll, use.roll), applyRates(r.type, r.pitch, use.pitch), yawRate};
        break;
    case FlightMode::Angle: {
        const Vec3 lr = procedure ? levelRates(0, 0, s)
                                  : levelRates(use.roll * cfg_.angleLimitDeg, use.pitch * cfg_.angleLimitDeg, s);
        sp = {lr.x, lr.y, yawRate};
        if (procedure) {  // atterraggio senza barometro: gas ridotto a tempo, poi disarmo
            thr = hover_ * 0.9;
            if (procedureTime_ >= cfg_.failsafe.landNoBaroTime) { out_.failsafeDisarmed = true; return disarm(); }
        }
        break;
    }
    case FlightMode::Horizon: {
        const double f = cfg_.horizonStrength * (1.0 - std::max(std::fabs(use.roll), std::fabs(use.pitch)));
        sp = {applyRates(r.type, r.roll, use.roll) + f * cfg_.levelGain * (0 - s.attitude.roll() * kRad2Deg),
              applyRates(r.type, r.pitch, use.pitch) + f * cfg_.levelGain * (0 - s.attitude.pitch() * kRad2Deg), yawRate};
        break;
    }
    case FlightMode::AltHold: {
        const Vec3 lr = procedure ? levelRates(0, 0, s)
                                  : levelRates(use.roll * cfg_.angleLimitDeg, use.pitch * cfg_.angleLimitDeg, s);
        sp = {lr.x, lr.y, yawRate};
        if (procedure) {
            thr = altitudeThrottle(0, s, dt, true, -cfg_.failsafe.landDescent);
            landQuietTime_ = std::fabs(s.verticalSpeed) < 0.2 && procedureTime_ > 1.0 ? landQuietTime_ + dt : 0;
            if (landQuietTime_ > 1.0) { out_.failsafeDisarmed = true; return disarm(); }
        } else {
            thr = altitudeThrottle(thrStick, s, dt, false, 0);
        }
        break;
    }
    case FlightMode::Position: {
        const PositionConfig& pc = cfg_.position;
        const double yaw = s.attitude.yaw();
        const Vec3 fwd{std::cos(yaw), std::sin(yaw), 0}, right{std::sin(yaw), -std::cos(yaw), 0};
        Vec3 velSp;
        bool forceClimb = false;
        double climb = 0;
        if (procedure) {  // rientro automatico
            const Vec3 toHome{home_.x - s.position.x, home_.y - s.position.y, 0};
            const double dist = toHome.norm();
            const double rescueAlt = home_.z + cfg_.failsafe.rescueAltitude;
            if (rescue_ == RescuePhase::Climb) {
                forceClimb = true; climb = 3.0;
                if (s.altitude >= rescueAlt - 1.0) rescue_ = RescuePhase::Return;
            }
            if (rescue_ == RescuePhase::Return) {
                const double speed = std::min(cfg_.failsafe.rescueSpeed, 0.5 * dist);
                velSp = dist > 0.1 ? toHome * (speed / dist) : Vec3{};
                forceClimb = true;
                climb = std::clamp(cfg_.altHold.kpPos * (rescueAlt - s.altitude), -2.0, 3.0);
                if (dist < cfg_.failsafe.rescueLandRadius) { rescue_ = RescuePhase::Descend; posHolding_ = false; }
            }
            if (rescue_ == RescuePhase::Descend) {
                if (!posHolding_) { posHolding_ = true; posTarget_ = {home_.x, home_.y, 0}; }
                velSp = Vec3{posTarget_.x - s.position.x, posTarget_.y - s.position.y, 0} * pc.kpPos;
                forceClimb = true; climb = -cfg_.failsafe.landDescent;
                landQuietTime_ = std::fabs(s.verticalSpeed) < 0.2 ? landQuietTime_ + dt : 0;
                if (landQuietTime_ > 1.0) { out_.failsafeDisarmed = true; return disarm(); }
            }
        } else if (std::fabs(use.pitch) < 0.05 && std::fabs(use.roll) < 0.05) {
            if (!posHolding_) { posHolding_ = true; posTarget_ = s.position; }
            velSp = Vec3{posTarget_.x - s.position.x, posTarget_.y - s.position.y, 0} * pc.kpPos;
            if (velSp.norm() > pc.maxSpeed) velSp = velSp * (pc.maxSpeed / velSp.norm());
        } else {
            posHolding_ = false;
            velSp = (fwd * use.pitch + right * use.roll) * pc.maxSpeed;
        }
        const Vec3 ang = positionAngles(velSp, s, dt);
        const Vec3 lr = levelRates(ang.x, ang.y, s);
        sp = {lr.x, lr.y, yawRate};
        thr = altitudeThrottle(thrStick, s, dt, forceClimb, climb);
        break;
    }
    }
    out_.setpointDps = sp;
    out_.hoverEstimate = hover_;

    // ---- TPA e PID.
    const double tpa = tpaFactor(thr);
    out_.tpaFactor = tpa;
    PidProfile pp = cfg_.pid;
    for (PidGains* pg : {&pp.roll, &pp.pitch, &pp.yaw}) {
        pg->d *= tpa;
        if (cfg_.tpa.affectsP) pg->p *= tpa;
    }
    const bool allowI = cfg_.airmode || thr > 0.05;
    const double outRoll = pids_[0].update(pp.roll, pp, sp.x, g.x, dt, pp.pidSumLimit, allowI, true);
    const double outPitch = pids_[1].update(pp.pitch, pp, sp.y, g.y, dt, pp.pidSumLimit, allowI, true);
    const double outYaw = pids_[2].update(pp.yaw, pp, sp.z, g.z, dt, pp.pidSumLimitYaw, allowI, false);
    out_.pidSum = {outRoll, outPitch, outYaw};

    const MixerResult m = mix(mixer_, thr, outRoll / 1000.0, outPitch / 1000.0, outYaw / 1000.0, cfg_.airmode);
    out_.saturated = m.saturated;
    // Limitatore di corrente del pacco: riduce l'uscita dei motori finché la corrente torna sotto il limite.
    if (cfg_.currentLimitA > 0) {
        limiterScale_ = std::clamp(limiterScale_ + dt * 8.0 * (cfg_.currentLimitA - s.batteryCurrent) / cfg_.currentLimitA, 0.2, 1.0);
    } else {
        limiterScale_ = 1.0;
    }
    out_.currentLimitScale = limiterScale_;
    for (size_t i = 0; i < m.motors.size(); ++i)
        out_.motorCommands[i] = cfg_.motorIdle + m.motors[i] * limiterScale_ * (1.0 - cfg_.motorIdle);
    return out_;
}

}  // namespace mfm
