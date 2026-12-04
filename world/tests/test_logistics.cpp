// Logistica: depositi, ordini, convogli, ponti, salvataggio. Prove a tempo accelerato con un orologio finto
// (si parte alle 6:00; notte fra le 21 e le 5).
#include "mel/world/logistics.hpp"
#include <chrono>
#include <cmath>
#include <map>
#include <set>
#include "test.hpp"
using namespace mel::world;

namespace {

constexpr double kDaySeconds = 86400;

struct Sim {
    Network net;
    Logistics lg;
    EventLog log;
    double t = 0, mud = 0;
    std::map<std::string, int> count;   // eventi per tipo
    std::vector<Event> events;          // tutti gli eventi, in ordine

    explicit Sim(uint64_t seed = 23) : lg(net, seed) {
        CHECK(net.load(MEL_WORLD_DATA));
        CHECK(lg.loadDepots(std::string(MEL_WORLD_DATA) + "/depositi.csv"));
    }
    Sim(const Sim&) = delete;
    Sim& operator=(const Sim&) = delete;

    LogisticsContext ctx() const {
        LogisticsContext c;
        c.time = t;
        c.hour = std::fmod(6 + t / 3600, 24.0);
        c.night = c.hour >= 21 || c.hour < 5;
        c.secondsToNight = c.night ? 0 : (21 - c.hour) * 3600;
        c.secondsToDay = !c.night ? 0 : (c.hour < 5 ? 5 - c.hour : 29 - c.hour) * 3600;
        c.mud = mud;
        return c;
    }
    void drain() {
        for (auto& e : log.events()) {
            ++count[e.type];
            events.push_back(e);
        }
        log.clear();
    }
    void step(double dt = 60) {
        lg.step(ctx(), dt, log);
        t += dt;
        drain();
    }
    template <class F>
    void run(double days, F&& each, double dt = 60) {
        const double end = t + days * kDaySeconds;
        while (t < end - 1e-6) {
            step(dt);
            each();
        }
    }
    void run(double days) { run(days, [] {}); }
    int n(const std::string& type) const {
        auto it = count.find(type);
        return it == count.end() ? 0 : it->second;
    }
    int nFor(const std::string& type, const std::string& subject) const {
        int k = 0;
        for (auto& e : events) k += e.type == type && e.subject == subject;
        return k;
    }
    const Depot& depot(const std::string& name) const { return lg.depots()[lg.findDepot(name)]; }
};

double meanTrip(const Logistics& lg, char side) {
    const SideStats& s = lg.stats(side);
    return s.arrived > 0 ? s.travelTime / s.arrived : 0;
}

}  // namespace

TEST(logistica_caricamento) {
    Sim s;
    const auto& d = s.lg.depots();
    CHECK(d.size() == 12);
    int u = 0, k = 0, ext = 0;
    for (auto& x : d) {
        u += x.side == 'U';
        k += x.side == 'K';
        ext += x.external;
        CHECK(x.node >= 0);
        if (x.external) CHECK(x.source == -1);
        else {
            CHECK(x.source >= 0);
            if (x.source >= 0) CHECK(d[x.source].name == x.sourceName && d[x.source].side == x.side);
        }
        for (int r = 0; r < kResources; ++r) CHECK_NEAR(x.stock[r], 0.8 * x.capacity[r], 1e-9);
        CHECK_NEAR(x.efficiency(), 1.0, 1e-12);
    }
    CHECK(u == 6 && k == 6 && ext == 2);
    CHECK(s.depot("Hesmovo").external && s.depot("Lavryshopil").external);
    CHECK(s.depot("Bervlivka").sourceName == "Kosogino");
    CHECK(s.depot("Bervlivka").nearFront);
    CHECK(!s.depot("Zhytanivka").nearFront);
    CHECK(std::string(resourceName(Resource::Batterie)) == "batterie");
    CHECK(!s.lg.loadDepots(std::string(MEL_WORLD_DATA) + "/non_esiste.csv"));
    CHECK(s.lg.depots().size() == 12);   // un caricamento fallito non tocca lo stato
    // Ponti dei dati iniziali: 0 e 4 danneggiati ma sulla linea, 2 e 3 distrutti sulla linea, 1 nelle retrovie.
    CHECK(s.lg.repairable(1));
    CHECK(!s.lg.repairable(0) && !s.lg.repairable(2) && !s.lg.repairable(3) && !s.lg.repairable(4));
}

TEST(logistica_dieci_giorni) {
    Sim s;
    std::set<int> seen;
    std::vector<double> minRel(s.lg.depots().size(), 1.0);
    int outOfRange = 0, dayDepartures = 0, nearNight = 0, tooClose = 0, wrongSide = 0;
    double closest = 1e9;
    s.run(10, [&] {
        const auto& d = s.lg.depots();
        for (size_t i = 0; i < d.size(); ++i) {
            for (int r = 0; r < kResources; ++r)
                if (d[i].stock[r] < 0 || d[i].stock[r] > d[i].capacity[r] + 1e-9) ++outOfRange;
            minRel[i] = std::min(minRel[i], d[i].minRelative());
        }
        // Il contesto del passo appena fatto: l'ora all'inizio del passo.
        const double hour = std::fmod(6 + (s.t - 60) / 3600, 24.0);
        const bool night = hour >= 21 || hour < 5;
        for (auto& c : s.lg.convoys()) {
            const Depot& to = d[c.to];
            const Depot& from = d[c.from];
            if (seen.insert(c.id).second && to.nearFront) {
                if (night) ++nearNight;
                else if (!to.anyCritical()) ++dayDepartures;
            }
            if (c.side != to.side || c.side != from.side) ++wrongSide;
            // Lontano dagli estremi il convoglio resta dal proprio lato e a circa 1 km dalla linea.
            const double ends = std::min(std::hypot(c.x - s.net.nodes()[from.node].x, c.y - s.net.nodes()[from.node].y),
                                         std::hypot(c.x - s.net.nodes()[to.node].x, c.y - s.net.nodes()[to.node].y));
            if (ends < 500) continue;
            const double sd = s.net.signedFrontDistance(c.x, c.y, c.side);
            closest = std::min(closest, sd);
            if (sd < 900) ++tooClose;
        }
    });
    CHECK(outOfRange == 0);
    CHECK(dayDepartures == 0);
    CHECK(nearNight > 0);
    CHECK(tooClose == 0);
    CHECK(wrongSide == 0);
    for (char side : {'U', 'K'}) {
        const SideStats& st = s.lg.stats(side);
        CHECK(st.departed >= 4);
        CHECK(st.arrived >= 4);
        CHECK(st.arrived >= st.departed - 3);
        CHECK(st.lost == 0);
        double worst = 1;
        std::string who;
        for (size_t i = 0; i < minRel.size(); ++i) {
            const Depot& d = s.lg.depots()[i];
            if (d.side != side) continue;
            if (d.external) CHECK(minRel[i] > 0.5);   // i nodi esterni restano riforniti
            CHECK(minRel[i] >= 0.15);
            if (minRel[i] < worst) { worst = minRel[i]; who = d.name; }
        }
        REPORT("%c: %d partiti, %d arrivati, viaggio medio %.0f min, scorta minima %.0f %% (%s)\n", side, st.departed,
               st.arrived, meanTrip(s.lg, side) / 60, worst * 100, who.c_str());
    }
    CHECK(s.n("scorta.critica") == 0);
    CHECK(s.n("convoglio.bloccato") == 0);
    CHECK(s.n("convoglio.perso") == 0);
    CHECK(s.n("rifornimento.esterno") >= 36 && s.n("rifornimento.esterno") <= 42);   // 2 siti × 2 al giorno
    CHECK(s.n("convoglio.partito") == s.lg.stats('U').departed + s.lg.stats('K').departed);
    CHECK(s.n("convoglio.arrivato") == s.lg.stats('U').arrived + s.lg.stats('K').arrived);
    REPORT("partenze notturne verso siti entro 8 km: %d; distanza minima dalla linea in viaggio: %.0f m\n", nearNight, closest);
    for (size_t i = 0; i < minRel.size(); ++i)
        REPORT("  %-12s %c  %5.1f km dal fronte, minimo %3.0f %%\n", s.lg.depots()[i].name.c_str(), s.lg.depots()[i].side,
               s.lg.depots()[i].frontDistance / 1000, minRel[i] * 100);
}

TEST(logistica_convoglio_perso) {
    Sim s;
    // Si aspetta il primo convoglio.
    for (int i = 0; i < 20 * 1440 && s.lg.convoys().empty(); ++i) s.step();
    CHECK(!s.lg.convoys().empty());
    if (s.lg.convoys().empty()) return;
    const Convoy c = s.lg.convoys().front();
    const int dest = c.to;
    const Stock before = s.lg.depots()[dest].stock;
    CHECK(!s.lg.destroyConvoy(9999, s.t, s.log));
    CHECK(s.lg.destroyConvoy(c.id, s.t, s.log));
    CHECK(!s.lg.destroyConvoy(c.id, s.t, s.log));   // una volta sola
    s.drain();
    CHECK(s.n("convoglio.perso") == 1);
    CHECK(s.lg.findConvoy(c.id) == nullptr);
    CHECK(s.lg.stats(c.side).lost == 1);
    // Il carico non arriva: la scorta continua a scendere finché non parte il convoglio successivo.
    Stock prev = before;
    int rises = 0, next = -1;
    for (int i = 0; i < 3 * 1440 && next < 0; ++i) {
        s.step();
        const Stock& now = s.lg.depots()[dest].stock;
        for (int r = 0; r < kResources; ++r) rises += now[r] > prev[r] + 1e-12;
        prev = now;
        for (auto& x : s.lg.convoys())
            if (x.to == dest) next = x.id;
    }
    CHECK(rises == 0);
    CHECK(next > c.id);
    CHECK(s.nFor("convoglio.arrivato", "convoglio " + std::to_string(c.id)) == 0);
    // Il successivo arriva e la scorta risale.
    const double low = s.lg.depots()[dest].minRelative();
    for (int i = 0; i < 1440 && s.lg.findConvoy(next); ++i) s.step();
    CHECK(s.nFor("convoglio.arrivato", "convoglio " + std::to_string(next)) == 1);
    CHECK(s.lg.depots()[dest].minRelative() > low + 0.2);
    REPORT("convoglio %d per %s perso; il successivo (%d) riporta la scorta minima dal %.0f %% al %.0f %%\n", c.id,
           s.lg.depots()[dest].name.c_str(), next, low * 100, s.lg.depots()[dest].minRelative() * 100);
}

TEST(logistica_convoglio_colpito) {
    Sim s;
    for (int i = 0; i < 20 * 1440 && s.lg.convoys().empty(); ++i) s.step();
    CHECK(!s.lg.convoys().empty());
    if (s.lg.convoys().empty()) return;
    const Convoy c = s.lg.convoys().front();
    // Colonna di quattro mezzi, l'ultimo è un'autocisterna.
    const int n = 4, tk = 1;
    CHECK(!s.lg.strikeConvoy(9999, 0, n, tk, s.t, s.log));
    CHECK(!s.lg.strikeConvoy(c.id, 7, n, tk, s.t, s.log));    // posto inesistente
    CHECK(s.lg.strikeConvoy(c.id, 1, n, tk, s.t, s.log));     // un autocarro
    CHECK(!s.lg.strikeConvoy(c.id, 1, n, tk, s.t, s.log));    // una volta sola per posto
    const Convoy* k = s.lg.findConvoy(c.id);
    CHECK(k != nullptr);
    if (!k) return;
    CHECK(k->gone == 2u);
    CHECK(std::fabs(k->cargo[0] - c.cargo[0] * 2 / 3) < 1e-6);   // un terzo del carico secco perso
    CHECK(std::fabs(k->cargo[1] - c.cargo[1]) < 1e-9);           // il carburante è sull'autocisterna
    CHECK(k->haltUntil > s.t);
    // Ferma per la sosta, poi riparte.
    const double x0 = k->x, y0 = k->y, tr0 = k->travelled;
    for (int i = 0; i < 10; ++i) s.step();
    k = s.lg.findConvoy(c.id);
    CHECK(k && k->travelled == tr0 && k->x == x0 && k->y == y0);
    for (int i = 0; i < 10 && s.lg.findConvoy(c.id); ++i) s.step();
    k = s.lg.findConvoy(c.id);
    CHECK(!k || k->travelled > tr0);
    // Il salvataggio conserva posti persi, carico perso e sosta.
    if (k) {
        Sim b;
        CHECK(b.lg.deserialize(s.lg.serialize()));
        const Convoy* kb = b.lg.findConvoy(c.id);
        CHECK(kb && kb->gone == k->gone && std::fabs(kb->struck[0] - k->struck[0]) < 1e-6 && std::fabs(kb->haltUntil - k->haltUntil) < 1e-3);
        // L'autocisterna: tutto il carburante perso. Poi gli ultimi due: convoglio perso.
        CHECK(s.lg.strikeConvoy(c.id, 3, n, tk, s.t, s.log));
        k = s.lg.findConvoy(c.id);
        CHECK(k && k->cargo[1] == 0);
        CHECK(s.lg.strikeConvoy(c.id, 0, n, tk, s.t, s.log));
        CHECK(s.lg.strikeConvoy(c.id, 2, n, tk, s.t, s.log));
        CHECK(s.lg.findConvoy(c.id) == nullptr);
        CHECK(s.lg.stats(c.side).lost == 1);
        s.drain();
        CHECK(s.n("convoglio.colpito") == 3 && s.n("convoglio.perso") == 1);
        REPORT("convoglio colpito: sosta di %.0f min, carico secco da %.1f a %.1f t dopo il primo colpo\n", Logistics::kStrikeHalt / 60, c.cargo[0], c.cargo[0] * 2 / 3);
    }
}

TEST(logistica_ponte_sud) {
    Sim s;
    const int koz = s.lg.findDepot("Kozharets");
    CHECK(koz >= 0);
    // Il ponte cade quando Kozharets sta per ordinare.
    for (int i = 0; i < 20 * 1440 && s.lg.depots()[koz].minRelative() > 0.42; ++i) s.step();
    CHECK(s.lg.depots()[koz].minRelative() <= 0.42);
    const double t0 = s.t;
    s.lg.setBridgeState(1, BridgeState::Distrutto, s.t, s.log);
    s.drain();
    CHECK(s.n("ponte.stato") == 1);
    CHECK(s.net.bridges()[1].state == BridgeState::Distrutto);

    double tDamaged = -1, tIntact = -1, minEff = 1;
    int convoysWhileDestroyed = 0;
    s.run(9, [&] {
        const BridgeState b = s.net.bridges()[1].state;
        if (b == BridgeState::Distrutto) {
            for (auto& c : s.lg.convoys()) convoysWhileDestroyed += c.to == koz;
        }
        if (tDamaged < 0 && b == BridgeState::Danneggiato) tDamaged = s.t;
        if (tIntact < 0 && tDamaged >= 0 && b == BridgeState::Intatto) tIntact = s.t;
        minEff = std::min(minEff, s.lg.depots()[koz].efficiency());
    });
    CHECK(convoysWhileDestroyed == 0);
    CHECK(s.nFor("convoglio.bloccato", "Kozharets") == 1);       // una volta sola
    CHECK(s.nFor("scorta.critica", "Kozharets") >= 1);
    CHECK(minEff < 0.4);
    CHECK_RANGE((tDamaged - t0) / kDaySeconds, 3.5, 4.5);        // distrutto → danneggiato in ~4 giorni
    CHECK_RANGE((tIntact - tDamaged) / kDaySeconds, 1.7, 2.3);   // danneggiato → intatto in ~2 giorni
    CHECK(s.nFor("ponte.riparato", "ponte 1") == 2);
    CHECK(s.lg.repairs().empty());
    // Dopo la riparazione i convogli riprendono e la scorta risale.
    int arrivedAfter = 0;
    for (auto& e : s.events)
        if (e.type == "convoglio.arrivato" && e.time > t0 && e.text.find("Kozharets") != std::string::npos) ++arrivedAfter;
    CHECK(arrivedAfter >= 1);
    CHECK(s.lg.depots()[koz].minRelative() > 0.3);
    REPORT("ponte sud: danneggiato dopo %.2f giorni, intatto dopo altri %.2f; efficienza minima di Kozharets %.2f; "
           "bloccati: %d, scorte critiche: %d\n",
           (tDamaged - t0) / kDaySeconds, (tIntact - tDamaged) / kDaySeconds, minEff, s.n("convoglio.bloccato"),
           s.n("scorta.critica"));
}

TEST(logistica_ponte_sulla_linea) {
    Sim s;
    // I ponti 2 e 3 (Ryzhanyne) sono sulla linea: nessuna fazione li ripara, nemmeno dopo un cambio di stato.
    s.lg.setBridgeState(2, BridgeState::Danneggiato, s.t, s.log);
    s.run(12);
    CHECK(s.net.bridges()[2].state == BridgeState::Danneggiato);
    CHECK(s.net.bridges()[3].state == BridgeState::Distrutto);
    CHECK(s.net.bridges()[0].state == BridgeState::Danneggiato);   // diga di Dovzhanyn, sulla linea
    CHECK(s.net.bridges()[4].state == BridgeState::Danneggiato);
    CHECK(s.n("ponte.riparato") == 0);
    CHECK(s.lg.repairs().empty());
    // Un ponte delle retrovie soltanto danneggiato torna intatto in ~2 giorni.
    Sim q;
    q.lg.setBridgeState(1, BridgeState::Danneggiato, q.t, q.log);
    q.run(1.5);
    CHECK(q.lg.repairs().size() == 1);
    CHECK(q.net.bridges()[1].state == BridgeState::Danneggiato);
    q.run(1.0);
    CHECK(q.net.bridges()[1].state == BridgeState::Intatto);
    CHECK(q.n("ponte.riparato") == 1);
}

TEST(logistica_attivita) {
    Sim calm, busy;
    busy.lg.setActivity('U', 3);
    busy.lg.setActivity('K', 7);    // limitata a 3…
    CHECK_NEAR(busy.lg.activity('K'), 3.0, 1e-12);
    busy.lg.setActivity('K', 1);    // …ma qui resta normale
    // Consumo di sei ore senza arrivi: il triplo.
    const int ber = calm.lg.findDepot("Bervlivka");
    const double start = calm.lg.depots()[ber].stock[0];
    calm.run(0.25);
    busy.run(0.25);
    CHECK_NEAR(start - calm.lg.depots()[ber].stock[0], 1.5, 1e-6);
    CHECK_NEAR(start - busy.lg.depots()[ber].stock[0], 4.5, 1e-6);
    calm.run(13.75);
    busy.run(13.75);
    CHECK(busy.lg.stats('U').departed > calm.lg.stats('U').departed * 3 / 2);
    CHECK(std::abs(busy.lg.stats('K').departed - calm.lg.stats('K').departed) <= 1);
    REPORT("14 giorni, lato U: %d convogli ad attività 1, %d ad attività 3 (scorte critiche: %d)\n", calm.lg.stats('U').departed,
           busy.lg.stats('U').departed, busy.n("scorta.critica"));
    // Attività 0: nessun consumo.
    Sim idle;
    idle.lg.setActivity('U', 0);
    idle.run(2);
    CHECK_NEAR(idle.lg.depots()[ber].stock[0], start, 1e-9);
}

TEST(logistica_fango) {
    Sim dry, wet;
    wet.mud = 1;
    dry.run(12);
    wet.run(12);
    for (char side : {'U', 'K'}) {
        CHECK(dry.lg.stats(side).arrived > 0 && wet.lg.stats(side).arrived > 0);
        CHECK(meanTrip(wet.lg, side) > meanTrip(dry.lg, side) * 1.1);
    }
    REPORT("viaggio medio asciutto / fango 1: U %.0f / %.0f min, K %.0f / %.0f min\n", meanTrip(dry.lg, 'U') / 60,
           meanTrip(wet.lg, 'U') / 60, meanTrip(dry.lg, 'K') / 60, meanTrip(wet.lg, 'K') / 60);
}

TEST(logistica_determinismo) {
    Sim a(77), b(77), c(78);
    a.run(6);
    b.run(6);
    c.run(6);
    CHECK(a.lg.serialize() == b.lg.serialize());
    CHECK(a.events.size() == b.events.size());
    CHECK(a.lg.serialize() != c.lg.serialize());   // un altro seme cambia gli orari dei rifornimenti
    // Un passo lungo equivale ai suoi sotto-passi da 60 s (qui il giorno e la notte cambiano a ore intere).
    Sim d(77);
    d.run(6, [] {}, 3600);
    CHECK(d.lg.stats('U').departed == a.lg.stats('U').departed);
    CHECK(d.lg.stats('K').arrived == a.lg.stats('K').arrived);
    const int ber = a.lg.findDepot("Bervlivka");
    CHECK_NEAR(d.lg.depots()[ber].stock[0], a.lg.depots()[ber].stock[0], 1e-6);
}

TEST(logistica_salvataggio) {
    Sim a(31);
    a.mud = 0.4;
    // Uno stato ricco: ponte sud distrutto (riparazione in corso, ordini bloccati) e almeno due convogli in viaggio.
    a.run(2.5);
    a.lg.setBridgeState(1, BridgeState::Distrutto, a.t, a.log);
    a.lg.setActivity('U', 2);
    for (int i = 0; i < 10 * 1440 && a.lg.convoys().size() < 2; ++i) a.step();
    CHECK(a.lg.convoys().size() >= 2);
    CHECK(!a.lg.repairs().empty());
    const std::string saved = a.lg.serialize(), savedNet = a.net.serialize();
    // Formato: nessuna riga che inizi con "[" o "CHECKSUM", nessuna riga vuota.
    size_t pos = 0;
    int lines = 0;
    while (pos < saved.size()) {
        const size_t end = saved.find('\n', pos);
        const std::string line = saved.substr(pos, end - pos);
        CHECK(!line.empty() && line[0] != '[' && line.rfind("CHECKSUM", 0) != 0);
        ++lines;
        pos = end == std::string::npos ? saved.size() : end + 1;
    }
    CHECK(lines >= 2 + 2 + 12 + 2 + 1);

    Sim b(999);   // altro seme: lo stato del generatore viene dal salvataggio
    b.mud = a.mud;
    b.t = a.t;
    CHECK(b.net.deserialize(savedNet));
    CHECK(b.lg.deserialize(saved));
    CHECK(b.lg.serialize() == saved);
    CHECK(b.lg.convoys().size() == a.lg.convoys().size());
    CHECK_NEAR(b.lg.convoys()[0].x, a.lg.convoys()[0].x, 1e-9);
    CHECK_NEAR(b.lg.convoys()[0].route.length, a.lg.convoys()[0].route.length, 1e-6);
    const size_t mark = a.events.size();
    a.run(8);
    b.run(8);
    CHECK(a.lg.serialize() == b.lg.serialize());
    CHECK(a.net.serialize() == b.net.serialize());
    CHECK(a.events.size() - mark == b.events.size());
    bool same = a.events.size() - mark == b.events.size();
    for (size_t i = 0; same && i < b.events.size(); ++i)
        same = a.events[mark + i].type == b.events[i].type && a.events[mark + i].time == b.events[i].time &&
               a.events[mark + i].text == b.events[i].text;
    CHECK(same);
    CHECK(a.n("ponte.riparato") >= 1);

    // Testo guasto: rifiutato senza toccare lo stato.
    const std::string keep = b.lg.serialize();
    CHECK(!b.lg.deserialize("DEPOSITO\tHesmovo\t1\n"));
    CHECK(!b.lg.deserialize(""));
    std::string broken = saved;
    broken.replace(broken.find("DEPOSITO\tHesmovo"), 16, "DEPOSITO\tNessuno");
    CHECK(!b.lg.deserialize(broken));
    CHECK(b.lg.serialize() == keep);
}

TEST(logistica_prestazioni) {
    Sim s;
    const auto t0 = std::chrono::steady_clock::now();
    s.run(30);
    const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    CHECK(sec < 2.0);
    REPORT("30 giorni a passi di 60 s in %.0f ms (%d convogli partiti)\n", sec * 1000,
           s.lg.stats('U').departed + s.lg.stats('K').departed);
}
