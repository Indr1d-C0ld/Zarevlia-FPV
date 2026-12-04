// Guerra elettronica e squadre droni nel mondo (design/09 §3): disturbatori, goniometri e postazioni delle squadre droni
// come pedine con posizione, banda, livello e orario. Qui si decide solo dove sono e quando sono accesi: la fisica
// radio sta in sim/, e non c'è alcun modello di armi, effetti o danni.
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "mel/world/events.hpp"
#include "mel/world/network.hpp"
#include "mel/world/random.hpp"

namespace mel::world {

enum class ActorKind { Disturbatore, Goniometro, SquadraDroni };
enum class Band { Mhz900, Ghz24, Ghz58, Gnss };
const char* actorKindName(ActorKind k);   // "disturbatore", "goniometro", "squadra droni"
const char* bandName(Band b);             // "900 MHz", "2,4 GHz", "5,8 GHz", "GNSS"

// Riempito dal mondo a ogni passo.
struct ElectronicContext {
    double time = 0;         // s del mondo, fine del passo
    double hour = 12;        // ora locale
    bool night = false;
    double activityU = 1, activityK = 1;   // attività delle due parti (0,5–3): più attività, più ore accesi
};

struct ElectronicActor {
    int id = 0;
    ActorKind kind = ActorKind::Disturbatore;
    char side = 'U';
    Band band = Band::Ghz24;  // la banda non conta per le squadre droni
    int level = 1;            // 1–3: potenza (disturbatore), sensibilità (goniometro), consistenza (squadra)
    double x = 0, y = 0;      // m della mappa
    int node = -1;            // nodo stradale della postazione (in viaggio: quello di partenza)
    bool active = false;      // acceso / in ascolto / operativa in questo momento
    bool moving = false;      // in trasferimento: spento, posizione lungo il percorso
    bool detected = false;    // localizzato dal giocatore (lo segna il gioco con markDetected)
    double nextMove = 0;      // s del mondo del prossimo cambio di posto
    double nextSwitch = 0;    // s del mondo del prossimo cambio acceso/spento
    int dest = -1;            // nodo di arrivo, −1 se fermo
    bool retreating = false;  // il trasferimento in corso è un ritiro per la linea che si è mossa
    double progress = 0;      // m percorsi lungo il percorso
    double pathLength = 0;    // m del percorso
    std::vector<int> path;    // nodi dalla partenza all'arrivo (vuoto se fermo)
    int moves = 0;            // trasferimenti completati (ritiri compresi)
};

class Electronic {
public:
    static constexpr double kMinFront = 800;        // m: sotto questa distanza dalla linea ci si ritira
    static constexpr double kMinSpacing = 1500;     // m fra attori dello stesso tipo e lato
    static constexpr double kSpeed = 30 / 3.6;      // m/s in trasferimento

    explicit Electronic(const Network& net, uint64_t seed = 41);

    // Schieramento iniziale deterministico (dipende dal seme e dalla linea corrente). "time" è l'ora del mondo di partenza.
    void init(double time = 0);
    // Chiamato a passi di 60 s; regge dt più grandi (arrivi ed eventi vengono datati con meno precisione).
    void step(const ElectronicContext& c, double dt, EventLog& log);

    const std::vector<ElectronicActor>& actors() const { return actors_; }
    const ElectronicActor* find(int id) const;
    int count(ActorKind kind, char side) const;

    // Il giocatore ha localizzato l'attore: evento ge.scoperto; cambierà posto entro poche ore e all'arrivo torna non
    // scoperto. Falso se l'attore non esiste, è già scoperto o è in viaggio.
    bool markDetected(int id, double time, EventLog& log);
    // Per le prove: accende subito un apparato fermo e lo tiene acceso per `hours` ore.
    bool forceOn(int id, double time, double hours);

    // Attori accesi di un lato ('U', 'K'; 0 = entrambi) entro un raggio da un punto (per il modello radio e i compiti).
    std::vector<int> activeNear(double x, double y, double radius, char side) const;

    // Fascia di distanza dalla linea (m) prevista per un attore, secondo tipo, livello e banda.
    static void frontRange(const ElectronicActor& a, double& lo, double& hi);
    // Vero se l'attore è dal proprio lato e a più di kMinFront dalla linea corrente.
    bool valid(const ElectronicActor& a) const;
    // Località più vicina alla posizione dell'attore (indice in Network::places(), −1 se non ce ne sono).
    int nearestPlace(const ElectronicActor& a) const;

    std::string serialize() const;
    bool deserialize(const std::string& text);

private:
    struct Spec { ActorKind kind; char side; Band band; int level; };

    void refresh();                                  // tabelle per nodo, rifatte quando la linea cambia
    double nodeDistance(int node, char side) const { return side == 'U' ? dU_[node] : -dU_[node]; }
    bool spaced(const ElectronicActor& a, int node, double minDist) const;
    bool fits(const ElectronicActor& a, int node, double lo, double hi, double minDist) const;
    void deploy(const std::vector<Spec>& group, double time);
    double activity(const ElectronicActor& a, const ElectronicContext& c) const;
    double scheduleMove(double t, const ElectronicContext& c);
    void toggle(ElectronicActor& a, const ElectronicContext& c, EventLog& log);
    void setPath(ElectronicActor& a, const std::vector<int>& nodes, bool retreat);
    bool startMove(ElectronicActor& a, const ElectronicContext& c);
    void startRetreat(ElectronicActor& a, const ElectronicContext& c, EventLog& log);
    void advance(ElectronicActor& a, const ElectronicContext& c, double dt, EventLog& log);
    std::string describe(const ElectronicActor& a) const;
    std::string placeName(int node) const;

    const Network& net_;
    uint64_t seed_;
    Rng rng_;
    std::vector<ElectronicActor> actors_;
    int nextId_ = 1;
    // Derivati dai dati e dalla linea corrente (non salvati).
    std::vector<std::pair<double, double>> frontSeen_;
    std::vector<double> dU_, arc_, placeDist_;       // per nodo: distanza con segno per l'Unione, ascissa lungo la linea,
    std::vector<int> placeOf_;                       // distanza e indice della località più vicina
    std::vector<int> roadNodes_;
    double frontLength_ = 0;
};

}  // namespace mel::world
