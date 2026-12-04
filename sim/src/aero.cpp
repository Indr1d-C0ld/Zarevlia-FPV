#include "mfm/aero.hpp"

namespace mfm {

double airDensity(double altitudeM, double temperatureC) {
    const double p = 101325.0 * std::pow(1.0 - 2.25577e-5 * altitudeM, 5.25588);
    return p / (287.058 * (temperatureC + 273.15));
}

Vec3 bodyDrag(const AeroSpec& a, const Vec3& v, double rho) {
    const double speed = v.norm();
    const double q = 0.5 * rho * speed;
    return {-q * a.cd.x * a.area.x * v.x, -q * a.cd.y * a.area.y * v.y, -q * a.cd.z * a.area.z * v.z};
}

Vec3 rotorDrag(const AeroSpec& a, const Vec3& v, double sumRevPerSec) {
    return {-a.rotorDragCoeff * sumRevPerSec * v.x, -a.rotorDragCoeff * sumRevPerSec * v.y, 0.0};
}

double groundEffectFactor(double h, double R) {
    if (h <= 0) h = 1e-3;
    const double r = R / (4.0 * h);
    if (r >= 0.5) return 1.0 / (1.0 - 0.25);  // limite a contatto (circa +33%)
    return 1.0 / (1.0 - r * r);
}

}  // namespace mfm
