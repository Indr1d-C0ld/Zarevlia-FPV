// Fronte dinamico: soglia, limiti di velocità e di fascia, regolarizzazione, località che cambiano lato, salvataggio.
// Le pressioni sono imposte dalla prova (la regia ha le sue prove in test_factions.cpp).
#include "mel/world/front.hpp"
#include <cmath>
#include <map>
#include "mel/world/text.hpp"
#include "test.hpp"
using namespace mel::world;

namespace {

constexpr double kDaySeconds = 86400;

struct FrontSim {
    Network net;
    Front front;
    EventLog log;
    double t = 0;
    std::vector<Event> events;
    double maxStepMove = 0;   // spostamento più grande di un punto in un passo (m)
    double maxBend = 0;       // differenza più grande fra punti vicini (m)

    FrontSim() : front(net) {
        CHECK(net.load(MEL_WORLD_DATA));
        CHECK(front.init());
    }
    FrontSim(const FrontSim&) = delete;
    FrontSim& operator=(const FrontSim&) = delete;

    void run(double days, const std::vector<double>& pu, const std::vector<double>& pk, double dt = 3600) {
        const double end = t + days * kDaySeconds;
        std::vector<double> before(front.points());
        while (t < end - 1e-6) {
            for (int i = 0; i < front.points(); ++i) before[i] = front.shift(i);
            t += dt;
            CommandContext c;
            c.time = t;
            front.step(pu, pk, dt, c, log);
            for (int i = 0; i < front.points(); ++i) {
                maxStepMove = std::max(maxStepMove, std::fabs(front.shift(i) - before[i]));
                if (i) maxBend = std::max(maxBend, std::fabs(front.shift(i) - front.shift(i - 1)));
            }
            for (auto& e : log.events()) events.push_back(e);
            log.clear();
        }
    }
    int n(const std::string& type, const std::string& subject = {}) const {
        int k = 0;
        for (auto& e : events) k += e.type == type && (subject.empty() || e.subject == subject);
        return k;
    }
};

std::vector<double> flat(const Front& f, double v) { return std::vector<double>(f.sectors(), v); }

}  // namespace

TEST(fronte_inizio) {
    FrontSim s;
    CHECK(s.front.points() == 13 && s.front.sectors() == 12);
    CHECK(s.net.front() == s.net.originalFront());
    CHECK_NEAR(s.front.maxShift(), 0, 0);
    double total = 0;
    for (int k = 0; k < s.front.sectors(); ++k) {
        CHECK_RANGE(s.front.length(k), 2000, 4500);
        CHECK(s.front.sectorAt(s.front.midX(k), s.front.midY(k)) == k);
        total += s.front.length(k);
    }
    CHECK_RANGE(total, 34000, 40000);
    // Lato delle località all'inizio: come nei dati per quelle non contese.
    for (size_t i = 0; i < s.net.places().size(); ++i) {
        const Place& p = s.net.places()[i];
        if (p.side != 'F') CHECK(s.front.placeSide(static_cast<int>(i)) == p.side);
    }
    CHECK(s.front.sectorAt(22000, 31000) == 0 && s.front.sectorAt(31000, 9000) == 11);
}

TEST(fronte_senza_squilibrio_fermo) {
    FrontSim s;
    s.run(30, flat(s.front, 1.6), flat(s.front, 1.6));
    CHECK_NEAR(s.front.maxShift(), 0, 0);
    // Uno squilibrio sotto la soglia (1,3 contro 1: 0,13) non muove la linea nemmeno in un mese.
    s.run(30, flat(s.front, 1.3), flat(s.front, 1.0));
    CHECK_NEAR(s.front.maxShift(), 0, 0);
    CHECK(s.net.front() == s.net.originalFront());
    CHECK(s.events.empty());
    CHECK_NEAR(s.front.imbalance(3), 0.3 / 2.3, 1e-3);
    CHECK_NEAR(s.front.pressureU(3), 1.3, 0);
    CHECK_NEAR(s.front.pressureK(3), 1.0, 0);
}

TEST(fronte_avanza_con_pressione_doppia) {
    FrontSim s;
    const int ryz = s.net.findPlace("Ryzhanyne");
    CHECK(ryz >= 0 && s.front.placeSide(ryz) == 'K');   // sta sulla linea dei dati
    // Punto di prova: 600 m dentro Kestria davanti al settore 2.
    const double px = s.front.midX(2) - 600, py = s.front.midY(2);
    CHECK(s.net.sideOf(px, py) == 'K');
    s.run(1, flat(s.front, 2), flat(s.front, 1));
    CHECK_NEAR(s.front.maxShift(), 0, 0);               // lo squilibrio deve durare: il primo giorno niente
    s.run(9, flat(s.front, 2), flat(s.front, 1));
    CHECK_RANGE(s.front.displacement(5), 300, 10 * Front::kMaxSpeed);
    CHECK(s.front.trend(5) > 50 && s.front.trend(5) <= Front::kMaxSpeed + 1e-6);
    CHECK(s.net.sideOf(px, py) == 'U');                 // la rete segue la linea
    CHECK(s.net.front() == s.front.line());
    CHECK(s.n("fronte.localita", "Ryzhanyne") == 1);
    CHECK(s.front.placeSide(ryz) == 'U');
    s.run(50, flat(s.front, 2), flat(s.front, 1));
    for (int i = 0; i < s.front.points(); ++i) CHECK_NEAR(s.front.shift(i), Front::kMaxShift, 1e-6);   // fascia di ±4 km
    CHECK(s.maxStepMove <= Front::kMaxSpeed / 24 + 1e-6);   // passi di un'ora: mai oltre 150 m al giorno
    // Al più un evento di movimento al giorno per settore, con lo spostamento.
    for (int k = 0; k < s.front.sectors(); ++k) {
        const int n = s.n("fronte.movimento", "settore " + std::to_string(k));
        CHECK(n >= 20 && n <= 60);
    }
    double last = -1;
    for (auto& e : s.events)
        if (e.type == "fronte.movimento" && e.subject == "settore 4") {
            if (last >= 0) CHECK(e.time - last >= Front::kReportInterval - 1e-6);
            last = e.time;
            CHECK_RANGE(e.value, 0, Front::kMaxShift);
        }
    REPORT("pressione doppia: %.0f m dopo 60 giorni, passo massimo %.2f m/h, %d eventi di movimento\n", s.front.displacement(5),
           s.maxStepMove, s.n("fronte.movimento"));
}

TEST(fronte_kestria_avanza_e_localita) {
    FrontSim s;
    const int yav = s.net.findPlace("Yavalivtsi");
    CHECK(yav >= 0 && s.front.placeSide(yav) == 'U');
    s.run(45, flat(s.front, 1), flat(s.front, 2));
    CHECK(s.front.displacement(4) < -3000 && s.front.displacement(4) >= -Front::kMaxShift);
    CHECK(s.n("fronte.localita", "Yavalivtsi") == 1);
    CHECK(s.front.placeSide(yav) == 'K' && s.net.sideOf(s.net.places()[yav].x, s.net.places()[yav].y) == 'K');
    for (auto& e : s.events)
        if (e.type == "fronte.localita" && e.subject == "Yavalivtsi") CHECK(e.value == -1);
    // Poi l'Unione riprende terreno: la località torna dal suo lato.
    s.run(60, flat(s.front, 2), flat(s.front, 1));
    CHECK(s.n("fronte.localita", "Yavalivtsi") == 2 && s.front.placeSide(yav) == 'U');
    CHECK(s.maxStepMove <= Front::kMaxSpeed / 24 + 1e-6);
}

TEST(fronte_regolarizzazione) {
    FrontSim s;
    // Squilibrio forte solo nei settori 4–6: i punti spinti non si staccano dai vicini di più di 1500 m.
    auto pu = flat(s.front, 1.0), pk = flat(s.front, 1.0);
    pu[4] = pu[5] = pu[6] = 4.0;
    s.run(80, pu, pk);
    CHECK(s.front.shift(5) > 1000);
    CHECK(s.maxBend <= Front::kMaxBend + 1e-6);
    CHECK_NEAR(s.front.shift(0), 0, 0);
    CHECK_NEAR(s.front.shift(12), 0, 0);
    CHECK(s.front.shift(5) <= 3 * Front::kMaxBend + 1e-6);   // tre punti dal più vicino punto fermo
    // setShift di prova rispetta la fascia.
    s.front.setShift(0, 9000);
    CHECK_NEAR(s.front.shift(0), Front::kMaxShift, 0);
    REPORT("regolarizzazione: spostamenti dei punti 3…8 =");
    for (int i = 3; i <= 8; ++i) std::printf(" %.0f", s.front.shift(i));
    std::printf(" m, piega massima %.0f m\n", s.maxBend);
}

TEST(fronte_salva_carica) {
    FrontSim a;
    auto pu = flat(a.front, 1.0), pk = flat(a.front, 1.0);
    pu[2] = 2.5;
    pk[9] = 2.5;
    a.run(12, pu, pk);
    CHECK(a.front.shift(2) > 100 && a.front.shift(9) < -100);
    const std::string save = a.front.serialize();
    for (auto& l : splitFields(save, '\n')) CHECK(l.empty() || (l[0] != '[' && l.rfind("CHECKSUM", 0) != 0));
    FrontSim b;
    CHECK(b.net.front() == b.net.originalFront());
    CHECK(b.front.deserialize(save));
    CHECK(b.net.front() == a.net.front());              // la linea è riapplicata alla rete
    CHECK(b.front.serialize() == save);
    for (size_t i = 0; i < a.net.places().size(); ++i)
        CHECK(a.front.placeSide(static_cast<int>(i)) == b.front.placeSide(static_cast<int>(i)));
    b.t = a.t;
    a.run(6, pu, pk);
    b.run(6, pu, pk);
    CHECK(a.front.serialize() == b.front.serialize());
    CHECK(a.events.size() >= b.events.size() && !b.events.empty());
    // Testo sbagliato: lo stato non cambia.
    const std::string before = b.front.serialize();
    CHECK(!b.front.deserialize("fronte\t5\n"));
    CHECK(!b.front.deserialize("punto\t99\t0\t0\n"));
    CHECK(!b.front.deserialize(""));
    CHECK(b.front.serialize() == before);
}
