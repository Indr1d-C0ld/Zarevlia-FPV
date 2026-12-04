// Generatore di missioni: proposta, obiettivi nello stesso settore, minacce e allestimento, accettazione, esiti, rapporto.
#include "test.hpp"
#include "mel/world/missions.hpp"

#include <cmath>
#include <set>

using namespace mel::world;

namespace {
struct Setup {
    World w;
    double bx = 0, by = 0;
    explicit Setup(uint64_t seed) : w(seed) {
        w.start(MEL_WORLD_DATA);
        w.advanceWorld(6 * 3600.0);   // mattina: luce e compiti di ogni tipo possibili
        const int i = w.network().findPlace("Gledninsk");
        if (i >= 0) { bx = w.network().places()[static_cast<size_t>(i)].x; by = w.network().places()[static_cast<size_t>(i)].y; }
    }
};
void print(const Mission& m) {
    REPORT("«%s» — %s: %s | %.1f km dalla base, %.1f km oltre la linea, premio in più %d\n", m.code.c_str(), m.title.c_str(), missionStateName(m.state), m.distanceKm, m.depthKm, m.bonus);
    for (auto& o : m.objectives) REPORT("  obiettivo: %s (+%d)\n", o.title.c_str(), o.reward);
    for (auto& t : m.threats) REPORT("  minaccia %d: %s\n", t.level, t.text.c_str());
    for (auto& r : m.loadout.reasons) REPORT("  allestimento: %s\n", r.c_str());
    for (auto& r : m.rules) REPORT("  regola: %s\n", r.c_str());
}
}  // namespace

TEST(missioni_proposta_e_contenuto) {
    Setup s(11);
    Missions ms(s.w, s.bx, s.by);
    CHECK(ms.current() == nullptr);
    CHECK(ms.update());
    const Mission* m = ms.current();
    CHECK(m != nullptr);
    if (!m) return;
    print(*m);
    CHECK(m->state == MissionState::Proposta);
    CHECK(!m->code.empty() && !m->title.empty() && !m->briefing.empty());
    CHECK(m->objectives.size() >= 1 && m->objectives.size() <= 2);
    CHECK(!m->rules.empty() && !m->loadout.reasons.empty());
    CHECK(m->distanceKm > 1 && m->distanceKm < 40);
    // Gli obiettivi sono compiti veri del mondo, ancora solo offerti.
    for (auto& o : m->objectives) {
        const Task* t = s.w.tasks().find(o.taskId);
        CHECK(t != nullptr && t->state == TaskState::Offerto && t->reward == o.reward);
    }
    CHECK(m->bonus == (m->objectives.size() == 2 ? static_cast<int>(std::round(0.25 * (m->objectives[0].reward + m->objectives[1].reward) / 5.0) * 5) : 0));
    // Finché c'è una proposta non ne nasce un'altra.
    CHECK(!ms.proposeNow());
}

TEST(missioni_obiettivi_nello_stesso_settore) {
    // Con un ingaggio chiesto, la missione lo contiene; i due obiettivi stanno a pochi chilometri l'uno dall'altro.
    int two = 0;
    for (uint64_t seed : {3, 5, 8, 11, 14}) {
        Setup s(seed);
        Missions ms(s.w, s.bx, s.by, seed);
        if (!ms.proposeNow(TaskKind::Ingaggio)) continue;
        const Mission* m = ms.current();
        bool has = false;
        for (auto& o : m->objectives) has = has || o.kind == TaskKind::Ingaggio;
        CHECK(has);
        CHECK(m->loadout.payloadKg == 0.6);
        bool rule = false;
        for (auto& r : m->rules) rule = rule || r.find("zona autorizzata") != std::string::npos;
        CHECK(rule);
        if (m->objectives.size() == 2) {
            ++two;
            const Task* a = s.w.tasks().find(m->objectives[0].taskId);
            const Task* b = s.w.tasks().find(m->objectives[1].taskId);
            const double d = std::hypot(a->x - b->x, a->y - b->y);
            REPORT("seme %llu: «%s», obiettivi a %.1f km l'uno dall'altro\n", static_cast<unsigned long long>(seed), m->title.c_str(), d / 1000);
            CHECK(d < 12000);
        }
    }
    CHECK(two >= 2);
}

TEST(missioni_compiuta_con_premio_e_rapporto) {
    Setup s(11);
    Missions ms(s.w, s.bx, s.by);
    CHECK(ms.proposeNow(TaskKind::Ingaggio));
    CHECK(ms.accept());
    const Mission m0 = *ms.current();
    CHECK(m0.state == MissionState::Accettata);
    for (auto& o : m0.objectives) CHECK(s.w.tasks().find(o.taskId)->state == TaskState::Accettato);
    CHECK(!ms.accept() && !ms.decline());          // già accettata
    const int before = s.w.score();
    // Il gioco riferisce l'avanzamento dei compiti fino al completamento.
    int rewards = 0;
    for (auto& o : m0.objectives) {
        const Task* t = s.w.tasks().find(o.taskId);
        CHECK(s.w.reportTask(o.taskId, t->required));
        rewards += o.reward;
        ms.update();
    }
    CHECK(ms.current() == nullptr);
    CHECK(ms.history().size() == 1 && ms.completed() == 1);
    const Mission& done = ms.history().back();
    for (auto& l : done.report) REPORT("%s\n", l.c_str());
    CHECK(done.state == MissionState::Compiuta);
    CHECK(s.w.score() == before + rewards + done.bonus);
    CHECK(s.w.events().count("missione.compiuta") == (done.bonus > 0 ? 1u : 0u));
    CHECK(!done.report.empty() && done.report[0].find("compiuta") != std::string::npos);
    // Dopo una missione conclusa il comando aspetta prima di proporne un'altra.
    CHECK(!ms.update());
    s.w.advanceWorld(Missions::kNextAfter + 60);
    CHECK(ms.update());
    CHECK(ms.current() != nullptr && ms.current()->id != done.id);
}

TEST(missioni_parziale_fallita_rifiutata) {
    // Parziale: un obiettivo compiuto e uno fallito. Nessun premio di missione.
    {
        Setup s(11);
        Missions ms(s.w, s.bx, s.by);
        bool ok = false;
        for (TaskKind k : {TaskKind::Ingaggio, TaskKind::Ricognizione, TaskKind::Sorveglianza}) {
            if (ms.proposeNow(k) && ms.current()->objectives.size() == 2) { ok = true; break; }
            if (ms.current()) ms.decline();
        }
        CHECK(ok);
        if (ok) {
            CHECK(ms.accept());
            const Mission m0 = *ms.current();
            const int before = s.w.score();
            CHECK(s.w.reportTask(m0.objectives[0].taskId, s.w.tasks().find(m0.objectives[0].taskId)->required));
            CHECK(s.w.failTask(m0.objectives[1].taskId, "prova"));
            CHECK(ms.update());
            CHECK(ms.history().back().state == MissionState::Parziale);
            CHECK(s.w.score() == before + m0.objectives[0].reward);
            CHECK(ms.failed() == 1 && ms.completed() == 0);
            for (auto& l : ms.history().back().report) REPORT("%s\n", l.c_str());
        }
    }
    // Rifiutata: i compiti spariscono dalle offerte, nessuna penalità, nessun rapporto.
    {
        Setup s(8);
        Missions ms(s.w, s.bx, s.by);
        CHECK(ms.update());
        const Mission m0 = *ms.current();
        const int before = s.w.score();
        CHECK(ms.decline());
        CHECK(ms.current() == nullptr && ms.history().back().state == MissionState::Rifiutata);
        for (auto& o : m0.objectives) { const Task* t = s.w.tasks().find(o.taskId); CHECK(!t || t->state != TaskState::Offerto); }
        CHECK(s.w.score() == before && ms.history().back().report.empty());
    }
    // Non si accetta una missione se il pilota ha già altri compiti accettati che non lasciano posto.
    {
        Setup s(5);
        Missions ms(s.w, s.bx, s.by);
        int taken = 0;
        for (auto& t : std::vector<Task>(s.w.tasks().tasks()))
            if (taken < Tasks::kMaxAccepted && s.w.acceptTask(t.id)) ++taken;
        if (taken == Tasks::kMaxAccepted && ms.proposeNow()) CHECK(!ms.accept());
    }
}

TEST(missioni_varieta_e_determinismo) {
    // In molte proposte compaiono più modelli e più nomi; con lo stesso seme la sequenza è identica.
    auto run = [](uint64_t seed) {
        Setup s(7);
        Missions ms(s.w, s.bx, s.by, seed);
        std::vector<std::string> out;
        for (int i = 0; i < 12; ++i) {
            if (!ms.current() && !ms.proposeNow()) { s.w.advanceWorld(1800); continue; }
            out.push_back(ms.current()->title + " | " + ms.current()->code);
            ms.decline();
            s.w.advanceWorld(900);
        }
        return out;
    };
    const auto a = run(21), b = run(21), c = run(22);
    CHECK(a == b);
    CHECK(a != c);
    std::set<std::string> titles, codes;
    for (auto& x : a) { titles.insert(x.substr(0, x.find(" | "))); codes.insert(x.substr(x.find(" | ") + 3)); }
    REPORT("%zu proposte: %zu titoli diversi, %zu nomi in codice diversi\n", a.size(), titles.size(), codes.size());
    CHECK(a.size() >= 8 && titles.size() >= 3 && codes.size() >= 5);
}

TEST(missioni_debriefing) {
    // Missione compiuta senza errori: giudizio «ottimo», conto dei punti che torna, cronologia in ordine.
    Setup s(11);
    Missions ms(s.w, s.bx, s.by);
    CHECK(ms.proposeNow(TaskKind::Ingaggio) && ms.accept());
    Mission m0 = *ms.current();
    MissionFlight f;
    f.sorties = 1; f.flightMin = 14; f.distanceKm = 9.5; f.minLinkQuality = 71; f.loadsDropped = 1; f.targetsHit = 1; f.consumedMah = 3100;
    ms.setFlight(f);
    s.w.advanceWorld(600);
    s.w.reportTargetHit(80, "AUTOCARRO (Kestria): neutralizzato");
    for (auto& o : m0.objectives) { s.w.reportTask(o.taskId, s.w.tasks().find(o.taskId)->required); ms.update(); }
    const Debrief& d = ms.history().back().debrief;
    REPORT("giudizio: %s | compiti %+d, bersagli %+d, premio %+d, violazioni %+d, perdite %+d, totale %+d, in %.0f minuti\n", d.gradeName.c_str(), d.pointsTasks, d.pointsHits, d.pointsBonus,
           d.pointsViolations, d.pointsLosses, d.pointsNet, d.minutes);
    for (auto& r : d.remarks) REPORT("  %s\n", r.c_str());
    for (auto& e : d.timeline) REPORT("  %5.1f min  %+4d  %s\n", e.minute, e.points, e.text.c_str());
    CHECK(d.valid && d.grade == 4 && d.gradeName == "ottimo");
    CHECK(d.objectivesDone == d.objectivesTotal);
    CHECK(d.pointsHits == 80 && d.pointsBonus == ms.history().back().bonus && d.pointsViolations == 0);
    CHECK(d.pointsNet == s.w.score() - ms.history().back().scoreAtStart);
    CHECK(d.timeline.size() >= 3);
    for (size_t i = 1; i < d.timeline.size(); ++i) CHECK(d.timeline[i].minute >= d.timeline[i - 1].minute);
    CHECK(d.flight.flightMin == 14 && d.minutes >= 10);
    // Con una violazione il giudizio non supera «sufficiente», anche a obiettivi compiuti; con una perdita scende ancora.
    Setup s2(11);
    Missions m2(s2.w, s2.bx, s2.by);
    CHECK(m2.proposeNow(TaskKind::Ingaggio) && m2.accept());
    Mission q = *m2.current();
    s2.w.reportViolation(300, "colpito un mezzo civile");
    s2.w.reportLoss("Albatra-M", 150, "Albatra-M perso oltre la linea");
    f.minLinkQuality = 32; f.jammedS = 45;
    m2.setFlight(f);
    for (auto& o : q.objectives) { s2.w.reportTask(o.taskId, s2.w.tasks().find(o.taskId)->required); m2.update(); }
    const Debrief& e = m2.history().back().debrief;
    REPORT("con una violazione e una perdita: %s, totale %+d\n", e.gradeName.c_str(), e.pointsNet);
    for (auto& r : e.remarks) REPORT("  %s\n", r.c_str());
    CHECK(e.violations == 1 && e.losses == 1 && e.grade <= 1);
    CHECK(e.pointsViolations == -300 && e.pointsLosses == -150);
    bool link = false, rules = false;
    for (auto& r : e.remarks) { link = link || r.find("collegamento") != std::string::npos; rules = rules || r.find("violazioni") != std::string::npos; }
    CHECK(link && rules);
    // Una missione rifiutata non ha debriefing.
    Setup s3(8);
    Missions m3(s3.w, s3.bx, s3.by);
    CHECK(m3.update() && m3.decline());
    CHECK(!m3.history().back().debrief.valid);
}

TEST(missioni_briefing_per_esteso) {
    Setup s(11);
    Missions ms(s.w, s.bx, s.by);
    CHECK(ms.proposeNow(TaskKind::Ingaggio));
    const Mission& m = *ms.current();
    for (auto& sec : m.brief) {
        REPORT("%s\n", sec.title.c_str());
        for (auto& l : sec.lines) REPORT("  %s\n", l.c_str());
    }
    CHECK(m.brief.size() == 8);
    for (auto& sec : m.brief) CHECK(!sec.title.empty() && !sec.lines.empty());
    CHECK(m.brief[0].title == "SITUAZIONE" && m.brief[1].title == "MISSIONE" && m.brief[2].title == "ESECUZIONE");
    // Ogni obiettivo ha la sua riga numerata con il premio; la rotta è una direzione di bussola; i tempi tornano.
    CHECK(m.brief[1].lines.size() == 1 + m.objectives.size());
    CHECK(m.brief[1].lines[1].rfind("1. ", 0) == 0 && m.brief[1].lines[1].find("(+") != std::string::npos);
    CHECK_RANGE(m.routeDeg, 0, 360);
    CHECK_RANGE(m.transitMin, 0.5, 60);
    // La base è a est della linea: la zona sta a ovest, fra 180° e 360°.
    CHECK_RANGE(m.routeDeg, 180, 360);
    bool carico = false;
    // L'allestimento nomina il carico giusto: la carica d'urto se l'ingaggio è l'unico obiettivo, il carico da sgancio altrimenti.
    const char* want = m.objectives.size() == 1 ? "carica d'urto da 0" : "carico da sgancio da 0";
    for (auto& l : m.brief[5].lines) carico = carico || l.find(want) != std::string::npos;
    CHECK(carico);
    CHECK(m.loadout.strike == (m.objectives.size() == 1));
}

TEST(missioni_salvataggio) {
    // Mondo e missioni si salvano e si ricaricano: la missione in corso riprende, e completarla dà gli stessi punti.
    Setup s(11);
    Missions ms(s.w, s.bx, s.by);
    CHECK(ms.proposeNow(TaskKind::Ingaggio) && ms.accept());
    const Mission m0 = *ms.current();
    const std::string world = s.w.serialize(), missions = ms.serialize();
    World w2(11);
    CHECK(w2.start(MEL_WORLD_DATA));
    CHECK(w2.deserialize(world));
    Missions m2(w2, s.bx, s.by);
    CHECK(m2.deserialize(missions));
    const Mission* c = m2.current();
    CHECK(c != nullptr);
    if (!c) return;
    CHECK(c->id == m0.id && c->code == m0.code && c->title == m0.title && c->state == MissionState::Accettata && c->bonus == m0.bonus);
    CHECK(c->objectives.size() == m0.objectives.size());
    CHECK(!c->brief.empty() && !c->rules.empty());            // briefing ricostruito dal mondo caricato
    CHECK_NEAR(c->distanceKm, m0.distanceKm, 1e-6);
    const int before = w2.score();
    int rewards = 0;
    for (auto& o : std::vector<MissionObjective>(c->objectives)) { w2.reportTask(o.taskId, w2.tasks().find(o.taskId)->required); rewards += o.reward; m2.update(); }
    CHECK(m2.current() == nullptr && m2.history().back().state == MissionState::Compiuta);
    CHECK(w2.score() == before + rewards + m0.bonus);
    // Senza missione in corso si salvano solo i contatori; un testo guasto non cambia nulla.
    const std::string empty = m2.serialize();
    Missions m3(w2, s.bx, s.by);
    CHECK(m3.deserialize(empty) && m3.current() == nullptr && m3.completed() == 1);
    CHECK(!m3.deserialize("spazzatura") && m3.completed() == 1);
    CHECK(!m3.deserialize("MISSIONI\t9\t1\t0\t0\t0\t1\n"));
    // Se i compiti non ci sono più (mondo diverso), la missione si scarta senza errori.
    World w4(5);
    CHECK(w4.start(MEL_WORLD_DATA));
    Missions m4(w4, s.bx, s.by);
    CHECK(m4.deserialize(missions) && m4.current() == nullptr);
}
