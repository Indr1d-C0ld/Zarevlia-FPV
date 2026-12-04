// Il mondo intero: scala del tempo, eventi, salvataggio, prove accelerate.
#include "mel/world/world.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include "test.hpp"
using namespace mel::world;

static std::string tmpFile(const char* name) {
    const auto dir = std::filesystem::temp_directory_path() / "melworld_test";
    std::filesystem::create_directories(dir);
    return (dir / name).string();
}

// Impronta dello stato: basta a distinguere due mondi che divergono.
static std::string fingerprint(const World& w) {
    std::string s = w.serialize();
    return s.substr(s.rfind("CHECKSUM"));
}

TEST(mondo_avvio_e_scala_del_tempo) {
    World w(3);
    CHECK(!w.started());
    CHECK(!w.start("/cartella/che/non/esiste"));
    CHECK(w.start(MEL_WORLD_DATA));
    CHECK(w.calendar().now().text() == "1° giugno, anno 1, 05:30");
    CHECK(w.advance(59) == 0);            // 1:1: meno di un passo
    CHECK(w.advance(1) == 1);
    w.setTimeScale(360);
    CHECK(w.advance(10) == 60);           // 10 s reali a ×360 = un'ora di mondo
    CHECK_NEAR(w.calendar().seconds(), 3660, 1e-6);
    w.setTimeScale(1e9);
    CHECK(w.timeScale() == 3600);
    w.skipToLocalHour(22);
    CHECK_NEAR(w.calendar().now().hour, 22, 0.02);
    CHECK(w.night());
    w.skipToDawn();
    CHECK(!w.night());
    CHECK_RANGE(w.calendar().now().hour, 4.3, 5.2);
    CHECK_RANGE(w.calendar().sun().elevationDeg, -1.2, 0.2);
}

TEST(mondo_una_settimana) {
    World w(5);
    CHECK(w.start(MEL_WORLD_DATA));
    const auto t0 = std::chrono::steady_clock::now();
    w.advanceWorld(7 * 86400.0);
    const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    REPORT("una settimana di mondo in %.3f s; %s; %.1f °C, vento %.1f m/s, fango %.2f\n", sec, w.calendar().now().text().c_str(),
           w.weather().state().temperatureC, w.weather().state().windSpeed, w.weather().state().mud);
    CHECK(sec < 2.0);
    CHECK(w.calendar().now().day == 8);
    CHECK(w.events().count("convoglio.partito") > 0);
    CHECK(w.events().count("convoglio.arrivato") > 0);
    CHECK(w.logistics().stats('U').departed > 0 && w.logistics().stats('K').departed > 0);
    CHECK(w.settlements().totalPresent() > 10000);
    for (auto& d : w.logistics().depots()) CHECK(d.minRelative() > 0.15);
    for (auto& e : w.events().events()) CHECK(e.time <= w.calendar().seconds() + 1e-6);
}

TEST(mondo_un_anno_stagioni_e_fronti) {
    World w(9);
    CHECK(w.start(MEL_WORLD_DATA));
    int seasons = 0, fronts = 0, lowest = 100;
    size_t seen = 0;
    for (int day = 0; day < 365; ++day) {
        w.advanceWorld(86400.0);
        // Il registro tiene gli ultimi eventi: si contano man mano dal totale.
        const size_t total = w.events().total();
        const auto& ev = w.events().events();
        const size_t fresh = std::min(total - seen, ev.size());
        for (size_t i = ev.size() - fresh; i < ev.size(); ++i) {
            seasons += ev[i].type == "stagione";
            fronts += ev[i].type == "meteo.fronte";
        }
        seen = total;
        for (auto& d : w.logistics().depots()) lowest = std::min(lowest, static_cast<int>(d.minRelative() * 100));
    }
    REPORT("un anno: %d cambi di stagione, %d fronti, %zu eventi, scorta minima %d %%, convogli U %d / K %d\n", seasons, fronts,
           w.events().total(), lowest, w.logistics().stats('U').arrived, w.logistics().stats('K').arrived);
    CHECK(seasons == 4);
    CHECK_RANGE(fronts, 70, 130);
    CHECK(w.calendar().now().year == 2);
    CHECK(w.calendar().now().month == 6);
    CHECK(lowest > 5);                       // col fango d'autunno le scorte calano ma non si esauriscono
    CHECK(w.events().events().size() <= EventLog::kKeep);
}

TEST(mondo_perdita_del_reparto_nel_registro) {
    World w(11);
    CHECK(w.start(MEL_WORLD_DATA));
    const size_t before = w.events().total();
    w.reportLoss("Albatra-M", 150, "Albatra-M perso oltre la linea");
    CHECK(w.events().total() == before + 1);
    CHECK(w.events().count("reparto.perdita") == 1);
    CHECK(w.events().events().back().value == -150);
    // Il punteggio conta la perdita, sopravvive al salvataggio e non la conta due volte.
    CHECK(w.score() == -150 && w.losses() == 1 && w.tasksCompleted() == 0);
    w.advanceWorld(600);
    CHECK(w.score() == -150);
    const std::string saved = w.serialize();
    World w2(11);
    CHECK(w2.start(MEL_WORLD_DATA));
    CHECK(w2.deserialize(saved));
    CHECK(w2.score() == -150 && w2.losses() == 1);
    w2.advanceWorld(600);
    CHECK(w2.score() == -150);
}

TEST(mondo_ingaggio_e_regole) {
    // Il comando offre un ingaggio: zona autorizzata di 40 m oltre la linea, completato quando il gioco riferisce 1.
    World w(11);
    CHECK(w.start(MEL_WORLD_DATA));
    w.advanceWorld(600);
    CHECK(w.offerTask(TaskKind::Ingaggio));
    const Task* t = nullptr;
    for (auto& x : w.tasks().tasks()) if (x.kind == TaskKind::Ingaggio) t = &x;
    CHECK(t != nullptr);
    if (!t) return;
    const int id = t->id, reward = t->reward;
    REPORT("ingaggio offerto: %s | zona %.0f m, premio %d, a %.0f m oltre la linea\n", t->title.c_str(), t->radius, reward,
           w.network().signedFrontDistance(t->x, t->y, 'K'));
    CHECK(t->radius == 40 && t->required == 1);
    CHECK(w.network().signedFrontDistance(t->x, t->y, 'K') > 500);   // dal lato di Kestria
    CHECK_RANGE(reward, 50, 300);
    CHECK(t->text.find("regole d'ingaggio") != std::string::npos);
    CHECK(w.acceptTask(id));
    CHECK(w.reportTask(id, 1.0));
    CHECK(w.tasks().find(id)->state == TaskState::Completato);
    CHECK(w.score() == reward && w.tasksCompleted() == 1);
    // Sgancio fuori da una zona autorizzata: violazione, punti in meno, non una perdita di mezzi.
    w.reportViolation(200, "sgancio fuori da una zona autorizzata");
    CHECK(w.score() == reward - 200 && w.violations() == 1 && w.losses() == 0);
    CHECK(w.events().count("reparto.violazione") == 1);
    const std::string saved = w.serialize();
    World w2(11);
    CHECK(w2.start(MEL_WORLD_DATA));
    CHECK(w2.deserialize(saved));
    CHECK(w2.score() == reward - 200 && w2.violations() == 1);
    // Un ingaggio fallito (carico fuori zona) non dà punti.
    w2.advanceWorld(8 * 3600.0);
    if (w2.offerTask(TaskKind::Ingaggio)) {
        int id2 = -1;
        for (auto& x : w2.tasks().tasks()) if (x.kind == TaskKind::Ingaggio && x.state == TaskState::Offerto) id2 = x.id;
        CHECK(id2 > 0 && w2.acceptTask(id2));
        const int before = w2.score();
        CHECK(w2.failTask(id2, "carico fuori dalla zona autorizzata"));
        CHECK(w2.tasks().find(id2)->state == TaskState::Fallito && w2.score() == before);
    }
}

TEST(mondo_determinismo) {
    World a(4), b(4), c(6);
    CHECK(a.start(MEL_WORLD_DATA) && b.start(MEL_WORLD_DATA) && c.start(MEL_WORLD_DATA));
    a.advanceWorld(3 * 86400.0);
    for (int i = 0; i < 3 * 24; ++i) b.advanceWorld(3600.0);   // a pezzi: stesso risultato
    c.advanceWorld(3 * 86400.0);
    CHECK(fingerprint(a) == fingerprint(b));
    CHECK(fingerprint(a) != fingerprint(c));
}

TEST(mondo_salva_e_carica) {
    const std::string path = tmpFile("mondo.sav");
    for (int i = 0; i <= World::kBackups; ++i) std::filesystem::remove(i ? path + "." + std::to_string(i) : path);
    World a(8);
    CHECK(a.start(MEL_WORLD_DATA));
    a.setTimeScale(60);
    a.advanceWorld(2.6 * 86400.0 + 17);     // a metà giornata, con convogli e civili in viaggio e un resto di tempo
    a.setBridgeState(1, BridgeState::Distrutto);
    a.advanceWorld(3600);
    CHECK(a.save(path));
    World b(1);                              // altro seme: il salvataggio lo sostituisce
    CHECK(b.start(MEL_WORLD_DATA));
    CHECK(b.load(path));
    CHECK(b.seed() == 8);
    CHECK(b.timeScale() == 60);
    CHECK(fingerprint(a) == fingerprint(b));
    CHECK(b.network().bridges()[1].state == BridgeState::Distrutto);
    CHECK(b.events().total() == a.events().total());
    a.advanceWorld(5 * 86400.0);
    b.advanceWorld(5 * 86400.0);
    CHECK(fingerprint(a) == fingerprint(b));   // prosegue identico, riparazione del ponte compresa
    CHECK(b.network().bridges()[1].state != BridgeState::Distrutto);
}

TEST(mondo_salvataggio_rovinato) {
    const std::string path = tmpFile("rovinato.sav");
    for (int i = 0; i <= World::kBackups; ++i) std::filesystem::remove(i ? path + "." + std::to_string(i) : path);
    World a(2);
    CHECK(a.start(MEL_WORLD_DATA));
    a.advanceWorld(86400.0);
    CHECK(a.save(path));
    const std::string day1 = fingerprint(a);
    a.advanceWorld(86400.0);
    CHECK(a.save(path));                     // il primo salvataggio è ora la copia .1
    CHECK(std::filesystem::exists(path + ".1"));
    {   // Si rovina il file principale: un carattere cambiato a metà.
        std::fstream f(path, std::ios::in | std::ios::out | std::ios::binary);
        f.seekp(static_cast<std::streamoff>(std::filesystem::file_size(path) / 2));
        f.put('#');
    }
    World b(2);
    CHECK(b.start(MEL_WORLD_DATA));
    CHECK(b.load(path));                     // riparte dalla copia
    CHECK(fingerprint(b) == day1);
    // Tutte le copie rovinate: il caricamento fallisce e il mondo resta com'era.
    for (int i = 0; i <= World::kBackups; ++i) {
        const std::string p = i ? path + "." + std::to_string(i) : path;
        if (std::filesystem::exists(p)) { std::ofstream f(p, std::ios::trunc); f << "robaccia\n"; }
    }
    World c(2);
    CHECK(c.start(MEL_WORLD_DATA));
    const std::string before = fingerprint(c);
    CHECK(!c.load(path));
    CHECK(fingerprint(c) == before);
    CHECK(!c.load(tmpFile("non_esiste.sav")));
    // Rotazione: mai più di kBackups copie.
    for (int i = 0; i < 6; ++i) CHECK(a.save(path));
    CHECK(std::filesystem::exists(path + "." + std::to_string(World::kBackups)));
    CHECK(!std::filesystem::exists(path + "." + std::to_string(World::kBackups + 1)));
}

// ---- W4: fronte, regia, guerra elettronica e compiti dentro il mondo ----

TEST(mondo_w4_un_mese_senza_giocatore) {
    World w(7);
    CHECK(w.start(MEL_WORLD_DATA));
    int offered = 0;
    size_t seen = 0;
    for (int day = 0; day < 30; ++day) {
        w.advanceWorld(86400.0);
        const size_t total = w.events().total();
        const auto& ev = w.events().events();
        const size_t fresh = std::min(total - seen, ev.size());
        for (size_t i = ev.size() - fresh; i < ev.size(); ++i) offered += ev[i].type == "compito.offerto";
        seen = total;
        CHECK(w.tasks().offeredCount() <= Tasks::kMaxOffered);
        // Ogni attore elettronico resta dal proprio lato della linea corrente.
        for (auto& a : w.electronic().actors())
            if (!a.moving) CHECK(w.network().sideOf(a.x, a.y) == a.side);
    }
    REPORT("30 giorni: spostamento massimo %.0f m, attività U %.2f / K %.2f, %d compiti offerti (%d scaduti), %d decisioni della regia\n",
           w.front().maxShift(), w.factions().activity('U'), w.factions().activity('K'), offered, w.tasks().expired(), w.factions().decisions());
    CHECK(w.front().maxShift() < 2000);                 // fronte congelato: nessuna parte crolla da sola
    CHECK(w.factions().meanStrength('U') > 0.4 && w.factions().meanStrength('K') > 0.4);
    CHECK_RANGE(offered, 100, 500);                     // qualche compito al giorno
    CHECK(w.tasks().completed() == 0);                  // nessuno gioca
    for (auto& d : w.logistics().depots()) CHECK(d.minRelative() > 0.05);
}

TEST(mondo_w4_compito_ed_effetto) {
    World w(3);
    CHECK(w.start(MEL_WORLD_DATA));
    int id = -1;
    for (int h = 0; h < 96 && id < 0; ++h) {
        w.advanceWorld(3600.0);
        for (auto& t : w.tasks().tasks())
            if (t.state == TaskState::Offerto && (t.kind == TaskKind::Ricognizione || t.kind == TaskKind::Sorveglianza)) { id = t.id; break; }
    }
    CHECK(id >= 0);
    if (id < 0) return;
    const Task task = *w.tasks().find(id);
    CHECK(w.acceptTask(id));
    CHECK(!w.acceptTask(id));
    CHECK(w.reportTask(id, task.required));             // il gioco riferisce che è fatto
    CHECK(w.tasks().completed() == 1);
    CHECK(w.events().count("compito.completato") == 1);
    w.advanceWorld(60.0);                               // il mondo consuma l'esito: effetto sulla regia
    CHECK(w.factions().effects().size() == 1);
    CHECK(w.events().count("regia.effetto") == 1);
    // Un disturbatore di Kestria localizzato dal giocatore cambia posto entro poche ore.
    int jam = -1;
    for (auto& a : w.electronic().actors())
        if (a.side == 'K' && a.kind == ActorKind::Disturbatore && !a.moving) { jam = a.id; break; }
    CHECK(jam >= 0);
    const int node = w.electronic().find(jam)->node;
    CHECK(w.markDetected(jam));
    w.advanceWorld(6 * 3600.0);
    CHECK(w.electronic().find(jam)->node != node || w.electronic().find(jam)->moving);
}

TEST(mondo_w4_senza_rifornimenti_si_cede) {
    // Il ponte sud resta abbattuto (lo si riabbatte ogni giorno): la testa di ponte di Kestria resta senza scorte e
    // l'Unione guadagna terreno nei settori a sud-est rispetto al mondo indisturbato.
    World a(11), b(11);
    CHECK(a.start(MEL_WORLD_DATA) && b.start(MEL_WORLD_DATA));
    for (int day = 0; day < 45; ++day) {
        b.setBridgeState(1, BridgeState::Distrutto);
        a.advanceWorld(86400.0);
        b.advanceWorld(86400.0);
    }
    double sa = 0, sb = 0;
    for (int i = 0; i < a.front().sectors(); ++i) { sa += a.front().displacement(i); sb += b.front().displacement(i); }
    REPORT("45 giorni: spostamento medio %.0f m indisturbato, %.0f m col ponte sud abbattuto\n", sa / a.front().sectors(), sb / b.front().sectors());
    CHECK(sb > sa + 20);
}
