// Comportamento del motore con il catalogo reale.
#include "test.hpp"
#include "fixture.hpp"
#include <chrono>

using namespace mel;

namespace {
Attrs ctx(const std::string& drone = "Vespra", const std::string& map = "Nyvalivka") {
    return {{"drone", drone}, {"mappa", map}, {"stagione", "inverno"}, {"luce", "giorno"}, {"modalita", "ACRO"},
            {"comando", "gamepad"}, {"collegamento", "RF"}, {"difficolta", "normale"}, {"missione", "M-01"}};
}
}  // namespace

TEST(motore_serie_a_livelli_e_prerequisiti) {
    Bench b;
    b.e.beginSession();
    b.e.beginMission(ctx());
    b.e.beginSortie(ctx());
    b.fly(3590);
    CHECK(!b.e.unlocked("Ach.Volo.Ore.I"));
    const auto p = b.e.progress("Ach.Volo.Ore.I");
    CHECK(p && std::fabs(p->first - 3590) < 1e-6 && p->second == 3600);
    b.fly(10);
    CHECK(b.e.unlocked("Ach.Volo.Ore.I") && !b.e.unlocked("Ach.Volo.Ore.II"));
    // Un salto oltre la soglia del livello III sblocca II e III in ordine.
    b.e.publish(GameEvent("Flight.Tick", 200000));
    const auto notes = b.e.drainNotifications();
    std::string order;
    for (const auto& n : notes) order += n.id + " ";
    REPORT("sbloccati: %s; punti %d, grado %s\n", order.c_str(), b.e.points(), b.e.rank()->nameIt.c_str());
    CHECK(b.e.unlocked("Ach.Volo.Ore.II") && b.e.unlocked("Ach.Volo.Ore.III"));
    CHECK(order.find("Ach.Volo.Ore.II ") < order.find("Ach.Volo.Ore.III "));
    CHECK(*b.e.value("Stat.Flight.Time", Career, {{"drone", "Vespra"}}) > 200000);
    CHECK(*b.e.value("Stat.Flight.Time", Career, {{"drone", "Calabra"}}) == 0);
}

TEST(motore_classi_dei_bersagli_e_regole_d_ingaggio) {
    Bench b;
    b.e.beginMission(ctx());
    b.e.beginSortie(ctx());
    b.e.publish(GameEvent("Combat.Destroyed").with("classe", "CC").with("violazione", "sì"));
    CHECK(*b.e.value("Stat.Combat.Destroyed", Career) == 0);  // in violazione: non conta
    CHECK(!b.e.unlocked("Ach.Classe.CC.I"));
    b.e.publish(GameEvent("Combat.Destroyed").with("classe", "CC").with("valore_bersaglio", 4200));
    CHECK(b.e.unlocked("Ach.Classe.CC.I"));
    CHECK(*b.e.value("Stat.Combat.ValueDestroyed", Mission) == 4200);
    // Monouso: l'FPV che colpisce non è un drone perso.
    b.e.publish(GameEvent("Loss.Drone").with("causa", "impatto_bersaglio"));
    b.e.publish(GameEvent("Loss.Drone").with("causa", "abbattuto"));
    CHECK(*b.e.value("Stat.Loss.Drones", Career) == 1);
    CHECK(*b.e.value("Stat.Loss.Drones", Career, {{"causa", "abbattuto"}}) == 1);
}

TEST(motore_condizioni_valutate_a_fine_sortita) {
    Bench b;
    b.e.beginMission(ctx());
    b.e.beginSortie(ctx());
    b.fly(310);
    CHECK(!b.e.unlocked("Ach.Inizio.Acro"));  // 5 minuti in acro, ma la sortita non è finita
    b.e.publish(GameEvent("Loss.Crash").with("causa", "ostacolo"));
    b.e.endSortie(true);
    CHECK(!b.e.unlocked("Ach.Inizio.Acro"));  // schianto
    b.e.beginSortie(ctx());
    b.fly(310);
    CHECK(!b.e.unlocked("Ach.Inizio.Acro"));
    b.e.endSortie(false);
    CHECK(b.e.unlocked("Ach.Inizio.Acro"));
    CHECK(*b.e.value("Stat.Flight.Sorties", Career) == 2);
}

TEST(motore_rapporti_a_fine_missione) {
    Bench b;
    b.e.beginMission(ctx());
    b.e.beginSortie(ctx());
    for (int i = 0; i < 10; ++i) {
        b.e.publish(GameEvent("Combat.Release").with("arma", "carica_cava"));
        b.e.publish(GameEvent("Combat.Hit").with("classe", "AUT"));
    }
    CHECK(*b.e.value("Stat.Combat.Accuracy", Mission) == 100);
    b.e.publish(GameEvent("Combat.Release"));
    b.e.publish(GameEvent("Combat.Release"));
    REPORT("precisione nella missione: %.1f%% (10 su 12)\n", *b.e.value("Stat.Combat.Accuracy", Mission));
    b.e.endSortie(false);
    b.e.endMission();
    CHECK(!b.e.unlocked("Ach.Combattimento.Precisione90"));  // 83%: al 100% a metà missione non basta
    b.e.beginMission(ctx());
    b.e.beginSortie(ctx());
    for (int i = 0; i < 10; ++i) { b.e.publish(GameEvent("Combat.Release")); b.e.publish(GameEvent("Combat.Hit")); }
    b.e.endSortie(false);
    b.e.endMission();
    CHECK(b.e.unlocked("Ach.Combattimento.Precisione90"));
}

TEST(motore_eventi_e_correlazioni) {
    Bench b;
    b.e.beginMission(ctx());
    b.e.beginSortie(ctx());
    b.e.publish(GameEvent("Flight.GapPass").with("apertura", "finestra").with("velocita", 50));
    CHECK(!b.e.unlocked("Ach.Volo.Finestra"));
    b.e.publish(GameEvent("Flight.GapPass").with("apertura", "finestra").with("velocita", 64));
    CHECK(b.e.unlocked("Ach.Volo.Finestra"));
    // Osservatore individuato e distrutto dalla nostra artiglieria: stesso bersaglio, entro 300 s.
    b.e.publish(GameEvent("Recon.Spotted").with("classe", "OBS").with("bersaglio", "T-7").at(1000));
    b.e.publish(GameEvent("Combat.Destroyed").with("bersaglio", "T-8").with("da", "artiglieria").at(1100));
    CHECK(!b.e.unlocked("Ach.Ricognizione.Batteria"));  // altro bersaglio
    b.e.publish(GameEvent("Combat.Destroyed").with("bersaglio", "T-7").with("da", "artiglieria").at(1450));
    CHECK(!b.e.unlocked("Ach.Ricognizione.Batteria"));  // troppo tardi
    b.e.publish(GameEvent("Recon.Spotted").with("classe", "OBS").with("bersaglio", "T-9").at(2000));
    b.e.publish(GameEvent("Combat.Destroyed").with("bersaglio", "T-9").with("da", "artiglieria").at(2200));
    CHECK(b.e.unlocked("Ach.Ricognizione.Batteria"));
    // Decollo all'alba e atterraggio: devono essere nella stessa sortita.
    b.e.publish(GameEvent("Flight.Takeoff").with("ora", "alba"));
    b.e.endSortie(false);
    b.e.beginSortie(ctx());
    b.e.publish(GameEvent("Flight.Landed"));
    CHECK(!b.e.unlocked("Ach.Ambiente.Alba"));
    b.e.publish(GameEvent("Flight.Takeoff").with("ora", "alba"));
    b.e.publish(GameEvent("Flight.Landed"));
    CHECK(b.e.unlocked("Ach.Ambiente.Alba"));
    // Lanciato dal drone madre.
    b.e.publish(GameEvent("Combat.Hit").with("lanciato_da", "Albatra-M"));
    CHECK(b.e.unlocked("Ach.Collegamento.Madre"));
}

TEST(motore_per_ogni_localita_e_difficolta) {
    Bench b;
    const auto& maps = catalog().domains.at("mappa");
    for (size_t i = 0; i < maps.size(); ++i) {
        Attrs c = ctx("Vespra", maps[i]);
        if (i == 3) c["difficolta"] = "veterano";
        b.e.beginMission(c);
        b.e.publish(GameEvent("Mission.Completed").with("violazioni", 0));
        b.e.endMission();
        if (i + 1 < maps.size()) CHECK(!b.e.unlocked("Ach.Missioni.TutteLeMappe"));
    }
    const auto p = b.e.progress("Ach.Missioni.TutteLeMappe");
    REPORT("missioni in %zu località: avanzamento %.0f/%.0f, tutte le mappe %d, difficoltà veterano %d, serie pulita %.0f\n", maps.size(),
           p->first, p->second, b.e.unlocked("Ach.Missioni.TutteLeMappe"), b.e.unlocked("Ach.Missioni.Difficile"),
           *b.e.value("Stat.ROE.CleanMissionStreak", Career));
    CHECK(b.e.unlocked("Ach.Missioni.TutteLeMappe"));
    CHECK(b.e.unlocked("Ach.Missioni.Difficile"));
    CHECK(b.e.unlocked("Ach.ROE.Pulite.I"));  // 11 missioni pulite di fila
    // Una violazione interrompe la serie, il record resta.
    b.e.beginMission(ctx());
    b.e.publish(GameEvent("Mission.Completed").with("violazioni", 2));
    b.e.endMission();
    CHECK(*b.e.value("Stat.ROE.CleanMissionStreak", Career) == 11);
    CHECK(b.e.record("Stat.ROE.CleanMissionStreak") && b.e.record("Stat.ROE.CleanMissionStreak")->value == 11);
}

TEST(motore_campagna_senza_violazioni) {
    Bench clean, dirty;
    for (Bench* b : {&clean, &dirty}) {
        b->e.beginCampaign("Zarevlia");
        for (int m = 0; m < 3; ++m) {
            b->e.beginMission(ctx());
            if (b == &dirty && m == 1) b->e.publish(GameEvent("ROE.Violation").with("causa", "civili"));
            b->e.publish(GameEvent("Mission.Completed").with("violazioni", b == &dirty && m == 1 ? 1 : 0));
            b->e.endMission();
        }
        b->e.publish(GameEvent("Campaign.Completed"));
        b->e.endCampaign();
    }
    CHECK(clean.e.unlocked("Ach.ROE.Campagna"));
    CHECK(!dirty.e.unlocked("Ach.ROE.Campagna"));
}

TEST(motore_aiuti_attivi_archivio_assistito) {
    Bench b;
    Attrs c = ctx();
    b.e.beginMission(c);
    b.e.beginSortie(c);
    b.e.setAidsActive(true);  // batteria infinita
    b.fly(4000);
    b.e.publish(GameEvent("Flight.GapPass").with("apertura", "finestra").with("velocita", 70));
    b.e.endSortie(false);
    b.e.endMission();
    REPORT("con aiuti: carriera %.0f s, archivio assistito %.0f s, sbloccati %zu\n", *b.e.value("Stat.Flight.Time", Career),
           *b.e.assistedValue("Stat.Flight.Time"), b.e.unlocks().size());
    CHECK(*b.e.value("Stat.Flight.Time", Career) == 0);
    CHECK(*b.e.assistedValue("Stat.Flight.Time") >= 4000);
    CHECK(b.e.unlocks().empty());
    // Missione successiva senza aiuti: tutto normale.
    b.e.beginMission(c);
    b.e.beginSortie(c);
    b.fly(3600);
    CHECK(b.e.unlocked("Ach.Volo.Ore.I"));
}

TEST(motore_soglie_simboliche_dal_contenuto) {
    Bench b;
    for (const char* comp : {"Halvo H2807", "Ferrolume 7040", "Celdra 6S2P"}) b.e.publish(GameEvent("Workshop.ComponentUsed").with("componente", comp));
    b.e.publish(GameEvent("Workshop.ComponentUsed").with("componente", "Halvo H2807"));  // già provato
    CHECK(*b.e.value("Stat.Workshop.ComponentsUsed", Career) == 3);
    CHECK(!b.e.unlocked("Ach.Officina.Catalogo") && !b.e.progress("Ach.Officina.Catalogo"));  // "tutti" non ancora definito
    b.e.setConstant("tutti", 4);
    CHECK(b.e.progress("Ach.Officina.Catalogo")->first == 3);
    b.e.publish(GameEvent("Workshop.ComponentUsed").with("componente", "Arcspire C58-R"));
    CHECK(b.e.unlocked("Ach.Officina.Catalogo"));
}

TEST(motore_fibra_intatta_e_record_con_contesto) {
    Bench b;
    Attrs c = ctx("Vespra-F");
    c["collegamento"] = "fibra";
    b.e.beginMission(c);
    b.e.beginSortie(c);
    GameEvent tick("Flight.Tick");
    tick.with("fibra", 200).with("velocita", 96).with("quota", 40);
    b.fly(1000, 10, tick);
    b.e.publish(GameEvent("Link.FiberBreak").with("causa", "eliche"));
    b.e.endSortie(true);
    b.e.endMission();
    CHECK(!b.e.unlocked("Ach.Collegamento.FibraIntatta"));
    CHECK(*b.e.value("Stat.Link.FiberBreaks", Career, {{"causa", "eliche"}}) == 1);
    b.e.beginMission(c);
    b.e.beginSortie(c);
    tick.with("velocita", 131);
    b.fly(1000, 10, tick);
    b.e.endSortie(false);
    b.e.endMission();
    CHECK(b.e.unlocked("Ach.Collegamento.FibraIntatta"));
    const Record* r = b.e.record("Stat.Flight.MaxSpeed");
    REPORT("fibra srotolata %.0f m; record di velocità %.0f km/h con %s a %s\n", *b.e.value("Stat.Link.FiberLength", Career),
           r->value, r->drone.c_str(), r->map.c_str());
    CHECK(r && r->value == 131 && r->drone == "Vespra-F" && r->map == "Nyvalivka");
}

TEST(motore_costo_per_evento) {
    Bench b;
    b.e.beginSession();
    b.e.beginMission(ctx());
    b.e.beginSortie(ctx());
    GameEvent tick("Flight.Tick", 0.02);
    tick.with("velocita", 80).with("quota", 30).with("distanza", 0.4).with("mah", 0.3).with("corrente", 35).with("tensione_cella", 3.7);
    const auto t0 = std::chrono::steady_clock::now();
    const int n = 50000;
    for (int i = 0; i < n; ++i) b.e.publish(tick);
    const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count() / n;
    REPORT("Flight.Tick con 6 attributi e 9 dimensioni di contesto: %.1f µs per evento (%.0f eventi al secondo)\n", us, 1e6 / us);
    CHECK(us < 200);
}

TEST(motore_attacco_strutture_convogli) {
    // Statistiche del 2026-12-04: attacchi con la carica d'urto, campate, convogli, incendi.
    Bench b;
    b.e.beginSession();
    b.e.beginMission(ctx());
    b.e.beginSortie(ctx());
    b.e.publish(GameEvent("Strike.Detonated").with("a_segno", "sì").with("violazione", "no").with("velocita", 126.0));
    b.e.publish(GameEvent("Strike.Detonated").with("a_segno", "no").with("violazione", "no").with("velocita", 80.0));
    b.e.publish(GameEvent("Strike.Detonated").with("a_segno", "sì").with("violazione", "sì").with("velocita", 150.0));
    CHECK(b.e.value("Stat.Strike.Attacks", Career).value_or(0) == 3);
    CHECK(b.e.value("Stat.Strike.Hits", Career).value_or(0) == 1);          // la violazione non conta
    CHECK(std::fabs(b.e.value("Stat.Strike.MaxSpeed", Career).value_or(0) - 126.0) < 1e-6);
    CHECK(b.e.unlocked("Ach.Attacco.Primo"));
    CHECK(b.e.unlocked("Ach.Attacco.Veloce"));
    b.e.publish(GameEvent("Strike.Dud").with("causa", "urto non di muso"));
    CHECK(b.e.value("Stat.Strike.Duds", Career).value_or(0) == 1);
    for (int i = 0; i < 3; ++i) b.e.publish(GameEvent("Structure.PartDown").with("violazione", "no"));
    b.e.publish(GameEvent("Structure.PartDown").with("violazione", "sì"));
    b.e.publish(GameEvent("Structure.Collapsed").with("violazione", "no"));
    b.e.publish(GameEvent("Convoy.Struck").with("violazione", "no"));
    b.e.publish(GameEvent("Convoy.Destroyed").with("violazione", "no"));
    b.e.publish(GameEvent("Combat.Fire").with("violazione", "no"));
    CHECK(b.e.value("Stat.Structure.BaysDown", Career).value_or(0) == 3);
    CHECK(b.e.value("Stat.Convoy.Halted", Career).value_or(0) == 1);
    CHECK(b.e.value("Stat.Combat.Fires", Career).value_or(0) == 1);
    CHECK(b.e.unlocked("Ach.Strutture.Crollo"));
    CHECK(b.e.unlocked("Ach.Convogli.Annientato"));
}

TEST(motore_drone_impiegato_non_rientra) {
    // Un drone finito sul bersaglio con la carica d'urto non è una perdita, ma nemmeno un drone «rientrato integro».
    Bench b;
    b.e.beginSession();
    Attrs c = ctx();
    c["carico"] = "carica_urto";
    b.e.beginSortie(c);
    b.e.publish(GameEvent("Flight.Tick", 0.5).with("corrente", 180.0));
    b.e.publish(GameEvent("Loss.Drone").with("causa", "impatto_bersaglio"));
    b.e.endSortie(false);
    CHECK(b.e.value("Stat.Loss.Expended", Career).value_or(0) == 1);
    CHECK(b.e.value("Stat.Loss.Drones", Career).value_or(0) == 0);
    CHECK(b.e.value("Stat.Loss.SurvivalStreak", Career).value_or(0) == 0);   // la serie non si allunga
    CHECK(!b.e.unlocked("Ach.Energia.Sorgente"));                            // oltre 150 A, ma non è rientrato
    // Lo stesso assorbimento con un drone che torna: l'achievement c'è.
    b.e.beginSortie(ctx());
    b.e.publish(GameEvent("Flight.Tick", 0.5).with("corrente", 180.0));
    b.e.endSortie(false);
    CHECK(b.e.unlocked("Ach.Energia.Sorgente"));
    CHECK(b.e.value("Stat.Loss.SurvivalStreak", Career).value_or(0) == 1);
}

TEST(motore_ripartizione_per_dimensione) {
    // Il tempo di volo ripartito per drone: due droni, ciascuno con il suo tempo, il maggiore per primo.
    Bench b;
    b.e.beginSession();
    b.e.beginSortie(ctx("Vespra-7"));
    b.fly(120);
    b.e.endSortie(false);
    b.e.beginSortie(ctx("Vespra-F"));
    b.fly(300);
    b.e.endSortie(false);
    const auto parts = b.e.breakdown("Stat.Flight.Time", Career, "drone");
    CHECK(parts.size() == 2);
    if (parts.size() == 2) {
        CHECK(parts[0].first == "Vespra-F" && std::fabs(parts[0].second - 300) < 1e-6);
        CHECK(parts[1].first == "Vespra-7" && std::fabs(parts[1].second - 120) < 1e-6);
    }
    CHECK(std::fabs(b.e.value("Stat.Flight.Time", Career).value_or(0) - 420) < 1e-6);
    CHECK(b.e.breakdown("Stat.Flight.Time", Career, "dimensione_inesistente").empty());
}
