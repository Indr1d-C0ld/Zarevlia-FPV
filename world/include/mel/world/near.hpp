// Zona vicina (design/10 §1): le entità attorno a un punto (il drone) con identità stabile, posizione, direzione e
// velocità. Legge il mondo in sola lettura e non entra nel salvataggio. Fra un passo del mondo (60 s) e l'altro le
// pedine avanzano lungo il loro percorso con la velocità dell'arco; quando arriva il passo nuovo la differenza si
// riassorbe in pochi secondi senza salti. Le persone a piedi sono procedurali: funzione pura del tempo e del seme.
// Contenuto astratto: cose che si muovono, nient'altro.
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>
#include "mel/world/world.hpp"

namespace mel::world {

// Gli ultimi dieci sono i mezzi da combattimento e le posizioni delle formazioni (design/01 §4, design/15).
enum class NearKind { Autocarro, Autocisterna, Auto, Trattore, Autobus, Moi, Disturbatore, Goniometro, SquadraDroni, MezzoApparato, Persona,
                      Carro, Vci, Blindato, Tattico, Semovente, Lanciarazzi, DifesaAerea, Obice, Trincea, Ricovero };
const char* nearKindName(NearKind k);   // "autocarro", "autocisterna", "auto", …

// Tipo di fonte, codificato nella chiave.
enum class NearSource { Convoglio = 1, Pedina = 2, Attore = 3, Persona = 4, Formazione = 5 };

struct NearEntity {
    uint64_t key = 0;          // identità stabile fra un aggiornamento e l'altro (tipo di fonte, id, indice nella colonna)
    NearKind kind = NearKind::Auto;
    char side = 'C';           // 'U', 'K', 'N' (MOI), 'C' (civili)
    double x = 0, y = 0;       // m della mappa
    double headingDeg = 0;     // direzione di marcia nel piano della mappa (0 = est, 90 = nord)
    double speed = 0;          // m/s nominali sul tratto in cui si trova (0 se fermo)
    bool moving = false;
    int sourceId = -1;         // id del convoglio, della pedina o dell'attore; −1 per le persone
    int level = 0;             // attori elettronici: 1–3; altrimenti 0
    bool active = true;        // attori elettronici: acceso; altrimenti true
};

class NearZone {
public:
    static constexpr double kEnter = 3000, kLeave = 3500;   // m: isteresi
    static constexpr double kTrackRange = 5000;    // m: le fonti entro questo raggio vengono seguite (filtri già a regime all'ingresso)
    static constexpr double kPeopleRange = 4000;   // m: le persone si calcolano solo per le località entro questo raggio
    static constexpr double kSpacing = 40;         // m fra i mezzi di una colonna
    static constexpr int kColumnMin = 3, kColumnMax = 8;
    static constexpr double kAbsorb = 3.0;         // s reali: costante con cui si riassorbe una correzione
    static constexpr double kHeadingTau = 0.5;     // s reali: filtro della direzione
    static constexpr double kJump = 150;           // m: oltre questa differenza si salta subito
    // Durante una correzione la velocità mostrata resta fra kSlowDown e kCatchUp volte quella nominale: mai indietro.
    static constexpr double kCatchUp = 1.5, kSlowDown = 0.5;
    static constexpr int kVillagePeople = 12, kCityPeople = 30;
    static constexpr double kWalkRadius = 400;     // m dal centro del paese: dove camminano le persone

    explicit NearZone(const World& world);
    // Aggiorna la zona attorno a (x, y). realDt = secondi REALI dall'ultima chiamata (serve a riassorbire le correzioni).
    void update(double x, double y, double realDt);
    const std::vector<NearEntity>& entities() const { return entities_; }   // ordinati per key
    const std::vector<uint64_t>& entered() const { return entered_; }       // comparse nell'ultimo update
    const std::vector<uint64_t>& left() const { return left_; }             // uscite nell'ultimo update
    const NearEntity* find(uint64_t key) const;
    // Dimentica tutto (dopo un caricamento del salvataggio): al prossimo update le entità ricompaiono senza filtri.
    void reset();
    // Un colpo è caduto in (x, y): i mezzi delle formazioni entro il raggio lasciano il posto e si disperdono a qualche
    // centinaio di metri, restano lì per un quarto d'ora reale, poi tornano. Trincee, ricoveri e pezzi in batteria restano.
    void alarm(double x, double y, double radius = 600);
    static constexpr double kAlarmHold = 900, kDisperseSpeed = 7;   // s reali; m/s

    // Chiave: tipo di fonte (8 bit), id (40 bit), indice (16 bit). Convogli: id del convoglio e posto nella colonna
    // (0 = testa). Pedine: id, 0. Attori: id e 0 se in postazione, 1 se in trasferimento (cambia modello, quindi
    // cambia chiave). Persone: indice della località e indice della persona.
    static uint64_t makeKey(NearSource s, int id, int index) {
        return (static_cast<uint64_t>(s) << 56) | (static_cast<uint64_t>(static_cast<uint32_t>(id)) << 16) | static_cast<uint64_t>(index & 0xffff);
    }
    static NearSource keySource(uint64_t key) { return static_cast<NearSource>(key >> 56); }
    static int keyId(uint64_t key) { return static_cast<int>((key >> 16) & 0xffffffffffull); }
    static int keyIndex(uint64_t key) { return static_cast<int>(key & 0xffff); }

    // Mezzi di una colonna (kColumnMin–kColumnMax secondo il carico) e quante sono autocisterne (in coda).
    static int columnSize(const Convoy& c);
    static int columnTankers(const Convoy& c);
    // Persone a piedi: frazione 0–1 per l'ora locale, e numero previsto in una località con lo stato attuale del
    // mondo (presenti, fronte, pioggia) a una certa ora. Ognuna esce e rientra all'inizio del proprio giro, quindi il
    // numero effettivo segue quello previsto con qualche minuto di ritardo.
    static double hourFactor(double localHour);
    int peopleExpected(int place, double localHour) const;
    int peopleExpected(int place) const;   // all'ora attuale

private:
    // Una fonte in movimento seguita nel tempo: percorso proprio (con un tratto di storia dietro), ascissa mostrata.
    struct Track {
        uint64_t key = 0;
        int stamp = 0;
        int rule = 0;                  // 0 convoglio, 1 pedina civile, 2 attore
        double factor = 1, cap = 1e9;  // pedine: fattore e tetto di velocità del tipo
        std::vector<int> nodes, edges; // edges[i] collega nodes[i] e nodes[i+1]; −1 per gli attori
        std::vector<double> cum, wlen; // ascissa cartesiana dei nodi; lunghezza "del mondo" dei tratti
        size_t prefix = 0;             // nodi di storia prima dell'inizio del percorso del mondo
        size_t srcSize = 0;            // impronta del percorso del mondo
        const int* srcData = nullptr;
        uint64_t srcHash = 0;
        double hashTime = -1;
        double s = 0;                  // ascissa mostrata della testa
        double offX = 0, offY = 0;     // scarto cartesiano residuo dopo un cambio di percorso
        double dispX = 0, dispY = 0;   // ultima posizione mostrata della testa
        double vNom = 8;               // ultima velocità nominale
        bool wasMoving = false, catching = false;
        double heading[kColumnMax] = {};
        bool hasHeading[kColumnMax] = {};
    };
    struct Source {
        uint64_t key = 0;
        const std::vector<int>* nodes = nullptr;
        const std::vector<int>* edges = nullptr;   // nullo per gli attori
        size_t leg = 0;
        double legPos = 0;             // m sull'arco (metrica del mondo); attori: m dall'inizio del percorso
        bool moving = false;
        int rule = 0;
        double factor = 1, cap = 1e9;
        double x = 0, y = 0, headingDeg = 0;
    };
    struct Walk { double ax = 0, ay = 0, bx = 0, by = 0, length = 0; };
    struct Walker { double x0 = 0, y0 = 0, ux = 0, uy = 0, length = 0, speed = 1.3, pauseFar = 0, pauseHome = 0, period = 1, phase = 0; };
    struct Town { double x = 0, y = 0; int cap = 0; bool empty = true; std::vector<Walker> walkers; };

    void refreshStep();
    Track& follow(const Source& src, bool& changed, bool& fresh);
    void rebuild(Track& t, const Source& src, bool fresh, double pending);
    double segSpeed(const Track& t, size_t seg) const;
    double advance(const Track& t, double s, double dt, double& v) const;
    static size_t segAt(const Track& t, double s);
    void pointAt(const Track& t, double s, double& x, double& y, double& headingDeg) const;
    double baseArc(const Track& t, const Source& src) const;
    // Aggiorna la traccia e aggiunge le entità (count mezzi in colonna; kinds[i] per ciascuno).
    void emit(const Source& src, const NearEntity& proto, int count, int tankers, unsigned gone = 0);
    bool inside(uint64_t key, double x, double y) const;
    double peopleBase(int place) const;
    bool walkerAt(const Walker& w, int index, double t, double hourNow, double base, NearEntity& e) const;
    void buildTowns() const;

    const World& world_;
    std::vector<NearEntity> entities_, next_;
    std::vector<uint64_t> entered_, left_;
    std::vector<Track> tracks_;
    mutable std::vector<Town> towns_;   // derivati dai dati alla prima richiesta
    int stamp_ = 0;
    struct Alarm { double x, y, radius, t0; };
    std::vector<Alarm> alarms_;
    double clock_ = 0;   // s reali dall'inizio
    // Percorso stradale della colonna di una formazione in marcia: punti e ascisse, calcolati una volta per viaggio.
    struct March { int from = -2, sector = -2, place = -2; double departed = -1; std::vector<std::pair<double, double>> pts; std::vector<double> cum; };
    std::vector<std::pair<int, March>> marches_;
    bool primed_ = false;
    double cx_ = 0, cy_ = 0;
    double lastTime_ = 0;          // tempo del mondo (passo + frazione) all'ultimo update
    double dWorld_ = 0, kAbs_ = 0, kHead_ = 0;
    // Condizioni del passo in corso (ricalcolate quando il calendario avanza).
    double stepTime_ = -1, stepHour_ = 12;
    RouteOptions convoyOpt_, civilOpt_;
    bool daylightNext_ = true;
};

}  // namespace mel::world
