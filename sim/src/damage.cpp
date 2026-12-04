#include "mfm/damage.hpp"

namespace mfm {

void DamageState::resize(size_t n) {
    propChip.resize(n, 0.0);
    armBendDeg.resize(n, 0.0);
    armRadialDeg.resize(n, 0.0);
    armTwistDeg.resize(n, 0.0);
    armBroken.resize(n, false);
    motorWear.resize(n, 0.0);
}

void DamageState::repair() {
    const size_t n = propChip.size();
    *this = DamageState{};
    resize(n);
}

double DamageState::propEfficiency(size_t i) const {
    if (propChip[i] >= 0.8) return 0.0;            // elica spezzata
    return 1.0 - 0.6 * propChip[i];                // pale scheggiate: meno spinta
}

bool DamageState::rotorUsable(size_t i) const { return !armBroken[i] && propEfficiency(i) > 0; }

double DamageState::severityScore() const {
    if (destroyed) return 1.0;
    double s = frameCrack * 0.5 + (cameraBroken ? 0.2 : 0.0);
    for (size_t i = 0; i < propChip.size(); ++i)
        s += 0.15 * propChip[i] + 0.1 * motorWear[i] + (armBroken[i] ? 0.3 : armBendDeg[i] / 50.0);
    return std::min(1.0, s);
}

}  // namespace mfm
