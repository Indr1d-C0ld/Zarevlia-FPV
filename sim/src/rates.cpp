#include "mfm/control.hpp"

namespace mfm {

double applyRates(RatesType type, const RatesAxis& a, double stick) {
    double rc = std::clamp(stick, -1.0, 1.0);
    const double absRc = std::fabs(rc);
    if (type == RatesType::Betaflight) {
        // Stessa formula di Betaflight (applyBetaflightRates).
        if (a.expo > 0) rc = rc * absRc * absRc * absRc * a.expo + rc * (1.0 - a.expo);
        double rcRate = a.rcRate;
        if (rcRate > 2.0) rcRate += 14.54 * (rcRate - 2.0);
        double rate = 200.0 * rcRate * rc;
        if (a.superRate > 0) rate *= 1.0 / std::clamp(1.0 - std::fabs(rc) * a.superRate, 0.01, 1.0);
        return rate;
    }
    // Actual rates (applyActualRates).
    const double rc5 = rc * rc * rc * rc * rc;
    const double expof = absRc * (rc5 * a.expo + rc * (1.0 - a.expo));
    const double stickMovement = std::max(0.0, a.maxRate - a.centerRate);
    return rc * a.centerRate + stickMovement * expof;
}

double gamepadThrottle(double stick, FlightMode mode, double hover) {
    stick = std::clamp(stick, -1.0, 1.0);
    if (mode == FlightMode::AltHold || mode == FlightMode::Position) return 0.5 + 0.5 * stick;
    return stick >= 0 ? hover + stick * (1.0 - hover) : hover + stick * hover;
}

double throttleCurve(double t, double mid, double expo) {
    t = std::clamp(t, 0.0, 1.0);
    const double tmp = t - mid;
    double y = tmp > 0 ? 1.0 - mid : mid;
    if (y <= 0) y = 1.0;
    return std::clamp(mid + tmp * (1.0 - expo + expo * (tmp * tmp) / (y * y)), 0.0, 1.0);
}

}  // namespace mfm
