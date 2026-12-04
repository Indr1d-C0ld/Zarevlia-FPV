// Salvataggio del profilo, copie di sicurezza, somma di controllo, esportazione.
#include "test.hpp"
#include "fixture.hpp"
#include <filesystem>
#include <fstream>
#include <sstream>

using namespace mel;
namespace fs = std::filesystem;

namespace {
std::string tempDir() {
    const fs::path p = fs::temp_directory_path() / "melstats_test";
    fs::remove_all(p);
    fs::create_directories(p);
    return p.string();
}
std::string slurp(const std::string& p) {
    std::ifstream f(p);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}
void play(Bench& b) {
    Attrs c{{"drone", "Vespra"}, {"mappa", "Ostylka"}, {"missione", "M-02"}, {"modalita", "ACRO"}};
    b.e.beginSession();
    b.e.beginCampaign("Zarevlia");
    b.e.beginMission(c);
    b.e.beginSortie(c);
    GameEvent tick("Flight.Tick");
    tick.with("velocita", 112).with("distanza", 200);
    b.fly(4000, 10, tick);
    b.e.publish(GameEvent("Flight.Takeoff"));
    b.e.publish(GameEvent("Combat.Destroyed").with("classe", "CC"));
    b.e.endSortie(false);
    b.e.publish(GameEvent("Mission.Completed").with("violazioni", 0).with("tempo", 812));
}
}  // namespace

TEST(profilo_salva_e_ricarica) {
    const std::string dir = tempDir(), path = dir + "/profilo.mel";
    Bench a;
    a.e.profileName = "Operatore Melchior\tprova";
    play(a);
    CHECK(a.e.save(path));
    Bench b;
    std::string used;
    CHECK(b.e.load(path, &used) && used == path);
    CHECK(b.e.profileName == a.e.profileName);
    for (const char* s : {"Stat.Flight.Time", "Stat.Flight.Distance", "Stat.Combat.Destroyed", "Stat.Flight.MapsFlown", "Stat.Career.Days"})
        CHECK_NEAR(*b.e.value(s, Career), *a.e.value(s, Career), 1e-9);
    CHECK(*b.e.value("Stat.Flight.Time", Career, {{"mappa", "Ostylka"}}) == *a.e.value("Stat.Flight.Time", Career));
    CHECK(*b.e.value("Stat.Mission.Completed", Campaign) == 1);
    CHECK(b.e.unlocks().size() == a.e.unlocks().size() && b.e.points() == a.e.points() && b.e.points() > 0);
    CHECK(b.e.unlocked("Ach.Volo.Ore.I") && b.e.unlocked("Ach.Classe.CC.I"));
    CHECK(b.e.record("Stat.Flight.MaxSpeed") && b.e.record("Stat.Flight.MaxSpeed")->value == 112);
    CHECK(b.e.rank() && b.e.rank()->id == a.e.rank()->id);
    REPORT("profilo di %zu byte: %zu sbloccati, %d punti, grado %s\n", slurp(path).size(), b.e.unlocks().size(), b.e.points(),
           b.e.rank()->nameIt.c_str());
    // Dopo il caricamento si continua: niente sblocchi doppi.
    b.e.beginMission({{"drone", "Vespra"}});
    b.e.beginSortie({{"drone", "Vespra"}});
    b.fly(100);
    CHECK(b.e.drainNotifications().empty());
}

TEST(profilo_copie_di_sicurezza_e_corruzione) {
    const std::string dir = tempDir(), path = dir + "/profilo.mel";
    Bench a;
    play(a);
    for (int i = 0; i < 5; ++i) CHECK(a.e.save(path));
    CHECK(fs::exists(path + ".1") && fs::exists(path + ".3") && !fs::exists(path + ".4"));
    // File principale alterato: la somma di controllo non torna, si usa la copia più recente.
    std::string text = slurp(path);
    text[text.size() / 2] ^= 0x20;
    std::ofstream(path, std::ios::binary | std::ios::trunc) << text;
    Bench b;
    std::string used;
    CHECK(b.e.load(path, &used));
    REPORT("profilo corrotto: caricata la copia %s\n", fs::path(used).filename().c_str());
    CHECK(used == path + ".1");
    CHECK(b.e.unlocked("Ach.Volo.Ore.I"));
    // Tutte le copie illeggibili: il caricamento fallisce e il profilo attuale resta intatto.
    for (const std::string p : {path, path + ".1", path + ".2", path + ".3"}) std::ofstream(p, std::ios::trunc) << "rotto";
    Bench c;
    c.fly(0);
    CHECK(!c.e.load(path));
    // Profilo di una versione futura del gioco: rifiutato.
    std::ofstream(path, std::ios::trunc) << "MELPROFILE\t99\nCHECKSUM\t0000000000000000\n";
    CHECK(!c.e.load(path, nullptr, 0));
}

TEST(profilo_esportazione_csv_e_json) {
    const std::string dir = tempDir();
    Bench a;
    play(a);
    CHECK(a.e.exportCsv(dir + "/stat.csv") && a.e.exportJson(dir + "/stat.json"));
    const std::string csv = slurp(dir + "/stat.csv"), json = slurp(dir + "/stat.json");
    const auto rows = parseCsv(csv);
    REPORT("esportazione: %zu righe CSV, %zu byte JSON\n", rows.size(), json.size());
    CHECK(rows.size() > 102);
    CHECK(csv.find("Stat.Flight.Time,\"") != std::string::npos);  // ripartizioni per dimensione
    CHECK(json.find("\"Stat.Flight.Time\": 4000") != std::string::npos);
    CHECK(json.find("\"Ach.Volo.Ore.I\"") != std::string::npos);
}
