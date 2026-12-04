#include "mel/gcs.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace mel::gcs {

namespace {
constexpr double kPi = 3.14159265358979323846;
}

// ---------------------------------------------------------------- Copertura
const CoverageCell& CoverageMap::atPos(double x, double y) const {
    const int i = std::clamp(static_cast<int>((x - x0) / cell), 0, nx - 1), j = std::clamp(static_cast<int>((y - y0) / cell), 0, ny - 1);
    return at(i, j);
}

double CoverageMap::fraction(CoverageState s) const {
    if (cells.empty()) return 0;
    size_t n = 0;
    for (const auto& c : cells) n += c.state == s;
    return static_cast<double>(n) / static_cast<double>(cells.size());
}

CoverageMap computeCoverage(const CoverageRequest& r) {
    using namespace mfm;
    CoverageMap m;
    m.cell = r.cellM;
    m.x0 = r.minX;
    m.y0 = r.minY;
    m.nx = std::max(1, static_cast<int>(std::ceil((r.maxX - r.minX) / r.cellM)));
    m.ny = std::max(1, static_cast<int>(std::ceil((r.maxY - r.minY) / r.cellM)));
    m.cells.resize(static_cast<size_t>(m.nx * m.ny));
    const GroundStation& gs = r.station;
    const Quat sq = Quat::fromEuler(0, -gs.pitchRad, gs.yawRad);
    const LinkEnd stationTx{gs.position, sq, gs.heightAgl, gs.controlTx};
    const double sens = r.control.modes[std::min(r.controlMode, r.control.modes.size() - 1)].sensitivityDbm;
    const double vNoise = thermalNoiseDbm(r.video.bandwidthHz, r.video.noiseFigureDb);
    auto extra = [&](const Vec3& a, double ha, const Vec3& b, double hb, double f) {
        return r.pathLoss ? r.pathLoss(a, b, f) - flatEarthPathLossDb((b - a).norm(), f, ha, hb) : 0.0;
    };
    for (int j = 0; j < m.ny; ++j)
        for (int i = 0; i < m.nx; ++i) {
            const double x = m.x0 + (i + 0.5) * m.cell, y = m.y0 + (j + 0.5) * m.cell;
            const double g = r.ground ? r.ground(x, y) : 0.0;
            const Vec3 p{x, y, g + r.altitudeAgl};
            const LinkEnd rx{p + r.drone.controlRxPosition, Quat{}, r.altitudeAgl, r.drone.controlRx};
            const LinkBudget c = computeLink(stationTx, gs.controlTxPowerDbm, rx, r.control.freqHz,
                                             extra(gs.position, gs.heightAgl, rx.position, r.altitudeAgl, r.control.freqHz));
            const LinkEnd vtx{p + r.drone.vtxPosition, Quat{}, r.altitudeAgl, r.drone.vtx};
            double best = -300;
            const double ve = extra(vtx.position, r.altitudeAgl, gs.position, gs.heightAgl, r.video.freqHz);
            for (const auto& mount : gs.videoRx) {
                const LinkEnd vr{gs.position, sq, gs.heightAgl, mount};
                best = std::max(best, computeLink(vtx, r.drone.vtxPowerDbm, vr, r.video.freqHz, ve).receivedDbm);
            }
            CoverageCell& cell = m.cells[static_cast<size_t>(j * m.nx + i)];
            cell.controlMarginDb = c.receivedDbm - sens;
            cell.videoSnrDb = best - vNoise;
            const VideoQuality q = videoQualityFromSnr(r.video, cell.videoSnrDb);
            if (cell.controlMarginDb < r.controlMarginDb) cell.state = CoverageState::ControlLost;
            else if (q.lost || q.frozen) cell.state = CoverageState::VideoLost;
            else if (q.noise > 0.5 || q.blocking > 0.3 || q.syncLoss > 0.2) cell.state = CoverageState::VideoDegraded;
            else cell.state = CoverageState::Good;
        }
    return m;
}

// ---------------------------------------------------------------- Goniometria
Fix triangulate(const std::vector<Bearing>& bs) {
    Fix f;
    if (bs.size() < 2) return f;
    std::vector<double> w(bs.size(), 1.0);
    std::vector<bool> use(bs.size(), true);
    double px = 0, py = 0;
    for (int iter = 0; iter < 5; ++iter) {
        double a = 0, b = 0, c = 0, rx = 0, ry = 0;
        int n = 0;
        for (size_t i = 0; i < bs.size(); ++i) {
            if (!use[i]) continue;
            const double nx = -std::sin(bs[i].azimuthRad), ny = std::cos(bs[i].azimuthRad);
            const double d = nx * bs[i].from.x + ny * bs[i].from.y;
            a += w[i] * nx * nx; b += w[i] * nx * ny; c += w[i] * ny * ny;
            rx += w[i] * nx * d; ry += w[i] * ny * d;
            ++n;
        }
        const double det = a * c - b * b, tr = a + c;
        if (n < 2 || det <= 1e-12 * tr * tr || det / (tr * tr / 4) < 3e-3) return Fix{};  // rilevamenti quasi paralleli
        px = (c * rx - b * ry) / det;
        py = (a * ry - b * rx) / det;
        // Pesi: errore perpendicolare = distanza × sigma; si scartano i rilevamenti che puntano dalla parte opposta.
        for (size_t i = 0; i < bs.size(); ++i) {
            const double dx = px - bs[i].from.x, dy = py - bs[i].from.y;
            const double along = dx * std::cos(bs[i].azimuthRad) + dy * std::sin(bs[i].azimuthRad);
            if (iter >= 1 && along < 0) use[i] = false;
            const double r = std::max(10.0, std::hypot(dx, dy));
            w[i] = 1.0 / ((bs[i].sigmaRad * r) * (bs[i].sigmaRad * r));
        }
        f.info[0] = a; f.info[1] = b; f.info[2] = c;
        f.used = n;
    }
    // Covarianza = inversa dell'informazione; assi dell'ellisse dagli autovalori.
    const double a = f.info[0], b = f.info[1], c = f.info[2], det = a * c - b * b;
    if (det <= 0 || f.used < 2) return Fix{};
    const double ca = c / det, cb = -b / det, cc = a / det;
    const double mid = 0.5 * (ca + cc), h = std::sqrt(0.25 * (ca - cc) * (ca - cc) + cb * cb);
    f.semiMajorM = std::sqrt(mid + h);
    f.semiMinorM = std::sqrt(std::max(0.0, mid - h));
    f.orientationRad = 0.5 * std::atan2(2 * cb, ca - cc);
    f.position = {px, py, 0};
    f.valid = true;
    return f;
}

double mahalanobis(const Fix& f, const Vec3& p) {
    const double dx = p.x - f.position.x, dy = p.y - f.position.y;
    return std::sqrt(std::max(0.0, f.info[0] * dx * dx + 2 * f.info[1] * dx * dy + f.info[2] * dy * dy));
}

std::optional<Bearing> measureBearing(const mfm::RadioEnvironment& env, const mfm::AnalyzerSpec& a, const Vec3& pos, double h,
                                      const mfm::Band& band, mfm::Rng& rng, double time, const std::vector<mfm::Emission>& extra) {
    const double step = 2.0;
    const mfm::BearingScan s = mfm::scanBearing(env, a, pos, h, band, step, extra);
    const double snr = s.bestDbm - mfm::thermalNoiseDbm(band.width(), a.noiseFigureDb);
    if (snr < 3) return std::nullopt;
    const double beam = a.antenna.spec.beamwidthDeg;
    const double sigmaDeg = std::hypot(std::clamp(0.5 * beam / std::sqrt(std::pow(10.0, snr / 10.0)), 0.3, 15.0), step / std::sqrt(12.0));
    Bearing b;
    b.from = pos;
    b.sigmaRad = sigmaDeg * kPi / 180.0;
    b.azimuthRad = s.bestAzimuthRad + rng.gaussian() * b.sigmaRad;
    b.time = time;
    return b;
}

// ---------------------------------------------------------------- Rischio
const RiskStatus& RiskEstimator::step(const Vec3& st, double yaw, const std::vector<mfm::Emission>& ours, double dt) {
    if (!anchored_ || std::hypot(st.x - anchor_.x, st.y - anchor_.y) > 50.0) {
        anchor_ = st;
        anchored_ = true;
        yaw_ = yaw;
        env_ = mfm::RadioEnvironment{};
        const double sp = a_.spreadDeg * kPi / 180.0;
        for (int k = -1; k <= 1; k += 2) {
            mfm::DfSensor s = mfm::ew_presets::pelkDF(k < 0 ? "ipotetico A" : "ipotetico B",
                                                      st + Vec3{std::cos(yaw + k * sp), std::sin(yaw + k * sp), 0} * a_.distanceM);
            s.sensitivityDbm = a_.sensitivityDbm;
            env_.dfSensors.push_back(s);
        }
        env_.difficulty.locateErrorM = a_.locateErrorM;
        st_ = RiskStatus{};
        lastErr_ = 1e9;
    }
    std::vector<mfm::Emission> mine;
    for (const auto& e : ours)
        if ((e.position - st).norm() < 20.0) {
            mine.push_back(e);
            st_.emittedJ += mfm::dbmToMw(e.powerDbm) * 1e-3 * dt;
        }
    env_.step(dt, mine);
    st_.timeOnPositionS += dt;
    st_.heard = false;
    double err = 1e9;
    for (const auto& e : mine)
        if (const mfm::EmitterTrack* t = env_.track(e.name)) {
            st_.heard = st_.heard || t->heard;
            err = std::min(err, t->errorM);
        }
    st_.estimatedErrorM = err;
    // Tempo alla localizzazione: l'errore cala come 1/√(1 + informazione), che cresce linearmente nel tempo.
    if (err <= a_.locateErrorM) st_.timeToLocateS = 0;
    else if (err < 1e8 && lastErr_ < 1e8 && err < lastErr_ && dt > 0) {
        // e(t) = K/√(I0 + ρt): da e e de/dt si ricava il tempo per arrivare alla soglia.
        const double inv2 = 1.0 / (err * err), dinv2 = (1.0 / (err * err) - 1.0 / (lastErr_ * lastErr_)) / dt;
        const double target = 1.0 / (a_.locateErrorM * a_.locateErrorM);
        st_.timeToLocateS = dinv2 > 0 ? (target - inv2) / dinv2 : 1e9;
    } else if (!st_.heard) {
        st_.timeToLocateS = 1e9;
    }
    lastErr_ = err;
    return st_;
}

// ---------------------------------------------------------------- Telemetria
bool TelemetryChannel::step(double dt, double rateHz, double lq, double ratio) {
    bool got = false;
    acc_ += dt * rateHz * ratio;
    while (acc_ >= 1.0) {
        acc_ -= 1.0;
        if (rng_.uniform() < std::clamp(lq / 100.0, 0.0, 1.0)) got = true;
    }
    age_ = got ? 0.0 : age_ + dt;
    const double k = std::min(1.0, dt / 2.0);
    rate_ += ((got ? 1.0 / dt : 0.0) - rate_) * k;
    return got;
}

void Track::add(const Vec3& p, double) {
    if (!pts_.empty()) {
        const double d = (p - pts_.back()).norm();
        if (d < 5.0) return;
        len_ += d;
    }
    pts_.push_back(p);
}

Vec3 Track::pointAt(double s) const {
    if (pts_.empty()) return {};
    double acc = 0;
    for (size_t i = 0; i + 1 < pts_.size(); ++i) {
        const double d = (pts_[i + 1] - pts_[i]).norm();
        if (acc + d >= s) return pts_[i] + (pts_[i + 1] - pts_[i]) * ((s - acc) / std::max(d, 1e-9));
        acc += d;
    }
    return pts_.back();
}

std::string ageText(double a, bool en) {
    char b[32];
    if (a >= 1e8) return en ? "never" : "mai";
    if (a < 1.0) return en ? "now" : "adesso";
    if (a < 60) std::snprintf(b, sizeof b, en ? "%.0f s ago" : "%.0f s fa", std::floor(a));
    else if (a < 3600) std::snprintf(b, sizeof b, en ? "%.0f min ago" : "%.0f min fa", std::floor(a / 60));
    else std::snprintf(b, sizeof b, en ? "%.0f h ago" : "%.0f h fa", std::floor(a / 3600));
    return b;
}

}  // namespace mel::gcs
