// Fazioni e regia (design/09 §2): formazioni come pedine con forza, fatica e qualità; ogni 6 ore la regia di
// ciascuna parte decide la postura dei settori, manda le riserve e ruota le formazioni stanche. Ne escono la pressione
// per settore (che muove il fronte) e il livello di attività (che regola i consumi della logistica).
// È un gioco di equilibrio ASTRATTO: forza, fatica, pressione, appoggio e scorte sono indici adimensionali.
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "mel/world/events.hpp"
#include "mel/world/front.hpp"
#include "mel/world/logistics.hpp"
#include "mel/world/network.hpp"
#include "mel/world/random.hpp"

namespace mel::world {

enum class Posture { Tenere, Premere, Alleggerire };
const char* postureName(Posture p);

enum class FormationType { Fanteria, Appoggio, Riserva };   // Riserva: fanteria tenuta indietro all'inizio
enum class FormationState { InLinea, Riserva, Riposo, InMovimento };
const char* formationTypeName(FormationType t);
const char* formationStateName(FormationState s);

struct Formation {
    int id = 0;
    std::string name;
    char side = 'U';
    FormationType type = FormationType::Fanteria;
    double quality = 1;     // indice: Kestria più alta
    double strength = 1;    // 0–1
    double fatigue = 0;     // 0–1
    FormationState state = FormationState::InLinea;
    int sector = -1;        // settore in cui è in linea, o verso cui si muove; −1 nelle retrovie
    int place = -1;         // località (indice in Network::places) in cui è in riserva o a riposo, o verso cui si muove
    double arrival = 0;     // s del mondo: solo in movimento
    FormationState next = FormationState::InLinea;   // stato all'arrivo
    int relieves = 0;       // id della formazione a cui dà il cambio all'arrivo (0 = nessuna)
    // In movimento: da dove è partita (una località se va in linea, un settore se torna indietro) e quando. Serve a
    // mostrare la colonna in marcia; manca nei salvataggi più vecchi (−1: la colonna non si vede).
    int from = -1;
    double departed = 0;
};

// Effetto astratto comunicato dal gioco: moltiplica la pressione di un lato in un settore fino a "until".
struct SectorEffect {
    char side = 'U';
    int sector = 0;
    double factor = 1;
    double until = 0;
};

class Factions {
public:
    static constexpr double kDecisionInterval = 6 * 3600.0;   // s: cadenza della regia
    static constexpr double kQualityU = 0.80, kQualityK = 1.35;   // qualità predefinita delle formazioni
    static constexpr double kHoldBonusU = 1.00, kHoldBonusK = 1.20;   // a chi non preme (difesa in profondità)
    static constexpr double kPress = 1.30, kHold = 1.00, kEase = 0.75;   // fattore della postura
    static constexpr double kSupport = 0.25;        // ogni formazione d'appoggio piena e riposata: +25 % al settore
    static constexpr double kSupportMax = 1.60;     // tetto del moltiplicatore d'appoggio
    static constexpr double kSupplyFloor = 0.25;    // senza scorte resta questa frazione della pressione
    static constexpr double kMudBrake = 0.35, kSnowBrake = 0.25, kNightBrake = 0.20;   // freni di chi preme
    static constexpr double kSnowFrom = 10, kSnowFull = 40;   // cm: da qui la neve frena, qui frena del tutto
    static constexpr double kRefPressure = 1.6;     // pressione di riferimento per il logoramento
    static constexpr double kAttrition = 0.008;     // forza persa al giorno in linea sotto la pressione di riferimento
    static constexpr double kFatigueHold = 0.03, kFatiguePress = 0.10, kFatigueEase = -0.03;   // al giorno, in linea
    static constexpr double kRestFatigue = 0.25, kRestStrength = 0.08;        // recupero al giorno a riposo
    static constexpr double kReserveFatigue = 0.10, kReserveStrength = 0.04;  // recupero al giorno in riserva
    static constexpr double kMinStrength = 0.10;    // una pedina non sparisce mai
    static constexpr double kRotateFatigue = 0.60, kRotateStrength = 0.45;   // oltre: cambio appena c'è una riserva
    static constexpr double kReadyFatigue = 0.15, kReadyStrength = 0.85;     // dal riposo alla riserva
    static constexpr double kPressRatio = 1.30, kPressKeep = 1.10;   // rapporto per cominciare e per continuare a premere
    static constexpr double kWeakRatio = 0.70;      // rapporto sotto il quale si chiedono riserve
    static constexpr double kCeded = 400;           // m persi nel settore oltre i quali si chiedono riserve
    static constexpr double kNoise = 0.10;          // errore di stima della regia (deviazione standard relativa)
    static constexpr double kTravelSpeed = 12 / 3.6;   // m/s degli spostamenti delle formazioni
    static constexpr double kTravelFixed = 3600;    // s: preparazione di ogni spostamento

    Factions(const Network& net, const Logistics& log, const Front& front, uint64_t seed = 31);

    // Formazioni iniziali da <dataDir>/formazioni.csv; se il file manca le genera in modo deterministico (stessa
    // disposizione). Falso se il file c'è ma è sbagliato, o se il fronte non è inizializzato. Front::init va chiamato prima.
    bool init(const std::string& dataDir);

    // Avanza di dt secondi (pensato per passi di 60 s); la regia decide ogni kDecisionInterval. c descrive la fine del passo.
    void step(const CommandContext& c, double dt, EventLog& log);

    const std::vector<double>& pressure(char side) const { return pressure_[sideIndex(side)]; }   // per settore
    double activity(char side) const { return activity_[sideIndex(side)]; }   // 0,5–3, per Logistics::setActivity
    Posture posture(char side, int sector) const;

    // Effetto astratto comunicato dal gioco (esito di una sortita o di un compito): moltiplica la pressione di
    // "side" nel settore per "factor" (limitato a 0,5–1,5) fino a "until" (s del mondo). Evento regia.effetto.
    // Falso se lato o settore non esistono.
    bool applyEffect(char side, int sector, double factor, double until, EventLog& log);
    const std::vector<SectorEffect>& effects() const { return effects_; }

    const std::vector<Formation>& formations() const { return formations_; }
    const Formation* findFormation(int id) const;
    // Un mezzo o una posizione della formazione è stato messo fuori gioco dal reparto droni: la forza cala (mai sotto
    // il minimo). Falso se la formazione non esiste.
    bool attrit(int id, double amount, double time, EventLog& log);
    int count(char side) const;                           // formazioni del lato
    int count(char side, FormationType type) const;
    int count(char side, FormationState state) const;
    int reserves(char side) const { return count(side, FormationState::Riserva); }   // pronte nelle retrovie
    int inLine(char side, int sector) const;              // formazioni in linea nel settore (appoggio compreso)
    double meanStrength(char side) const;
    double meanFatigue(char side) const;
    // Efficienza delle scorte 0–1 vista dal settore: media dei kSupplyDepots depositi del lato più vicini.
    double supply(char side, int sector) const;
    static constexpr int kSupplyDepots = 2;
    // Fattore dell'ultimo passo per chi preme (fango, neve, notte): 1 = nessun freno.
    double pressCondition() const { return condition_; }
    int decisions() const { return decisions_; }          // cambi di postura, rinforzi e rotazioni decisi finora

    static double quality(char side) { return side == 'U' ? kQualityU : kQualityK; }
    static double holdBonus(char side) { return side == 'U' ? kHoldBonusU : kHoldBonusK; }

    // Prova e strumenti: sostituisce l'efficienza delle scorte di un lato con un valore fisso 0–1 (negativo = usa
    // i depositi veri). Serve a simulare un lato senza rifornimenti senza passare per la logistica.
    void setSupplyOverride(char side, double efficiency) { supplyOverride_[sideIndex(side)] = efficiency; }
    // Prova e strumenti: impone la postura di un settore fino alla prossima decisione della regia.
    void setPosture(char side, int sector, Posture p);

    // Salvataggio: righe di testo con campi separati da tabulazione. deserialize va chiamato dopo init e dopo
    // Front::deserialize; in caso di errore lo stato non cambia.
    std::string serialize() const;
    bool deserialize(const std::string& text);

private:
    struct SectorView {      // riassunto di un lato in un settore
        double infantry = 0;     // somma di forza × qualità × (1 − 0,5 fatica) delle formazioni in linea
        double support = 1;      // moltiplicatore d'appoggio
        double supply = 1;       // efficienza delle scorte 0–1
        double fatigue = 0;      // fatica media della fanteria in linea
        int line = 0;            // fanteria in linea
        int incoming = 0;        // fanteria in arrivo
        double base() const;     // pressione senza postura, condizioni ed effetti
    };
    static int sideIndex(char side) { return side == 'U' ? 0 : 1; }
    static char sideChar(int i) { return i == 0 ? 'U' : 'K'; }
    void generateDefault();
    bool loadFormations(const std::string& path);
    void finishInit();
    std::vector<SectorView> view(int side) const;
    void computePressure(const CommandContext& c);
    void wear(double days);
    void arrivals(const CommandContext& c, EventLog& log);
    void decide(int side, const CommandContext& c, EventLog& log);
    int pickReserve(int side, int sector) const;          // indice della riserva pronta più vicina, o −1
    int restPlace(int side, int sector) const;            // località delle retrovie più vicina al settore
    double travelTime(int place, int sector, double mud) const;
    void sendToLine(Formation& f, int sector, int relieves, const CommandContext& c);
    void sendBack(Formation& f, const CommandContext& c);
    double effectFactor(int side, int sector) const;

    const Network& net_;
    const Logistics& log_;
    const Front& front_;
    Rng rng_;
    uint64_t seed_;
    std::vector<Formation> formations_;
    std::vector<Posture> posture_[2];
    std::vector<double> pressure_[2];
    std::vector<double> since_[2];       // s del mondo: da quando vale la postura del settore
    std::vector<int> base_[2];           // fanteria in linea per settore nella disposizione iniziale
    std::vector<SectorEffect> effects_;
    double activity_[2] = {1, 1};
    double supplyOverride_[2] = {-1, -1};
    double nextDecision_ = 0;
    double time_ = 0;                    // fine dell'ultimo passo
    double condition_ = 1;
    int decisions_ = 0;
};

}  // namespace mel::world
