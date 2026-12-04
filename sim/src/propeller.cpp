#include "mfm/powertrain.hpp"

namespace mfm {

PropellerOutput propellerForces(const PropellerSpec& p, double n, double axialSpeed, double rho) {
    PropellerOutput out;
    if (std::fabs(n) <= 1e-6) return out;
    if (n < 0) {  // rotazione inversa: il profilo lavora al contrario, spinta e coppia invertite e ridotte
        const double D = p.diameter, n2 = n * n, D4 = D * D * D * D;
        out.thrust = -0.55 * p.ctStatic * rho * n2 * D4;
        out.torque = -p.cpStatic / (2.0 * kPi) * rho * n2 * D4 * D;
        return out;
    }
    const double D = p.diameter;
    const double J = axialSpeed / (n * D);
    out.advanceRatio = J;
    // Rapporto di avanzamento a spinta nulla: poco oltre il rapporto passo/diametro.
    const double j0 = 1.05 * p.pitch / D;
    // C_T cala linearmente con J; oltre j0 l'elica "frena" (mulinello), con limite.
    double ct = p.ctStatic * (1.0 - J / j0);
    ct = std::max(ct, -0.3 * p.ctStatic);
    // C_P cala più lentamente; in discesa (J < 0) cresce leggermente.
    double cp = p.cpStatic * (1.0 - 0.45 * (J / j0) * (J / j0));
    if (J < 0) cp = p.cpStatic * (1.0 + 0.2 * std::min(-J / j0, 1.0));
    cp = std::max(cp, 0.25 * p.cpStatic);
    const double n2 = n * n;
    const double D4 = D * D * D * D;
    out.thrust = ct * rho * n2 * D4;
    out.torque = cp / (2.0 * kPi) * rho * n2 * D4 * D;
    return out;
}

}  // namespace mfm
