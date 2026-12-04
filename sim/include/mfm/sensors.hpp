// Modelli dei sensori: IMU (giroscopio e accelerometro con rumore, deriva, vibrazioni, saturazione),
// barometro, GPS (aggiornamento, latenza, errore correlato, disturbo e falsificazione), bussola.
#pragma once
#include <cstdint>
#include <deque>
#include <vector>
#include "mfm/math.hpp"

namespace mfm {

// Generatore pseudo-casuale deterministico (xorshift64*) con gaussiana.
class Rng {
public:
    explicit Rng(uint64_t seed = 0x2545F4914F6CDD1DULL) : s_(seed ? seed : 1) {}
    double uniform() {  // [0, 1)
        s_ ^= s_ >> 12; s_ ^= s_ << 25; s_ ^= s_ >> 27;
        return static_cast<double>((s_ * 0x2545F4914F6CDD1DULL) >> 11) * (1.0 / 9007199254740992.0);
    }
    double gaussian() {
        const double u1 = std::max(uniform(), 1e-12), u2 = uniform();
        return std::sqrt(-2.0 * std::log(u1)) * std::cos(2.0 * kPi * u2);
    }
    Vec3 gaussian3(double s) { return {gaussian() * s, gaussian() * s, gaussian() * s}; }

private:
    uint64_t s_;
};

struct ImuSpec {
    double gyroNoiseDps = 0.15;        // rumore bianco per campione a 1 kHz (°/s)
    double gyroBiasDps = 0.03;         // deriva residua dopo la calibrazione all'accensione (°/s, per asse)
    double gyroBiasWalkDps = 0.002;    // passeggiata aleatoria della deriva (°/s per √s)
    double gyroRangeDps = 2000;
    double accelNoise = 0.05;          // m/s² per campione
    double accelBias = 0.05;           // m/s², residuo dopo la calibrazione dell'accelerometro
    double accelRange = 16 * kGravity;
    // Vibrazioni: ampiezza a 20 000 rpm con elica bilanciata (moltiplicata per lo sbilanciamento di ciascun rotore).
    double vibrationGyroDps = 2.0;
    double vibrationAccel = 4.0;       // m/s²
    double frameNoiseDps = 0.8;        // rumore a larga banda del telaio a gas pieno (°/s)
};

struct BaroSpec {
    double noiseM = 0.10;              // m per campione (50 Hz)
    double rateHz = 50;
    double airspeedErrorCoeff = 0.006; // m per (m/s)²: la pressione statica cala con la velocità
    double groundEffectM = 0.3;        // sovrapressione vicino al suolo (scia dei rotori)
};

struct GpsSpec {
    double rateHz = 10;
    double latencyS = 0.10;
    double horizontalSigma = 1.2;      // m, errore correlato (Gauss–Markov)
    double verticalSigma = 2.5;
    double correlationTime = 60;       // s
    double velocityNoise = 0.08;       // m/s
    int satellitesNominal = 14;
    double reacquireTime = 8.0;        // s per riacquisire il fix dopo un disturbo (riavvio a caldo)
};

struct MagSpec {
    double noiseDeg = 0.5;
    double currentDeviationDegPerA = 0.05;  // deviazione dovuta ai cavi di potenza
};

struct SensorSpec {
    bool ideal = false;  // vero: misure perfette (per isolare fisica e controllo nei test)
    ImuSpec imu;
    BaroSpec baro;
    GpsSpec gps;
    MagSpec mag;
    uint64_t seed = 0xC0FFEE;
};

// Condizioni esterne che influenzano i sensori (impostate dal gioco o dalla guerra elettronica).
struct SensorEnvironment {
    double gpsJamming = 0;        // 0 = nessuno; > 1 = segnale coperto (rapporto disturbo/segnale oltre la soglia)
    bool gpsSpoofing = false;
    Vec3 gpsSpoofOffset;          // m, scostamento imposto dal falsificatore (mondo)
    double magneticAnomalyDeg = 0;  // deviazione locale del campo (masse metalliche, linee elettriche)
    double gpsAccuracyFactor = 1;   // > 1 in canyon urbani, boschi fitti, valli
};

struct GpsReading {
    bool fix = false;
    int satellites = 0;
    Vec3 position, velocity;
    double age = 0;               // s dall'ultimo aggiornamento
    bool fresh = false;           // nuovo campione in questo passo
};

struct ImuReading { Vec3 gyroDps, accel; };  // accel: forza specifica nel corpo (m/s²)

class SensorSuite {
public:
    explicit SensorSuite(const SensorSpec& s);
    const SensorSpec& spec() const { return spec_; }
    // truth: stato vero; accelWorld: accelerazione vera (mondo); rotorAngles/rpm/imbalance per le vibrazioni.
    ImuReading imu(const Vec3& angularVelocityBody, const Vec3& accelWorld, const Quat& attitude,
                   const std::vector<double>& rotorAngle, const std::vector<double>& rotorRpm,
                   const std::vector<double>& imbalance, double throttle, double dt);
    double baro(double altitude, double heightAgl, double airspeed, double dt, bool& fresh);
    GpsReading gps(const Vec3& position, const Vec3& velocity, const SensorEnvironment& env, double dt);
    double magHeading(double trueYaw, double totalCurrent, const SensorEnvironment& env);  // rad

private:
    SensorSpec spec_;
    Rng rng_;
    Vec3 gyroBias_, accelBias_;
    double baroTimer_ = 0, baroValue_ = 0;
    // GPS
    double gpsTimer_ = 0;
    Vec3 gpsErr_;
    std::deque<std::pair<Vec3, Vec3>> gpsHistory_;  // (posizione, velocità) per la latenza
    GpsReading gpsOut_;
    double gpsLostTimer_ = 0, gpsReacquire_ = 0;
    int satellites_ = 0;
};

}  // namespace mfm
