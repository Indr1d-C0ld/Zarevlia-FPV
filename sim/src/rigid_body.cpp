#include "mfm/rigid_body.hpp"

namespace mfm {

MassProperties computeMassProperties(const std::vector<MassElement>& elements) {
    MassProperties mp;
    Vec3 weighted;
    for (const auto& e : elements) { mp.mass += e.mass; weighted += e.position * e.mass; }
    if (mp.mass <= 0) return mp;
    mp.centerOfMass = weighted / mp.mass;
    for (const auto& e : elements) {
        const Vec3& s = e.size;
        // Inerzia propria del parallelepipedo.
        Mat3 own = Mat3::diag(e.mass * (s.y * s.y + s.z * s.z) / 12.0, e.mass * (s.x * s.x + s.z * s.z) / 12.0,
                              e.mass * (s.x * s.x + s.y * s.y) / 12.0);
        // Assi paralleli: m (|r|² I − r rᵀ).
        const Vec3 r = e.position - mp.centerOfMass;
        const double r2 = r.norm2();
        const double rv[3] = {r.x, r.y, r.z};
        Mat3 shift;
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) shift.m[i][j] = e.mass * ((i == j ? r2 : 0.0) - rv[i] * rv[j]);
        mp.inertia = mp.inertia + own + shift;
    }
    return mp;
}

void RigidBody::setMassProperties(const MassProperties& mp) {
    mp_ = mp;
    invInertia_ = mp.inertia.inverse();
}

void RigidBody::step(const Vec3& forceWorld, const Vec3& torqueBody, double dt) {
    // Traslazione (Eulero semi-implicito).
    lastAccel_ = forceWorld / mp_.mass;
    s_.velocity += lastAccel_ * dt;
    s_.position += s_.velocity * dt;
    // Rotazione: si integra il momento angolare nel mondo (si conserva esattamente senza coppie esterne),
    // poi ω = I⁻¹·L nel corpo. A differenza dell'integrazione esplicita di I·ω̇ = τ − ω × (I·ω), non fa
    // crescere l'energia di rotazione con il drone che ruota velocemente su più assi.
    // Schema al punto medio (secondo ordine): orientamento a metà passo, ω lì, poi passo completo.
    Quat& q = s_.orientation;
    const Vec3 L = q.rotate(mp_.inertia * s_.angularVelocity) + q.rotate(torqueBody) * dt;
    Vec3 wMid = invInertia_ * q.inverseRotate(L);
    for (int it = 0; it < 2; ++it) {
        Quat half = q;
        half.integrateBody(wMid, 0.5 * dt);
        wMid = invInertia_ * half.inverseRotate(L);
    }
    q.integrateBody(wMid, dt);
    s_.angularVelocity = invInertia_ * q.inverseRotate(L);  // ω coerente con il nuovo orientamento
}

}  // namespace mfm
