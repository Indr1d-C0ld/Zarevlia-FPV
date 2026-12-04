// Drone completo: configurazione dei componenti, simulazione a passo fisso, telemetria.
#pragma once
#include <memory>
#include <string>
#include <vector>
#include "mfm/aero.hpp"
#include "mfm/control.hpp"
#include "mfm/damage.hpp"
#include "mfm/powertrain.hpp"
#include "mfm/rigid_body.hpp"
#include "mfm/wind.hpp"
#include "mfm/estimator.hpp"
#include "mfm/obstacles.hpp"
#include "mfm/sensors.hpp"

namespace mfm {

// Punto di contatto con il suolo (nel sistema del telaio) e parametri del contatto.
struct ContactSpec {
    double stiffness = 4000;   // N/m per punto
    double damping = 60;       // N·s/m per punto
    double friction = 0.6;     // coefficiente d'attrito
    double tangentialDamping = 100;  // oltre ~150 il contatto esplicito oscilla con baricentri alti
};

struct DroneConfig {
    std::string name;
    std::vector<MotorGeometry> motorLayout;   // posizioni e senso di rotazione
    MotorSpec motor;
    PropellerSpec propeller;
    BatterySpec battery;
    Vec3 batteryPosition{0, 0, 0.05};    // dimensioni del pacco in battery.size
    double frameMass = 0.30;
    Vec3 frameSize{0.20, 0.10, 0.04};
    double electronicsMass = 0.12;           // FC, ESC, ricevitore, VTX, telecamera, antenne
    Vec3 electronicsPosition{0.03, 0, 0.02};
    double payloadMass = 0;                  // carico (kg)
    Vec3 payloadPosition{0, 0, -0.08};
    double spoolMass = 0;                    // bobina della fibra ottica (kg, cala mentre si svolge)
    Vec3 spoolPosition{-0.10, 0, 0.04};
    Vec3 spoolSize{0.11, 0.11, 0.07};
    Vec3 fiberExitPosition{-0.16, 0, 0.04};  // punto da cui esce la fibra (sistema del telaio)
    Vec3 payloadSize{0.08, 0.08, 0.15};
    double auxCurrent = 1.2;                 // A, elettronica di bordo
    double vtxPowerW = 0.6;                  // potenza RF del trasmettitore video
    double brownoutCellVoltage = 1.4;        // V per cella sotto cui il regolatore 5 V cede e il controllore si riavvia (~8,4 V su 6S)
    double brownoutTime = 0.03;              // s di tensione insufficiente prima del riavvio
    ThermalSpec escThermal{8.0, 0.08, 0.8, 90.0, 125.0};
    ThermalSpec vtxThermal{6.0, 0.05, 0.9, 85.0, 110.0};
    double legLength = 0.015;                // m, gambe d'atterraggio sotto i bracci (più lunghe del carico appeso)
    ContactSpec contact;
    AeroSpec aero;
    RotorAeroSpec rotorAero;
    SensorSpec sensors;
    EstimatorConfig estimator;
    DamageSpec damage;
    Vec3 cameraPosition{0.11, 0, 0.0};
    Vec3 vtxAntennaPosition{-0.11, 0, 0.08};
    Vec3 rxAntennaPosition{-0.09, 0.05, 0.06};
    std::vector<double> propImbalance;  // sbilanciamento per rotore (1 = elica nuova); vuoto = tutte nuove
    FcConfig fc;
};

struct Environment {
    Vec3 windWorld;              // m/s, vento uniforme (usato se windField è nullo)
    WindField* windField = nullptr;  // campo di vento con profilo, turbolenza, raffiche e scie (non posseduto)
    double temperatureC = 15;
    double altitudeMsl = 100;    // quota del suolo sul livello del mare
    double groundHeight = 0;     // m, quota del suolo nel mondo
    bool gpsAvailable = true;    // falso: nessun segnale GPS (al chiuso); per il disturbo graduale usare sensorEnv
    SensorEnvironment sensorEnv; // disturbo e falsificazione GPS, anomalie magnetiche
    bool baroAvailable = true;
    Vec3 externalForceWorld;     // N, forza esterna (per esempio la tensione della fibra ottica)
    Vec3 externalForcePointBody; // punto d'applicazione nel sistema del telaio
    // Ostacoli vicini al drone (non posseduti): muri, tronchi, ponti, chiome. Chi chiama passa solo quelli entro qualche
    // decina di metri; il drone scarta da sé quelli il cui ingombro dista più di un metro.
    const std::vector<Obstacle>* obstacles = nullptr;
};

struct DroneTelemetry {
    double time = 0;
    Vec3 gyroDps, setpointDps, pidSum;
    std::vector<double> motorCommand, motorRpm, motorCurrent, thrust;
    double batteryVoltage = 0, batteryCurrent = 0, consumedMah = 0, soc = 0;
    Vec3 position, velocity;
    double roll = 0, pitch = 0, yaw = 0, tilt = 0;
    bool armed = false, onGround = true, saturated = false, turtle = false;
    FlightMode activeMode = FlightMode::Acro;
    FailsafeStage failsafe = FailsafeStage::None;
    bool gpsFallback = false;
    double hoverEstimate = 0;
    Vec3 wind;                 // vento nel punto del drone (mondo)
    double vortexRing = 0;     // intensità massima dell'anello vorticoso sui rotori (0..1)
    double batteryTempC = 20, escTempC = 20, vtxTempC = 20, vtxPowerFactor = 1;
    std::vector<double> motorTempC;
    std::vector<bool> motorFailed;
    bool brownout = false;
    double currentLimitScale = 1;
    // Sensori e stima.
    Vec3 gyroMeasuredDps;
    Vec3 estimatedPosition, estimatedVelocity;
    double estimatedRollDeg = 0, estimatedPitchDeg = 0, estimatedHeadingDeg = 0;
    double gpsInnovationM = 0;   // scarto GPS–stima: un salto improvviso del GPS (falsificazione) si vede qui
    double attitudeErrorDeg = 0, tiltErrorDeg = 0, headingErrorDeg = 0, altitudeErrorM = 0, positionErrorM = 0;
    bool gpsFix = false;
    int gpsSatellites = 0;
    // Danni.
    std::vector<bool> propStriking;
    bool inFoliage = false;      // dentro una chioma
    int obstacleContacts = 0;    // punti di contatto che toccano un ostacolo rigido
    double damageScore = 0;
    bool destroyed = false;
};

struct ContactPoint {
    Vec3 position;         // nel sistema del telaio
    DamagePart part = DamagePart::Frame;
    int index = -1;
    bool touching = false;           // contatto con il suolo in corso
    bool touchingObstacle = false;   // contatto con un ostacolo rigido in corso
};

class Drone {
public:
    explicit Drone(const DroneConfig& cfg);
    void reset(const Vec3& position, double yawRad = 0, double rollRad = 0);
    // Avvio in volo (es. lancio da un drone madre o inizio missione in aria): motori già al regime di hovering.
    void resetInFlight(const Vec3& position, const Vec3& velocity = {}, double yawRad = 0);
    // Appoggia il drone sul suolo (punto più basso a contatto) nella posizione orizzontale attuale, con assetto dato.
    void placeOnGround(double groundHeight, double yawRad = 0, double rollRad = 0);
    // Porta tutti i componenti alla temperatura data (es. drone rimasto all'aperto), batteria compresa salvo preriscaldo.
    void soakTemperature(double ambientC, double batteryC);
    const std::vector<ContactPoint>& contactPoints() const { return contacts_; }
    // Danni persistenti fra le sortite (il gioco li salva e li ripara in officina).
    const DamageState& damage() const { return damage_; }
    // Sgancio del carico: massa, baricentro e inerzia cambiano all'istante. Restituisce la massa sganciata (0 se non c'era).
    double releasePayload();
    void setDamage(const DamageState& d) { damage_ = d; damage_.resize(motors_.size()); }
    void repair() { damage_.repair(); }
    // Eventi di danno accumulati dall'ultima lettura (per statistiche e achievements).
    std::vector<DamageEvent> drainDamageEvents() { std::vector<DamageEvent> e; e.swap(events_); return e; }
    void step(const PilotInput& in, const Environment& env, double dt);
    // Massa della bobina della fibra (aggiorna masse e inerzie quando cambia di almeno 1 g).
    void setSpoolMass(double kg);
    const DroneConfig& config() const { return cfg_; }
    const DroneTelemetry& telemetry() const { return tel_; }
    RigidBody& body() { return body_; }
    Battery& battery() { return battery_; }
    FlightController& fc() { return fc_; }
    const std::vector<Motor>& motors() const { return motors_; }
    double totalMass() const { return body_.massProperties().mass; }
    double maxStaticThrust(double rho) const;  // N, stima a piena tensione nominale

private:
    DroneConfig cfg_;
    RigidBody body_;
    std::vector<Motor> motors_;
    Battery battery_;
    FlightController fc_;
    DroneTelemetry tel_;
    double lastPackCurrent_ = 0;
    std::vector<ContactPoint> contacts_;
    DamageState damage_;
    std::vector<DamageEvent> events_;
    std::vector<bool> propStriking_;
    void applyImpact(DamagePart part, int index, double speed, double normalSpeed = 0, double tangentialSpeed = 0);
    std::vector<RotorState> rotors_;
    std::vector<ThermalNode> motorHeat_;
    SensorSuite sensors_;
    StateEstimator est_;
    std::vector<double> rotorAngle_, imbalance_;
    ThermalNode escHeat_, vtxHeat_;
    double lowVoltageTime_ = 0;
    bool brownout_ = false, lastArmed_ = false;
};

// Simulazione a passo fisso (1 kHz) che accumula il tempo del chiamante.
class FixedStepRunner {
public:
    explicit FixedStepRunner(double hz = 1000.0) : dt_(1.0 / hz) {}
    template <class F> void advance(double frameTime, F&& stepFn) {
        acc_ += frameTime;
        while (acc_ >= dt_) { stepFn(dt_); acc_ -= dt_; }
    }
    double dt() const { return dt_; }
    double alpha() const { return acc_ / dt_; }  // per interpolare la grafica

private:
    double dt_, acc_ = 0;
};

}  // namespace mfm
