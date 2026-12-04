// Logistica a pedine: scorte, ordini, convogli sulla rete, riparazione dei ponti, salvataggio.
#include "mel/world/logistics.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>
#include "mel/world/text.hpp"

namespace mel::world {

namespace {

constexpr double kDay = 86400;
constexpr double kMinCargoShare = 0.05;   // un convoglio parte solo se porta almeno questa frazione di una risorsa richiesta

std::string fmt(const char* f, double a = 0, double b = 0) {
    char buf[96];
    std::snprintf(buf, sizeof buf, f, a, b);
    return buf;
}

std::string bridgeLabel(int i) { return "ponte " + std::to_string(i); }
std::string convoyLabel(int id) { return "convoglio " + std::to_string(id); }

// Elenco di interi separati da virgola (percorsi nei salvataggi).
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

}  // namespace

const char* resourceName(Resource r) {
    switch (r) {
    case Resource::Munizioni: return "munizioni";
    case Resource::Carburante: return "carburante";
    case Resource::Ricambi: return "ricambi";
    case Resource::Batterie: return "batterie";
    default: return "droni";
    }
}

const char* convoyStateName(ConvoyState s) { return s == ConvoyState::InViaggio ? "in viaggio" : "fermo"; }

double Depot::relative(Resource r) const {
    const size_t i = static_cast<size_t>(r);
    return capacity[i] > 0 ? stock[i] / capacity[i] : 1.0;
}
double Depot::minRelative() const {
    double m = 1;
    for (int r = 0; r < kResources; ++r) m = std::min(m, relative(static_cast<Resource>(r)));
    return m;
}
double Depot::efficiency() const { return std::clamp(minRelative() / Logistics::kOrderLevel, 0.0, 1.0); }
bool Depot::anyCritical() const {
    for (bool c : critical)
        if (c) return true;
    return false;
}

Logistics::Logistics(Network& net, uint64_t seed) : net_(net), rng_(seed) {}

bool Logistics::loadDepots(const std::string& csvPath) {
    std::vector<Depot> list;
    try {
        for (auto& r : readCsv(csvPath)) {
            if (r.size() < 14) return false;
            Depot d;
            d.name = r[0];
            d.side = r[1].empty() ? 'U' : r[1][0];
            d.role = r[2];
            d.sourceName = r[3];
            d.external = d.sourceName == "esterno";
            for (int k = 0; k < kResources; ++k) {
                d.capacity[k] = std::stod(r[4 + k]);
                d.use[k] = std::stod(r[9 + k]);
                d.stock[k] = kInitialFill * d.capacity[k];
            }
            d.place = net_.findPlace(d.name);
            if (d.place < 0) return false;
            const Place& p = net_.places()[d.place];
            d.node = p.node;
            if (d.node < 0) return false;
            d.x = p.x;
            d.y = p.y;
            d.frontDistance = net_.frontDistance(d.x, d.y);
            d.nearFront = d.frontDistance < kNearFront;
            list.push_back(d);
        }
    } catch (const std::exception&) {
        return false;
    }
    if (list.empty()) return false;
    for (auto& d : list) {
        if (d.external) continue;
        for (int i = 0; i < static_cast<int>(list.size()); ++i)
            if (list[i].name == d.sourceName) d.source = i;
        if (d.source < 0 || list[d.source].side != d.side || &list[d.source] == &d) return false;
    }
    depots_ = std::move(list);
    convoys_.clear();
    repairs_.clear();
    stats_[0] = stats_[1] = SideStats{};
    nextId_ = 1;
    routesDirty_ = false;
    return true;
}

int Logistics::findDepot(const std::string& name) const {
    for (int i = 0; i < static_cast<int>(depots_.size()); ++i)
        if (depots_[i].name == name) return i;
    return -1;
}

const Convoy* Logistics::findConvoy(int id) const {
    for (auto& c : convoys_)
        if (c.id == id) return &c;
    return nullptr;
}

bool Logistics::hasConvoyFor(int depot) const {
    for (auto& c : convoys_)
        if (c.to == depot) return true;
    return false;
}

void Logistics::setActivity(char side, double level) { activity_[sideIndex(side)] = std::clamp(level, 0.0, 3.0); }

bool Logistics::repairable(int bridge) const {
    if (bridge < 0 || bridge >= static_cast<int>(net_.bridges().size())) return false;
    const Bridge& b = net_.bridges()[bridge];
    return net_.frontDistance(b.x, b.y) > kRepairMinFront;
}

bool Logistics::strikeConvoy(int id, int slot, int count, int tankers, double time, EventLog& log) {
    for (auto& c : convoys_) {
        if (c.id != id) continue;
        if (slot < 0 || slot >= count || count <= 0 || ((c.gone >> slot) & 1u)) return false;
        const bool tanker = slot >= count - tankers;
        const int group = tanker ? tankers : count - tankers;
        for (int r = 0; r < kResources; ++r) {
            if ((r == 1) != tanker) continue;   // le autocisterne portano il carburante, gli autocarri il resto
            const double loss = std::min(c.cargo[r], (c.cargo[r] + c.struck[r]) / std::max(group, 1));
            c.cargo[r] -= loss;
            c.struck[r] += loss;
        }
        c.gone |= 1u << slot;
        int left = 0;
        for (int i = 0; i < count; ++i) left += ((c.gone >> i) & 1u) ? 0 : 1;
        if (left == 0) return destroyConvoy(id, time, log);
        c.haltUntil = std::max(c.haltUntil, time) + kStrikeHalt;
        log.add(time, "convoglio.colpito", convoyLabel(id), id,
                "Convoglio " + std::to_string(id) + " per " + depots_[c.to].name + ": " + (tanker ? "un'autocisterna" : "un autocarro") +
                    " fuori gioco, restano " + std::to_string(left) + " mezzi; colonna ferma" + fmt(" %.0f min", kStrikeHalt / 60));
        return true;
    }
    return false;
}

bool Logistics::destroyConvoy(int id, double time, EventLog& log) {
    for (size_t i = 0; i < convoys_.size(); ++i) {
        if (convoys_[i].id != id) continue;
        const Convoy& c = convoys_[i];
        ++stats_[sideIndex(c.side)].lost;
        log.add(time, "convoglio.perso", convoyLabel(id), id,
                "Convoglio " + std::to_string(id) + " per " + depots_[c.to].name + " perso con il carico");
        convoys_.erase(convoys_.begin() + static_cast<std::ptrdiff_t>(i));
        return true;
    }
    return false;
}

void Logistics::setBridgeState(int bridge, BridgeState s, double time, EventLog& log) {
    if (bridge < 0 || bridge >= static_cast<int>(net_.bridges().size())) return;
    net_.setBridgeState(bridge, s);
    log.add(time, "ponte.stato", bridgeLabel(bridge), static_cast<int>(s),
            "Ponte " + std::to_string(bridge) + " " + bridgeStateName(s));
    // La riparazione riparte da capo: syncRepairs la ricrea al prossimo sotto-passo.
    std::erase_if(repairs_, [bridge](const Repair& r) { return r.bridge == bridge; });
    routesDirty_ = true;
}

void Logistics::step(const LogisticsContext& c, double dt, EventLog& log) {
    double elapsed = 0;
    while (elapsed < dt) {
        const double h = std::min(kMaxStep, dt - elapsed);
        // Notte e giorno possono scambiarsi dentro un passo lungo.
        bool night = c.night;
        if (c.night && c.secondsToDay > 0 && elapsed >= c.secondsToDay) night = false;
        if (!c.night && c.secondsToNight > 0 && elapsed >= c.secondsToNight) night = true;
        subStep(c.time + elapsed, h, night, std::clamp(c.mud, 0.0, 1.0), log);
        elapsed += h;
    }
}

void Logistics::subStep(double t, double h, bool night, double mud, EventLog& log) {
    RouteOptions base;
    base.mud = mud;
    base.night = night;
    base.frontMargin = kFrontMargin;

    syncRepairs(t, log);

    // Ogni ora si riprovano comunque i percorsi bloccati (la rete può essere cambiata senza passare da qui).
    const bool hourly = std::floor(t / 3600) != std::floor((t + h) / 3600);
    if (routesDirty_ || hourly) {
        for (auto& d : depots_) d.blocked = false;
        for (auto& c : convoys_) {
            if (!routesDirty_ && c.state != ConvoyState::Fermo) continue;
            RouteOptions o = base;
            o.side = c.side;
            if (reroute(c, o)) c.state = ConvoyState::InViaggio;
        }
        routesDirty_ = false;
    }

    resupplyExternal(t, log);
    consume(t, h, log);
    for (int i = 0; i < static_cast<int>(depots_.size()); ++i) dispatch(i, t, base, log);
    moveConvoys(t, h, base, log);
}

// Ponti: completa le riparazioni scadute e ne avvia per ogni ponte non intatto nel territorio di una fazione.
void Logistics::syncRepairs(double t, EventLog& log) {
    const auto& bridges = net_.bridges();
    for (size_t k = 0; k < repairs_.size();) {
        Repair& r = repairs_[k];
        const bool valid = r.bridge >= 0 && r.bridge < static_cast<int>(bridges.size()) && bridges[r.bridge].state == r.from &&
                           r.from != BridgeState::Intatto;
        if (!valid) {   // lo stato è cambiato da fuori: si ricomincia
            repairs_.erase(repairs_.begin() + static_cast<std::ptrdiff_t>(k));
            continue;
        }
        if (t >= r.doneAt) {
            const BridgeState next = r.from == BridgeState::Distrutto ? BridgeState::Danneggiato : BridgeState::Intatto;
            net_.setBridgeState(r.bridge, next);
            log.add(t, "ponte.riparato", bridgeLabel(r.bridge), static_cast<int>(next),
                    "Ponte " + std::to_string(r.bridge) + " riparato: ora è " + bridgeStateName(next));
            routesDirty_ = true;
            repairs_.erase(repairs_.begin() + static_cast<std::ptrdiff_t>(k));
            continue;
        }
        ++k;
    }
    for (int b = 0; b < static_cast<int>(bridges.size()); ++b) {
        if (bridges[b].state == BridgeState::Intatto || !repairable(b)) continue;
        const bool present = std::any_of(repairs_.begin(), repairs_.end(), [b](const Repair& r) { return r.bridge == b; });
        if (present) continue;
        const double base = bridges[b].state == BridgeState::Distrutto ? kRepairDestroyed : kRepairDamaged;
        repairs_.push_back({b, bridges[b].state, t + base * rng_.uniform(0.9, 1.1)});
    }
}

// Siti esterni: un treno o una colonna da fuori mappa riporta le scorte alla capacità a intervalli regolari.
void Logistics::resupplyExternal(double t, EventLog& log) {
    for (auto& d : depots_) {
        if (!d.external) continue;
        if (d.nextResupply < 0) d.nextResupply = t + rng_.uniform(1.0, 12.0) * 3600;   // primo arrivo
        if (t < d.nextResupply) continue;
        double tons = 0;
        for (int r = 0; r < kResources; ++r) {
            if (r < 3) tons += d.capacity[r] - d.stock[r];
            d.stock[r] = d.capacity[r];
        }
        log.add(t, "rifornimento.esterno", d.name, tons, "Rifornimento da fuori mappa a " + d.name + fmt(": %.0f t", tons));
        d.nextResupply += kResupplyInterval + rng_.uniform(-1200.0, 1200.0);
        if (d.nextResupply <= t) d.nextResupply = t + kResupplyInterval;   // dopo un salto di tempo
    }
}

// Consumi distribuiti nel tempo, soglie critiche (con isteresi) e nuovi ordini.
void Logistics::consume(double t, double h, EventLog& log) {
    for (int i = 0; i < static_cast<int>(depots_.size()); ++i) {
        Depot& d = depots_[i];
        const double k = activity_[sideIndex(d.side)] * h / kDay;
        bool low = false;
        for (int r = 0; r < kResources; ++r) {
            d.stock[r] = std::max(0.0, d.stock[r] - d.use[r] * k);   // una scorta a zero resta a zero
            if (d.capacity[r] <= 0) continue;
            const double rel = d.stock[r] / d.capacity[r];
            if (!d.critical[r] && rel < kCriticalLevel) {
                d.critical[r] = true;
                log.add(t, "scorta.critica", d.name, rel,
                        std::string("Scorta critica di ") + resourceName(static_cast<Resource>(r)) + " a " + d.name +
                            fmt(": %.0f %%", rel * 100));
            } else if (d.critical[r] && rel > kCriticalClear) {
                d.critical[r] = false;
            }
            low = low || rel < kOrderLevel;
        }
        if (low && !d.external && !d.orderPending && !hasConvoyFor(i)) {
            d.orderPending = true;
            d.orderTime = t;
            d.blocked = false;
            d.blockedReported = false;
        }
    }
}

// Fa partire, se può, il convoglio dell'ordine in attesa del deposito.
void Logistics::dispatch(int depot, double t, const RouteOptions& base, EventLog& log) {
    Depot& d = depots_[depot];
    if (!d.orderPending || d.blocked || d.source < 0) return;
    // Vicino al fronte si parte di notte, salvo scorta critica.
    if (d.nearFront && !base.night && !d.anyCritical()) return;
    Depot& s = depots_[d.source];
    Stock cargo{};
    bool worth = false;
    for (int r = 0; r < kResources; ++r) {
        if (d.capacity[r] <= 0) continue;
        const double need = std::max(0.0, kTargetLevel * d.capacity[r] - d.stock[r]);
        cargo[r] = std::min({need, kConvoyCapacity[r], s.stock[r]});
        if (d.stock[r] < kOrderLevel * d.capacity[r] && cargo[r] >= kMinCargoShare * d.capacity[r]) worth = true;
    }
    if (!worth) return;   // la fonte non ha ciò che serve: l'ordine aspetta
    RouteOptions o = base;
    o.side = d.side;
    Route route = net_.route(s.node, d.node, o);
    if (!route.ok) {
        d.blocked = true;
        if (!d.blockedReported) {
            d.blockedReported = true;
            log.add(t, "convoglio.bloccato", d.name, 0, "Nessun percorso da " + s.name + " a " + d.name + ": convoglio in attesa");
        }
        return;
    }
    Convoy c;
    c.id = nextId_++;
    c.side = d.side;
    c.from = d.source;
    c.to = depot;
    c.cargo = cargo;
    c.route = std::move(route);
    c.departTime = t;
    for (int r = 0; r < kResources; ++r) s.stock[r] -= cargo[r];
    updatePosition(c);
    d.orderPending = false;
    d.blockedReported = false;
    ++stats_[sideIndex(c.side)].departed;
    log.add(t, "convoglio.partito", convoyLabel(c.id), c.id,
            "Convoglio " + std::to_string(c.id) + " partito da " + s.name + " per " + d.name +
                fmt(" (%.1f km)", c.route.length / 1000));
    convoys_.push_back(std::move(c));
}

// Ricalcola il percorso dal punto in cui si trova il convoglio. Se è a metà di un arco agibile lo finisce e riparte
// dal nodo successivo; altrimenti riparte dal nodo d'inizio dell'arco. Falso se non c'è percorso (quello vecchio resta).
bool Logistics::reroute(Convoy& c, const RouteOptions& o) {
    const int n = static_cast<int>(c.route.edges.size());
    if (c.edgeIndex >= n) return true;
    const int edge = c.route.edges[c.edgeIndex];
    const bool keep = c.edgeProgress > 0 && net_.edgeSpeed(edge, o) > 0;
    const int start = keep ? c.route.nodes[c.edgeIndex + 1] : c.route.nodes[c.edgeIndex];
    Route r = net_.route(start, depots_[c.to].node, o);
    if (!r.ok) return false;
    if (keep) {
        r.nodes.insert(r.nodes.begin(), c.route.nodes[c.edgeIndex]);
        r.edges.insert(r.edges.begin(), edge);
        r.length += net_.edges()[edge].length;
    } else {
        c.edgeProgress = 0;
    }
    c.route = std::move(r);
    c.edgeIndex = 0;
    updatePosition(c);
    return true;
}

void Logistics::updatePosition(Convoy& c) const {
    if (c.route.nodes.empty()) return;
    const int n = static_cast<int>(c.route.edges.size());
    if (c.edgeIndex >= n) {
        const Node& e = net_.nodes()[c.route.nodes.back()];
        c.x = e.x;
        c.y = e.y;
        return;
    }
    const double len = net_.edges()[c.route.edges[c.edgeIndex]].length;
    const double f = len > 0 ? std::clamp(c.edgeProgress / len, 0.0, 1.0) : 0.0;
    const Node& a = net_.nodes()[c.route.nodes[c.edgeIndex]];
    const Node& b = net_.nodes()[c.route.nodes[c.edgeIndex + 1]];
    c.x = a.x + (b.x - a.x) * f;
    c.y = a.y + (b.y - a.y) * f;
}

// Avanza i convogli arco per arco con la velocità del momento; consegna il carico all'arrivo.
void Logistics::moveConvoys(double t, double h, const RouteOptions& base, EventLog& log) {
    for (size_t k = 0; k < convoys_.size();) {
        Convoy& c = convoys_[k];
        if (c.state == ConvoyState::Fermo || t < c.haltUntil) { ++k; continue; }
        RouteOptions o = base;
        o.side = c.side;
        double remaining = h;
        bool arrived = false;
        for (;;) {
            if (c.edgeIndex >= static_cast<int>(c.route.edges.size())) { arrived = true; break; }
            if (remaining <= 0) break;
            const int edge = c.route.edges[c.edgeIndex];
            const double speed = net_.edgeSpeed(edge, o);
            if (speed <= 0) {   // ponte distrutto davanti: torna all'imbocco e cerca un'altra strada
                c.edgeProgress = 0;
                if (reroute(c, o)) continue;
                c.state = ConvoyState::Fermo;
                if (!c.blockedReported) {
                    c.blockedReported = true;
                    log.add(t, "convoglio.bloccato", convoyLabel(c.id), c.id,
                            "Convoglio " + std::to_string(c.id) + " per " + depots_[c.to].name + " fermo: nessun percorso");
                }
                break;
            }
            const double left = net_.edges()[edge].length - c.edgeProgress;
            if (speed * remaining >= left) {
                remaining -= left / speed;
                c.travelled += left;
                ++c.edgeIndex;
                c.edgeProgress = 0;
            } else {
                c.edgeProgress += speed * remaining;
                c.travelled += speed * remaining;
                remaining = 0;
            }
        }
        updatePosition(c);
        if (!arrived) { ++k; continue; }
        const double when = t + (h - std::max(remaining, 0.0));
        Depot& d = depots_[c.to];
        for (int r = 0; r < kResources; ++r) d.stock[r] = std::min(d.capacity[r], d.stock[r] + c.cargo[r]);
        SideStats& st = stats_[sideIndex(c.side)];
        ++st.arrived;
        st.travelTime += when - c.departTime;
        log.add(when, "convoglio.arrivato", convoyLabel(c.id), c.id,
                "Convoglio " + std::to_string(c.id) + " arrivato a " + d.name + fmt(" dopo %.0f min", (when - c.departTime) / 60));
        convoys_.erase(convoys_.begin() + static_cast<std::ptrdiff_t>(k));
    }
}

// ---------------------------------------------------------------------------------------------------------------
// Salvataggio

std::string Logistics::serialize() const {
    std::ostringstream o;
    o << "LOGISTICA\t1\t" << nextId_ << '\t' << (routesDirty_ ? 1 : 0) << '\t' << num(activity_[0]) << '\t' << num(activity_[1]) << '\n';
    o << "CASUALE";
    for (int i = 0; i < 4; ++i) o << '\t' << rng_.state(i);
    o << '\n';
    for (int i = 0; i < 2; ++i) {
        const SideStats& s = stats_[i];
        o << "BILANCIO\t" << (i == 0 ? 'U' : 'K') << '\t' << s.departed << '\t' << s.arrived << '\t' << s.lost << '\t' << num(s.travelTime) << '\n';
    }
    for (auto& d : depots_) {
        o << "DEPOSITO\t" << d.name;
        for (double v : d.stock) o << '\t' << num(v);
        for (bool c : d.critical) o << '\t' << (c ? 1 : 0);
        o << '\t' << (d.orderPending ? 1 : 0) << '\t' << num(d.orderTime) << '\t' << (d.blocked ? 1 : 0) << '\t'
          << (d.blockedReported ? 1 : 0) << '\t' << num(d.nextResupply) << '\n';
    }
    for (auto& c : convoys_) {
        o << "CONVOGLIO\t" << c.id << '\t' << c.side << '\t' << c.from << '\t' << c.to;
        for (double v : c.cargo) o << '\t' << num(v);
        o << '\t' << static_cast<int>(c.state) << '\t' << c.edgeIndex << '\t' << num(c.edgeProgress) << '\t' << num(c.departTime) << '\t'
          << num(c.travelled) << '\t' << (c.blockedReported ? 1 : 0) << '\t' << num(c.route.time) << '\t' << joinInts(c.route.nodes)
          << '\t' << joinInts(c.route.edges) << '\t' << c.gone << '\t' << num(c.haltUntil);
        for (double v : c.struck) o << '\t' << num(v);
        o << '\n';
    }
    for (auto& r : repairs_)
        o << "RIPARAZIONE\t" << r.bridge << '\t' << static_cast<int>(r.from) << '\t' << num(r.doneAt) << '\n';
    return o.str();
}

bool Logistics::deserialize(const std::string& text) {
    std::vector<Depot> depots = depots_;
    std::vector<Convoy> convoys;
    std::vector<Repair> repairs;
    SideStats stats[2];
    double activity[2] = {1, 1};
    uint64_t rngState[4] = {};
    int nextId = 1;
    bool dirty = false, header = false, rngSeen = false;
    size_t depotsSeen = 0;
    const int nNodes = static_cast<int>(net_.nodes().size()), nEdges = static_cast<int>(net_.edges().size());
    const int nDepots = static_cast<int>(depots.size());

    std::istringstream in(text);
    std::string line;
    try {
        while (std::getline(in, line)) {
            const auto f = splitFields(line, '\t');
            if (f.empty()) continue;
            if (f[0] == "LOGISTICA") {
                if (f.size() < 6 || f[1] != "1") return false;
                nextId = std::stoi(f[2]);
                dirty = f[3] == "1";
                activity[0] = std::stod(f[4]);
                activity[1] = std::stod(f[5]);
                header = true;
            } else if (f[0] == "CASUALE") {
                if (f.size() < 5) return false;
                for (int i = 0; i < 4; ++i) rngState[i] = std::stoull(f[1 + i]);
                rngSeen = true;
            } else if (f[0] == "BILANCIO") {
                if (f.size() < 6 || f[1].empty()) return false;
                SideStats& s = stats[sideIndex(f[1][0])];
                s.departed = std::stoi(f[2]);
                s.arrived = std::stoi(f[3]);
                s.lost = std::stoi(f[4]);
                s.travelTime = std::stod(f[5]);
            } else if (f[0] == "DEPOSITO") {
                if (f.size() < 17) return false;
                Depot* d = nullptr;
                for (auto& x : depots)
                    if (x.name == f[1]) d = &x;
                if (!d) return false;
                for (int r = 0; r < kResources; ++r) {
                    d->stock[r] = std::stod(f[2 + r]);
                    d->critical[r] = f[7 + r] == "1";
                }
                d->orderPending = f[12] == "1";
                d->orderTime = std::stod(f[13]);
                d->blocked = f[14] == "1";
                d->blockedReported = f[15] == "1";
                d->nextResupply = std::stod(f[16]);
                ++depotsSeen;
            } else if (f[0] == "CONVOGLIO") {
                if (f.size() < 19 || f[2].empty()) return false;
                Convoy c;
                c.id = std::stoi(f[1]);
                c.side = f[2][0];
                c.from = std::stoi(f[3]);
                c.to = std::stoi(f[4]);
                if (c.from < 0 || c.to < 0 || c.from >= nDepots || c.to >= nDepots) return false;
                for (int r = 0; r < kResources; ++r) c.cargo[r] = std::stod(f[5 + r]);
                const int state = std::stoi(f[10]);
                if (state < 0 || state > 1) return false;
                c.state = static_cast<ConvoyState>(state);
                c.edgeIndex = std::stoi(f[11]);
                c.edgeProgress = std::stod(f[12]);
                c.departTime = std::stod(f[13]);
                c.travelled = std::stod(f[14]);
                c.blockedReported = f[15] == "1";
                c.route.time = std::stod(f[16]);
                c.route.nodes = parseInts(f[17]);
                c.route.edges = parseInts(f[18]);
                if (f.size() >= 21 + kResources) {   // colpi subiti (assenti nei salvataggi più vecchi)
                    c.gone = static_cast<unsigned>(std::stoul(f[19]));
                    c.haltUntil = std::stod(f[20]);
                    for (int r = 0; r < kResources; ++r) c.struck[r] = std::stod(f[21 + r]);
                }
                if (c.route.nodes.size() != c.route.edges.size() + 1) return false;
                if (c.edgeIndex < 0 || c.edgeIndex > static_cast<int>(c.route.edges.size())) return false;
                for (int v : c.route.nodes)
                    if (v < 0 || v >= nNodes) return false;
                c.route.ok = true;
                c.route.length = 0;
                for (int e : c.route.edges) {
                    if (e < 0 || e >= nEdges) return false;
                    c.route.length += net_.edges()[e].length;
                }
                updatePosition(c);
                convoys.push_back(std::move(c));
            } else if (f[0] == "RIPARAZIONE") {
                if (f.size() < 4) return false;
                Repair r;
                r.bridge = std::stoi(f[1]);
                const int from = std::stoi(f[2]);
                if (r.bridge < 0 || r.bridge >= static_cast<int>(net_.bridges().size()) || from < 1 || from > 2) return false;
                r.from = static_cast<BridgeState>(from);
                r.doneAt = std::stod(f[3]);
                repairs.push_back(r);
            }
        }
    } catch (const std::exception&) {
        return false;
    }
    if (!header || !rngSeen || depotsSeen != depots.size()) return false;
    depots_ = std::move(depots);
    convoys_ = std::move(convoys);
    repairs_ = std::move(repairs);
    stats_[0] = stats[0];
    stats_[1] = stats[1];
    activity_[0] = std::clamp(activity[0], 0.0, 3.0);
    activity_[1] = std::clamp(activity[1], 0.0, 3.0);
    for (int i = 0; i < 4; ++i) rng_.setState(i, rngState[i]);
    nextId_ = nextId;
    routesDirty_ = dirty;
    return true;
}

}  // namespace mel::world
