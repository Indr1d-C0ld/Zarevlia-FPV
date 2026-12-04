// Corpo rigido a 6 gradi di libertà con massa e inerzia calcolate dai componenti.
#pragma once
#include <vector>
#include "mfm/math.hpp"

namespace mfm {

// Un componente come parallelepipedo pieno: massa, posizione del centro nel corpo, dimensioni.
struct MassElement {
    double mass = 0;   // kg
    Vec3 position;     // m, nel sistema del corpo (rispetto al riferimento del telaio)
    Vec3 size;         // m, dimensioni del parallelepipedo (0 = massa puntiforme)
};

struct MassProperties {
    double mass = 0;
    Vec3 centerOfMass;  // nel sistema del telaio
    Mat3 inertia;       // attorno al baricentro, assi del corpo
};

// Somma delle masse, baricentro e tensore d'inerzia (teorema degli assi paralleli).
MassProperties computeMassProperties(const std::vector<MassElement>& elements);

struct RigidBodyState {
    Vec3 position;         // m, mondo (baricentro)
    Vec3 velocity;         // m/s, mondo
    Quat orientation;      // corpo -> mondo
    Vec3 angularVelocity;  // rad/s, corpo
};

class RigidBody {
public:
    void setMassProperties(const MassProperties& mp);
    const MassProperties& massProperties() const { return mp_; }
    RigidBodyState& state() { return s_; }
    const RigidBodyState& state() const { return s_; }
    // forceWorld in N (mondo), torqueBody in N·m (corpo, attorno al baricentro).
    void step(const Vec3& forceWorld, const Vec3& torqueBody, double dt);
    Vec3 lastAccelerationWorld() const { return lastAccel_; }

private:
    MassProperties mp_;
    Mat3 invInertia_;
    RigidBodyState s_;
    Vec3 lastAccel_;
};

}  // namespace mfm
