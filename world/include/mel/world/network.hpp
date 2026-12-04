// Rete del mondo: strade e ferrovia (world/data, da tools/terrain/world_data.py), ponti con il loro stato, località e
// linea di contatto. Percorsi più rapidi con ponti, fango e notte. Coordinate in metri della mappa (0…32004).
#pragma once
#include <string>
#include <vector>

namespace mel::world {

enum class RoadType { Principale, Secondaria, Ferrovia };
enum class BridgeState { Intatto, Danneggiato, Distrutto };
const char* bridgeStateName(BridgeState s);

struct Node { double x = 0, y = 0; bool rail = false; };
struct Edge { int a = 0, b = 0; double length = 0; RoadType type = RoadType::Secondaria; int bridge = -1; };
struct Bridge { double x = 0, y = 0; bool rail = false; BridgeState state = BridgeState::Intatto; bool dam = false; };
struct Place {
    std::string name, type;   // tipo: citta, villaggio, nodo, base
    double x = 0, y = 0;
    char side = 'F';          // U = Unione, K = Kestria, F = conteso (sul fronte)
    int node = -1, railNode = -1;
    int housesIntact = 0, housesDamaged = 0, housesCollapsed = 0, blocks = 0;
    std::string note;
};

struct RouteOptions {
    bool rail = false;        // rete ferroviaria invece di quella stradale
    double mud = 0;           // indice di fango 0–1 (WeatherState::mud)
    bool night = false;
    char side = 0;            // 'U' o 'K': vieta i nodi oltre la linea e a meno di frontMargin da essa (0 = nessun divieto);
    double frontMargin = 1000;  // partenza e arrivo sono sempre ammessi
};

struct Route {
    bool ok = false;
    double length = 0;        // m
    double time = 0;          // s, con le velocità al momento del calcolo
    std::vector<int> nodes;   // dalla partenza all'arrivo
    std::vector<int> edges;   // edges[i] collega nodes[i] e nodes[i+1]
};

class Network {
public:
    // Carica nodi.csv, archi.csv, ponti.csv, localita.csv e fronte.csv dalla cartella. Falso se manca qualcosa.
    bool load(const std::string& dataDir);

    const std::vector<Node>& nodes() const { return nodes_; }
    const std::vector<Edge>& edges() const { return edges_; }
    const std::vector<Bridge>& bridges() const { return bridges_; }
    const std::vector<Place>& places() const { return places_; }
    const std::vector<std::pair<double, double>>& front() const { return front_; }
    int findPlace(const std::string& name) const;   // indice o −1
    int nearestNode(double x, double y, bool rail = false) const;

    // Distanza dalla linea di contatto (m) e lato: 'U' a est e a nord della linea, 'K' dall'altra parte.
    double frontDistance(double x, double y) const;
    char sideOf(double x, double y) const;
    // Distanza con segno: positiva dalla parte di "side".
    double signedFrontDistance(double x, double y, char side) const;

    // Fronte dinamico (W4): sostituisce la linea di contatto (almeno due punti, stesso verso di percorrenza dei dati).
    // Distanze, lati e divieti dei percorsi seguono subito la nuova linea. originalFront() resta quella dei dati.
    bool setFront(const std::vector<std::pair<double, double>>& line);
    const std::vector<std::pair<double, double>>& originalFront() const { return front0_; }

    void setBridgeState(int bridge, BridgeState s);
    // Velocità (m/s) su un arco con le condizioni date; 0 se il ponte è distrutto.
    double edgeSpeed(int edge, const RouteOptions& o) const;
    // Percorso più rapido fra due nodi (Dijkstra sul tempo).
    Route route(int from, int to, const RouteOptions& o = {}) const;
    // Punto a una certa distanza (m) lungo un percorso.
    void pointAlong(const Route& r, double distance, double& x, double& y) const;

    // Salvataggio: solo lo stato dei ponti (il resto viene dai dati).
    std::string serialize() const;
    bool deserialize(const std::string& text);

private:
    std::vector<Node> nodes_;
    std::vector<Edge> edges_;
    std::vector<Bridge> bridges_;
    std::vector<Place> places_;
    std::vector<std::pair<double, double>> front_, front0_;
    std::vector<std::vector<int>> adj_;   // per nodo: indici degli archi
};

}  // namespace mel::world
