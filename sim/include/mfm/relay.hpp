// Ripetitori e drone madre (fase R4 del modello radio).
// Un ripetitore riceve il comando dalla stazione e lo ritrasmette al drone su un altro canale; riceve il video
// del drone e lo ritrasmette alla stazione. La catena vale quanto le sue tratte: la qualità è il prodotto,
// la latenza la somma. Se il ripetitore cade o si scarica, cade la catena.
// Il drone madre (ala fissa) trasporta gli FPV, li rilascia vicino al bersaglio e fa da ripetitore.
#pragma once
#include <optional>
#include "mfm/radio.hpp"

namespace mfm {

struct RelaySpec {
    std::string name;
    // Antenne nel sistema del ripetitore: lato stazione (riceve il comando, trasmette il video) e lato drone.
    AntennaMount upControlRx, upVideoTx, downControlTx, downVideoRx;
    ControlRadioSpec downControl;      // seconda tratta del comando, su un canale diverso dalla prima
    size_t downControlMode = 2;
    double downControlPowerDbm = 27;
    VideoRadioSpec upVideo;            // tratta video verso la stazione
    double upVideoPowerDbm = 30;
    double controlDelayMs = 3, videoDelayMs = 2;  // ritardo dell'elaborazione a bordo
    double radioPowerW = 20;
    double batteryWh = 250;            // ≤ 0: alimentato dall'esterno (drone madre, cavo dell'aerostato)
};

struct Relay {
    RelaySpec spec;
    Vec3 position;
    Quat attitude;
    double heightAgl = 6;
    bool alive = true;                 // falso: abbattuto o distrutto
    double energyUsedWh = 0;
    bool working() const { return alive && (spec.batteryWh <= 0 || energyUsedWh < spec.batteryWh); }
    void step(double dt) { if (working() && spec.batteryWh > 0) energyUsedWh += spec.radioPowerW * dt / 3600.0; }
    double remainingS() const;         // autonomia residua delle radio (infinita se alimentato dall'esterno)
};

namespace relay_presets {
VideoRadioSpec ondalinkD33();          // video digitale a 3,3 GHz per le tratte dei ripetitori
ControlRadioSpec ondalinkLRRelay();    // comando a 915 MHz per la seconda tratta
RelaySpec torviR();                    // ripetitore a terra su palo, a batteria
RelaySpec celvoA();                    // aerostato vincolato, alimentato dal cavo
RelaySpec albatraRelay();              // carico radio del drone madre Albatra-M
}  // namespace relay_presets

// ---------------------------------------------------------------- Drone madre
struct MotherDroneSpec {
    std::string name = "Albatra-M";
    double emptyMassKg = 16;           // con batteria e radio, senza FPV
    double maxPayloadKg = 6;
    int slots = 2;
    double cruiseSpeed = 24, minSpeed = 17, maxSpeed = 32;  // m/s, velocità all'aria
    double maxBankDeg = 35, rollRateDps = 45;
    double climbRate = 4, sinkRate = 5;
    double batteryWh = 1600;
    double cruisePowerW = 450;         // volo livellato a crociera, senza carico
    double parasiticShare = 0.55;      // quota della potenza di crociera dovuta alla resistenza di forma
    double propulsiveEfficiency = 0.55;
    Vec3 bayOffset{0.1, 0, -0.35};     // vano di rilascio nel sistema del velivolo
    double ejectSpeed = 1.0;           // m/s verso il basso al rilascio
    double releaseIntervalS = 1.0;
    RelaySpec relay;
};

struct CarriedFpv {
    std::string name;
    double massKg = 0;
    bool loaded = false;
};

struct FpvRelease {
    int slot = 0;
    std::string name;
    Vec3 position, velocity;           // stato iniziale dell'FPV (per Drone::resetInFlight)
    double yawRad = 0, time = 0;
};

class MotherDrone {
public:
    MotherDrone(const MotherDroneSpec& s, const Vec3& position, double headingRad);
    bool load(int slot, const std::string& name, double massKg);  // falso se il carico supera il massimo
    void goTo(const Vec3& target, double altitudeAgl, double speed = 0);              // 0 = crociera
    void orbit(const Vec3& center, double radius, double altitudeAgl, double speed = 0);
    void step(double dt, const Vec3& wind = {}, double groundHeight = 0);
    std::optional<FpvRelease> release(int slot);
    Relay& relay() { return relay_; }
    const Relay& relay() const { return relay_; }

    const MotherDroneSpec& spec() const { return spec_; }
    const Vec3& position() const { return pos_; }
    const Vec3& velocity() const { return vel_; }
    double heading() const { return heading_; }
    double bankRad() const { return bank_; }
    double airspeed() const { return airspeed_; }
    double payloadKg() const;
    double massKg() const { return spec_.emptyMassKg + payloadKg(); }
    double powerW() const { return power_; }
    double energyUsedWh() const { return energyWh_; }
    double enduranceS() const;         // autonomia residua alla potenza attuale
    double levelPowerW(double airspeed, double massKg) const;
    bool alive() const { return alive_; }
    void lose() { alive_ = false; }   // perso (esito astratto deciso dal gioco): plana e cade, il ripetitore tace
    bool arrived() const;              // entro 150 m dal punto di destinazione
    const std::vector<CarriedFpv>& bays() const { return bays_; }
    const std::vector<FpvRelease>& releases() const { return releases_; }

private:
    MotherDroneSpec spec_;
    Relay relay_;
    std::vector<CarriedFpv> bays_;
    std::vector<FpvRelease> releases_;
    Vec3 pos_, vel_, target_;
    double heading_ = 0, bank_ = 0, airspeed_ = 0, targetAlt_ = 100, targetSpeed_ = 0, orbitRadius_ = 0;
    bool orbiting_ = false, alive_ = true;
    double groundHeight_ = 0, power_ = 0, energyWh_ = 0, time_ = 0, lastRelease_ = -1e9;
};

}  // namespace mfm
