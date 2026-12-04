// Audio di Zarevlia FPV: sintesi in tempo reale, senza campioni registrati. I motori suonano dai giri veri dei quattro
// rotori (frequenza di passaggio delle pale e armoniche), il resto è rumore filtrato e toni. Nucleo indipendente dal
// motore di gioco: lo stato arriva dal simulatore, l'uscita è un buffer mono in virgola mobile.
#pragma once
#include <array>
#include <cstdint>
#include <vector>

namespace mel::audio {

constexpr int kRotors = 4;

// Stato continuo, aggiornato a ogni fotogramma del gioco.
struct State {
    std::array<float, kRotors> rpm{};        // giri al minuto di ogni rotore
    std::array<float, kRotors> imbalance{};  // 0 = elica nuova, 1 = molto rovinata (vibrazione alla frequenza dell'albero)
    std::array<bool, kRotors> strike{};      // l'elica sta toccando qualcosa
    int blades = 3;
    float airspeed = 0;      // m/s, velocità rispetto all'aria
    float foliage = 0;       // 0..1, dentro una chioma (fruscio)
    float droneGain = 1;     // 0..1, quanto si sente il drone (1 = a bordo; cala con la distanza nell'ascolto realistico)
    float videoHiss = 0;     // 0..1, fruscio del video analogico negli occhiali
    float motherRpm = 0;     // giri dell'elica del drone madre (0 = assente)
    float motherGain = 0;    // 0..1, quanto si sente il drone madre
    float fire = 0;          // 0..1, incendio vicino: rombo sordo e crepitio
    float engines = 0;       // 0..1, motori diesel dei mezzi a terra vicini (0 = nessuno si sente)
    float engineRpm = 0;     // giri del motore più vicino (minimo attorno a 750, in marcia 1200–1900)
    float master = 1;        // volume generale
    // Volumi per gruppo (0..1,5), prima del limitatore: drone (motori, eliche, cicalino), ambiente (vento, chiome,
    // drone madre, mezzi a terra, incendi, fruscio del video), scoppi e crolli, avvisi (toni di armamento, compiti, allarmi).
    float droneVolume = 1, ambientVolume = 1, blastVolume = 1, cueVolume = 1;
};

// Scoppi lontani dall'ascoltatore: arrivano con il ritardo del suono (343 m/s), più deboli e più sordi con la distanza.
enum class Blast : std::uint8_t {
    Explosion,   // scoppio secco: schiocco, corpo, colpo grave, coda, eco
    FuelFire,    // vampata di un serbatoio: soffio grave, senza schiocco
    Collapse,    // crollo: rombo lungo e detriti che cadono
};

// Suoni a evento.
enum class Cue : std::uint8_t {
    PowerOn,      // accensione: i toni di avvio dei regolatori
    Arm,          // armamento
    Disarm,       // disarmo
    ModeChange,   // cambio di modalità di volo
    Failsafe,     // collegamento perso
    LinkBack,     // collegamento tornato
    LowBattery,   // batteria bassa
    VideoLost,    // nessun segnale video
    TaskOffered,  // compito offerto
    TaskDone,     // compito concluso
    Loss,         // perdita del reparto
    Release,      // rilascio dal vano del drone madre
    Impact,       // urto (il guadagno segue la violenza)
    Crash,        // schianto
    Beeper,       // cicalino di ricerca
};

class Synth {
public:
    explicit Synth(double sampleRate = 48000.0);
    void setState(const State& s) { target_ = s; }
    void trigger(Cue c, float gain = 1.f);
    // Scoppio di grandezza size (1 = il carico leggero) a distanceM metri dall'ascoltatore.
    void blast(Blast kind, float size, double distanceM);
    int activeBlasts() const;
    // Scrive frames campioni mono in out, fra −1 e 1.
    void render(float* out, int frames);
    double sampleRate() const { return sr_; }
    int activeVoices() const;

private:
    struct Note { float freq, dur, amp; };       // freq 0 = pausa; freq < 0 = rumore con taglio a −freq Hz
    struct Voice {
        std::vector<Note> notes;
        size_t index = 0;
        double t = 0, phase = 0;
        float gain = 1, lp = 0, decay = 0;       // decay > 0: inviluppo esponenziale (colpi), altrimenti toni squadrati
        bool active = false;
    };
    double sr_;
    State target_, cur_;
    std::array<double, kRotors> phase_{};
    std::array<float, kRotors> rpmSm_{};
    double motherPhase_ = 0;
    float windLp_ = 0, windLp2_ = 0, propLp_ = 0, propHp_ = 0, leafLp_ = 0, motherLp_ = 0, hissHp_ = 0;
    float airSm_ = 0, droneSm_ = 1, hissSm_ = 0, motherSm_ = 0, motherRpmSm_ = 0, leafSm_ = 0, masterSm_ = 1;
    std::uint32_t rng_ = 0x2545F491u;
    std::array<Voice, 8> voices_;
    struct BlastVoice {
        Blast kind = Blast::Explosion;
        bool active = false, echo = false;
        double t = 0;              // s dall'arrivo del suono (negativo: non ancora arrivato)
        float gain = 0, cutoff = 1; // guadagno e coefficiente del passa-basso della distanza
        float lpBody = 0, lpTail = 0, lpDist = 0, lpDist2 = 0, hp = 0, click = 0;
        double phase = 0;
    };
    std::array<BlastVoice, 10> blasts_;
    float engineSm_ = 0, engineRpmSm_ = 900, engineLp_ = 0, engineLp2_ = 0;
    double enginePhase_ = 0;
    float fireSm_ = 0, fireLp_ = 0, fireLfo_ = 0, crackle_ = 0, crackleHp_ = 0;
    float noise();
    void start(std::vector<Note> notes, float gain, float decay = 0);
};

// Ascolto realistico: il pilota sente il drone solo vicino a sé. Guadagno 1 entro 15 m, poi legge dell'inverso della
// distanza con l'assorbimento dell'aria; sotto la soglia di udibilità vale zero.
float listenerGain(double distanceM);

}  // namespace mel::audio
