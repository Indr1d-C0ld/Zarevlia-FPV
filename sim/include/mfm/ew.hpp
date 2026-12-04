// Guerra elettronica (fase R3 del modello radio): mondo radio con disturbatori (continui, a spot, a scansione,
// reattivi; ciclo di lavoro e autonomia), rumore delle linee elettriche, altri emettitori; disturbo e
// falsificazione del GPS verso il modello dei sensori; analizzatore di spettro e goniometria; rilevamento e
// localizzazione delle nostre emissioni da parte del nemico. Intensità regolata dal livello di difficoltà.
// Tutti i sistemi hanno nomi di fantasia.
#pragma once
#include <map>
#include <optional>
#include "mfm/radio.hpp"

namespace mfm {

inline constexpr double kGpsL1Hz = 1575.42e6;
inline constexpr double kGpsSignalDbm = -128.5;   // segnale civile nominale al suolo
inline constexpr double kGpsBandwidthHz = 2.046e6;

// ---------------------------------------------------------------- Disturbatori
enum class JammerMode { Barrage, Spot, Sweep, Reactive };

struct JammerBand {
    Band band;
    double powerDbm = 40;  // potenza in uscita su questa banda
};

struct JammerSpec {
    std::string name;
    Side side = Side::Kestria;
    std::vector<JammerBand> bands;
    AntennaMount antenna;           // nel sistema del disturbatore (x = direzione di puntamento)
    JammerMode mode = JammerMode::Barrage;
    double windowHz = 20e6;         // Spot e Sweep: larghezza della finestra istantanea
    double sweepPeriodS = 0.25;     // Sweep: tempo per percorrere ciascuna banda
    double dutyCycle = 1.0;         // frazione di tempo in trasmissione
    double dutyPeriodS = 1.0;
    double reactThresholdDbm = -80; // Reactive: soglia di rilevamento delle emissioni in banda
    double reactDelayS = 0.3;       // tempo di reazione
    double reactHoldS = 5.0;        // trasmissione dopo l'ultimo rilevamento
    double powerDrawW = 150;
    double autonomyS = 4 * 3600.0;  // in trasmissione
};

struct Jammer {
    JammerSpec spec;
    Vec3 position;
    double heightAgl = 1.5;
    double yawRad = 0, pitchRad = 0;
    bool enabled = true;
    std::vector<double> spotCentersHz;  // Spot: frequenza per banda (vuoto = centro della banda)
    // Stato
    double clock = 0, onTime = 0, detectedFor = 0, holdLeft = 0;
    bool transmitting = false, batteryEmpty = false;
};

// Linea elettrica: rumore a larga banda che cala con la frequenza e con la distanza (sorgente lineare).
struct NoiseLine {
    Vec3 a, b;
    double psdAt1mDbmHz = -125;   // densità a 1 m alla frequenza di riferimento
    double refFreqHz = 100e6;
    double slopeDbPerDecade = -20;
};

struct GnssSpoofer {
    std::string name;
    Side side = Side::Kestria;
    Vec3 position;
    double heightAgl = 2;
    double powerDbm = 0;
    Vec3 offset;                  // m, scostamento imposto alla posizione
    AntennaMount antenna;
    bool enabled = true;
};

// Goniometro nemico (o nostro): ascolta una banda e stima la direzione delle emissioni.
struct DfSensor {
    std::string name;
    Side side = Side::Kestria;
    Vec3 position;
    double heightAgl = 6;
    Band band;
    double sensitivityDbm = -105;
    double bearingSigmaDeg = 5;   // errore di una singola misura appena sopra soglia
    AntennaMount antenna;
};

// Traccia di una nostra emissione presso il nemico.
struct EmitterTrack {
    bool heard = false;            // udita nell'ultimo passo
    double heardTimeS = 0, firstHeardS = -1;
    std::map<std::string, double> information;  // per goniometro: misure accumulate pesate per il rapporto segnale/soglia
    double errorM = 1e9;           // errore di localizzazione stimato
    bool located = false;          // abbastanza precisa per un tiro d'artiglieria
    double locatedAtS = -1;
    Vec3 anchor;                   // posizione su cui si accumulano le misure (un emettitore che si sposta riparte da zero)
    bool anchored = false;
};

struct EwDifficulty {
    std::string name = "Realistico";
    double jammerPowerOffsetDb = 0;      // negativo = disturbatori più deboli
    double dfSensitivityOffsetDb = 0;    // positivo = goniometri meno sensibili
    double dfInformationScale = 1;       // velocità con cui il nemico ci localizza
    double reactDelayScale = 1;          // disturbatori reattivi più lenti
    double locateErrorM = 75;            // errore sotto cui la stazione è considerata individuata
};

struct GnssEw {
    double jammingDbm = -200;   // potenza di disturbo in banda all'antenna GPS
    double jsDb = -99;          // rapporto disturbo/segnale
    double jamming = 0;         // per SensorEnvironment: 0 nessuno, 1 aggancio perso, oltre = coperto
    bool spoofing = false;
    Vec3 spoofOffset;
    std::string spoofer;
    void applyTo(SensorEnvironment& e) const;
};

AntennaMount gpsPatchAntenna();  // antenna a pannello rivolta verso l'alto (sistema del drone)

// ---------------------------------------------------------------- Mondo radio
class RadioEnvironment {
public:
    std::vector<Jammer> jammers;
    std::vector<NoiseLine> noiseLines;
    std::vector<GnssSpoofer> spoofers;
    std::vector<Emission> emitters;  // altri emettitori continui (radio nemiche, alleati sullo stesso canale)
    std::vector<DfSensor> dfSensors;
    EwDifficulty difficulty;

    void setPathLossProvider(PathLossProvider p) { provider_ = std::move(p); }
    // Avanza scansioni, cicli di lavoro, reazioni, autonomie e la localizzazione delle emissioni "ours".
    void step(double dt, const std::vector<Emission>& ours);
    double time() const { return time_; }

    std::vector<Emission> activeEmissions() const;  // disturbatori che trasmettono ora + altri emettitori
    // Potenza ricevuta (dBm) di un'emissione, su tutta la sua banda, da un ricevitore.
    double receivedDbm(const Emission& e, const LinkEnd& rx) const;
    // Interferenza in un canale (emissioni attive e linee elettriche).
    double interferenceDbm(const LinkEnd& rx, const Band& channel) const;
    std::vector<double> channelInterferenceDbm(const LinkEnd& rx, const std::vector<Band>& channels) const;
    double noisePsdDbmHz(const Vec3& at, double freqHz) const;  // linee elettriche
    GnssEw gnssAt(const Vec3& pos, const Quat& att, double heightAgl) const;

    const EmitterTrack* track(const std::string& emission) const;
    void forgetTrack(const std::string& emission);  // per esempio dopo aver spostato la stazione

private:
    PathLossProvider provider_;
    double time_ = 0;
    std::map<std::string, EmitterTrack> tracks_;
    void jammerEmissions(const Jammer& j, std::vector<Emission>& out) const;
    void updateTrack(const Emission& e, double dt);
};

// ---------------------------------------------------------------- Analizzatore di spettro e goniometria
struct AnalyzerSpec {
    std::string name;
    Band span;
    double rbwHz = 1e6;
    double noiseFigureDb = 8;
    AntennaMount antenna;
};

struct SpectrumTrace {
    Band span;
    double binHz = 1e6;
    std::vector<double> binDbm;
    double floorDbm = -120;
    double freqOf(size_t i) const { return span.lowHz + (static_cast<double>(i) + 0.5) * binHz; }
};

struct SpectrumPeak {
    double centerHz = 0, widthHz = 0, peakDbm = -200;
};

// Spettro visto da un'antenna (in aggiunta alle emissioni del mondo, "extra", per esempio le nostre).
SpectrumTrace sweepSpectrum(const RadioEnvironment& env, const AnalyzerSpec& a, const Vec3& position, const Quat& orientation,
                            double heightAgl, const std::vector<Emission>& extra = {});
std::vector<SpectrumPeak> findPeaks(const SpectrumTrace& t, double aboveFloorDb = 10);

struct BearingScan {
    double bestAzimuthRad = 0, bestDbm = -200;
    std::vector<double> powerDbm;  // per passo d'azimut
};
// Ruota un'antenna direttiva sull'orizzonte e misura la potenza in banda.
BearingScan scanBearing(const RadioEnvironment& env, const AnalyzerSpec& directional, const Vec3& position, double heightAgl,
                        const Band& band, double stepDeg = 2, const std::vector<Emission>& extra = {});
// Incrocio di due rilevamenti (azimut nel piano, x = 0 rad, verso y = +90°).
std::optional<Vec3> intersectBearings(const Vec3& p1, double az1, const Vec3& p2, double az2);

// ---------------------------------------------------------------- Catalogo (nomi di fantasia)
namespace ew_presets {
EwDifficulty recluta();
EwDifficulty veterano();
EwDifficulty realistico();
// Unione
JammerSpec sordakP();   // portatile direzionale
JammerSpec skell();     // fucile anti-drone
JammerSpec sordakD();   // a cupola, per trincee e mezzi
JammerSpec sordakV();   // veicolare
JammerSpec sordakG();   // disturbatore GPS di zona
// Kestria
JammerSpec vesskT();    // disturbatore di trincea FDK, continuo
JammerSpec dravoR();    // reattivo, squadre Ashmere
JammerSpec ostrelS();   // a scansione, FDK
GnssSpoofer lunevG(const Vec3& position, const Vec3& offset);  // falsificatore GPS
DfSensor pelkDF(const std::string& name, const Vec3& position);  // goniometro
AnalyzerSpec orvelOmni();         // analizzatore della stazione, antenna omnidirezionale
AnalyzerSpec orvelDirectional();  // con antenna direttiva per la goniometria
}  // namespace ew_presets

}  // namespace mfm
