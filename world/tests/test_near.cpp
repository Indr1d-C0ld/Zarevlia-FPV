// Zona vicina: isteresi e chiavi stabili, continuità fra un passo del mondo e l'altro, colonne, attori, persone, costo.
#include "mel/world/near.hpp"
#include <algorithm>
#include <chrono>
#include <map>
#include <set>
#include "test.hpp"
using namespace mel::world;

namespace {

constexpr double kFrame = 1.0 / 60;   // s reali fra due update

double dist(double ax, double ay, double bx, double by) { return std::hypot(bx - ax, by - ay); }

// Distanza di un punto da una spezzata di nodi della rete.
double distToPath(const Network& net, const std::vector<int>& nodes, double x, double y) {
    double best = 1e18;
    for (size_t i = 0; i + 1 < nodes.size(); ++i) {
        const Node& a = net.nodes()[nodes[i]];
        const Node& b = net.nodes()[nodes[i + 1]];
        const double dx = b.x - a.x, dy = b.y - a.y, l2 = dx * dx + dy * dy;
        const double f = l2 > 0 ? std::clamp(((x - a.x) * dx + (y - a.y) * dy) / l2, 0.0, 1.0) : 0.0;
        best = std::min(best, dist(x, y, a.x + dx * f, a.y + dy * f));
    }
    return best;
}

// Misure di continuità fra due update consecutivi.
struct Motion {
    std::map<uint64_t, NearEntity> prev;
    double maxStep = 0;      // m: spostamento massimo in un fotogramma
    double maxRatio = 0;     // spostamento / (velocità nominale × tempo del mondo trascorso)
    double maxExcess = 0;    // m oltre velocità × tempo
    double maxBack = 0;      // m: arretramento massimo rispetto alla direzione di marcia
    double sumAngle = 0, maxAngle = 0;   // gradi fra direzione dichiarata e spostamento
    long samples = 0;

    // Confronta con il fotogramma precedente le entità scelte da "pick". dtW = tempo del mondo trascorso.
    template <class Pick> void frame(const NearZone& z, double dtW, Pick pick) {
        std::map<uint64_t, NearEntity> now;
        for (auto& e : z.entities()) {
            if (!pick(e)) continue;
            now[e.key] = e;
            auto it = prev.find(e.key);
            if (it == prev.end() || !(e.moving && it->second.moving)) continue;
            const NearEntity& p = it->second;
            const double dx = e.x - p.x, dy = e.y - p.y, d = std::hypot(dx, dy);
            const double v = std::max(e.speed, p.speed);
            maxStep = std::max(maxStep, d);
            maxExcess = std::max(maxExcess, d - v * dtW);
            if (v * dtW > 0) maxRatio = std::max(maxRatio, d / (v * dtW));
            // All'indietro rispetto alla direzione di marcia (non mentre il mezzo sta girando: a un'inversione il filtro
            // della direzione impiega mezzo secondo a seguirla).
            const double h = e.headingDeg / 57.29577951308232;
            if (std::fabs(std::fmod(e.headingDeg - p.headingDeg + 540.0, 360.0) - 180.0) < 0.2)
                maxBack = std::max(maxBack, -(dx * std::cos(h) + dy * std::sin(h)));
            if (d > 0.5 * v * dtW && d > 1e-6) {
                const double a = std::fabs(std::fmod(std::atan2(dy, dx) * 57.29577951308232 - e.headingDeg + 540.0, 360.0) - 180.0);
                sumAngle += a;
                maxAngle = std::max(maxAngle, a);
                ++samples;
            }
        }
        prev.swap(now);
    }
    double meanAngle() const { return samples ? sumAngle / static_cast<double>(samples) : 0; }
};

// Fa avanzare il mondo finché c'è un convoglio in viaggio con molta strada davanti. Restituisce l'id o −1.
int findConvoy(World& w, size_t minEdges) {
    for (int k = 0; k < 20 * 1440; ++k) {
        for (auto& c : w.logistics().convoys())
            if (c.state == ConvoyState::InViaggio && c.route.edges.size() >= static_cast<size_t>(c.edgeIndex) + minEdges) return c.id;
        w.advanceWorld(60);
    }
    return -1;
}

const Pawn* pawnById(const World& w, int id) {
    for (auto& p : w.settlements().pawns())
        if (p.id == id) return &p;
    return nullptr;
}

int countKind(const NearZone& z, NearKind k) {
    int n = 0;
    for (auto& e : z.entities()) n += e.kind == k;
    return n;
}

int peopleOf(const NearZone& z, int place) {
    int n = 0;
    for (auto& e : z.entities()) n += e.kind == NearKind::Persona && NearZone::keySource(e.key) == NearSource::Persona && NearZone::keyId(e.key) == place;
    return n;
}

// Tiene il proprio elenco con entered()/left() e controlla che coincida con entities(), con l'isteresi giusta.
struct Ledger {
    std::set<uint64_t> in;
    std::map<uint64_t, int> entries;
    std::map<uint64_t, double> lastDist, leftAt;
    double minReturn = 1e18;   // s del mondo fra un'uscita e il rientro della stessa chiave
    int changes = 0;

    void frame(const World& w, const NearZone& z, double cx, double cy, double slack) {
        const double now = w.calendar().seconds() + w.pendingSeconds();
        for (uint64_t k : z.left()) {
            CHECK(in.erase(k) == 1);
            ++changes;
            leftAt[k] = now;
            // Esce oltre kLeave, oppure perché la fonte non c'è più (arrivata, rientrata in casa, cambiata di stato).
            if (lastDist[k] < NearZone::kLeave - slack) {
                const int id = NearZone::keyId(k);
                bool gone = true;
                if (NearZone::keySource(k) == NearSource::Convoglio) gone = w.logistics().findConvoy(id) == nullptr;
                else if (NearZone::keySource(k) == NearSource::Pedina) gone = pawnById(w, id) == nullptr;
                else if (NearZone::keySource(k) == NearSource::Attore) gone = w.electronic().find(id)->moving != (NearZone::keyIndex(k) == 1);
                CHECK(gone);
            }
        }
        for (uint64_t k : z.entered()) {
            CHECK(in.insert(k).second);
            ++changes;
            ++entries[k];
            const NearEntity* e = z.find(k);
            CHECK(e != nullptr);
            if (e) CHECK(dist(cx, cy, e->x, e->y) < NearZone::kEnter);
            if (leftAt.count(k)) minReturn = std::min(minReturn, now - leftAt[k]);
        }
        CHECK(in.size() == z.entities().size());
        uint64_t before = 0;
        for (auto& e : z.entities()) {
            CHECK(in.count(e.key) == 1);
            CHECK(e.key > before);   // ordinati, senza doppioni
            before = e.key;
            const double d = dist(cx, cy, e.x, e.y);
            CHECK(d <= NearZone::kLeave + 1e-6);
            lastDist[e.key] = d;
        }
    }
    int maxEntries() const {
        int m = 0;
        for (auto& [k, n] : entries) m = std::max(m, n);
        return m;
    }
};

}  // namespace

TEST(near_chiavi_e_colonne) {
    const uint64_t k = NearZone::makeKey(NearSource::Convoglio, 1234, 5);
    CHECK(NearZone::keySource(k) == NearSource::Convoglio);
    CHECK(NearZone::keyId(k) == 1234);
    CHECK(NearZone::keyIndex(k) == 5);
    CHECK(NearZone::makeKey(NearSource::Pedina, 7, 0) < NearZone::makeKey(NearSource::Attore, 1, 0));
    CHECK(std::string(nearKindName(NearKind::Autocisterna)) == "autocisterna");
    CHECK(std::string(nearKindName(NearKind::Persona)) == "persona");
    Convoy c;
    CHECK(NearZone::columnSize(c) == NearZone::kColumnMin);
    CHECK(NearZone::columnTankers(c) == 0);
    c.cargo = {20, 30, 5, 100, 10};   // 58,5 t equivalenti, metà carburante
    CHECK(NearZone::columnSize(c) == 5);
    CHECK_RANGE(NearZone::columnTankers(c), 2, 3);
    c.cargo = Logistics::kConvoyCapacity;
    CHECK(NearZone::columnSize(c) == NearZone::kColumnMax);
    CHECK_RANGE(NearZone::columnTankers(c), 2, 3);
    c.cargo = {0, 80, 0, 0, 0};
    CHECK(NearZone::columnTankers(c) == NearZone::columnSize(c) - 1);
    CHECK(NearZone::hourFactor(2) == 0 && NearZone::hourFactor(23) == 0);
    CHECK_NEAR(NearZone::hourFactor(10), 1, 1e-12);
    // Senza mondo avviato la zona è vuota.
    World w(1);
    NearZone z(w);
    z.update(1000, 1000, kFrame);
    CHECK(z.entities().empty() && z.entered().empty() && z.left().empty());
    CHECK(z.find(k) == nullptr);
}

// Segue una colonna per alcuni minuti alla scala data: continuità, ordine, spaziatura, percorso, direzione.
static void followColumn(double scale, double worldMinutes, uint64_t seed) {
    World w(seed);
    CHECK(w.start(MEL_WORLD_DATA));
    const int id = findConvoy(w, 40);
    CHECK(id > 0);
    if (id <= 0) return;
    w.setTimeScale(scale);
    NearZone z(w);
    const Network& net = w.network();
    Motion m;
    const double dtW = scale * kFrame;
    const long frames = std::lround(worldMinutes * 60 / dtW);
    int full = 0, maxCount = 0, steps = 0;
    double minGap = 1e18, maxGap = 0, maxOff = 0, maxStepErr = 0, lateErr = 0;
    long done = 0;
    for (long f = 0; f < frames; ++f, ++done) {
        const int n = w.advance(kFrame);
        const Convoy* c = w.logistics().findConvoy(id);
        if (!c) break;   // arrivato
        z.update(c->x, c->y, kFrame);
        m.frame(z, dtW, [&](const NearEntity& e) { return NearZone::keySource(e.key) == NearSource::Convoglio && e.sourceId == id; });
        std::vector<const NearEntity*> col;
        for (auto& e : z.entities())
            if (NearZone::keySource(e.key) == NearSource::Convoglio && e.sourceId == id) col.push_back(&e);
        CHECK(!col.empty());
        if (col.empty()) break;
        const int size = NearZone::columnSize(*c), tankers = NearZone::columnTankers(*c);
        maxCount = std::max(maxCount, static_cast<int>(col.size()));
        CHECK(static_cast<int>(col.size()) <= size);
        int seenTankers = 0;
        for (size_t i = 0; i < col.size(); ++i) {
            const NearEntity& e = *col[i];
            CHECK(NearZone::keyIndex(e.key) == static_cast<int>(i));   // ordine della colonna = ordine delle chiavi
            CHECK(e.side == c->side && e.moving);
            CHECK(e.kind == NearKind::Autocarro || e.kind == NearKind::Autocisterna);
            seenTankers += e.kind == NearKind::Autocisterna;
            maxOff = std::max(maxOff, distToPath(net, c->route.nodes, e.x, e.y));
            if (i == 0) continue;
            const double gap = dist(e.x, e.y, col[i - 1]->x, col[i - 1]->y);   // corda: nelle curve è un po' meno di 40 m
            minGap = std::min(minGap, gap);
            maxGap = std::max(maxGap, gap);
        }
        if (static_cast<int>(col.size()) == size) {
            ++full;
            CHECK(seenTankers == tankers);
        }
        if (n > 0) {   // appena dopo un passo: quanto dista la testa mostrata dalla posizione vera
            const double err = dist(col[0]->x, col[0]->y, c->x, c->y) - col[0]->speed * w.pendingSeconds();
            maxStepErr = std::max(maxStepErr, err);
            if (++steps > 20) lateErr = std::max(lateErr, err);
        }
    }
    REPORT("colonna ×%.0f: %ld fotogrammi, %d mezzi, spostamento max %.3f m/fotogramma (%.2f × velocità·tempo, eccesso %.3f m), "
           "arretramento max %.4f m\n", scale, done, maxCount, m.maxStep, m.maxRatio, m.maxExcess, m.maxBack);
    REPORT("   spaziatura %.1f–%.1f m, fuori percorso max %.3f m, scarto al passo max %.1f m (a regime %.1f m), direzione: media %.1f°, max %.0f°\n",
           minGap, maxGap, maxOff, maxStepErr, lateErr, m.meanAngle(), m.maxAngle);
    CHECK(done > frames / 4);
    CHECK(full > 0 && maxCount >= NearZone::kColumnMin);
    // Mai più di kCatchUp volte la velocità nominale (più un margine per il passaggio fra due archi), mai all'indietro.
    CHECK(m.maxRatio <= NearZone::kCatchUp * 1.35 + 0.01);
    CHECK(m.maxExcess <= 0.6 * 60 / 3.6 * dtW + 0.05);
    CHECK(m.maxBack < 0.02);
    CHECK_RANGE(minGap, 20, 40.01);
    CHECK(maxGap <= 40.01);
    CHECK(maxOff < 0.05);
    CHECK(lateErr < 25);
    if (scale <= 1) CHECK(m.meanAngle() < 3);
}

TEST(near_colonna_scala_1) { followColumn(1, 8, 3); }
TEST(near_colonna_scala_10) { followColumn(10, 20, 4); }
TEST(near_colonna_scala_60) { followColumn(60, 40, 5); }

// Un ponte distrutto davanti alla colonna (su questa rete i ponti non hanno deviazioni: il convoglio arriva al ponte e
// si ferma). I mezzi restano gli stessi, si fermano in fila all'imbocco e non saltano.
TEST(near_colonna_bloccata) {
    World w(3);
    CHECK(w.start(MEL_WORLD_DATA));
    const Network& net = w.network();
    int id = -1, bridge = -1;
    for (int k = 0; k < 30 * 1440 && id < 0; ++k) {
        w.advanceWorld(60);
        for (auto& c : w.logistics().convoys()) {
            if (c.state != ConvoyState::InViaggio || c.edgeIndex < 8) continue;
            for (size_t i = static_cast<size_t>(c.edgeIndex) + 8; i < c.route.edges.size() && i < static_cast<size_t>(c.edgeIndex) + 25 && bridge < 0; ++i)
                bridge = net.edges()[c.route.edges[i]].bridge;
            if (bridge >= 0) { id = c.id; break; }
        }
    }
    CHECK(id > 0);
    if (id <= 0) return;
    NearZone z(w);
    std::map<uint64_t, NearEntity> prev;
    double maxStep = 0, restErr = 1e9;
    size_t full = 0, least = 99;
    long done = 0, stopped = 0;
    for (long f = 0; f < 15 * 60 * 60 && stopped < 60 * 60; ++f, ++done) {
        if (f == 20 * 60) w.setBridgeState(bridge, BridgeState::Distrutto);
        w.advance(kFrame);
        const Convoy* c = w.logistics().findConvoy(id);
        CHECK(c != nullptr);
        if (!c) break;
        z.update(c->x, c->y, kFrame);
        std::map<uint64_t, NearEntity> now;
        for (auto& e : z.entities()) {
            if (NearZone::keySource(e.key) != NearSource::Convoglio || e.sourceId != id) continue;
            now[e.key] = e;
            auto it = prev.find(e.key);
            if (it != prev.end()) maxStep = std::max(maxStep, dist(e.x, e.y, it->second.x, it->second.y));
            if (c->state == ConvoyState::Fermo) CHECK(!e.moving && e.speed == 0);
        }
        full = std::max(full, now.size());
        if (f > 15 * 60) least = std::min(least, now.size());
        if (c->state == ConvoyState::Fermo) {
            ++stopped;
            const NearEntity* lead = z.find(NearZone::makeKey(NearSource::Convoglio, id, 0));
            if (lead) restErr = dist(lead->x, lead->y, c->x, c->y);
        }
        prev.swap(now);
    }
    REPORT("colonna bloccata dal ponte %d: %ld fotogrammi, %zu mezzi (minimo %zu), spostamento max %.3f m/fotogramma, testa ferma a %.2f m "
           "dalla posizione vera\n", bridge, done, full, least, maxStep, restErr);
    CHECK(stopped >= 60 * 60);
    CHECK(least == full && full >= static_cast<size_t>(NearZone::kColumnMin));   // nessun mezzo sparisce
    CHECK(maxStep < 0.6);        // nessun salto
    CHECK(restErr < 1.0);
}

// Una pedina civile in viaggio, seguita attraverso più passi del mondo.
static void followPawn(double scale, double worldMinutes) {
    World w(7);
    CHECK(w.start(MEL_WORLD_DATA));
    int id = -1;
    for (int k = 0; k < 3 * 1440 && id < 0; ++k) {
        w.advanceWorld(60);
        for (auto& p : w.settlements().pawns())
            if (p.kind == PawnKind::Auto && p.moving && p.route.edges.size() >= p.leg + 25) { id = p.id; break; }
    }
    CHECK(id > 0);
    if (id <= 0) return;
    w.setTimeScale(scale);
    NearZone z(w);
    const uint64_t key = NearZone::makeKey(NearSource::Pedina, id, 0);
    Motion m;
    const double dtW = scale * kFrame;
    const long frames = std::lround(worldMinutes * 60 / dtW);
    long done = 0, movingFrames = 0;
    double maxOff = 0, lateErr = 0;
    int steps = 0;
    for (long f = 0; f < frames; ++f, ++done) {
        const int n = w.advance(kFrame);
        const Pawn* p = pawnById(w, id);
        if (!p) break;   // rientrata
        z.update(p->x, p->y, kFrame);
        const NearEntity* e = z.find(key);
        CHECK(e != nullptr);
        if (!e) break;
        CHECK(e->kind == NearKind::Auto && e->side == 'C' && e->sourceId == id);
        movingFrames += e->moving;
        m.frame(z, dtW, [&](const NearEntity& q) { return q.key == key; });
        maxOff = std::max(maxOff, distToPath(w.network(), p->route.nodes, e->x, e->y));
        if (n > 0 && ++steps > 20) lateErr = std::max(lateErr, dist(e->x, e->y, p->x, p->y) - e->speed * w.pendingSeconds());
    }
    REPORT("auto ×%.0f: %ld fotogrammi (%ld in moto), spostamento max %.3f m/fotogramma (%.2f × velocità·tempo, eccesso %.3f m), "
           "arretramento max %.4f m, scarto al passo %.1f m, fuori strada %.3f m\n",
           scale, done, movingFrames, m.maxStep, m.maxRatio, m.maxExcess, m.maxBack, lateErr, maxOff);
    CHECK(movingFrames > 100);
    CHECK(m.maxRatio <= NearZone::kCatchUp * 1.6 + 0.01);
    CHECK(m.maxExcess <= 0.6 * 60 / 3.6 * dtW + 0.05);
    CHECK(m.maxBack < 0.02);
    CHECK(lateErr < 25);
    CHECK(maxOff < 150);   // dopo una ripartenza lo scarto si riassorbe: mai oltre la soglia del salto
}

TEST(near_pedina_civile_scala_1) { followPawn(1, 8); }
TEST(near_pedina_civile_scala_60) { followPawn(60, 60); }

TEST(near_isteresi_centro_fisso) {
    World w(9);
    CHECK(w.start(MEL_WORLD_DATA));
    w.skipToLocalHour(8);
    const Place& town = w.network().places()[w.network().findPlace("Kostenhorod")];
    for (double scale : {10.0, 60.0}) {
        w.setTimeScale(scale);
        NearZone z(w);
        Ledger led;
        const long frames = std::lround(2 * 3600 / (scale * kFrame));   // due ore di mondo
        size_t most = 0;
        for (long f = 0; f < frames; ++f) {
            w.advance(kFrame);
            z.update(town.x + 1500, town.y, kFrame);
            led.frame(w, z, town.x + 1500, town.y, 30 * scale * kFrame + 1);
            most = std::max(most, z.entities().size());
        }
        REPORT("centro fisso ×%.0f: fino a %zu entità, %d cambi, al più %d ingressi per chiave, rientro più rapido dopo %.0f s di mondo\n",
               scale, most, led.changes, led.maxEntries(), led.minReturn > 1e17 ? -1.0 : led.minReturn);
        CHECK(most > 5);
        CHECK(led.changes > 10);
        CHECK(led.minReturn > 20);   // fra uscita e rientro ci sono 500 m: niente lampeggi
    }
}

TEST(near_centro_in_volo) {
    World w(11);
    CHECK(w.start(MEL_WORLD_DATA));
    w.skipToLocalHour(9);
    NearZone z(w);
    Ledger led;
    Motion m;
    // Il drone va avanti e indietro a 30 m/s fra Kostenhorod e Yavalivtsi.
    const Place& a = w.network().places()[w.network().findPlace("Kostenhorod")];
    const Place& b = w.network().places()[w.network().findPlace("Yavalivtsi")];
    const double len = dist(a.x, a.y, b.x, b.y);
    size_t most = 0;
    for (long f = 0; f < 15 * 60 * 60; ++f) {
        w.advance(kFrame);
        double u = std::fmod(30.0 * static_cast<double>(f) * kFrame, 2 * len);
        if (u > len) u = 2 * len - u;
        const double x = a.x + (b.x - a.x) * u / len, y = a.y + (b.y - a.y) * u / len;
        z.update(x, y, kFrame);
        led.frame(w, z, x, y, 50 * kFrame + 1);
        m.frame(z, kFrame, [](const NearEntity&) { return true; });
        most = std::max(most, z.entities().size());
    }
    REPORT("drone a 30 m/s per 15 min: fino a %zu entità, %d cambi, al più %d ingressi per chiave, rientro più rapido dopo %.0f s; "
           "spostamento max %.3f m/fotogramma, arretramento max %.4f m\n",
           most, led.changes, led.maxEntries(), led.minReturn > 1e17 ? -1.0 : led.minReturn, m.maxStep, m.maxBack);
    CHECK(led.changes > 20);
    CHECK(led.minReturn > 8);   // 500 m di isteresi a meno di 50 m/s di avvicinamento: almeno 10 s
    CHECK(m.maxExcess <= 0.6 * 60 / 3.6 * kFrame + 0.05);
    CHECK(m.maxBack < 0.02);
}

TEST(near_attori_elettronici) {
    World w(13);
    CHECK(w.start(MEL_WORLD_DATA));
    CHECK(!w.electronic().actors().empty());
    {   // Fermi: ciascuno nella sua postazione, col suo tipo.
        NearZone z(w);
        int seen = 0;
        for (auto& a : w.electronic().actors()) {
            if (a.moving) continue;
            z.update(a.x, a.y, kFrame);
            const NearEntity* e = z.find(NearZone::makeKey(NearSource::Attore, a.id, 0));
            CHECK(e != nullptr);
            if (!e) continue;
            ++seen;
            CHECK(std::string(nearKindName(e->kind)) == actorKindName(a.kind));
            CHECK(e->x == a.x && e->y == a.y && !e->moving && e->speed == 0);
            CHECK(e->side == a.side && e->level == a.level && e->active == a.active && e->sourceId == a.id);
            CHECK(z.find(NearZone::makeKey(NearSource::Attore, a.id, 1)) == nullptr);
        }
        CHECK(seen > 5);
    }
    // In trasferimento: un mezzo lungo il percorso, poi di nuovo l'apparato all'arrivo.
    int id = -1;
    for (int k = 0; k < 30 * 1440 && id < 0; ++k) {
        w.advanceWorld(60);
        for (auto& a : w.electronic().actors())
            if (a.moving && a.pathLength - a.progress > 1200 && a.progress < 1) { id = a.id; break; }
    }
    CHECK(id > 0);
    if (id <= 0) return;
    NearZone z(w);
    Motion m;
    const uint64_t kMove = NearZone::makeKey(NearSource::Attore, id, 1), kStill = NearZone::makeKey(NearSource::Attore, id, 0);
    const std::vector<int> path = w.electronic().find(id)->path;
    bool swapped = false;
    long moved = 0;
    double maxOff = 0;
    for (long f = 0; f < 40 * 60 * 60 && !swapped; ++f) {
        w.advance(kFrame);
        const ElectronicActor* a = w.electronic().find(id);
        z.update(a->x, a->y, kFrame);
        m.frame(z, kFrame, [&](const NearEntity& e) { return e.key == kMove; });
        if (a->moving) {
            const NearEntity* e = z.find(kMove);
            CHECK(e != nullptr && z.find(kStill) == nullptr);
            if (!e) break;
            ++moved;
            CHECK(e->kind == NearKind::MezzoApparato && e->moving && !e->active);
            CHECK_NEAR(e->speed, Electronic::kSpeed, 1e-9);
            maxOff = std::max(maxOff, distToPath(w.network(), path, e->x, e->y));
        } else {
            const NearEntity* e = z.find(kStill);
            CHECK(e != nullptr && z.find(kMove) == nullptr);
            if (e) CHECK(std::string(nearKindName(e->kind)) == actorKindName(a->kind));
            CHECK(std::find(z.left().begin(), z.left().end(), kMove) != z.left().end());
            CHECK(std::find(z.entered().begin(), z.entered().end(), kStill) != z.entered().end());
            swapped = true;
        }
    }
    REPORT("attore %d in trasferimento: %ld fotogrammi, spostamento max %.3f m/fotogramma (%.2f × velocità·tempo), fuori percorso %.3f m\n",
           id, moved, m.maxStep, m.maxRatio, maxOff);
    CHECK(swapped && moved > 600);
    CHECK(m.maxRatio <= NearZone::kCatchUp + 0.01);
    CHECK(m.maxBack < 0.02);
    CHECK(maxOff < 0.05);
}

TEST(near_persone) {
    World w(17);
    CHECK(w.start(MEL_WORLD_DATA));
    w.skipToLocalHour(10);
    w.advanceWorld(1800);   // 10:30: l'ora di punta dura da più di un giro
    const Network& net = w.network();
    const auto& villages = w.settlements().villages();
    NearZone z(w);
    const double hour = w.calendar().now().hour;
    int village = -1, city = -1, cityPeople = 0, total = 0;
    for (size_t p = 0; p < net.places().size(); ++p) {
        const Place& pl = net.places()[p];
        z.update(pl.x, pl.y, kFrame);
        const int n = peopleOf(z, static_cast<int>(p)), expected = z.peopleExpected(static_cast<int>(p));
        REPORT("%-12s %-9s presenti %5d, fronte a %5.0f m: %2d persone (previste %d)\n", pl.name.c_str(), pl.type.c_str(), villages[p].present,
               villages[p].frontDistance, n, expected);
        CHECK(n == expected);
        CHECK(n <= (villages[p].city ? NearZone::kCityPeople : NearZone::kVillagePeople));
        if (pl.type == "base" || pl.name == "Ryzhanyne" || villages[p].present <= 0) CHECK(n == 0);
        if (villages[p].present > 0 && villages[p].present < 60 && villages[p].frontDistance < 2000) CHECK(n <= 1);
        total += n;
        if (villages[p].city && n > cityPeople) { city = static_cast<int>(p); cityPeople = n; }
        if (!villages[p].city && n >= 6 && village < 0) village = static_cast<int>(p);
        for (auto& e : z.entities()) {
            if (e.kind != NearKind::Persona || NearZone::keySource(e.key) != NearSource::Persona) continue;   // i civili del paese, non le figure delle formazioni
            const Place& home = net.places()[static_cast<size_t>(NearZone::keyId(e.key))];
            CHECK(dist(e.x, e.y, home.x, home.y) < 500);
            CHECK(e.side == 'C' && e.sourceId == -1 && e.level == 0 && e.active);
            CHECK(e.moving ? (e.speed >= 1.1 && e.speed <= 1.5) : e.speed == 0);
        }
    }
    CHECK(hour > 10.4 && hour < 10.6);
    CHECK(total > 30);
    CHECK(village >= 0 && city >= 0);
    if (village < 0 || city < 0) return;
    CHECK(z.peopleExpected(city, 10) > NearZone::kVillagePeople);
    // Il numero segue l'ora: meno a pranzo e la sera tardi, nessuno di notte.
    CHECK(z.peopleExpected(village, 13) < z.peopleExpected(village, 10));
    CHECK(z.peopleExpected(village, 21.5) < z.peopleExpected(village, 13));
    CHECK(z.peopleExpected(village, 2) == 0 && z.peopleExpected(city, 23.5) == 0);

    // Funzione pura: un'altra zona sullo stesso mondo, e un altro mondo con lo stesso seme portato alla stessa ora
    // in un colpo solo, danno le stesse persone negli stessi punti.
    const Place& vp = net.places()[static_cast<size_t>(village)];
    w.advance(17.25);
    z.update(vp.x, vp.y, kFrame);
    NearZone z2(w);
    z2.update(vp.x, vp.y, 5.0);
    World w3(17);
    CHECK(w3.start(MEL_WORLD_DATA));
    w3.advanceWorld(w.calendar().seconds() + w.pendingSeconds());
    NearZone z3(w3);
    z3.update(vp.x, vp.y, kFrame);
    int same = 0;
    for (auto& e : z.entities()) {
        if (e.kind != NearKind::Persona || NearZone::keySource(e.key) != NearSource::Persona) continue;
        const NearEntity* q = z2.find(e.key);
        const NearEntity* r = z3.find(e.key);
        CHECK(q && q->x == e.x && q->y == e.y && q->headingDeg == e.headingDeg);
        CHECK(r && dist(r->x, r->y, e.x, e.y) < 1e-3);
        ++same;
    }
    CHECK(same == z.peopleExpected(village));
    CHECK(peopleOf(z3, village) == same);

    // Continuità: venti minuti attorno al villaggio e alla città, a scala 1 e 10. Nessuno fa più di 1,5 m/s.
    for (double scale : {1.0, 10.0}) {
        w.setTimeScale(scale);
        for (int place : {village, city}) {
            const Place& pl = net.places()[static_cast<size_t>(place)];
            NearZone zc(w);
            std::map<uint64_t, NearEntity> prev;
            double maxStep = 0, maxFar = 0;
            long walking = 0, appeared = 0;
            const long frames = std::lround(20 * 60 / (scale * kFrame));
            for (long f = 0; f < frames; ++f) {
                w.advance(kFrame);
                zc.update(pl.x, pl.y, kFrame);
                std::map<uint64_t, NearEntity> now;
                for (auto& e : zc.entities()) {
                    if (e.kind != NearKind::Persona || NearZone::keySource(e.key) != NearSource::Persona || NearZone::keyId(e.key) != place) continue;
                    now[e.key] = e;
                    maxFar = std::max(maxFar, dist(e.x, e.y, pl.x, pl.y));
                    walking += e.moving;
                    auto it = prev.find(e.key);
                    if (it != prev.end()) maxStep = std::max(maxStep, dist(e.x, e.y, it->second.x, it->second.y));
                    else if (f > 0) { ++appeared; CHECK(e.moving); }   // chi compare sta uscendo di casa
                }
                prev.swap(now);
            }
            REPORT("persone a %s ×%.0f: passo max %.4f m/fotogramma (limite %.4f), al più a %.0f m dal centro, %ld uscite di casa\n",
                   pl.name.c_str(), scale, maxStep, 1.5 * scale * kFrame, maxFar, appeared);
            CHECK(maxStep <= 1.5 * scale * kFrame + 1e-6);
            CHECK(maxFar < 500);
            CHECK(walking > 0);
        }
    }

    // Il mattino dopo, dalle 5:30 alle 7:30 a ×10: la gente esce di casa a poco a poco, e chi compare sta camminando.
    {
        w.skipToLocalHour(5.5);
        w.setTimeScale(10);
        const Place& pl = net.places()[static_cast<size_t>(village)];
        NearZone zm(w);
        std::set<uint64_t> before;
        long appeared = 0;
        double maxStep = 0;
        std::map<uint64_t, NearEntity> prev;
        const int atStart = (zm.update(pl.x, pl.y, kFrame), peopleOf(zm, village));
        for (auto& e : zm.entities()) prev[e.key] = e;
        for (long f = 0; f < 2 * 3600 * 6; ++f) {
            w.advance(kFrame);
            zm.update(pl.x, pl.y, kFrame);
            for (uint64_t k : zm.entered()) {
                const NearEntity* e = zm.find(k);
                if (e->kind != NearKind::Persona || NearZone::keySource(e->key) != NearSource::Persona) continue;
                ++appeared;
                CHECK(e->moving);
            }
            std::map<uint64_t, NearEntity> now;
            for (auto& e : zm.entities()) {
                if (e.kind != NearKind::Persona || NearZone::keySource(e.key) != NearSource::Persona) continue;
                now[e.key] = e;
                auto it = prev.find(e.key);
                if (it != prev.end()) maxStep = std::max(maxStep, dist(e.x, e.y, it->second.x, it->second.y));
            }
            prev.swap(now);
        }
        REPORT("mattino a %s: %d persone alle 5:30, %d alle 7:30, %ld uscite di casa, passo max %.4f m/fotogramma\n", pl.name.c_str(), atStart,
               peopleOf(zm, village), appeared, maxStep);
        CHECK(atStart <= 3);
        CHECK(appeared >= 5 && peopleOf(zm, village) >= 5);
        CHECK(maxStep <= 1.5 * 10 * kFrame + 1e-6);
    }

    // Notte fonda: nessuno, da nessuna parte.
    w.setTimeScale(1);
    w.skipToLocalHour(2);
    NearZone zn(w);
    for (auto& pl : net.places()) {
        zn.update(pl.x, pl.y, kFrame);
        CHECK(countKind(zn, NearKind::Persona) == 0);
    }
    // Pioggia forte: poche. Si cerca un rovescio di giorno nei primi mesi (se il seme non ne dà, si riferisce soltanto).
    bool rain = false;
    for (int k = 0; k < 120 * 144 && !rain; ++k) {
        w.advanceWorld(600);
        const double h = w.calendar().now().hour;
        rain = w.weather().state().precipitationMmH >= 2.5 && h > 9 && h < 19;
    }
    if (rain) {
        NearZone zr(w);
        const int wet = zr.peopleExpected(village, 10), wetCity = zr.peopleExpected(city, 10);
        REPORT("pioggia a %.1f mm/h: %d persone previste nel villaggio, %d in città\n", w.weather().state().precipitationMmH, wet, wetCity);
        CHECK(wet <= 2 && wetCity <= 5);
    } else REPORT("nessun rovescio forte di giorno in 120 giorni con questo seme\n");
}

TEST(near_esempio_e_costo) {
    World w(1);
    CHECK(w.start(MEL_WORLD_DATA));
    w.advanceWorld(2 * 86400.0);
    w.skipToLocalHour(12);
    const Network& net = w.network();
    const Place& hes = net.places()[net.findPlace("Hesmovo")];
    NearZone z(w);
    z.update(hes.x, hes.y, kFrame);
    std::map<NearKind, int> byKind;
    for (auto& e : z.entities()) ++byKind[e.kind];
    std::string line;
    for (auto& [k, n] : byKind) line += std::string(line.empty() ? "" : ", ") + std::to_string(n) + " " + nearKindName(k);
    REPORT("attorno a Hesmovo a mezzogiorno (%s): %zu entità: %s\n", w.calendar().now().text().c_str(), z.entities().size(),
           line.empty() ? "nessuna" : line.c_str());
    REPORT("nel mondo: %d pedine civili, %zu convogli, %zu attori elettronici\n", w.settlements().pawnCount(), w.logistics().convoys().size(),
           w.electronic().actors().size());
    CHECK(z.entered().size() == z.entities().size());
    for (const char* name : {"Kostenhorod", "Lavryshopil", "Hlyboryne"}) {
        const Place& pl = net.places()[net.findPlace(name)];
        NearZone zp(w);
        zp.update(pl.x, pl.y, kFrame);
        std::map<NearKind, int> kinds;
        for (auto& e : zp.entities()) ++kinds[e.kind];
        std::string txt;
        for (auto& [k, n] : kinds) txt += std::string(txt.empty() ? "" : ", ") + std::to_string(n) + " " + nearKindName(k);
        REPORT("attorno a %s: %zu entità: %s\n", name, zp.entities().size(), txt.c_str());
    }

    // Costo: il drone fa il giro delle località a 30 m/s, un update per fotogramma, a scala 1 e 60.
    using clock = std::chrono::steady_clock;
    for (double scale : {1.0, 60.0}) {
        w.setTimeScale(scale);
        NearZone zc(w);
        double spent = 0, worst = 0, sumEntities = 0;
        size_t most = 0;
        long calls = 0;
        const auto& places = net.places();
        for (size_t p = 0; p < places.size(); ++p) {
            const Place& a = places[p];
            const Place& b = places[(p + 1) % places.size()];
            const long frames = std::min(std::lround(dist(a.x, a.y, b.x, b.y) / (30 * kFrame)), 4000l);
            for (long f = 0; f < frames; ++f) {
                w.advance(kFrame);
                const double u = static_cast<double>(f) * 30 * kFrame / std::max(dist(a.x, a.y, b.x, b.y), 1.0);
                const auto t0 = clock::now();
                zc.update(a.x + (b.x - a.x) * u, a.y + (b.y - a.y) * u, kFrame);
                const double dt = std::chrono::duration<double>(clock::now() - t0).count();
                spent += dt;
                worst = std::max(worst, dt);
                most = std::max(most, zc.entities().size());
                sumEntities += static_cast<double>(zc.entities().size());
                ++calls;
            }
        }
        const double mean = spent / static_cast<double>(calls);
        REPORT("costo di update ×%.0f: media %.2f µs, massimo %.0f µs su %ld chiamate; in media %.1f entità, al più %zu; %d pedine nel mondo\n",
               scale, mean * 1e6, worst * 1e6, calls, sumEntities / static_cast<double>(calls), most, w.settlements().pawnCount());
        CHECK(mean < 0.2e-3);
    }
}

TEST(near_formazioni_in_linea_e_in_riserva) {
    // Le formazioni in linea schierano posizioni e mezzi dal proprio lato, in profondità; quelle in riserva attorno alla
    // loro località. Le posizioni non cambiano fra un update e l'altro.
    World w(11);
    CHECK(w.start(MEL_WORLD_DATA));
    w.advanceWorld(3600);
    const Network& net = w.network();
    const auto& line = w.front().line();
    int lineSeen = 0, reserveSeen = 0, wrongSide = 0;
    std::map<NearKind, int> kinds;
    for (const Formation& f : w.factions().formations()) {
        double cx, cy;
        if (f.state == FormationState::InLinea && f.sector >= 0) {
            // Un chilometro dietro la metà del settore, dal lato della formazione.
            const double ax = line[f.sector].first, ay = line[f.sector].second, bx = line[f.sector + 1].first, by = line[f.sector + 1].second;
            const double len = std::hypot(bx - ax, by - ay);
            double nx = -(by - ay) / len, ny = (bx - ax) / len;
            if (net.sideOf((ax + bx) / 2 + nx * 400, (ay + by) / 2 + ny * 400) != f.side) { nx = -nx; ny = -ny; }
            cx = (ax + bx) / 2 + nx * (f.type == FormationType::Appoggio ? 3800 : 1000);
            cy = (ay + by) / 2 + ny * (f.type == FormationType::Appoggio ? 3800 : 1000);
        } else if ((f.state == FormationState::Riserva || f.state == FormationState::Riposo) && f.place >= 0) {
            cx = net.places()[static_cast<size_t>(f.place)].x;
            cy = net.places()[static_cast<size_t>(f.place)].y;
        } else continue;
        NearZone z(w);
        z.update(cx, cy, kFrame);
        std::vector<NearEntity> mine;
        for (auto& e : z.entities())
            if (NearZone::keySource(e.key) == NearSource::Formazione && e.sourceId == f.id) mine.push_back(e);
        if (mine.empty()) continue;
        (f.state == FormationState::InLinea ? lineSeen : reserveSeen) += 1;
        for (auto& e : mine) {
            ++kinds[e.kind];
            CHECK(e.side == f.side && !e.moving);
            if (f.state == FormationState::InLinea && net.sideOf(e.x, e.y) != f.side) ++wrongSide;
        }
        // Stabili: un secondo update dà le stesse posizioni.
        z.update(cx, cy, kFrame);
        for (auto& e : mine) {
            const NearEntity* again = z.find(e.key);
            CHECK(again != nullptr);
            if (again) CHECK(dist(again->x, again->y, e.x, e.y) < 1e-6 && again->kind == e.kind);
        }
    }
    std::string list;
    for (auto& [k, n] : kinds) list += std::string(nearKindName(k)) + " " + std::to_string(n) + ", ";
    REPORT("formazioni viste: %d in linea, %d in riserva; mezzi dal lato sbagliato %d; %s\n", lineSeen, reserveSeen, wrongSide, list.c_str());
    CHECK(lineSeen >= 6 && reserveSeen >= 2);
    CHECK(wrongSide == 0);
    CHECK(kinds[NearKind::Trincea] > 0 && kinds[NearKind::Ricovero] > 0 && kinds[NearKind::Carro] > 0 && kinds[NearKind::DifesaAerea] > 0);
    CHECK(kinds[NearKind::Vci] > 0 && kinds[NearKind::Blindato] > 0 && kinds[NearKind::Obice] + kinds[NearKind::Semovente] > 0);
}

TEST(near_allarme_e_dispersione) {
    // Dopo un colpo i mezzi di una formazione in linea lasciano il posto: prima in movimento, poi fermi a 180–340 m;
    // trincee e ricoveri restano dove sono. Dopo il quarto d'ora tornano.
    World w(11);
    CHECK(w.start(MEL_WORLD_DATA));
    w.advanceWorld(3600);
    const auto& line = w.front().line();
    const Formation* pick = nullptr;
    for (const Formation& f : w.factions().formations())
        if (f.state == FormationState::InLinea && f.type == FormationType::Fanteria && f.side == 'K' && f.strength > 0.9) { pick = &f; break; }
    CHECK(pick != nullptr);
    if (!pick) return;
    const double ax = line[pick->sector].first, ay = line[pick->sector].second, bx = line[pick->sector + 1].first, by = line[pick->sector + 1].second, len = std::hypot(bx - ax, by - ay);
    double nx = -(by - ay) / len, ny = (bx - ax) / len;
    if (w.network().sideOf((ax + bx) / 2 + nx * 400, (ay + by) / 2 + ny * 400) != 'K') { nx = -nx; ny = -ny; }
    const double cx = (ax + bx) / 2 + nx * 1300, cy = (ay + by) / 2 + ny * 1300;
    NearZone z(w);
    z.update(cx, cy, kFrame);
    std::map<uint64_t, NearEntity> before;
    for (auto& e : z.entities())
        if (NearZone::keySource(e.key) == NearSource::Formazione && e.sourceId == pick->id) before[e.key] = e;
    CHECK(before.size() >= 6);
    z.alarm(cx, cy, 900);
    int movingAt5 = 0;
    for (int i = 0; i < 300; ++i) z.update(cx, cy, kFrame);          // 5 s
    for (auto& e : z.entities()) movingAt5 += before.count(e.key) && e.moving;
    for (int i = 0; i < 60 * 75; ++i) z.update(cx, cy, kFrame);      // altri 75 s
    int moved = 0, fixed = 0, stillMoving = 0;
    for (auto& [key, b] : before) {
        const NearEntity* e = z.find(key);
        if (!e) continue;
        const double d = dist(e->x, e->y, b.x, b.y);
        const bool position = b.kind == NearKind::Trincea || b.kind == NearKind::Ricovero;
        if (b.kind == NearKind::Persona) continue;
        if (position) { CHECK(d < 1e-6); ++fixed; }
        else if (dist(b.x, b.y, cx, cy) <= 900) { CHECK_RANGE(d, 179, 341); ++moved; stillMoving += e->moving; }
    }
    REPORT("allarme: dopo 5 s %d mezzi in movimento; dopo 80 s %d spostati di 180–340 m, %d posizioni ferme, %d ancora in movimento\n", movingAt5, moved, fixed, stillMoving);
    CHECK(movingAt5 >= 1 && moved >= 3 && fixed >= 3 && stillMoving == 0);
    // Le figure a piedi presso le posizioni: c'erano prima dell'allarme (tre per posizione, del lato della formazione,
    // entro una dozzina di metri), durante l'allarme sono al riparo.
    int peopleBefore = 0, peopleDuring = 0;
    for (auto& [key, b] : before)
        if (b.kind == NearKind::Persona) {
            ++peopleBefore;
            CHECK(b.side == 'K' && !b.moving);
            double nearest = 1e18;
            for (auto& [k2, p2] : before)
                if (p2.kind == NearKind::Trincea || p2.kind == NearKind::Ricovero) nearest = std::min(nearest, dist(b.x, b.y, p2.x, p2.y));
            CHECK(nearest < 12.5);
        }
    // Durante l'allarme restano in vista solo quelle delle posizioni lontane dal colpo (oltre il raggio più 200 m).
    for (auto& e : z.entities())
        if (NearZone::keySource(e.key) == NearSource::Formazione && e.sourceId == pick->id && e.kind == NearKind::Persona) {
            if (dist(e.x, e.y, cx, cy) < 1080) ++peopleDuring;
        }
    REPORT("figure a piedi presso le posizioni: %d prima dell'allarme, %d durante\n", peopleBefore, peopleDuring);
    CHECK(peopleBefore >= 9 && peopleBefore % 3 == 0 && peopleDuring == 0);
    // Passato il quarto d'ora tornano al loro posto.
    for (int i = 0; i < 60; ++i) z.update(cx, cy, 20.0);              // 20 minuti reali a passi lunghi
    for (auto& [key, b] : before)
        if (const NearEntity* e = z.find(key)) CHECK(dist(e->x, e->y, b.x, b.y) < 1e-6);
}

TEST(near_formazione_colpita_e_colonna_in_marcia) {
    World w(11);
    CHECK(w.start(MEL_WORLD_DATA));
    w.advanceWorld(3600);
    // Un mezzo fuori gioco logora la formazione; mai sotto il minimo; resta nel registro.
    const Formation f0 = w.factions().formations().front();
    CHECK(w.attritFormation(f0.id, 0.05));
    CHECK_NEAR(w.factions().findFormation(f0.id)->strength, std::max(0.10, f0.strength - 0.05), 1e-9);
    CHECK(w.events().count("formazione.colpita") == 1);
    for (int i = 0; i < 40; ++i) w.attritFormation(f0.id, 0.05);
    CHECK_NEAR(w.factions().findFormation(f0.id)->strength, 0.10, 1e-9);
    CHECK(!w.attritFormation(987654, 0.05));
    // Nei giorni seguenti qualche formazione si mette in marcia: la sua colonna si vede fra la partenza e l'arrivo,
    // in movimento, e avanza.
    int columns = 0, marching = 0;
    for (int h = 0; h < 24 * 6 * 4 && columns < 2; ++h) {
        w.advanceWorld(900);
        for (const Formation& f : w.factions().formations()) {
            if (f.state != FormationState::InMovimento || f.from < 0) continue;
            // Si guarda dentro la finestra di marcia: dopo la preparazione, prima dell'arrivo.
            const double prep = std::min(Factions::kTravelFixed, 0.6 * (f.arrival - f.departed));
            if (w.calendar().seconds() < f.departed + 0.8 * prep + 300 || w.calendar().seconds() > f.arrival - 1500) continue;
            NearZone probe(w);
            // Si cerca la testa della colonna lungo il percorso: basta trovarla da uno dei punti intermedi.
            std::vector<NearEntity> col;
            const bool toLine = f.next == FormationState::InLinea;
            const int sec = toLine ? f.sector : f.from, pl = toLine ? f.from : f.place;
            const double px = w.network().places()[static_cast<size_t>(pl)].x, py = w.network().places()[static_cast<size_t>(pl)].y, sx = w.front().midX(sec), sy = w.front().midY(sec);
            for (double k = 0; k <= 1.0001 && col.empty(); k += 0.05) {
                NearZone z(w);
                z.update(px + (sx - px) * k, py + (sy - py) * k, kFrame);
                for (auto& e : z.entities())
                    if (NearZone::keySource(e.key) == NearSource::Formazione && e.sourceId == f.id) col.push_back(e);
            }
            if (col.empty()) continue;
            ++columns;
            // In marcia a velocità da colonna su strada (fra 2 e 9 m/s), oppure ancora fermi in attesa di partire.
            int going = 0;
            for (auto& e : col) {
                if (e.moving) { ++going; CHECK_RANGE(e.speed, 2.0, 9.0); }
                else CHECK(e.speed == 0);
            }
            // Lungo le strade: ogni mezzo sta a pochi metri da un tratto della rete (o sui due raccordi ai capi).
            double worst = 0;
            for (auto& e : col) {
                double best = std::min(dist(e.x, e.y, px, py), dist(e.x, e.y, sx, sy));
                for (auto& ed : w.network().edges()) {
                    const Node& a = w.network().nodes()[static_cast<size_t>(ed.a)];
                    const Node& b = w.network().nodes()[static_cast<size_t>(ed.b)];
                    const double dx = b.x - a.x, dy = b.y - a.y, l2 = dx * dx + dy * dy;
                    const double u = l2 > 0 ? std::clamp(((e.x - a.x) * dx + (e.y - a.y) * dy) / l2, 0.0, 1.0) : 0.0;
                    best = std::min(best, dist(e.x, e.y, a.x + dx * u, a.y + dy * u));
                }
                worst = std::max(worst, best);
            }
            REPORT("  il mezzo più lontano da una strada è a %.0f m\n", worst);
            CHECK(worst < 4000);   // fuori strada solo sul raccordo fra il settore (nei campi) e il primo nodo della rete
            marching += going;
            REPORT("colonna di %s: %zu mezzi in vista, %d in marcia a %.1f m/s verso %s\n", f.name.c_str(), col.size(), going, col[0].speed, toLine ? "la linea" : "le retrovie");
            break;
        }
    }
    CHECK(columns >= 1 && marching >= 1);
    // Il nuovo campo sopravvive al salvataggio.
    World w2(11);
    CHECK(w2.start(MEL_WORLD_DATA));
    CHECK(w2.deserialize(w.serialize()));
    for (size_t i = 0; i < w.factions().formations().size(); ++i) {
        CHECK(w2.factions().formations()[i].from == w.factions().formations()[i].from);
        CHECK_NEAR(w2.factions().formations()[i].departed, w.factions().formations()[i].departed, 1e-3);
    }
}
