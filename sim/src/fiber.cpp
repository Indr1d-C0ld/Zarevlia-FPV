#include "mfm/fiber.hpp"

namespace mfm {

const char* fiberBreakCauseName(FiberBreakCause c) {
    switch (c) {
    case FiberBreakCause::None: return "nessuna";
    case FiberBreakCause::Tension: return "tensione";
    case FiberBreakCause::SpoolEnd: return "fine_bobina";
    case FiberBreakCause::SpoolTangle: return "groviglio";
    case FiberBreakCause::Snag: return "impigliamento";
    case FiberBreakCause::PropCut: return "eliche";
    case FiberBreakCause::Vehicle: return "veicolo";
    case FiberBreakCause::Cut: return "taglio";
    }
    return "?";
}

namespace fiber_presets {
FiberSpec lumafil10() { FiberSpec s; s.name = "Lumafil 10"; s.lengthM = 10000; s.coreMassKg = 0.22; return s; }
FiberSpec lumafil15() { FiberSpec s; s.name = "Lumafil 15"; s.lengthM = 15000; s.coreMassKg = 0.26; return s; }
FiberSpec lumafil20() { FiberSpec s; s.name = "Lumafil 20"; s.lengthM = 20000; s.coreMassKg = 0.30; return s; }
}  // namespace fiber_presets

namespace {
double horiz(const Vec3& a, const Vec3& b) { return std::hypot(a.x - b.x, a.y - b.y); }

double pointBoxDistance(const Vec3& p, const SnagObstacle& o) {
    const double dx = std::max({o.min.x - p.x, 0.0, p.x - o.max.x});
    const double dy = std::max({o.min.y - p.y, 0.0, p.y - o.max.y});
    const double dz = std::max({o.min.z - p.z, 0.0, p.z - o.max.z});
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

double segmentPointDistance(const Vec3& a, const Vec3& b, const Vec3& p, Vec3* closest = nullptr) {
    const Vec3 ab = b - a;
    const double l2 = dot(ab, ab);
    const double t = l2 > 1e-12 ? std::clamp(dot(p - a, ab) / l2, 0.0, 1.0) : 0.0;
    const Vec3 c = a + ab * t;
    if (closest) *closest = c;
    return (p - c).norm();
}

double snagRate(SnagType t) {
    switch (t) {
    case SnagType::Tree: return 0.6;
    case SnagType::Hedge: return 0.4;
    case SnagType::Fence: return 0.3;
    case SnagType::Building: return 0.15;
    }
    return 0.3;
}
double snagBreakFactor(SnagType t) {
    switch (t) {
    case SnagType::Tree: return 1.0;
    case SnagType::Hedge: return 0.8;
    case SnagType::Fence: return 1.3;  // filo spinato
    case SnagType::Building: return 0.6;
    }
    return 1.0;
}
}  // namespace

FiberLink::FiberLink(const FiberSpec& s, const Vec3& station, uint64_t seed) : spec_(s), station_(station), rng_(seed) {
    laid_.push_back(station);
    nextStick_ = -s.stickSpacingM * std::log(std::max(rng_.uniform(), 1e-12));
    st_.remainingM = s.lengthM;
    st_.spoolMassKg = s.coreMassKg + s.lengthM * s.linearMassKgM;
}

double FiberLink::restHeight(double x, double y) const {
    double h = ground_(x, y);
    if (obstacles_)
        for (const auto& o : *obstacles_)
            if (x >= o.min.x && x <= o.max.x && y >= o.min.y && y <= o.max.y) h = std::max(h, o.max.z);
    return h;
}

void FiberLink::lay(const Vec3& p) {
    const Vec3 q{p.x, p.y, restHeight(p.x, p.y)};
    if (obstacles_)  // il cavo si posa sopra un ostacolo: resta appoggiato in alto
        for (size_t i = 0; i < obstacles_->size(); ++i) {
            const SnagObstacle& o = (*obstacles_)[i];
            if (p.x >= o.min.x && p.x <= o.max.x && p.y >= o.min.y && p.y <= o.max.y && o.max.z > ground_(p.x, p.y) &&
                draped_.insert(i).second) {
                st_.snags += 1;
                // Scendendo fra i rami o sul filo spinato il cavo può restare preso e spezzarsi.
                if (rng_.uniform() < 0.08 * snagBreakFactor(o.type)) drapeBreak_ = q;
            }
        }
    laidLength_ += (q - laid_.back()).norm();
    laid_.push_back(q);
}

void FiberLink::breakFiber(FiberBreakCause c, const Vec3& where) {
    if (!st_.intact) return;
    st_.intact = false;
    st_.cause = c;
    st_.breakTime = time_;
    st_.breakPoint = where;
    // Lunghezza di fibra fino alla rottura: lungo il cavo posato fino al punto più vicino, oppure tutta quella srotolata.
    st_.breakDistanceM = laidLength_ + st_.suspendedLengthM;
    double acc = 0, best = 1e18;
    for (size_t i = 0; i + 1 < laid_.size(); ++i) {
        Vec3 cp;
        const double d = segmentPointDistance(laid_[i], laid_[i + 1], where, &cp);
        if (d < best && d < 5.0) { best = d; st_.breakDistanceM = acc + (cp - laid_[i]).norm(); }
        acc += (laid_[i + 1] - laid_[i]).norm();
    }
    st_.forceOnDrone = {};
    st_.tensionN = 0;
}

void FiberLink::step(const Vec3& exit, const Vec3& vel, double dt, const Vec3& wind, double rho) {
    time_ += dt;
    if (!st_.intact) return;
    const double w = spec_.linearMassKgM * kGravity;  // N/m

    // Tensione di svolgimento dal passo precedente: attrito, velocità e accelerazione della bobina.
    const double th = spec_.payoutFrictionN + spec_.payoutDragNs2m2 * st_.payoutSpeed * st_.payoutSpeed +
                      spec_.payoutInertiaKg * std::max(0.0, st_.payoutAccel);

    // Punti di passaggio; si posano quando escono dalla portata della catenaria.
    const Vec3& lastCrumb = pending_.empty() ? laid_.back() : pending_.back();
    if ((exit - lastCrumb).norm() >= spec_.crumbSpacingM) pending_.push_back(exit);
    const double h = std::max(0.0, exit.z - restHeight(exit.x, exit.y));
    const double a = th / w;
    const double reach = a * std::acosh(1.0 + h / a);  // distanza orizzontale a cui il cavo tocca terra
    // Il cavo sospeso pende lungo il percorso appena svolto: le distanze si misurano lungo i punti di passaggio.
    // Si posano i punti più vecchi che distano dal drone, lungo il percorso, più della portata della catenaria.
    auto pathFromDrone = [&](std::vector<double>& rem) {
        rem.assign(pending_.size(), 0.0);
        double acc = 0;
        Vec3 next = exit;
        for (size_t k2 = pending_.size(); k2-- > 0;) {
            acc += horiz(next, pending_[k2]);
            rem[k2] = acc;
            next = pending_[k2];
        }
    };
    std::vector<double> rem;
    pathFromDrone(rem);
    size_t lastOut = 0;
    for (size_t i2 = 0; i2 < pending_.size(); ++i2) if (rem[i2] > reach) lastOut = i2 + 1;
    for (size_t i2 = 0; i2 < lastOut; ++i2) lay(pending_[i2]);
    pending_.erase(pending_.begin(), pending_.begin() + static_cast<long>(lastOut));
    if (drapeBreak_) return breakFiber(FiberBreakCause::Snag, *drapeBreak_);

    // Tratto sospeso: punto di posa → punti in sospeso → drone.
    const Vec3 td = laid_.back();
    std::vector<Vec3> span;
    span.reserve(pending_.size() + 2);
    span.push_back(td);
    span.insert(span.end(), pending_.begin(), pending_.end());
    span.push_back(exit);
    std::vector<double> cum(span.size(), 0.0);
    for (size_t i2 = 1; i2 < span.size(); ++i2) cum[i2] = cum[i2 - 1] + horiz(span[i2], span[i2 - 1]);
    const double x = cum.back(), dz = exit.z - td.z;
    const double s = std::hypot(x, dz);
    // Direzione del cavo al drone: verso il punto del percorso una decina di metri indietro.
    const double backDist = std::min(10.0, x), target = x - backDist;
    Vec3 bp = td;
    for (size_t i2 = span.size() - 1; i2 > 0; --i2)
        if (cum[i2 - 1] <= target) {
            const double seg = cum[i2] - cum[i2 - 1];
            bp = span[i2 - 1] + (span[i2] - span[i2 - 1]) * (seg > 1e-9 ? (target - cum[i2 - 1]) / seg : 0.0);
            break;
        }
    const double hb = horiz(exit, bp);
    const Vec3 u = hb > 1e-6 ? Vec3{(bp.x - exit.x) / hb, (bp.y - exit.y) / hb, 0} : Vec3{};
    const double tv = dz >= 0 ? w * s : 0.5 * w * s;
    Vec3 f = u * th + Vec3{0, 0, -tv};
    // Vento sul tratto sospeso: metà della forza arriva al drone.
    if (s > 0.1) {
        const Vec3 axis = Vec3{-u.x * x, -u.y * x, dz} / s;
        const Vec3 vPerp = wind - axis * dot(wind, axis);
        const double vp = vPerp.norm();
        if (vp > 1e-6) f += vPerp / vp * (0.25 * rho * 1.2 * spec_.diameterM * s * vp * vp);
    }
    st_.forceOnDrone = f;
    st_.tensionN = f.norm();
    st_.maxTensionN = std::max(st_.maxTensionN, st_.tensionN);
    st_.suspendedLengthM = s;
    st_.touchdownDistanceM = x;

    // Svolgimento.
    const double paid = laidLength_ + s;
    if (!started_) { lastPaid_ = paid; started_ = true; }  // tratto iniziale svolto prima del decollo
    const double speed = std::max(0.0, (paid - lastPaid_) / dt);
    const double k = std::min(1.0, dt / 0.25);  // la posa a punti discreti rende la derivata rumorosa
    const double newSpeed = st_.payoutSpeed + (speed - st_.payoutSpeed) * k;
    st_.payoutAccel += ((newSpeed - lastSpeed_) / dt - st_.payoutAccel) * k;
    lastSpeed_ = newSpeed;
    st_.payoutSpeed = newSpeed;
    lastPaid_ = paid;
    st_.paidOutM = std::max(st_.paidOutM, paid);
    st_.remainingM = std::max(0.0, spec_.lengthM - st_.paidOutM);
    st_.spoolMassKg = spec_.coreMassKg + st_.remainingM * spec_.linearMassKgM;

    if (st_.paidOutM >= spec_.lengthM) return breakFiber(FiberBreakCause::SpoolEnd, exit);
    if (st_.payoutSpeed > spec_.maxPayoutSpeed) return breakFiber(FiberBreakCause::SpoolTangle, exit);
    if (st_.tensionN > spec_.breakTensionN) return breakFiber(FiberBreakCause::Tension, exit);
    // Spire che aderiscono: picco di tensione breve, tanto più forte quanto più veloce è lo svolgimento.
    while (st_.paidOutM >= nextStick_) {
        const double r = st_.payoutSpeed / 20.0;
        const double spike = spec_.stickMeanN * r * r * -std::log(std::max(rng_.uniform(), 1e-12));
        st_.maxTensionN = std::max(st_.maxTensionN, st_.tensionN + spike);
        nextStick_ += -spec_.stickSpacingM * std::log(std::max(rng_.uniform(), 1e-12));
        if (st_.tensionN + spike > spec_.breakTensionN) return breakFiber(FiberBreakCause::Tension, exit);
    }

    const double v = vel.norm();
    // Eliche: il drone vola verso il proprio cavo, o scende sul tratto che gli pende sotto.
    if (s > 0.5 && v > 1.0) {
        // Verso il cavo: indietro lungo il percorso e in basso, dove il cavo pende.
        // Si guarda il cavo vicino (gli ultimi metri) e quello lontano, fino al punto di posa: tornando indietro il drone
        // vola sopra il tratto che pende davanti a lui.
        auto toward = [&](const Vec3& dirH, double dist) {
            Vec3 b{dirH.x * dist, dirH.y * dist, -dz * std::min(1.0, 2.0 * dist / std::max(x, 1.0))};
            return dot(vel / v, b / std::max(b.norm(), 1e-9));
        };
        const double htd = horiz(exit, td);
        const Vec3 utd = htd > 1e-6 ? Vec3{(td.x - exit.x) / htd, (td.y - exit.y) / htd, 0} : Vec3{};
        const double c = std::max(toward(u, std::min(x, 10.0)), toward(utd, htd));
        double rate = 0;
        if (c > 0.3) rate = 1.5 * (c - 0.3) / 0.7 * std::min(v / 6.0, 2.0);
        if (x < 3.0 && vel.z < -1.5) rate = std::max(rate, 2.0);
        if (rate > 0 && rng_.uniform() < rate * dt) return breakFiber(FiberBreakCause::PropCut, exit);
    }
    // Ostacoli vicini al tratto sospeso: il cavo che oscilla di lato si impiglia.
    if (obstacles_ && s > 0.5) {
        const Vec3 axisH = x > 1e-6 ? Vec3{-u.x, -u.y, 0} : Vec3{};
        const double vLat = std::hypot(vel.x - axisH.x * dot(vel, axisH), vel.y - axisH.y * dot(vel, axisH));
        // Campioni lungo il tratto sospeso: al più una ventina, sempre compresi i due estremi.
        std::vector<size_t> samples;
        const size_t stride = std::max<size_t>(1, span.size() / 24);
        for (size_t k2 = 0; k2 < span.size(); k2 += stride) samples.push_back(k2);
        if (samples.back() != span.size() - 1) samples.push_back(span.size() - 1);
        for (size_t i = 0; i < obstacles_->size(); ++i) {
            if (draped_.count(i)) continue;
            const SnagObstacle& o = (*obstacles_)[i];
            double dmin = 1e9;
            Vec3 at;
            for (size_t k2 : samples) {
                // Forma approssimata: discesa parabolica lungo il percorso, dal drone al punto di posa.
                const double t = x > 1e-9 ? cum[k2] / x : 1.0;
                Vec3 p = span[k2];
                p.z = td.z + dz * t * t;
                const double d = pointBoxDistance(p, o);
                if (d < dmin) { dmin = d; at = p; }
            }
            if (dmin >= spec_.snagMarginM) continue;
            const double prox = 1.0 - dmin / spec_.snagMarginM;
            const double rate = snagRate(o.type) * prox * (0.2 + (vLat / 8.0) * (vLat / 8.0));
            if (rng_.uniform() >= rate * dt) continue;
            const double pBreak = std::clamp((0.15 + 0.05 * vLat) * snagBreakFactor(o.type), 0.0, 0.9);
            if (rng_.uniform() < pBreak) return breakFiber(FiberBreakCause::Snag, at);
            // Il cavo resta appoggiato sull'ostacolo: nuovo punto di posa in cima.
            const Vec3 top{std::clamp(at.x, o.min.x, o.max.x), std::clamp(at.y, o.min.y, o.max.y), o.max.z};
            pending_.clear();
            laidLength_ += (top - laid_.back()).norm();
            laid_.push_back(top);
            draped_.insert(i);
            st_.snags += 1;
            break;
        }
    }
}

ControlStatus FiberLink::control() const {
    ControlStatus c;
    c.valid = st_.intact;
    c.lqPercent = st_.intact ? 100 : 0;
    c.latencyMs = spec_.controlLatencyMs;
    c.rssiDbm = st_.intact ? -20 : -200;
    c.snrDb = st_.intact ? 40 : -99;
    return c;
}

VideoQuality FiberLink::video() const {
    VideoRadioSpec v;
    v.name = spec_.name;
    v.system = VideoSystem::Fiber;
    v.latencyMs = spec_.videoLatencyMs;
    VideoQuality q = videoQualityFromSnr(v, 60);
    if (!st_.intact) { q.noise = q.colorLoss = q.syncLoss = q.blocking = 1; q.frozen = q.lost = true; q.snrDb = -99; }
    return q;
}

bool FiberLink::cutNear(const Vec3& p, double r, FiberBreakCause cause) {
    if (!st_.intact) return false;
    for (size_t i = 0; i + 1 < laid_.size(); ++i) {
        Vec3 c;
        if (segmentPointDistance(laid_[i], laid_[i + 1], p, &c) <= r) { breakFiber(cause, c); return true; }
    }
    return false;
}

bool FiberLink::vehicleCrossing(const Vec3& a, const Vec3& b, double prob) {
    if (!st_.intact) return false;
    for (size_t i = 0; i + 1 < laid_.size(); ++i) {
        const Vec3 &p = laid_[i], &q = laid_[i + 1];
        // Solo i tratti a terra: quelli appoggiati sugli ostacoli restano sopra il veicolo.
        if (p.z - ground_(p.x, p.y) > 0.3 || q.z - ground_(q.x, q.y) > 0.3) continue;
        const double d1x = b.x - a.x, d1y = b.y - a.y, d2x = q.x - p.x, d2y = q.y - p.y;
        const double den = d1x * d2y - d1y * d2x;
        if (std::fabs(den) < 1e-9) continue;
        const double t = ((p.x - a.x) * d2y - (p.y - a.y) * d2x) / den, uu = ((p.x - a.x) * d1y - (p.y - a.y) * d1x) / den;
        if (t < 0 || t > 1 || uu < 0 || uu > 1) continue;
        if (rng_.uniform() < prob) { breakFiber(FiberBreakCause::Vehicle, a + (b - a) * t); return true; }
    }
    return false;
}

double FiberLink::glintMeters(const Vec3& sunDir, const Vec3& viewer, double maxRange) const {
    const double sn = sunDir.norm();
    if (sn < 1e-9 || sunDir.z <= 0) return 0.0;  // sole sotto l'orizzonte
    const Vec3 sd = sunDir / sn;
    double sum = 0;
    for (size_t i = 0; i + 1 < laid_.size(); ++i) {
        const Vec3 d = laid_[i + 1] - laid_[i];
        const double len = d.norm();
        if (len < 1e-6) continue;
        const Vec3 mid = (laid_[i] + laid_[i + 1]) * 0.5;
        const Vec3 toV = viewer - mid;
        const double range = toV.norm();
        if (range > maxRange || range < 1e-6) continue;
        const Vec3 ax = d / len, vd = toV / range;
        // Riflesso speculare di un cilindro: la luce riflessa forma un cono attorno all'asse (a·s = −a·v).
        const double m = (dot(ax, sd) + dot(ax, vd)) / 0.03;
        sum += len * std::exp(-m * m) * sd.z / (1.0 + (range / 500.0) * (range / 500.0));
    }
    return sum;
}

std::optional<Vec3> FiberLink::traceToStation(const Vec3& p, double r) const {
    for (size_t i = 0; i + 1 < laid_.size(); ++i)
        if (segmentPointDistance(laid_[i], laid_[i + 1], p) <= r) return station_;
    return std::nullopt;
}

}  // namespace mfm
