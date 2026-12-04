// Fronte dinamico: punti di controllo, squilibrio filtrato, avanzamento limitato, regolarizzazione, salvataggio.
#include "mel/world/front.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <sstream>
#include "mel/world/text.hpp"

namespace mel::world {

namespace {

constexpr double kDay = 86400;

std::string fmt(const char* f, double a = 0, double b = 0) {
    char buf[160];
    std::snprintf(buf, sizeof buf, f, a, b);
    return buf;
}

}  // namespace

Front::Front(Network& net) : net_(net) {}

bool Front::init() {
    const auto& o = net_.originalFront();
    if (o.size() < 2) return false;
    const size_t n = o.size();
    pts_.assign(n, Point{});
    secs_.assign(n - 1, Sector{});
    for (size_t i = 0; i < n; ++i) {
        // Tangente: media delle direzioni dei due tratti adiacenti (uno solo agli estremi). L'Unione sta a sinistra
        // del verso di percorrenza, quindi la normale verso Kestria è la tangente ruotata a destra.
        double tx = 0, ty = 0;
        for (size_t j = (i ? i - 1 : 0); j <= i && j + 1 < n; ++j) {
            const double dx = o[j + 1].first - o[j].first, dy = o[j + 1].second - o[j].second;
            const double l = std::max(std::hypot(dx, dy), 1e-9);
            tx += dx / l;
            ty += dy / l;
        }
        const double l = std::max(std::hypot(tx, ty), 1e-9);
        pts_[i].x0 = o[i].first;
        pts_[i].y0 = o[i].second;
        pts_[i].nx = ty / l;
        pts_[i].ny = -tx / l;
    }
    apply();
    updatePlaces(0, nullptr);
    return true;
}

double Front::length(int s) const {
    return std::hypot(line_[s + 1].first - line_[s].first, line_[s + 1].second - line_[s].second);
}

double Front::maxShift() const {
    double m = 0;
    for (auto& p : pts_) m = std::max(m, std::fabs(p.shift));
    return m;
}

void Front::apply() {
    line_.resize(pts_.size());
    for (size_t i = 0; i < pts_.size(); ++i)
        line_[i] = {pts_[i].x0 + pts_[i].shift * pts_[i].nx, pts_[i].y0 + pts_[i].shift * pts_[i].ny};
    net_.setFront(line_);
}

void Front::updatePlaces(double time, EventLog* log) {
    const auto& pl = net_.places();
    const bool first = placeSide_.size() != pl.size();
    if (first) placeSide_.assign(pl.size(), 'K');
    for (size_t i = 0; i < pl.size(); ++i) {
        const char s = net_.sideOf(pl[i].x, pl[i].y);
        if (!first && log && s != placeSide_[i])
            log->add(time, "fronte.localita", pl[i].name, s == 'U' ? 1 : -1,
                     pl[i].name + (s == 'U' ? " passa dal lato dell'Unione" : " passa dal lato di Kestria"));
        placeSide_[i] = s;
    }
}

// Lo spostamento di un punto non differisce da quello dei vicini di più di kMaxBend: una passata in avanti e una
// all'indietro bastano a garantirlo.
void Front::regularize() {
    for (size_t i = 1; i < pts_.size(); ++i)
        pts_[i].shift = std::clamp(pts_[i].shift, pts_[i - 1].shift - kMaxBend, pts_[i - 1].shift + kMaxBend);
    for (size_t i = pts_.size() - 1; i-- > 0;)
        pts_[i].shift = std::clamp(pts_[i].shift, pts_[i + 1].shift - kMaxBend, pts_[i + 1].shift + kMaxBend);
}

void Front::step(const std::vector<double>& pressureU, const std::vector<double>& pressureK, double dt,
                 const CommandContext& c, EventLog& log) {
    const int ns = sectors();
    if (ns == 0 || dt <= 0) return;
    std::vector<double> imb(ns, 0.0);
    for (int s = 0; s < ns; ++s) {
        const double u = s < static_cast<int>(pressureU.size()) ? std::max(pressureU[s], 0.0) : 0.0;
        const double k = s < static_cast<int>(pressureK.size()) ? std::max(pressureK[s], 0.0) : 0.0;
        secs_[s].pU = u;
        secs_[s].pK = k;
        imb[s] = u + k > 1e-12 ? (u - k) / (u + k) : 0.0;
    }
    const double alpha = 1 - std::exp(-dt / kFilterTime);
    const std::vector<Point> old = pts_;
    bool moved = false;
    for (int i = 0; i < points(); ++i) {
        Point& p = pts_[i];
        // Squilibrio dei settori adiacenti (uno solo agli estremi).
        const double target = i == 0 ? imb[0] : i == ns ? imb[ns - 1] : 0.5 * (imb[i - 1] + imb[i]);
        p.filtered += (target - p.filtered) * alpha;
        const double excess = std::fabs(p.filtered) - kThreshold;
        if (excess <= 0) continue;
        const double v = std::min(kGain * excess, kMaxSpeed) * (p.filtered > 0 ? 1 : -1);   // m al giorno
        double next = std::clamp(p.shift + v * dt / kDay, -kMaxShift, kMaxShift);
        // Un punto non si allontana dai vicini oltre il limite: aspetta che lo seguano.
        for (int j : {i - 1, i + 1}) {
            if (j < 0 || j > ns) continue;
            next = v > 0 ? std::min(next, std::max(old[j].shift + kMaxBend, p.shift))
                         : std::max(next, std::min(old[j].shift - kMaxBend, p.shift));
        }
        if (next != p.shift) { p.shift = next; moved = true; }
    }
    if (moved) regularize();
    for (int s = 0; s < ns; ++s)
        secs_[s].trend = 0.5 * (pts_[s].shift - old[s].shift + pts_[s + 1].shift - old[s + 1].shift) / dt * kDay;
    if (!moved) return;
    apply();
    updatePlaces(c.time, &log);
    for (int s = 0; s < ns; ++s) {
        Sector& sec = secs_[s];
        const double d = displacement(s), delta = d - sec.reportShift;
        if (c.time - sec.reportTime < kReportInterval || std::fabs(delta) < kReportMin) continue;
        sec.reportTime = c.time;
        sec.reportShift = d;
        log.add(c.time, "fronte.movimento", "settore " + std::to_string(s), d,
                fmt(delta > 0 ? "la linea avanza di %.0f m a favore dell'Unione (spostamento %.0f m)"
                              : "la linea arretra di %.0f m a favore di Kestria (spostamento %.0f m)",
                    std::fabs(delta), d));
    }
}

int Front::sectorAt(double x, double y) const {
    int best = 0;
    double bd = std::numeric_limits<double>::max();
    for (int s = 0; s < sectors(); ++s) {
        const double ax = line_[s].first, ay = line_[s].second;
        const double dx = line_[s + 1].first - ax, dy = line_[s + 1].second - ay;
        const double t = std::clamp(((x - ax) * dx + (y - ay) * dy) / std::max(dx * dx + dy * dy, 1e-9), 0.0, 1.0);
        const double d = std::hypot(x - (ax + t * dx), y - (ay + t * dy));
        if (d < bd) { bd = d; best = s; }
    }
    return best;
}

void Front::setShift(int point, double shift) {
    if (point < 0 || point >= points()) return;
    pts_[point].shift = std::clamp(shift, -kMaxShift, kMaxShift);
    apply();
    updatePlaces(0, nullptr);
}

std::string Front::serialize() const {
    std::ostringstream o;
    o << "fronte\t" << pts_.size() << '\n';
    for (size_t i = 0; i < pts_.size(); ++i)
        o << "punto\t" << i << '\t' << num(pts_[i].shift) << '\t' << num(pts_[i].filtered) << '\n';
    for (size_t i = 0; i < secs_.size(); ++i) {
        const Sector& s = secs_[i];
        o << "settore\t" << i << '\t' << num(s.pU) << '\t' << num(s.pK) << '\t' << num(s.trend) << '\t'
          << num(s.reportTime) << '\t' << num(s.reportShift) << '\n';
    }
    return o.str();
}

bool Front::deserialize(const std::string& text) {
    std::vector<Point> pts = pts_;
    std::vector<Sector> secs = secs_;
    std::istringstream in(text);
    std::string line;
    size_t np = 0, nsec = 0;
    bool header = false;
    try {
        while (std::getline(in, line)) {
            if (line.empty()) continue;
            const auto f = splitFields(line, '\t');
            if (f[0] == "fronte" && f.size() >= 2) {
                if (std::stoul(f[1]) != pts.size()) return false;
                header = true;
            } else if (f[0] == "punto" && f.size() >= 4) {
                const size_t i = std::stoul(f[1]);
                if (i >= pts.size()) return false;
                pts[i].shift = std::clamp(std::stod(f[2]), -kMaxShift, kMaxShift);
                pts[i].filtered = std::stod(f[3]);
                ++np;
            } else if (f[0] == "settore" && f.size() >= 7) {
                const size_t i = std::stoul(f[1]);
                if (i >= secs.size()) return false;
                secs[i].pU = std::stod(f[2]);
                secs[i].pK = std::stod(f[3]);
                secs[i].trend = std::stod(f[4]);
                secs[i].reportTime = std::stod(f[5]);
                secs[i].reportShift = std::stod(f[6]);
                ++nsec;
            } else {
                return false;
            }
        }
    } catch (const std::exception&) {
        return false;
    }
    if (!header || np != pts.size() || nsec != secs.size() || pts.empty()) return false;
    pts_ = std::move(pts);
    secs_ = std::move(secs);
    apply();
    updatePlaces(0, nullptr);
    return true;
}

}  // namespace mel::world
