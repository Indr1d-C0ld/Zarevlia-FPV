// Rete del mondo: caricamento dei dati, lato del fronte, percorsi.
#include "mel/world/network.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>
#include <sstream>
#include "mel/world/text.hpp"

namespace mel::world {

const char* bridgeStateName(BridgeState s) {
    switch (s) {
    case BridgeState::Intatto: return "intatto";
    case BridgeState::Danneggiato: return "danneggiato";
    default: return "distrutto";
    }
}

namespace {
BridgeState parseState(const std::string& s) {
    if (s == "danneggiato") return BridgeState::Danneggiato;
    if (s == "distrutto") return BridgeState::Distrutto;
    return BridgeState::Intatto;
}
}  // namespace

bool Network::load(const std::string& dir) {
    nodes_.clear(); edges_.clear(); bridges_.clear(); places_.clear(); front_.clear(); adj_.clear();
    try {
        for (auto& r : readCsv(dir + "/nodi.csv")) {
            if (r.size() < 4) return false;
            nodes_.push_back({std::stod(r[1]), std::stod(r[2]), r[3] == "ferrovia"});
        }
        for (auto& r : readCsv(dir + "/archi.csv")) {
            if (r.size() < 5) return false;
            Edge e;
            e.a = std::stoi(r[0]); e.b = std::stoi(r[1]); e.length = std::stod(r[2]);
            e.type = r[3] == "ferrovia" ? RoadType::Ferrovia : r[3] == "principale" ? RoadType::Principale : RoadType::Secondaria;
            e.bridge = std::stoi(r[4]);
            if (e.a < 0 || e.b < 0 || e.a >= static_cast<int>(nodes_.size()) || e.b >= static_cast<int>(nodes_.size())) return false;
            edges_.push_back(e);
        }
        for (auto& r : readCsv(dir + "/ponti.csv")) {
            if (r.size() < 6) return false;
            bridges_.push_back({std::stod(r[1]), std::stod(r[2]), r[3] == "ferrovia", parseState(r[4]), r[5] == "1"});
        }
        for (auto& r : readCsv(dir + "/localita.csv")) {
            if (r.size() < 11) return false;
            Place p;
            p.name = r[0]; p.x = std::stod(r[1]); p.y = std::stod(r[2]); p.type = r[3]; p.side = r[4].empty() ? 'F' : r[4][0];
            p.node = std::stoi(r[5]); p.railNode = std::stoi(r[6]);
            p.housesIntact = std::stoi(r[7]); p.housesDamaged = std::stoi(r[8]); p.housesCollapsed = std::stoi(r[9]);
            p.blocks = std::stoi(r[10]);
            if (r.size() > 11) p.note = r[11];
            places_.push_back(p);
        }
        for (auto& r : readCsv(dir + "/fronte.csv")) {
            if (r.size() < 2) return false;
            front_.emplace_back(std::stod(r[0]), std::stod(r[1]));
        }
    } catch (const std::exception&) {
        return false;
    }
    for (auto& e : edges_)
        if (e.bridge >= static_cast<int>(bridges_.size())) return false;
    front0_ = front_;
    adj_.assign(nodes_.size(), {});
    for (int i = 0; i < static_cast<int>(edges_.size()); ++i) {
        adj_[edges_[i].a].push_back(i);
        adj_[edges_[i].b].push_back(i);
    }
    return !nodes_.empty() && !edges_.empty() && !places_.empty() && front_.size() >= 2;
}

int Network::findPlace(const std::string& name) const {
    for (int i = 0; i < static_cast<int>(places_.size()); ++i)
        if (places_[i].name == name) return i;
    return -1;
}

int Network::nearestNode(double x, double y, bool rail) const {
    int best = -1;
    double bd = std::numeric_limits<double>::max();
    for (int i = 0; i < static_cast<int>(nodes_.size()); ++i) {
        if (nodes_[i].rail != rail) continue;
        const double d = std::hypot(nodes_[i].x - x, nodes_[i].y - y);
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}

// Distanza dal tratto più vicino della linea; il segno viene dal prodotto vettoriale con quel tratto: percorrendo la
// linea nell'ordine dei dati (da nord verso sud e poi verso est) l'Unione sta a sinistra.
double Network::signedFrontDistance(double x, double y, char side) const {
    double bd = std::numeric_limits<double>::max(), bc = 0;
    for (size_t i = 0; i + 1 < front_.size(); ++i) {
        const double ax = front_[i].first, ay = front_[i].second;
        const double dx = front_[i + 1].first - ax, dy = front_[i + 1].second - ay;
        const double t = std::clamp(((x - ax) * dx + (y - ay) * dy) / std::max(dx * dx + dy * dy, 1e-9), 0.0, 1.0);
        const double d = std::hypot(x - (ax + t * dx), y - (ay + t * dy));
        if (d < bd) { bd = d; bc = dx * (y - ay) - dy * (x - ax); }
    }
    const bool onUnion = bc > 0;
    return (onUnion == (side == 'U')) ? bd : -bd;
}
double Network::frontDistance(double x, double y) const { return std::fabs(signedFrontDistance(x, y, 'U')); }
char Network::sideOf(double x, double y) const { return signedFrontDistance(x, y, 'U') > 0 ? 'U' : 'K'; }

bool Network::setFront(const std::vector<std::pair<double, double>>& line) {
    if (line.size() < 2) return false;
    front_ = line;
    return true;
}

void Network::setBridgeState(int bridge, BridgeState s) {
    if (bridge >= 0 && bridge < static_cast<int>(bridges_.size())) bridges_[bridge].state = s;
}

double Network::edgeSpeed(int edge, const RouteOptions& o) const {
    const Edge& e = edges_[edge];
    double v = 0;
    switch (e.type) {
    case RoadType::Principale: v = 60 / 3.6 * (1 - 0.15 * o.mud); break;   // asfalto: il fango pesa poco
    case RoadType::Secondaria: v = 40 / 3.6 * (1 - 0.60 * o.mud); break;   // sterrate e strade di campagna
    case RoadType::Ferrovia: v = 50 / 3.6; break;
    }
    if (o.night && e.type != RoadType::Ferrovia) v *= 0.7;                  // luci oscurate
    if (e.bridge >= 0) {
        const BridgeState s = bridges_[e.bridge].state;
        if (s == BridgeState::Distrutto) return 0;
        if (s == BridgeState::Danneggiato) v = std::min(v, 10 / 3.6);       // a passo d'uomo, un mezzo alla volta
    }
    return v;
}

Route Network::route(int from, int to, const RouteOptions& o) const {
    Route r;
    const int n = static_cast<int>(nodes_.size());
    if (from < 0 || to < 0 || from >= n || to >= n) return r;
    std::vector<double> cost(n, std::numeric_limits<double>::max());
    std::vector<int> via(n, -1);
    using Item = std::pair<double, int>;
    std::priority_queue<Item, std::vector<Item>, std::greater<Item>> q;
    cost[from] = 0;
    q.push({0, from});
    std::vector<signed char> allowed(n, -1);   // −1 non ancora calcolato
    auto ok = [&](int i) {
        if (o.side == 0 || i == from || i == to) return true;
        if (allowed[i] < 0) allowed[i] = signedFrontDistance(nodes_[i].x, nodes_[i].y, o.side) >= o.frontMargin;
        return allowed[i] == 1;
    };
    while (!q.empty()) {
        const auto [c, u] = q.top();
        q.pop();
        if (c > cost[u]) continue;
        if (u == to) break;
        for (int ei : adj_[u]) {
            const Edge& e = edges_[ei];
            if ((e.type == RoadType::Ferrovia) != o.rail) continue;
            const int v = e.a == u ? e.b : e.a;
            if (!ok(v)) continue;
            const double sp = edgeSpeed(ei, o);
            if (sp <= 0) continue;
            const double nc = c + e.length / sp;
            if (nc < cost[v]) { cost[v] = nc; via[v] = ei; q.push({nc, v}); }
        }
    }
    if (cost[to] == std::numeric_limits<double>::max()) return r;
    r.ok = true;
    r.time = cost[to];
    for (int u = to; u != from;) {
        const Edge& e = edges_[via[u]];
        r.edges.push_back(via[u]);
        r.nodes.push_back(u);
        r.length += e.length;
        u = e.a == u ? e.b : e.a;
    }
    r.nodes.push_back(from);
    std::reverse(r.nodes.begin(), r.nodes.end());
    std::reverse(r.edges.begin(), r.edges.end());
    return r;
}

void Network::pointAlong(const Route& r, double distance, double& x, double& y) const {
    if (r.nodes.empty()) { x = y = 0; return; }
    for (size_t i = 0; i < r.edges.size(); ++i) {
        const double L = edges_[r.edges[i]].length;
        if (distance <= L || i + 1 == r.edges.size()) {
            const double t = L > 0 ? std::clamp(distance / L, 0.0, 1.0) : 0;
            const Node& a = nodes_[r.nodes[i]];
            const Node& b = nodes_[r.nodes[i + 1]];
            x = a.x + (b.x - a.x) * t;
            y = a.y + (b.y - a.y) * t;
            return;
        }
        distance -= L;
    }
    x = nodes_[r.nodes.back()].x;
    y = nodes_[r.nodes.back()].y;
}

std::string Network::serialize() const {
    std::ostringstream o;
    for (size_t i = 0; i < bridges_.size(); ++i) o << "PONTE\t" << i << '\t' << static_cast<int>(bridges_[i].state) << '\n';
    for (auto& p : front_) o << "FRONTE\t" << num(p.first) << '\t' << num(p.second) << '\n';
    return o.str();
}

bool Network::deserialize(const std::string& text) {
    std::istringstream in(text);
    std::string line;
    try {
        std::vector<std::pair<double, double>> fr;
        while (std::getline(in, line)) {
            const auto f = splitFields(line, '\t');
            if (f.size() >= 3 && f[0] == "FRONTE") { fr.emplace_back(std::stod(f[1]), std::stod(f[2])); continue; }
            if (f.size() < 3 || f[0] != "PONTE") continue;
            const int i = std::stoi(f[1]), s = std::stoi(f[2]);
            if (i < 0 || i >= static_cast<int>(bridges_.size()) || s < 0 || s > 2) return false;
            bridges_[i].state = static_cast<BridgeState>(s);
        }
        if (fr.size() >= 2) front_ = fr;
    } catch (const std::exception&) {
        return false;
    }
    return true;
}

}  // namespace mel::world
