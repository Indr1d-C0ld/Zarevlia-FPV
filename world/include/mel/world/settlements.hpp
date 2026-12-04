// Villaggi e vita civile (design/08 §4): popolazione e sfollamento delle località, attività nei campi per mese e ora,
// mercati, viaggi civili (auto, trattori, autobus) e pattuglie di osservatori MOI come pedine sulla rete stradale.
// Contenuto civile e astratto: le pedine hanno solo tipo, compito e posizione; la zona vicina (W5) le renderà visibili.
// Deterministico per seme; non chiama né il calendario né il meteo: il mondo passa un CivilContext già calcolato.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <tuple>
#include <vector>
#include "mel/world/calendar.hpp"
#include "mel/world/events.hpp"
#include "mel/world/network.hpp"
#include "mel/world/random.hpp"

namespace mel::world {

// Riempito dal mondo a ogni passo: descrive l'istante di FINE del passo (il passo copre [time − dt, time]).
struct CivilContext {
    double time = 0;        // s del mondo
    int64_t day = 0;        // giorni dall'inizio della campagna
    int month = 6, weekday = 0;   // 1–12; 0 = lunedì
    double hour = 12;       // ora locale
    bool daylight = true;   // sole sopra l'orizzonte
    Season season = Season::Estate;
    double precipitationMmH = 0, mud = 0, snowDepthCm = 0, temperatureC = 15;
};

enum class Activity { Deserto, Notte, Paese, Riparo, Mercato, Semina, Mietitura, Raccolta, Aratura, Campi };
const char* activityName(Activity a);   // "deserto", "notte", "vita di paese", "al riparo", "mercato", "semina", …

enum class PawnKind { Auto, Trattore, Autobus, Moi };
const char* pawnKindName(PawnKind k);
enum class PawnTask { Pendolare, Commissione, Mercato, Campi, Linea, Pattuglia };
const char* pawnTaskName(PawnTask t);
// Andata: verso la meta; Sosta: ferma alla meta; Ritorno: verso l'origine (all'arrivo la pedina civile sparisce).
enum class PawnPhase { Andata, Sosta, Ritorno, Arrivata };

// Una località con la sua popolazione. villages()[i] corrisponde a Network::places()[i] (le basi restano a zero).
struct Village {
    int place = -1;
    char side = 'K';            // lato su cui si trova ('F' risolto con Network::sideOf)
    bool city = false;
    bool isolated = true;       // senza civili in viaggio: base, vuota o col nodo stradale oltre la linea
    double frontDistance = 0;   // m
    int residents = 0, present = 0, displaced = 0;   // residents = present + displaced
    int center = -1;            // località di riferimento del proprio lato (la città, se c'è), o −1
    int commuterQuota = 0, tractorQuota = 0;         // pedine al massimo, proporzionali ai presenti
    bool busLine = false;       // autobus a orari da e per la città di riferimento
    std::vector<int> fieldNodes;                     // nodi stradali fra i campi, mete dei trattori
    double fieldLevel = 0;      // attività nei campi 0–1
    Activity activity = Activity::Paese;
    bool marketOpen = false;
    // Contabilità del giorno (salvata).
    int64_t bookDay = -1;
    int sentCommuters = 0, sentMarket = 0, busNext = 0;
};

struct Pawn {
    int id = 0;
    PawnKind kind = PawnKind::Auto;
    PawnTask task = PawnTask::Commissione;
    PawnPhase phase = PawnPhase::Andata;
    int home = -1;              // località di origine (per le pattuglie MOI: dove sostano o da dove sono partite)
    int dest = -1;              // località di meta, o −1 (campi)
    int fromNode = -1, toNode = -1;   // nodi di origine e di meta del viaggio intero
    char side = 'K';            // lato su cui viaggia ('U' o 'K'); 'N' per le pattuglie MOI, neutrali
    bool moving = false;
    double x = 0, y = 0;        // m della mappa
    double speed = 0;           // m/s, 0 se ferma
    double headingDeg = 0;      // direzione di marcia nel piano della mappa (0 = est, 90 = nord)
    double timer = 0;           // s del mondo: fine della sosta (o rientro previsto)
    Route route;                // tratta in corso
    size_t leg = 0;             // arco corrente della tratta
    double legPos = 0;          // m percorsi sull'arco corrente
};

class Settlements {
public:
    static constexpr int kMaxPawns = 200;        // tetto delle pedine, pattuglie comprese
    static constexpr int kPatrols = 2;           // pattuglie MOI (le prime pedine dell'elenco, mai rimosse)
    static constexpr double kDecisionStep = 900; // s: sotto-passo massimo delle decisioni

    explicit Settlements(const Network& net, uint64_t seed = 11);
    // Popolazione e sfollamento dalle località della rete, mete dei campi, pattuglie al loro posto.
    void init();
    // Avanza di dt secondi fino all'istante descritto da c. Regge dt grandi e irregolari: decide a sotto-passi di al
    // più kDecisionStep (ricostruendo ora e giorno all'indietro da c) e muove le pedine col tempo reale.
    void step(const CivilContext& c, double dt, EventLog& log);

    const std::vector<Village>& villages() const { return villages_; }
    const std::vector<Pawn>& pawns() const { return pawns_; }
    int totalResidents() const;
    int totalPresent() const;
    int totalDisplaced() const;
    int pawnCount() const { return static_cast<int>(pawns_.size()); }
    int count(PawnKind k) const;          // pedine di un tipo, ferme o in viaggio
    int moving(PawnKind k) const;         // pedine di un tipo in movimento
    int movingCivilians() const;          // auto, trattori e autobus in movimento
    // Giorno di mercato per una località (solo le città con abitanti presenti).
    bool marketDay(int place, int weekday) const;
    static constexpr double kMarketOpen = 7, kMarketClose = 13;   // ore locali

    // Salvataggio: righe "CIV", "CIV_V", "CIV_P" con campi separati da tabulazione. Le righe d'altro tipo sono
    // ignorate. deserialize va chiamato sulla stessa rete (stessi dati) del salvataggio.
    std::string serialize() const;
    bool deserialize(const std::string& text);

private:
    void derive();
    void substep(const CivilContext& k, double h, EventLog& log);
    void updateVillage(Village& v, const CivilContext& k, EventLog& log);
    void advance(Pawn& p, double h, const CivilContext& k, EventLog& log);
    void arrive(Pawn& p, const CivilContext& k, EventLog& log);
    void turnBack(Pawn& p, const CivilContext& k);
    void placePawn(Pawn& p, bool newLeg);
    bool spawn(PawnKind kind, PawnTask task, int home, int dest, int fromNode, int toNode, char side, double timer,
               const CivilContext& k);
    bool startLeg(Pawn& p, int from, int to, const CivilContext& k);
    const Route& cachedRoute(int from, int to, char side, const CivilContext& k);
    void decideDepartures(const CivilContext& k, double h);
    void decidePatrols(const CivilContext& k);

    const Network& net_;
    uint64_t seed_;
    Rng rng_;
    bool initialized_ = false;
    int nextId_ = 1;
    std::vector<Village> villages_;
    std::vector<Pawn> pawns_;
    std::vector<int> contested_;   // località 'F', mete delle pattuglie
    // Percorsi già calcolati (derivati: non si salvano): chiave = da, a, lato, notte, fango a quarti.
    std::map<std::tuple<int, int, char, bool, int>, Route> cache_;
    std::vector<int> cacheBridges_;
};

}  // namespace mel::world
