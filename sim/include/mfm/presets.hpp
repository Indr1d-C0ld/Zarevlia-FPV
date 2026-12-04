// Preset di riferimento con componenti dai marchi di fantasia (valori fisici plausibili, da tarare).
#pragma once
#include "mfm/drone.hpp"

namespace mfm::presets {

MotorSpec halvoH2807_1300();   // motore 2807 1300 KV
PropellerSpec ferrolume7040x3();  // elica 7" passo 4", tripala
CellSpec celdraC45();          // cella Li-ion 21700 4,5 Ah
BatterySpec celdra6s2p();

// Quad X da 7", baricentro centrale.
std::vector<MotorGeometry> quadX(double halfDiagonalM);

DroneConfig vespra7(double payloadKg);  // FPV d'attacco da 7"; payloadKg = 0 per addestramento
// Variante in fibra ottica: bobina sul dorso, nessun trasmettitore video radio.
DroneConfig vespraF(double payloadKg, double spoolMassKg);

}  // namespace mfm::presets
