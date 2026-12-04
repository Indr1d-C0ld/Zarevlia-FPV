// Comandi di volo (specifica: design/03_modello_di_volo.md, sezione 5, approvata): gamepad (TRUST GXT 542 Muta
// predefinito) e radiocomandi reali via USB. Nucleo indipendente dal sistema di input: riceve assi e pulsanti
// grezzi (in Unreal da SDL3) e produce i comandi del pilota. Riconoscimento dei dispositivi, calibrazione, modi
// 1–4 e ordine dei canali, zona morta radiale e curve, gas a molla con frizione (centro = hovering) e innesto
// dopo l'armamento, azioni con conferma, interruttori a 2 e 3 posizioni, perdita del dispositivo, profili.
#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace mel::input {

enum class DeviceKind { Gamepad, RcTransmitter, Unknown };

struct DeviceInfo {
    std::string name;
    uint16_t vendor = 0, product = 0;
    int axes = 0, buttons = 0;
    bool standardGamepad = false;  // il sistema di input riconosce la disposizione standard (SDL: gamepad)
};

// Radiocomandi noti per VID/PID (firmware aperti in modalità joystick, ricevitori USB); poi nome e numero di assi.
DeviceKind classify(const DeviceInfo& d);

// Assi del gamepad standard (come SDL): levette −1..1 (y positivo in basso, come SDL), grilletti 0..1.
enum GamepadAxis { LeftX, LeftY, RightX, RightY, TriggerLeft, TriggerRight, GamepadAxes };
enum GamepadButton { South, East, West, North, Back, Guide, Start, LeftStick, RightStick, LeftShoulder, RightShoulder,
                     DpadUp, DpadDown, DpadLeft, DpadRight, GamepadButtons };

struct RawState {
    std::vector<double> axes;  // gamepad: GamepadAxis; radiocomando: canali grezzi −1..1
    std::vector<bool> buttons;
    bool connected = true;
};

// ---------------------------------------------------------------- Calibrazione (radiocomando)
struct AxisCalibration {
    double min = -1, center = 0, max = 1;
    bool invert = false;
    double apply(double raw) const;  // → −1..1, con il centro a 0
};

class Calibrator {
public:
    // Fase 1: muovere tutte le levette agli estremi. Fase 2: levette al centro (il gas resta dov'è).
    void sampleExtremes(const RawState& s);
    void sampleCenter(const RawState& s);
    std::vector<AxisCalibration> result(int throttleChannel) const;  // il gas non ha centro: centro = metà corsa
    bool complete(double minTravel = 0.5) const;                     // ogni asse si è mosso abbastanza

private:
    std::vector<double> min_, max_, centerSum_;
    int centerSamples_ = 0;
};

// ---------------------------------------------------------------- Configurazione
enum class StickMode { Mode1 = 1, Mode2, Mode3, Mode4 };
enum class ChannelOrder { AETR, TAER, AERT, RETA };
enum class FlightModeSel { Acro, Angle, Horizon, AltHold, Position };

enum class Action { Arm, Turtle, ModeNext, FuseArm, PayloadRelease, CameraMode, OsdProfile, VtxChannelNext, OpenGcs, Beeper };
const char* actionName(Action a);

// Pulsante del gamepad legato a un'azione; "hold" = va tenuto premuto per hold secondi; "with" = da premere insieme.
struct ButtonBinding {
    Action action;
    int button = -1, with = -1;
    double holdS = 0;
};

// Interruttore del radiocomando: canale e soglie (2 posizioni: > 0; 3 posizioni: < −1/3, centro, > 1/3).
struct SwitchBinding {
    Action action;
    int channel = -1;
    int positions = 2;
    std::vector<FlightModeSel> modes;  // per ModeNext a 3 posizioni: modalità per posizione
};

struct Profile {
    std::string device;           // "vid:pid" o nome
    DeviceKind kind = DeviceKind::Gamepad;
    StickMode mode = StickMode::Mode2;
    ChannelOrder order = ChannelOrder::AETR;
    double deadzone = 0.06;       // gamepad: zona morta radiale delle levette
    double expo = 0.15;           // curva della levetta (oltre ai rates del controllore)
    double triggerThreshold = 0.6;
    std::string ratesProfile = "gamepad";
    std::vector<AxisCalibration> calibration;  // radiocomando
    std::vector<ButtonBinding> buttons;
    std::vector<SwitchBinding> switches;
    std::vector<FlightModeSel> modeCycle{FlightModeSel::Acro, FlightModeSel::Angle, FlightModeSel::AltHold, FlightModeSel::Position};
    std::string serialize() const;
    static std::optional<Profile> parse(const std::string& text);
};

Profile defaultGamepadProfile();       // TRUST GXT 542 Muta e gamepad standard
Profile defaultRcProfile(int channels);  // AETR, armamento su CH5, modalità su CH6 (3 posizioni)

// ---------------------------------------------------------------- Uscita
struct Command {
    double roll = 0, pitch = 0, yaw = 0;  // −1..1 (destra, avanti, destra)
    double throttleStick = -1;            // −1..1: gamepad = levetta a molla; radiocomando = posizione assoluta
    bool absoluteThrottle = false;        // radiocomando: il gas resta dove lo si lascia
    bool armed = false, turtle = false, fuseArmed = false;
    FlightModeSel mode = FlightModeSel::Acro;
    bool connected = true;
    std::vector<Action> pulses;           // azioni a impulso di questo passo (sgancio, telecamera, OSD, VTX, GCS, cicalino)
    std::string kind;                     // "gamepad" o "radiocomando" (statistiche Stat.Hardware.*)
};

class Controller {
public:
    explicit Controller(Profile p);
    Profile& profile() { return p_; }
    // dt in s. armAllowed: il controllore di volo accetta l'armamento (gas basso, drone livellato).
    const Command& update(const RawState& s, double dt);
    const Command& command() const { return cmd_; }
    // Gas 0..1 per il controllore. Gamepad: frizione (centro = hovering) dopo l'innesto; radiocomando: assoluto.
    double throttle(double hoverThrottle, bool altitudeMode);
    // Per gli avvisi a schermo: frizione innestata e avanzamento (0..1) della pressione che arma.
    bool clutchEngaged() const { return clutchEngaged_; }
    double armHold() const { return armHold_; }

private:
    Profile p_;
    Command cmd_;
    std::map<int, double> held_;      // tempo di pressione per azione (indice)
    std::vector<bool> lastButtons_;
    std::map<int, int> lastSwitchPos_;
    bool clutchEngaged_ = false, wasConnected_ = true, armBlocked_ = false, armLatch_ = false;
    double armHold_ = 0;
    double stickCurve(double v) const;
    void gamepadSticks(const RawState& s);
    void rcSticks(const RawState& s);
};

}  // namespace mel::input
