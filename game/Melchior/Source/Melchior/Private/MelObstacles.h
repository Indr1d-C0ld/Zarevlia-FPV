// Ostacoli vicini al drone per il simulatore: le istanze di alberi, edifici e ponti (componenti istanziati della mappa)
// convertite in primitive analitiche (mfm/obstacles.hpp). Le forme di base del motore misurano 1 m con l'origine al
// centro: cubo → scatola, cilindro → cilindro, cono → cono (punta in alto); le chiome sono fogliame.
#pragma once
#include "CoreMinimal.h"
#include "mfm/obstacles.hpp"
#include <vector>

class UInstancedStaticMeshComponent;

class FMelObstacleGather
{
public:
	// Raccoglie gli ostacoli entro RadiusM dal punto (cm, Unreal). TimeS: tempo di gioco, per rileggere l'elenco dei
	// componenti caricati una volta al secondo (World Partition carica e scarica le celle).
	void Gather(UWorld* World, const FVector& CenterCm, double RadiusM, double TimeS);
	std::vector<mfm::Obstacle> Obstacles;
	int32 Components() const { return Comps.Num(); }

private:
	TArray<TWeakObjectPtr<UInstancedStaticMeshComponent>> Comps;
	double LastScanS = -1e9;
};
