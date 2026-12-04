// Rete: caricamento, lato del fronte, percorsi, ponti.
#include "mel/world/network.hpp"
#include "test.hpp"
using namespace mel::world;

static Network loaded() {
    Network n;
    CHECK(n.load(MEL_WORLD_DATA));
    return n;
}

TEST(rete_caricamento) {
    Network n = loaded();
    CHECK(n.nodes().size() > 800);
    CHECK(n.edges().size() > 800);
    CHECK(n.bridges().size() == 5);
    CHECK(n.places().size() == 18);
    CHECK(n.findPlace("Hesmovo") >= 0);
    CHECK(n.findPlace("Nessuno") == -1);
}

TEST(rete_lato_del_fronte) {
    Network n = loaded();
    int wrong = 0;
    for (auto& p : n.places()) {
        if (p.side == 'F') continue;
        if (n.sideOf(p.x, p.y) != p.side) { ++wrong; REPORT("%s dal lato sbagliato\n", p.name.c_str()); }
    }
    CHECK(wrong == 0);
    const Place& r = n.places()[n.findPlace("Ryzhanyne")];
    CHECK(n.frontDistance(r.x, r.y) < 300);   // sulla linea
    const Place& h = n.places()[n.findPlace("Hesmovo")];
    CHECK(n.signedFrontDistance(h.x, h.y, 'U') > 5000);
    CHECK(n.signedFrontDistance(h.x, h.y, 'K') < -5000);
}

TEST(rete_percorsi) {
    Network n = loaded();
    const int hes = n.places()[n.findPlace("Hesmovo")].node, kos = n.places()[n.findPlace("Kosogino")].node;
    RouteOptions o;
    o.side = 'U';
    const Route r = n.route(hes, kos, o);
    CHECK(r.ok);
    CHECK(r.nodes.size() == r.edges.size() + 1);
    CHECK_RANGE(r.length, 8000, 30000);
    REPORT("Hesmovo → Kosogino: %.1f km in %.0f min\n", r.length / 1000, r.time / 60);
    // Fango e notte rallentano.
    RouteOptions slow = o;
    slow.mud = 1; slow.night = true;
    CHECK(n.route(hes, kos, slow).time > r.time * 1.2);
    // Punto lungo il percorso: agli estremi coincide con i nodi.
    double x, y;
    n.pointAlong(r, 0, x, y);
    CHECK_NEAR(x, n.nodes()[hes].x, 0.01);
    n.pointAlong(r, r.length + 10, x, y);
    CHECK_NEAR(y, n.nodes()[kos].y, 0.01);
    // Ferrovia: Hesmovo → Torvinsk in treno.
    RouteOptions rail;
    rail.rail = true;
    const Route t = n.route(n.places()[n.findPlace("Hesmovo")].railNode, n.places()[n.findPlace("Torvinsk")].railNode, rail);
    CHECK(t.ok);
}

TEST(rete_ponte_sud_di_kozharets) {
    Network n = loaded();
    const int lav = n.places()[n.findPlace("Lavryshopil")].node, koz = n.places()[n.findPlace("Kozharets")].node;
    RouteOptions o;
    o.side = 'K';
    const Route r = n.route(lav, koz, o);
    CHECK(r.ok);
    bool viaBridge1 = false;
    for (int e : r.edges) viaBridge1 |= n.edges()[e].bridge == 1;
    CHECK(viaBridge1);
    n.setBridgeState(1, BridgeState::Danneggiato);
    const Route d = n.route(lav, koz, o);
    CHECK(d.ok);
    CHECK(d.time > r.time);
    n.setBridgeState(1, BridgeState::Distrutto);
    CHECK(!n.route(lav, koz, o).ok);   // la testa di ponte è tagliata fuori
    const std::string saved = n.serialize();
    Network m = loaded();
    CHECK(m.deserialize(saved));
    CHECK(m.bridges()[1].state == BridgeState::Distrutto);
}

TEST(rete_fronte_dinamico) {
    Network n = loaded();
    const Place& y = n.places()[n.findPlace("Yavalivtsi")];
    CHECK(n.sideOf(y.x, y.y) == 'U');
    // La linea si sposta di 3 km verso est: Yavalivtsi passa dall'altra parte.
    auto line = n.front();
    for (auto& p : line) p.first += 3000;
    CHECK(n.setFront(line));
    CHECK(n.sideOf(y.x, y.y) == 'K');
    CHECK(!n.setFront({{0, 0}}));
    Network m = loaded();
    CHECK(m.deserialize(n.serialize()));
    CHECK(m.sideOf(y.x, y.y) == 'K');
    CHECK(m.originalFront() != m.front());
}
