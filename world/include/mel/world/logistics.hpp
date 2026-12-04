// Logistica a pedine (design/08 §5): depositi con scorte e consumi, ordini di rifornimento, convogli che percorrono
// la rete stradale dal proprio lato del fronte, riparazione dei ponti. È un gioco di scorte ASTRATTO: quantità,
// percorsi e tempi. Un convoglio "perso" è solo un evento che il gioco comunica con destroyConvoy.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>
#include "mel/world/events.hpp"
#include "mel/world/network.hpp"
#include "mel/world/random.hpp"

namespace mel::world {

enum class Resource { Munizioni, Carburante, Ricambi, Batterie, Droni };
inline constexpr int kResources = 5;
const char* resourceName(Resource r);

using Stock = std::array<double, kResources>;   // munizioni, carburante e ricambi in tonnellate; batterie e droni in unità

// Riempito dal mondo a ogni passo (la logistica non chiama Calendar né Weather).
struct LogisticsContext {
    double time = 0;            // s del mondo, all'inizio del passo
    double hour = 12;           // ora locale
    bool night = false;         // sole sotto il crepuscolo civile
    double secondsToNight = 0;  // attesa fino alla prossima notte (0 se è già notte)
    double secondsToDay = 0;    // attesa fino al prossimo giorno (0 se è già giorno)
    double mud = 0;             // 0–1
};

struct Depot {
    std::string name, role, sourceName;
    char side = 'U';
    bool external = false;      // fonte "esterno": rifornito da fuori mappa
    int source = -1;            // indice del deposito fonte, −1 per i siti esterni
    int place = -1, node = -1;  // località e nodo stradale nella rete
    double x = 0, y = 0;
    double frontDistance = 0;   // m dalla linea di contatto
    bool nearFront = false;     // entro Logistics::kNearFront: i convogli che vi sono diretti preferiscono la notte
    Stock capacity{}, use{}, stock{};   // use: consumo al giorno ad attività 1
    std::array<bool, kResources> critical{};   // sotto la soglia critica (con isteresi)
    bool orderPending = false;  // ordine in attesa di partire (notte, scorte della fonte, percorso)
    double orderTime = 0;       // quando è stato emesso l'ordine
    bool blocked = false;       // nessun percorso all'ultimo tentativo
    bool blockedReported = false;
    double nextResupply = -1;   // solo siti esterni: prossimo arrivo da fuori mappa (−1 = da fissare al primo passo)

    double relative(Resource r) const;   // scorta / capacità (1 se la capacità è nulla)
    double minRelative() const;          // minimo fra le risorse con capacità
    // Indice di efficienza 0–1 per W4: 1 finché la scorta più bassa resta sopra la soglia d'ordine, poi cala
    // linearmente fino a 0 con la scorta a zero.
    double efficiency() const;
    bool anyCritical() const;
};

enum class ConvoyState { InViaggio, Fermo };   // Fermo: un ponte distrutto gli ha tolto ogni percorso
const char* convoyStateName(ConvoyState s);

struct Convoy {
    int id = 0;
    char side = 'U';
    int from = -1, to = -1;     // indici dei depositi
    Stock cargo{};
    double x = 0, y = 0;        // posizione sulla mappa (m)
    ConvoyState state = ConvoyState::InViaggio;
    Route route;                // dal punto in cui è stato calcolato l'ultima volta fino alla destinazione
    int edgeIndex = 0;          // arco del percorso su cui si trova
    double edgeProgress = 0;    // m percorsi su quell'arco
    double departTime = 0;      // s del mondo
    double travelled = 0;       // m dalla partenza
    bool blockedReported = false;
    // Colpi subiti (design/13): posti della colonna rimasti sulla strada come relitti (bit i = posto i, 0 = testa),
    // carico perso con loro, e fino a quando la colonna resta ferma a riordinarsi.
    unsigned gone = 0;
    Stock struck{};
    double haltUntil = 0;       // s del mondo
};

struct Repair {
    int bridge = -1;
    BridgeState from = BridgeState::Distrutto;   // stato che si sta riparando (il successivo è quello migliore)
    double doneAt = 0;                           // s del mondo
};

struct SideStats {
    int departed = 0, arrived = 0, lost = 0;
    double travelTime = 0;      // s, somma sui convogli arrivati
};

class Logistics {
public:
    static constexpr double kInitialFill = 0.80;      // scorte iniziali
    static constexpr double kOrderLevel = 0.40;       // sotto questa frazione parte un ordine
    static constexpr double kTargetLevel = 0.90;      // il convoglio riporta fin qui
    static constexpr double kCriticalLevel = 0.15;    // evento scorta.critica
    static constexpr double kCriticalClear = 0.25;    // isteresi
    static constexpr double kNearFront = 8000;        // m: entro questa distanza si viaggia di notte
    static constexpr double kFrontMargin = 1000;      // m: distanza minima dei percorsi dalla linea
    static constexpr double kRepairMinFront = 1500;   // m: i ponti più vicini alla linea non si riparano
    static constexpr double kRepairDestroyed = 4 * 86400.0;   // distrutto → danneggiato (±10 %)
    static constexpr double kRepairDamaged = 2 * 86400.0;     // danneggiato → intatto (±10 %)
    static constexpr double kResupplyInterval = 12 * 3600.0;  // arrivi da fuori mappa (±20 min)
    static constexpr Stock kConvoyCapacity = {120, 80, 30, 800, 100};   // portata di un convoglio per risorsa
    static constexpr double kMaxStep = 60;            // s: sotto-passo interno

    explicit Logistics(Network& net, uint64_t seed = 23);   // la rete non è const: le riparazioni cambiano i ponti

    // Legge world/data/depositi.csv e azzera lo stato. Falso se il file manca o cita località o fonti sconosciute.
    bool loadDepots(const std::string& csvPath);

    // Avanza di dt secondi (sotto-passi di al più kMaxStep). c descrive l'inizio del passo.
    void step(const LogisticsContext& c, double dt, EventLog& log);

    void setActivity(char side, double level);   // 0–3: moltiplica i consumi; predefinito 1
    double activity(char side) const { return side == 'U' ? activity_[0] : activity_[1]; }

    // Evento del gioco: il convoglio è perso con il suo carico. Falso se l'id non è in viaggio.
    bool destroyConvoy(int id, double time, EventLog& log);
    // Un mezzo della colonna (posto slot su count, di cui le ultime tankers sono autocisterne) è messo fuori gioco:
    // resta sulla strada, la sua parte di carico è persa, la colonna si ferma kStrikeHalt e riparte senza di lui.
    // Perso l'ultimo mezzo, il convoglio è perso. Falso se il convoglio non c'è o il posto era già perso.
    static constexpr double kStrikeHalt = 900;   // s del mondo
    bool strikeConvoy(int id, int slot, int count, int tankers, double time, EventLog& log);
    // Evento del gioco: cambia lo stato di un ponte nella rete, emette ponte.stato e fa ripartire la riparazione.
    void setBridgeState(int bridge, BridgeState s, double time, EventLog& log);

    const std::vector<Depot>& depots() const { return depots_; }
    const std::vector<Convoy>& convoys() const { return convoys_; }
    const std::vector<Repair>& repairs() const { return repairs_; }
    int findDepot(const std::string& name) const;   // indice o −1
    const Convoy* findConvoy(int id) const;
    const SideStats& stats(char side) const { return side == 'U' ? stats_[0] : stats_[1]; }
    bool repairable(int bridge) const;              // nel territorio di una fazione, lontano dalla linea

    // Salvataggio: righe di testo con campi separati da tabulazione. Lo stato dei ponti lo salva Network.
    // deserialize va chiamato dopo loadDepots (e dopo Network::deserialize); in caso di errore lo stato non cambia.
    std::string serialize() const;
    bool deserialize(const std::string& text);

private:
    void subStep(double t, double h, bool night, double mud, EventLog& log);
    void syncRepairs(double t, EventLog& log);
    void resupplyExternal(double t, EventLog& log);
    void consume(double t, double h, EventLog& log);
    void dispatch(int depot, double t, const RouteOptions& base, EventLog& log);
    void moveConvoys(double t, double h, const RouteOptions& base, EventLog& log);
    bool reroute(Convoy& c, const RouteOptions& o);
    void updatePosition(Convoy& c) const;
    bool hasConvoyFor(int depot) const;
    static int sideIndex(char side) { return side == 'U' ? 0 : 1; }

    Network& net_;
    Rng rng_;
    std::vector<Depot> depots_;
    std::vector<Convoy> convoys_;
    std::vector<Repair> repairs_;
    double activity_[2] = {1, 1};
    SideStats stats_[2];
    int nextId_ = 1;
    bool routesDirty_ = false;   // un ponte è cambiato: percorsi da ricalcolare al prossimo sotto-passo
};

}  // namespace mel::world
