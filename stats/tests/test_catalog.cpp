// Il catalogo reale (design/achievements) si carica senza errori e tutte le condizioni si traducono.
#include "test.hpp"
#include "fixture.hpp"
#include <algorithm>
#include <set>

using namespace mel;

TEST(catalogo_si_carica_senza_errori) {
    const Catalog& c = catalog();
    for (const auto& e : c.errors) std::printf("   errore: %s\n", e.c_str());
    CHECK(c.errors.empty());
    CHECK(c.stats.size() == 112);
    CHECK(c.achievements.size() == 475);
    CHECK(c.ranks.size() == 30);
    int points = 0, hidden = 0, deferred = 0, events = 0, withPrereq = 0;
    for (const auto& a : c.achievements) {
        points += a.points;
        hidden += a.hidden;
        withPrereq += a.prereq >= 0;
        bool d = false, ev = false;
        for (const auto& cl : a.anyOf) { d |= cl.deferred; ev |= !cl.events.empty() || cl.campaignCompleted; }
        deferred += d;
        events += ev;
        CHECK(!a.anyOf.empty());
    }
    REPORT("112 statistiche, %zu regole, 475 achievements (%d punti, %d nascosti, %d con prerequisito, %d legati a eventi, %d valutati a fine sortita o missione), 30 gradi\n",
           c.rules.size(), points, hidden, withPrereq, events, deferred);
    CHECK(points == 12660);
    CHECK(hidden == 10);
    CHECK(c.ranks.front().minPoints == 0 && c.ranks.back().minPoints == 10000);
}

TEST(catalogo_regole_e_domini) {
    const Catalog& c = catalog();
    std::set<int> covered;
    for (const auto& r : c.rules) covered.insert(r.stat);
    for (size_t s = 0; s < c.stats.size(); ++s)
        if (c.stats[s].type != StatType::Ratio && !covered.count(static_cast<int>(s))) {
            std::printf("   senza regole: %s\n", c.stats[s].id.c_str());
            CHECK(false);
        }
    const StatDef& acc = c.stats[c.stat("Stat.Combat.Accuracy")];
    CHECK(acc.ratioNum == c.stat("Stat.Combat.Hits") && acc.ratioDen == c.stat("Stat.Combat.Releases"));
    const auto& maps = c.domains.at("mappa");
    const auto& seasons = c.domains.at("stagione");
    REPORT("domini dalle condizioni: %zu località, %zu stagioni (%s, %s, %s, %s)\n", maps.size(), seasons.size(), seasons[0].c_str(),
           seasons[1].c_str(), seasons[2].c_str(), seasons[3].c_str());
    CHECK(maps.size() == 11);
    CHECK(seasons.size() == 4);
    // Dimensioni aggiunte dalle condizioni: il volo radente sui girasoli richiede la dimensione "terreno".
    const auto& ll = c.stats[c.stat("Stat.Flight.LowLevelTime")].dims;
    CHECK(std::find(ll.begin(), ll.end(), "terreno") != ll.end());
}

TEST(catalogo_grammatica_delle_condizioni) {
    Catalog c;
    c.stats.push_back({});
    c.stats[0].id = "Stat.X";
    c.stats[0].type = StatType::Count;
    c.statIndex["Stat.X"] = 0;
    std::vector<Clause> out;
    std::string err;
    CHECK(parseCondition("S(Stat.X)>=3 & M(Stat.X)[a=b]==0 [mappa=Z]", c, out, err));
    CHECK(out.size() == 1 && out[0].stats.size() == 2 && out[0].deferred && out[0].deferScope == Mission);
    CHECK(out[0].stats[0].filters.size() == 1 && out[0].stats[1].filters.size() == 2);  // il filtro finale vale per entrambi
    out.clear();
    CHECK(parseCondition("evento(A.B)[x>=2,y=sì] & evento(C.D)[stesso_bersaglio,entro=300s,da=z]", c, out, err));
    CHECK(out[0].events.size() == 2 && out[0].events[1].sameTarget && out[0].events[1].withinS == 300 && out[0].events[1].tests.size() == 1);
    out.clear();
    CHECK(parseCondition("evento(M.C)[tempo<=tempo_obiettivo*0.5]", c, out, err));
    CHECK(out[0].events[0].tests[0].refAttr == "tempo_obiettivo" && out[0].events[0].tests[0].refFactor == 0.5);
    out.clear();
    CHECK(parseCondition("C(Stat.X)>=1 | evento(Z)", c, out, err) && out.size() == 2);
    CHECK(!parseCondition("C(Stat.Inesistente)>=1", c, out, err));
    CHECK(!parseCondition("qualcosa di strano", c, out, err));
    const auto rows = parseCsv("a,\"b,c\",\"d\"\"e\"\r\n1,2,3\n");
    CHECK(rows.size() == 2 && rows[0][1] == "b,c" && rows[0][2] == "d\"e" && rows[1][2] == "3");
}
