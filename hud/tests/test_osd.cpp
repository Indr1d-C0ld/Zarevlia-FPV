// Nucleo dell'OSD con dati sintetici: catalogo, formattazione, orizzonte, avvisi, frequenza, dati congelati, riepilogo.
#include "test.hpp"
#include <algorithm>
#include "mel/osd.hpp"

using namespace mel::osd;

namespace {
const OsdCatalog& cat() {
    static const OsdCatalog c = OsdCatalog::load(MEL_HUD_DIR);
    return c;
}
OsdData sample() {
    OsdData d;
    d.num = {{"armato", 1}, {"lq", 98}, {"tempo_volo", 75}, {"satelliti", 14}, {"batt_v_cella", 3.854}, {"mah", 420},
             {"batt_a", 32.44}, {"quota", 48}, {"velocita_kmh", 96}, {"casa_distanza", 350}, {"casa_direzione_rel", 180},
             {"rollio", 0}, {"beccheggio", 0}, {"gps_fix", 1}, {"gps_atteso", 1}};
    d.text["modalita"] = "acro";
    return d;
}
int find(const Grid& g, int row, const std::string& s) { return static_cast<int>(g.row(row).find(s)); }
}  // namespace

TEST(osd_catalogo) {
    const OsdCatalog& c = cat();
    for (const auto& e : c.errors) std::printf("   errore: %s\n", e.c_str());
    CHECK(c.errors.empty());
    CHECK(c.elements.size() == 36 && c.warnings.size() == 15 && c.presets.size() == 8);
    CHECK(c.elements[c.element("quota")].cells() == 7);           // ALT, segno, 4 cifre, M
    CHECK(c.elements[c.element("tensione_cella")].cells() == 6);  // BATT 3.85 V
    CHECK(c.warnings.front().priority == 1 && c.warnings.back().priority == 10);
}

TEST(osd_formattazione_analogica) {
    OsdRenderer r(cat(), {});
    const Grid& g = r.update(sample(), 0);
    REPORT("disposizione Essenziale, griglia analogica 30×16:\n%s", g.dump().c_str());
    CHECK(g.cols == 30 && g.rows == 16);
    CHECK(find(g, 1, "~ 98~") == 1);        // LQ 98%
    CHECK(find(g, 1, "01:15") == 24);       // tempo di volo
    CHECK(find(g, 2, "ACRO") == 1);
    CHECK(find(g, 13, "~3.85~") == 1);      // 3,854 V arrotondato
    CHECK(find(g, 14, " 420~") == 1);
    CHECK(find(g, 14, " 32.4~") == 7);
    CHECK(find(g, 14, "---") == 14);        // nessun carico: spoletta senza dato
    CHECK(find(g, 12, "> 350~") == 12);     // casa dietro a 350 m
    CHECK(find(g, 13, "~   48~") == 23);    // quota con segno
    CHECK(find(g, 7, "+++") == 14);         // mirino al centro
    // Dati mancanti: trattini della stessa larghezza, mai un valore inventato.
    OsdData d = sample();
    d.num.erase("velocita_kmh");
    d.num.erase("batt_v_cella");
    OsdRenderer r2(cat(), {});
    const Grid& g2 = r2.update(d, 0);
    CHECK(find(g2, 14, "---~") == 24);
    CHECK(find(g2, 13, "~-.--~") == 1);
}

TEST(osd_orizzonte_artificiale) {
    auto rows = [](double roll, double pitch) {
        OsdSettings s;
        s.preset = "Essenziale";
        OsdRenderer r(cat(), s);
        OsdData d = sample();
        d.num["rollio"] = roll;
        d.num["beccheggio"] = pitch;
        const Grid& g = r.update(d, 0);
        std::vector<int> out;
        for (int x = 11; x <= 19; ++x)
            for (int y = 3; y <= 11; ++y) {
                const uint16_t c = g.at(x, y);
                if (c >= static_cast<uint16_t>(Glyph::Ah0) && c < static_cast<uint16_t>(Glyph::Ah0) + 9) { out.push_back(y); break; }
            }
        return out;
    };
    const auto level = rows(0, 0), bank = rows(30, 0), up = rows(0, 10);
    REPORT("orizzonte: livellato righe %d…%d; virata a destra di 30° da %d a %d; muso su di 10° riga %d\n", level.front(), level.back(),
           bank.front(), bank.back(), up.front());
    CHECK(level.size() == 6 && level.front() == 7 && level.back() == 7);  // 9 colonne, 3 coperte dal mirino
    CHECK(bank.front() > bank.back());  // a destra l'orizzonte sale
    CHECK(up.front() == 9);             // muso su: l'orizzonte scende (5° per riga)
}

TEST(osd_avvisi_priorita_lampeggio_tenuta) {
    OsdRenderer r(cat(), {});
    OsdData d = sample();
    d.num["batt_v_cella"] = 3.25;  // riserva
    d.num["gps_fix"] = 0;          // GPS perso
    d.num["spoletta_armata"] = 1;
    d.text["spoletta"] = "armata";
    const Grid& g = r.update(d, 0.1);
    REPORT("avvisi attivi: %zu; al centro \"%s\", sotto \"%s\"\n", r.activeWarnings().size(), g.row(10).c_str(), g.row(11).c_str());
    CHECK(g.row(10).find("BATTERIA BASSA") != std::string::npos);  // priorità 6 prima del GPS (7)
    CHECK(g.row(11).find("CARICO ARMATO") != std::string::npos);   // fisso, sotto
    r.update(d, 0.35);  // metà del periodo a 2 Hz: spento
    CHECK(r.grid().row(10).find("BATTERIA") == std::string::npos);
    CHECK(r.grid().row(11).find("CARICO ARMATO") != std::string::npos);  // il fisso non lampeggia
    d.num["failsafe"] = 1;
    r.update(d, 0.6);
    CHECK(r.grid().row(10).find("FAILSAFE") != std::string::npos);
    // Tenuta: la riserva resta segnalata 3 s dopo il recupero della tensione (carico che cala).
    d.num.erase("failsafe");
    d.num["batt_v_cella"] = 3.6;
    r.update(d, 1.0);
    const auto w = r.activeWarnings();
    CHECK(std::find(w.begin(), w.end(), "batteria_bassa") != w.end());
    r.update(d, 4.2);
    const auto w2 = r.activeWarnings();
    CHECK(std::find(w2.begin(), w2.end(), "batteria_bassa") == w2.end());
    CHECK(std::find(w2.begin(), w2.end(), "gps_perso") != w2.end());
}

TEST(osd_frequenza_di_aggiornamento) {
    for (VideoKind k : {VideoKind::Analog, VideoKind::Digital}) {
        OsdSettings s;
        s.video = k;
        OsdRenderer r(cat(), s);
        OsdData d = sample();
        int changes = 0;
        std::string prev;
        for (int i = 0; i < 100; ++i) {  // 1 s di dati a 100 Hz, con un valore che cambia sempre
            d.num["mah"] = 420 + i;
            const std::string now = r.update(d, i * 0.01).dump();
            changes += now != prev;
            prev = now;
        }
        REPORT("%s: %d aggiornamenti in 1 s\n", k == VideoKind::Analog ? "analogico" : "digitale", changes);
        CHECK(changes <= (k == VideoKind::Analog ? 13 : 21));
        CHECK(changes >= (k == VideoKind::Analog ? 11 : 19));
    }
}

TEST(osd_digitale_dati_congelati_e_segnale_basso) {
    OsdSettings s;
    s.video = VideoKind::Digital;
    OsdRenderer r(cat(), s);
    OsdData d = sample();
    r.update(d, 0);
    CHECK(r.grid().cols == 53 && r.grid().rows == 20);
    const std::string before = r.grid().row(17);
    d.num["mah"] = 999;  // il drone continua, ma il video non arriva
    r.update(d, 0.5, false);
    CHECK(r.grid().row(17) == before);  // valori fermi
    CHECK(r.grid().dump().find("SEGNALE BASSO") != std::string::npos);
    r.update(d, 1.6, false);
    const std::string stale = r.grid().dump();
    REPORT("digitale senza video da 1,6 s, riga in basso: \"%s\"\n", r.grid().row(18).c_str());
    CHECK(stale.find(" 420") == std::string::npos && stale.find("----") != std::string::npos);
    r.update(d, 1.8, true);
    CHECK(r.grid().dump().find(" 999") != std::string::npos);
    // Analogico: l'OSD nasce sul drone, il collegamento non lo congela (lo degrada l'immagine).
    OsdRenderer a(cat(), {});
    a.update(d, 0, false);
    CHECK(a.grid().dump().find(" 999") != std::string::npos);
    // Fibra interrotta.
    s.video = VideoKind::Fiber;
    OsdRenderer f(cat(), s);
    d.num["fibra_interrotta"] = 1;
    f.update(d, 0, false);
    CHECK(f.grid().dump().find("FIBRA INTERROTTA") != std::string::npos);
}

TEST(osd_riepilogo_dopo_il_disarmo) {
    OsdRenderer r(cat(), {});
    OsdData d = sample();
    for (int i = 0; i <= 600; ++i) {  // 60 s armato a 50 km/h
        d.num["velocita_kmh"] = 50;
        d.num["quota"] = 20 + i * 0.05;
        d.num["batt_v_cella"] = 3.9 - i * 0.001;
        d.num["mah"] = 420 + i;
        r.update(d, i * 0.1);
    }
    d.num["armato"] = 0;
    r.update(d, 60.2);
    r.update(d, 60.3);
    CHECK(r.showingSummary());
    REPORT("riepilogo:\n%s", r.grid().dump().c_str());
    const std::string s = r.grid().dump();
    CHECK(s.find("RIEPILOGO DEL VOLO") != std::string::npos);
    CHECK(s.find("01:00") != std::string::npos);
    CHECK(s.find("0.83 KM") != std::string::npos);  // 50 km/h per 60 s
    CHECK(s.find("3.30 V") != std::string::npos);
    r.update(d, 71);
    CHECK(!r.showingSummary());
    CHECK(r.grid().dump().find("RIEPILOGO") == std::string::npos);
}

TEST(osd_bussola_e_reticolo_zrv) {
    OsdSettings s;
    s.preset = "Attacco";
    OsdRenderer r(cat(), s);
    OsdData d = sample();
    d.num["prua"] = 0;
    r.update(d, 0);
    CHECK(r.grid().row(0).substr(11, 9) == "''''N''''" || r.grid().row(0)[15] == 'N');
    d.num["prua"] = 92;
    r.update(d, 1);
    CHECK(r.grid().row(0)[15] == 'E');
    CHECK(zrvCoordinate(4512.3, 7731) == "ZRV 40 27 4512 7731");
    CHECK(zrvCoordinate(-1000, -2000) == "ZRV 39 26 9000 8000");
}
