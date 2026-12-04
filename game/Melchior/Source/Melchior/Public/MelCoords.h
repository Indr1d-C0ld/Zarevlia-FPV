// Conversione fra il simulatore (metri; mondo x avanti/est, y sinistra/nord, z su: destrorso) e Unreal (centimetri;
// X avanti, Y destra, Z su: sinistrorso). Si ribalta l'asse y.
#pragma once
#include "CoreMinimal.h"
#include "mfm/math.hpp"

namespace MelCoords
{
	inline FVector ToUnreal(const mfm::Vec3& v) { return FVector(v.x * 100.0, -v.y * 100.0, v.z * 100.0); }
	inline mfm::Vec3 FromUnreal(const FVector& v) { return mfm::Vec3{v.X / 100.0, -v.Y / 100.0, v.Z / 100.0}; }
	// Rotazione: la riflessione y → −y trasforma (w, x, y, z) in (w, −x, y, −z).
	inline FQuat ToUnreal(const mfm::Quat& q) { return FQuat(-q.x, q.y, -q.z, q.w); }
	inline mfm::Quat FromUnreal(const FQuat& q) { return mfm::Quat{q.W, -q.X, q.Y, -q.Z}; }
}
