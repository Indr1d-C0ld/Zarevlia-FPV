// Modello radio (fase R1): antenne con diagramma, orientamento e polarizzazione; perdite di percorso
// (spazio libero, riflessione dal suolo, orizzonte radio); rumore e SINR; collegamento di comando con
// pacchetti, qualità e failsafe; qualità del video analogico e digitale.
// Fase R3: canali del salto di frequenza, doppia banda, interferenze dal mondo radio (ew.hpp), emissioni.
// Fase R4: catena con ripetitore (relay.hpp): comando e video in due tratte.
// Unità: dBm, dB, dBi, Hz, m. Mondo con z verso l'alto come il nucleo di volo.
#pragma once
#include <deque>
#include <functional>
#include <string>
#include <vector>
#include "mfm/sensors.hpp"

namespace mfm {

inline constexpr double kLightSpeed = 299792458.0;
inline double dbmToMw(double dbm) { return std::pow(10.0, dbm / 10.0); }
inline double mwToDbm(double mw) { return 10.0 * std::log10(std::max(mw, 1e-30)); }
double sumDbm(double a, double b);  // somma di potenze in dBm

// Banda di frequenze [lowHz, highHz].
struct Band {
    double lowHz = 0, highHz = 0;
    double width() const { return highHz - lowHz; }
    double center() const { return 0.5 * (lowHz + highHz); }
    static Band around(double centerHz, double widthHz) { return {centerHz - 0.5 * widthHz, centerHz + 0.5 * widthHz}; }
};
double bandOverlapHz(const Band& a, const Band& b);

// ---------------------------------------------------------------- Antenne
enum class AntennaType { Dipole, CircularOmni, Patch, Helix, Yagi };
enum class Polarization { Linear, RHCP, LHCP };

struct AntennaSpec {
    std::string name;
    AntennaType type = AntennaType::Dipole;
    double peakGainDbi = 2.15;
    double beamwidthDeg = 360;   // −3 dB (per le direttive)
    double frontToBackDb = 20;   // per le direttive
    Polarization polarization = Polarization::Linear;
};

// Guadagno (dBi) nella direzione data, espressa nel sistema dell'antenna (z = asse dell'elemento
// per le omnidirezionali, direzione di puntamento per le direttive).
double antennaGainDbi(const AntennaSpec& a, const Vec3& dirAntenna);

// Montaggio: orientamento rispetto al supporto (drone o stazione) e lato libero da ostacoli.
struct AntennaMount {
    AntennaSpec spec;
    Vec3 axis{0, 0, 1};          // asse/puntamento nel sistema del supporto
    Vec3 polarizationAxis{0, 0, 1};  // direzione del campo elettrico (antenne lineari)
    Vec3 clearSide{0, 0, 1};     // emisfero libero (l'altro è in ombra del telaio)
    double shadowLossDb = 0;     // perdita massima verso il lato in ombra
    double extraLossDb = 0;      // cavi, connettori, danni
};

struct LinkEnd {
    Vec3 position;            // m, mondo
    Quat orientation;         // supporto → mondo
    double heightAgl = 2.0;   // m sopra il suolo (per la riflessione)
    AntennaMount antenna;
};

// ---------------------------------------------------------------- Percorso
double freeSpaceLossDb(double distanceM, double freqHz);
// Perdita di percorso su suolo piatto: spazio libero fino al punto di rottura, poi modello a due raggi
// (40 dB/decade); oltre l'orizzonte radio (raggio terrestre equivalente 4/3) perdita aggiuntiva crescente.
double flatEarthPathLossDb(double distanceM, double freqHz, double h1, double h2);
double radioHorizonM(double h1, double h2);

struct LinkBudget {
    double receivedDbm = -200;
    double distanceM = 0, pathLossDb = 0;
    double txGainDbi = 0, rxGainDbi = 0, polarizationLossDb = 0, shadowLossDb = 0;
};

// extraPathLossDb: ostacoli, vegetazione, diffrazione (fase R2).
LinkBudget computeLink(const LinkEnd& tx, double txPowerDbm, const LinkEnd& rx, double freqHz, double extraPathLossDb = 0);

double polarizationLossDb(const LinkEnd& a, const LinkEnd& b);
double thermalNoiseDbm(double bandwidthHz, double noiseFigureDb);

// ---------------------------------------------------------------- Comando
struct PacketMode {
    double rateHz;
    double sensitivityDbm;
    double bandwidthHz;
};

struct ControlRadioSpec {
    std::string name;
    double freqHz = 868e6;
    double noiseFigureDb = 6;
    std::vector<PacketMode> modes;
    double failsafeTimeout = 0.25;  // s senza pacchetti validi → comando non valido
    double maxTxPowerDbm = 30;      // 1 W
    double hopSpanHz = 26e6;        // ampiezza della banda del salto di frequenza
    int channels = 40;              // canali del salto
};

// Canali del salto di frequenza, larghi quanto il modo di pacchetto in uso.
std::vector<Band> controlChannels(const ControlRadioSpec& s, double bandwidthHz);

struct ControlStatus {
    double rssiDbm = -200, snrDb = -99, lqPercent = 0, latencyMs = 0;
    double interferenceDbm = -200;  // media sui canali del salto
    bool jammed = false;            // interferenza oltre il rumore termico di 3 dB
    bool valid = false;
};

class ControlLink {
public:
    ControlLink(const ControlRadioSpec& s, size_t mode, uint64_t seed = 77) : spec_(s), mode_(mode), rng_(seed) {}
    void setMode(size_t m) { mode_ = std::min(m, spec_.modes.size() - 1); }
    const PacketMode& mode() const { return spec_.modes[mode_]; }
    double requiredSnrDb() const;  // dalla sensibilità del modo
    // Avanza di dt con la potenza ricevuta e le interferenze in banda. channelInterferenceDbm (facoltativo):
    // interferenza su ciascun canale del salto; ogni pacchetto cade su un canale pseudo-casuale.
    const ControlStatus& update(double receivedDbm, double interferenceDbm, double dt,
                                const std::vector<double>* channelInterferenceDbm = nullptr);
    const ControlStatus& status() const { return st_; }

private:
    ControlRadioSpec spec_;
    size_t mode_;
    Rng rng_;
    ControlStatus st_;
    double packetAcc_ = 0, sinceGood_ = 1e9;
    std::deque<bool> window_;
};

// Probabilità di ricevere un pacchetto in funzione del margine sul rapporto segnale/rumore richiesto.
double packetSuccessProbability(double snrDb, double requiredSnrDb);

// ---------------------------------------------------------------- Video
enum class VideoSystem { Analog, Digital, Fiber };

struct VideoRadioSpec {
    std::string name;
    VideoSystem system = VideoSystem::Analog;
    double freqHz = 5.8e9;
    double bandwidthHz = 20e6;
    double noiseFigureDb = 8;
    double latencyMs = 1;       // ritardo del collegamento (la telecamera aggiunge il suo)
    double cliffSnrDb = 8;      // digitale: soglia dell'effetto "scogliera"
};

struct VideoQuality {
    double snrDb = -99;
    double noise = 1;        // 0..1 rumore "a neve"
    double colorLoss = 1;    // 0..1
    double syncLoss = 1;     // 0..1 rollio/strappi del quadro (analogico)
    double blocking = 1;     // 0..1 blocchi e perdita di dettaglio (digitale)
    bool frozen = true;      // immagine ferma (digitale)
    bool lost = true;        // nessuna immagine utile
    double latencyMs = 0;
};

VideoQuality videoQuality(const VideoRadioSpec& v, double receivedDbm, double interferenceDbm);
VideoQuality videoQualityFromSnr(const VideoRadioSpec& v, double snrDb);

// ---------------------------------------------------------------- Preset (marchi di fantasia)
namespace radio_presets {
AntennaSpec arcspireD868();   // dipolo 868 MHz
AntennaSpec arcspireD24();    // dipolo 2,4 GHz
AntennaSpec arcspireC58R();   // circolare omnidirezionale destra 5,8 GHz
AntennaSpec arcspireP58R();   // pannello 5,8 GHz destra
AntennaSpec arcspireH58R();   // elica 5,8 GHz destra
AntennaSpec arcspireY868();   // Yagi 868 MHz
ControlRadioSpec ondalinkLR();
ControlRadioSpec ondalink2G4();
// Ondalink Dual: le due bande insieme (RadioSystem::setSecondaryControl), vale la migliore.
ControlRadioSpec ondalinkDualLow();
ControlRadioSpec ondalinkDualHigh();
VideoRadioSpec ondalinkA58();  // analogico
VideoRadioSpec ondalinkD58();  // digitale
}  // namespace radio_presets

// ---------------------------------------------------------------- Sistema drone–stazione
// Perdita di percorso complessiva (dB) fra due punti del mondo a una frequenza: la fornisce il mondo di gioco
// (in Unreal con tracciamenti di raggi; nei test con il mondo sintetico). Se assente si usa il suolo piatto.
using PathLossProvider = std::function<double(const Vec3& from, const Vec3& to, double freqHz)>;

// Emissioni radio, per le interferenze, l'analizzatore di spettro e la goniometria.
enum class Side { Union, Kestria, Neutral };
enum class EmitterKind { ControlLink, Telemetry, Video, Jammer, Spoofer, Other };

struct Emission {
    std::string name;
    EmitterKind kind = EmitterKind::Other;
    Side side = Side::Neutral;
    Band band;
    double powerDbm = 0;   // potenza media all'antenna, distribuita uniformemente nella banda
    Vec3 position;
    Quat orientation;
    double heightAgl = 2;
    AntennaMount antenna;
};

class RadioEnvironment;  // ew.hpp
struct Relay;            // relay.hpp

struct GroundStation {
    Vec3 position;               // mondo (antenne)
    double heightAgl = 2.0;
    double yawRad = 0;           // direzione in cui sono puntate le antenne direttive
    double pitchRad = 0;
    AntennaMount controlTx;      // antenna del trasmettitore di comando
    double controlTxPowerDbm = 20;   // 100 mW
    std::vector<AntennaMount> videoRx;  // ricevitori video in diversità
};

struct DroneRadio {
    AntennaMount controlRx;      // sistema del corpo del drone
    AntennaMount vtx;
    double vtxPowerDbm = 27.8;   // 600 mW
    double telemetryPowerDbm = 20;   // ritorno di telemetria sul canale di comando
    double telemetryRatio = 0.125;   // frazione dei pacchetti trasmessi dal drone
    Vec3 controlRxPosition{-0.08, 0, 0.03}, vtxPosition{-0.11, 0, 0.08};
};

struct RadioStatus {
    ControlStatus control;                    // combinato (Dual: vale la banda migliore; ripetitore: catena)
    std::vector<ControlStatus> controlLinks;  // per banda, oppure per tratta con il ripetitore
    std::vector<VideoQuality> videoHops;      // con il ripetitore: drone → ripetitore, ripetitore → stazione
    bool viaRelay = false;
    std::string relay;
    VideoQuality video;
    LinkBudget controlBudget, videoBudget;
    double videoInterferenceDbm = -200;
    double distanceM = 0;
};

class RadioSystem {
public:
    RadioSystem(const GroundStation& gs, const DroneRadio& dr, const ControlRadioSpec& cs, size_t controlMode,
                const VideoRadioSpec& vs);
    GroundStation& station() { return gs_; }
    DroneRadio& drone() { return dr_; }
    ControlLink& control() { return ctl_; }
    void setPathLossProvider(PathLossProvider p) { provider_ = std::move(p); }
    // Mondo radio con disturbatori e rumore (deve sopravvivere al sistema); nullptr = nessuno.
    void setEnvironment(const RadioEnvironment* env) { env_ = env; }
    // Seconda banda di comando (Ondalink Dual): trasmettitore e antenne proprie.
    void setSecondaryControl(const ControlRadioSpec& spec, size_t mode, const AntennaMount& stationTx, double txPowerDbm,
                             const AntennaMount& droneRx);
    // Ripetitore (non posseduto; nullptr = collegamento diretto). Il drone è associato al ripetitore: se questo
    // cade o si scarica, cade la catena. Con il ripetitore la seconda banda (Dual) non si usa.
    void setRelay(Relay* r);
    // Emissioni correnti della stazione e del drone (per il nemico e per l'analizzatore).
    std::vector<Emission> emissions(const Vec3& dronePos, const Quat& droneAtt, double droneHeightAgl) const;
    // droneRxExtraLossDb / vtxExtraLossDb: antenne danneggiate; vtxPowerFactor: riduzione termica del VTX.
    const RadioStatus& step(const Vec3& dronePos, const Quat& droneAtt, double droneHeightAgl, double dt,
                            double droneRxExtraLossDb = 0, double vtxExtraLossDb = 0, double vtxPowerFactor = 1,
                            double extraPathLossDb = 0, double controlInterferenceDbm = -200, double videoInterferenceDbm = -200);
    const RadioStatus& status() const { return st_; }

private:
    GroundStation gs_;
    DroneRadio dr_;
    ControlRadioSpec cspec_;
    VideoRadioSpec vspec_;
    ControlLink ctl_;
    RadioStatus st_;
    PathLossProvider provider_;
    const RadioEnvironment* env_ = nullptr;
    struct Secondary {
        ControlRadioSpec spec;
        ControlLink link;
        AntennaMount stationTx, droneRx;
        double txPowerDbm;
    };
    std::vector<Secondary> second_;  // 0 o 1 elementi
    Relay* relay_ = nullptr;
    std::vector<ControlLink> relayLink_;  // seconda tratta del comando (0 o 1 elementi)
    double vtxPowerNowDbm_ = 27.8;
    double providerExtra(const Vec3& a, double ha, const Vec3& b, double hb, double f) const;
    ControlStatus hopControl(const ControlRadioSpec& spec, ControlLink& link, const LinkEnd& tx, double txDbm, const LinkEnd& rx, double dt,
                             double extraPath, double interf, LinkBudget* budget);
    // Miglior ricevitore video della stazione (rapporto segnale/(rumore+disturbo)) per un trasmettitore dato.
    double stationVideo(const VideoRadioSpec& v, const LinkEnd& tx, double txDbm, double extraPath, double interf, LinkBudget* budget,
                        double* interfOut) const;
    void stepRelay(const Vec3& pos, const Quat& att, double hAgl, double dt, double rxLoss, double vtxLoss, double extraPath,
                   double ctlInterf, double vidInterf);
    ControlStatus stepControl(const ControlRadioSpec& spec, ControlLink& link, const AntennaMount& stationTx, double txDbm,
                              const AntennaMount& droneRx, const Vec3& pos, const Quat& att, double hAgl, double dt,
                              double rxLoss, double extraPath, double interf, LinkBudget* budget);
};

GroundStation defaultGroundStation(const Vec3& position);  // Yagi 868 + pannello e circolare a 5,8 GHz
DroneRadio defaultDroneRadio();                            // dipolo 868 + circolare 5,8 GHz

}  // namespace mfm
