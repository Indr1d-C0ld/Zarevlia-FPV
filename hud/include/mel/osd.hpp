// Nucleo dell'OSD del visore (fase H1 dell'HUD): catalogo di elementi, avvisi e disposizioni; impaginazione su
// griglia di caratteri analogica (30×16) o HD (53×20) con il font Melchior; avvisi per priorità con lampeggio e
// tenuta; dati congelati quando il video digitale cala; riepilogo dopo il disarmo. Indipendente da Unreal:
// il gioco disegna la griglia con il proprio font (analogico: prima degli effetti di degrado del video).
#pragma once
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <string>
#include <vector>

namespace mel::osd {

// Glifi speciali del font (oltre ai caratteri ASCII 0x20–0x7E).
enum class Glyph : uint16_t {
    First = 0x100,
    Batt = First, Volt, Amp, Mah, Watt, MahKm, Celsius, Clock, FlyTime, Thr, Alt, Vario, Kmh, Ms, M, Km, Deg, Heading,
    Sat, Rssi, Dbm, Lq, Pct, Snr, Db, Vtx, Mw, Fiber, Motor, Home,
    Arrow0,  // 16 direzioni, in senso orario a partire da "avanti"
    Ah0 = Arrow0 + 16,  // linea dell'orizzonte a 9 altezze nella cella (0 = in alto)
    AhCenter = Ah0 + 9, Sidebar0, Sidebar1, Sidebar2, CrossL, CrossC, CrossR, CamTilt,
    Bar0,  // barra: 0..4 quarti pieni
    HeadingTick = Bar0 + 5, HeadingMajor, HeadingN, HeadingE, HeadingS, HeadingW,
    Last
};
uint16_t glyphByName(const std::string& name);  // "" = nessuno; 0 = sconosciuto
const char* glyphName(uint16_t g);

enum class ElementType { Number, Time, Text, HomeArrow, Compass, Bar, Horizon, Sidebars, Crosshair, CamTilt, Warnings };

struct ElementDef {
    std::string id, group, source, nameIt, nameEn;
    ElementType type = ElementType::Number;
    int digits = 0, decimals = 0, width = 0;
    bool sign = false;
    uint16_t prefix = 0, suffix = 0;
    int cells() const;  // larghezza in caratteri
    bool centered() const;
};

struct Term { std::string field; int op = 0; double value = 0; std::string ref; };  // op: 0 ==, 1 !=, 2 >=, 3 <=, 4 >, 5 <
struct Expr { std::vector<std::vector<Term>> anyOf; };  // OR di AND

struct WarningDef {
    std::string id, textIt, textEn;
    int priority = 0;
    Expr condition;
    bool blink = true, fixed = false;
    double holdS = 0;
};

struct Placement { int element = -1, x = 0, y = 0, xHd = 0, yHd = 0; };

struct OsdCatalog {
    std::vector<ElementDef> elements;
    std::vector<WarningDef> warnings;  // ordinati per priorità
    std::map<std::string, std::vector<Placement>> presets;
    std::vector<std::string> errors;
    static OsdCatalog load(const std::string& dir);
    int element(const std::string& id) const;
};

bool parseExpr(const std::string& text, Expr& out, std::string& err);

// Dati di un istante: valori numerici (NaN = non disponibile) e testi.
struct OsdData {
    std::map<std::string, double> num;
    std::map<std::string, std::string> text;
    double get(const std::string& k) const {
        const auto it = num.find(k);
        return it == num.end() ? std::numeric_limits<double>::quiet_NaN() : it->second;
    }
};

enum class VideoKind { Analog, Digital, Fiber };

struct OsdSettings {
    VideoKind video = VideoKind::Analog;
    std::string preset = "Essenziale";
    bool english = false;
    double refreshHzAnalog = 12, refreshHzDigital = 20;
    double blinkHz = 2;
    double horizonDegPerRow = 5;    // scala verticale dell'orizzonte
    double charAspect = 12.0 / 18.0;  // larghezza/altezza della cella
    double statsShowS = 10;         // durata del riepilogo dopo il disarmo
    // Soglie (diventano campi dei dati per le condizioni degli avvisi).
    double vCritical = 3.0, vReserve = 3.3;  // V per cella (Li-ion)
    double motorTempMax = 100;
    double vibrationThreshold = 9;  // indice di vibrazione normalizzato sui giri (eliche sane ~4–5, elica sbilanciata ~14)
    double gpsInconsistentM = 25;
};

struct Grid {
    int cols = 0, rows = 0;
    std::vector<uint16_t> cells;  // 0x20 = vuoto
    uint16_t at(int x, int y) const { return cells[static_cast<size_t>(y * cols + x)]; }
    void put(int x, int y, uint16_t g);
    void text(int x, int y, const std::string& s);
    std::string row(int y) const;  // ASCII; i glifi speciali come '~' (per test e registri)
    std::string dump() const;
};

struct FlightSummary {
    double flightTimeS = 0, distanceM = 0, maxSpeedKmh = 0, maxAltM = 0, maxRangeM = 0;
    double minCellV = std::numeric_limits<double>::quiet_NaN(), mah = 0, efficiency = 0, minLq = 100, jammedS = 0, fiberM = 0;
};

class OsdRenderer {
public:
    OsdRenderer(const OsdCatalog& c, OsdSettings s);
    OsdSettings& settings() { return s_; }
    // t: tempo (s). videoOk: per il digitale e la fibra, il segnale che porta l'OSD agli occhiali è presente.
    const Grid& update(const OsdData& d, double t, bool videoOk = true);
    const Grid& grid() const { return grid_; }
    std::vector<std::string> activeWarnings() const;  // ordinati per priorità (id)
    bool showingSummary() const { return summaryUntil_ > lastT_; }
    const FlightSummary& summary() const { return sum_; }

private:
    const OsdCatalog& cat_;
    OsdSettings s_;
    Grid grid_;
    OsdData last_;
    double lastRender_ = -1e9, lastT_ = 0, lastVideoOk_ = 0, summaryUntil_ = -1;
    bool armed_ = false, haveData_ = false;
    std::vector<double> lastTrue_;  // per avviso: ultimo istante in cui la condizione era vera
    FlightSummary sum_;
    void render(const OsdData& d, double t, bool stale, bool lost);
    void drawElement(const ElementDef& e, int x, int y, const OsdData& d, bool stale);
    void drawSummary();
    void track(const OsdData& d, double dt);
    bool holds(const Expr& e, const OsdData& d) const;
};

// Coordinate nel reticolo di fantasia ZRV: quadrati di 10 km con due cifre, metri a quattro cifre al loro interno.
std::string zrvCoordinate(double x, double y);

}  // namespace mel::osd
