// Modelli dati della stazione di terra Orvel GCS (fase H2 dell'HUD): mappa di copertura prevista, goniometria con
// incrocio dei rilevamenti, stima del rischio di localizzazione dalle proprie emissioni, età dei dati della
// telemetria, traccia del drone e punto probabile di rottura della fibra. Usa i modelli radio del simulatore;
// nessuna dipendenza da Unreal. La GCS sa solo ciò che sa la stazione: nessun dato "vero" del nemico.
#pragma once
#include <functional>
#include <optional>
#include <vector>
#include "mfm/ew.hpp"
#include "mfm/radio.hpp"

namespace mel::gcs {

using mfm::Vec3;

// ---------------------------------------------------------------- Copertura prevista
enum class CoverageState : uint8_t { Good, VideoDegraded, VideoLost, ControlLost };

struct CoverageRequest {
    mfm::GroundStation station;
    mfm::DroneRadio drone;
    mfm::ControlRadioSpec control;
    size_t controlMode = 2;
    mfm::VideoRadioSpec video;
    double altitudeAgl = 50;                          // quota del drone sopra il terreno
    double minX = -2000, maxX = 2000, minY = -2000, maxY = 2000, cellM = 50;
    std::function<double(double, double)> ground;    // quota del terreno (vuoto = piano)
    mfm::PathLossProvider pathLoss;                  // profilo del terreno (vuoto = suolo piatto)
    double controlMarginDb = 6;                      // margine minimo per considerare buono il comando
};

struct CoverageCell {
    double controlMarginDb = 0, videoSnrDb = 0;
    CoverageState state = CoverageState::Good;
};

struct CoverageMap {
    int nx = 0, ny = 0;
    double x0 = 0, y0 = 0, cell = 0;
    std::vector<CoverageCell> cells;
    const CoverageCell& at(int i, int j) const { return cells[static_cast<size_t>(j * nx + i)]; }
    const CoverageCell& atPos(double x, double y) const;
    double fraction(CoverageState s) const;
};

CoverageMap computeCoverage(const CoverageRequest& r);

// ---------------------------------------------------------------- Goniometria
struct Bearing {
    Vec3 from;
    double azimuthRad = 0;  // nel piano: 0 = +x (est), π/2 = +y (nord)
    double sigmaRad = 0.05;
    double time = 0;
};

struct Fix {
    bool valid = false;
    Vec3 position;
    double semiMajorM = 0, semiMinorM = 0, orientationRad = 0;  // ellisse a 1 sigma
    int used = 0;
    double info[3] = {0, 0, 0};  // matrice d'informazione (xx, xy, yy), inversa della covarianza
};

// Incrocio ai minimi quadrati pesati; scarta i rilevamenti che puntano dalla parte opposta.
Fix triangulate(const std::vector<Bearing>& b);
double mahalanobis(const Fix& f, const Vec3& p);  // distanza normalizzata dall'ellisse

// Misura di direzione con l'antenna direttiva dell'analizzatore: scansione e errore che cresce con il rumore.
std::optional<Bearing> measureBearing(const mfm::RadioEnvironment& env, const mfm::AnalyzerSpec& directional, const Vec3& pos,
                                      double heightAgl, const mfm::Band& band, mfm::Rng& rng, double time = 0,
                                      const std::vector<mfm::Emission>& extra = {});

// ---------------------------------------------------------------- Rischio di localizzazione
// La stazione non conosce i goniometri nemici: ne ipotizza due di riferimento davanti a sé (nella direzione in cui
// punta le antenne) e calcola quanto velocemente la localizzerebbero con le emissioni che sta facendo.
struct RiskAssumptions {
    double distanceM = 6000;
    double spreadDeg = 25;         // i due goniometri ipotetici a ±spread dalla direzione delle antenne
    double sensitivityDbm = -105;
    double locateErrorM = 75;
};

struct RiskStatus {
    double timeOnPositionS = 0, emittedJ = 0;
    double estimatedErrorM = 1e9;
    double timeToLocateS = 1e9;    // stima al ritmo attuale; 1e9 = mai
    bool heard = false;
};

class RiskEstimator {
public:
    explicit RiskEstimator(RiskAssumptions a = {}) : a_(a) {}
    // ours: emissioni attuali; si usano quelle che partono dalla stazione (entro 20 m da stationPos).
    const RiskStatus& step(const Vec3& stationPos, double stationYawRad, const std::vector<mfm::Emission>& ours, double dt);
    const RiskStatus& status() const { return st_; }

private:
    RiskAssumptions a_;
    RiskStatus st_;
    mfm::RadioEnvironment env_;
    Vec3 anchor_;
    bool anchored_ = false;
    double yaw_ = 0, lastErr_ = 1e9;
};

// ---------------------------------------------------------------- Telemetria
// Ritorno di telemetria: arriva con una parte dei pacchetti di comando e solo se il collegamento li fa passare.
class TelemetryChannel {
public:
    explicit TelemetryChannel(uint64_t seed = 11) : rng_(seed) {}
    // Restituisce vero se in questo passo è arrivato un aggiornamento.
    bool step(double dt, double packetRateHz, double lqPercent, double telemetryRatio = 0.125);
    double ageS() const { return age_; }
    double updatesPerSecond() const { return rate_; }

private:
    mfm::Rng rng_;
    double age_ = 1e9, acc_ = 0, rate_ = 0;
};

// Traccia del drone come la vede la GCS (posizioni ricevute in telemetria) e punto probabile di rottura della fibra.
class Track {
public:
    void add(const Vec3& p, double time);  // un punto ogni ≥ 5 m
    const std::vector<Vec3>& points() const { return pts_; }
    double length() const { return len_; }
    // Punto della traccia a una certa lunghezza dall'inizio (per la fibra: i metri srotolati al momento della rottura).
    Vec3 pointAt(double arcLengthM) const;

private:
    std::vector<Vec3> pts_;
    double len_ = 0;
};

std::string ageText(double ageS, bool english = false);  // "adesso", "12 s fa", "3 min fa"

}  // namespace mel::gcs
