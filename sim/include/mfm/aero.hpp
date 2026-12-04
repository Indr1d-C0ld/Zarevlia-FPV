// Atmosfera e aerodinamica del corpo.
#pragma once
#include "mfm/math.hpp"

namespace mfm {

// Densità dell'aria (atmosfera standard per la pressione, temperatura reale), kg/m³.
double airDensity(double altitudeM, double temperatureC);

struct AeroSpec {
    // Area di riferimento per asse del corpo (m²) e coefficiente di resistenza.
    Vec3 area{0.030, 0.030, 0.060};  // frontale (x), laterale (y), superiore (z)
    Vec3 cd{1.0, 1.0, 1.1};
    // Resistenza dei rotori nel piano (forza H): N per (giri/s · m/s), per rotore.
    double rotorDragCoeff = 4.0e-4;
    bool groundEffect = true;
};

// Forza di resistenza del corpo, nel sistema del corpo, data la velocità rispetto all'aria (corpo).
Vec3 bodyDrag(const AeroSpec& a, const Vec3& airVelBody, double rho);

// Forza H dei rotori (corpo): opposta alla componente nel piano dei rotori.
Vec3 rotorDrag(const AeroSpec& a, const Vec3& airVelBody, double sumRevPerSec);

// Fattore di effetto suolo (Cheeseman–Bennett): T_suolo/T, per altezza dal suolo h e raggio elica R.
double groundEffectFactor(double heightM, double rotorRadiusM);

}  // namespace mfm
