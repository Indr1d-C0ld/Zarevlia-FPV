// Gruppo propulsore: motore brushless con ESC, elica, batteria.
#pragma once
#include <cstdint>
#include <string>
#include "mfm/math.hpp"
#include "mfm/thermal.hpp"

namespace mfm {

// ---------------------------------------------------------------- Motore
struct MotorSpec {
    std::string name;
    double kv = 1300;            // rpm/V
    double resistance = 0.045;   // Ω, avvolgimenti (fase-fase equivalente)
    double noLoadCurrent = 1.2;  // A, corrente a vuoto (perdite meccaniche e nel ferro)
    double rotorInertia = 1.0e-5;// kg·m², campana e albero
    double maxCurrent = 60;      // A, limite dell'ESC/motore
    double mass = 0.048;         // kg
    double viscousFriction = 2e-7; // N·m·s/rad
    // Termica: statore e avvolgimenti raffreddati dal flusso dell'elica.
    ThermalSpec thermal{24.0, 0.12, 0.75, 100.0, 160.0};
};

struct MotorState {
    double omega = 0;    // rad/s, con segno (negativo = rotazione inversa, modalità tartaruga)
    double current = 0;  // A, corrente del motore (lato fase)
    double voltage = 0;  // V applicata
};

class Motor {
public:
    explicit Motor(const MotorSpec& s) : spec_(s) {}
    const MotorSpec& spec() const { return spec_; }
    MotorState& state() { return st_; }
    const MotorState& state() const { return st_; }
    // Costante di coppia: il magnete si indebolisce scaldandosi (circa −0,11%/K).
    double kt() const { return 60.0 / (2.0 * kPi * spec_.kv) * (1.0 - 0.0011 * (tempC_ - 25.0)); }
    // Resistenza degli avvolgimenti: rame +0,39%/K.
    double resistance() const { return spec_.resistance * (1.0 + 0.0039 * (tempC_ - 25.0)); }
    void setTemperature(double c) { tempC_ = c; }
    double temperature() const { return tempC_; }
    // Potenza persa in calore: rame (I²R) più ferro e attrito (≈ k·I₀·|ω|).
    double lossWatts() const { return st_.current * st_.current * resistance() + kt() * noLoad() * std::fabs(st_.omega); }
    // Usura di cuscinetti e campana (0..1): aumenta l'attrito interno.
    void setWear(double w) { wear_ = std::clamp(w, 0.0, 1.0); }
    // Solo la parte meccanica della corrente a vuoto cresce (le perdite nel ferro no): al massimo dell'usura raddoppia.
    double noLoad() const { return spec_.noLoadCurrent * (1.0 + 1.0 * wear_); }
    // Avanza di dt con tensione applicata e coppia resistente dell'elica (N·m, >= 0).
    void step(double appliedVoltage, double loadTorque, double loadInertia, double dt);
    // ESC spento (disarmato): nessuna corrente, il rotore gira libero e rallenta per attrito e carico.
    void freewheel(double loadTorque, double loadInertia, double dt);
    // Coppia elettromagnetica netta trasmessa (reazione sul telaio = opposta).
    double shaftTorque() const { return kt() * (st_.current - noLoad() * std::tanh(st_.omega / 20.0)); }

private:
    MotorSpec spec_;
    MotorState st_;
    double tempC_ = 25.0;
    double wear_ = 0.0;
};

// ---------------------------------------------------------------- Elica
struct PropellerSpec {
    std::string name;
    double diameter = 0.1778;   // m
    double pitch = 0.1016;      // m (passo geometrico)
    int blades = 3;
    double ctStatic = 0.110;    // coefficiente di spinta a punto fisso
    double cpStatic = 0.060;    // coefficiente di potenza a punto fisso
    double mass = 0.010;        // kg
    double inertia = 2.6e-5;    // kg·m²
};

struct PropellerOutput {
    double thrust = 0;  // N, lungo l'asse dell'elica
    double torque = 0;  // N·m, coppia resistente
    double advanceRatio = 0;
};

// n = giri/s con segno (negativo = rotazione inversa: spinta opposta e meno efficiente), axialSpeed = velocità dell'aria che entra nel disco lungo l'asse di spinta (m/s), rho = kg/m³.
// Modello semplice senza scia (usato per stime statiche e banco motore).
PropellerOutput propellerForces(const PropellerSpec& p, double n, double axialSpeed, double rho);

// ---------------------------------------------------------------- Rotore con velocità indotta
// Stato per rotore: velocità indotta (si conserva fra i passi) e rumore dell'anello vorticoso.
struct RotorState {
    double inducedVelocity = 0;  // m/s
    double noiseFiltered = 0;
    uint32_t rng = 0x9E3779B9u;
    double vrsIntensity = 0;     // 0..1, per telemetria
};

struct RotorOutput {
    double thrust = 0, torque = 0;
    double inducedVelocity = 0;
    double hoverInducedVelocity = 0;  // v_h alla spinta attuale
    double vrsIntensity = 0;
};

struct RotorAeroSpec {
    double profilePowerShare = 0.35;  // quota di potenza di profilo a punto fisso (resto: indotta)
    double vrsThrustLoss = 0.20;      // perdita media di spinta al centro dell'anello vorticoso
    double vrsFluctuation = 0.30;     // ampiezza relativa delle fluttuazioni (deviazione standard)
    double vrsNoiseHz = 10.0;         // banda delle fluttuazioni
    double vrsCenter = -0.75;         // V_assiale / v_h al centro della zona
    double vrsHalfWidth = 0.55;
};

// axialSpeed: velocità del rotore rispetto all'aria lungo l'asse di spinta (positiva in salita);
// edgewiseSpeed: componente nel piano del disco. Teoria dell'impulso (Glauert) in salita e volo traslato,
// curva empirica per la discesa assiale, zona dell'anello vorticoso con perdita di spinta e fluttuazioni.
RotorOutput rotorForces(const PropellerSpec& p, const RotorAeroSpec& a, double n, double axialSpeed,
                        double edgewiseSpeed, double rho, RotorState& st, double dt);

// Intensità dell'anello vorticoso (0..1) in funzione di V_assiale/v_h e μ = V_piano/v_h.
double vortexRingIntensity(const RotorAeroSpec& a, double axialRatio, double edgewiseRatio);

// ---------------------------------------------------------------- Batteria
enum class Chemistry { LiIon, LiPo };

struct CellSpec {
    std::string name;
    Chemistry chemistry = Chemistry::LiIon;
    double capacityAh = 4.5;
    double r0 = 0.012;        // Ω a 25 °C, resistenza serie
    double r1 = 0.008;        // Ω a 25 °C, ramo di polarizzazione
    double c1 = 3000;         // F, ramo di polarizzazione
    double minVoltage = 2.7;  // V, scarica
    double maxVoltage = 4.2;  // V, piena
    double mass = 0.068;      // kg
    double maxContinuousA = 45; // A per cella
    double specificHeat = 900;  // J/(kg·K)
    double arrheniusB = 2400;   // K: R(T) = R25·exp(B·(1/T − 1/298,15))
    double safeMinC = -20, safeMaxC = 60, damageC = 80;
};

enum class InsulationType { None, FabricTape, Polyethylene, Reflective };

struct InsulationSpec {
    InsulationType type = InsulationType::None;
    double conductivity = 0;  // W/(m·K)
    double thickness = 0;     // m
    int layers = 0;
};

// Salute della batteria: persistente fra i voli (la salva il gioco nel profilo).
struct BatteryHealth {
    double cycles = 0;            // cicli equivalenti completi
    double capacityFade = 0;      // frazione di capacità persa (0..0,4)
    double resistanceGrowth = 1;  // moltiplicatore della resistenza interna
    bool damaged = false;         // surriscaldata oltre la soglia di danno
};

struct BatterySpec {
    std::string name;
    CellSpec cell;
    int series = 6;
    int parallel = 2;
    double connectorResistance = 0.0015;  // Ω, connettore e cavi
    double extraMass = 0.040;             // kg, involucro, cavi, connettore
    Vec3 size{0.14, 0.09, 0.045};         // m, ingombro del pacco
    double exposedFraction = 0.7;         // parte della superficie esposta all'aria
    InsulationSpec insulation;
    double mass() const { return cell.mass * series * parallel + extraMass; }
    double capacityAh() const { return cell.capacityAh * parallel; }
};

struct BatteryState {
    double soc = 1.0;           // stato di carica 0..1 (rispetto alla capacità nominale attuale)
    double vPolarization = 0;   // V per cella sul ramo RC
    double current = 0;         // A, pacco
    double voltage = 0;         // V, ai morsetti
    double temperatureC = 20;   // °C, temperatura media delle celle
    double heatW = 0, coolW = 0;
    double consumedMah = 0;
    double consumedWh = 0;
    double minCellVoltage = 99;
    double maxCurrent = 0;
    double maxTemperatureC = -99;
    double timeOverSafeTemp = 0;  // s sopra la temperatura sicura
};

class Battery {
public:
    explicit Battery(const BatterySpec& s);
    const BatterySpec& spec() const { return spec_; }
    const BatteryState& state() const { return st_; }
    const BatteryHealth& health() const { return health_; }
    void setHealth(const BatteryHealth& h) { health_ = h; }
    void setSoc(double soc);
    void setTemperature(double c);
    double openCircuitCellVoltage() const;
    double cellVoltage() const { return st_.voltage / spec_.series; }
    double cellResistance() const;      // R0 effettiva (temperatura e usura)
    // Equivalente di Thevenin del pacco: tensione a vuoto (meno la polarizzazione) e resistenza interna.
    double theveninVoltage() const { return (openCircuitCellVoltage() - st_.vPolarization) * spec_.series; }
    double packResistance() const { return cellResistance() * spec_.series / spec_.parallel + spec_.connectorResistance; }
    double capacityFactor() const;      // capacità disponibile per temperatura e usura (0..1)
    // Applica la corrente del pacco (A, positiva in scarica) per dt, con aria a ambientC che scorre a airspeed m/s.
    void step(double packCurrent, double dt, double ambientC = 20.0, double airspeed = 0.0);
    bool depleted() const { return cellVoltage() <= spec_.cell.minVoltage; }
    // Fine volo: aggiorna la salute in base a quanto la batteria è stata sollecitata; azzera i contatori del volo.
    BatteryHealth endFlight();

private:
    BatterySpec spec_;
    BatteryState st_;
    BatteryHealth health_;
};

// Tensione a vuoto per cella in funzione dello stato di carica.
double ocvCell(Chemistry c, double soc);
// Frazione di capacità disponibile in funzione della temperatura della cella (reversibile).
double capacityTemperatureFactor(Chemistry c, double temperatureC);
// Conduttanza convettiva superficiale (W/(m²·K)) in funzione della velocità dell'aria.
double convectionCoefficient(double airspeed);
InsulationSpec insulation(InsulationType t);

}  // namespace mfm
