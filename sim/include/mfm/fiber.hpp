// Fibra ottica (fase R5 del modello radio). La bobina è sul drone: la fibra si svolge e resta ferma dove si
// posa, sul terreno o sopra gli ostacoli. Fra il punto di posa e il drone pende un tratto sospeso
// (catenaria) che pesa sul drone, prende vento e può impigliarsi. La fibra si rompe per tensione, per
// fine bobina, per groviglio a svolgimento troppo rapido, impigliandosi, tagliata dalle eliche, schiacciata
// da un veicolo o tagliata dal nemico. Immune ai disturbi e senza emissioni, ma visibile: riflette il sole
// e porta alla stazione chi la segue.
#pragma once
#include <functional>
#include <optional>
#include <set>
#include "mfm/radio.hpp"

namespace mfm {

enum class FiberBreakCause { None, Tension, SpoolEnd, SpoolTangle, Snag, PropCut, Vehicle, Cut };
const char* fiberBreakCauseName(FiberBreakCause c);  // chiave per la dimensione "causa" delle statistiche

enum class SnagType { Tree, Hedge, Fence, Building };
struct SnagObstacle {
    Vec3 min, max;
    SnagType type = SnagType::Tree;
};

struct FiberSpec {
    std::string name;
    double lengthM = 10000;
    double linearMassKgM = 8e-5;    // fibra rivestita
    double diameterM = 0.25e-3;
    double coreMassKg = 0.25;       // rocchetto e supporto
    double breakTensionN = 12;      // carico di rottura con i difetti di una fibra posata in campo
    double payoutFrictionN = 0.12;  // tensione minima di svolgimento
    double payoutDragNs2m2 = 4e-4;  // tensione aggiuntiva ∝ velocità di svolgimento²
    double payoutInertiaKg = 0.02;  // tensione aggiuntiva ∝ accelerazione di svolgimento
    double maxPayoutSpeed = 45;     // m/s oltre cui le spire si aggrovigliano
    double stickSpacingM = 2000;    // distanza media fra punti in cui le spire aderiscono fra loro
    double stickMeanN = 2.0;        // picco medio di tensione su un punto di adesione a 20 m/s (∝ velocità²)
    double controlLatencyMs = 3, videoLatencyMs = 5;
    double crumbSpacingM = 2.0;     // passo dei punti di posa
    double snagMarginM = 1.5;       // distanza dagli ostacoli entro cui il tratto sospeso può impigliarsi
};

namespace fiber_presets {
FiberSpec lumafil10();
FiberSpec lumafil15();
FiberSpec lumafil20();
}  // namespace fiber_presets

struct FiberStatus {
    bool intact = true;
    FiberBreakCause cause = FiberBreakCause::None;
    double breakTime = -1;
    Vec3 breakPoint;
    double breakDistanceM = 0;      // fibra fra la stazione e la rottura (come la misura un riflettometro ottico)
    double paidOutM = 0, remainingM = 0, spoolMassKg = 0;
    double payoutSpeed = 0, payoutAccel = 0;
    double tensionN = 0, maxTensionN = 0;
    double suspendedLengthM = 0, touchdownDistanceM = 0;  // tratto sospeso e distanza orizzontale del punto di posa
    Vec3 forceOnDrone;                                     // N, mondo
    int snags = 0;                                         // ostacoli su cui il cavo si è appoggiato impigliandosi
};

class FiberLink {
public:
    FiberLink(const FiberSpec& s, const Vec3& stationPos, uint64_t seed = 2024);
    void setGround(std::function<double(double, double)> g) { ground_ = std::move(g); }
    void setObstacles(const std::vector<SnagObstacle>* obs) { obstacles_ = obs; }  // non posseduti
    // exitPos: punto d'uscita della fibra sul drone (mondo).
    void step(const Vec3& exitPos, const Vec3& droneVel, double dt, const Vec3& wind = {}, double rho = 1.225);
    const FiberStatus& status() const { return st_; }
    const FiberSpec& spec() const { return spec_; }

    ControlStatus control() const;
    VideoQuality video() const;

    // Eventi esterni: colpo o tagliatore vicino al cavo; veicolo che attraversa il cavo posato a terra.
    bool cutNear(const Vec3& p, double radius, FiberBreakCause cause = FiberBreakCause::Cut);
    bool vehicleCrossing(const Vec3& a, const Vec3& b, double breakProbability);

    const std::vector<Vec3>& laid() const { return laid_; }  // dalla stazione all'ultimo punto di posa
    Vec3 touchdown() const { return laid_.back(); }
    double laidLengthM() const { return laidLength_; }
    // Lunghezza di cavo (m, pesata) che riflette il sole verso l'osservatore entro maxRange.
    double glintMeters(const Vec3& sunDir, const Vec3& viewer, double maxRange = 2000) const;
    // Chi trova il cavo entro "radius" da p può seguirlo fino alla stazione.
    std::optional<Vec3> traceToStation(const Vec3& p, double radius) const;

private:
    FiberSpec spec_;
    Vec3 station_;
    std::function<double(double, double)> ground_ = [](double, double) { return 0.0; };
    const std::vector<SnagObstacle>* obstacles_ = nullptr;
    std::vector<Vec3> laid_, pending_;
    std::set<size_t> draped_;
    double laidLength_ = 0, time_ = 0, lastPaid_ = 0, lastSpeed_ = 0, nextStick_ = 0;
    bool started_ = false;
    std::optional<Vec3> drapeBreak_;  // rottura mentre il cavo scende su un ostacolo
    Rng rng_;
    FiberStatus st_;
    void breakFiber(FiberBreakCause c, const Vec3& where);
    void lay(const Vec3& p);
    double restHeight(double x, double y) const;  // terreno o sommità di un ostacolo
};

}  // namespace mfm
