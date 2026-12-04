// Guerra elettronica e squadre droni: schieramento lungo la linea, orari di accensione, cambi di postazione sulla rete,
// ritiro quando la linea si muove, salvataggio. Solo pedine: nessun effetto simulato.
#include "mel/world/electronic.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>
#include "mel/world/text.hpp"

namespace mel::world {

namespace {

constexpr double kMin = 60, kHour = 3600, kDay = 86400;
constexpr double kMoveMin = 1000, kMoveMax = 4000;   // m in linea d'aria fra una postazione e la successiva
constexpr double kMaxRoute = 10000;                  // m: oltre, il trasferimento non vale la strada

const char* sideName(char s) { return s == 'U' ? "Unione" : "Kestria"; }

std::string joinInts(const std::vector<int>& v) {
    std::string s;
    for (size_t i = 0; i < v.size(); ++i) {
        if (i) s += ',';
        s += std::to_string(v[i]);
    }
    return s.empty() ? "-" : s;
}
std::vector<int> parseInts(const std::string& s) {
    std::vector<int> v;
    if (s.empty() || s == "-") return v;
    for (auto& f : splitFields(s, ',')) v.push_back(std::stoi(f));
    return v;
}

// Ora locale a un istante vicino a quello del contesto.
double hourAt(double t, const ElectronicContext& c) {
    const double h = std::fmod(c.hour + (t - c.time) / kHour, 24.0);
    return h < 0 ? h + 24 : h;
}

}  // namespace

const char* actorKindName(ActorKind k) {
    switch (k) {
    case ActorKind::Disturbatore: return "disturbatore";
    case ActorKind::Goniometro: return "goniometro";
    default: return "squadra droni";
    }
}

const char* bandName(Band b) {
    switch (b) {
    case Band::Mhz900: return "900 MHz";
    case Band::Ghz24: return "2,4 GHz";
    case Band::Ghz58: return "5,8 GHz";
    default: return "GNSS";
    }
}

Electronic::Electronic(const Network& net, uint64_t seed) : net_(net), seed_(seed), rng_(seed) {}

void Electronic::frontRange(const ElectronicActor& a, double& lo, double& hi) {
    if (a.kind == ActorKind::SquadraDroni) { lo = 2000; hi = 5000; }
    else if (a.kind == ActorKind::Goniometro) { lo = 2000; hi = 4000; }
    else if (a.level >= 3 || a.band == Band::Gnss) { lo = 4000; hi = 6000; }   // retrovie
    else if (a.level == 2) { lo = 1500; hi = 4000; }
    else { lo = 1000; hi = 2500; }                                              // trincea
}

bool Electronic::valid(const ElectronicActor& a) const { return net_.signedFrontDistance(a.x, a.y, a.side) > kMinFront; }

int Electronic::nearestPlace(const ElectronicActor& a) const {
    int best = -1;
    double bd = std::numeric_limits<double>::max();
    for (int i = 0; i < static_cast<int>(net_.places().size()); ++i) {
        const double d = std::hypot(net_.places()[i].x - a.x, net_.places()[i].y - a.y);
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}

const ElectronicActor* Electronic::find(int id) const {
    for (auto& a : actors_)
        if (a.id == id) return &a;
    return nullptr;
}

int Electronic::count(ActorKind kind, char side) const {
    int n = 0;
    for (auto& a : actors_) n += a.kind == kind && a.side == side;
    return n;
}

std::vector<int> Electronic::activeNear(double x, double y, double radius, char side) const {
    std::vector<int> ids;
    for (auto& a : actors_)
        if (a.active && (side == 0 || a.side == side) && std::hypot(a.x - x, a.y - y) <= radius) ids.push_back(a.id);
    return ids;
}

std::string Electronic::placeName(int node) const {
    const int p = node >= 0 && node < static_cast<int>(placeOf_.size()) ? placeOf_[node] : -1;
    return p >= 0 ? net_.places()[p].name : "aperta campagna";
}

std::string Electronic::describe(const ElectronicActor& a) const {
    std::string s = actorKindName(a.kind);
    s[0] = static_cast<char>(s[0] - 'a' + 'A');
    s += " " + std::to_string(a.id) + " (" + sideName(a.side);
    if (a.kind != ActorKind::SquadraDroni) s += std::string(", ") + bandName(a.band);
    return s + ", livello " + std::to_string(a.level) + ")";
}

// Tabelle per nodo. La parte che dipende dalla linea viene rifatta quando la linea cambia.
void Electronic::refresh() {
    const auto& nodes = net_.nodes();
    if (placeOf_.size() != nodes.size()) {
        std::vector<char> road(nodes.size(), 0);
        for (auto& e : net_.edges())
            if (e.type != RoadType::Ferrovia) road[e.a] = road[e.b] = 1;
        roadNodes_.clear();
        placeOf_.assign(nodes.size(), -1);
        placeDist_.assign(nodes.size(), 1e9);
        for (int i = 0; i < static_cast<int>(nodes.size()); ++i) {
            if (road[i] && !nodes[i].rail) roadNodes_.push_back(i);
            for (int p = 0; p < static_cast<int>(net_.places().size()); ++p) {
                const double d = std::hypot(net_.places()[p].x - nodes[i].x, net_.places()[p].y - nodes[i].y);
                if (d < placeDist_[i]) { placeDist_[i] = d; placeOf_[i] = p; }
            }
        }
        frontSeen_.clear();
    }
    const auto& f = net_.front();
    if (f == frontSeen_ && dU_.size() == nodes.size()) return;
    frontSeen_ = f;
    dU_.assign(nodes.size(), 0);
    arc_.assign(nodes.size(), 0);
    std::vector<double> cum(f.size(), 0);
    for (size_t i = 1; i < f.size(); ++i)
        cum[i] = cum[i - 1] + std::hypot(f[i].first - f[i - 1].first, f[i].second - f[i - 1].second);
    frontLength_ = cum.empty() ? 0 : cum.back();
    for (size_t n = 0; n < nodes.size(); ++n) {
        dU_[n] = net_.signedFrontDistance(nodes[n].x, nodes[n].y, 'U');
        double bd = std::numeric_limits<double>::max();
        for (size_t i = 0; i + 1 < f.size(); ++i) {   // ascissa del punto della linea più vicino
            const double ax = f[i].first, ay = f[i].second, dx = f[i + 1].first - ax, dy = f[i + 1].second - ay;
            const double t = std::clamp(((nodes[n].x - ax) * dx + (nodes[n].y - ay) * dy) / std::max(dx * dx + dy * dy, 1e-9), 0.0, 1.0);
            const double d = std::hypot(nodes[n].x - (ax + t * dx), nodes[n].y - (ay + t * dy));
            if (d < bd) { bd = d; arc_[n] = cum[i] + t * (cum[i + 1] - cum[i]); }
        }
    }
}

// Distanza minima dagli altri attori dello stesso tipo e lato (per chi è in viaggio conta l'arrivo).
bool Electronic::spaced(const ElectronicActor& a, int node, double minDist) const {
    if (minDist <= 0) return true;
    const Node& n = net_.nodes()[node];
    for (auto& o : actors_) {
        if (o.id == a.id || o.kind != a.kind || o.side != a.side) continue;
        const Node& p = net_.nodes()[o.moving && o.dest >= 0 ? o.dest : o.node];
        if (std::hypot(p.x - n.x, p.y - n.y) < minDist) return false;
    }
    return true;
}

bool Electronic::fits(const ElectronicActor& a, int node, double lo, double hi, double minDist) const {
    const double d = nodeDistance(node, a.side);
    return d >= lo && d <= hi && spaced(a, node, minDist);
}

// Schiera un gruppo (stesso tipo e lato) a intervalli regolari lungo la linea, ognuno nella propria fascia.
void Electronic::deploy(const std::vector<Spec>& group, double time) {
    if (group.empty()) return;
    const double n = static_cast<double>(group.size());
    double arc0 = std::numeric_limits<double>::max(), arc1 = 0;   // tratto di linea che ha strade da quel lato
    for (int node : roadNodes_) {
        const double d = nodeDistance(node, group[0].side);
        if (d < 1000 || d > 6000) continue;
        arc0 = std::min(arc0, arc_[node]);
        arc1 = std::max(arc1, arc_[node]);
    }
    if (arc0 > arc1) { arc0 = 0; arc1 = frontLength_; }
    for (size_t i = 0; i < group.size(); ++i) {
        ElectronicActor a;
        a.id = nextId_++;
        a.kind = group[i].kind;
        a.side = group[i].side;
        a.band = group[i].band;
        a.level = group[i].level;
        double lo, hi;
        frontRange(a, lo, hi);
        const double target = (static_cast<double>(i) + 0.5 + rng_.uniform(-0.25, 0.25)) / n * (arc1 - arc0) + arc0;
        const double relax[4][3] = {{lo, hi, kMinSpacing}, {lo, hi, 1000}, {1000, 6000, 1000}, {1000, 6000, 0}};
        for (auto& r : relax) {
            double best = std::numeric_limits<double>::max();
            for (int node : roadNodes_) {
                if (!fits(a, node, r[0], r[1], r[2])) continue;
                double score = std::fabs(arc_[node] - target) + rng_.uniform(0, 300);
                if (a.kind == ActorKind::SquadraDroni) score += 0.5 * std::min(placeDist_[node], 4000.0);   // vicino agli abitati
                if (score < best) { best = score; a.node = node; }
            }
            if (a.node >= 0) break;
        }
        if (a.node < 0) continue;   // nessun nodo stradale da quel lato: l'attore non viene schierato
        a.x = net_.nodes()[a.node].x;
        a.y = net_.nodes()[a.node].y;
        a.nextMove = time + rng_.uniform(0.4, 3.0) * kDay;
        a.active = a.kind == ActorKind::Goniometro;
        a.nextSwitch = time + (a.kind == ActorKind::Goniometro ? rng_.uniform(1, 14) * kHour
                               : a.kind == ActorKind::Disturbatore && a.level >= 2 ? rng_.uniform(0, 6) * kHour
                               : rng_.uniform(0, 90) * kMin);
        actors_.push_back(a);
    }
}

void Electronic::init(double time) {
    rng_.reseed(seed_);
    actors_.clear();
    nextId_ = 1;
    refresh();
    using K = ActorKind;
    using B = Band;
    // Unione: molta guerra elettronica, poche squadre droni consistenti.
    deploy({{K::Disturbatore, 'U', B::Ghz24, 1}, {K::Disturbatore, 'U', B::Mhz900, 2}, {K::Disturbatore, 'U', B::Ghz58, 1},
            {K::Disturbatore, 'U', B::Gnss, 3},  {K::Disturbatore, 'U', B::Mhz900, 1}, {K::Disturbatore, 'U', B::Ghz24, 2},
            {K::Disturbatore, 'U', B::Ghz58, 1}, {K::Disturbatore, 'U', B::Gnss, 3},   {K::Disturbatore, 'U', B::Ghz24, 1},
            {K::Disturbatore, 'U', B::Ghz58, 2}}, time);
    deploy({{K::Goniometro, 'U', B::Ghz24, 2}, {K::Goniometro, 'U', B::Mhz900, 2}, {K::Goniometro, 'U', B::Ghz58, 3},
            {K::Goniometro, 'U', B::Ghz24, 1}, {K::Goniometro, 'U', B::Ghz58, 2}}, time);
    deploy({{K::SquadraDroni, 'U', B::Ghz24, 2}, {K::SquadraDroni, 'U', B::Ghz24, 3}, {K::SquadraDroni, 'U', B::Ghz24, 2},
            {K::SquadraDroni, 'U', B::Ghz24, 3}}, time);
    // Kestria: meno apparati, molte squadre droni piccole e sparse.
    deploy({{K::Disturbatore, 'K', B::Ghz24, 1}, {K::Disturbatore, 'K', B::Ghz58, 2}, {K::Disturbatore, 'K', B::Gnss, 3},
            {K::Disturbatore, 'K', B::Mhz900, 1}, {K::Disturbatore, 'K', B::Ghz58, 1}}, time);
    deploy({{K::Goniometro, 'K', B::Ghz24, 2}, {K::Goniometro, 'K', B::Ghz58, 1}, {K::Goniometro, 'K', B::Mhz900, 2}}, time);
    std::vector<Spec> squads;
    for (int i = 0; i < 12; ++i) squads.push_back({K::SquadraDroni, 'K', B::Ghz24, i % 4 == 1 ? 2 : 1});
    deploy(squads, time);
}

double Electronic::activity(const ElectronicActor& a, const ElectronicContext& c) const {
    return std::clamp(a.side == 'U' ? c.activityU : c.activityK, 0.5, 3.0);
}

// Prossimo cambio di posto: fra 1 e 3 giorni, di preferenza a notte fatta.
double Electronic::scheduleMove(double t, const ElectronicContext& c) {
    double t1 = t + rng_.uniform(1.0, 2.1) * kDay;
    const double h = hourAt(t1, c);
    if (h >= 5 && h < 21 && rng_.uniform() < 0.8) t1 += (21 - h + rng_.uniform(0, 4)) * kHour;
    return t1;
}

// Cambio acceso/spento all'istante a.nextSwitch, e durata della fase che comincia.
void Electronic::toggle(ElectronicActor& a, const ElectronicContext& c, EventLog& log) {
    const double t = a.nextSwitch, act = activity(a, c), longer = 0.6 + 0.4 * act;
    if (a.active) {   // si spegne: pausa più corta con attività alta
        a.active = false;
        if (a.kind == ActorKind::Goniometro) a.nextSwitch = t + rng_.uniform(15, 45) * kMin;   // manutenzione
        else if (a.kind == ActorKind::SquadraDroni) a.nextSwitch = t + rng_.uniform(30, 90) * kMin / act;
        else if (a.level >= 3 || a.band == Band::Gnss) a.nextSwitch = t + rng_.uniform(5, 10) * kHour / act;
        else if (a.level == 2) a.nextSwitch = t + rng_.uniform(4, 8) * kHour / act;
        else a.nextSwitch = t + rng_.uniform(30, 120) * kMin / act;
        return;
    }
    if (a.kind == ActorKind::SquadraDroni && c.night && rng_.uniform() < 0.85) {   // di notte quasi sempre si aspetta
        a.nextSwitch = t + rng_.uniform(45, 120) * kMin;
        return;
    }
    a.active = true;
    if (a.kind == ActorKind::Goniometro) a.nextSwitch = t + rng_.uniform(6, 14) * kHour;
    else if (a.kind == ActorKind::SquadraDroni) a.nextSwitch = t + rng_.uniform(40, 120) * kMin * longer;
    else if (a.level >= 3 || a.band == Band::Gnss) a.nextSwitch = t + rng_.uniform(2, 5) * kHour * longer;
    else if (a.level == 2) a.nextSwitch = t + rng_.uniform(60, 150) * kMin * longer;
    else a.nextSwitch = t + rng_.uniform(20, 60) * kMin * longer;
    if (a.kind == ActorKind::Disturbatore && a.level >= 2)
        log.add(t, "ge.acceso", std::string(actorKindName(a.kind)) + " " + std::to_string(a.id), a.id,
                describe(a) + " acceso presso " + placeName(a.node));
}

void Electronic::setPath(ElectronicActor& a, const std::vector<int>& nodes, bool retreat) {
    a.path = nodes;
    a.dest = nodes.back();
    a.pathLength = 0;
    for (size_t i = 0; i + 1 < nodes.size(); ++i) {
        const Node& p = net_.nodes()[nodes[i]];
        const Node& q = net_.nodes()[nodes[i + 1]];
        a.pathLength += std::hypot(q.x - p.x, q.y - p.y);
    }
    a.progress = 0;
    a.moving = true;
    a.active = false;
    a.retreating = retreat;
}

// Cambio di postazione ordinario: un nodo valido a 1–4 km, raggiungibile restando dal proprio lato.
bool Electronic::startMove(ElectronicActor& a, const ElectronicContext& c) {
    double lo, hi;
    frontRange(a, lo, hi);
    const Node& from = net_.nodes()[a.node];
    RouteOptions o;
    o.night = c.night;
    o.side = a.side;
    o.frontMargin = kMinFront;
    // Secondo giro: distanze più larghe. Terzo (rete rada, dopo un'avanzata): anche fascia e distanza minima più larghe.
    for (int pass = 0; pass < 3; ++pass) {
        const double dMin = pass ? 500 : kMoveMin, dMax = pass ? 8000 : kMoveMax;
        const double bandHi = pass == 2 ? hi + 1000 : hi, spacing = pass == 2 ? kMinSpacing / 2 : kMinSpacing;
        std::vector<int> cand;
        for (int node : roadNodes_) {
            if (node == a.node) continue;
            const double d = std::hypot(net_.nodes()[node].x - from.x, net_.nodes()[node].y - from.y);
            if (d >= dMin && d <= dMax && fits(a, node, lo, bandHi, spacing)) cand.push_back(node);
        }
        for (int tries = 0; tries < 6 && !cand.empty(); ++tries) {
            int k = rng_.index(static_cast<int>(cand.size()));
            if (a.kind == ActorKind::SquadraDroni) {   // le squadre preferiscono i nodi vicini agli abitati
                const int k2 = rng_.index(static_cast<int>(cand.size()));
                if (placeDist_[cand[k2]] < placeDist_[cand[k]]) k = k2;
            }
            const Route r = net_.route(a.node, cand[k], o);
            if (r.ok && r.nodes.size() >= 2 && r.length <= kMaxRoute) {
                setPath(a, r.nodes, false);
                return true;
            }
            cand[k] = cand.back();
            cand.pop_back();
        }
    }
    return false;
}

// La linea si è avvicinata o ha superato la postazione: via subito verso la postazione valida più vicina.
void Electronic::startRetreat(ElectronicActor& a, const ElectronicContext& c, EventLog& log) {
    double lo, hi;
    frontRange(a, lo, hi);
    const Node& from = net_.nodes()[a.node];
    const double relax[3][3] = {{lo, hi, kMinSpacing}, {lo, hi, 0}, {kMinFront + 200, 7000, 0}};
    std::vector<std::pair<double, int>> cand;
    for (auto& r : relax) {
        for (int node : roadNodes_)
            if (node != a.node && fits(a, node, r[0], r[1], r[2]))
                cand.push_back({std::hypot(net_.nodes()[node].x - from.x, net_.nodes()[node].y - from.y), node});
        if (!cand.empty()) break;
    }
    if (cand.empty()) return;
    std::sort(cand.begin(), cand.end());
    RouteOptions o;
    o.night = c.night;
    std::vector<int> path;
    for (int pass = 0; pass < 2 && path.empty(); ++pass) {   // prima restando dal proprio lato, poi per qualunque strada
        o.side = pass ? char(0) : a.side;
        o.frontMargin = kMinFront;
        for (size_t i = 0; i < std::min<size_t>(cand.size(), pass ? 3 : 6); ++i) {
            const Route r = net_.route(a.node, cand[i].second, o);
            if (r.ok && r.nodes.size() >= 2 && r.length <= 3 * cand[i].first + 2000) { path = r.nodes; break; }
        }
    }
    if (path.empty()) path = {a.node, cand[0].second};   // nessuna strada: per i campi, in linea retta
    setPath(a, path, true);
    log.add(c.time, "ge.ritirato", std::string(actorKindName(a.kind)) + " " + std::to_string(a.id), a.id,
            describe(a) + " si ritira da " + placeName(a.node) + " verso " + placeName(a.dest));
}

// Avanza lungo il percorso; all'arrivo la nuova postazione, il prossimo cambio e l'evento.
void Electronic::advance(ElectronicActor& a, const ElectronicContext& c, double dt, EventLog& log) {
    a.progress += kSpeed * dt;
    if (a.progress < a.pathLength && a.path.size() >= 2) {
        double left = a.progress;
        for (size_t i = 0; i + 1 < a.path.size(); ++i) {
            const Node& p = net_.nodes()[a.path[i]];
            const Node& q = net_.nodes()[a.path[i + 1]];
            const double len = std::hypot(q.x - p.x, q.y - p.y);
            if (left <= len || i + 2 == a.path.size()) {
                const double t = len > 0 ? std::clamp(left / len, 0.0, 1.0) : 0;
                a.x = p.x + (q.x - p.x) * t;
                a.y = p.y + (q.y - p.y) * t;
                break;
            }
            left -= len;
        }
        return;
    }
    const bool retreat = a.retreating;
    a.node = a.dest;
    a.x = net_.nodes()[a.node].x;
    a.y = net_.nodes()[a.node].y;
    a.moving = a.retreating = a.detected = false;
    a.dest = -1;
    a.path.clear();
    a.progress = a.pathLength = 0;
    ++a.moves;
    a.nextMove = scheduleMove(c.time, c);
    a.nextSwitch = c.time + rng_.uniform(10, 40) * kMin;   // il tempo di rimettersi in opera
    if (!retreat)
        log.add(c.time, "ge.spostato", std::string(actorKindName(a.kind)) + " " + std::to_string(a.id), a.id,
                describe(a) + " ha cambiato postazione: ora presso " + placeName(a.node));
}

void Electronic::step(const ElectronicContext& c, double dt, EventLog& log) {
    refresh();
    for (auto& a : actors_) {
        if (a.moving) { advance(a, c, dt, log); continue; }
        const double d = nodeDistance(a.node, a.side);
        if (d < kMinFront) { startRetreat(a, c, log); if (a.moving) continue; }
        double lo, hi;
        frontRange(a, lo, hi);
        if (d > hi + 1000 && a.nextMove > c.time + 8 * kHour)   // la linea si è allontanata: si va avanti presto
            a.nextMove = c.time + rng_.uniform(2, 8) * kHour;
        if (c.time >= a.nextMove) {
            if (startMove(a, c)) continue;
            a.nextMove = c.time + rng_.uniform(4, 10) * kHour;   // nessuna postazione libera: si riprova più tardi
        }
        for (int k = 0; k < 64 && a.nextSwitch <= c.time; ++k) toggle(a, c, log);
        if (a.nextSwitch <= c.time) a.nextSwitch = c.time + kMin;
    }
}

bool Electronic::forceOn(int id, double time, double hours) {
    for (auto& a : actors_) {
        if (a.id != id || a.moving) continue;
        a.active = true;
        a.nextSwitch = time + hours * kHour;
        refresh();
        return true;
    }
    return false;
}

bool Electronic::markDetected(int id, double time, EventLog& log) {
    for (auto& a : actors_) {
        if (a.id != id) continue;
        if (a.detected || a.moving) return false;
        a.detected = true;
        a.nextMove = std::min(a.nextMove, time + rng_.uniform(1.0, 2.5) * kHour);
        refresh();
        log.add(time, "ge.scoperto", std::string(actorKindName(a.kind)) + " " + std::to_string(a.id), a.id,
                describe(a) + " localizzato presso " + placeName(a.node));
        return true;
    }
    return false;
}

std::string Electronic::serialize() const {
    std::ostringstream o;
    o << "GE\t" << nextId_;
    for (int i = 0; i < 4; ++i) o << '\t' << rng_.state(i);
    o << '\n';
    for (auto& a : actors_)
        o << "ATTORE\t" << a.id << '\t' << static_cast<int>(a.kind) << '\t' << a.side << '\t' << static_cast<int>(a.band)
          << '\t' << a.level << '\t' << num(a.x) << '\t' << num(a.y) << '\t' << a.node << '\t' << a.active << '\t' << a.moving
          << '\t' << a.detected << '\t' << num(a.nextMove) << '\t' << num(a.nextSwitch) << '\t' << a.dest << '\t'
          << a.retreating << '\t' << num(a.progress) << '\t' << num(a.pathLength) << '\t' << a.moves << '\t'
          << joinInts(a.path) << '\n';
    return o.str();
}

bool Electronic::deserialize(const std::string& text) {
    std::vector<ElectronicActor> list;
    uint64_t state[4] = {};
    int nextId = 0;
    bool header = false;
    const int nodes = static_cast<int>(net_.nodes().size());
    try {
        std::istringstream in(text);
        std::string line;
        while (std::getline(in, line)) {
            if (line.empty() || line == "\r") continue;
            const auto f = splitFields(line, '\t');
            if (f[0] == "GE" && f.size() >= 6) {
                nextId = std::stoi(f[1]);
                for (int i = 0; i < 4; ++i) state[i] = std::stoull(f[2 + i]);
                header = true;
            } else if (f[0] == "ATTORE" && f.size() >= 20) {
                ElectronicActor a;
                a.id = std::stoi(f[1]);
                const int kind = std::stoi(f[2]), band = std::stoi(f[4]);
                if (kind < 0 || kind > 2 || band < 0 || band > 3 || f[3].size() != 1 || (f[3][0] != 'U' && f[3][0] != 'K')) return false;
                a.kind = static_cast<ActorKind>(kind);
                a.side = f[3][0];
                a.band = static_cast<Band>(band);
                a.level = std::stoi(f[5]);
                a.x = std::stod(f[6]);
                a.y = std::stod(f[7]);
                a.node = std::stoi(f[8]);
                a.active = f[9] == "1";
                a.moving = f[10] == "1";
                a.detected = f[11] == "1";
                a.nextMove = std::stod(f[12]);
                a.nextSwitch = std::stod(f[13]);
                a.dest = std::stoi(f[14]);
                a.retreating = f[15] == "1";
                a.progress = std::stod(f[16]);
                a.pathLength = std::stod(f[17]);
                a.moves = std::stoi(f[18]);
                a.path = parseInts(f[19]);
                if (a.node < 0 || a.node >= nodes || a.dest >= nodes || a.level < 1 || a.level > 3) return false;
                if (a.moving && (a.dest < 0 || a.path.size() < 2)) return false;
                for (int n : a.path)
                    if (n < 0 || n >= nodes) return false;
                list.push_back(std::move(a));
            } else {
                return false;
            }
        }
    } catch (const std::exception&) {
        return false;
    }
    if (!header) return false;
    actors_ = std::move(list);
    nextId_ = nextId;
    for (int i = 0; i < 4; ++i) rng_.setState(i, state[i]);
    refresh();
    return true;
}

}  // namespace mel::world
