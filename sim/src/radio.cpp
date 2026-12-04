#include "mfm/radio.hpp"
#include "mfm/ew.hpp"
#include "mfm/relay.hpp"

namespace mfm {

double sumDbm(double a, double b) { return mwToDbm(dbmToMw(a) + dbmToMw(b)); }

double bandOverlapHz(const Band& a, const Band& b) { return std::max(0.0, std::min(a.highHz, b.highHz) - std::max(a.lowHz, b.lowHz)); }

std::vector<Band> controlChannels(const ControlRadioSpec& s, double bw) {
    std::vector<Band> out;
    const int n = std::max(1, s.channels);
    const double spacing = s.hopSpanHz / n, start = s.freqHz - 0.5 * s.hopSpanHz + 0.5 * spacing;
    for (int i = 0; i < n; ++i) out.push_back(Band::around(start + i * spacing, bw));
    return out;
}

// ---------------------------------------------------------------- Antenne
double antennaGainDbi(const AntennaSpec& a, const Vec3& dir) {
    const double n = dir.norm();
    const double c = n > 1e-12 ? std::clamp(dir.z / n, -1.0, 1.0) : 1.0;  // coseno dell'angolo dall'asse
    const double s = std::sqrt(std::max(0.0, 1.0 - c * c));
    switch (a.type) {
    case AntennaType::Dipole: {
        if (s < 1e-3) return -25.0;  // nullo lungo l'elemento
        const double f = std::cos(kPi / 2.0 * c) / s;
        return std::max(-25.0, 10.0 * std::log10(1.64 * f * f) + (a.peakGainDbi - 2.15));
    }
    case AntennaType::CircularOmni:
        return a.peakGainDbi + 10.0 * std::log10(0.25 + 0.75 * s * s);  // massimo all'orizzonte, −6 dB sopra
    default: {  // direttive: lobo principale parabolico, retro limitato dal rapporto avanti/indietro
        const double alpha = std::acos(c) * kRad2Deg;
        const double back = a.peakGainDbi - a.frontToBackDb;
        if (alpha > 90.0) return back;
        return std::max(back, a.peakGainDbi - 12.0 * (alpha / a.beamwidthDeg) * (alpha / a.beamwidthDeg));
    }
    }
}

// ---------------------------------------------------------------- Percorso
double freeSpaceLossDb(double d, double f) { return 20.0 * std::log10(std::max(d, 1.0)) + 20.0 * std::log10(f) - 147.55; }

double radioHorizonM(double h1, double h2) { return 4120.0 * (std::sqrt(std::max(h1, 0.0)) + std::sqrt(std::max(h2, 0.0))); }

double flatEarthPathLossDb(double d, double f, double h1, double h2) {
    h1 = std::max(h1, 0.5);
    h2 = std::max(h2, 0.5);
    d = std::max(d, 1.0);
    const double lambda = kLightSpeed / f;
    double pl = freeSpaceLossDb(d, f);
    const double breakpoint = 4.0 * kPi * h1 * h2 / lambda;
    if (d > breakpoint) pl = std::max(pl, 40.0 * std::log10(d) - 20.0 * std::log10(h1 * h2));  // due raggi
    const double horizon = radioHorizonM(h1, h2);
    if (d > horizon) pl += std::min(80.0, 100.0 * (d / horizon - 1.0));  // oltre l'orizzonte: diffrazione terrestre
    return pl;
}

double thermalNoiseDbm(double b, double nf) { return -174.0 + 10.0 * std::log10(b) + nf; }

static Vec3 normalized(const Vec3& v) {
    const double n = v.norm();
    return n > 1e-12 ? v / n : Vec3{0, 0, 1};
}

double polarizationLossDb(const LinkEnd& a, const LinkEnd& b) {
    const Polarization pa = a.antenna.spec.polarization, pb = b.antenna.spec.polarization;
    if (pa != Polarization::Linear && pb != Polarization::Linear) return pa == pb ? 0.0 : 22.0;
    if (pa != pb) return 3.0;  // lineare contro circolare
    // Lineare–lineare: angolo fra i campi elettrici proiettati sul piano perpendicolare alla direzione di propagazione.
    const Vec3 u = normalized(b.position - a.position);
    auto proj = [&](const LinkEnd& e) {
        const Vec3 w = e.orientation.rotate(normalized(e.antenna.polarizationAxis));
        return w - u * dot(w, u);
    };
    const Vec3 ea = proj(a), eb = proj(b);
    const double na = ea.norm(), nb = eb.norm();
    if (na < 1e-6 || nb < 1e-6) return 0.0;  // guardando lungo l'elemento: lo gestisce il diagramma
    const double cs = dot(ea, eb) / (na * nb);
    return std::min(25.0, -10.0 * std::log10(std::max(cs * cs, 1e-3)));
}

static double shadowLoss(const LinkEnd& e, const Vec3& towardOtherWorld) {
    if (e.antenna.shadowLossDb <= 0) return 0.0;
    const Vec3 local = e.orientation.inverseRotate(towardOtherWorld);
    const double k = std::clamp((-dot(local, normalized(e.antenna.clearSide)) - 0.3) / 0.5, 0.0, 1.0);
    return k * e.antenna.shadowLossDb;
}

static double gainToward(const LinkEnd& e, const Vec3& towardOtherWorld) {
    const Vec3 local = e.orientation.inverseRotate(towardOtherWorld);
    const double c = dot(normalized(local), normalized(e.antenna.axis));
    return antennaGainDbi(e.antenna.spec, {std::sqrt(std::max(0.0, 1.0 - c * c)), 0.0, c});
}

LinkBudget computeLink(const LinkEnd& tx, double txPowerDbm, const LinkEnd& rx, double freqHz, double extra) {
    LinkBudget b;
    const Vec3 delta = rx.position - tx.position;
    b.distanceM = delta.norm();
    const Vec3 u = normalized(delta);
    b.txGainDbi = gainToward(tx, u);
    b.rxGainDbi = gainToward(rx, -u);
    b.polarizationLossDb = polarizationLossDb(tx, rx);
    b.shadowLossDb = shadowLoss(tx, u) + shadowLoss(rx, -u);
    b.pathLossDb = flatEarthPathLossDb(b.distanceM, freqHz, tx.heightAgl, rx.heightAgl) + extra;
    b.receivedDbm = txPowerDbm + b.txGainDbi + b.rxGainDbi - b.pathLossDb - b.polarizationLossDb - b.shadowLossDb -
                    tx.antenna.extraLossDb - rx.antenna.extraLossDb;
    return b;
}

// ---------------------------------------------------------------- Comando
double packetSuccessProbability(double snr, double req) { return 1.0 / (1.0 + std::exp(-(snr - req) / 1.0)); }

double ControlLink::requiredSnrDb() const {
    const PacketMode& m = mode();
    return m.sensitivityDbm - thermalNoiseDbm(m.bandwidthHz, spec_.noiseFigureDb);
}

const ControlStatus& ControlLink::update(double rx, double interf, double dt, const std::vector<double>* chan) {
    const PacketMode& m = mode();
    const double thermal = thermalNoiseDbm(m.bandwidthHz, spec_.noiseFigureDb), req = requiredSnrDb();
    const bool hop = chan && !chan->empty();
    double meanI = interf;
    if (hop) {
        double sum = 0;
        for (double c : *chan) sum += dbmToMw(c);
        meanI = sumDbm(interf, mwToDbm(sum / static_cast<double>(chan->size())));
    }
    const double noise = sumDbm(thermal, meanI);
    st_.rssiDbm = rx;
    st_.snrDb = rx - noise;
    st_.interferenceDbm = meanI;
    st_.jammed = meanI > thermal + 3.0;
    const double p = packetSuccessProbability(st_.snrDb, req);
    sinceGood_ += dt;
    packetAcc_ += m.rateHz * dt;
    while (packetAcc_ >= 1.0) {
        packetAcc_ -= 1.0;
        double pk = p;
        if (hop) {  // il pacchetto cade su un canale del salto: conta l'interferenza di quel canale
            const size_t k = std::min(chan->size() - 1, static_cast<size_t>(rng_.uniform() * static_cast<double>(chan->size())));
            pk = packetSuccessProbability(rx - sumDbm(thermal, sumDbm(interf, (*chan)[k])), req);
        }
        const bool ok = rng_.uniform() < pk;
        window_.push_back(ok);
        if (ok) sinceGood_ = 0;
    }
    while (window_.size() > static_cast<size_t>(m.rateHz)) window_.pop_front();  // finestra di 1 s
    size_t good = 0;
    for (bool b : window_) good += b;
    st_.lqPercent = window_.empty() ? 0.0 : 100.0 * static_cast<double>(good) / static_cast<double>(window_.size());
    st_.valid = sinceGood_ < spec_.failsafeTimeout;
    st_.latencyMs = 1000.0 / m.rateHz + 5.0;
    return st_;
}

// ---------------------------------------------------------------- Video
VideoQuality videoQuality(const VideoRadioSpec& v, double rx, double interf) {
    return videoQualityFromSnr(v, rx - sumDbm(thermalNoiseDbm(v.bandwidthHz, v.noiseFigureDb), interf));
}

VideoQuality videoQualityFromSnr(const VideoRadioSpec& v, double snr) {
    VideoQuality q;
    q.latencyMs = v.latencyMs;
    if (v.system == VideoSystem::Fiber) {
        q.snrDb = 60; q.noise = q.colorLoss = q.syncLoss = q.blocking = 0; q.frozen = q.lost = false;
        return q;
    }
    q.snrDb = snr;
    if (v.system == VideoSystem::Analog) {
        // Degradazione graduale: neve, poi perdita di colore, poi rollio del quadro.
        q.noise = std::clamp((25.0 - snr) / 20.0, 0.0, 1.0);
        q.colorLoss = std::clamp((15.0 - snr) / 8.0, 0.0, 1.0);
        q.syncLoss = std::clamp((9.0 - snr) / 7.0, 0.0, 1.0);
        q.blocking = 0;
        q.frozen = false;
        q.lost = snr < 2.0;
    } else {
        // Digitale: perfetto fino alla soglia, poi blocchi, congelamenti e perdita ("effetto scogliera").
        const double margin = snr - v.cliffSnrDb;
        q.noise = q.colorLoss = q.syncLoss = 0;
        q.blocking = std::clamp((2.0 - margin) / 3.0, 0.0, 1.0);
        q.frozen = margin < -1.0;
        q.lost = margin < -2.0;
    }
    return q;
}

// ---------------------------------------------------------------- Preset
namespace radio_presets {
AntennaSpec arcspireD868() { return {"Arcspire D868", AntennaType::Dipole, 2.15, 360, 0, Polarization::Linear}; }
AntennaSpec arcspireD24() { return {"Arcspire D24", AntennaType::Dipole, 2.15, 360, 0, Polarization::Linear}; }
AntennaSpec arcspireC58R() { return {"Arcspire C58-R", AntennaType::CircularOmni, 1.8, 360, 0, Polarization::RHCP}; }
AntennaSpec arcspireP58R() { return {"Arcspire P58-R", AntennaType::Patch, 8.5, 70, 18, Polarization::RHCP}; }
AntennaSpec arcspireH58R() { return {"Arcspire H58-R", AntennaType::Helix, 13.0, 35, 20, Polarization::RHCP}; }
AntennaSpec arcspireY868() { return {"Arcspire Y868", AntennaType::Yagi, 10.0, 50, 18, Polarization::Linear}; }

ControlRadioSpec ondalinkLR() {
    ControlRadioSpec s;
    s.name = "Ondalink LR";
    s.freqHz = 868e6;
    s.modes = {{25, -120, 500e3}, {50, -117.5, 500e3}, {100, -112, 500e3}, {200, -105, 500e3}};
    s.maxTxPowerDbm = 30;
    s.hopSpanHz = 26e6;
    s.channels = 40;
    return s;
}
ControlRadioSpec ondalink2G4() {
    ControlRadioSpec s;
    s.name = "Ondalink 2G4";
    s.freqHz = 2.44e9;
    s.modes = {{50, -112, 812e3}, {150, -108, 812e3}, {250, -105, 812e3}, {500, -98, 812e3}};
    s.maxTxPowerDbm = 27;
    s.hopSpanHz = 80e6;
    s.channels = 80;
    return s;
}
ControlRadioSpec ondalinkDualLow() { ControlRadioSpec s = ondalinkLR(); s.name = "Ondalink Dual (868)"; return s; }
ControlRadioSpec ondalinkDualHigh() { ControlRadioSpec s = ondalink2G4(); s.name = "Ondalink Dual (2,4)"; return s; }
VideoRadioSpec ondalinkA58() { return {"Ondalink A58", VideoSystem::Analog, 5.8e9, 20e6, 8, 1, 8}; }
VideoRadioSpec ondalinkD58() { return {"Ondalink D58", VideoSystem::Digital, 5.8e9, 20e6, 6, 28, 8}; }
}  // namespace radio_presets

// ---------------------------------------------------------------- Sistema
GroundStation defaultGroundStation(const Vec3& position) {
    using namespace radio_presets;
    GroundStation g;
    g.position = position;
    g.heightAgl = 2.0;
    g.controlTx = {arcspireY868(), {1, 0, 0}, {0, 0, 1}, {0, 0, 1}, 0, 0.5};
    g.videoRx = {{arcspireP58R(), {1, 0, 0}, {0, 0, 1}, {0, 0, 1}, 0, 0.5},
                 {arcspireC58R(), {0, 0, 1}, {0, 0, 1}, {0, 0, 1}, 0, 0.5}};
    return g;
}

DroneRadio defaultDroneRadio() {
    using namespace radio_presets;
    DroneRadio d;
    d.controlRx = {arcspireD868(), {0, 0, 1}, {0, 0, 1}, {0, 0, 1}, 10.0, 0.3};
    d.vtx = {arcspireC58R(), {0, 0, 1}, {0, 0, 1}, {0, 0, 1}, 12.0, 0.3};
    return d;
}

RadioSystem::RadioSystem(const GroundStation& gs, const DroneRadio& dr, const ControlRadioSpec& cs, size_t mode,
                         const VideoRadioSpec& vs)
    : gs_(gs), dr_(dr), cspec_(cs), vspec_(vs), ctl_(cs, mode), vtxPowerNowDbm_(dr.vtxPowerDbm) {}

double RadioSystem::providerExtra(const Vec3& a, double ha, const Vec3& b, double hb, double f) const {
    if (!provider_) return 0.0;
    return provider_(a, b, f) - flatEarthPathLossDb((b - a).norm(), f, ha, hb);
}

void RadioSystem::setSecondaryControl(const ControlRadioSpec& spec, size_t mode, const AntennaMount& stationTx, double txPowerDbm,
                                      const AntennaMount& droneRx) {
    second_.clear();
    second_.push_back({spec, ControlLink(spec, mode, 91), stationTx, droneRx, txPowerDbm});
}

void RadioSystem::setRelay(Relay* r) {
    relay_ = r;
    relayLink_.clear();
    if (r) relayLink_.emplace_back(r->spec.downControl, r->spec.downControlMode, 133);
}

ControlStatus RadioSystem::hopControl(const ControlRadioSpec& spec, ControlLink& link, const LinkEnd& tx, double txDbm, const LinkEnd& rx,
                                      double dt, double extraPath, double interf, LinkBudget* budget) {
    const LinkBudget b = computeLink(tx, txDbm, rx, spec.freqHz,
                                     extraPath + providerExtra(tx.position, tx.heightAgl, rx.position, rx.heightAgl, spec.freqHz));
    if (budget) *budget = b;
    if (!env_) return link.update(b.receivedDbm, interf, dt);
    const std::vector<double> chan = env_->channelInterferenceDbm(rx, controlChannels(spec, link.mode().bandwidthHz));
    return link.update(b.receivedDbm, interf, dt, &chan);
}

ControlStatus RadioSystem::stepControl(const ControlRadioSpec& spec, ControlLink& link, const AntennaMount& stationTx, double txDbm,
                                       const AntennaMount& droneRxMount, const Vec3& pos, const Quat& att, double hAgl, double dt,
                                       double rxLoss, double extraPath, double interf, LinkBudget* budget) {
    const Quat stationQ = Quat::fromEuler(0, -gs_.pitchRad, gs_.yawRad);
    const LinkEnd station{gs_.position, stationQ, gs_.heightAgl, stationTx};
    AntennaMount rxMount = droneRxMount;
    rxMount.extraLossDb += rxLoss;
    const LinkEnd droneRx{pos + att.rotate(dr_.controlRxPosition), att, hAgl, rxMount};
    return hopControl(spec, link, station, txDbm, droneRx, dt, extraPath, interf, budget);
}

double RadioSystem::stationVideo(const VideoRadioSpec& v, const LinkEnd& tx, double txDbm, double extraPath, double interf,
                                 LinkBudget* budget, double* interfOut) const {
    const Quat stationQ = Quat::fromEuler(0, -gs_.pitchRad, gs_.yawRad);
    const double extra = extraPath + providerExtra(tx.position, tx.heightAgl, gs_.position, gs_.heightAgl, v.freqHz);
    const double thermal = thermalNoiseDbm(v.bandwidthHz, v.noiseFigureDb);
    const Band band = Band::around(v.freqHz, v.bandwidthHz);
    double best = -1e9;
    for (const auto& m : gs_.videoRx) {  // diversità: vince il ricevitore con il miglior rapporto segnale/(rumore+disturbo)
        const LinkEnd rx{gs_.position, stationQ, gs_.heightAgl, m};
        const LinkBudget b = computeLink(tx, txDbm, rx, v.freqHz, extra);
        const double i = env_ ? sumDbm(interf, env_->interferenceDbm(rx, band)) : interf;
        const double sinr = b.receivedDbm - sumDbm(thermal, i);
        if (sinr > best) {
            best = sinr;
            if (budget) *budget = b;
            if (interfOut) *interfOut = i;
        }
    }
    return best;
}

void RadioSystem::stepRelay(const Vec3& pos, const Quat& att, double hAgl, double dt, double rxLoss, double vtxLoss, double extraPath,
                            double ctlInterf, double vidInterf) {
    Relay& r = *relay_;
    const bool on = r.working();
    st_.viaRelay = true;
    st_.relay = r.spec.name;
    const Quat stationQ = Quat::fromEuler(0, -gs_.pitchRad, gs_.yawRad);
    // Comando: stazione → ripetitore → drone. Il ripetitore spento non riceve e non trasmette.
    const LinkEnd station{gs_.position, stationQ, gs_.heightAgl, gs_.controlTx};
    const LinkEnd upRx{r.position, r.attitude, r.heightAgl, r.spec.upControlRx};
    const LinkEnd downTx{r.position, r.attitude, r.heightAgl, r.spec.downControlTx};
    AntennaMount rxMount = dr_.controlRx;
    rxMount.extraLossDb += rxLoss;
    const LinkEnd droneRx{pos + att.rotate(dr_.controlRxPosition), att, hAgl, rxMount};
    const ControlStatus a = hopControl(cspec_, ctl_, station, on ? gs_.controlTxPowerDbm : -300.0, upRx, dt, extraPath, ctlInterf,
                                       &st_.controlBudget);
    const ControlStatus b = hopControl(r.spec.downControl, relayLink_[0], downTx, on ? r.spec.downControlPowerDbm : -300.0, droneRx, dt,
                                       extraPath, ctlInterf, nullptr);
    ControlStatus c;
    c.valid = on && a.valid && b.valid;
    c.lqPercent = on ? a.lqPercent * b.lqPercent / 100.0 : 0.0;  // ogni pacchetto deve superare entrambe le tratte
    c.latencyMs = a.latencyMs + b.latencyMs + r.spec.controlDelayMs;
    const ControlStatus& worst = a.snrDb < b.snrDb ? a : b;
    c.rssiDbm = std::min(a.rssiDbm, b.rssiDbm);
    c.snrDb = worst.snrDb;
    c.interferenceDbm = worst.interferenceDbm;
    c.jammed = a.jammed || b.jammed;
    st_.control = c;
    st_.controlLinks = {a, b};

    // Video: drone → ripetitore → stazione.
    AntennaMount vtxMount = dr_.vtx;
    vtxMount.extraLossDb += vtxLoss;
    const LinkEnd droneTx{pos + att.rotate(dr_.vtxPosition), att, hAgl, vtxMount};
    const LinkEnd downRx{r.position, r.attitude, r.heightAgl, r.spec.downVideoRx};
    const LinkBudget b1 = computeLink(droneTx, vtxPowerNowDbm_, downRx, vspec_.freqHz,
                                      extraPath + providerExtra(droneTx.position, hAgl, r.position, r.heightAgl, vspec_.freqHz));
    const double i1 = env_ ? sumDbm(vidInterf, env_->interferenceDbm(downRx, Band::around(vspec_.freqHz, vspec_.bandwidthHz))) : vidInterf;
    VideoQuality q1 = videoQuality(vspec_, on ? b1.receivedDbm : -300.0, i1);
    const LinkEnd upTx{r.position, r.attitude, r.heightAgl, r.spec.upVideoTx};
    double i2 = vidInterf;
    stationVideo(r.spec.upVideo, upTx, on ? r.spec.upVideoPowerDbm : -300.0, extraPath, vidInterf, &st_.videoBudget, &i2);
    const VideoQuality q2 = videoQuality(r.spec.upVideo, st_.videoBudget.receivedDbm, i2);
    VideoQuality q;
    if (vspec_.system == VideoSystem::Analog && r.spec.upVideo.system == VideoSystem::Analog) {
        // Due tratte analogiche: i rumori si sommano.
        q = videoQualityFromSnr(vspec_, -10.0 * std::log10(std::pow(10.0, -q1.snrDb / 10.0) + std::pow(10.0, -q2.snrDb / 10.0)));
    } else {
        // Con una tratta digitale il ripetitore ricodifica: restano i difetti peggiori di ciascuna tratta.
        q = q1;
        q.snrDb = std::min(q1.snrDb, q2.snrDb);
        q.noise = std::max(q1.noise, q2.noise);
        q.colorLoss = std::max(q1.colorLoss, q2.colorLoss);
        q.syncLoss = std::max(q1.syncLoss, q2.syncLoss);
        q.blocking = std::max(q1.blocking, q2.blocking);
        q.frozen = q1.frozen || q2.frozen;
        q.lost = q1.lost || q2.lost;
    }
    q.latencyMs = q1.latencyMs + q2.latencyMs + r.spec.videoDelayMs;
    st_.video = q;
    st_.videoHops = {q1, q2};
    st_.videoInterferenceDbm = i2;
    st_.distanceM = (pos - gs_.position).norm();
}

const RadioStatus& RadioSystem::step(const Vec3& pos, const Quat& att, double hAgl, double dt, double rxLoss, double vtxLoss,
                                     double vtxFactor, double extraPath, double ctlInterf, double vidInterf) {
    vtxPowerNowDbm_ = dr_.vtxPowerDbm + 10.0 * std::log10(std::max(vtxFactor, 1e-3));
    st_.videoHops.clear();
    if (relay_) {
        stepRelay(pos, att, hAgl, dt, rxLoss, vtxLoss, extraPath, ctlInterf, vidInterf);
        return st_;
    }
    st_.viaRelay = false;
    st_.relay.clear();
    st_.controlLinks.clear();
    st_.control = stepControl(cspec_, ctl_, gs_.controlTx, gs_.controlTxPowerDbm, dr_.controlRx, pos, att, hAgl, dt, rxLoss, extraPath,
                              ctlInterf, &st_.controlBudget);
    st_.controlLinks.push_back(st_.control);
    for (auto& s2 : second_) {  // doppia banda: vale la migliore
        const ControlStatus c2 = stepControl(s2.spec, s2.link, s2.stationTx, s2.txPowerDbm, s2.droneRx, pos, att, hAgl, dt, rxLoss,
                                             extraPath, ctlInterf, nullptr);
        st_.controlLinks.push_back(c2);
        ControlStatus& c = st_.control;
        const bool secondBetter = (c2.valid && !c.valid) || (c2.valid == c.valid && c2.lqPercent > c.lqPercent);
        const ControlStatus best = secondBetter ? c2 : c;
        c.valid = c.valid || c2.valid;
        c.lqPercent = std::max(c.lqPercent, c2.lqPercent);
        c.rssiDbm = best.rssiDbm;
        c.snrDb = best.snrDb;
        c.latencyMs = best.latencyMs;
        c.interferenceDbm = best.interferenceDbm;
        c.jammed = c.jammed && c2.jammed;
    }

    AntennaMount vtxMount = dr_.vtx;
    vtxMount.extraLossDb += vtxLoss;
    const LinkEnd droneTx{pos + att.rotate(dr_.vtxPosition), att, hAgl, vtxMount};
    st_.videoBudget = LinkBudget{};
    st_.videoInterferenceDbm = vidInterf;
    stationVideo(vspec_, droneTx, vtxPowerNowDbm_, extraPath, vidInterf, &st_.videoBudget, &st_.videoInterferenceDbm);
    st_.video = videoQuality(vspec_, st_.videoBudget.receivedDbm, st_.videoInterferenceDbm);
    st_.distanceM = st_.controlBudget.distanceM;
    return st_;
}

std::vector<Emission> RadioSystem::emissions(const Vec3& pos, const Quat& att, double hAgl) const {
    std::vector<Emission> out;
    const Quat stationQ = Quat::fromEuler(0, -gs_.pitchRad, gs_.yawRad);
    auto control = [&](const ControlRadioSpec& spec, const AntennaMount& tx, double dbm, const AntennaMount& droneRx) {
        const Band b = Band::around(spec.freqHz, spec.hopSpanHz);
        out.push_back({"stazione: comando " + spec.name, EmitterKind::ControlLink, Side::Union, b, dbm, gs_.position, stationQ,
                       gs_.heightAgl, tx});
        out.push_back({"drone: telemetria " + spec.name, EmitterKind::Telemetry, Side::Union, b,
                       dr_.telemetryPowerDbm + 10.0 * std::log10(dr_.telemetryRatio), pos + att.rotate(dr_.controlRxPosition), att,
                       hAgl, droneRx});
    };
    if (relay_) {
        const Relay& r = *relay_;
        out.push_back({"stazione: comando " + cspec_.name, EmitterKind::ControlLink, Side::Union, Band::around(cspec_.freqHz, cspec_.hopSpanHz),
                       gs_.controlTxPowerDbm, gs_.position, stationQ, gs_.heightAgl, gs_.controlTx});
        const ControlRadioSpec& dc = r.spec.downControl;
        const Band downBand = Band::around(dc.freqHz, dc.hopSpanHz);
        if (r.working()) {
            out.push_back({"ripetitore " + r.spec.name + ": comando", EmitterKind::ControlLink, Side::Union, downBand, r.spec.downControlPowerDbm,
                           r.position, r.attitude, r.heightAgl, r.spec.downControlTx});
            out.push_back({"ripetitore " + r.spec.name + ": video", EmitterKind::Video, Side::Union,
                           Band::around(r.spec.upVideo.freqHz, r.spec.upVideo.bandwidthHz), r.spec.upVideoPowerDbm, r.position, r.attitude,
                           r.heightAgl, r.spec.upVideoTx});
        }
        out.push_back({"drone: telemetria " + dc.name, EmitterKind::Telemetry, Side::Union, downBand,
                       dr_.telemetryPowerDbm + 10.0 * std::log10(dr_.telemetryRatio), pos + att.rotate(dr_.controlRxPosition), att, hAgl,
                       dr_.controlRx});
    } else {
        control(cspec_, gs_.controlTx, gs_.controlTxPowerDbm, dr_.controlRx);
        for (const auto& s2 : second_) control(s2.spec, s2.stationTx, s2.txPowerDbm, s2.droneRx);
    }
    if (vspec_.system != VideoSystem::Fiber)
        out.push_back({"drone: video " + vspec_.name, EmitterKind::Video, Side::Union, Band::around(vspec_.freqHz, vspec_.bandwidthHz),
                       vtxPowerNowDbm_, pos + att.rotate(dr_.vtxPosition), att, hAgl, dr_.vtx});
    return out;
}

}  // namespace mfm
