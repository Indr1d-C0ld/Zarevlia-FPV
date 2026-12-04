// Guerra elettronica e squadre droni: schieramento, orari, spostamenti, scoperta, ritiro con la linea, salvataggio.
#include "mel/world/electronic.hpp"
#include <chrono>
#include <functional>
#include <map>
#include "test.hpp"
using namespace mel::world;

namespace {

constexpr double kDay = 86400, kHour = 3600;

Network loadedNet() {
    Network n;
    CHECK(n.load(MEL_WORLD_DATA));
    return n;
}

// Orologio finto: si parte a mezzanotte, notte dalle 21 alle 5.
struct Clock {
    double activityU = 1, activityK = 1;
    ElectronicContext at(double t) const {
        ElectronicContext c;
        c.time = t;
        c.hour = std::fmod(t / kHour, 24.0);
        c.night = c.hour < 5 || c.hour >= 21;
        c.activityU = activityU;
        c.activityK = activityK;
        return c;
    }
};

void run(Electronic& e, const Clock& clock, EventLog& log, double t0, double t1, double dt,
         const std::function<void(const ElectronicContext&)>& each = {}) {
    for (double t = t0 + dt; t <= t1 + 1e-6; t += dt) {
        const ElectronicContext c = clock.at(t);
        e.step(c, dt, log);
        if (each) each(c);
    }
}

bool isRoadNode(const Network& n, int node) {
    if (node < 0 || n.nodes()[node].rail) return false;
    for (auto& e : n.edges())
        if ((e.a == node || e.b == node) && e.type != RoadType::Ferrovia) return true;
    return false;
}

// Fermi: nodo stradale, proprio lato, fascia giusta; distanza minima fra attori dello stesso tipo e lato.
void checkDeployment(const Network& n, const Electronic& e, double minSpacing) {
    for (auto& a : e.actors()) {
        if (a.moving) continue;
        double lo, hi;
        Electronic::frontRange(a, lo, hi);
        CHECK(isRoadNode(n, a.node));
        CHECK(n.sideOf(a.x, a.y) == a.side);
        CHECK_RANGE(n.signedFrontDistance(a.x, a.y, a.side), lo, hi);
        CHECK(lo >= 1000 && hi <= 6000);
        for (auto& b : e.actors())
            if (b.id > a.id && !b.moving && b.kind == a.kind && b.side == a.side)
                CHECK(std::hypot(a.x - b.x, a.y - b.y) >= minSpacing);
    }
}

}  // namespace

TEST(elettronica_schieramento_iniziale) {
    Network n = loadedNet();
    Electronic e(n);
    e.init();
    CHECK(e.count(ActorKind::Disturbatore, 'U') == 10);
    CHECK(e.count(ActorKind::Goniometro, 'U') == 5);
    CHECK(e.count(ActorKind::SquadraDroni, 'U') == 4);
    CHECK(e.count(ActorKind::Disturbatore, 'K') == 5);
    CHECK(e.count(ActorKind::Goniometro, 'K') == 3);
    CHECK(e.count(ActorKind::SquadraDroni, 'K') == 12);
    CHECK(std::string(bandName(Band::Mhz900)) == "900 MHz" && std::string(bandName(Band::Ghz24)) == "2,4 GHz");
    CHECK(std::string(bandName(Band::Ghz58)) == "5,8 GHz" && std::string(bandName(Band::Gnss)) == "GNSS");
    CHECK(std::string(actorKindName(ActorKind::SquadraDroni)) == "squadra droni");
    checkDeployment(n, e, Electronic::kMinSpacing);
    int gnss = 0, trench = 0, id = 0;
    for (auto& a : e.actors()) {
        CHECK(a.id == ++id && e.find(a.id) == &a);
        CHECK(a.level >= 1 && a.level <= 3 && !a.moving && !a.detected);
        CHECK_RANGE(a.nextMove, 0.3 * kDay, 3 * kDay);
        const double d = n.signedFrontDistance(a.x, a.y, a.side);
        if (a.kind == ActorKind::Disturbatore) {
            if (a.band == Band::Gnss) { ++gnss; CHECK(a.level == 3); CHECK_RANGE(d, 4000, 6000); }
            else { ++trench; CHECK(a.level <= 2); }
            if (a.level == 1) CHECK_RANGE(d, 1000, 2500);
        }
        if (a.kind == ActorKind::Goniometro) CHECK_RANGE(d, 2000, 4000);
        if (a.kind == ActorKind::SquadraDroni) CHECK_RANGE(d, 2000, 5000);
        const int p = e.nearestPlace(a);
        REPORT("%2d %-13s %c  %-7s liv %d  fronte %4.1f km  %s (%.1f km)\n", a.id, actorKindName(a.kind), a.side,
               a.kind == ActorKind::SquadraDroni ? "-" : bandName(a.band), a.level, d / 1000,
               p >= 0 ? n.places()[p].name.c_str() : "-",
               p >= 0 ? std::hypot(n.places()[p].x - a.x, n.places()[p].y - a.y) / 1000 : 0.0);
    }
    CHECK(gnss == 3 && trench == 12);
    CHECK(e.find(999) == nullptr);
    // Distribuiti lungo la linea: gli attori di ogni lato coprono gran parte della mappa.
    for (char side : {'U', 'K'}) {
        double minY = 1e9, maxY = -1e9, minX = 1e9, maxX = -1e9;
        for (auto& a : e.actors())
            if (a.side == side) {
                minY = std::min(minY, a.y); maxY = std::max(maxY, a.y);
                minX = std::min(minX, a.x); maxX = std::max(maxX, a.x);
            }
        REPORT("%c: x %.1f–%.1f km, y %.1f–%.1f km\n", side, minX / 1000, maxX / 1000, minY / 1000, maxY / 1000);
        double cy0 = 1e9, cy1 = -1e9, cx0 = 1e9, cx1 = -1e9;
        for (int i = 0; i < static_cast<int>(n.nodes().size()); ++i) {
            const double d = n.signedFrontDistance(n.nodes()[i].x, n.nodes()[i].y, side);
            if (!isRoadNode(n, i) || d < 1000 || d > 6000) continue;
            cy0 = std::min(cy0, n.nodes()[i].y); cy1 = std::max(cy1, n.nodes()[i].y);
            cx0 = std::min(cx0, n.nodes()[i].x); cx1 = std::max(cx1, n.nodes()[i].x);
        }
        REPORT("%c nodi stradali a 1–6 km: x %.1f–%.1f km, y %.1f–%.1f km\n", side, cx0 / 1000, cx1 / 1000, cy0 / 1000, cy1 / 1000);
        CHECK((maxY - minY) + (maxX - minX) > 0.7 * ((cy1 - cy0) + (cx1 - cx0)));   // gran parte del tratto con strade
    }
}

TEST(elettronica_dieci_giorni_spostamenti_ed_eventi) {
    Network n = loadedNet();
    Electronic e(n);
    e.init();
    EventLog log;
    Clock clock;
    std::map<std::string, int> types;
    size_t seen = 0;
    int crossed = 0, movingActive = 0, nightStarts = 0, starts = 0;
    std::vector<char> wasMoving(e.actors().size(), 0);
    run(e, clock, log, 0, 10 * kDay, 60, [&](const ElectronicContext& c) {
        for (size_t i = 0; i < e.actors().size(); ++i) {
            const ElectronicActor& a = e.actors()[i];
            const double d = n.signedFrontDistance(a.x, a.y, a.side);
            if (d <= 0 || (!a.moving && d <= Electronic::kMinFront)) ++crossed;
            if (a.moving && a.active) ++movingActive;
            if (a.moving && !wasMoving[i]) { ++starts; nightStarts += c.night; }
            wasMoving[i] = a.moving;
        }
        for (; seen < log.total(); ++seen) ++types[log.events()[log.events().size() - (log.total() - seen)].type];
    });
    CHECK(crossed == 0);
    CHECK(movingActive == 0);
    int minMoves = 1000, maxMoves = 0;
    for (auto& a : e.actors()) { minMoves = std::min(minMoves, a.moves); maxMoves = std::max(maxMoves, a.moves); }
    CHECK(minMoves >= 1);
    CHECK(maxMoves <= 10);
    checkDeployment(n, e, Electronic::kMinSpacing);
    const double perDay = static_cast<double>(log.total()) / 10;
    REPORT("eventi al giorno %.1f (acceso %.1f, spostato %.1f); spostamenti per attore %d–%d, di notte %d su %d\n", perDay,
           types["ge.acceso"] / 10.0, types["ge.spostato"] / 10.0, minMoves, maxMoves, nightStarts, starts);
    CHECK(perDay < 60);
    CHECK_RANGE(types["ge.acceso"] / 10.0, 5, 35);
    CHECK_RANGE(types["ge.spostato"] / 10.0, 39 / 3.2, 39.0);
    CHECK(types["ge.ritirato"] == 0);
    CHECK(nightStarts > starts * 0.6);
    for (auto& ev : log.events()) {
        CHECK(ev.text.find('\t') == std::string::npos && !ev.text.empty());
        CHECK(e.find(static_cast<int>(ev.value)) != nullptr);
    }
}

TEST(elettronica_orari_e_attivita) {
    Network n = loadedNet();
    double prev = 0;
    for (double act : {0.5, 1.0, 2.5}) {
        Electronic e(n);
        e.init();
        EventLog log;
        Clock clock;
        clock.activityU = clock.activityK = act;
        double on[3] = {}, tot[3] = {}, heavyOn = 0, heavyTot = 0, sqDay = 0, sqDayTot = 0, sqNight = 0, sqNightTot = 0;
        run(e, clock, log, 0, 6 * kDay, 60, [&](const ElectronicContext& c) {
            for (auto& a : e.actors()) {
                const int k = static_cast<int>(a.kind);
                if (a.kind == ActorKind::Disturbatore && a.level >= 2) { heavyOn += a.active; ++heavyTot; continue; }
                on[k] += a.active;
                ++tot[k];
                if (a.kind == ActorKind::SquadraDroni) {
                    const bool day = c.hour >= 6 && c.hour < 20, deep = c.hour < 4 || c.hour >= 23;
                    if (day) { sqDay += a.active; ++sqDayTot; }
                    if (deep) { sqNight += a.active; ++sqNightTot; }
                }
            }
        });
        const double trench = on[0] / tot[0], heavy = heavyOn / heavyTot, gon = on[1] / tot[1];
        const double day = sqDay / sqDayTot, night = sqNight / sqNightTot;
        REPORT("attività %.1f: disturbatori liv 1 accesi %2.0f %%, liv 2–3 %2.0f %%, goniometri %2.0f %%, squadre giorno %2.0f %% notte %2.0f %%\n",
               act, 100 * trench, 100 * heavy, 100 * gon, 100 * day, 100 * night);
        CHECK_RANGE(trench, 0.08, 0.80);
        CHECK(trench > prev + 0.05);
        prev = trench;
        if (act == 1.0) { CHECK_RANGE(trench, 0.22, 0.48); CHECK_RANGE(heavy, 0.10, 0.45); }
        CHECK(gon > 0.85);
        CHECK(day > 0.3);
        CHECK(day > 2.5 * night);
    }
}

TEST(elettronica_scoperto_cambia_posto) {
    Network n = loadedNet();
    Electronic e(n);
    e.init();
    EventLog log;
    Clock clock;
    run(e, clock, log, 0, 2 * kHour, 60);
    // I primi fermi con il cambio di posto ancora lontano: un disturbatore, un goniometro, una squadra.
    std::vector<int> ids;
    for (ActorKind k : {ActorKind::Disturbatore, ActorKind::Goniometro, ActorKind::SquadraDroni})
        for (auto& a : e.actors())
            if (a.kind == k && !a.moving && a.nextMove > 12 * kHour) { ids.push_back(a.id); break; }
    CHECK(ids.size() == 3);
    std::vector<int> startNode, startMoves;
    for (int id : ids) {
        startNode.push_back(e.find(id)->node);
        startMoves.push_back(e.find(id)->moves);
        CHECK(e.markDetected(id, 2 * kHour, log));
        CHECK(e.find(id)->detected);
        CHECK(!e.markDetected(id, 2 * kHour, log));   // già scoperto
        CHECK_RANGE(e.find(id)->nextMove - 2 * kHour, 1 * kHour, 3 * kHour);
    }
    CHECK(!e.markDetected(999, 2 * kHour, log));
    CHECK(log.count("ge.scoperto") == 3);
    std::vector<double> left(ids.size(), -1);
    run(e, clock, log, 2 * kHour, 6 * kHour, 60, [&](const ElectronicContext& c) {
        for (size_t i = 0; i < ids.size(); ++i)
            if (left[i] < 0 && e.find(ids[i])->moving) left[i] = c.time;
    });
    for (size_t i = 0; i < ids.size(); ++i) {
        const ElectronicActor& a = *e.find(ids[i]);
        CHECK_RANGE(left[i] - 2 * kHour, 1 * kHour, 3 * kHour);
        CHECK(!a.detected && !a.moving);
        CHECK(a.node != startNode[i] && a.moves == startMoves[i] + 1);
        const double moved = std::hypot(a.x - n.nodes()[startNode[i]].x, a.y - n.nodes()[startNode[i]].y);
        CHECK_RANGE(moved, 500, 8000);
        REPORT("%s %d scoperto: partito dopo %.1f h, nuova postazione a %.1f km\n", actorKindName(a.kind), a.id,
               (left[i] - 2 * kHour) / kHour, moved / 1000);
    }
}

TEST(elettronica_ritiro_quando_la_linea_avanza) {
    Network n = loadedNet();
    Electronic e(n);
    e.init();
    EventLog log;
    Clock clock;
    run(e, clock, log, 0, 6 * kHour, 60);
    auto line = n.front();
    for (auto& p : line) p.first += 3000;   // la linea avanza di 3 km verso est, dentro il territorio dell'Unione
    int exposed = 0;
    CHECK(n.setFront(line));
    for (auto& a : e.actors())
        if (a.side == 'U' && !e.valid(a)) ++exposed;
    CHECK(exposed >= 5);
    double settled = -1;
    run(e, clock, log, 6 * kHour, 10 * kHour, 60, [&](const ElectronicContext& c) {
        if (settled >= 0) return;
        for (auto& a : e.actors())
            if (a.side == 'U' && (a.moving || !e.valid(a))) return;
        settled = c.time;
    });
    CHECK(settled > 0);
    CHECK(static_cast<int>(log.count("ge.ritirato")) >= exposed);
    int retreatedK = 0;
    for (auto& ev : log.events())
        if (ev.type == "ge.ritirato" && e.find(static_cast<int>(ev.value))->side == 'K') ++retreatedK;
    CHECK(retreatedK == 0);
    for (auto& a : e.actors()) {
        if (a.moving) continue;
        CHECK(e.valid(a));
        CHECK(n.sideOf(a.x, a.y) == a.side);
    }
    REPORT("linea +3 km a est: %d attori dell'Unione esposti, %zu ritiri, tutti a posto dopo %.0f minuti\n", exposed,
           log.count("ge.ritirato"), (settled - 6 * kHour) / 60);
    // Nei giorni seguenti Kestria si riporta sotto la nuova linea e tutti tornano nelle proprie fasce.
    run(e, clock, log, 10 * kHour, 5 * kDay, 60);
    int inRange = 0, total = 0;
    for (auto& a : e.actors()) {
        if (a.moving) continue;
        double lo, hi;
        Electronic::frontRange(a, lo, hi);
        const double d = n.signedFrontDistance(a.x, a.y, a.side);
        CHECK(d > Electronic::kMinFront);
        ++total;
        inRange += d >= lo && d <= hi;
        CHECK_RANGE(d, lo, hi + 1000);   // ripiego su rete rada: fino a 1 km oltre la fascia
    }
    REPORT("dopo 5 giorni: %d attori fermi su %d nella propria fascia\n", inRange, total);
    CHECK(inRange >= total * 3 / 4);
}

TEST(elettronica_attivi_vicini) {
    Network n = loadedNet();
    Electronic e(n);
    e.init();
    EventLog log;
    Clock clock;
    run(e, clock, log, 0, 10 * kHour, 60);
    int activeU = 0, activeK = 0;
    for (auto& a : e.actors()) (a.side == 'U' ? activeU : activeK) += a.active;
    CHECK(activeU > 3 && activeK > 3);
    CHECK(static_cast<int>(e.activeNear(16000, 16000, 1e6, 'U').size()) == activeU);
    CHECK(static_cast<int>(e.activeNear(16000, 16000, 1e6, 'K').size()) == activeK);
    CHECK(static_cast<int>(e.activeNear(16000, 16000, 1e6, 0).size()) == activeU + activeK);
    for (auto& a : e.actors()) {
        const auto near = e.activeNear(a.x, a.y, 3000, a.side);
        const bool listed = std::find(near.begin(), near.end(), a.id) != near.end();
        CHECK(listed == a.active);
        for (int id : near) {
            const ElectronicActor& b = *e.find(id);
            CHECK(b.active && b.side == a.side && std::hypot(b.x - a.x, b.y - a.y) <= 3000);
        }
        CHECK(e.activeNear(a.x, a.y, 10, a.side == 'U' ? 'K' : 'U').empty());
    }
}

TEST(elettronica_determinismo) {
    Network n = loadedNet();
    auto play = [&](uint64_t seed) {
        Electronic e(n, seed);
        e.init();
        const std::string start = e.serialize();
        EventLog log;
        run(e, Clock{}, log, 0, 3 * kDay, 60);
        return start + e.serialize() + std::to_string(log.total());
    };
    CHECK(play(41) == play(41));
    CHECK(play(41) != play(42));
    Electronic e(n);
    e.init();
    const std::string first = e.serialize();
    EventLog log;
    run(e, Clock{}, log, 0, kDay, 60);
    e.init();   // rifare lo schieramento riporta allo stato iniziale
    CHECK(e.serialize() == first);
}

TEST(elettronica_salva_e_carica_in_viaggio) {
    Network n = loadedNet();
    Electronic a(n);
    a.init();
    EventLog logA, logB;
    Clock clock;
    double t = 0;
    int moving = 0;
    for (; t < 4 * kDay && moving < 2; t += 60) {   // fino a un momento con almeno due attori in viaggio
        a.step(clock.at(t + 60), 60, logA);
        moving = 0;
        for (auto& x : a.actors()) moving += x.moving;
    }
    CHECK(moving >= 2);
    CHECK(a.markDetected([&] { for (auto& x : a.actors()) if (!x.moving) return x.id; return -1; }(), t, logA));
    const std::string saved = a.serialize();
    std::istringstream lines(saved);
    std::string line;
    size_t count = 0;
    while (std::getline(lines, line)) {
        ++count;
        CHECK(!line.empty() && line[0] != '[' && line.rfind("CHECKSUM", 0) != 0);
    }
    CHECK(count == a.actors().size() + 1);
    Electronic b(n, 7);   // seme diverso: lo stato viene tutto dal salvataggio
    CHECK(b.deserialize(saved));
    CHECK(b.serialize() == saved);
    logB = logA;
    run(a, clock, logA, t, t + 3 * kDay, 60);
    run(b, clock, logB, t, t + 3 * kDay, 60);
    CHECK(a.serialize() == b.serialize());
    CHECK(logA.total() == logB.total());
    CHECK(logA.events().back().text == logB.events().back().text);
    // Testi guasti: rifiutati senza toccare lo stato.
    const std::string before = b.serialize();
    CHECK(!b.deserialize(""));
    CHECK(!b.deserialize("ATTORE\t1\t0\n"));
    CHECK(!b.deserialize("GE\t5\t1\t2\t3\t4\nATTORE\t1\t9\tU\t0\t1\t0\t0\t0\t0\t0\t0\t0\t0\t-1\t0\t0\t0\t0\t-\n"));
    CHECK(!b.deserialize("GE\t5\t1\t2\t3\t4\nATTORE\t1\t0\tU\t0\t1\t0\t0\t99999\t0\t0\t0\t0\t0\t-1\t0\t0\t0\t0\t-\n"));
    CHECK(!b.deserialize(saved + "ALTRO\t1\n"));
    CHECK(b.serialize() == before);
}

TEST(elettronica_passi_lunghi) {
    Network n = loadedNet();
    Electronic e(n);
    e.init();
    EventLog log;
    Clock clock;
    int crossed = 0;
    run(e, clock, log, 0, 10 * kDay, 1800, [&](const ElectronicContext&) {
        for (auto& a : e.actors()) crossed += n.signedFrontDistance(a.x, a.y, a.side) <= 0;
    });
    CHECK(crossed == 0);
    for (auto& a : e.actors()) CHECK(a.moves >= 1);
    CHECK(static_cast<double>(log.total()) / 10 < 60);
    checkDeployment(n, e, Electronic::kMinSpacing);
}

TEST(elettronica_prestazioni) {
    Network n = loadedNet();
    Electronic e(n);
    e.init();
    EventLog log;
    const auto t0 = std::chrono::steady_clock::now();
    run(e, Clock{}, log, 0, 30 * kDay, 60);
    const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    REPORT("30 giorni a passi di 60 s: %.3f s, %zu eventi\n", s, log.total());
    CHECK(s < 2.0);
}
