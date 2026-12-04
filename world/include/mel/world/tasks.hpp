// Compiti emergenti verso la stazione di terra (design/09 §4): richieste di ricognizione, sorveglianza, scorta, ricerca
// di un disturbatore, osservazione e ingaggio di un punto designato, nate dallo stato del mondo. Il modulo non conosce fronte, fazioni né guerra
// elettronica: il mondo gli passa un contesto con i candidati. I compiti dicono solo dove andare, che cosa tenere
// inquadrato e per quanto.
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "mel/world/events.hpp"
#include "mel/world/network.hpp"
#include "mel/world/random.hpp"

namespace mel::world {

// Ingaggio: il comando autorizza lo sgancio del carico su un punto designato oltre la linea di contatto. È astratto:
// conta solo se il carico cade dentro la zona autorizzata (raggio del compito); nessun modello di effetti.
enum class TaskKind { Ricognizione, Sorveglianza, Scorta, RicercaDisturbatore, Osservazione, Ingaggio };
constexpr int kTaskKinds = 6;
// "ricognizione", "sorveglianza", "scorta", "ricerca_disturbatore", "osservazione", "ingaggio": è il tipo_missione delle statistiche.
const char* taskKindName(TaskKind k);
enum class TaskState { Offerto, Accettato, Completato, Fallito, Scaduto, Annullato };
const char* taskStateName(TaskState s);

// Riempito dal mondo a ogni passo.
struct TaskContext {
    double time = 0;                 // s del mondo, fine del passo
    double hour = 12;
    bool night = false;
    double visibilityM = 30000;      // dal meteo: con nebbia fitta niente ricognizioni né osservazioni nuove
    // Punto medio del settore; pressioni attese fra 0 e 1 circa (oltre 0,6 la cadenza delle offerte cresce);
    // shiftRate in m/giorno, negativo = l'Unione cede.
    struct Sector { int index = 0; double x = 0, y = 0; double pressureU = 0, pressureK = 0; double shiftRate = 0; };
    // Solo convogli dell'Unione in viaggio.
    struct ConvoyInfo { int id = 0; double x = 0, y = 0; std::string destination; double destFrontDistance = 0; double remainingS = 0; };
    // Disturbatori di Kestria accesi (posizione vera: il compito ne dà solo una zona).
    struct Emission { int id = 0; double x = 0, y = 0; std::string band; int level = 0; bool detected = false; };
    // Depositi dell'Unione sotto la soglia critica.
    struct LowStock { std::string depot; double x = 0, y = 0; double level = 0; };
    std::vector<Sector> sectors;
    std::vector<ConvoyInfo> convoys;
    std::vector<Emission> emissions;
    std::vector<LowStock> lowStocks;
};

struct Task {
    int id = 0;
    TaskKind kind = TaskKind::Ricognizione;
    TaskState state = TaskState::Offerto;
    double x = 0, y = 0, radius = 0;   // zona del compito (m). Ricerca: zona larga che contiene l'emittente, non centrata su
                                       // di esso. Scorta: posizione del convoglio, aggiornata a ogni passo.
    int subject = -1;                  // settore (ricognizione, osservazione), id del convoglio o dell'emittente, nodo dell'incrocio
    int priority = 1;                  // 1–3
    double created = 0, expires = 0;   // s del mondo
    double required = 0;               // km² ricogniti, secondi di sorveglianza/osservazione/scorta, 1 per ricerca e ingaggio
    double progress = 0;               // nelle stesse unità: ultimo valore riferito dal gioco
    int reward = 0;                    // punti (50–300)
    std::string title, text;           // in italiano, senza tabulazioni né a capo
    // Aggiunte rispetto alla specifica:
    double accepted = -1;              // quando è stato accettato (−1 = mai)
    double lastReport = -1;            // ultima report (−1 = mai)
    double missingSince = -1;          // ricerca: da quando l'emittente manca dal contesto (−1 = presente)
    double concluded = -1;             // quando è passato nello storico
    std::string cause;                 // motivo di fallimento o annullamento (vuoto altrimenti)
};

class Tasks {
public:
    static constexpr int kMaxOffered = 5;
    static constexpr int kMaxPerKind = 2;         // offerti dello stesso tipo
    static constexpr int kMaxAccepted = 2;
    static constexpr size_t kHistory = 50;
    static constexpr double kGeneratePeriod = 300;      // s: ogni quanto si valuta una nuova offerta
    static constexpr double kMeanInterval = 9000;       // s fra due offerte in condizioni normali (≈ 9 al giorno)
    static constexpr double kReportGrace = 1800;        // s: un compito con avanzamento recente non scade
    static constexpr double kEmitterGone = 7200;        // s: ricerca annullata se l'emittente manca più a lungo
    static constexpr double kFogLimit = 1500;           // m di visibilità: sotto, niente ricognizioni né osservazioni nuove
    static constexpr double kObservationVisibility = 3000;

    // La rete deve essere già caricata.
    explicit Tasks(const Network& net, uint64_t seed = 53);

    // Chiamato a passi di 60 s; aggiorna scadenze e soggetti a ogni passo, genera ogni 5 minuti.
    void step(const TaskContext& c, double dt, EventLog& log);
    // Offre subito un compito del tipo dato, con il contesto dell'ultimo passo (prove e regia). Falso se manca il candidato.
    // Con un punto di riferimento il compito nasce nel settore più vicino a quel punto (le missioni tengono i loro
    // obiettivi nello stesso settore). Restituisce l'id del compito, −1 se manca il candidato.
    int offerNow(TaskKind k, EventLog& log, bool near = false, double nearX = 0, double nearY = 0);
    const std::vector<Task>& tasks() const { return tasks_; }       // offerti e accettati (i conclusi passano nello storico)
    const std::vector<Task>& history() const { return history_; }   // ultimi kHistory conclusi, dal più vecchio
    const Task* find(int id) const;                                 // anche nello storico
    int offeredCount() const;
    int acceptedCount() const;

    bool accept(int id, double time, EventLog& log);    // al più kMaxAccepted accettati insieme
    bool decline(int id, double time, EventLog& log);   // il giocatore rifiuta un'offerta: sparisce, nessuna penalità
    // Il gioco riferisce l'avanzamento: "progress" è il valore complessivo raggiunto nelle unità di "required" (non un
    // incremento; può anche scendere, per esempio quando un'inquadratura continua si interrompe). Al raggiungimento di
    // "required" il compito è completato. Vale anche per un compito solo offerto (il giocatore ha agito da sé).
    bool report(int id, double progress, double time, EventLog& log);
    bool fail(int id, double time, const std::string& cause, EventLog& log);

    // Effetto astratto di un compito completato, per la regia: il mondo lo legge e lo consuma.
    struct Outcome { int taskId = 0; TaskKind kind = TaskKind::Ricognizione; int sector = -1; double x = 0, y = 0; };
    std::vector<Outcome> takeOutcomes();

    int completed() const { return completed_; }
    int failed() const { return failed_; }       // compresi gli accettati scaduti senza avanzamento
    int expired() const { return expired_; }     // solo offerte scadute
    int cancelled() const { return cancelled_; }
    int declined() const { return declined_; }
    int offeredTotal() const { return offeredTotal_; }

    std::string serialize() const;
    bool deserialize(const std::string& text);

private:
    struct SectorRef { int index = -1; double x = 0, y = 0; };

    void update(const TaskContext& c, EventLog& log);
    bool generate(const TaskContext& c, EventLog& log);
    bool make(TaskKind k, const TaskContext& c, Task& t);
    bool makeRecon(const TaskContext& c, Task& t);
    bool makeWatch(const TaskContext& c, Task& t);
    bool makeEscort(const TaskContext& c, Task& t);
    bool makeSearch(const TaskContext& c, Task& t);
    bool makeObservation(const TaskContext& c, Task& t);
    bool makeEngagement(const TaskContext& c, Task& t);
    std::vector<int> rankSectors(const TaskContext& c, TaskKind k);
    bool pointBeyond(double cx, double cy, double dMin, double dMax, double spread, TaskKind k, double& x, double& y);
    bool subjectBusy(TaskKind k, int subject, double time) const;
    bool zoneBusy(TaskKind k, double x, double y) const;
    int rewardFor(const Task& t, bool night) const;
    std::string where(double x, double y) const;
    int nearestSector(double x, double y) const;
    void conclude(size_t i, TaskState s, double time, const std::string& cause, EventLog& log);
    int indexOf(int id) const;

    const Network& net_;
    Rng rng_;
    std::vector<int> degree_;          // grado stradale dei nodi
    std::vector<Task> tasks_, history_;
    std::vector<Outcome> outcomes_;
    std::vector<SectorRef> sectors_;   // dal contesto dell'ultimo passo
    TaskContext lastContext_;          // per offerNow (non si salva)
    int forcedSector_ = -1;            // offerNow con un punto di riferimento: solo questo settore
    int nextId_ = 1;
    double nextOffer_ = -1;            // s del mondo; −1 = da fissare al primo passo
    int completed_ = 0, failed_ = 0, expired_ = 0, cancelled_ = 0, declined_ = 0, offeredTotal_ = 0;
};

}  // namespace mel::world
