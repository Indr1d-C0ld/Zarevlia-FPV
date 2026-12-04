#include "mfm/drone.hpp"

namespace mfm {

static MassProperties buildMass(const DroneConfig& c) {
    std::vector<MassElement> e;
    e.push_back({c.frameMass, {0, 0, 0}, c.frameSize});
    e.push_back({c.battery.mass(), c.batteryPosition, c.battery.size});
    e.push_back({c.electronicsMass, c.electronicsPosition, {0.05, 0.04, 0.03}});
    for (const auto& m : c.motorLayout) {
        e.push_back({c.motor.mass, m.position + Vec3{0, 0, 0.012}, {0.035, 0.035, 0.025}});
        e.push_back({c.propeller.mass, m.position + Vec3{0, 0, 0.03}, {0, 0, 0}});
    }
    if (c.payloadMass > 0) e.push_back({c.payloadMass, c.payloadPosition, c.payloadSize});
    if (c.spoolMass > 0) e.push_back({c.spoolMass, c.spoolPosition, c.spoolSize});
    return computeMassProperties(e);
}

// Punti che possono toccare il suolo, ciascuno legato al componente che si danneggia se colpito:
// piedini sotto i bracci, mozzi delle eliche (capovolto), spigoli superiori della batteria,
// telecamera, antenne, fondo del carico.
static std::vector<ContactPoint> buildContacts(const DroneConfig& c) {
    std::vector<ContactPoint> p;
    for (size_t i = 0; i < c.motorLayout.size(); ++i) {
        const Vec3& m = c.motorLayout[i].position;
        p.push_back({m + Vec3{0, 0, -c.legLength}, DamagePart::Arm, static_cast<int>(i)});
        p.push_back({m + Vec3{0, 0, 0.04}, DamagePart::Prop, static_cast<int>(i)});
    }
    const Vec3 b = c.batteryPosition, s = c.battery.size * 0.5;
    for (double sx : {-1.0, 1.0})
        for (double sy : {-1.0, 1.0}) p.push_back({b + Vec3{sx * s.x, sy * s.y, s.z}, DamagePart::Battery, -1});
    p.push_back({c.cameraPosition, DamagePart::Camera, -1});
    p.push_back({c.vtxAntennaPosition, DamagePart::VtxAntenna, -1});
    p.push_back({c.rxAntennaPosition, DamagePart::RxAntenna, -1});
    if (c.payloadMass > 0) p.push_back({c.payloadPosition + Vec3{0, 0, -c.payloadSize.z * 0.5}, DamagePart::Payload, -1});
    return p;
}

Drone::Drone(const DroneConfig& cfg)
    : cfg_(cfg), battery_(cfg.battery), fc_(cfg.fc, cfg.motorLayout), contacts_(buildContacts(cfg)),
      sensors_(cfg.sensors), est_(cfg.estimator), escHeat_(cfg.escThermal), vtxHeat_(cfg.vtxThermal) {
    rotorAngle_.assign(cfg.motorLayout.size(), 0.0);
    imbalance_ = cfg.propImbalance;
    imbalance_.resize(cfg.motorLayout.size(), 1.0);
    for (size_t i = 0; i < cfg.motorLayout.size(); ++i) {
        motors_.emplace_back(cfg.motor);
        RotorState rs;
        rs.rng = 0x9E3779B9u ^ static_cast<uint32_t>(i * 2654435761u);  // rumore diverso per ogni rotore
        rotors_.push_back(rs);
        motorHeat_.emplace_back(cfg.motor.thermal);
    }
    tel_.motorTempC.assign(motors_.size(), 20);
    tel_.motorFailed.assign(motors_.size(), false);
    damage_.resize(motors_.size());
    propStriking_.assign(motors_.size(), false);
    tel_.propStriking.assign(motors_.size(), false);
    body_.setMassProperties(buildMass(cfg));
    tel_.motorCommand.assign(motors_.size(), 0);
    tel_.motorRpm.assign(motors_.size(), 0);
    tel_.motorCurrent.assign(motors_.size(), 0);
    tel_.thrust.assign(motors_.size(), 0);
    placeOnGround(0.0);
}

void Drone::reset(const Vec3& position, double yawRad, double rollRad) {
    auto& s = body_.state();
    s = {};
    s.position = position;
    s.orientation = Quat::fromEuler(rollRad, 0, yawRad);
    for (auto& m : motors_) m.state() = {};
    for (auto& r : rotors_) { r.inducedVelocity = 0; r.noiseFiltered = 0; r.vrsIntensity = 0; }
    brownout_ = lastArmed_ = false;
    lowVoltageTime_ = 0;
    for (auto& c : contacts_) c.touching = c.touchingObstacle = false;
    std::fill(propStriking_.begin(), propStriking_.end(), false);
    est_.reset(s.orientation, s.position, s.velocity);
    tel_.time = 0;
    tel_.position = position;
}

void Drone::applyImpact(DamagePart part, int index, double v, double vn, double vt) {
    const DamageSpec& ds = cfg_.damage;
    if (v <= ds.harmlessSpeed) return;
    const double x = (v - ds.harmlessSpeed) / (ds.minorSpeed - ds.harmlessSpeed);  // 1 = limite dei danni lievi
    DamageEvent ev;
    ev.time = tel_.time;
    ev.part = part;
    ev.index = index;
    ev.impactSpeed = v;
    switch (part) {
    case DamagePart::Arm: {
        const size_t i = static_cast<size_t>(index);
        const double bend = ds.armBendPerMs * (v - ds.harmlessSpeed);
        // Ripartizione: la parte normale piega verso l'esterno (uguale per tutti i bracci), lo strisciamento piega
        // ciascun braccio nel verso del moto (vt con segno: bracci opposti si compensano in imbardata).
        const double tot = std::max(1e-9, std::fabs(vn) + std::fabs(vt));
        damage_.armRadialDeg[i] += bend * std::fabs(vn) / tot;
        damage_.armTwistDeg[i] += bend * vt / tot;
        damage_.armBendDeg[i] = std::hypot(damage_.armRadialDeg[i], damage_.armTwistDeg[i]);
        damage_.motorWear[i] = std::min(1.0, damage_.motorWear[i] + 0.1 * x);
        if (damage_.armBendDeg[i] >= ds.armBreakDeg) { damage_.armBroken[i] = true; ev.destroyedPart = true; }
        ev.severity = bend / ds.armBreakDeg;
        break;
    }
    case DamagePart::Prop: {
        const size_t i = static_cast<size_t>(index);
        const double d = std::min(1.0, 0.35 * x);
        damage_.propChip[i] = std::min(1.0, damage_.propChip[i] + d);
        damage_.motorWear[i] = std::min(1.0, damage_.motorWear[i] + 0.15 * x);
        ev.severity = d;
        ev.destroyedPart = damage_.propChip[i] >= 0.8;
        break;
    }
    case DamagePart::Camera:
        damage_.cameraTiltShiftDeg += 4.0 * x;
        if (v > 1.5 * ds.minorSpeed) { damage_.cameraBroken = true; ev.destroyedPart = true; }
        ev.severity = std::min(1.0, 0.3 * x);
        break;
    case DamagePart::VtxAntenna:
    case DamagePart::RxAntenna: {
        double& loss = part == DamagePart::VtxAntenna ? damage_.vtxAntennaLossDb : damage_.rxAntennaLossDb;
        loss = v > ds.minorSpeed ? 20.0 : std::max(loss, 6.0 * x);  // antenna piegata o strappata
        ev.destroyedPart = v > ds.minorSpeed;
        ev.severity = std::min(1.0, loss / 20.0);
        break;
    }
    default:
        damage_.frameCrack = std::min(1.0, damage_.frameCrack + 0.08 * std::max(0.0, x - 0.5));
        ev.severity = 0.08 * std::max(0.0, x - 0.5);
        break;
    }
    if (v >= ds.destroySpeed) {  // urto violento: telaio rotto
        damage_.frameCrack = 1.0;
        damage_.destroyed = true;
        ev.destroyedPart = true;
        ev.severity = 1.0;
    }
    events_.push_back(ev);
}

void Drone::resetInFlight(const Vec3& position, const Vec3& velocity, double yawRad) {
    reset(position, yawRad);
    body_.state().velocity = velocity;
    est_.reset(body_.state().orientation, position, velocity);
    // Giri per sostenere il peso: T = C_T·ρ·n²·D⁴ con aria standard.
    const PropellerSpec& p = cfg_.propeller;
    const double weightPerRotor = totalMass() * kGravity / static_cast<double>(motors_.size());
    const double n = std::sqrt(weightPerRotor / (p.ctStatic * 1.225 * std::pow(p.diameter, 4)));
    for (auto& m : motors_) m.state().omega = 2.0 * kPi * n;
}

void Drone::setSpoolMass(double kg) {
    kg = std::max(0.0, kg);
    if (std::fabs(kg - cfg_.spoolMass) < 1e-3) return;
    cfg_.spoolMass = kg;
    body_.setMassProperties(buildMass(cfg_));
}

double Drone::releasePayload() {
    const double kg = cfg_.payloadMass;
    if (kg <= 0) return 0.0;
    cfg_.payloadMass = 0;
    body_.setMassProperties(buildMass(cfg_));
    return kg;
}

void Drone::soakTemperature(double ambientC, double batteryC) {
    for (size_t i = 0; i < motors_.size(); ++i) { motorHeat_[i].setTemperature(ambientC); motors_[i].setTemperature(ambientC); }
    escHeat_.setTemperature(ambientC);
    vtxHeat_.setTemperature(ambientC);
    battery_.setTemperature(batteryC);
}

void Drone::placeOnGround(double groundHeight, double yawRad, double rollRad) {
    const Quat q = Quat::fromEuler(rollRad, 0, yawRad);
    const Vec3 com = body_.massProperties().centerOfMass;
    double lowest = 1e9;
    for (const auto& c : contacts_) lowest = std::min(lowest, q.rotate(c.position - com).z);
    // Leggera compressione iniziale pari al carico statico, per partire in quiete.
    const double sink = totalMass() * kGravity / (4.0 * cfg_.contact.stiffness);
    const Vec3 at = body_.state().position;  // si conserva la posizione orizzontale
    reset({at.x, at.y, groundHeight - lowest - sink}, yawRad, rollRad);
}

double Drone::maxStaticThrust(double rho) const {
    // Equilibrio motore–elica a duty 1 con tensione nominale a vuoto (stima rapida per i controlli).
    Motor m(cfg_.motor);
    const double v = ocvCell(cfg_.battery.cell.chemistry, 0.9) * cfg_.battery.series;
    for (int i = 0; i < 4000; ++i) {
        const auto p = propellerForces(cfg_.propeller, m.state().omega / (2 * kPi), 0, rho);
        m.step(v, p.torque, cfg_.propeller.inertia, 0.001);
    }
    return propellerForces(cfg_.propeller, m.state().omega / (2 * kPi), 0, rho).thrust * static_cast<double>(motors_.size());
}

void Drone::step(const PilotInput& in, const Environment& env, double dt) {
    auto& s = body_.state();
    const MassProperties& mp = body_.massProperties();
    const double rho = airDensity(env.altitudeMsl + std::max(0.0, s.position.z), env.temperatureC);

    // Vento nel punto del drone e aria relativa nel corpo.
    const double heightAgl = s.position.z - env.groundHeight;
    const Vec3 wind = env.windField ? env.windField->step(s.position, std::max(heightAgl, 0.0), s.velocity, dt) : env.windWorld;
    const Vec3 airWorld = s.velocity - wind;

    // Ostacoli abbastanza vicini da poter essere toccati in questo passo (telaio, eliche: meno di un metro).
    std::vector<const Obstacle*> near;
    if (env.obstacles)
        for (const Obstacle& o : *env.obstacles)
            if ((o.center - s.position).norm() < obstacleBoundRadius(o) + 1.0) near.push_back(&o);
    const Vec3 airBody = s.orientation.inverseRotate(airWorld);

    // ---- Sensori e stima a bordo.
    std::vector<double> rpm(motors_.size());
    double avgCmd = 0;
    for (size_t i = 0; i < motors_.size(); ++i) { rpm[i] = motors_[i].state().omega * 60.0 / (2 * kPi); avgCmd += tel_.motorCommand[i]; }
    avgCmd /= static_cast<double>(motors_.size());
    const ImuReading imu = sensors_.imu(s.angularVelocity, body_.lastAccelerationWorld(), s.orientation, rotorAngle_, rpm,
                                        imbalance_, avgCmd, dt);
    bool baroFresh = false;
    const double baroAlt = sensors_.baro(s.position.z, heightAgl, airBody.norm(), dt, baroFresh);
    GpsReading gps = sensors_.gps(s.position, s.velocity, env.sensorEnv, dt);
    if (!env.gpsAvailable) gps.fix = false;
    const double mag = sensors_.magHeading(s.orientation.yaw(), lastPackCurrent_, env.sensorEnv);
    const Estimate& est = est_.update(imu, baroAlt, env.baroAvailable, gps, mag, true, fc_.armed(),
                                      cfg_.sensors.ideal ? 0.0 : cfg_.sensors.gps.latencyS, dt);
    SensorData sd;
    sd.motorRpm = rpm;
    sd.batteryVoltage = battery_.state().voltage;
    sd.batteryCurrent = lastPackCurrent_;
    sd.baroValid = env.baroAvailable;
    if (cfg_.sensors.ideal) {  // stato vero: isola fisica e controllo
        sd.gyroDps = s.angularVelocity * kRad2Deg;
        sd.attitude = s.orientation;
        sd.altitude = s.position.z;
        sd.verticalSpeed = s.velocity.z;
        sd.position = s.position;
        sd.velocity = s.velocity;
        sd.gpsValid = gps.fix;
    } else {
        sd.gyroDps = imu.gyroDps;
        sd.attitude = est.attitude;
        sd.altitude = est.position.z;
        sd.verticalSpeed = est.velocity.z;
        sd.position = est.position;
        sd.velocity = est.velocity;
        sd.gpsValid = est.positionValid && gps.fix;
    }
    const FcOutput& fc = fc_.update(in, sd, dt);

    // Altezza dell'elica più bassa sul suolo, per l'effetto suolo.
    double propHeight = 1e9;
    for (const auto& g : cfg_.motorLayout)
        propHeight = std::min(propHeight, s.position.z + s.orientation.rotate(g.position + Vec3{0, 0, 0.03} - mp.centerOfMass).z - env.groundHeight);
    const bool upright = s.orientation.rotate({0, 0, 1}).z > 0.5;
    const double ge = cfg_.aero.groundEffect && upright ? groundEffectFactor(std::max(propHeight, 0.01), cfg_.propeller.diameter / 2) : 1.0;

    // Tensione del bus risolta nello stesso passo (implicita): batteria come Thevenin, motori come rami
    // con forza controelettromotrice e resistenza; i motori al limite di corrente diventano generatori di corrente.
    double vbus;
    {
        const double vth = battery_.theveninVoltage(), rp = battery_.packResistance();
        const size_t nm = motors_.size();
        std::vector<double> d(nm), e(nm), r(nm), clampI(nm, 0.0);
        std::vector<bool> clamped(nm, false);
        for (size_t i = 0; i < nm; ++i) {
            const bool active = fc.armed && !motorHeat_[i].failed();
            d[i] = active ? fc.motorCommands[i] : 0.0;
            e[i] = motors_[i].kt() * motors_[i].state().omega;
            r[i] = motors_[i].resistance();
        }
        vbus = vth;
        for (int it = 0; it < 4; ++it) {
            double num = vth - rp * cfg_.auxCurrent, den = 1.0;
            for (size_t i = 0; i < nm; ++i) {
                if (d[i] == 0.0) continue;
                if (clamped[i]) num -= rp * d[i] * clampI[i];
                else { num += rp * d[i] * e[i] / r[i]; den += rp * d[i] * d[i] / r[i]; }
            }
            vbus = std::max(0.0, num / den);
            bool changed = false;
            for (size_t i = 0; i < nm; ++i) {
                if (d[i] == 0.0 || clamped[i]) continue;
                const double cur = (d[i] * vbus - e[i]) / r[i], lim = cfg_.motor.maxCurrent;
                if (std::fabs(cur) > lim) { clamped[i] = true; clampI[i] = cur > 0 ? lim : -lim; changed = true; }
            }
            if (!changed) break;
        }
    }
    double packCurrent = cfg_.auxCurrent;
    double sumRevs = 0, vrsMax = 0, inducedSum = 0, escHeatW = 0;
    const double edgewise = std::hypot(airBody.x, airBody.y);
    Vec3 forceBody, torqueBody, angMomentum;
    for (size_t i = 0; i < motors_.size(); ++i) {
        Motor& m = motors_[i];
        const MotorGeometry& g = cfg_.motorLayout[i];
        const double duty = fc.armed ? fc.motorCommands[i] : 0.0;
        const double n = m.state().omega / (2 * kPi);
        RotorOutput p = rotorForces(cfg_.propeller, cfg_.rotorAero, n, airBody.z, edgewise, rho, rotors_[i], dt);
        vrsMax = std::max(vrsMax, p.vrsIntensity);
        // Danni: elica scheggiata o spezzata, braccio rotto (motore staccato).
        const double eff = damage_.rotorUsable(i) ? damage_.propEfficiency(i) : 0.0;
        p.thrust *= eff;
        p.torque *= eff;
        // Colpo d'elica: il punto più basso del disco tocca il suolo.
        const Vec3 hub = s.position + s.orientation.rotate(g.position + Vec3{0, 0, 0.03} - mp.centerOfMass);
        const Vec3 axis = s.orientation.rotate({0, 0, 1});
        // Punto più basso del disco: z = z_mozzo − R·sin(inclinazione dell'asse) = z_mozzo − R·√(1 − a_z²).
        const double tipZ = hub.z - (cfg_.propeller.diameter / 2) * std::sqrt(std::max(0.0, 1.0 - axis.z * axis.z));
        double depth = env.groundHeight - tipZ;
        // Ostacoli: il disco entra in un oggetto rigido, oppure gira dentro una chioma (rametti: colpi piccoli e continui).
        const double R = cfg_.propeller.diameter / 2;
        for (const Obstacle* o : near) {
            const double d = obstacleDistance(*o, hub);
            if (d < R) depth = std::max(depth, o->material == ObstacleMaterial::Rigid ? R - d : 0.01);
        }
        const double rpmAbs = std::fabs(m.state().omega) * 60.0 / (2 * kPi);
        const bool striking = depth > 0 && rpmAbs > cfg_.damage.propStrikeMinRpm && eff > 0;
        if (striking) {
            if (!propStriking_[i]) {  // inizio del colpo
                const double chip = std::min(0.6, (0.08 + 4.0 * depth) * rpmAbs / 20000.0);
                damage_.propChip[i] = std::min(1.0, damage_.propChip[i] + chip);
                events_.push_back({tel_.time, DamagePart::Prop, static_cast<int>(i), chip, 0.0, damage_.propChip[i] >= 0.8});
            }
            damage_.propChip[i] = std::min(1.0, damage_.propChip[i] + 0.5 * dt * rpmAbs / 20000.0);  // sfregamento
            p.thrust *= 0.3;
            p.torque += cfg_.damage.propStrikeBrakeTorque * (m.state().omega >= 0 ? 1.0 : -1.0);
        }
        propStriking_[i] = striking;
        tel_.propStriking[i] = striking;
        m.setWear(damage_.motorWear[i]);
        imbalance_[i] = (i < cfg_.propImbalance.size() ? cfg_.propImbalance[i] : 1.0) * (1.0 + 8.0 * damage_.propChip[i]) +
                        4.0 * damage_.motorWear[i] + 3.0 * damage_.frameCrack;
        const bool failed = motorHeat_[i].failed() || damage_.destroyed;  // avvolgimenti bruciati o drone distrutto
        if (fc.armed && !failed) m.step(duty * vbus, p.torque, cfg_.propeller.inertia, dt);
        else m.freewheel(p.torque, cfg_.propeller.inertia, dt);
        // Il motore è raffreddato dal flusso della propria elica e dall'aria relativa.
        motorHeat_[i].step(m.lossWatts(), env.temperatureC, std::fabs(p.inducedVelocity) + airBody.norm(), dt);
        m.setTemperature(motorHeat_[i].temperature());
        tel_.motorTempC[i] = motorHeat_[i].temperature();
        tel_.motorFailed[i] = failed;
        inducedSum += std::fabs(p.inducedVelocity);
        escHeatW += m.state().current * m.state().current * 0.0025 + std::fabs(m.state().current) * 0.08;
        packCurrent += duty * m.state().current;
        const double thrust = p.thrust * ge;
        // Braccio piegato: spinta deviata verso l'esterno (componente radiale) e lungo la tangente (con segno).
        const double rad = damage_.armRadialDeg[i] * kDeg2Rad, tw = damage_.armTwistDeg[i] * kDeg2Rad;
        const Vec3 armDir = Vec3{g.position.x, g.position.y, 0} / std::max(1e-6, std::hypot(g.position.x, g.position.y));
        const Vec3 tangent = cross(Vec3{0, 0, 1}, armDir);
        const Vec3 dirF = Vec3{0, 0, 1} * (std::cos(rad) * std::cos(tw)) + armDir * std::sin(rad) + tangent * std::sin(tw);
        const Vec3 f = dirF / std::max(1e-9, dirF.norm()) * thrust;
        const Vec3 r = g.position + Vec3{0, 0, 0.03} - mp.centerOfMass;
        forceBody += f;
        torqueBody += cross(r, f);
        torqueBody += Vec3{0, 0, -g.spin * m.shaftTorque()};  // reazione della coppia del motore
        angMomentum += Vec3{0, 0, g.spin * (cfg_.motor.rotorInertia + cfg_.propeller.inertia) * m.state().omega};
        sumRevs += std::fabs(n);
        tel_.motorCommand[i] = duty;
        tel_.motorRpm[i] = m.state().omega * 60.0 / (2 * kPi);
        tel_.motorCurrent[i] = m.state().current;
        tel_.thrust[i] = thrust;
    }
    torqueBody += -cross(s.angularVelocity, angMomentum);  // effetto giroscopico dei rotori
    forceBody += bodyDrag(cfg_.aero, airBody, rho) + rotorDrag(cfg_.aero, airBody, sumRevs);

    // Termica di batteria, ESC e VTX.
    const double airspeed = airBody.norm();
    const double washAvg = inducedSum / static_cast<double>(motors_.size());
    battery_.step(packCurrent, dt, env.temperatureC, airspeed + 0.3 * washAvg);
    lastPackCurrent_ = packCurrent;
    escHeat_.step(escHeatW, env.temperatureC, airspeed + 0.5 * washAvg, dt);
    // VTX: rendimento ~25%; sopra la soglia d'avviso riduce da solo la potenza.
    const double vtxFactor = 1.0 - 0.75 * std::clamp((vtxHeat_.temperature() - cfg_.vtxThermal.warnC) / 15.0, 0.0, 1.0);
    const double vtxRf = cfg_.vtxPowerW * vtxFactor;
    vtxHeat_.step(vtxRf * (1.0 / 0.25 - 1.0) + 0.8, env.temperatureC, airspeed + 0.3 * washAvg, dt);

    // Brownout: con tensione troppo bassa il controllore si riavvia e il drone si spegne in volo.
    if (fc.armed && battery_.state().voltage < cfg_.brownoutCellVoltage * cfg_.battery.series) {
        lowVoltageTime_ += dt;
        if (lowVoltageTime_ >= cfg_.brownoutTime) { fc_.forceDisarm(); brownout_ = true; }
    } else {
        lowVoltageTime_ = 0;
    }
    if (fc.armed && !lastArmed_) brownout_ = false;  // riarmato dopo un riavvio
    lastArmed_ = fc.armed;

    Vec3 forceWorld = s.orientation.rotate(forceBody) + Vec3{0, 0, -mp.mass * kGravity};
    if (env.externalForceWorld.norm() > 0) {
        forceWorld += env.externalForceWorld;
        torqueBody += cross(env.externalForcePointBody - mp.centerOfMass, s.orientation.inverseRotate(env.externalForceWorld));
    }

    // Contatto con il suolo: molla-smorzatore e attrito su ciascun punto.
    bool onGround = false;
    const ContactSpec& cs = cfg_.contact;
    for (auto& c : contacts_) {
        const Vec3 rBody = c.position - mp.centerOfMass;
        const Vec3 rWorld = s.orientation.rotate(rBody);
        const double pen = env.groundHeight - (s.position.z + rWorld.z);
        if (pen <= 0) { c.touching = false; continue; }
        onGround = true;
        const Vec3 vPoint = s.velocity + s.orientation.rotate(cross(s.angularVelocity, rBody));
        if (!c.touching) {  // inizio del contatto: urto
            c.touching = true;
            const double vn = std::max(0.0, -vPoint.z);
            const double vImpact = std::hypot(vn, 0.5 * std::hypot(vPoint.x, vPoint.y));
            // Componente dello strisciamento lungo la tangente del braccio (nel corpo), con segno.
            double vt = 0;
            if (c.part == DamagePart::Arm) {
                const Vec3 m = cfg_.motorLayout[static_cast<size_t>(c.index)].position;
                const Vec3 armDir = Vec3{m.x, m.y, 0} / std::max(1e-6, std::hypot(m.x, m.y));
                const Vec3 tangent = cross(Vec3{0, 0, 1}, armDir);
                vt = 0.5 * dot(s.orientation.inverseRotate(Vec3{vPoint.x, vPoint.y, 0}), tangent);
            }
            applyImpact(c.part, c.index, vImpact, vn, vt);
        }
        const double fn = std::max(0.0, cs.stiffness * pen - cs.damping * vPoint.z);
        Vec3 f{0, 0, fn};
        const double vt = std::hypot(vPoint.x, vPoint.y);
        if (vt > 1e-6) {
            const double ft = std::min(cs.tangentialDamping * vt, cs.friction * fn);
            f.x -= ft * vPoint.x / vt;
            f.y -= ft * vPoint.y / vt;
        }
        forceWorld += f;
        torqueBody += cross(rBody, s.orientation.inverseRotate(f));
    }
    // Ostacoli rigidi: lo stesso contatto del suolo, lungo la normale dell'ostacolo più penetrato da ciascun punto.
    tel_.obstacleContacts = 0;
    tel_.inFoliage = false;
    if (!near.empty()) {
        for (auto& c : contacts_) {
            const Vec3 rBody = c.position - mp.centerOfMass;
            const Vec3 pw = s.position + s.orientation.rotate(rBody);
            double pen = 0;
            Vec3 n{0, 0, 1};
            for (const Obstacle* o : near) {
                if (o->material != ObstacleMaterial::Rigid) continue;
                Vec3 nn;
                const double d = obstacleDistance(*o, pw, &nn);
                if (-d > pen) { pen = -d; n = nn; }
            }
            if (pen <= 0) { c.touchingObstacle = false; continue; }
            ++tel_.obstacleContacts;
            const Vec3 vPoint = s.velocity + s.orientation.rotate(cross(s.angularVelocity, rBody));
            const double vn = -dot(vPoint, n);                     // velocità d'avvicinamento all'ostacolo
            const Vec3 vtan = vPoint + n * vn;
            if (!c.touchingObstacle) {  // inizio del contatto: urto
                c.touchingObstacle = true;
                const double vImpact = std::hypot(std::max(vn, 0.0), 0.5 * vtan.norm());
                double vtArm = 0;
                if (c.part == DamagePart::Arm) {
                    const Vec3 m = cfg_.motorLayout[static_cast<size_t>(c.index)].position;
                    const Vec3 armDir = Vec3{m.x, m.y, 0} / std::max(1e-6, std::hypot(m.x, m.y));
                    vtArm = 0.5 * dot(s.orientation.inverseRotate(vtan), cross(Vec3{0, 0, 1}, armDir));
                }
                applyImpact(c.part, c.index, vImpact, std::max(vn, 0.0), vtArm);
            }
            const double fn = std::max(0.0, cs.stiffness * pen + cs.damping * vn);
            Vec3 f = n * fn;
            const double vt = vtan.norm();
            if (vt > 1e-6) f = f - vtan * (std::min(cs.tangentialDamping * vt, cs.friction * fn) / vt);
            forceWorld += f;
            torqueBody += cross(rBody, s.orientation.inverseRotate(f));
        }
        // Fogliame: resistenza quadratica che cresce con la profondità (rami più fitti verso l'interno).
        for (const Obstacle* o : near) {
            if (o->material != ObstacleMaterial::Foliage) continue;
            const double d = obstacleDistance(*o, s.position);
            if (d >= 0) continue;
            tel_.inFoliage = true;
            constexpr double kFoliageDrag = 0.8;  // kg/m: a 10 m/s circa 80 N, il drone si ferma in pochi metri
            forceWorld += s.velocity * (-kFoliageDrag * std::min(1.0, -d / 0.5) * s.velocity.norm());
        }
    }
    body_.step(forceWorld, torqueBody, dt);

    for (size_t i = 0; i < motors_.size(); ++i) rotorAngle_[i] = std::fmod(rotorAngle_[i] + motors_[i].state().omega * dt, 2 * kPi);

    tel_.time += dt;
    tel_.gyroDps = s.angularVelocity * kRad2Deg;
    tel_.gyroMeasuredDps = sd.gyroDps;
    {
        const Quat& qe = sd.attitude;
        const Quat& qt = s.orientation;
        const double d = std::fabs(qe.w * qt.w + qe.x * qt.x + qe.y * qt.y + qe.z * qt.z);
        tel_.attitudeErrorDeg = 2.0 * std::acos(std::min(1.0, d)) * kRad2Deg;
        const Vec3 ze = qe.rotate({0, 0, 1}), zt = qt.rotate({0, 0, 1});
        tel_.tiltErrorDeg = std::acos(std::clamp(dot(ze, zt), -1.0, 1.0)) * kRad2Deg;
        double dh = qe.yaw() - qt.yaw();
        while (dh > kPi) dh -= 2 * kPi;
        while (dh < -kPi) dh += 2 * kPi;
        tel_.headingErrorDeg = std::fabs(dh) * kRad2Deg;
    }
    tel_.estimatedPosition = sd.position;
    tel_.estimatedVelocity = sd.velocity;
    tel_.gpsInnovationM = est.gpsInnovationM;
    tel_.estimatedRollDeg = sd.attitude.roll() * kRad2Deg;
    tel_.estimatedPitchDeg = sd.attitude.pitch() * kRad2Deg;
    tel_.estimatedHeadingDeg = sd.attitude.yaw() * kRad2Deg;
    tel_.altitudeErrorM = sd.altitude - s.position.z;
    tel_.positionErrorM = std::hypot(sd.position.x - s.position.x, sd.position.y - s.position.y);
    tel_.gpsFix = gps.fix;
    tel_.gpsSatellites = gps.satellites;
    tel_.damageScore = damage_.severityScore();
    tel_.destroyed = damage_.destroyed;
    tel_.setpointDps = fc.setpointDps;
    tel_.pidSum = fc.pidSum;
    tel_.batteryVoltage = battery_.state().voltage;
    tel_.batteryCurrent = packCurrent;
    tel_.consumedMah = battery_.state().consumedMah;
    tel_.soc = battery_.state().soc;
    tel_.position = s.position;
    tel_.velocity = s.velocity;
    tel_.roll = s.orientation.roll() * kRad2Deg;
    tel_.pitch = s.orientation.pitch() * kRad2Deg;
    tel_.yaw = s.orientation.yaw() * kRad2Deg;
    tel_.tilt = s.orientation.tilt() * kRad2Deg;
    tel_.armed = fc.armed;
    tel_.onGround = onGround;
    tel_.saturated = fc.saturated;
    tel_.turtle = fc.turtle;
    tel_.activeMode = fc.activeMode;
    tel_.failsafe = fc.failsafe;
    tel_.gpsFallback = fc.gpsFallback;
    tel_.hoverEstimate = fc.hoverEstimate;
    tel_.wind = wind;
    tel_.vortexRing = vrsMax;
    tel_.batteryTempC = battery_.state().temperatureC;
    tel_.escTempC = escHeat_.temperature();
    tel_.vtxTempC = vtxHeat_.temperature();
    tel_.vtxPowerFactor = vtxFactor;
    tel_.brownout = brownout_;
    tel_.currentLimitScale = fc.currentLimitScale;
}

}  // namespace mfm
