// Il mondo di Zarevlia (design/08 e 09): riunisce calendario, meteo, rete, villaggi, logistica, fronte, regia delle
// fazioni, guerra elettronica e compiti, li fa avanzare a passi fissi di 60 s con la scala del tempo scelta, pubblica gli eventi e salva tutto su file. Indipendente da Unreal.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include "mel/world/calendar.hpp"
#include "mel/world/electronic.hpp"
#include "mel/world/events.hpp"
#include "mel/world/factions.hpp"
#include "mel/world/front.hpp"
#include "mel/world/logistics.hpp"
#include "mel/world/network.hpp"
#include "mel/world/settlements.hpp"
#include "mel/world/tasks.hpp"
#include "mel/world/weather.hpp"

namespace mel::world {

class World {
public:
    static constexpr double kStep = 60.0;          // s: passo fisso del mondo
    static constexpr double kFrontStep = 3600.0;   // s: il fronte si aggiorna ogni ora
    static constexpr int kBackups = 3;             // copie di sicurezza del salvataggio
    static constexpr int kSaveVersion = 2;

    explicit World(uint64_t seed = 1);
    // Carica i dati (world/data) e porta il mondo all'inizio della campagna. Falso se manca qualcosa.
    bool start(const std::string& dataDir);
    bool started() const { return started_; }
    uint64_t seed() const { return seed_; }

    // Scala del tempo: 1 durante le sortite; a terra 1, 10, 60 o 360 (design/08 §1). Limitata a 0–3600.
    void setTimeScale(double s);
    double timeScale() const { return scale_; }
    // Tempo del mondo (s) già trascorso dall'ultimo passo e non ancora simulato: serve a interpolare le pedine.
    double pendingSeconds() const { return pending_; }
    // Avanza di dt secondi REALI (× la scala). Restituisce i passi del mondo compiuti.
    int advance(double realSeconds);
    // Avanza di un tempo del MONDO (salti a terra: "fino all'alba", "fino alle 22").
    int advanceWorld(double worldSeconds);
    int skipToLocalHour(double hour) { return advanceWorld(cal_.nextLocalHour(cal_.seconds(), hour) - cal_.seconds()); }
    int skipToDawn() { return advanceWorld(cal_.nextSunCrossing(cal_.seconds(), -0.83, true) - cal_.seconds()); }

    const Calendar& calendar() const { return cal_; }
    const Weather& weather() const { return weather_; }
    const Network& network() const { return net_; }
    const Settlements& settlements() const { return *civ_; }
    const Logistics& logistics() const { return *log_; }
    const Front& front() const { return *front_; }
    const Factions& factions() const { return *fac_; }
    const Electronic& electronic() const { return *ew_; }
    const Tasks& tasks() const { return *tasks_; }
    const EventLog& events() const { return events_; }
    bool night() const { return night_; }          // sole sotto il crepuscolo civile (−6°)

    // Eventi del gioco verso il mondo.
    bool destroyConvoy(int id) { return log_->destroyConvoy(id, cal_.seconds(), events_); }
    bool strikeConvoy(int id, int slot, int count, int tankers) { return log_->strikeConvoy(id, slot, count, tankers, cal_.seconds(), events_); }
    void setBridgeState(int bridge, BridgeState s) { log_->setBridgeState(bridge, s, cal_.seconds(), events_); }
    // Compiti della stazione di terra: il giocatore accetta o rifiuta, il gioco riferisce l'avanzamento.
    bool acceptTask(int id) { return tasks_->accept(id, cal_.seconds(), events_); }
    bool declineTask(int id) { return tasks_->decline(id, cal_.seconds(), events_); }
    bool reportTask(int id, double progress) { const bool ok = tasks_->report(id, progress, cal_.seconds(), events_); tally(); return ok; }
    bool failTask(int id, const std::string& cause) { return tasks_->fail(id, cal_.seconds(), cause, events_); }
    // Il giocatore ha localizzato un attore elettronico.
    bool markDetected(int id) { return ew_->markDetected(id, cal_.seconds(), events_); }
    bool forceEmitterOn(int id, double hours) { return ew_->forceOn(id, cal_.seconds(), hours); }   // per le prove
    // Effetto astratto di una sortita sulla pressione di un lato in un settore (design/09 §2), per "hours" ore.
    bool applyEffect(char side, int sector, double factor, double hours) {
        return fac_->applyEffect(side, sector, factor, cal_.seconds() + hours * 3600.0, events_);
    }

    // Perdita di un mezzo del reparto riferita dal gioco (esito astratto): entra nel registro come "reparto.perdita",
    // con il costo in punti come valore negativo.
    void reportLoss(const std::string& subject, int points, const std::string& text) {
        events_.add(cal_.seconds(), "reparto.perdita", subject, -std::abs(points), text);
        tally();
    }

    // Violazione delle regole d'ingaggio (uno sgancio a spoletta armata fuori da una zona autorizzata): toglie punti e
    // resta nel registro. Non è una perdita di mezzi.
    void reportViolation(int points, const std::string& text) {
        events_.add(cal_.seconds(), "reparto.violazione", "regole_ingaggio", -std::abs(points), text);
        tally();
    }
    int violations() const { return violations_; }
    // Un mezzo o una posizione di una formazione messo fuori gioco: la formazione perde forza (design/15).
    bool attritFormation(int id, double amount) { return fac_->attrit(id, amount, cal_.seconds(), events_); }
    // Bersaglio colpito dentro una zona autorizzata: premio in punti secondo l'esito del colpo (design/13).
    void reportTargetHit(int points, const std::string& text) {
        events_.add(cal_.seconds(), "reparto.colpo", "bersaglio", std::abs(points), text);
        tally();
    }
    // Offre subito un compito del tipo dato (prove e regia); falso se il mondo non ha un candidato.
    bool offerTask(TaskKind k) { return tasks_->offerNow(k, events_) >= 0; }
    // Lo stesso, nel settore più vicino a un punto; restituisce l'id del compito o −1.
    int offerTaskNear(TaskKind k, double x, double y) { return tasks_->offerNow(k, events_, true, x, y); }
    int offerTaskAnywhere(TaskKind k) { return tasks_->offerNow(k, events_); }
    // Missione compiuta in tutti i suoi obiettivi: premio in più (design/14).
    void reportMissionBonus(int points, const std::string& text) {
        events_.add(cal_.seconds(), "missione.compiuta", "missione", std::abs(points), text);
        tally();
    }

    // Punteggio del reparto: premi dei compiti completati meno il costo delle perdite. Si aggiorna dagli eventi e si
    // salva col mondo (il registro tiene solo gli ultimi eventi, il punteggio no).
    int score() const { return score_; }
    int tasksCompleted() const { return tasksDone_; }
    int losses() const { return losses_; }

    // Salvataggio: testo a sezioni con versione e somma di controllo, scrittura atomica e kBackups copie a rotazione.
    // load prova il file e poi le copie; il mondo deve essere già partito con gli stessi dati. Se nessuna copia è
    // valida restituisce falso e il mondo resta com'era.
    std::string serialize() const;
    bool deserialize(const std::string& text);
    bool save(const std::string& path) const;
    bool load(const std::string& path);

private:
    void step();
    void command(double t1, const DateTime& d1);
    void refreshTwilight();
    void tally();   // somma al punteggio gli eventi non ancora contati

    uint64_t seed_;
    bool started_ = false;
    std::string dataDir_;
    Calendar cal_;
    Weather weather_;
    Network net_;
    std::unique_ptr<Settlements> civ_;
    std::unique_ptr<Logistics> log_;
    std::unique_ptr<Front> front_;
    std::unique_ptr<Factions> fac_;
    std::unique_ptr<Electronic> ew_;
    std::unique_ptr<Tasks> tasks_;
    double frontPending_ = 0;              // s accumulati dall'ultimo passo del fronte (ogni kFrontStep)
    EventLog events_;
    size_t tallied_ = 0;                   // eventi già contati nel punteggio (events_.total())
    int score_ = 0, tasksDone_ = 0, losses_ = 0, violations_ = 0;
    double scale_ = 1, pending_ = 0;       // pending_: tempo del mondo non ancora trasformato in passi
    Season season_ = Season::Estate;
    bool night_ = false;
    double nextDusk_ = 0, nextDawn_ = 0;   // prossimi passaggi del sole per −6° (derivati, non salvati)
};

}  // namespace mel::world
