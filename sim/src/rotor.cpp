#include "mfm/powertrain.hpp"

namespace mfm {

double vortexRingIntensity(const RotorAeroSpec& a, double x, double mu) {
    if (x >= 0) return 0.0;
    const double z = (x - a.vrsCenter) / a.vrsHalfWidth;
    const double edge = std::clamp(1.0 - mu / 0.8, 0.0, 1.0);  // con velocità orizzontale la scia viene lasciata indietro
    // Innesco graduale: nullo in hovering, pieno da una discesa di 0,3 v_h.
    const double r = std::clamp(-x / 0.3, 0.0, 1.0);
    const double onset = r * r * (3.0 - 2.0 * r);
    return std::exp(-z * z) * edge * onset;
}

static double nextNoise(uint32_t& s) {  // xorshift32 → uniforme in [-1, 1]
    s ^= s << 13; s ^= s >> 17; s ^= s << 5;
    return (s / 4294967295.0) * 2.0 - 1.0;
}

RotorOutput rotorForces(const PropellerSpec& p, const RotorAeroSpec& a, double n, double Va, double Vt, double rho,
                        RotorState& st, double dt) {
    RotorOutput out;
    if (n <= 1e-3) {  // fermo o in rotazione inversa: nessuna scia significativa
        const PropellerOutput po = propellerForces(p, n, Va, rho);
        out.thrust = po.thrust;
        out.torque = po.torque;
        st.inducedVelocity *= 0.99;
        st.vrsIntensity = 0;
        return out;
    }
    const double D = p.diameter, R = 0.5 * D, A = kPi * R * R;
    const double nD = n * D, n2D4 = rho * n * n * D * D * D * D;
    const double j0 = 1.05 * p.pitch / D;

    // Riferimento a punto fisso: coincide per costruzione con propellerForces(n, 0).
    const double T0 = p.ctStatic * n2D4;
    const double vi0 = std::sqrt(T0 / (2.0 * rho * A));
    const double Ji0 = vi0 / nD;

    double vi = st.inducedVelocity > 0 ? st.inducedVelocity : vi0;
    double T = T0, vh = vi0;
    for (int k = 0; k < 4; ++k) {
        const double Jtot = (Va + vi) / nD;
        double ct = p.ctStatic * (1.0 - (Jtot - Ji0) / j0);
        ct = std::clamp(ct, -0.3 * p.ctStatic, 1.6 * p.ctStatic);
        T = ct * n2D4;
        vh = std::sqrt(std::max(T, 1e-6) / (2.0 * rho * A));
        // Glauert: v_i = v_h² / sqrt(V_t² + (V_a + v_i)²).
        double vg = vi;
        for (int j = 0; j < 3; ++j) {
            const double denom = std::sqrt(Vt * Vt + (Va + vg) * (Va + vg));
            vg = 0.5 * vg + 0.5 * (vh * vh / std::max(denom, 0.1 * vh));
        }
        double viNew = vg;
        if (Va < 0) {
            const double x = Va / vh;
            double vd;
            if (x >= -2.0) vd = vh * (1.0 - 1.125 * x - 1.372 * x * x - 1.718 * x * x * x - 0.655 * x * x * x * x);
            else vd = vh * (-0.5 * x - std::sqrt(0.25 * x * x - 1.0));  // stato di mulinello
            const double w = std::clamp(Vt / vh, 0.0, 1.0);
            viNew = (1.0 - w) * vd + w * vg;
        }
        vi = 0.5 * vi + 0.5 * viNew;
    }
    st.inducedVelocity = vi;

    // Anello vorticoso: perdita media e fluttuazioni a banda limitata, diverse per ogni rotore.
    const double s = vortexRingIntensity(a, Va / vh, Vt / vh);
    const double alpha = dt / (1.0 / (2.0 * kPi * a.vrsNoiseHz) + dt);
    st.noiseFiltered += alpha * (nextNoise(st.rng) - st.noiseFiltered);
    const double sigma = std::sqrt(alpha / (2.0 - alpha)) / std::sqrt(3.0);
    const double noise = st.noiseFiltered / sigma;
    st.vrsIntensity = s;
    const double thrust = T * (1.0 - a.vrsThrustLoss * s) * (1.0 + a.vrsFluctuation * s * noise);

    // Potenza: profilo (cresce con il volo traslato) + indotta T·(V_a + v_i), riferite al punto fisso.
    const double Ja = Va / nD;
    const double muAdv = Vt / (2.0 * kPi * n * R);
    double profile = (1.0 - 0.45 * (Ja / j0) * (Ja / j0)) * (1.0 + 4.65 * muAdv * muAdv);
    profile = std::max(profile, 0.25);
    const double inducedRatio = (T * (Va + vi)) / (T0 * vi0);
    double cp = p.cpStatic * (a.profilePowerShare * profile + (1.0 - a.profilePowerShare) * inducedRatio);
    cp = std::max(cp, 0.15 * p.cpStatic);

    out.thrust = thrust;
    out.torque = cp / (2.0 * kPi) * n2D4 * D;
    out.inducedVelocity = vi;
    out.hoverInducedVelocity = vh;
    out.vrsIntensity = s;
    return out;
}

}  // namespace mfm
