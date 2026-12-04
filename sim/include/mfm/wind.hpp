// Campo di vento: profilo logaritmico vicino al suolo, turbolenza di Dryden (bassa quota),
// raffiche "1 − coseno", zone di scia dietro ostacoli (filari, edifici, colline).
#pragma once
#include <cstdint>
#include <vector>
#include "mfm/math.hpp"

namespace mfm {

struct WakeZone {
    Vec3 center;          // m, mondo
    Vec3 halfSize;        // m, scatola allineata agli assi del mondo
    double deficit = 0.6; // frazione del vento medio persa nella scia
    double turbulenceGain = 2.0;  // moltiplicatore della turbolenza nella scia
};

struct WindSpec {
    double speedAt6m = 0;        // m/s, vento medio a 6,1 m (20 piedi, riferimento standard)
    double directionDeg = 0;     // direzione VERSO cui soffia, nel piano del mondo (0 = +x, 90 = +y)
    double roughness = 0.05;     // m: 0,03 erba, 0,1 campi coltivati, 0,5 boschi e abitati
    double turbulence = 0.15;    // σ_w / vento a 6 m (0,1 debole, 0,15 moderata, 0,3 forte)
    double gustAmplitude = 0;    // m/s, ampiezza massima delle raffiche
    double gustMeanInterval = 20;  // s, intervallo medio fra le raffiche
    uint32_t seed = 12345;
    std::vector<WakeZone> wakes;
};

class WindField {
public:
    explicit WindField(const WindSpec& s) : spec_(s), rng_(s.seed ? s.seed : 1u) { scheduleGust(0); }
    const WindSpec& spec() const { return spec_; }
    // Vento medio (senza turbolenza) a una certa altezza dal suolo.
    Vec3 meanWind(double heightAgl) const;
    // Avanza di dt e restituisce il vento nel punto (mondo). Chiamare una volta per passo di simulazione.
    Vec3 step(const Vec3& position, double heightAgl, const Vec3& vehicleVelocity, double dt);
    double time() const { return t_; }

private:
    double uniform();   // [0, 1)
    double gaussian();  // N(0, 1)
    void scheduleGust(double now);
    const WakeZone* wakeAt(const Vec3& p) const;

    WindSpec spec_;
    uint32_t rng_;
    double t_ = 0;
    double tu_ = 0, tv_ = 0, tw_ = 0;  // stati di Dryden (assi del vento)
    double gustStart_ = 0, gustDuration_ = 0, gustAmp_ = 0;
};

}  // namespace mfm
