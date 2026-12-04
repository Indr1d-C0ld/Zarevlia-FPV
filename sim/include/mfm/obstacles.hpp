// Ostacoli del mondo per gli urti del drone: primitive analitiche (scatola orientata, cilindro, cono) con la distanza
// con segno dalla superficie. Il simulatore non sa nulla della scena: chi lo usa (Unreal, le prove) passa a ogni passo
// gli ostacoli vicini al drone.
#pragma once
#include "mfm/math.hpp"
#include <vector>

namespace mfm {

enum class ObstacleShape { Box, Cylinder, Cone };

// Rigido: muri, tronchi, ponti, pali; il drone rimbalza e si danneggia come contro il suolo.
// Fogliame: chiome degli alberi; non ferma come un muro, ma frena molto e scheggia le eliche sui rami.
enum class ObstacleMaterial { Rigid, Foliage };

struct Obstacle {
    ObstacleShape shape = ObstacleShape::Box;
    ObstacleMaterial material = ObstacleMaterial::Rigid;
    Vec3 center;          // m, mondo
    Quat orientation;     // l'asse z locale è l'asse di cilindri e coni (punta del cono verso +z)
    Vec3 halfExtents;     // scatola: mezze dimensioni; cilindro e cono: (raggio, raggio, mezza altezza)
};

// Distanza con segno dalla superficie (negativa dentro) e, se richiesta, normale verso l'esterno.
double obstacleDistance(const Obstacle& o, const Vec3& p, Vec3* normal = nullptr);

// Raggio della sfera che contiene l'ostacolo (per scartare in fretta quelli lontani).
double obstacleBoundRadius(const Obstacle& o);

}  // namespace mfm
