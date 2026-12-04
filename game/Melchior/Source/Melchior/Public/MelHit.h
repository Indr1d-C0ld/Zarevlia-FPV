// Referto di un colpo per lo schermo (design/13): il bersaglio a parti, la traiettoria e le conseguenze, come li ha
// calcolati mel::hit. Coordinate nel riferimento del bersaglio, in metri: x verso il muso, y a sinistra, z in su.
#pragma once
#include "CoreMinimal.h"

// Uno scoppio da far sentire: dove, quanto grande (1 = il carico leggero), di che tipo (0 scoppio, 1 vampata, 2 crollo).
struct FMelBlast
{
	FVector Pos = FVector::ZeroVector;
	float Size = 1.f;
	int32 Kind = 0;
};

struct FMelHitPartView
{
	FString Name;
	FVector Center = FVector::ZeroVector, Half = FVector::ZeroVector;
	int32 State = 0;          // 0 intatta, 1 danneggiata, 2 fuori uso (dopo il colpo)
	bool bInternal = false;
	int32 StepOrder = -1;     // posizione nella sequenza del colpo (−1 = non toccata)
	int32 StepKind = -1;      // 0 superata, 1 fermato, 2 deviato, 3 effetto d'area
	float Left = 1.f;         // frazione dei punti struttura rimasti dopo il colpo
	int32 Protection = 1;
};

struct FMelHitView
{
	bool bValid = false;
	FString Title;            // modello e lato
	FString Outcome;          // esito in una parola
	int32 OutcomeLevel = 0;   // 0 mancato o illeso, 1 danneggiato, 2 immobilizzato o fuori servizio, 3 neutralizzato
	char Side = 'K';
	FVector Size = FVector::ZeroVector;      // ingombro del modello (l, w, h)
	FVector Origin = FVector::ZeroVector, Entry = FVector::ZeroVector, Stop = FVector::ZeroVector;
	bool bDirect = false, bFire = false;
	float StructureLeft = 1.f;
	TArray<FMelHitPartView> Parts;
	TArray<FString> Lines;
	int32 Steps = 0;
	// Per le statistiche: che cosa ha provocato questo colpo.
	int32 PartsDown = 0;          // campate di muro o di tetto appena cadute (strutture)
	bool bCollapsedNow = false, bFireNow = false, bConvoyStruck = false, bConvoyLost = false;
	bool bEwOut = false;          // un apparato elettronico avversario messo fuori servizio
	TArray<int32> StepParts;                 // parte di ogni passo, nell'ordine delle prime righe del referto
	TArray<FVector> Edges;                   // profilo del modello: spigoli vivi, due punti per segmento (m)
	FVector Center = FVector::ZeroVector;    // centro dell'ingombro
	float ImpactSpeed = 0.f, ImpactAngleDeg = 0.f;   // m/s; gradi dalla verticale
	double RealTime = 0.0;    // quando è stato calcolato (secondi reali), per l'animazione
};
