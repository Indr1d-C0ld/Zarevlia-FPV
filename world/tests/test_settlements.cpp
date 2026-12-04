// Villaggi e vita civile: popolazione, attività, viaggi, pattuglie MOI, salvataggio, prestazioni.
#include "mel/world/settlements.hpp"
#include <chrono>
#include <functional>
#include <set>
#include "test.hpp"
using namespace mel::world;

namespace {

Network loadedNet() {
    Network n;
    CHECK(n.load(MEL_WORLD_DATA));
    return n;
}

// Orologio finto: parte alle 00:00 del giorno 1 di un mese, di lunedì; luce da una tabella di albe e tramonti.
struct Clock {
    int startMonth = 7;
    double mud = 0, rain = 0, snow = 0, temp = 18;

    CivilContext at(double t) const {
        static const int len[13] = {0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
        static const double rise[13] = {0, 7.5, 6.8, 6.0, 6.0, 5.2, 4.8, 5.0, 5.7, 6.4, 7.1, 6.9, 7.5};
        static const double set[13] = {0, 16.3, 17.2, 18.0, 19.8, 20.5, 21.0, 20.8, 20.1, 19.0, 18.0, 16.2, 15.9};
        CivilContext c;
        c.time = t;
        c.day = static_cast<int64_t>(std::floor(t / 86400));
        c.hour = (t - static_cast<double>(c.day) * 86400) / 3600;
        c.weekday = static_cast<int>(c.day % 7);
        int m = startMonth;
        for (int64_t d = c.day; d >= len[m]; d -= len[m], m = m % 12 + 1) {}
        c.month = m;
        c.daylight = c.hour >= rise[m] && c.hour < set[m];
        c.season = m >= 12 || m <= 2 ? Season::Inverno : m <= 4 ? Season::Fango : m <= 9 ? Season::Estate : Season::Autunno;
        c.precipitationMmH = rain;
        c.mud = mud;
        c.snowDepthCm = snow;
        c.temperatureC = temp;
        return c;
    }
};

// Avanza da t0 a t1 a passi di dt, chiamando "each" dopo ogni passo.
void run(Settlements& s, const Clock& clock, EventLog& log, double t0, double t1, double dt,
         const std::function<void(const CivilContext&)>& each = {}) {
    for (double t = t0 + dt; t <= t1 + 1e-6; t += dt) {
        const CivilContext c = clock.at(t);
        s.step(c, dt, log);
        if (each) each(c);
    }
}

const Village& villageOf(const Network& n, const Settlements& s, const char* name) {
    return s.villages()[static_cast<size_t>(n.findPlace(name))];
}

constexpr double kDay = 86400, kHour = 3600;

}  // namespace

TEST(villaggi_popolazione_e_sfollamento) {
    Network n = loadedNet();
    Settlements s(n);
    s.init();
    CHECK(s.villages().size() == n.places().size());
    CHECK(s.totalResidents() == s.totalPresent() + s.totalDisplaced());
    for (auto& v : s.villages()) {
        const Place& p = n.places()[v.place];
        CHECK(v.residents == v.present + v.displaced);
        if (p.type == "base") CHECK(v.residents == 0);
        else CHECK(v.residents == 3 * p.housesIntact + p.housesDamaged + 60 * p.blocks);
        if (v.residents == 0 || p.note == "abbandonato") continue;
        const double share = static_cast<double>(v.present) / v.residents;
        if (v.frontDistance < 2000) CHECK_NEAR(share, 0.05, 0.02);
        else if (v.frontDistance < 6000) CHECK_RANGE(share, 0.29, 0.71);
        else CHECK_NEAR(share, 0.95, 0.01);
        REPORT("%-12s %c  fronte %5.1f km  residenti %5d  presenti %5d  sfollati %5d  pendolari %2d  trattori %d\n",
               p.name.c_str(), v.side, v.frontDistance / 1000, v.residents, v.present, v.displaced, v.commuterQuota,
               v.tractorQuota);
    }
    CHECK(villageOf(n, s, "Ryzhanyne").present == 0);
    CHECK(villageOf(n, s, "Ryzhanyne").residents > 0);
    CHECK(villageOf(n, s, "Hesmovo").residents == 0);
    const Village& lav = villageOf(n, s, "Lavryshopil");
    CHECK(lav.present > 15000);
    CHECK(lav.city);
    CHECK(villageOf(n, s, "Krutylove").present > 600);
    // I villaggi vicini alla linea sono quasi vuoti.
    for (auto& v : s.villages())
        if (v.residents > 0 && v.frontDistance < 2000) CHECK(v.present * 10 < v.residents);
    REPORT("totale: residenti %d, presenti %d, sfollati %d\n", s.totalResidents(), s.totalPresent(), s.totalDisplaced());
}

TEST(villaggi_campi_luglio_e_gennaio) {
    Network n = loadedNet();
    const int kru = n.findPlace("Krutylove");
    // Luglio, martedì: mattina piena.
    {
        Settlements s(n);
        s.init();
        EventLog log;
        Clock july;
        run(s, july, log, kDay, kDay + 10 * kHour, 60);
        const Village& v = s.villages()[static_cast<size_t>(kru)];
        CHECK(v.fieldLevel > 0.8);
        CHECK(v.activity == Activity::Mietitura);
        CHECK(std::string(activityName(v.activity)) == "mietitura");
        CHECK(s.count(PawnKind::Trattore) >= 15);
        REPORT("luglio ore 10: %d trattori (%d in marcia), campi di Krutylove %.2f\n", s.count(PawnKind::Trattore),
               s.moving(PawnKind::Trattore), v.fieldLevel);
        // Notte: campi fermi, trattori rientrati.
        run(s, july, log, kDay + 10 * kHour, 2 * kDay + 1 * kHour, 60);
        CHECK(s.villages()[static_cast<size_t>(kru)].fieldLevel == 0);
        CHECK(s.villages()[static_cast<size_t>(kru)].activity == Activity::Notte);
        CHECK(s.count(PawnKind::Trattore) == 0);
    }
    // Gennaio con neve: quasi nulla anche a mezzogiorno.
    {
        Settlements s(n);
        s.init();
        EventLog log;
        Clock jan;
        jan.startMonth = 1;
        jan.snow = 12;
        jan.temp = -6;
        int maxTractors = 0;
        run(s, jan, log, kDay, 2 * kDay, 60, [&](const CivilContext&) { maxTractors = std::max(maxTractors, s.count(PawnKind::Trattore)); });
        run(s, jan, log, 2 * kDay, 2 * kDay + 12 * kHour, 60);
        CHECK(s.villages()[static_cast<size_t>(kru)].fieldLevel < 0.05);
        CHECK(maxTractors == 0);
    }
    // Pioggia forte a luglio: niente lavoro; fango alto: ridotto.
    {
        Settlements s(n);
        s.init();
        EventLog log;
        Clock wet;
        wet.rain = 4;
        run(s, wet, log, kDay, kDay + 10 * kHour, 60);
        CHECK(s.villages()[static_cast<size_t>(kru)].fieldLevel == 0);
        CHECK(s.villages()[static_cast<size_t>(kru)].activity == Activity::Riparo);
        CHECK(s.count(PawnKind::Trattore) == 0);
        Settlements m(n);
        m.init();
        Clock muddy;
        muddy.mud = 0.9;
        run(m, muddy, log, kDay, kDay + 10 * kHour, 60);
        CHECK_RANGE(m.villages()[static_cast<size_t>(kru)].fieldLevel, 0.1, 0.4);
    }
}

TEST(villaggi_pendolari_e_ore_del_giorno) {
    Network n = loadedNet();
    Settlements s(n);
    s.init();
    EventLog log;
    Clock clock;   // luglio; il giorno 1 è martedì
    run(s, clock, log, 0, kDay, 60);
    int commutersAt[25] = {}, movingAt[25] = {}, movingSum[24] = {}, steps[24] = {}, maxPawns = 0;
    run(s, clock, log, kDay, 2 * kDay, 60, [&](const CivilContext& c) {
        const int h = static_cast<int>(std::lround((c.time - kDay) / kHour));
        const int slot = std::min(23, static_cast<int>((c.time - kDay - 30) / kHour));
        movingSum[slot] += s.movingCivilians();
        ++steps[slot];
        maxPawns = std::max(maxPawns, s.pawnCount());
        if (std::fabs(c.time - kDay - h * kHour) > 1) return;
        for (auto& p : s.pawns()) commutersAt[h] += p.task == PawnTask::Pendolare;
        movingAt[h] = s.movingCivilians();
        REPORT("ore %02d: pedine %3d  in viaggio %3d (media nell'ora %5.1f)  auto %3d  trattori %2d  autobus %2d  pendolari %2d\n",
               h, s.pawnCount(), movingAt[h], static_cast<double>(movingSum[slot]) / steps[slot], s.count(PawnKind::Auto),
               s.count(PawnKind::Trattore), s.count(PawnKind::Autobus), commutersAt[h]);
    });
    CHECK(commutersAt[5] == 0);
    CHECK(commutersAt[9] >= 30);          // partiti al mattino
    CHECK(commutersAt[12] >= 30);         // in città a mezzogiorno
    CHECK(commutersAt[12] <= commutersAt[9]);
    CHECK(commutersAt[21] <= 3);          // rientrati la sera
    CHECK(commutersAt[24] == 0);
    CHECK(movingAt[24] <= 3);             // a mezzanotte quasi nessuno in viaggio
    CHECK(movingAt[3] <= 3);
    CHECK(maxPawns <= Settlements::kMaxPawns);
    CHECK(maxPawns >= 40);
    REPORT("massimo di pedine nel giorno: %d\n", maxPawns);
}

TEST(villaggi_nessuno_attraversa_la_linea) {
    Network n = loadedNet();
    Settlements s(n);
    s.init();
    EventLog log;
    Clock clock;
    clock.startMonth = 9;
    int wrong = 0, maxPawns = 0, kinds[3] = {};
    std::set<int> seen;
    run(s, clock, log, 0, 6 * kDay, 60, [&](const CivilContext&) {
        maxPawns = std::max(maxPawns, s.pawnCount());
        for (auto& p : s.pawns()) {
            if (p.kind == PawnKind::Moi) continue;
            if (n.sideOf(p.x, p.y) != p.side) ++wrong;
            if (p.side != s.villages()[static_cast<size_t>(p.home)].side) ++wrong;
            if (seen.insert(p.id).second) ++kinds[static_cast<int>(p.kind)];
        }
    });
    CHECK(wrong == 0);
    CHECK(maxPawns <= Settlements::kMaxPawns);
    CHECK(kinds[0] > 100);
    CHECK(kinds[1] > 50);
    CHECK(kinds[2] > 20);
    REPORT("6 giorni di settembre: %d auto, %d trattori, %d autobus; massimo insieme %d\n", kinds[0], kinds[1], kinds[2], maxPawns);
}

TEST(villaggi_pattuglie_moi) {
    Network n = loadedNet();
    Settlements s(n);
    s.init();
    CHECK(s.count(PawnKind::Moi) == Settlements::kPatrols);
    EventLog log;
    Clock clock;
    std::set<int> visited[2];
    int movedAtNight = 0;
    double px[2] = {s.pawns()[0].x, s.pawns()[1].x}, py[2] = {s.pawns()[0].y, s.pawns()[1].y};
    run(s, clock, log, 0, 3 * kDay, 60, [&](const CivilContext& c) {
        for (size_t i = 0; i < 2; ++i) {
            const Pawn& p = s.pawns()[i];
            CHECK(p.kind == PawnKind::Moi);
            if (p.phase == PawnPhase::Sosta) {
                visited[i].insert(p.home);
                CHECK(n.places()[static_cast<size_t>(p.home)].side == 'F');
            }
            if (!c.daylight && (p.moving || p.x != px[i] || p.y != py[i])) ++movedAtNight;
            px[i] = p.x;
            py[i] = p.y;
        }
    });
    CHECK(visited[0].size() >= 2);
    CHECK(visited[1].size() >= 2);
    CHECK(movedAtNight == 0);
    CHECK(log.count("moi.arrivo") >= 4);
    CHECK(s.count(PawnKind::Moi) == Settlements::kPatrols);
    REPORT("pattuglie MOI in tre giorni: %zu e %zu località, %zu arrivi\n", visited[0].size(), visited[1].size(),
           log.count("moi.arrivo"));
}

TEST(villaggi_mercato) {
    Network n = loadedNet();
    Settlements s(n);
    s.init();
    EventLog log;
    Clock clock;
    const int lav = n.findPlace("Lavryshopil");
    int wrongOpen = 0, openSteps = 0;
    run(s, clock, log, 0, 14 * kDay, 60, [&](const CivilContext& c) {
        const Village& v = s.villages()[static_cast<size_t>(lav)];
        const bool should = s.marketDay(lav, c.weekday) && c.hour >= Settlements::kMarketOpen && c.hour < Settlements::kMarketClose;
        wrongOpen += v.marketOpen != should;
        openSteps += v.marketOpen;
        if (v.marketOpen) CHECK(v.activity == Activity::Mercato);
    });
    CHECK(wrongOpen == 0);
    CHECK(openSteps > 0);
    // Due mercati la settimana per città, all'apertura, nei giorni giusti.
    int cities = 0;
    for (auto& v : s.villages()) {
        int days = 0;
        for (int w = 0; w < 7; ++w) days += s.marketDay(v.place, w);
        CHECK(days == (v.city && v.present > 0 ? 2 : 0));
        cities += days > 0;
    }
    size_t markets = 0;
    for (auto& e : log.events()) {
        if (e.type != "civili.mercato") continue;
        ++markets;
        const CivilContext c = clock.at(e.time);
        CHECK(s.marketDay(n.findPlace(e.subject), c.weekday));
        CHECK_NEAR(c.hour, Settlements::kMarketOpen, 0.05);
    }
    CHECK(markets == static_cast<size_t>(cities) * 4);
    CHECK(s.marketDay(lav, 2) && s.marketDay(lav, 5));
    REPORT("mercati in due settimane: %zu in %d città\n", markets, cities);
}

TEST(villaggi_determinismo) {
    Network n = loadedNet();
    Clock clock;
    clock.startMonth = 5;
    auto simulate = [&](uint64_t seed) {
        Settlements s(n, seed);
        s.init();
        EventLog log;
        run(s, clock, log, 0, 3 * kDay + 10 * kHour, 60);
        return s.serialize();
    };
    const std::string a = simulate(11), b = simulate(11), c = simulate(12);
    CHECK(a == b);
    CHECK(a != c);
}

TEST(villaggi_salva_e_carica) {
    Network n = loadedNet();
    Clock clock;
    clock.startMonth = 9;
    Settlements a(n);
    a.init();
    EventLog logA, logB;
    run(a, clock, logA, 0, 2 * kDay + 9.5 * kHour, 60);   // mattina: pedine di ogni tipo in giro
    CHECK(a.pawnCount() > 30);
    const std::string saved = a.serialize();
    for (size_t i = 0; i < saved.size();) {   // nessuna riga che inizi con '[' o CHECKSUM
        const size_t e = saved.find('\n', i);
        const std::string line = saved.substr(i, e - i);
        CHECK(!line.empty() && line[0] != '[' && line.rfind("CHECKSUM", 0) != 0);
        i = e + 1;
    }
    Settlements b(n, 999);   // altro seme: lo stato del generatore viene dal salvataggio
    CHECK(b.deserialize(saved));
    CHECK(b.serialize() == saved);
    const size_t before = logA.total();
    run(a, clock, logA, 2 * kDay + 9.5 * kHour, 5 * kDay, 60);
    run(b, clock, logB, 2 * kDay + 9.5 * kHour, 5 * kDay, 60);
    CHECK(a.serialize() == b.serialize());
    CHECK(logA.total() - before == logB.total());
    // Testo rovinato: rifiutato senza toccare lo stato.
    Settlements d(n);
    d.init();
    const std::string clean = d.serialize();
    CHECK(!d.deserialize("CIV\t1\t5\t1\t2\t3\t4\t18\t1\nCIV_P\t1\t0\t0\t0\t999\t0\t0\t0\tK\n"));
    CHECK(!d.deserialize("niente"));
    CHECK(d.serialize() == clean);
}

TEST(villaggi_passi_grandi_e_irregolari) {
    Network n = loadedNet();
    Settlements s(n);
    s.init();
    EventLog log;
    Clock clock;
    const double steps[] = {60, 7 * kHour, 13, 2.5 * kHour, 900, 26 * kHour, 5, 4 * kHour, 3 * kDay, 0, 90 * 60};
    double t = 0;
    for (int round = 0; round < 6; ++round)
        for (double dt : steps) {
            t += dt;
            s.step(clock.at(t), dt, log);
            CHECK(s.pawnCount() <= Settlements::kMaxPawns);
            for (auto& p : s.pawns())
                if (p.kind != PawnKind::Moi) CHECK(n.sideOf(p.x, p.y) == p.side);
        }
    CHECK(log.count("civili.mercato") > 0);   // i mercati si aprono anche dentro i salti
    CHECK(log.count("moi.arrivo") > 0);
    // Dopo un salto fino a metà mattina di un giorno feriale il mondo è popolato come si deve.
    const double target = (std::floor(t / (7 * kDay)) + 1) * 7 * kDay + kDay + 10 * kHour;   // martedì alle 10
    s.step(clock.at(target), target - t, log);
    CHECK(s.count(PawnKind::Auto) >= 30);
    REPORT("dopo un salto di %.1f giorni: %d pedine alle 10\n", (target - t) / kDay, s.pawnCount());
}

TEST(villaggi_prestazioni) {
    Network n = loadedNet();
    Settlements s(n);
    s.init();
    EventLog log;
    Clock clock;
    clock.startMonth = 9;
    const auto t0 = std::chrono::steady_clock::now();
    run(s, clock, log, 0, 30 * kDay, 60);
    const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    CHECK(sec < 2.0);
    REPORT("30 giorni a passi di 60 s: %.3f s\n", sec);
}
