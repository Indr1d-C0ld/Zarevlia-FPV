// Fronte dinamico (design/09 §1): la linea di contatto dei dati diventa una spezzata di punti di controllo, ciascuno
// con uno spostamento lungo la normale della linea originale (positivo = avanzata dell'Unione, verso Kestria). Ogni
// tratto fra due punti è un settore. La linea è congelata per natura: si muove solo se lo squilibrio fra le pressioni
// (indici astratti calcolati dalla regia) dura giorni e supera una soglia, e mai più di kMaxSpeed al giorno.
#pragma once
#include <string>
#include <utility>
#include <vector>
#include "mel/world/events.hpp"
#include "mel/world/network.hpp"

namespace mel::world {

#ifndef MEL_WORLD_COMMAND_CONTEXT
#define MEL_WORLD_COMMAND_CONTEXT
// Riempito dal mondo a ogni passo (fronte e regia non chiamano Calendar né Weather).
struct CommandContext {
    double time = 0;         // s del mondo, fine del passo
    double hour = 12;        // ora locale
    bool night = false;
    double mud = 0, snowDepthCm = 0;   // dal meteo
};
#endif

class Front {
public:
    static constexpr double kMaxShift = 4000;        // m: spostamento massimo di un punto (fascia del fronte)
    static constexpr double kMaxSpeed = 150;         // m al giorno
    static constexpr double kThreshold = 0.15;       // squilibrio filtrato sotto il quale la linea resta ferma
    static constexpr double kGain = 600;             // m al giorno per unità di squilibrio oltre la soglia
    static constexpr double kFilterTime = 2 * 86400.0;   // s: costante di tempo del filtro dello squilibrio
    static constexpr double kMaxBend = 1500;         // m: differenza massima di spostamento fra punti vicini
    static constexpr double kReportInterval = 86400; // s: al più un evento fronte.movimento per settore
    static constexpr double kReportMin = 10;         // m: spostamento minimo da segnalare

    explicit Front(Network& net);   // la rete non è const: Front chiama net.setFront()

    // Punti di controllo dalla linea dei dati (net.originalFront()), spostamenti a zero; rimette nella rete la linea
    // originale. Falso se la linea ha meno di due punti.
    bool init();

    int points() const { return static_cast<int>(pts_.size()); }
    int sectors() const { return static_cast<int>(secs_.size()); }   // tratti fra punti di controllo consecutivi

    // Per punto di controllo.
    double shift(int point) const { return pts_[point].shift; }           // m, positivo = avanzata dell'Unione
    double imbalance(int point) const { return pts_[point].filtered; }    // squilibrio filtrato, −1…1
    // Per settore.
    double midX(int s) const { return 0.5 * (line_[s].first + line_[s + 1].first); }
    double midY(int s) const { return 0.5 * (line_[s].second + line_[s + 1].second); }
    double length(int s) const;                                            // m, sulla linea corrente
    double displacement(int s) const { return 0.5 * (pts_[s].shift + pts_[s + 1].shift); }   // m, media dei due capi
    double pressureU(int s) const { return secs_[s].pU; }                  // dell'ultimo passo
    double pressureK(int s) const { return secs_[s].pK; }
    double trend(int s) const { return secs_[s].trend; }                   // m al giorno nell'ultimo passo, con segno
    double maxShift() const;                                               // massimo |spostamento| fra i punti
    const std::vector<std::pair<double, double>>& line() const { return line_; }   // la spezzata corrente
    char placeSide(int place) const { return placeSide_[place]; }          // lato corrente della località ('U' o 'K')

    // Avanza la linea di dt secondi con le pressioni correnti per settore (le calcola Factions). Fango, neve e notte
    // sono già nelle pressioni; qui si applicano solo soglia, limite di velocità, fascia e regolarizzazione.
    // Eventi: fronte.movimento (al più uno al giorno per settore) e fronte.localita (una località cambia lato).
    void step(const std::vector<double>& pressureU, const std::vector<double>& pressureK, double dt,
              const CommandContext& c, EventLog& log);

    int sectorAt(double x, double y) const;   // settore più vicino a un punto

    // Prova e strumenti: impone lo spostamento di un punto (limitato alla fascia) e riapplica la linea alla rete.
    void setShift(int point, double shift);

    // Salvataggio: righe di testo con campi separati da tabulazione. deserialize va chiamato dopo init (e dopo
    // Network::load); riapplica la linea alla rete. In caso di errore lo stato non cambia.
    std::string serialize() const;
    bool deserialize(const std::string& text);

private:
    struct Point {
        double x0 = 0, y0 = 0;   // posizione nella linea dei dati
        double nx = 0, ny = 0;   // normale unitaria verso Kestria
        double shift = 0;        // m
        double filtered = 0;     // squilibrio filtrato
    };
    struct Sector {
        double pU = 0, pK = 0, trend = 0;
        double reportTime = -1e18;   // ultimo evento fronte.movimento
        double reportShift = 0;      // spostamento del settore a quell'evento
    };
    void regularize();
    void apply();                    // ricalcola la spezzata e la passa alla rete
    void updatePlaces(double time, EventLog* log);

    Network& net_;
    std::vector<Point> pts_;
    std::vector<Sector> secs_;
    std::vector<std::pair<double, double>> line_;
    std::vector<char> placeSide_;
};

}  // namespace mel::world
