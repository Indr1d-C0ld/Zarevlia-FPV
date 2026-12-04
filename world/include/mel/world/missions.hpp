// Generatore di missioni per il reparto droni (design/14). Una missione è un ordine del comando: uno o due obiettivi
// nello stesso settore (compiti di tasks.hpp), le minacce previste nella zona, l'allestimento consigliato, le regole
// d'ingaggio da ricordare, un premio per la missione compiuta in tutti i suoi obiettivi e, alla fine, un rapporto.
// Sta sopra il mondo come la zona vicina: lo legge e gli chiede di offrire e accettare i compiti. Lo stato delle
// missioni non entra nel salvataggio del mondo (i compiti sì): dopo un caricamento il comando ne propone una nuova.
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "mel/world/world.hpp"

namespace mel::world {

enum class MissionState { Proposta, Accettata, Compiuta, Parziale, Fallita, Rifiutata, Scaduta };
const char* missionStateName(MissionState s);

struct MissionObjective {
    int taskId = -1;
    TaskKind kind = TaskKind::Ricognizione;
    std::string title;
    TaskState state = TaskState::Offerto;
    int reward = 0;
};

struct MissionThreat {
    int level = 1;            // 1 da tenere presente, 2 seria, 3 grave
    std::string text;
};

// Allestimento consigliato dal comando; il pilota decide.
struct MissionLoadout {
    bool fiber = false;       // drone in fibra invece che radio
    int relay = 0;            // 0 nessuno, 1 aerostato, 2 ripetitore a terra, 3 drone madre
    double payloadKg = 0;
    bool strike = false;          // il carico consigliato è la carica d'urto (attacco in prima persona): il drone non torna
    std::vector<std::string> reasons;
};

// Dati del volo durante la missione: li raccoglie il gioco e li passa con Missions::setFlight finché la missione è in corso.
struct MissionFlight {
    double flightMin = 0, distanceKm = 0, maxAglM = 0;
    double minLinkQuality = 100;   // % più bassa del collegamento di comando
    double degradedVideoS = 0;     // s con il video degradato, fermo o perso
    double jammedS = 0;            // s sotto disturbo
    double consumedMah = 0;
    int sorties = 0, dronesLost = 0, loadsDropped = 0, targetsHit = 0;
    int dronesExpended = 0;        // droni impiegati in un attacco con la carica d'urto: non sono perdite
};

// Analisi dell'operato a missione conclusa (design/14): il conto dei punti voce per voce, la cronologia degli eventi
// dall'accettazione, il giudizio con le sue ragioni.
struct DebriefEntry {
    double minute = 0;        // dall'accettazione
    int kind = 0;             // 0 fatto, 1 a favore, 2 contro
    int points = 0;
    std::string text;
};
struct Debrief {
    bool valid = false;
    int objectivesDone = 0, objectivesTotal = 0;
    int pointsTasks = 0, pointsHits = 0, pointsBonus = 0, pointsViolations = 0, pointsLosses = 0, pointsNet = 0;
    int violations = 0, losses = 0, targetsHit = 0;
    double minutes = 0;
    int grade = 0;            // 0 insufficiente, 1 mediocre, 2 sufficiente, 3 buono, 4 ottimo
    std::string gradeName;
    std::vector<std::string> remarks;     // le ragioni del giudizio e ciò che si può fare meglio
    std::vector<DebriefEntry> timeline;
    MissionFlight flight;
};
const char* gradeName(int grade);

// Briefing: l'ordine di missione per esteso, a paragrafi con il loro titolo (situazione, missione, esecuzione, minacce,
// meteo, collegamenti, allestimento, regole d'ingaggio, tempi e premi). Si ricalcola finché la missione è proposta.
struct BriefSection {
    std::string title;
    std::vector<std::string> lines;
};

struct Mission {
    int id = 0;
    std::string code;         // nome in codice, due parole
    std::string title;        // che cosa si fa, in breve
    std::string briefing;     // l'ordine, in una frase o due
    MissionState state = MissionState::Proposta;
    double x = 0, y = 0;      // centro della zona d'operazione (m della mappa)
    double distanceKm = 0;    // dalla base del reparto
    double depthKm = 0;       // oltre la linea di contatto (negativo: dal lato dell'Unione)
    double created = 0, expires = 0, concluded = -1;
    std::vector<MissionObjective> objectives;
    std::vector<MissionThreat> threats;
    std::vector<std::string> rules;   // regole d'ingaggio da ricordare
    MissionLoadout loadout;
    std::vector<BriefSection> brief;  // briefing per esteso
    double routeDeg = 0;              // rotta dalla base alla zona, gradi bussola
    double transitMin = 0;            // minuti di volo dalla base alla zona, a velocità di crociera
    int bonus = 0;            // punti in più se tutti gli obiettivi sono compiuti
    // Per il rapporto: stato del reparto all'accettazione.
    int scoreAtStart = 0, lossesAtStart = 0, violationsAtStart = 0;
    double accepted = -1;
    std::vector<std::string> report;  // righe del rapporto finale (vuoto finché la missione è in corso)
    MissionFlight flight;             // dati del volo, aggiornati dal gioco
    Debrief debrief;                  // valido a missione conclusa (non per le rifiutate e le scadute)
};

class Missions {
public:
    static constexpr size_t kHistory = 20;
    static constexpr double kThreatRange = 6000;     // m dal centro: le minacce considerate
    static constexpr double kNextAfter = 600;        // s del mondo fra una missione conclusa e la proposta successiva

    Missions(World& world, double baseX, double baseY, std::uint64_t seed = 97);
    void setBase(double x, double y) { baseX_ = x; baseY_ = y; }

    // Da chiamare a ogni fotogramma o passo: aggiorna gli obiettivi, conclude la missione, ne propone una nuova quando
    // non ce n'è una in corso. Restituisce vero se qualcosa è cambiato (nuova proposta, obiettivo o missione conclusi).
    bool update();
    // Proposta o accettata; nullo se il comando non ha nulla da ordinare adesso.
    const Mission* current() const { return hasCurrent_ ? &current_ : nullptr; }
    const std::vector<Mission>& history() const { return history_; }   // concluse, dalla più vecchia
    bool accept();     // accetta la proposta: accetta tutti i suoi obiettivi; falso se il pilota ha già altri compiti accettati
    bool decline();    // rifiuta la proposta: i suoi compiti spariscono, nessuna penalità
    // Il gioco riferisce i dati del volo della missione in corso (valori complessivi dall'accettazione).
    void setFlight(const MissionFlight& f) { if (hasCurrent_ && current_.state == MissionState::Accettata) current_.flight = f; }
    // Fa proporre subito una missione (prove e regia); con un tipo di obiettivo, una missione che lo contiene.
    bool proposeNow();
    bool proposeNow(TaskKind mustHave);

    // Salvataggio: la missione proposta o in corso e i contatori (lo storico no). Si carica dopo il mondo: se i compiti
    // della missione non ci sono più, la missione si scarta e il comando ne proporrà un'altra.
    std::string serialize() const;
    bool deserialize(const std::string& text);

    int completed() const { return completed_; }
    int failed() const { return failed_; }

private:
    bool build(int forcedTemplate);
    void assess(Mission& m) const;
    void conclude(MissionState s);
    void analyse(Mission& m) const;
    void writeBrief(Mission& m) const;

    World& world_;
    double baseX_, baseY_;
    std::uint64_t rng_;
    Mission current_;
    bool hasCurrent_ = false;
    std::vector<Mission> history_;
    int nextId_ = 1, completed_ = 0, failed_ = 0;
    double nextProposal_ = 0;
    double rnd();
};

}  // namespace mel::world
