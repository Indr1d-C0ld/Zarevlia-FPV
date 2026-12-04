// Villaggi e vita civile: popolazione, attività nei campi, mercati, viaggi civili e pattuglie MOI (design/08 §4).
#include "mel/world/settlements.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>
#include "mel/world/text.hpp"

namespace mel::world {

const char* activityName(Activity a) {
    switch (a) {
    case Activity::Deserto: return "deserto";
    case Activity::Notte: return "notte";
    case Activity::Paese: return "vita di paese";
    case Activity::Riparo: return "al riparo";
    case Activity::Mercato: return "mercato";
    case Activity::Semina: return "semina";
    case Activity::Mietitura: return "mietitura";
    case Activity::Raccolta: return "raccolta";
    case Activity::Aratura: return "aratura";
    default: return "lavori nei campi";
    }
}

const char* pawnKindName(PawnKind k) {
    switch (k) {
    case PawnKind::Auto: return "auto";
    case PawnKind::Trattore: return "trattore";
    case PawnKind::Autobus: return "autobus";
    default: return "MOI";
    }
}

const char* pawnTaskName(PawnTask t) {
    switch (t) {
    case PawnTask::Pendolare: return "pendolare";
    case PawnTask::Commissione: return "commissione";
    case PawnTask::Mercato: return "mercato";
    case PawnTask::Campi: return "campi";
    case PawnTask::Linea: return "linea";
    default: return "pattuglia";
    }
}

namespace {

// Quota di abitanti rimasti secondo la distanza dal fronte (m).
double stayFraction(double d) {
    if (d < 2000) return 0.05;
    if (d < 6000) return 0.30 + 0.40 * (d - 2000) / 4000;
    return 0.95;
}

// Lavoro nei campi per mese (1–12): semina in aprile e maggio, mietitura a luglio, raccolta a settembre e ottobre,
// aratura a ottobre e novembre; d'inverno quasi nulla.
constexpr double kMonthWork[13] = {0, 0.03, 0.03, 0.15, 0.80, 0.80, 0.35, 1.00, 0.50, 0.90, 0.90, 0.50, 0.03};
// Alba e tramonto approssimati (ora locale, 48,5° N) per i sotto-passi intermedi dei salti lunghi.
constexpr double kSunrise[13] = {0, 7.5, 6.8, 6.0, 6.0, 5.2, 4.8, 5.0, 5.7, 6.4, 7.1, 6.9, 7.5};
constexpr double kSunset[13] = {0, 16.3, 17.2, 18.0, 19.8, 20.5, 21.0, 20.8, 20.1, 19.0, 18.0, 16.2, 15.9};
// Corse degli autobus: partenza dalla città di riferimento (ora locale).
constexpr double kBusHours[4] = {6.5, 10.5, 14.5, 18.0};

int clampMonth(int m) { return std::clamp(m, 1, 12); }

// Contesto di un sotto-passo che finisce "back" secondi prima di c: ora, giorno e giorno della settimana all'indietro;
// il meteo resta quello di c e la luce viene dalla tabella.
CivilContext contextBefore(const CivilContext& c, double back) {
    if (back < 1) return c;
    CivilContext k = c;
    k.time = c.time - back;
    k.hour = c.hour - back / 3600;
    while (k.hour < 0) {
        k.hour += 24;
        --k.day;
        k.weekday = (k.weekday + 6) % 7;
    }
    const int m = clampMonth(k.month);
    k.daylight = k.hour >= kSunrise[m] && k.hour < kSunset[m];
    return k;
}

struct KindSpeed { double factor, cap; };
KindSpeed kindSpeed(PawnKind k) {
    switch (k) {
    case PawnKind::Trattore: return {0.6, 25 / 3.6};
    case PawnKind::Autobus: return {0.85, 1e9};
    case PawnKind::Moi: return {0.9, 1e9};
    default: return {1.0, 1e9};
    }
}

std::string joinInts(const std::vector<int>& v) {
    if (v.empty()) return "-";
    std::string s;
    for (size_t i = 0; i < v.size(); ++i) {
        if (i) s += ',';
        s += std::to_string(v[i]);
    }
    return s;
}

std::vector<int> parseInts(const std::string& s) {
    std::vector<int> v;
    if (s == "-" || s.empty()) return v;
    for (auto& f : splitFields(s, ',')) v.push_back(std::stoi(f));
    return v;
}

}  // namespace

Settlements::Settlements(const Network& net, uint64_t seed) : net_(net), seed_(seed), rng_(seed) {}

void Settlements::init() {
    rng_.reseed(seed_);
    nextId_ = 1;
    villages_.clear();
    pawns_.clear();
    contested_.clear();
    cache_.clear();
    const auto& places = net_.places();
    const auto& nodes = net_.nodes();
    for (int i = 0; i < static_cast<int>(places.size()); ++i) {
        const Place& p = places[i];
        Village v;
        v.place = i;
        v.side = p.side == 'U' || p.side == 'K' ? p.side : net_.sideOf(p.x, p.y);
        v.city = p.type == "citta";
        v.frontDistance = net_.frontDistance(p.x, p.y);
        if (p.type != "base") {
            v.residents = 3 * p.housesIntact + p.housesDamaged + 60 * p.blocks;
            const double stay = p.note == "abbandonato" ? 0.0 : stayFraction(v.frontDistance);
            v.present = static_cast<int>(std::lround(v.residents * stay));
            v.displaced = v.residents - v.present;
            // Campi: nodi stradali a 1,2–4,5 km, dal proprio lato e ad almeno 1 km dalla linea, lontani dagli altri
            // abitati; se ne tengono fino a sei, distribuiti.
            if (p.node >= 0 && p.node < static_cast<int>(nodes.size())) {
                std::vector<int> cand;
                for (int n = 0; n < static_cast<int>(nodes.size()); ++n) {
                    if (nodes[n].rail) continue;
                    const double d = std::hypot(nodes[n].x - nodes[p.node].x, nodes[n].y - nodes[p.node].y);
                    if (d < 1200 || d > 4500) continue;
                    if (net_.signedFrontDistance(nodes[n].x, nodes[n].y, v.side) < 1000) continue;
                    bool nearOther = false;
                    for (auto& q : places) nearOther |= &q != &p && std::hypot(nodes[n].x - q.x, nodes[n].y - q.y) < 800;
                    if (!nearOther) cand.push_back(n);
                }
                const size_t want = std::min<size_t>(6, cand.size());
                for (size_t j = 0; j < want; ++j) v.fieldNodes.push_back(cand[j * cand.size() / want]);
            }
        }
        if (p.side == 'F' && p.node >= 0) contested_.push_back(i);
        villages_.push_back(std::move(v));
    }
    derive();
    // Pattuglie MOI: ferme in due località contese diverse, pronte a partire al primo mattino.
    const int patrols = std::min<int>(kPatrols, static_cast<int>(contested_.size()));
    for (int i = 0; i < patrols; ++i) {
        const int place = contested_[static_cast<size_t>(i) * contested_.size() / static_cast<size_t>(patrols)];
        Pawn p;
        p.id = nextId_++;
        p.kind = PawnKind::Moi;
        p.task = PawnTask::Pattuglia;
        p.phase = PawnPhase::Sosta;
        p.home = p.dest = place;
        p.fromNode = p.toNode = places[place].node;
        p.side = 'N';
        p.x = nodes[p.fromNode].x;
        p.y = nodes[p.fromNode].y;
        pawns_.push_back(std::move(p));
    }
    initialized_ = true;
}

// Ciò che discende dai presenti: isolamento, località di riferimento, quote di pedine, linee d'autobus.
void Settlements::derive() {
    const auto& places = net_.places();
    const auto& nodes = net_.nodes();
    for (auto& v : villages_) {
        const Place& p = places[v.place];
        const bool nodeOk = p.node >= 0 && p.node < static_cast<int>(nodes.size()) &&
                            net_.sideOf(nodes[p.node].x, nodes[p.node].y) == v.side;
        v.isolated = p.type == "base" || v.present <= 0 || !nodeOk;
    }
    // Riferimento per lato: la città con più presenti; se il lato non ha città abitate, il villaggio più popolato.
    for (char side : {'U', 'K'}) {
        int best = -1;
        for (int pass = 0; pass < 2 && best < 0; ++pass)
            for (auto& v : villages_) {
                if (v.side != side || v.isolated || (pass == 0 && !v.city)) continue;
                if (best < 0 || v.present > villages_[best].present) best = v.place;
            }
        for (auto& v : villages_)
            if (v.side == side) v.center = (!v.isolated && best != v.place) ? best : -1;
    }
    for (auto& v : villages_) {
        v.commuterQuota = v.tractorQuota = 0;
        v.busLine = false;
        if (v.isolated) continue;
        if (v.center >= 0) v.commuterQuota = std::min(12, static_cast<int>(std::lround(v.present / 60.0)));
        if (v.present >= 10 && !v.fieldNodes.empty())
            v.tractorQuota = std::clamp(static_cast<int>(std::lround(v.present / 80.0)), 1, 8);
        v.busLine = v.center >= 0 && villages_[v.center].city && v.present >= 30;
    }
}

int Settlements::totalResidents() const {
    int n = 0;
    for (auto& v : villages_) n += v.residents;
    return n;
}
int Settlements::totalPresent() const {
    int n = 0;
    for (auto& v : villages_) n += v.present;
    return n;
}
int Settlements::totalDisplaced() const {
    int n = 0;
    for (auto& v : villages_) n += v.displaced;
    return n;
}
int Settlements::count(PawnKind k) const {
    int n = 0;
    for (auto& p : pawns_) n += p.kind == k;
    return n;
}
int Settlements::moving(PawnKind k) const {
    int n = 0;
    for (auto& p : pawns_) n += p.kind == k && p.moving;
    return n;
}
int Settlements::movingCivilians() const {
    int n = 0;
    for (auto& p : pawns_) n += p.kind != PawnKind::Moi && p.moving;
    return n;
}

// Mercato due volte la settimana, in giorni diversi da città a città: la prima mercoledì e sabato, la seconda
// martedì e venerdì, e così via.
bool Settlements::marketDay(int place, int weekday) const {
    if (place < 0 || place >= static_cast<int>(villages_.size())) return false;
    const Village& v = villages_[place];
    if (!v.city || v.present <= 0) return false;
    int order = 0;
    for (int i = 0; i < place; ++i) order += villages_[i].city;
    const int first = (2 + 6 * order) % 7;
    return weekday == first || weekday == (first + 3) % 7;
}

void Settlements::step(const CivilContext& c, double dt, EventLog& log) {
    if (!initialized_) init();
    if (!(dt > 0)) return;
    const int n = std::max(1, static_cast<int>(std::ceil(dt / kDecisionStep - 1e-9)));
    const double h = dt / n;
    for (int i = 0; i < n; ++i) substep(contextBefore(c, dt - (i + 1) * h), h, log);
}

void Settlements::substep(const CivilContext& k, double h, EventLog& log) {
    // 1. Movimento col tempo reale del sotto-passo; gli arrivi aprono le soste.
    for (auto& p : pawns_)
        if (p.phase == PawnPhase::Andata || p.phase == PawnPhase::Ritorno) advance(p, h, k, log);
    // 2. Villaggi: attività, mercati.
    for (auto& v : villages_) updateVillage(v, k, log);
    // 3. Soste finite: si rientra (i trattori anche quando il lavoro nei campi si ferma).
    for (auto& p : pawns_) {
        if (p.kind == PawnKind::Moi || p.phase != PawnPhase::Sosta) continue;
        const bool stop = p.task == PawnTask::Campi && villages_[p.home].fieldLevel < 0.1;
        if (p.timer > k.time && !stop) continue;
        p.phase = PawnPhase::Ritorno;
        if (!startLeg(p, p.toNode, p.fromNode, k)) {   // strada interrotta: si aspetta
            p.phase = PawnPhase::Sosta;
            p.moving = false;
            p.timer = k.time + 1800;
        }
    }
    // 4. Nuove partenze e pattuglie.
    decideDepartures(k, h);
    decidePatrols(k);
    // 5. Le pedine rientrate spariscono.
    std::erase_if(pawns_, [](const Pawn& p) { return p.phase == PawnPhase::Arrivata; });
}

void Settlements::updateVillage(Village& v, const CivilContext& k, EventLog& log) {
    if (k.day != v.bookDay) {
        v.bookDay = k.day;
        v.sentCommuters = v.sentMarket = v.busNext = 0;
    }
    const int m = clampMonth(k.month);
    const bool harvest = m == 7 || m == 9 || m == 10;
    double level = 0;
    if (v.present > 0 && k.daylight) {
        level = kMonthWork[m];
        const double hr = k.hour;
        double hf = 1;
        if (hr < 6) hf = 0.3;
        else if (hr < 7) hf = 0.7;
        else if (hr >= 12 && hr < 13) hf = 0.7;
        else if (hr >= 20.5) hf = 0.3;
        else if (hr >= 19) hf = harvest ? 1.0 : 0.6;
        level *= hf;
        // Pioggia forte: niente lavoro; fango alto: ridotto; neve e gelo: quasi nulla.
        level *= k.precipitationMmH >= 2.5 ? 0.0 : 1 - 0.8 * std::max(0.0, k.precipitationMmH) / 2.5;
        level *= 1 - 0.8 * std::clamp((k.mud - 0.3) / 0.6, 0.0, 1.0);
        if (k.snowDepthCm > 2) level *= 0.1;
        if (k.temperatureC < -3) level *= 0.3;
        if (k.weekday == 6) level *= harvest ? 0.8 : 0.5;
        // Vicino alla linea i campi si lavorano poco.
        level *= v.frontDistance < 2000 ? 0.25 : std::min(1.0, 0.5 + 0.5 * (v.frontDistance - 2000) / 4000);
    }
    v.fieldLevel = std::clamp(level, 0.0, 1.0);

    const bool open = marketDay(v.place, k.weekday) && k.hour >= kMarketOpen && k.hour < kMarketClose;
    if (open && !v.marketOpen)
        log.add(k.time, "civili.mercato", net_.places()[v.place].name, v.present,
                "Mercato aperto a " + net_.places()[v.place].name);
    v.marketOpen = open;

    if (v.present <= 0) v.activity = Activity::Deserto;
    else if (k.hour < 5.5 || k.hour >= 22) v.activity = Activity::Notte;
    else if (v.marketOpen) v.activity = Activity::Mercato;
    else if (k.precipitationMmH >= 2.5) v.activity = Activity::Riparo;
    else if (v.fieldLevel >= 0.2) {
        if (m == 4 || m == 5) v.activity = Activity::Semina;
        else if (m == 7) v.activity = Activity::Mietitura;
        else if (m == 9) v.activity = Activity::Raccolta;
        else if (m == 10) v.activity = (k.day + v.place) % 2 == 0 ? Activity::Raccolta : Activity::Aratura;
        else if (m == 11) v.activity = Activity::Aratura;
        else v.activity = Activity::Campi;
    } else v.activity = Activity::Paese;
}

const Route& Settlements::cachedRoute(int from, int to, char side, const CivilContext& k) {
    const auto& br = net_.bridges();
    bool same = cacheBridges_.size() == br.size();
    for (size_t i = 0; same && i < br.size(); ++i) same = cacheBridges_[i] == static_cast<int>(br[i].state);
    if (!same || cache_.size() > 4000) {
        cache_.clear();
        cacheBridges_.clear();
        for (auto& b : br) cacheBridges_.push_back(static_cast<int>(b.state));
    }
    const int mudQ = static_cast<int>(std::lround(std::clamp(k.mud, 0.0, 1.0) * 4));
    const auto key = std::make_tuple(from, to, side, !k.daylight, mudQ);
    auto it = cache_.find(key);
    if (it != cache_.end()) return it->second;
    RouteOptions o;
    o.mud = mudQ / 4.0;
    o.night = !k.daylight;
    o.side = side == 'N' ? char(0) : side;
    return cache_.emplace(key, net_.route(from, to, o)).first->second;
}

void Settlements::placePawn(Pawn& p, bool newLeg) {
    const auto& nodes = net_.nodes();
    if (p.route.nodes.empty()) return;
    if (p.leg >= p.route.edges.size()) {
        p.x = nodes[p.route.nodes.back()].x;
        p.y = nodes[p.route.nodes.back()].y;
        return;
    }
    const Node& a = nodes[p.route.nodes[p.leg]];
    const Node& b = nodes[p.route.nodes[p.leg + 1]];
    const double len = net_.edges()[p.route.edges[p.leg]].length;
    const double t = len > 0 ? std::clamp(p.legPos / len, 0.0, 1.0) : 0.0;
    p.x = a.x + (b.x - a.x) * t;
    p.y = a.y + (b.y - a.y) * t;
    if (newLeg) {
        double deg = std::atan2(b.y - a.y, b.x - a.x) * 57.29577951308232;
        if (deg < 0) deg += 360;
        p.headingDeg = deg;
    }
}

bool Settlements::startLeg(Pawn& p, int from, int to, const CivilContext& k) {
    const Route& r = cachedRoute(from, to, p.side, k);
    if (!r.ok) return false;
    p.route = r;
    p.leg = 0;
    p.legPos = 0;
    p.moving = true;
    p.speed = 0;
    placePawn(p, true);
    return true;
}

bool Settlements::spawn(PawnKind kind, PawnTask task, int home, int dest, int fromNode, int toNode, char side,
                        double timer, const CivilContext& k) {
    if (static_cast<int>(pawns_.size()) >= kMaxPawns || fromNode == toNode) return false;
    Pawn p;
    p.kind = kind;
    p.task = task;
    p.phase = PawnPhase::Andata;
    p.home = home;
    p.dest = dest;
    p.fromNode = fromNode;
    p.toNode = toNode;
    p.side = side;
    p.timer = timer;
    if (!startLeg(p, fromNode, toNode, k)) return false;
    p.id = nextId_++;
    pawns_.push_back(std::move(p));
    return true;
}

void Settlements::advance(Pawn& p, double h, const CivilContext& k, EventLog& log) {
    if (p.kind == PawnKind::Moi && !k.daylight) {   // gli osservatori di notte non si muovono
        p.moving = false;
        p.speed = 0;
        return;
    }
    RouteOptions o;
    o.mud = std::clamp(k.mud, 0.0, 1.0);
    o.night = !k.daylight;
    const KindSpeed ks = kindSpeed(p.kind);
    const size_t leg0 = p.leg;
    double rem = h, v = 0;
    while (p.leg < p.route.edges.size()) {
        const int e = p.route.edges[p.leg];
        v = std::min(net_.edgeSpeed(e, o) * ks.factor, ks.cap);
        if (v <= 0) {   // ponte distrutto davanti: si torna indietro
            turnBack(p, k);
            return;
        }
        const double left = net_.edges()[e].length - p.legPos;
        if (left > v * rem) {
            p.legPos += v * rem;
            break;
        }
        rem -= left / v;
        ++p.leg;
        p.legPos = 0;
    }
    if (p.leg >= p.route.edges.size()) {
        arrive(p, k, log);
        return;
    }
    p.moving = true;
    p.speed = v;
    placePawn(p, p.leg != leg0);
}

void Settlements::arrive(Pawn& p, const CivilContext& k, EventLog& log) {
    p.leg = p.route.edges.size();
    p.legPos = 0;
    p.moving = false;
    p.speed = 0;
    placePawn(p, false);
    if (p.kind == PawnKind::Moi) {
        p.phase = PawnPhase::Sosta;
        p.home = p.dest;
        p.fromNode = p.toNode;
        p.timer = k.time + rng_.uniform(40, 120) * 60;
        const std::string& name = net_.places()[p.home].name;
        log.add(k.time, "moi.arrivo", name, p.id, "Pattuglia MOI " + std::to_string(p.id) + " arrivata a " + name);
        return;
    }
    if (p.phase == PawnPhase::Ritorno) {
        p.phase = PawnPhase::Arrivata;
        return;
    }
    p.phase = PawnPhase::Sosta;
    if (p.task == PawnTask::Campi) p.timer = k.time + rng_.uniform(1.5, 4.0) * 3600;   // ore di lavoro
    else p.timer = std::max(p.timer, k.time + 600);
}

// Strada interrotta: la pedina ripercorre all'indietro il tratto già fatto.
void Settlements::turnBack(Pawn& p, const CivilContext& k) {
    Route r;
    r.ok = true;
    const size_t i = std::min(p.leg, p.route.edges.size());
    for (size_t j = i + 1; j-- > 0;) r.nodes.push_back(p.route.nodes[j]);
    for (size_t j = i; j-- > 0;) {
        r.edges.push_back(p.route.edges[j]);
        r.length += net_.edges()[p.route.edges[j]].length;
    }
    p.route = std::move(r);
    p.leg = 0;
    p.legPos = 0;
    p.moving = false;
    p.speed = 0;
    placePawn(p, true);
    if (p.kind == PawnKind::Moi) {
        p.dest = p.home;
        p.toNode = p.fromNode;
    } else if (p.phase == PawnPhase::Andata) {
        p.phase = PawnPhase::Ritorno;
    } else {
        p.phase = PawnPhase::Andata;   // di nuovo alla meta, dove aspetterà
        p.timer = k.time + 3600;
    }
}

void Settlements::decideDepartures(const CivilContext& k, double h) {
    const auto& places = net_.places();
    std::vector<int> tractorsOut(villages_.size(), 0);
    for (auto& p : pawns_)
        if (p.task == PawnTask::Campi && p.phase != PawnPhase::Ritorno) ++tractorsOut[p.home];
    const double hr = k.hour;
    for (auto& v : villages_) {
        if (v.isolated) continue;
        const int node = places[v.place].node;
        // Pendolari: partono fra le 6 e le 8:30 verso la località di riferimento, rientrano fra le 16:30 e le 19.
        if (v.center >= 0 && hr >= 6 && hr < 9) {
            const int cnode = places[v.center].node;
            int quota = v.commuterQuota;
            if (k.weekday == 5) quota = (quota + 1) / 2;
            if (k.weekday == 6) quota = quota / 4;
            const int target = static_cast<int>(std::ceil(quota * std::clamp((hr - 6) / 2.5, 0.0, 1.0)));
            while (v.sentCommuters < target) {
                ++v.sentCommuters;
                const double back = k.time + (rng_.uniform(16.5, 19.0) - hr) * 3600;
                spawn(PawnKind::Auto, PawnTask::Pendolare, v.place, v.center, node, cnode, v.side, back, k);
            }
            // Giorno di mercato in città: qualche auto in più, che rientra a fine mattina.
            if (marketDay(v.center, k.weekday) && hr >= 6.5) {
                const int extra = std::max(1, static_cast<int>(std::lround(v.commuterQuota * 0.4)));
                const int mt = static_cast<int>(std::ceil(extra * std::clamp((hr - 6.5) / 2.0, 0.0, 1.0)));
                while (v.sentMarket < mt) {
                    ++v.sentMarket;
                    const double back = k.time + (rng_.uniform(10.5, 13.5) - hr) * 3600;
                    spawn(PawnKind::Auto, PawnTask::Mercato, v.place, v.center, node, cnode, v.side, back, k);
                }
            }
        }
        // Autobus a orari: dalla città al villaggio, dieci minuti di sosta e ritorno. I villaggi piccoli, e tutti
        // la domenica, hanno solo la prima e l'ultima corsa.
        if (v.busLine) {
            const double offset = 0.25 * (v.place % 4);
            while (v.busNext < 4) {
                const bool skip = (v.present < 150 || k.weekday == 6) && (v.busNext == 1 || v.busNext == 2);
                const double dep = kBusHours[v.busNext] + offset;
                if (!skip && hr < dep) break;
                if (!skip && hr < dep + 1)
                    spawn(PawnKind::Autobus, PawnTask::Linea, v.center, v.place, places[v.center].node, node, v.side, 0, k);
                ++v.busNext;
            }
        }
        // Trattori verso i campi, quanti ne chiede il lavoro del momento.
        const int wanted = static_cast<int>(std::lround(v.tractorQuota * v.fieldLevel));
        const double pGo = 1 - std::exp(-h / 300);
        while (tractorsOut[v.place] < wanted && rng_.uniform() < pGo) {
            const int field = v.fieldNodes[static_cast<size_t>(rng_.index(static_cast<int>(v.fieldNodes.size())))];
            if (!spawn(PawnKind::Trattore, PawnTask::Campi, v.place, -1, node, field, v.side, 0, k)) break;
            ++tractorsOut[v.place];
        }
        // Commissioni e visite: di giorno, poche la sera, rarissime di notte.
        double rate = std::min(3.0, v.present * 0.004);   // viaggi all'ora
        if (hr < 5 || hr >= 22) rate *= 0.04;
        else if (hr < 7 || hr >= 20) rate *= 0.3;
        if (k.precipitationMmH >= 2.5) rate *= 0.5;
        if (rng_.uniform() < 1 - std::exp(-rate * h / 3600)) {
            int dest = v.center;
            if (dest < 0 || rng_.uniform() >= 0.6) {
                std::vector<int> others;
                for (auto& w : villages_)
                    if (w.side == v.side && !w.isolated && w.place != v.place) others.push_back(w.place);
                if (!others.empty()) dest = others[static_cast<size_t>(rng_.index(static_cast<int>(others.size())))];
            }
            if (dest >= 0) {
                const double back = k.time + rng_.uniform(20, 90) * 60;
                spawn(PawnKind::Auto, PawnTask::Commissione, v.place, dest, node, places[dest].node, v.side, back, k);
            }
        }
    }
}

// Pattuglie MOI: di giorno, finita la sosta, ripartono verso un'altra località contesa raggiungibile.
void Settlements::decidePatrols(const CivilContext& k) {
    if (!k.daylight) return;
    const int m = clampMonth(k.month);
    const double lastDeparture = (m >= 11 || m <= 2) ? 13.0 : 15.5;   // per arrivare con la luce
    const auto& places = net_.places();
    for (size_t i = 0; i < pawns_.size(); ++i) {
        Pawn& p = pawns_[i];
        if (p.kind != PawnKind::Moi || p.phase != PawnPhase::Sosta || p.timer > k.time) continue;
        if (k.hour < 8 + (p.id - 1) % 4 || k.hour >= lastDeparture) continue;
        std::vector<int> cand;
        for (int c : contested_) {
            if (c == p.home) continue;
            bool taken = false;   // non dove sta o sta andando l'altra pattuglia
            for (auto& q : pawns_) taken |= q.kind == PawnKind::Moi && q.id != p.id && (q.dest == c || q.home == c);
            if (taken) continue;
            const Route& r = cachedRoute(p.fromNode, places[c].node, 'N', k);
            if (r.ok && !r.edges.empty() && r.time <= 2.5 * 3600) cand.push_back(c);
        }
        if (cand.empty()) {
            p.timer = k.time + 1800;
            continue;
        }
        p.dest = cand[static_cast<size_t>(rng_.index(static_cast<int>(cand.size())))];
        p.toNode = places[p.dest].node;
        p.phase = PawnPhase::Andata;
        if (!startLeg(p, p.fromNode, p.toNode, k)) {
            p.phase = PawnPhase::Sosta;
            p.dest = p.home;
            p.toNode = p.fromNode;
            p.moving = false;
            p.timer = k.time + 1800;
        }
    }
}

std::string Settlements::serialize() const {
    std::ostringstream o;
    o << "CIV\t1\t" << nextId_;
    for (int i = 0; i < 4; ++i) o << '\t' << rng_.state(i);
    o << '\t' << villages_.size() << '\t' << pawns_.size() << '\n';
    for (auto& v : villages_)
        o << "CIV_V\t" << v.place << '\t' << v.residents << '\t' << v.present << '\t' << v.displaced << '\t'
          << num(v.fieldLevel) << '\t' << static_cast<int>(v.activity) << '\t' << (v.marketOpen ? 1 : 0) << '\t'
          << v.bookDay << '\t' << v.sentCommuters << '\t' << v.sentMarket << '\t' << v.busNext << '\n';
    for (auto& p : pawns_)
        o << "CIV_P\t" << p.id << '\t' << static_cast<int>(p.kind) << '\t' << static_cast<int>(p.task) << '\t'
          << static_cast<int>(p.phase) << '\t' << p.home << '\t' << p.dest << '\t' << p.fromNode << '\t' << p.toNode
          << '\t' << p.side << '\t' << (p.moving ? 1 : 0) << '\t' << num(p.x) << '\t' << num(p.y) << '\t'
          << num(p.speed) << '\t' << num(p.headingDeg) << '\t' << num(p.timer) << '\t' << p.leg << '\t'
          << num(p.legPos) << '\t' << (p.route.ok ? 1 : 0) << '\t' << num(p.route.length) << '\t' << num(p.route.time)
          << '\t' << joinInts(p.route.nodes) << '\t' << joinInts(p.route.edges) << '\n';
    return o.str();
}

bool Settlements::deserialize(const std::string& text) {
    if (!initialized_) init();
    const int nPlaces = static_cast<int>(villages_.size());
    const int nNodes = static_cast<int>(net_.nodes().size()), nEdges = static_cast<int>(net_.edges().size());
    std::vector<Village> vs = villages_;
    std::vector<Pawn> ps;
    uint64_t rs[4] = {};
    int nextId = 1;
    size_t wantV = 0, wantP = 0, gotV = 0;
    bool header = false;
    std::istringstream in(text);
    std::string line;
    try {
        while (std::getline(in, line)) {
            const auto f = splitFields(line, '\t');
            if (f[0] == "CIV") {
                if (f.size() < 9 || f[1] != "1") return false;
                nextId = std::stoi(f[2]);
                for (size_t i = 0; i < 4; ++i) rs[i] = std::stoull(f[3 + i]);
                wantV = std::stoul(f[7]);
                wantP = std::stoul(f[8]);
                header = true;
            } else if (f[0] == "CIV_V") {
                if (f.size() < 12) return false;
                const int i = std::stoi(f[1]);
                if (i < 0 || i >= nPlaces) return false;
                Village& v = vs[i];
                v.residents = std::stoi(f[2]);
                v.present = std::stoi(f[3]);
                v.displaced = std::stoi(f[4]);
                v.fieldLevel = std::stod(f[5]);
                const int a = std::stoi(f[6]);
                if (a < 0 || a > static_cast<int>(Activity::Campi)) return false;
                v.activity = static_cast<Activity>(a);
                v.marketOpen = f[7] == "1";
                v.bookDay = std::stoll(f[8]);
                v.sentCommuters = std::stoi(f[9]);
                v.sentMarket = std::stoi(f[10]);
                v.busNext = std::stoi(f[11]);
                ++gotV;
            } else if (f[0] == "CIV_P") {
                if (f.size() < 23) return false;
                Pawn p;
                p.id = std::stoi(f[1]);
                const int kind = std::stoi(f[2]), task = std::stoi(f[3]), phase = std::stoi(f[4]);
                if (kind < 0 || kind > static_cast<int>(PawnKind::Moi) || task < 0 ||
                    task > static_cast<int>(PawnTask::Pattuglia) || phase < 0 || phase > static_cast<int>(PawnPhase::Ritorno))
                    return false;
                p.kind = static_cast<PawnKind>(kind);
                p.task = static_cast<PawnTask>(task);
                p.phase = static_cast<PawnPhase>(phase);
                p.home = std::stoi(f[5]);
                p.dest = std::stoi(f[6]);
                p.fromNode = std::stoi(f[7]);
                p.toNode = std::stoi(f[8]);
                if (p.home < 0 || p.home >= nPlaces || p.dest < -1 || p.dest >= nPlaces || p.fromNode < 0 ||
                    p.fromNode >= nNodes || p.toNode < 0 || p.toNode >= nNodes || f[9].size() != 1)
                    return false;
                p.side = f[9][0];
                p.moving = f[10] == "1";
                p.x = std::stod(f[11]);
                p.y = std::stod(f[12]);
                p.speed = std::stod(f[13]);
                p.headingDeg = std::stod(f[14]);
                p.timer = std::stod(f[15]);
                p.leg = std::stoul(f[16]);
                p.legPos = std::stod(f[17]);
                p.route.ok = f[18] == "1";
                p.route.length = std::stod(f[19]);
                p.route.time = std::stod(f[20]);
                p.route.nodes = parseInts(f[21]);
                p.route.edges = parseInts(f[22]);
                for (int n : p.route.nodes)
                    if (n < 0 || n >= nNodes) return false;
                for (int e : p.route.edges)
                    if (e < 0 || e >= nEdges) return false;
                if (p.leg > p.route.edges.size() ||
                    (!p.route.nodes.empty() && p.route.nodes.size() != p.route.edges.size() + 1) ||
                    (p.route.nodes.empty() && !p.route.edges.empty()))
                    return false;
                ps.push_back(std::move(p));
            }
        }
    } catch (const std::exception&) {
        return false;
    }
    if (!header || gotV != wantV || wantV != villages_.size() || ps.size() != wantP ||
        static_cast<int>(ps.size()) > kMaxPawns)
        return false;
    villages_ = std::move(vs);
    pawns_ = std::move(ps);
    nextId_ = nextId;
    for (int i = 0; i < 4; ++i) rng_.setState(i, rs[i]);
    cache_.clear();
    derive();
    return true;
}

}  // namespace mel::world
