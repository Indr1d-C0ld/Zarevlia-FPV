// Controllore di volo in stile Betaflight: rates, PID (stessa scala del firmware), mixer, armamento.
#pragma once
#include <array>
#include <vector>
#include "mfm/math.hpp"

namespace mfm {

// ---------------------------------------------------------------- Rates
enum class RatesType { Betaflight, Actual };

struct RatesAxis {
    // Betaflight: rcRate (1.0 = 200°/s al centro), superRate (0..0.99), expo (0..1).
    // Actual: centerRate e maxRate in °/s, expo (0..1).
    double rcRate = 1.0, superRate = 0.7, expo = 0.0;
    double centerRate = 70, maxRate = 670;
};

struct RatesProfile {
    RatesType type = RatesType::Betaflight;
    RatesAxis roll, pitch, yaw;
};

// Velocità angolare richiesta (°/s) per uno stick in [-1, 1].
double applyRates(RatesType type, const RatesAxis& a, double stick);

// ---------------------------------------------------------------- PID
struct PidGains {
    double p = 45, i = 80, d = 30, f = 120;  // valori nella scala di Betaflight
};

struct PidProfile {
    PidGains roll{45, 80, 30, 120};
    PidGains pitch{47, 84, 34, 125};
    PidGains yaw{45, 80, 0, 120};
    double dtermLowpassHz = 100;
    double iTermLimit = 400;    // in unità pidsum
    double pidSumLimit = 500;   // roll/pitch
    double pidSumLimitYaw = 400;
    // I-term relax (Betaflight, modalità RP): l'integrale non si carica mentre il setpoint cambia rapidamente.
    bool itermRelax = true;
    double itermRelaxCutoffHz = 15;
    double itermRelaxThresholdDps = 40;
};

class RatePid {
public:
    // setpoint e gyro in °/s; restituisce l'uscita in unità pidsum (±1000 = mezza escursione del mixer).
    double update(const PidGains& g, const PidProfile& prof, double setpoint, double gyro, double dt, double limit,
                  bool allowIntegral, bool relaxAxis);
    void reset();
    double pTerm = 0, iTerm = 0, dTerm = 0, fTerm = 0;

private:
    double prevGyro_ = 0, prevSetpoint_ = 0;
    bool primed_ = false;
    LowPass dFilter_;
    LowPass ffFilter_;
    LowPass relaxFilter_;
};

// ---------------------------------------------------------------- Mixer
struct MotorGeometry {
    Vec3 position;     // m, nel corpo (rispetto al riferimento del telaio)
    int spin = 1;      // +1 = antiorario visto dall'alto (rotore lungo +z), -1 = orario
};

struct MixerRule { double roll, pitch, yaw; };

std::vector<MixerRule> buildMixer(const std::vector<MotorGeometry>& motors);

struct MixerResult {
    std::vector<double> motors;  // 0..1
    bool saturated = false;
};

// throttle 0..1, roll/pitch/yaw in unità del mixer (pidsum/1000).
MixerResult mix(const std::vector<MixerRule>& rules, double throttle, double roll, double pitch, double yaw,
                bool airmode);

// Curva del gas di Betaflight (thr_mid, thr_expo).
double throttleCurve(double throttle, double mid, double expo);

// ---------------------------------------------------------------- Controllore di volo
enum class FlightMode { Acro, Angle, Horizon, AltHold, Position };
enum class FailsafeProcedure { Drop, Land, Rescue };
enum class FailsafeStage { None, Guard, Procedure };
enum class RescuePhase { Climb, Return, Descend };

// Gas da gamepad (stick a molla, −1..1) → gas 0..1. Nelle modalità senza controllo di quota il centro vale
// l'hovering ("frizione" software); in QUOTA/POSIZIONE il centro vale la metà (velocità verticale nulla).
double gamepadThrottle(double stick, FlightMode mode, double hoverThrottle);

// Dati dei sensori come li vede il controllore (in questa fase ideali; rumore e guasti nella fase 5).
struct SensorData {
    Vec3 gyroDps;              // corpo FLU
    Quat attitude;             // stima dell'assetto (corpo -> mondo)
    double altitude = 0;       // m, barometro (quota relativa al punto di armamento)
    double verticalSpeed = 0;  // m/s
    bool baroValid = true;
    Vec3 position;             // m, mondo (GPS)
    Vec3 velocity;             // m/s, mondo (GPS)
    bool gpsValid = true;
    double batteryVoltage = 0;  // V, sensore del controllore
    double batteryCurrent = 0;  // A, sensore di corrente
    std::vector<double> motorRpm;  // telemetria degli ESC (DShot bidirezionale), per il filtro RPM
};

struct AltHoldConfig {
    double maxClimb = 5.0, maxDescent = 3.0;  // m/s
    double deadband = 0.1;                     // frazione dello stick attorno al centro
    double kpPos = 1.2;                        // (m/s)/m
    double kpVel = 0.10, kiVel = 0.08;         // gas per (m/s), gas per (m/s·s)
    double hoverLearnRate = 0.05;              // 1/s
};

struct PositionConfig {
    double maxSpeed = 12.0;   // m/s
    double kpPos = 0.8;       // (m/s)/m
    double kpVel = 1.6, kiVel = 0.3;  // (m/s²)/(m/s)
    double maxTiltDeg = 35;
};

struct FailsafeConfig {
    double guardTime = 1.0;           // s: primo stadio, comandi tenuti
    FailsafeProcedure procedure = FailsafeProcedure::Land;
    double landDescent = 1.5;         // m/s
    double landNoBaroTime = 15.0;     // s, senza barometro: gas ridotto per questo tempo, poi disarmo
    double rescueAltitude = 30.0;     // m sopra il punto di armamento
    double rescueSpeed = 12.0;        // m/s
    double rescueLandRadius = 5.0;    // m
    double recoveryTime = 0.5;        // s di collegamento valido per restituire il controllo
};

struct RpmFilterConfig {
    bool enabled = true;
    int harmonics = 2;
    double q = 5.0;        // Betaflight rpm_filter_q = 500
    double minHz = 100;
    double fadeHz = 50;    // sotto minHz + fadeHz il notch sfuma
};

struct TpaConfig {
    double rate = 0.65;        // attenuazione a gas pieno
    double breakpoint = 0.35;  // inizio attenuazione
    bool affectsP = false;     // Betaflight 4.x: solo D di default
};

struct FcConfig {
    RatesProfile rates;
    PidProfile pid;
    double motorIdle = 0.055;      // regime minimo da armati (frazione)
    bool airmode = true;
    double throttleMid = 0.5, throttleExpo = 0.0;
    double maxThrottleToArm = 0.05;
    double smallAngleDeg = 25;     // armamento consentito solo sotto questa inclinazione
    double gyroLowpassHz = 250;
    double angleLimitDeg = 60;
    double levelGain = 5.0;        // (°/s)/° nelle modalità livellate
    double horizonStrength = 0.75;
    double hoverThrottle = 0.35;   // stima iniziale; si aggiorna in volo con quota mantenuta
    double turtlePower = 0.85;
    double currentLimitA = 0;      // limite della corrente del pacco (0 = disattivato)
    AltHoldConfig altHold;
    PositionConfig position;
    FailsafeConfig failsafe;
    TpaConfig tpa;
    RpmFilterConfig rpmFilter;
};

struct PilotInput {
    double roll = 0, pitch = 0, yaw = 0;  // stick -1..1 (destra, avanti, destra = positivi)
    double throttle = 0;                  // 0..1
    bool armSwitch = false;
    bool turtleSwitch = false;            // modalità tartaruga (attiva all'armamento)
    FlightMode mode = FlightMode::Acro;
    bool linkValid = true;                // ricevitore: collegamento presente
};

struct FcOutput {
    std::vector<double> motorCommands;  // −1..1 (negativo = rotazione inversa, solo in tartaruga)
    Vec3 setpointDps;                   // corpo FLU
    Vec3 pidSum;                        // unità pidsum
    bool armed = false;
    bool saturated = false;
    bool turtle = false;
    FlightMode activeMode = FlightMode::Acro;  // modalità effettiva (dopo ripieghi e failsafe)
    bool gpsFallback = false;                  // POSIZIONE richiesta ma senza GPS
    FailsafeStage failsafe = FailsafeStage::None;
    bool failsafeDisarmed = false;
    double hoverEstimate = 0;
    double tpaFactor = 1;
    double currentLimitScale = 1;   // 1 = nessuna limitazione
};

class FlightController {
public:
    FlightController(const FcConfig& cfg, const std::vector<MotorGeometry>& motors);
    FcConfig& config() { return cfg_; }
    const FcOutput& update(const PilotInput& in, const SensorData& sensors, double dt);
    bool armed() const { return armed_; }
    const RatePid& pid(int axis) const { return pids_[axis]; }
    double tpaFactor(double throttle) const;
    Vec3 home() const { return home_; }
    // Spegnimento forzato (es. riavvio per brownout): serve riportare l'interruttore a riposo per riarmare.
    void forceDisarm() { disarm(); }

private:
    Vec3 levelRates(double targetRollDeg, double targetPitchDeg, const SensorData& s) const;
    double altitudeThrottle(double climbStick, const SensorData& s, double dt, bool forceClimb, double climbSp);
    Vec3 positionAngles(const Vec3& velocitySetpoint, const SensorData& s, double dt);  // (roll, pitch) in °
    void resetNavigation(const SensorData& s);
    const FcOutput& disarm();

    FcConfig cfg_;
    std::vector<MotorGeometry> motors_;
    std::vector<MixerRule> mixer_;
    std::array<RatePid, 3> pids_;
    std::array<LowPass, 3> gyroFilter_;
    std::vector<Biquad> rpmNotch_;  // [motore][armonica][asse]
    Vec3 filterGyro(const SensorData& s, double dt);
    FcOutput out_;
    bool armed_ = false, lastSwitch_ = false, turtle_ = false;
    // Navigazione.
    bool altHolding_ = false, posHolding_ = false;
    double altTarget_ = 0, altI_ = 0, hover_ = 0.35, limiterScale_ = 1.0;
    Vec3 posTarget_, velI_, home_;
    FlightMode lastMode_ = FlightMode::Acro;
    // Failsafe.
    double linkLostTime_ = 0, linkOkTime_ = 0, procedureTime_ = 0, landQuietTime_ = 0;
    PilotInput lastValidInput_;
    FailsafeStage fsStage_ = FailsafeStage::None;
    RescuePhase rescue_ = RescuePhase::Climb;
};

}  // namespace mfm
