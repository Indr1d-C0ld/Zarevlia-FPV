#include "mel/world/near.hpp"
#include <algorithm>
#include <cmath>
#include <string>

namespace mel::world {

namespace {

constexpr double kDeg = 57.29577951308232;
constexpr double kHistory = 500;        // m di percorso già fatto tenuti dietro la testa (per la coda della colonna)
constexpr double kMaxGap = 900;         // s del mondo: un salto più lungo fra due update azzera i filtri
constexpr double kWalkMin = 30;         // m: tratto minimo su cui si cammina
constexpr double kTruckLoad = 12;       // t equivalenti per mezzo della colonna

uint64_t mix(uint64_t x) {              // splitmix64
    x += 0x9e3779b97f4a7c15ull;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
    return x ^ (x >> 31);
}
double unit(uint64_t& h) { h = mix(h); return static_cast<double>(h >> 11) * 0x1.0p-53; }   // [0, 1)

uint64_t hashNodes(const std::vector<int>& v) {
    uint64_t h = 1469598103934665603ull ^ v.size();
    for (int n : v) h = (h ^ static_cast<uint64_t>(static_cast<uint32_t>(n))) * 1099511628211ull;
    return h;
}

double wrapDeg(double d) { d = std::fmod(d, 360.0); return d < 0 ? d + 360 : d; }
double turnDeg(double from, double to) { return std::fmod(to - from + 540.0, 360.0) - 180.0; }   // −180…180

// Tonnellate equivalenti del carico: batterie e droni pesano poco.
// Conta anche il carico perso nei colpi: la colonna si misura su com'era alla partenza, i posti persi si saltano.
double tonnage(const Convoy& c) {
    return c.cargo[0] + c.struck[0] + c.cargo[1] + c.struck[1] + c.cargo[2] + c.struck[2] + 0.025 * (c.cargo[3] + c.struck[3]) + 0.1 * (c.cargo[4] + c.struck[4]);
}

NearKind pawnKind(PawnKind k) {
    switch (k) {
    case PawnKind::Trattore: return NearKind::Trattore;
    case PawnKind::Autobus: return NearKind::Autobus;
    case PawnKind::Moi: return NearKind::Moi;
    default: return NearKind::Auto;
    }
}

}  // namespace

const char* nearKindName(NearKind k) {
    static const char* n[] = {"autocarro", "autocisterna", "auto", "trattore", "autobus", "MOI", "disturbatore", "goniometro", "squadra droni",
                              "mezzo con apparato", "persona", "carro", "veicolo da combattimento", "blindato a otto ruote", "veicolo tattico", "obice semovente",
                              "lanciarazzi", "difesa aerea", "obice trainato", "trincea", "ricovero"};
    return n[static_cast<int>(k)];
}

int NearZone::columnSize(const Convoy& c) {
    return std::clamp(static_cast<int>(std::ceil(tonnage(c) / kTruckLoad)), kColumnMin, kColumnMax);
}

int NearZone::columnTankers(const Convoy& c) {
    const double t = tonnage(c);
    const int n = columnSize(c);
    const double fuel = c.cargo[1] + c.struck[1];
    if (t <= 0 || fuel < 1) return 0;
    return std::clamp(static_cast<int>(std::lround(n * fuel / t)), 1, n - 1);
}

// Gente per strada secondo l'ora locale: nessuno di notte fonda, pausa a pranzo, passeggio la sera.
double NearZone::hourFactor(double h) {
    static constexpr double pts[][2] = {{5, 0}, {7, 0.7}, {9, 1}, {12, 1}, {12.5, 0.75}, {14, 0.75}, {14.5, 1}, {19, 1}, {22.5, 0}};
    constexpr int n = sizeof(pts) / sizeof(pts[0]);
    if (h <= pts[0][0] || h >= pts[n - 1][0]) return 0;
    for (int i = 1; i < n; ++i)
        if (h <= pts[i][0]) return pts[i - 1][1] + (pts[i][1] - pts[i - 1][1]) * (h - pts[i - 1][0]) / (pts[i][0] - pts[i - 1][0]);
    return 0;
}

NearZone::NearZone(const World& world) : world_(world) {}

void NearZone::reset() {
    tracks_.clear();
    entities_.clear();
    entered_.clear();
    left_.clear();
    primed_ = false;
    stepTime_ = -1;
}

const NearEntity* NearZone::find(uint64_t key) const {
    auto it = std::lower_bound(entities_.begin(), entities_.end(), key, [](const NearEntity& e, uint64_t k) { return e.key < k; });
    return it != entities_.end() && it->key == key ? &*it : nullptr;
}

bool NearZone::inside(uint64_t key, double x, double y) const {
    const double d2 = (x - cx_) * (x - cx_) + (y - cy_) * (y - cy_);
    if (d2 < kEnter * kEnter) return true;
    return d2 <= kLeave * kLeave && find(key) != nullptr;
}

// Condizioni con cui il mondo muoverà le pedine nel passo in corso: i convogli con notte e fango dell'inizio del
// passo, i civili con la luce della fine. Il sole si calcola una volta per passo.
void NearZone::refreshStep() {
    const Calendar& cal = world_.calendar();
    stepTime_ = cal.seconds();
    stepHour_ = cal.now().hour;
    const double mud = std::clamp(world_.weather().state().mud, 0.0, 1.0);
    convoyOpt_ = {};
    convoyOpt_.mud = mud;
    convoyOpt_.night = cal.sunAt(stepTime_).elevationDeg < -6.0;   // come World::night(), già aggiornata al passo che viene
    daylightNext_ = cal.sunAt(stepTime_ + World::kStep).elevationDeg > -0.83;
    civilOpt_ = {};
    civilOpt_.mud = mud;
    civilOpt_.night = !daylightNext_;
}

// ---------------------------------------------------------------------------------------------------------------------
// Tracce: percorso proprio e ascissa mostrata.

size_t NearZone::segAt(const Track& t, double s) {
    const size_t n = t.cum.size();
    const size_t i = static_cast<size_t>(std::upper_bound(t.cum.begin(), t.cum.end(), s) - t.cum.begin());
    return std::min(i > 0 ? i - 1 : 0, n - 2);
}

// Velocità cartesiana (m/s) su un tratto, con le regole della fonte e le condizioni del passo.
double NearZone::segSpeed(const Track& t, size_t seg) const {
    const int e = t.edges[seg];
    if (e < 0) return Electronic::kSpeed;
    const double v = std::min(world_.network().edgeSpeed(e, t.rule == 0 ? convoyOpt_ : civilOpt_) * t.factor, t.cap);
    return t.wlen[seg] > 0 ? v * (t.cum[seg + 1] - t.cum[seg]) / t.wlen[seg] : v;
}

// Avanza di dt secondi del mondo lungo il percorso, tratto per tratto; si ferma alla fine o davanti a un ponte distrutto.
double NearZone::advance(const Track& t, double s, double dt, double& v) const {
    const size_t nseg = t.cum.size() - 1;
    v = 0;
    for (size_t g = segAt(t, s); g < nseg && dt > 0; ++g) {
        v = segSpeed(t, g);
        if (v <= 0) break;
        const double left = t.cum[g + 1] - s;
        if (v * dt < left) return s + v * dt;
        dt -= std::max(left, 0.0) / v;
        s = t.cum[g + 1];
    }
    return s;
}

void NearZone::pointAt(const Track& t, double s, double& x, double& y, double& headingDeg) const {
    const auto& nodes = world_.network().nodes();
    const size_t g = segAt(t, s);
    const Node& a = nodes[t.nodes[g]];
    const Node& b = nodes[t.nodes[g + 1]];
    const double len = t.cum[g + 1] - t.cum[g];
    const double f = len > 0 ? std::clamp((s - t.cum[g]) / len, 0.0, 1.0) : 0.0;
    x = a.x + (b.x - a.x) * f;
    y = a.y + (b.y - a.y) * f;
    headingDeg = wrapDeg(std::atan2(b.y - a.y, b.x - a.x) * kDeg);
}

// Ascissa (nel percorso proprio) della posizione che il mondo ha calcolato all'ultimo passo.
double NearZone::baseArc(const Track& t, const Source& src) const {
    const double end = t.cum.back();
    if (!src.edges) return std::min(t.cum[t.prefix] + src.legPos, end);
    const size_t g = t.prefix + src.leg;
    if (g + 1 >= t.cum.size()) return end;
    const double f = t.wlen[g] > 0 ? std::clamp(src.legPos / t.wlen[g], 0.0, 1.0) : 0.0;
    return t.cum[g] + f * (t.cum[g + 1] - t.cum[g]);
}

NearZone::Track& NearZone::follow(const Source& src, bool& changed, bool& fresh) {
    Track* t = nullptr;
    for (auto& k : tracks_)
        if (k.key == src.key) { t = &k; break; }
    fresh = t == nullptr;
    if (fresh) {
        tracks_.emplace_back();
        t = &tracks_.back();
        t->key = src.key;
    }
    t->stamp = stamp_;
    t->rule = src.rule;
    t->factor = src.factor;
    t->cap = src.cap;
    const auto& n = *src.nodes;
    // Impronta leggera a ogni chiamata, impronta completa quando il mondo ha fatto un passo.
    changed = fresh;
    if (!fresh && (t->srcSize != n.size() || t->srcData != n.data() || t->hashTime != stepTime_)) changed = hashNodes(n) != t->srcHash;
    t->srcSize = n.size();
    t->srcData = n.data();
    t->hashTime = stepTime_;
    return *t;
}

// Il percorso del mondo è cambiato (o la fonte è nuova). Se il percorso nuovo parte da un nodo a ridosso della
// posizione mostrata (ripartenza dopo una sosta, convoglio deviato) lo si attacca a quello vecchio, che resta come
// storia per la coda della colonna; altrimenti si ricomincia da capo. Lo scarto di posizione che ne nasce viene
// riassorbito (o annullato subito oltre kJump).
void NearZone::rebuild(Track& t, const Source& src, bool fresh, double pending) {
    const auto& nodes = world_.network().nodes();
    const auto& edges = world_.network().edges();
    const auto& sn = *src.nodes;
    t.srcSize = sn.size();
    t.srcData = sn.data();
    t.srcHash = hashNodes(sn);

    std::vector<int> nn, ne;
    double shift = 0;
    bool joined = false;
    size_t prefix = 0;
    if (!fresh && t.nodes.size() >= 2 && sn.size() >= 2) {
        const size_t g = segAt(t, t.s), last = t.nodes.size() - 1;
        const size_t cand[] = {g, g + 1, g > 0 ? g - 1 : g, g + 2};
        for (size_t j : cand) {
            if (j > last || t.nodes[j] != sn.front()) continue;
            size_t k = j;
            while (k > 0 && t.cum[j] - t.cum[k] < kHistory) --k;
            nn.assign(t.nodes.begin() + static_cast<std::ptrdiff_t>(k), t.nodes.begin() + static_cast<std::ptrdiff_t>(j));
            ne.assign(t.edges.begin() + static_cast<std::ptrdiff_t>(k), t.edges.begin() + static_cast<std::ptrdiff_t>(j));
            shift = t.cum[k];
            prefix = j - k;
            joined = true;
            break;
        }
    }
    nn.insert(nn.end(), sn.begin(), sn.end());
    if (src.edges) ne.insert(ne.end(), src.edges->begin(), src.edges->end());
    ne.resize(nn.empty() ? 0 : nn.size() - 1, -1);
    t.nodes = std::move(nn);
    t.edges = std::move(ne);
    t.prefix = prefix;
    t.cum.assign(t.nodes.size(), 0.0);
    t.wlen.assign(t.edges.size(), 0.0);
    for (size_t i = 0; i + 1 < t.nodes.size(); ++i) {
        const Node& a = nodes[t.nodes[i]];
        const Node& b = nodes[t.nodes[i + 1]];
        const double h = std::hypot(b.x - a.x, b.y - a.y);
        t.cum[i + 1] = t.cum[i] + h;
        t.wlen[i] = t.edges[i] >= 0 ? edges[t.edges[i]].length : h;
    }
    if (t.nodes.size() < 2) {
        t.s = t.offX = t.offY = 0;
        return;
    }
    const double end = t.cum.back();
    if (joined) {
        t.s = std::clamp(t.s - shift, 0.0, end);
    } else {
        double v = 0;
        const double base = baseArc(t, src);
        // Fonte appena partita (un convoglio compare già a un passo di strada dal deposito): la si fa uscire dall'inizio.
        const bool departing = fresh && src.moving && base <= segSpeed(t, 0) * World::kStep * 1.05 + 1;
        t.s = departing ? 0.0 : src.moving ? advance(t, base, pending, v) : base;
        t.catching = departing;
        t.wasMoving = src.moving;
    }
    t.offX = t.offY = 0;
    if (!fresh) {
        double x, y, h;
        pointAt(t, t.s, x, y, h);
        const double ox = t.dispX - x, oy = t.dispY - y;
        if (ox * ox + oy * oy <= kJump * kJump) { t.offX = ox; t.offY = oy; }
        else std::fill(std::begin(t.hasHeading), std::end(t.hasHeading), false);
    }
}

void NearZone::emit(const Source& src, const NearEntity& proto, int count, int tankers, unsigned gone) {
    bool changed = false, fresh = false;
    Track& t = follow(src, changed, fresh);
    const double pending = world_.pendingSeconds();
    if (changed) rebuild(t, src, fresh, pending);
    NearEntity e = proto;
    if (t.nodes.size() < 2) {   // nessun percorso: ferma dov'è
        e.key = src.key;
        e.x = t.dispX = src.x;
        e.y = t.dispY = src.y;
        e.headingDeg = src.headingDeg;
        e.speed = 0;
        e.moving = false;
        t.wasMoving = false;
        if (inside(e.key, e.x, e.y)) next_.push_back(e);
        return;
    }
    const double end = t.cum.back();
    const double base = baseArc(t, src);
    double vT = 0, vD = 0;
    const double target = src.moving ? advance(t, base, pending, vT) : base;
    if (src.moving && !t.wasMoving && !fresh) t.catching = true;   // ripartenza vista con un passo di ritardo
    const double pred = src.moving ? advance(t, t.s, dWorld_, vD) : t.s;
    const double err = pred - target;
    if (std::fabs(err) < 20) t.catching = false;
    if (err > kJump || (err < -kJump && !t.catching)) {   // teletrasporto: si salta
        t.s = target;
        t.offX = t.offY = 0;
        std::fill(std::begin(t.hasHeading), std::end(t.hasHeading), false);
    } else {
        double lo, hi;
        if (src.moving) {
            lo = t.s + kSlowDown * (pred - t.s);
            hi = std::max(pred, t.s + kCatchUp * std::max(vT, vD) * dWorld_);
        } else {
            lo = t.s - kSlowDown * t.vNom * dWorld_;
            hi = t.s + kCatchUp * t.vNom * dWorld_;
        }
        t.s = std::clamp(pred - err * kAbs_, lo, hi);
    }
    t.s = std::clamp(t.s, 0.0, end);
    if (src.moving && vT > 0) t.vNom = vT;
    t.wasMoving = src.moving;
    t.offX *= 1 - kAbs_;
    t.offY *= 1 - kAbs_;

    for (int i = 0; i < count; ++i) {
        const double si = t.s - kSpacing * i;
        if (si < 0) break;   // non ancora uscito dal punto di partenza
        double x, y, h;
        pointAt(t, si, x, y, h);
        x += t.offX;
        y += t.offY;
        if (i == 0) { t.dispX = x; t.dispY = y; }
        if (!t.hasHeading[i]) { t.heading[i] = h; t.hasHeading[i] = true; }
        else t.heading[i] = wrapDeg(t.heading[i] + turnDeg(t.heading[i], h) * kHead_);
        if ((gone >> i) & 1u) continue;   // posto perso: il mezzo è rimasto sulla strada come relitto
        e.key = src.key + static_cast<uint64_t>(i);
        if (!inside(e.key, x, y)) continue;
        if (count > 1) e.kind = i >= count - tankers ? NearKind::Autocisterna : NearKind::Autocarro;
        e.x = x;
        e.y = y;
        e.headingDeg = t.heading[i];
        e.moving = src.moving;
        e.speed = src.moving ? segSpeed(t, segAt(t, si)) : 0.0;
        next_.push_back(e);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Persone a piedi: per ogni località i tratti di strada entro kWalkRadius dal centro e, per ogni persona possibile,
// un giro fisso (andata, sosta, ritorno, sosta) deciso dal seme. Nessuno stato.

void NearZone::buildTowns() const {
    const Network& net = world_.network();
    const auto& places = net.places();
    const auto& nodes = net.nodes();
    towns_.assign(places.size(), {});
    for (size_t p = 0; p < places.size(); ++p) {
        const Place& pl = places[p];
        Town& town = towns_[p];
        town.x = pl.x;
        town.y = pl.y;
        town.cap = pl.type == "citta" ? kCityPeople : kVillagePeople;
        if (pl.type == "base" || pl.note == "abbandonato" || pl.name == "Ryzhanyne") continue;
        std::vector<Walk> walks;
        for (auto& ed : net.edges()) {
            if (ed.type == RoadType::Ferrovia) continue;
            const Node* a = &nodes[ed.a];
            const Node* b = &nodes[ed.b];
            double da = std::hypot(a->x - pl.x, a->y - pl.y), db = std::hypot(b->x - pl.x, b->y - pl.y);
            if (da > db) { std::swap(a, b); std::swap(da, db); }
            if (da > kWalkRadius) continue;
            Walk w{a->x, a->y, b->x, b->y, 0};
            if (db > kWalkRadius) {   // si taglia il tratto dove esce dal paese
                double lo = 0, hi = 1;
                for (int it = 0; it < 30; ++it) {
                    const double m = 0.5 * (lo + hi);
                    (std::hypot(a->x + (b->x - a->x) * m - pl.x, a->y + (b->y - a->y) * m - pl.y) <= kWalkRadius ? lo : hi) = m;
                }
                w.bx = a->x + (b->x - a->x) * lo;
                w.by = a->y + (b->y - a->y) * lo;
            }
            w.length = std::hypot(w.bx - w.ax, w.by - w.ay);
            if (w.length >= kWalkMin) walks.push_back(w);
        }
        if (walks.empty()) continue;
        town.empty = false;
        town.walkers.resize(static_cast<size_t>(town.cap));
        for (int i = 0; i < town.cap; ++i) {
            uint64_t h = mix(world_.seed() ^ mix(static_cast<uint64_t>(p) * 1000003ull + static_cast<uint64_t>(i) + 1));
            const Walk& w = walks[std::min(static_cast<size_t>(unit(h) * static_cast<double>(walks.size())), walks.size() - 1)];
            Walker& k = town.walkers[static_cast<size_t>(i)];
            k.ux = (w.bx - w.ax) / w.length;
            k.uy = (w.by - w.ay) / w.length;
            k.length = std::min(w.length, 40 + 160 * unit(h));
            const double start = unit(h) * (w.length - k.length);
            const double lateral = (unit(h) < 0.5 ? -1 : 1) * (1.5 + 2 * unit(h));   // sul ciglio, non in mezzo alla strada
            k.x0 = w.ax + k.ux * start - k.uy * lateral;
            k.y0 = w.ay + k.uy * start + k.ux * lateral;
            k.speed = 1.1 + 0.4 * unit(h);
            k.pauseFar = 15 + 75 * unit(h);
            k.pauseHome = 30 + 150 * unit(h);
            k.period = 2 * k.length / k.speed + k.pauseFar + k.pauseHome;
            k.phase = unit(h) * k.period;
        }
    }
}

// Persone per strada all'ora di punta con lo stato attuale del mondo: presenti, vicinanza del fronte, pioggia.
double NearZone::peopleBase(int place) const {
    if (towns_.size() != world_.network().places().size()) buildTowns();
    const auto& villages = world_.settlements().villages();
    if (place < 0 || static_cast<size_t>(place) >= towns_.size() || static_cast<size_t>(place) >= villages.size()) return 0;
    const Town& town = towns_[static_cast<size_t>(place)];
    const Village& v = villages[static_cast<size_t>(place)];
    if (town.empty || v.present <= 0 || v.activity == Activity::Deserto) return 0;
    double n = std::min(v.city ? v.present / 120.0 : v.present / 25.0, static_cast<double>(town.cap));
    if (!v.city && v.frontDistance < 2000) n *= 0.4;
    if (v.marketOpen) n *= 1.25;
    const WeatherState& w = world_.weather().state();
    if (w.precipitationMmH >= 2.5) n *= 0.15;
    else if (w.precipitationMmH >= 0.5) n *= 0.6;
    if (w.temperatureC < -10) n *= 0.5;
    return std::min(n, static_cast<double>(town.cap));
}

int NearZone::peopleExpected(int place, double localHour) const {
    return static_cast<int>(std::lround(peopleBase(place) * hourFactor(localHour)));
}

int NearZone::peopleExpected(int place) const {
    const Calendar& cal = world_.calendar();
    return peopleExpected(place, cal.at(cal.seconds() + world_.pendingSeconds()).hour);
}

// Posizione di una persona al tempo t del mondo. È in giro solo se, all'ora in cui il giro è cominciato, il suo indice
// rientrava nel numero previsto: così compare e sparisce sulla soglia di casa, non in mezzo alla strada.
bool NearZone::walkerAt(const Walker& w, int index, double t, double hourNow, double base, NearEntity& e) const {
    const double tau = t + w.phase;
    const double u = tau - std::floor(tau / w.period) * w.period;
    double h0 = std::fmod(hourNow - u / 3600.0, 24.0);
    if (h0 < 0) h0 += 24;
    if (index >= static_cast<int>(std::lround(base * hourFactor(h0)))) return false;
    const double tw = w.length / w.speed;
    double d = 0;
    bool forward = true;
    e.moving = false;
    if (u < tw) { d = w.speed * u; e.moving = true; }
    else if (u < tw + w.pauseFar) { d = w.length; forward = u < tw + 0.5 * w.pauseFar; }
    else if (u < 2 * tw + w.pauseFar) { d = w.length - w.speed * (u - tw - w.pauseFar); forward = false; e.moving = true; }
    else forward = u >= w.period - 0.5 * w.pauseHome;
    e.x = w.x0 + w.ux * d;
    e.y = w.y0 + w.uy * d;
    e.headingDeg = wrapDeg(std::atan2(w.uy, w.ux) * kDeg + (forward ? 0 : 180));
    e.speed = e.moving ? w.speed : 0.0;
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------

void NearZone::alarm(double x, double y, double radius) { alarms_.push_back({x, y, radius, clock_}); }

void NearZone::update(double x, double y, double realDt) {
    clock_ += std::max(0.0, realDt);
    std::erase_if(alarms_, [&](const Alarm& a) { return clock_ - a.t0 > kAlarmHold + 120; });
    entered_.clear();
    left_.clear();
    next_.clear();
    if (!world_.started()) {
        for (auto& e : entities_) left_.push_back(e.key);
        entities_.clear();
        return;
    }
    const Network& net = world_.network();
    const double pending = world_.pendingSeconds();
    const double now = world_.calendar().seconds() + pending;
    dWorld_ = primed_ ? now - lastTime_ : 0.0;
    if (!(dWorld_ >= 0 && dWorld_ <= kMaxGap)) {   // salto di calendario o caricamento: si riparte senza filtri
        tracks_.clear();
        dWorld_ = 0;
    }
    lastTime_ = now;
    primed_ = true;
    if (world_.calendar().seconds() != stepTime_) refreshStep();
    cx_ = x;
    cy_ = y;
    ++stamp_;
    kAbs_ = realDt > 0 ? 1 - std::exp(-realDt / kAbsorb) : 0.0;
    kHead_ = realDt > 0 ? 1 - std::exp(-realDt / kHeadingTau) : 0.0;
    const double track2 = kTrackRange * kTrackRange;
    auto far = [&](double px, double py) { return (px - x) * (px - x) + (py - y) * (py - y) > track2; };

    // Convogli: una colonna per ciascuno.
    for (auto& c : world_.logistics().convoys()) {
        if (far(c.x, c.y)) continue;
        Source s;
        s.key = makeKey(NearSource::Convoglio, c.id, 0);
        s.nodes = &c.route.nodes;
        s.edges = &c.route.edges;
        s.leg = static_cast<size_t>(std::max(c.edgeIndex, 0));
        s.legPos = c.edgeProgress;
        s.moving = c.state == ConvoyState::InViaggio && world_.calendar().seconds() >= c.haltUntil;
        s.x = c.x;
        s.y = c.y;
        NearEntity e;
        e.kind = NearKind::Autocarro;
        e.side = c.side;
        e.sourceId = c.id;
        emit(s, e, columnSize(c), columnTankers(c), c.gone);
    }
    // Viaggi civili e pattuglie MOI, anche in sosta.
    for (auto& p : world_.settlements().pawns()) {
        if (far(p.x, p.y)) continue;
        Source s;
        s.key = makeKey(NearSource::Pedina, p.id, 0);
        s.nodes = &p.route.nodes;
        s.edges = &p.route.edges;
        s.leg = p.leg;
        s.legPos = p.legPos;
        s.moving = p.moving && !(p.kind == PawnKind::Moi && !daylightNext_);   // gli osservatori di notte si fermano
        s.rule = 1;
        if (p.kind == PawnKind::Trattore) { s.factor = 0.6; s.cap = 25 / 3.6; }   // come kindSpeed in settlements.cpp
        else if (p.kind == PawnKind::Autobus) s.factor = 0.85;
        else if (p.kind == PawnKind::Moi) s.factor = 0.9;
        s.x = p.x;
        s.y = p.y;
        s.headingDeg = p.headingDeg;
        NearEntity e;
        e.kind = pawnKind(p.kind);
        e.side = p.kind == PawnKind::Moi ? 'N' : 'C';
        e.sourceId = p.id;
        emit(s, e, 1, 0);
    }
    // Attori elettronici: in postazione col loro tipo, in trasferimento come mezzo lungo il percorso.
    for (auto& a : world_.electronic().actors()) {
        if (far(a.x, a.y)) continue;
        NearEntity e;
        e.side = a.side;
        e.sourceId = a.id;
        e.level = a.level;
        e.active = a.active;
        if (a.moving && a.path.size() >= 2) {
            Source s;
            s.key = makeKey(NearSource::Attore, a.id, 1);
            s.nodes = &a.path;
            s.legPos = a.progress;
            s.moving = true;
            s.rule = 2;
            s.x = a.x;
            s.y = a.y;
            e.kind = NearKind::MezzoApparato;
            emit(s, e, 1, 0);
            continue;
        }
        e.key = makeKey(NearSource::Attore, a.id, 0);
        e.kind = a.kind == ActorKind::Disturbatore ? NearKind::Disturbatore : a.kind == ActorKind::Goniometro ? NearKind::Goniometro : NearKind::SquadraDroni;
        e.x = a.x;
        e.y = a.y;
        e.headingDeg = static_cast<double>(mix(world_.seed() ^ (static_cast<uint64_t>(a.id) * 7919ull + static_cast<uint64_t>(a.node + 1))) % 360);
        if (inside(e.key, e.x, e.y)) next_.push_back(e);
    }
    // Formazioni (design/15): in linea occupano il loro settore dal proprio lato, in profondità (trincee e ricoveri
    // vicino alla linea, mezzi più indietro, artiglieria e difesa aerea ancora oltre); in riserva o a riposo stanno
    // attorno alla loro località. Posizioni stabili: dipendono solo dalla formazione, dal settore e dalla linea.
    {
        const Front& fr = world_.front();
        const auto& line = fr.line();
        struct Slot { NearKind kind; double along, depth; };
        for (const Formation& f : world_.factions().formations()) {
            if (f.strength < 0.05) continue;
            const uint64_t h = mix(world_.seed() ^ (static_cast<uint64_t>(f.id) * 104729ull));
            const bool k = f.side == 'K';
            std::vector<Slot> slots;
            double ox = 0, oy = 0, tx = 1, ty = 0, nx = 0, ny = 1, len = 0;
            bool inLine = false;
            if (f.state == FormationState::InLinea && f.sector >= 0 && f.sector + 1 < static_cast<int>(line.size())) {
                const double ax = line[f.sector].first, ay = line[f.sector].second, bx = line[f.sector + 1].first, by = line[f.sector + 1].second;
                len = std::hypot(bx - ax, by - ay);
                if (len < 200) continue;
                // Scarto precoce: le posizioni stanno entro mezzo settore lungo la linea e 4,5 km in profondità. Oltre
                // quella distanza più il raggio seguito nessuna può entrare in vista, e non vale la pena prepararle.
                {
                    const double cx = (ax + bx) / 2 - x, cy = (ay + by) / 2 - y, reach = len / 2 + 5200 + kTrackRange;
                    if (cx * cx + cy * cy > reach * reach) continue;
                }
                tx = (bx - ax) / len; ty = (by - ay) / len;
                nx = -ty; ny = tx;
                // La normale deve guardare le proprie retrovie.
                const double mx = (ax + bx) / 2, my = (ay + by) / 2;
                if (net.sideOf(mx + nx * 400, my + ny * 400) != f.side) { nx = -nx; ny = -ny; }
                if (net.sideOf(mx + nx * 400, my + ny * 400) != f.side) continue;
                ox = ax; oy = ay;
                inLine = true;
                if (f.type == FormationType::Appoggio) {
                    for (double a : {0.25, 0.42, 0.58}) slots.push_back({k ? NearKind::Obice : NearKind::Semovente, a, 3500});
                    slots.push_back({k ? NearKind::Semovente : NearKind::Lanciarazzi, 0.75, 4500});
                    slots.push_back({NearKind::DifesaAerea, 0.5, 4100});
                    for (double a : {0.33, 0.66}) slots.push_back({NearKind::Autocarro, a, 3800});
                } else {
                    for (double a : {0.2, 0.5, 0.8}) slots.push_back({NearKind::Trincea, a, 350});
                    for (double a : {0.35, 0.65}) slots.push_back({NearKind::Ricovero, a, 800});
                    for (double a : {0.3, 0.5, 0.7}) slots.push_back({k ? NearKind::Blindato : NearKind::Vci, a, 1300});
                    for (double a : {0.4, 0.6}) slots.push_back({NearKind::Tattico, a, 1700});
                }
            } else if ((f.state == FormationState::Riserva || f.state == FormationState::Riposo) && f.place >= 0 && f.place < static_cast<int>(net.places().size())) {
                ox = net.places()[static_cast<size_t>(f.place)].x;
                oy = net.places()[static_cast<size_t>(f.place)].y;
                {
                    // Scarto precoce: in riserva e a riposo i mezzi stanno entro un chilometro e mezzo dalla località.
                    const double cx = ox - x, cy = oy - y, reach = 1500 + kTrackRange;
                    if (cx * cx + cy * cy > reach * reach) continue;
                }
                if (f.type == FormationType::Appoggio) slots = {{NearKind::Semovente, 0, 0}, {NearKind::Semovente, 0, 0}, {NearKind::DifesaAerea, 0, 0}, {NearKind::Autocarro, 0, 0}, {NearKind::Autocarro, 0, 0}};
                else slots = {{NearKind::Carro, 0, 0}, {NearKind::Carro, 0, 0}, {NearKind::Vci, 0, 0}, {NearKind::Vci, 0, 0}, {NearKind::Vci, 0, 0}, {NearKind::Tattico, 0, 0}, {NearKind::Tattico, 0, 0}};
            } else if (f.state == FormationState::InMovimento && f.from >= 0 && f.arrival > f.departed) {
                // In marcia: una colonna in linea retta fra la partenza e l'arrivo (la località e un punto un chilometro
                // dietro la metà del settore), che avanza con il tempo del mondo.
                const bool toLine = f.next == FormationState::InLinea;
                const int sec = toLine ? f.sector : f.from, pl = toLine ? f.from : f.place;
                if (sec < 0 || sec + 1 >= static_cast<int>(line.size()) || pl < 0 || pl >= static_cast<int>(net.places().size())) continue;
                double sx = fr.midX(sec), sy = fr.midY(sec);
                {
                    const double ax = line[sec].first, ay = line[sec].second, bx = line[sec + 1].first, by = line[sec + 1].second, l = std::max(1.0, std::hypot(bx - ax, by - ay));
                    double mx = -(by - ay) / l, my = (bx - ax) / l;
                    if (net.sideOf(sx + mx * 400, sy + my * 400) != f.side) { mx = -mx; my = -my; }
                    sx += mx * 1000;
                    sy += my * 1000;
                }
                const double px = net.places()[static_cast<size_t>(pl)].x, py = net.places()[static_cast<size_t>(pl)].y;
                const double x0 = toLine ? px : sx, y0 = toLine ? py : sy, x1 = toLine ? sx : px, y1 = toLine ? sy : py;
                // Il percorso: lungo le strade dal proprio lato della linea, fra il nodo più vicino alla partenza e quello
                // più vicino all'arrivo; se la rete non dà un percorso, in linea retta. Si calcola una volta per viaggio.
                March* mr = nullptr;
                for (auto& it : marches_)
                    if (it.first == f.id) mr = &it.second;
                if (!mr) { marches_.push_back({f.id, March{}}); mr = &marches_.back().second; }
                if (mr->from != f.from || mr->sector != f.sector || mr->place != f.place || mr->departed != f.departed) {
                    *mr = March{};
                    mr->from = f.from; mr->sector = f.sector; mr->place = f.place; mr->departed = f.departed;
                    mr->pts.push_back({x0, y0});
                    RouteOptions ro;
                    ro.side = f.side;
                    ro.frontMargin = 600;
                    const Route r = net.route(net.nearestNode(x0, y0), net.nearestNode(x1, y1), ro);
                    if (r.ok)
                        for (int nd : r.nodes) mr->pts.push_back({net.nodes()[static_cast<size_t>(nd)].x, net.nodes()[static_cast<size_t>(nd)].y});
                    mr->pts.push_back({x1, y1});
                    mr->cum.assign(mr->pts.size(), 0.0);
                    for (size_t q = 1; q < mr->pts.size(); ++q) mr->cum[q] = mr->cum[q - 1] + std::hypot(mr->pts[q].first - mr->pts[q - 1].first, mr->pts[q].second - mr->pts[q - 1].second);
                }
                const double dist = mr->cum.back();
                if (dist < 100) continue;
                // Tempi del viaggio (Factions): un'ora di preparazione, poi la marcia. La colonna aspetta raccolta alla
                // partenza per i primi 48 minuti, marcia a velocità costante e arriva 12 minuti prima della fine.
                const double duration = f.arrival - f.departed, prep = std::min(Factions::kTravelFixed, 0.6 * duration);
                const double span = std::max(60.0, duration - prep), speed = (dist + 45.0 * 6) / span;
                const double run = (now - f.departed - 0.8 * prep) * speed;   // metri percorsi dalla testa
                const std::vector<NearKind> col = f.type == FormationType::Appoggio
                    ? std::vector<NearKind>{k ? NearKind::Autocarro : NearKind::Semovente, k ? NearKind::Autocarro : NearKind::Semovente, NearKind::DifesaAerea, NearKind::Autocarro, NearKind::Autocarro}
                    : std::vector<NearKind>{NearKind::Tattico, k ? NearKind::Blindato : NearKind::Vci, k ? NearKind::Blindato : NearKind::Vci, k ? NearKind::Blindato : NearKind::Vci, NearKind::Autocarro, NearKind::Tattico};
                const int shown = std::max(1, static_cast<int>(std::ceil(static_cast<double>(col.size()) * std::clamp(f.strength, 0.0, 1.0))));
                for (int i = 0; i < shown; ++i) {
                    // La testa davanti, gli altri a 45 m l'uno dall'altro: chi non è ancora partito aspetta in fila alla
                    // partenza, chi è arrivato si ferma in fila all'arrivo.
                    const double want = run - i * 45.0, s = std::clamp(want, 0.0, dist);
                    const bool going = want > 0 && want < dist;
                    size_t seg = 1;
                    while (seg + 1 < mr->cum.size() && mr->cum[seg] < s) ++seg;
                    const double l = std::max(1e-6, mr->cum[seg] - mr->cum[seg - 1]), u = std::clamp((s - mr->cum[seg - 1]) / l, 0.0, 1.0);
                    const auto& a0 = mr->pts[seg - 1];
                    const auto& a1 = mr->pts[seg];
                    NearEntity e;
                    e.kind = col[static_cast<size_t>(i)];
                    e.side = f.side;
                    e.sourceId = f.id;
                    e.key = makeKey(NearSource::Formazione, f.id, i);
                    e.x = a0.first + (a1.first - a0.first) * u;
                    e.y = a0.second + (a1.second - a0.second) * u;
                    e.headingDeg = std::fmod(std::atan2(a1.second - a0.second, a1.first - a0.first) * 57.29577951308232 + 360.0, 360.0);
                    if (!going) {
                        // Fermo, accostato: di lato rispetto al percorso, un mezzo dietro l'altro.
                        const double hx = std::cos(e.headingDeg * 0.017453292519943295), hy = std::sin(e.headingDeg * 0.017453292519943295);
                        const double back = want <= 0 ? i * 14.0 : (shown - 1 - i) * 14.0 * (want >= dist ? -1.0 : 1.0);
                        e.x += -hx * back + hy * 6.0;
                        e.y += -hy * back - hx * 6.0;
                    }
                    e.moving = going;
                    e.speed = going ? speed : 0.0;
                    if (inside(e.key, e.x, e.y)) next_.push_back(e);
                }
                continue;
            } else continue;
            // Una formazione logorata schiera meno mezzi.
            const int show = std::max(1, static_cast<int>(std::ceil(static_cast<double>(slots.size()) * std::clamp(f.strength, 0.0, 1.0))));
            for (int i = 0; i < show; ++i) {
                const uint64_t hi = mix(h + static_cast<uint64_t>(i) * 7919ull);
                NearEntity e;
                e.kind = slots[static_cast<size_t>(i)].kind;
                e.side = f.side;
                e.sourceId = f.id;
                e.key = makeKey(NearSource::Formazione, f.id, i);
                if (inLine) {
                    // Lungo il settore con uno scarto proprio della formazione (più formazioni nello stesso settore non
                    // si sovrappongono), in profondità con un po' di disordine.
                    const double along = std::clamp(slots[static_cast<size_t>(i)].along + (static_cast<double>(h % 1000) / 1000 - 0.5) * 0.16, 0.04, 0.96) * len +
                                         (static_cast<double>(hi % 200) - 100);
                    const double depth = slots[static_cast<size_t>(i)].depth + static_cast<double>((hi >> 8) % 240) - 120 + static_cast<double>(h % 5) * 90;
                    e.x = ox + tx * along + nx * depth;
                    e.y = oy + ty * along + ny * depth;
                    // Rivolti verso la linea, con qualche grado di scarto.
                    e.headingDeg = std::fmod(std::atan2(-ny, -nx) * 57.29577951308232 + 360.0 + static_cast<double>((hi >> 16) % 40) - 20, 360.0);
                } else {
                    const double ang = static_cast<double>(hi % 360) * 0.017453292519943295, rad = 260 + static_cast<double>((hi >> 9) % 320);
                    e.x = ox + std::cos(ang) * rad;
                    e.y = oy + std::sin(ang) * rad;
                    e.headingDeg = static_cast<double>((hi >> 20) % 360);
                }
                // Allarme: i mezzi (non le posizioni) si allontanano dal colpo, a turno, poi dopo un quarto d'ora tornano.
                const bool mobile = e.kind != NearKind::Trincea && e.kind != NearKind::Ricovero && e.kind != NearKind::Obice;
                if (mobile)
                    for (auto it = alarms_.rbegin(); it != alarms_.rend(); ++it) {
                        const double dx = e.x - it->x, dy = e.y - it->y, d = std::hypot(dx, dy);
                        if (d > it->radius) continue;
                        const double away = std::atan2(dy, dx) + (static_cast<double>((hi >> 28) % 80) - 40) * 0.017453292519943295;
                        const double run = 180 + static_cast<double>((hi >> 36) % 160), delay = static_cast<double>((hi >> 44) % 8);
                        const double age = clock_ - it->t0;
                        const double p = age < kAlarmHold ? std::clamp((age - delay) * kDisperseSpeed / run, 0.0, 1.0) : std::clamp(1.0 - (age - kAlarmHold) * kDisperseSpeed / run, 0.0, 1.0);
                        const bool back = age >= kAlarmHold;
                        e.x += std::cos(away) * run * p;
                        e.y += std::sin(away) * run * p;
                        if (p > 0 && p < 1) {
                            e.moving = true;
                            e.speed = kDisperseSpeed;
                            e.headingDeg = std::fmod((back ? away + 3.141592653589793 : away) * 57.29577951308232 + 720.0, 360.0);
                        }
                        break;   // vale l'allarme più recente
                    }
                if (inside(e.key, e.x, e.y)) next_.push_back(e);
                // Presso trincee e ricoveri, tre figure a piedi del lato della formazione: solo aspetto (le persone non
                // hanno parti e non sono bersagli). Di notte e con un allarme vicino sono al riparo: non si vedono.
                if (inLine && (e.kind == NearKind::Trincea || e.kind == NearKind::Ricovero)) {
                    bool cover = world_.night();   // di notte sono al coperto
                    for (const Alarm& al : alarms_) cover = cover || (clock_ - al.t0 < kAlarmHold && std::hypot(e.x - al.x, e.y - al.y) <= al.radius + 200);
                    for (int j = 0; j < 3 && !cover; ++j) {
                        const uint64_t hj = mix(hi + static_cast<uint64_t>(j + 1) * 15485863ull);
                        NearEntity pe;
                        pe.kind = NearKind::Persona;
                        pe.side = f.side;
                        pe.sourceId = f.id;
                        pe.key = makeKey(NearSource::Formazione, f.id, 100 + i * 4 + j);
                        const double ang = static_cast<double>(hj % 360) * 0.017453292519943295, rad = 5.0 + static_cast<double>((hj >> 10) % 70) / 10.0;
                        pe.x = e.x + std::cos(ang) * rad;
                        pe.y = e.y + std::sin(ang) * rad;
                        pe.headingDeg = static_cast<double>((hj >> 20) % 360);
                        if (inside(pe.key, pe.x, pe.y)) next_.push_back(pe);
                    }
                }
            }
        }
    }
    // Persone a piedi nelle località vicine.
    const double people2 = kPeopleRange * kPeopleRange;
    double hourNow = stepHour_ + pending / 3600.0;
    if (hourNow >= 24) hourNow -= 24;
    if (towns_.size() != net.places().size()) buildTowns();
    for (size_t p = 0; p < towns_.size(); ++p) {
        const Town& town = towns_[p];
        if (town.empty || (town.x - x) * (town.x - x) + (town.y - y) * (town.y - y) > people2) continue;
        const double base = peopleBase(static_cast<int>(p));
        const int most = std::min(static_cast<int>(std::lround(base)), town.cap);
        NearEntity e;
        e.kind = NearKind::Persona;
        for (int i = 0; i < most; ++i) {
            if (!walkerAt(town.walkers[static_cast<size_t>(i)], i, now, hourNow, base, e)) continue;
            e.key = makeKey(NearSource::Persona, static_cast<int>(p), i);
            if (inside(e.key, e.x, e.y)) next_.push_back(e);
        }
    }

    std::erase_if(tracks_, [&](const Track& t) { return t.stamp != stamp_; });
    std::sort(next_.begin(), next_.end(), [](const NearEntity& a, const NearEntity& b) { return a.key < b.key; });
    size_t i = 0, j = 0;
    while (i < entities_.size() || j < next_.size()) {
        if (j == next_.size() || (i < entities_.size() && entities_[i].key < next_[j].key)) left_.push_back(entities_[i++].key);
        else if (i == entities_.size() || next_[j].key < entities_[i].key) entered_.push_back(next_[j++].key);
        else { ++i; ++j; }
    }
    entities_.swap(next_);
}

}  // namespace mel::world
