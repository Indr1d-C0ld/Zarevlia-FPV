#include "mfm/ew.hpp"

namespace mfm {

namespace {
constexpr double kInfoRate = 0.05;  // misure utili al secondo per unità di rapporto segnale/soglia

double fractionDb(double overlapHz, const Band& b) { return 10.0 * std::log10(std::max(overlapHz, 1e-9) / std::max(b.width(), 1.0)); }

double distanceToSegment(const Vec3& p, const Vec3& a, const Vec3& b) {
    const Vec3 ab = b - a;
    const double l2 = dot(ab, ab);
    const double t = l2 > 1e-12 ? std::clamp(dot(p - a, ab) / l2, 0.0, 1.0) : 0.0;
    return (p - (a + ab * t)).norm();
}

AntennaMount omni(double gainDbi, const char* name = "omnidirezionale") {
    return {{name, AntennaType::CircularOmni, gainDbi, 360, 0, Polarization::Linear}, {0, 0, 1}, {0, 0, 1}, {0, 0, 1}, 0, 1.0};
}
AntennaMount directional(AntennaType t, double gainDbi, double beamDeg, const char* name) {
    return {{name, t, gainDbi, beamDeg, 20, Polarization::Linear}, {1, 0, 0}, {0, 0, 1}, {1, 0, 0}, 0, 0.5};
}
}  // namespace

void GnssEw::applyTo(SensorEnvironment& e) const {
    e.gpsJamming = jamming;
    e.gpsSpoofing = spoofing;
    e.gpsSpoofOffset = spoofOffset;
}

AntennaMount gpsPatchAntenna() {
    return {{"GPS a pannello", AntennaType::Patch, 3.0, 100, 15, Polarization::RHCP}, {0, 0, 1}, {0, 0, 1}, {0, 0, 1}, 0, 0};
}

// ---------------------------------------------------------------- Mondo radio
void RadioEnvironment::jammerEmissions(const Jammer& j, std::vector<Emission>& out) const {
    if (!j.enabled || j.batteryEmpty || !j.transmitting) return;
    const Quat q = Quat::fromEuler(0, -j.pitchRad, j.yawRad);
    for (size_t i = 0; i < j.spec.bands.size(); ++i) {
        const JammerBand& jb = j.spec.bands[i];
        Band b = jb.band;
        const double w = std::min(j.spec.windowHz, b.width());
        if (j.spec.mode == JammerMode::Spot) {
            const double c = i < j.spotCentersHz.size() ? j.spotCentersHz[i] : b.center();
            b = Band::around(std::clamp(c, b.lowHz + 0.5 * w, b.highHz - 0.5 * w), w);
        } else if (j.spec.mode == JammerMode::Sweep) {
            const double frac = std::fmod(j.clock, j.spec.sweepPeriodS) / j.spec.sweepPeriodS;
            b = Band::around(jb.band.lowHz + 0.5 * w + frac * (jb.band.width() - w), w);
        }
        out.push_back({j.spec.name + " #" + std::to_string(i + 1), EmitterKind::Jammer, j.spec.side, b,
                       jb.powerDbm + difficulty.jammerPowerOffsetDb, j.position, q, j.heightAgl, j.spec.antenna});
    }
}

std::vector<Emission> RadioEnvironment::activeEmissions() const {
    std::vector<Emission> out;
    for (const auto& j : jammers) jammerEmissions(j, out);
    out.insert(out.end(), emitters.begin(), emitters.end());
    return out;
}

double RadioEnvironment::receivedDbm(const Emission& e, const LinkEnd& rx) const {
    const LinkEnd tx{e.position, e.orientation, e.heightAgl, e.antenna};
    const double f = e.band.center();
    double extra = 0;
    if (provider_) extra = provider_(tx.position, rx.position, f) - flatEarthPathLossDb((rx.position - tx.position).norm(), f, e.heightAgl, rx.heightAgl);
    return computeLink(tx, e.powerDbm, rx, f, extra).receivedDbm;
}

double RadioEnvironment::noisePsdDbmHz(const Vec3& at, double f) const {
    double mw = 0;
    for (const auto& l : noiseLines) {
        const double d = std::max(1.0, distanceToSegment(at, l.a, l.b));
        mw += dbmToMw(l.psdAt1mDbmHz - 10.0 * std::log10(d) + l.slopeDbPerDecade * std::log10(f / l.refFreqHz));
    }
    return mwToDbm(mw);
}

std::vector<double> RadioEnvironment::channelInterferenceDbm(const LinkEnd& rx, const std::vector<Band>& channels) const {
    std::vector<double> mw(channels.size(), 0.0);
    if (channels.empty()) return {};
    Band all{channels.front().lowHz, channels.front().highHz};
    for (const auto& c : channels) all = {std::min(all.lowHz, c.lowHz), std::max(all.highHz, c.highHz)};
    for (const auto& e : activeEmissions()) {
        if (bandOverlapHz(e.band, all) <= 0) continue;
        const double p = dbmToMw(receivedDbm(e, rx));
        const double w = std::max(e.band.width(), 1.0);
        for (size_t k = 0; k < channels.size(); ++k) mw[k] += p * bandOverlapHz(e.band, channels[k]) / w;
    }
    std::vector<double> out(channels.size());
    for (size_t k = 0; k < channels.size(); ++k) {
        if (!noiseLines.empty()) mw[k] += dbmToMw(noisePsdDbmHz(rx.position, channels[k].center()) + 10.0 * std::log10(channels[k].width()));
        out[k] = mwToDbm(mw[k]);
    }
    return out;
}

double RadioEnvironment::interferenceDbm(const LinkEnd& rx, const Band& channel) const {
    return channelInterferenceDbm(rx, {channel}).front();
}

GnssEw RadioEnvironment::gnssAt(const Vec3& pos, const Quat& att, double h) const {
    GnssEw g;
    const LinkEnd rx{pos, att, h, gpsPatchAntenna()};
    const Band l1 = Band::around(kGpsL1Hz, kGpsBandwidthHz);
    g.jammingDbm = interferenceDbm(rx, l1);
    g.jsDb = g.jammingDbm - kGpsSignalDbm;
    // Degrado da 20 dB di rapporto disturbo/segnale, aggancio perso a 40 dB (ricevitore civile).
    g.jamming = std::clamp((g.jsDb - 20.0) / 20.0, 0.0, 3.0);
    double best = -1e9;
    for (const auto& s : spoofers) {
        if (!s.enabled) continue;
        const Emission e{s.name, EmitterKind::Spoofer, s.side, l1, s.powerDbm, s.position, Quat{}, s.heightAgl, s.antenna};
        const double p = receivedDbm(e, rx);
        // Il falso segnale deve superare quello vero e non essere sommerso dal disturbo.
        if (p > kGpsSignalDbm + 3.0 && p > g.jammingDbm - 25.0 && p > best) {
            best = p;
            g.spoofing = true;
            g.spoofOffset = s.offset;
            g.spoofer = s.name;
        }
    }
    return g;
}

void RadioEnvironment::step(double dt, const std::vector<Emission>& ours) {
    time_ += dt;
    for (auto& j : jammers) {
        j.clock += dt;
        if (!j.enabled || j.batteryEmpty) {
            j.transmitting = false;
            continue;
        }
        if (j.spec.mode == JammerMode::Reactive) {
            const LinkEnd listener{j.position, Quat::fromEuler(0, -j.pitchRad, j.yawRad), j.heightAgl, j.spec.antenna};
            bool detected = false;
            auto listen = [&](const Emission& e) {
                if (detected || e.side == j.spec.side) return;
                for (const auto& jb : j.spec.bands) {
                    const double ov = bandOverlapHz(e.band, jb.band);
                    if (ov > 0 && receivedDbm(e, listener) + fractionDb(ov, e.band) > j.spec.reactThresholdDbm) { detected = true; return; }
                }
            };
            for (const auto& e : ours) listen(e);
            for (const auto& e : emitters) listen(e);
            j.detectedFor = detected ? j.detectedFor + dt : 0.0;
            if (detected && j.detectedFor >= j.spec.reactDelayS * difficulty.reactDelayScale) j.holdLeft = j.spec.reactHoldS;
            j.transmitting = j.holdLeft > 0;
            j.holdLeft = std::max(0.0, j.holdLeft - dt);
        } else {
            j.transmitting = j.spec.dutyCycle >= 1.0 || std::fmod(j.clock, j.spec.dutyPeriodS) < j.spec.dutyCycle * j.spec.dutyPeriodS;
        }
        if (j.transmitting) {
            j.onTime += dt;
            if (j.onTime >= j.spec.autonomyS) { j.batteryEmpty = true; j.transmitting = false; }
        }
    }
    for (const auto& e : ours) updateTrack(e, dt);
}

void RadioEnvironment::updateTrack(const Emission& e, double dt) {
    EmitterTrack& t = tracks_[e.name];
    if (!t.anchored || (e.position - t.anchor).norm() > 50.0) {  // emettitore spostato: le misure vecchie non servono
        t.information.clear();
        t.anchor = e.position;
        t.anchored = true;
        t.located = false;
        t.errorM = 1e9;
    }
    t.heard = false;
    for (const auto& s : dfSensors) {
        if (s.side == e.side) continue;
        const double ov = bandOverlapHz(e.band, s.band);
        if (ov <= 0) continue;
        const LinkEnd rx{s.position, Quat{}, s.heightAgl, s.antenna};
        const double margin = receivedDbm(e, rx) + fractionDb(ov, e.band) - (s.sensitivityDbm + difficulty.dfSensitivityOffsetDb);
        if (margin <= 0) continue;
        t.heard = true;
        t.information[s.name] += dt * kInfoRate * std::min(std::pow(10.0, margin / 10.0), 10.0) * difficulty.dfInformationScale;
    }
    if (t.heard) {
        t.heardTimeS += dt;
        if (t.firstHeardS < 0) t.firstHeardS = time_;
    }
    // Errore: un goniometro dà solo la direzione (errore ~ distanza); due incrociano i rilevamenti.
    struct Leg { Vec3 dir; double cross, range; };
    std::vector<Leg> legs;
    for (const auto& s : dfSensors) {
        const auto it = t.information.find(s.name);
        if (it == t.information.end() || it->second <= 0) continue;
        Vec3 d = e.position - s.position;
        d.z = 0;
        const double r = std::max(d.norm(), 1.0);
        const double sigma = s.bearingSigmaDeg * kDeg2Rad / std::sqrt(1.0 + it->second);
        legs.push_back({d / r, r * sigma, r});
    }
    double err = 1e9;
    for (size_t i = 0; i < legs.size(); ++i) {
        err = std::min(err, legs[i].range);
        for (size_t k = i + 1; k < legs.size(); ++k) {
            const double sn = std::fabs(legs[i].dir.x * legs[k].dir.y - legs[i].dir.y * legs[k].dir.x);
            err = std::min(err, std::hypot(legs[i].cross, legs[k].cross) / std::max(sn, 0.1));
        }
    }
    t.errorM = err;
    if (!t.located && err < difficulty.locateErrorM) {
        t.located = true;
        t.locatedAtS = time_;
    }
}

const EmitterTrack* RadioEnvironment::track(const std::string& name) const {
    const auto it = tracks_.find(name);
    return it == tracks_.end() ? nullptr : &it->second;
}

void RadioEnvironment::forgetTrack(const std::string& name) { tracks_.erase(name); }

// ---------------------------------------------------------------- Analizzatore
SpectrumTrace sweepSpectrum(const RadioEnvironment& env, const AnalyzerSpec& a, const Vec3& pos, const Quat& q, double h,
                            const std::vector<Emission>& extra) {
    SpectrumTrace t;
    t.span = a.span;
    const size_t n = std::max<size_t>(1, static_cast<size_t>(std::ceil(a.span.width() / a.rbwHz)));
    t.binHz = a.span.width() / static_cast<double>(n);
    t.floorDbm = thermalNoiseDbm(t.binHz, a.noiseFigureDb);
    std::vector<Band> bins(n);
    for (size_t i = 0; i < n; ++i) bins[i] = Band::around(t.freqOf(i), t.binHz);
    const LinkEnd rx{pos, q, h, a.antenna};
    std::vector<double> mw(n, dbmToMw(t.floorDbm));
    const std::vector<double> world = env.channelInterferenceDbm(rx, bins);
    for (size_t i = 0; i < n; ++i) mw[i] += dbmToMw(world[i]);
    for (const auto& e : extra) {
        if (bandOverlapHz(e.band, a.span) <= 0) continue;
        const double p = dbmToMw(env.receivedDbm(e, rx)), w = std::max(e.band.width(), 1.0);
        const size_t i0 = static_cast<size_t>(std::max(0.0, (e.band.lowHz - a.span.lowHz) / t.binHz));
        for (size_t i = i0; i < n && bins[i].lowHz < e.band.highHz; ++i) mw[i] += p * bandOverlapHz(e.band, bins[i]) / w;
    }
    t.binDbm.resize(n);
    for (size_t i = 0; i < n; ++i) t.binDbm[i] = mwToDbm(mw[i]);
    return t;
}

std::vector<SpectrumPeak> findPeaks(const SpectrumTrace& t, double above) {
    std::vector<SpectrumPeak> out;
    const double thr = t.floorDbm + above;
    size_t i = 0;
    while (i < t.binDbm.size()) {
        if (t.binDbm[i] <= thr) { ++i; continue; }
        size_t k = i;
        SpectrumPeak p;
        while (k < t.binDbm.size() && t.binDbm[k] > thr) { p.peakDbm = std::max(p.peakDbm, t.binDbm[k]); ++k; }
        p.centerHz = 0.5 * (t.freqOf(i) + t.freqOf(k - 1));
        p.widthHz = static_cast<double>(k - i) * t.binHz;
        out.push_back(p);
        i = k;
    }
    return out;
}

BearingScan scanBearing(const RadioEnvironment& env, const AnalyzerSpec& a, const Vec3& pos, double h, const Band& band, double stepDeg,
                        const std::vector<Emission>& extra) {
    BearingScan s;
    const int steps = std::max(1, static_cast<int>(std::lround(360.0 / stepDeg)));
    for (int k = 0; k < steps; ++k) {
        const double az = k * stepDeg * kDeg2Rad;
        const LinkEnd rx{pos, Quat::fromEuler(0, 0, az), h, a.antenna};
        double mw = dbmToMw(env.interferenceDbm(rx, band));
        for (const auto& e : extra) {
            const double ov = bandOverlapHz(e.band, band);
            if (ov > 0) mw += dbmToMw(env.receivedDbm(e, rx)) * ov / std::max(e.band.width(), 1.0);
        }
        const double p = mwToDbm(mw);
        s.powerDbm.push_back(p);
        if (p > s.bestDbm) { s.bestDbm = p; s.bestAzimuthRad = az; }
    }
    return s;
}

std::optional<Vec3> intersectBearings(const Vec3& p1, double az1, const Vec3& p2, double az2) {
    const double d1x = std::cos(az1), d1y = std::sin(az1), d2x = std::cos(az2), d2y = std::sin(az2);
    const double den = d1x * d2y - d1y * d2x;
    if (std::fabs(den) < 1e-6) return std::nullopt;
    const double rx = p2.x - p1.x, ry = p2.y - p1.y;
    const double t1 = (rx * d2y - ry * d2x) / den, t2 = (rx * d1y - ry * d1x) / den;
    if (t1 < 0 || t2 < 0) return std::nullopt;
    return Vec3{p1.x + d1x * t1, p1.y + d1y * t1, 0};
}

// ---------------------------------------------------------------- Catalogo
namespace ew_presets {
namespace {
const Band kB868{850e6, 930e6}, kB900Wide{720e6, 1020e6}, kB24{2400e6, 2485e6}, kB58{5650e6, 5950e6}, kB58Wide{5150e6, 5950e6},
    kBGnss{1560e6, 1610e6};
JammerSpec make(const char* name, Side side, std::vector<JammerBand> bands, AntennaMount ant, double drawW, double autonomyS) {
    JammerSpec s;
    s.name = name;
    s.side = side;
    s.bands = std::move(bands);
    s.antenna = ant;
    s.powerDrawW = drawW;
    s.autonomyS = autonomyS;
    return s;
}
}  // namespace

EwDifficulty recluta() { return {"Recluta", -12, 12, 0.3, 2.0, 40}; }
EwDifficulty veterano() { return {"Veterano", -5, 5, 0.6, 1.4, 60}; }
EwDifficulty realistico() { return {"Realistico", 0, 0, 1, 1, 75}; }

JammerSpec sordakP() {
    return make("Sordak-P", Side::Union, {{kB868, 43}, {kB24, 43}, {kB58, 43}, {kBGnss, 40}},
                directional(AntennaType::Patch, 12, 40, "pannello Sordak"), 250, 2 * 3600.0);
}
JammerSpec skell() {
    return make("Skell", Side::Union, {{kB868, 40}, {kB24, 40}, {kB58, 40}, {kBGnss, 37}},
                directional(AntennaType::Yagi, 14, 30, "direttiva Skell"), 120, 1800);
}
JammerSpec sordakD() {
    return make("Sordak-D", Side::Union, {{kB900Wide, 44}, {kB24, 44}, {kB58Wide, 44}, {kBGnss, 40}}, omni(3), 400, 6 * 3600.0);
}
JammerSpec sordakV() {
    return make("Sordak-V", Side::Union, {{kB900Wide, 47}, {kB24, 47}, {kB58Wide, 47}, {kBGnss, 43}}, omni(4), 900, 12 * 3600.0);
}
JammerSpec sordakG() { return make("Sordak-G", Side::Union, {{kBGnss, 43}}, omni(3), 100, 8 * 3600.0); }
JammerSpec vesskT() { return make("Vessk-T", Side::Kestria, {{kB868, 40}, {kB58, 40}}, omni(3), 120, 3 * 3600.0); }
JammerSpec dravoR() {
    JammerSpec s = make("Dravo-R", Side::Kestria, {{kB868, 41.8}, {kB24, 41.8}, {kB58, 41.8}}, omni(3), 180, 8 * 3600.0);
    s.mode = JammerMode::Reactive;
    return s;
}
JammerSpec ostrelS() {
    JammerSpec s = make("Ostrel-S", Side::Kestria, {{kB868, 44.8}, {kB24, 44.8}, {kB58, 44.8}}, omni(3), 300, 4 * 3600.0);
    s.mode = JammerMode::Sweep;
    s.windowHz = 20e6;
    s.sweepPeriodS = 0.25;
    return s;
}
GnssSpoofer lunevG(const Vec3& position, const Vec3& offset) {
    GnssSpoofer g;
    g.name = "Lunev-G";
    g.position = position;
    g.heightAgl = 3;
    g.powerDbm = 0;
    g.offset = offset;
    g.antenna = omni(0);
    return g;
}
DfSensor pelkDF(const std::string& name, const Vec3& position) {
    DfSensor s;
    s.name = name;
    s.position = position;
    s.heightAgl = 6;
    s.band = {400e6, 6000e6};
    s.sensitivityDbm = -105;
    s.bearingSigmaDeg = 5;
    s.antenna = omni(0, "schiera goniometrica");
    return s;
}
AnalyzerSpec orvelOmni() { return {"Orvel SA-1", {400e6, 6000e6}, 1e6, 8, omni(2)}; }
AnalyzerSpec orvelDirectional() {
    return {"Orvel SA-1 con pannello", {400e6, 6000e6}, 1e6, 8, directional(AntennaType::Patch, 10, 40, "pannello Orvel")};
}
}  // namespace ew_presets

}  // namespace mfm
