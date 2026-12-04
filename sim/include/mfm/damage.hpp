// Danni parziali dei componenti: stato persistente fra le sortite (fino alla riparazione), soglie d'impatto,
// effetti sul volo e sul collegamento, eventi per statistiche e achievements.
#pragma once
#include <string>
#include <vector>
#include "mfm/math.hpp"

namespace mfm {

enum class DamagePart { Prop, Arm, Motor, Camera, VtxAntenna, RxAntenna, Frame, Battery, Payload };

struct DamageEvent {
    double time = 0;
    DamagePart part = DamagePart::Frame;
    int index = -1;           // rotore/braccio, se pertinente
    double severity = 0;      // incremento del danno (0..1)
    double impactSpeed = 0;   // m/s
    bool destroyedPart = false;
};

struct DamageState {
    std::vector<double> propChip;     // 0 = integra, 1 = spezzata
    std::vector<double> armBendDeg;   // piegatura complessiva del braccio (per la rottura)
    std::vector<double> armRadialDeg; // componente verso l'esterno/basso (urti verticali: simmetrica fra i bracci)
    std::vector<double> armTwistDeg;  // componente tangenziale con segno (strisciamento: dipende dal verso del moto)
    std::vector<bool> armBroken;
    std::vector<double> motorWear;    // 0..1: cuscinetti e campana (attrito e vibrazioni)
    double cameraTiltShiftDeg = 0;    // spostamento dell'inclinazione della telecamera
    bool cameraBroken = false;
    double vtxAntennaLossDb = 0, rxAntennaLossDb = 0;  // perdita di guadagno delle antenne
    double frameCrack = 0;            // 0..1: crepe del telaio (vibrazioni); 1 = telaio rotto
    bool destroyed = false;           // drone non più in grado di volare

    void resize(size_t rotors);
    void repair();                    // officina: tutto come nuovo
    double propEfficiency(size_t i) const;  // moltiplicatore di spinta dell'elica
    bool rotorUsable(size_t i) const;
    double severityScore() const;     // 0..1 per l'interfaccia (riepilogo)
};

// Soglie d'impatto (velocità d'avvicinamento del punto che tocca).
struct DamageSpec {
    double harmlessSpeed = 2.0;    // m/s: nessun danno
    double minorSpeed = 5.0;       // fino a qui danni lievi
    double destroySpeed = 14.0;    // oltre: telaio rotto
    double propStrikeMinRpm = 3000;
    double propStrikeBrakeTorque = 0.08;  // N·m sul rotore mentre l'elica tocca
    double armBendPerMs = 1.5;     // gradi di piegatura per m/s oltre la soglia innocua
    double armBreakDeg = 15;
};

}  // namespace mfm
