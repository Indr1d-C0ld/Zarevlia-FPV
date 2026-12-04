#include "MelWorldSubsystem.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/SkyLight.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "mel/world/near.hpp"
#include "mel/world/hit.hpp"
#include "mel/world/missions.hpp"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Misc/FileHelper.h"
#include "Camera/CameraActor.h"
#include "MelStatsSubsystem.h"
#include "MelProfileSubsystem.h"
#include "Engine/GameInstance.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/PlayerController.h"
#include "Components/PointLightComponent.h"
#include "Camera/PlayerCameraManager.h"

// Stato del calcolo del colpo: modelli a parti, bersagli posati in questo fotogramma, danni accumulati per bersaglio.
struct FMelHitModel { mel::hit::Target Target; FVector Size = FVector::ZeroVector, Center = FVector::ZeroVector; TArray<FVector> Edges; TArray<bool> Piece; bool bRest = false; };
// Un bersaglio colpito disegnato a pezzi: un componente per parte (Part −1 = il resto del modello), fumo e fiamme.
struct FMelHitVisual
{
	TArray<UStaticMeshComponent*> Comps, Smoke, Flame;   // posseduti da NearActor
	TArray<int32> Part, State;
	int32 Seen = 0;
	bool bBroken = false, bFlashed = false;
};
struct FMelHitPlaced { FTransform Xf; FString Model; char Side = 'K'; };
struct FMelHitDamage { mel::hit::Target Target; int32 Level = 0, Count = 0; FTransform Frozen; };
// Particelle degli effetti: quadrati rivolti alla telecamera con la texture dello sbuffo (M_Particella). Ogni
// particella ha velocità, galleggiamento e attrito propri; opacità, calore e polvere vanno al materiale per istanza.
struct FMelParticle
{
	FVector Pos = FVector::ZeroVector, Vel = FVector::ZeroVector;   // cm, cm/s
	float Age = 0.f, Life = 1.f, Size0 = 100.f, Size1 = 100.f;      // s, cm
	float Alpha = 1.f, Heat0 = 0.f, HeatLife = 0.f, Dust = 0.f;     // il calore cala a zero in HeatLife secondi
	float Gravity = 0.f, Drag = 0.f, Wind = 0.f, Roll = 0.f, Spin = 0.f;
	bool bGround = false;                                           // bruciatura: quadrato steso a terra, fermo
};
// Edifici: il modello a parti di un tipo, e un edificio della mappa che è stato colpito (posa, danni, variante mostrata).
struct FMelBuildingModel { mel::hit::Target Target; FVector Size = FVector::ZeroVector, Center = FVector::ZeroVector; TArray<FVector> Edges; TArray<bool> Piece; bool bProtected = false, bDamaged = false, bCollapsed = false, bRest = false, bPieces = false; };
struct FMelStruck
{
	FString Base;
	FTransform Xf;                 // posa dell'istanza nella mappa, scala compresa
	mel::hit::Target Target;       // parti in metri veri (già scalate)
	int32 Level = 0, Shown = 0, Count = 0;   // 0 intatto, 2 danneggiato, 3 crollato
	TWeakObjectPtr<UInstancedStaticMeshComponent> Source;
	int32 SourceIndex = -1;
	bool bRestore = false;         // ripreso dal salvataggio: l'istanza della mappa va ancora ritrovata
	TArray<UStaticMeshComponent*> Pieces;   // l'edificio a pezzi (posseduti da NearActor): uno per parte esterna, più resto e interni
	TArray<int32> PiecePart;       // parte del pezzo; −1 resto, −2 interni
	TArray<bool> PieceScorched;    // il pezzo è già annerito (parte sotto il 55 % dei suoi punti)
	bool bPiecesMade = false;
};
struct FMelEmitter { FVector Pos = FVector::ZeroVector; float Left = 0.f, FlameAcc = 0.f, SmokeAcc = 0.f, EmberAcc = 0.f; bool bFlames = true; uint64 Key = 0; };
// Detrito: un cubetto scuro che vola in parabola, rimbalza, rotola e resta a terra per un po'.
struct FMelDebris { FVector Pos, Vel; FRotator Rot, Spin; float Size = 20.f, Age = 0.f, GroundZ = 0.f; bool bRest = false; };
// Onda d'urto a terra: un anello che si allarga in mezzo secondo e svanisce.
struct FMelRing { FVector Pos; float Age = 0.f, Life = 0.5f, R0 = 100.f, R1 = 1400.f, Alpha = 0.7f, Dust = 0.6f; };
// Relitto: un mezzo di un convoglio messo fuori gioco, rimasto sulla strada mentre la colonna è ripartita. I suoi danni
// stanno in Damaged con la stessa chiave (fonte 0x40, che la zona vicina non usa).
struct FMelWreck { FString Model; char Side = 'K'; };
struct FMelHitState
{
	TMap<uint64, FMelWreck> Wrecks;
	TArray<uint64> PendingWrecks;
	int32 WreckSeq = 0;
	bool bDamageLoaded = false;
	static uint64 WreckKey(int32 Seq) { return (0x40ull << 56) | (static_cast<uint64>(Seq) << 16); }
	static constexpr int32 kPool = 900;
	TArray<FMelParticle> Particles;
	TArray<FMelEmitter> Emitters;
	UInstancedStaticMeshComponent* FxMesh = nullptr;    // posseduti da NearActor
	UInstancedStaticMeshComponent* FxGround = nullptr;
	UInstancedStaticMeshComponent* FxRing = nullptr;
	UInstancedStaticMeshComponent* FxDebris = nullptr;
	static constexpr int32 kDebris = 160, kRings = 12;
	TArray<FMelDebris> Debris;
	TArray<FMelRing> Rings;
	TArray<FMelBlast> Blasts;
	UPointLightComponent* FlashLight = nullptr;
	float FlashLeft = 0.f;
	int32 GroundCount = 0;
	FRandomStream Rng{20261203};
	TMap<FString, FMelHitModel> Models;
	TMap<uint64, FMelHitPlaced> Placed;
	TMap<uint64, FMelHitDamage> Damaged;
	TSet<int32> ActorsOut;
	TMap<uint64, FMelHitVisual> Visuals;
	TMap<FString, FMelBuildingModel> Buildings;
	TArray<FMelStruck> Struck;
	UInstancedStaticMeshComponent* Rubble = nullptr;            // macerie ai piedi delle parti cadute, posseduto da NearActor
	TMap<FName, UInstancedStaticMeshComponent*> StruckComps;   // varianti danneggiate e crollate, posseduti da NearActor
};
#include "mel/world/world.hpp"
#include "Misc/FileHelper.h"
#include "mfm/ew.hpp"
#include "mfm/radio_path.hpp"
#include "mfm/wind.hpp"

DEFINE_LOG_CATEGORY_STATIC(LogMelWorld, Display, All);

// Luce dell'ambiente 0–1 per le particelle (non illuminate dal motore): la aggiorna il cielo, la leggono gli effetti.
static float GMelAmbient = 1.f;

// Danni e relitti accanto al mondo salvato (danni.sav): una riga per bersaglio colpito, con i punti rimasti parte per
// parte, mezzi ed edifici. I convogli arrivati non ci sono più: i loro danni si lasciano cadere.
static void SaveDamage(const FMelHitState& H, const mel::world::World& World, const FString& Path)
{
	FString Out = FString::Printf(TEXT("SEQ\t%d\n"), H.WreckSeq);
	for (int32 Id : H.ActorsOut) Out += FString::Printf(TEXT("ATTORE\t%d\n"), Id);
	for (const auto& Dp : H.Damaged)
	{
		const uint64 Key = Dp.Key;
		const FMelHitDamage& D = Dp.Value;
		const int32 Src = static_cast<int32>(Key >> 56);
		if (Src == 0xFE || D.Count == 0) continue;   // bersaglio di prova
		if (Src == static_cast<int32>(mel::world::NearSource::Convoglio) && !World.logistics().findConvoy(mel::world::NearZone::keyId(Key))) continue;
		const FMelWreck* Wk = H.Wrecks.Find(Key);
		const FVector L = D.Frozen.GetLocation();
		const FQuat Q = D.Frozen.GetRotation();
		Out += FString::Printf(TEXT("DANNO\t%llu\t%d\t%d\t%s\t%c\t%.2f\t%.2f\t%.2f\t%.6f\t%.6f\t%.6f\t%.6f\t%d\t%d\t%d"), Key, D.Level, D.Count, UTF8_TO_TCHAR(D.Target.model.c_str()),
							   Wk ? static_cast<TCHAR>(Wk->Side) : TEXT('-'), L.X, L.Y, L.Z, Q.X, Q.Y, Q.Z, Q.W, D.Target.burning ? 1 : 0, D.Target.burntOut ? 1 : 0, static_cast<int32>(D.Target.left.size()));
		for (double V : D.Target.left) Out += FString::Printf(TEXT("\t%.3f"), V);
		for (size_t i = 0; i < D.Target.left.size(); ++i) Out += (i < D.Target.alight.size() && D.Target.alight[i]) ? TEXT("\t1") : TEXT("\t0");
		Out += TEXT("\n");
	}
	for (const FMelStruck& St : H.Struck)
	{
		if (St.Count == 0) continue;
		const FVector L = St.Xf.GetLocation(), Sc = St.Xf.GetScale3D();
		const FQuat Q = St.Xf.GetRotation();
		Out += FString::Printf(TEXT("EDIFICIO\t%s\t%.2f\t%.2f\t%.2f\t%.6f\t%.6f\t%.6f\t%.6f\t%.5f\t%.5f\t%.5f\t%d\t%d\t%d"), *St.Base, L.X, L.Y, L.Z, Q.X, Q.Y, Q.Z, Q.W, Sc.X, Sc.Y, Sc.Z, St.Level, St.Count, static_cast<int32>(St.Target.left.size()));
		for (double V : St.Target.left) Out += FString::Printf(TEXT("\t%.3f"), V);
		Out += TEXT("\n");
	}
	FFileHelper::SaveStringToFile(Out, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

// Come va mostrato un edificio colpito: 0 l'istanza intatta della mappa, 1 a pezzi (manca il pezzo di ogni parte fuori
// uso), 2 la variante danneggiata intera (solo se il modello non ha i pezzi), 3 la variante crollata.
static int32 StruckWant(const FMelStruck& St, const FMelBuildingModel& M)
{
	if (St.Level >= 3 && M.bCollapsed) return 3;
	if (M.bPieces && St.Count > 0) return 1;
	return St.Level >= 2 && M.bDamaged ? 2 : 0;
}

// Ridisegna gli edifici colpiti: le varianti crollate (e danneggiate intere) come istanze, gli altri a pezzi.
static void RedrawStruck(FMelHitState& H, AActor* NearActor)
{
	if (!NearActor) return;
	for (FMelStruck& E : H.Struck)
	{
		const FMelBuildingModel* M = H.Buildings.Find(E.Base);
		if (E.Shown == 1 && M && !E.bPiecesMade)
		{
			E.bPiecesMade = true;
			TArray<int32> Wanted;
			for (int32 i = 0; i < M->Piece.Num(); ++i) if (M->Piece[i]) Wanted.Add(i);
			if (M->bRest) Wanted.Add(-1);
			Wanted.Add(-2);
			for (int32 i : Wanted)
			{
				const FString Name = i == -2 ? FString::Printf(TEXT("SM_%s__interni"), *E.Base) : i < 0 ? FString::Printf(TEXT("SM_%s__resto"), *E.Base) : FString::Printf(TEXT("SM_%s__%d"), *E.Base, i);
				UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Modelli/EdificiParti/%s.%s"), *Name, *Name));
				if (!Mesh) continue;
				UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(NearActor);
				C->SetStaticMesh(Mesh);
				C->SetMobility(EComponentMobility::Movable);
				C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				C->ComponentTags.Add(TEXT("MelNonOstacolo"));
				C->SetUsingAbsoluteLocation(true);
				C->SetUsingAbsoluteRotation(true);
				C->SetUsingAbsoluteScale(true);
				C->SetupAttachment(NearActor->GetRootComponent());
				C->RegisterComponent();
				C->SetWorldTransform(E.Xf);
				E.Pieces.Add(C);
				E.PiecePart.Add(i);
				E.PieceScorched.Add(false);
			}
		}
		for (int32 k = 0; k < E.Pieces.Num(); ++k)
		{
			const int32 Pi = E.PiecePart[k];
			const bool bThere = E.Shown == 1 && (Pi < 0 || static_cast<size_t>(Pi) >= E.Target.left.size() || E.Target.left[Pi] > 0);
			E.Pieces[k]->SetVisibility(bThere);
			// Una campata esterna colpita ma ancora in piedi (sotto il 55 % dei suoi punti) si annerisce: muri e tetto
			// prendono il materiale bruciacchiato, la faccia interna resta com'è. Non torna indietro.
			if (bThere && Pi >= 0 && static_cast<size_t>(Pi) < E.Target.left.size() && !E.Target.parts[Pi].internal && !E.PieceScorched[k] && E.Target.left[Pi] < 0.55 * E.Target.parts[Pi].points)
			{
				E.PieceScorched[k] = true;
				if (UMaterialInterface* Soot = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Modelli/Materiali/M_Annerito.M_Annerito")))
				{
					const TArray<FName> Names = E.Pieces[k]->GetMaterialSlotNames();
					for (int32 m = 0; m < Names.Num(); ++m)
						if (!Names[m].ToString().StartsWith(TEXT("Interno"))) E.Pieces[k]->SetMaterial(m, Soot);
				}
			}
		}
	}
	// Macerie: blocchi ai piedi di ogni parte esterna caduta, tanti quanti ne chiede la sua lunghezza. La disposizione
	// dipende solo dall'edificio e dalla parte, quindi alla ripresa torna uguale.
	if (!H.Rubble)
		if (UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
		{
			H.Rubble = NewObject<UInstancedStaticMeshComponent>(NearActor);
			H.Rubble->SetStaticMesh(Cube);
			if (UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Modelli/Materiali/M_Macerie.M_Macerie"))) H.Rubble->SetMaterial(0, Mat);
			H.Rubble->SetMobility(EComponentMobility::Movable);
			H.Rubble->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			H.Rubble->ComponentTags.Add(TEXT("MelNonOstacolo"));
			H.Rubble->SetupAttachment(NearActor->GetRootComponent());
			H.Rubble->RegisterComponent();
		}
	if (H.Rubble)
	{
		TArray<FTransform> Blocks;
		for (const FMelStruck& E : H.Struck)
		{
			if (E.Shown != 1) continue;
			const FTransform Plain(E.Xf.GetRotation(), E.Xf.GetLocation());
			for (size_t i = 0; i < E.Target.parts.size() && i < E.Target.left.size(); ++i)
			{
				const mel::hit::Part& Pt = E.Target.parts[i];
				if (Pt.internal || E.Target.left[i] > 0) continue;
				FRandomStream Rs(static_cast<int32>(GetTypeHash(E.Xf.GetLocation()) * 31u + static_cast<uint32>(i) * 7919u));
				const bool bRoof = Pt.role == mel::hit::Role::Tetto;
				const int32 N = FMath::Clamp(static_cast<int32>(FMath::Max(Pt.half.x, Pt.half.y) * (bRoof ? 3.0 : 5.0)), 5, 26);
				for (int32 k = 0; k < N; ++k)
				{
					// Un muro cade ai suoi piedi e un po' fuori; un tetto cade dentro, sul pavimento.
					const double Spill = bRoof ? 0.0 : 1.4;
					const double X = Pt.center.x + Rs.FRandRange(-1.f, 1.f) * (Pt.half.x + Spill), Y = Pt.center.y + Rs.FRandRange(-1.f, 1.f) * (Pt.half.y + Spill);
					const double Sz = Rs.FRandRange(0.22f, bRoof ? 0.55f : 0.85f);
					Blocks.Add(FTransform(FRotator(Rs.FRandRange(-25.f, 25.f), Rs.FRandRange(0.f, 360.f), Rs.FRandRange(-25.f, 25.f)),
										  Plain.TransformPosition(FVector(X * 100.0, -Y * 100.0, Sz * Rs.FRandRange(10.f, 38.f))), FVector(Sz * Rs.FRandRange(0.7f, 1.5f), Sz, Sz * Rs.FRandRange(0.4f, 0.9f))));
				}
			}
		}
		H.Rubble->ClearInstances();
		if (Blocks.Num() > 0) H.Rubble->AddInstances(Blocks, false, true, false);
	}
	TMap<FName, TArray<FTransform>> Sets;
	for (const FMelStruck& E : H.Struck)
		if (E.Shown >= 2) Sets.FindOrAdd(*FString::Printf(TEXT("SM_%s_%s"), *E.Base, E.Shown == 3 ? TEXT("crollato") : TEXT("danneggiato"))).Add(E.Xf);
	for (auto& Pair : H.StruckComps) if (Pair.Value) Pair.Value->ClearInstances();
	for (auto& Pair : Sets)
	{
		UInstancedStaticMeshComponent*& C = H.StruckComps.FindOrAdd(Pair.Key);
		if (!C)
			if (UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Modelli/Edifici/%s.%s"), *Pair.Key.ToString(), *Pair.Key.ToString())))
			{
				C = NewObject<UInstancedStaticMeshComponent>(NearActor);
				C->SetStaticMesh(Mesh);
				C->SetMobility(EComponentMobility::Movable);
				C->SetCollisionEnabled(ECollisionEnabled::QueryOnly);   // come gli edifici della mappa: il suolo dei mezzi e i tracciati lo vedono
				C->ComponentTags.Add(TEXT("MelEdificioColpito"));
				C->SetupAttachment(NearActor->GetRootComponent());
				C->RegisterComponent();
			}
		if (C) C->AddInstances(Pair.Value, false, true, false);
	}
}

// Edifici ripresi dal salvataggio: si ritrova l'istanza della mappa (stesso modello, stesso posto), la si nasconde se
// l'edificio è sfondato o crollato e si mostra la variante. Restituisce quanti ne ha sistemati.
static int32 RestoreStruck(FMelHitState& H, UWorld* W, AActor* NearActor)
{
	int32 Done = 0;
	for (FMelStruck& St : H.Struck)
	{
		if (!St.bRestore) continue;
		const FMelBuildingModel* M = H.Buildings.Find(St.Base);
		if (!M) { St.bRestore = false; continue; }
		const FString MeshName = FString::Printf(TEXT("SM_%s_intatto"), *St.Base);
		for (TObjectIterator<UInstancedStaticMeshComponent> It; It && St.bRestore; ++It)
		{
			UInstancedStaticMeshComponent* C = *It;
			if (C->GetWorld() != W || !C->GetStaticMesh() || C->GetStaticMesh()->GetName() != MeshName) continue;
			for (int32 Idx : C->GetInstancesOverlappingSphere(St.Xf.GetLocation(), 3000.f, true))
			{
				FTransform Xf;
				if (!C->GetInstanceTransform(Idx, Xf, true) || !Xf.GetLocation().Equals(St.Xf.GetLocation(), 20.0)) continue;
				St.Source = C;
				St.SourceIndex = Idx;
				St.Xf = Xf;
				St.bRestore = false;
				const int32 Want = StruckWant(St, *M);
				if (Want > 0) C->UpdateInstanceTransform(Idx, FTransform(Xf.GetRotation(), Xf.GetLocation() - FVector(0, 0, 5000), FVector(0.0001)), true, true, true);
				St.Shown = Want;
				++Done;
				break;
			}
		}
	}
	if (Done > 0) RedrawStruck(H, NearActor);
	return Done;
}

static int32 LoadDamage(FMelHitState& H, const FString& Path)
{
	TArray<FString> Lines;
	if (!FFileHelper::LoadFileToStringArray(Lines, *Path)) return 0;
	int32 Loaded = 0;
	for (const FString& Line : Lines)
	{
		TArray<FString> F;
		Line.ParseIntoArray(F, TEXT("\t"), false);
		if (F.Num() >= 2 && F[0] == TEXT("SEQ")) H.WreckSeq = FMath::Max(H.WreckSeq, FCString::Atoi(*F[1]));
		else if (F.Num() >= 2 && F[0] == TEXT("ATTORE")) H.ActorsOut.Add(FCString::Atoi(*F[1]));
		else if (F.Num() >= 15 && F[0] == TEXT("EDIFICIO"))
		{
			const FMelBuildingModel* M = H.Buildings.Find(F[1]);
			const int32 N = FCString::Atoi(*F[14]);
			if (!M || N != static_cast<int32>(M->Target.parts.size()) || F.Num() < 15 + N) continue;
			FMelStruck& St = H.Struck.AddDefaulted_GetRef();
			St.Base = F[1];
			const FVector Sc(FCString::Atod(*F[9]), FCString::Atod(*F[10]), FCString::Atod(*F[11]));
			St.Xf = FTransform(FQuat(FCString::Atod(*F[5]), FCString::Atod(*F[6]), FCString::Atod(*F[7]), FCString::Atod(*F[8])).GetNormalized(), FVector(FCString::Atod(*F[2]), FCString::Atod(*F[3]), FCString::Atod(*F[4])), Sc);
			St.Target = M->Target;
			mel::hit::scaleStructure(St.Target, Sc.X, Sc.Y, Sc.Z);
			St.Target.left.clear();
			for (int32 i = 0; i < N; ++i) St.Target.left.push_back(FCString::Atod(*F[15 + i]));
			St.Level = FCString::Atoi(*F[12]);
			St.Count = FCString::Atoi(*F[13]);
			St.bRestore = true;
			++Loaded;
		}
		else if (F.Num() >= 16 && F[0] == TEXT("DANNO"))
		{
			const FMelHitModel* M = H.Models.Find(F[4]);
			const int32 N = FCString::Atoi(*F[15]);
			if (!M || N != static_cast<int32>(M->Target.parts.size()) || F.Num() < 16 + 2 * N) continue;   // il modello è cambiato: il danno si perde
			const uint64 Key = FCString::Strtoui64(*F[1], nullptr, 10);
			FMelHitDamage D;
			D.Target = M->Target;
			D.Level = FCString::Atoi(*F[2]);
			D.Count = FCString::Atoi(*F[3]);
			D.Frozen = FTransform(FQuat(FCString::Atod(*F[9]), FCString::Atod(*F[10]), FCString::Atod(*F[11]), FCString::Atod(*F[12])).GetNormalized(), FVector(FCString::Atod(*F[6]), FCString::Atod(*F[7]), FCString::Atod(*F[8])));
			D.Target.burning = F[13] == TEXT("1");
			D.Target.burntOut = F[14] == TEXT("1");
			D.Target.left.clear();
			for (int32 i = 0; i < N; ++i) D.Target.left.push_back(FCString::Atod(*F[16 + i]));
			if (D.Target.burning || D.Target.burntOut)
			{
				D.Target.alight.clear();
				for (int32 i = 0; i < N; ++i) D.Target.alight.push_back(F[16 + N + i] == TEXT("1"));
			}
			if (F[5] != TEXT("-") && !F[5].IsEmpty()) H.Wrecks.Add(Key, {F[4], static_cast<char>(F[5][0])});
			H.Damaged.Add(Key, MoveTemp(D));
			++Loaded;
		}
	}
	return Loaded;
}

namespace
{
	constexpr double kMoonFraction = 0.002;   // luce della luna rispetto al sole pieno
}

UMelWorldSubsystem::UMelWorldSubsystem() = default;
UMelWorldSubsystem::~UMelWorldSubsystem()
{
	delete Missions;
	delete Near;
	delete Hits;
	delete Wind;
	delete Radio;
	delete MelWorld;
}

bool UMelWorldSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* W = Cast<UWorld>(Outer);
	return W && (W->WorldType == EWorldType::Game || W->WorldType == EWorldType::PIE) && Super::ShouldCreateSubsystem(Outer);
}

// Il mondo si salva nella cartella del profilo in uso (piano M2).
FString UMelWorldSubsystem::SavePath() const
{
	if (SaveDir.IsEmpty())
	{
		const UGameInstance* Gi = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
		if (const UMelProfileSubsystem* Pr = Gi ? Gi->GetSubsystem<UMelProfileSubsystem>() : nullptr) SaveDir = Pr->Dir();
	}
	return FPaths::Combine(SaveDir.IsEmpty() ? FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Mondo")) : SaveDir, TEXT("mondo.sav"));
}

// Opzioni da riga di comando (prove e immagini; con una di queste il mondo parte nuovo e non si salva):
//   -MelMondoNuovo            ignora il salvataggio
//   -MelSeme=<n>              seme del mondo
//   -MelGiorni=<n>            avanza di n giorni dall'inizio della campagna (stagioni)
//   -MelOra=<h>               poi salta fino all'ora locale h (es. 21.5)
// Sempre: -MelScalaTempo=<x>  scala del tempo (predefinita 1).
void UMelWorldSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	const TCHAR* Cmd = FCommandLine::Get();
	int32 Seed = 1;
	double Days = 0.0, Hour = -1.0, Scale = 1.0;
	const bool bSeed = FParse::Value(Cmd, TEXT("MelSeme="), Seed);
	const bool bDays = FParse::Value(Cmd, TEXT("MelGiorni="), Days);
	const bool bHour = FParse::Value(Cmd, TEXT("MelOra="), Hour);
	bPersistent = !(FParse::Param(Cmd, TEXT("MelMondoNuovo")) || bSeed || bDays || bHour);
	// Regolazioni della campagna del profilo (piano M4): seme e scala del tempo, se la riga di comando non dice altro.
	const UMelProfileSubsystem* Camp = InWorld.GetGameInstance() ? InWorld.GetGameInstance()->GetSubsystem<UMelProfileSubsystem>() : nullptr;
	if (bPersistent && Camp) { Seed = Camp->Campaign.Seed; Scale = Camp->Campaign.TimeScale; }
	// Volo libero: stesso seme della campagna, all'ora scelta; il mondo non si legge e non si salva.
	bool bFreeFlight = false;
	if (bPersistent && Camp && Camp->SessionMode == 1)
	{
		bFreeFlight = true;
		bPersistent = false;
		Hour = Camp->Free.LocalHour();
		Scale = 1.0;
	}

	// Dati: nel progetto impacchettato staranno in Content/Mondo; in sviluppo si leggono dal repository.
	FString Data = FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Mondo"));
	if (!FPaths::FileExists(FPaths::Combine(Data, TEXT("nodi.csv"))))
		Data = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("../../world/data")));
	MelWorld = new mel::world::World(static_cast<uint64_t>(FMath::Max(Seed, 1)));
	if (!MelWorld->start(TCHAR_TO_UTF8(*Data)))
	{
		UE_LOG(LogMelWorld, Warning, TEXT("Melchior: dati del mondo non trovati in %s: il mondo resta fermo"), *Data);
		delete MelWorld;
		MelWorld = nullptr;
		return;
	}
	if (bPersistent && MelWorld->load(TCHAR_TO_UTF8(*SavePath())))
	{
		UE_LOG(LogMelWorld, Display, TEXT("Melchior: mondo ripreso dal salvataggio"));
	}
	else if (bPersistent)
	{
		UE_LOG(LogMelWorld, Display, TEXT("Melchior: mondo nuovo con il seme %d della campagna, tempo ×%.0f"), Seed, Scale);
	}
	if (bDays && Days > 0) MelWorld->advanceWorld(Days * 86400.0);
	if ((bHour || bFreeFlight) && Hour >= 0) MelWorld->skipToLocalHour(Hour);
	if (bFreeFlight) UE_LOG(LogMelWorld, Display, TEXT("Melchior: volo libero: mondo dal seme %d alle %.0f, non si salva"), Seed, Hour);
	// -MelSalvaComunque: il mondo portato avanti con -MelGiorni e -MelOra viene salvato all'uscita nel profilo scelto
	// (prove della ripresa di ciò che compare solo dopo giorni di campagna, come i convogli).
	if (!bPersistent && !bFreeFlight && FParse::Param(Cmd, TEXT("MelSalvaComunque")))
	{
		bPersistent = true;
		UE_LOG(LogMelWorld, Display, TEXT("Melchior: prova: questo mondo verrà salvato all'uscita"));
	}
	FParse::Value(Cmd, TEXT("MelScalaTempo="), Scale);
	MelWorld->setTimeScale(Scale);
	const auto& S = MelWorld->weather().state();
	UE_LOG(LogMelWorld, Display, TEXT("Melchior: mondo al %s; %.1f °C, nuvole %.0f %%, vento %.1f m/s, visibilità %.1f km, fango %.2f"),
		   UTF8_TO_TCHAR(MelWorld->calendar().now().text().c_str()), S.temperatureC, S.cloudCover * 100.0, S.windSpeed, S.visibilityM / 1000.0, S.mud);
	FParse::Value(Cmd, TEXT("MelNuvole="), ForceClouds);
	FParse::Value(Cmd, TEXT("MelPioggia="), ForceRain);
	FParse::Value(Cmd, TEXT("MelNeve="), ForceSnow);
	FindSceneActors();
	SetupWeatherVisuals();
	ApplySky(true);
	RefreshWind(true);
	// Quote a bassa risoluzione per lo schermo del terreno nel modello radio.
	{
		TArray<uint8> Raw;
		if (FFileHelper::LoadFileToArray(Raw, *FPaths::Combine(Data, TEXT("quote_50m.bin"))) && Raw.Num() >= 8)
		{
			int32 Head[2];
			FMemory::Memcpy(Head, Raw.GetData(), 8);
			const int64 Cells = static_cast<int64>(Head[0]) * Head[0];
			if (Head[0] > 0 && Head[1] > 0 && Raw.Num() >= 8 + Cells * 3)
			{
				DemN = Head[0];
				DemStep = Head[1];
				DemQ.SetNumUninitialized(Cells);
				DemC.SetNumUninitialized(Cells);
				FMemory::Memcpy(DemQ.GetData(), Raw.GetData() + 8, Cells * 2);
				FMemory::Memcpy(DemC.GetData(), Raw.GetData() + 8 + Cells * 2, Cells);
			}
		}
		if (DemN == 0) UE_LOG(LogMelWorld, Warning, TEXT("Melchior: quote_50m.bin non trovato: il terreno non scherma le onde radio"));
	}
	Radio = new mfm::RadioEnvironment();
	if (DemN > 0) Radio->setPathLossProvider([this](const mfm::Vec3& A, const mfm::Vec3& B, double F) { return PathLossDb(A, B, F); });
	SyncRadio();
	bNearEnabled = !FParse::Param(Cmd, TEXT("MelSenzaVicini"));
	Near = new mel::world::NearZone(*MelWorld);
	// -MelElencaConvogli: dove sono i convogli (per portarci il drone nelle prove).
	if (FParse::Param(Cmd, TEXT("MelElencaConvogli")))
		for (const mel::world::Convoy& Cv : MelWorld->logistics().convoys())
			UE_LOG(LogMelWorld, Display, TEXT("Melchior: convoglio %d (%c, %s, %d mezzi) in (%.0f, %.0f) m di mappa, cioè (%.0f, %.0f) del simulatore"), Cv.id, static_cast<TCHAR>(Cv.side),
				   UTF8_TO_TCHAR(mel::world::convoyStateName(Cv.state)), mel::world::NearZone::columnSize(Cv), Cv.x, Cv.y, Cv.x - 16002.0, Cv.y - 16002.0);
	// -MelElencaFormazioni: dove sono le formazioni (per portarci il drone nelle prove).
	if (FParse::Param(Cmd, TEXT("MelElencaFormazioni")))
		for (const mel::world::Formation& F : MelWorld->factions().formations())
		{
			double Fx = 0, Fy = 0;
			if (F.sector >= 0 && F.sector < MelWorld->front().sectors()) { Fx = MelWorld->front().midX(F.sector); Fy = MelWorld->front().midY(F.sector); }
			else if (F.place >= 0) { Fx = MelWorld->network().places()[static_cast<size_t>(F.place)].x; Fy = MelWorld->network().places()[static_cast<size_t>(F.place)].y; }
			if (F.state == mel::world::FormationState::InMovimento && F.from >= 0)
			{
				// In marcia: partenza, arrivo e quanta strada ha fatto (per portarci il drone nelle prove).
				const bool bToLine = F.next == mel::world::FormationState::InLinea;
				const int Sec = bToLine ? F.sector : F.from, Pl = bToLine ? F.from : F.place;
				if (Sec >= 0 && Sec < MelWorld->front().sectors() && Pl >= 0)
				{
					const auto& P = MelWorld->network().places()[static_cast<size_t>(Pl)];
					const double Prog = FMath::Clamp((MelWorld->calendar().seconds() - F.departed) / FMath::Max(1.0, F.arrival - F.departed), 0.0, 1.0);
					UE_LOG(LogMelWorld, Display, TEXT("Melchior: in marcia %s: %s, al %.0f %% del viaggio fra la località in (%.0f, %.0f) e il settore in (%.0f, %.0f) m di mappa"), UTF8_TO_TCHAR(F.name.c_str()),
						   bToLine ? TEXT("verso la linea") : TEXT("verso le retrovie"), Prog * 100.0, P.x, P.y, MelWorld->front().midX(Sec), MelWorld->front().midY(Sec));
				}
			}
			UE_LOG(LogMelWorld, Display, TEXT("Melchior: formazione %s (%c, %s, %s, forza %.0f %%) attorno a (%.0f, %.0f) m di mappa, cioè (%.0f, %.0f) del simulatore"), UTF8_TO_TCHAR(F.name.c_str()), static_cast<TCHAR>(F.side),
				   UTF8_TO_TCHAR(mel::world::formationTypeName(F.type)), UTF8_TO_TCHAR(mel::world::formationStateName(F.state)), F.strength * 100.0, Fx, Fy, Fx - 16002.0, Fy - 16002.0);
		}
	// Missioni: la base del reparto è il campo droni di Gledninsk.
	GetPlacePosition(TEXT("Gledninsk"), BaseMapX, BaseMapY);
	Missions = new mel::world::Missions(*MelWorld, BaseMapX, BaseMapY, static_cast<uint64_t>(FMath::Max(Seed, 1)));
	if (bPersistent)
	{
		// Con il mondo ripreso dal salvataggio si riprendono anche le missioni (se il file c'è e i loro compiti esistono ancora).
		FString Saved;
		if (FFileHelper::LoadFileToString(Saved, *FPaths::Combine(FPaths::GetPath(SavePath()), TEXT("missioni.sav"))) && Missions->deserialize(TCHAR_TO_UTF8(*Saved)))
			UE_LOG(LogMelWorld, Display, TEXT("Melchior: missioni riprese dal salvataggio: %s"), Missions->current() ? UTF8_TO_TCHAR(Missions->current()->title.c_str()) : TEXT("nessuna in corso"));
	}
	{
		// -MelMissione[=ingaggio]: il comando propone subito una missione (con un ingaggio, se chiesto) e la si accetta.
		// -MelMissioneProva=<s>: dopo s secondi reali tutti i suoi obiettivi risultano compiuti (prova del debriefing).
		FString Kind;
		const bool bWith = FParse::Value(Cmd, TEXT("MelMissione="), Kind);
		if (bWith || FParse::Param(Cmd, TEXT("MelMissione")))
		{
			const bool bOk = (Kind.StartsWith(TEXT("ing")) ? Missions->proposeNow(mel::world::TaskKind::Ingaggio) : Missions->proposeNow()) && Missions->accept();
			UE_LOG(LogMelWorld, Display, TEXT("Melchior: missione proposta e accettata in automatico: %s"), bOk ? UTF8_TO_TCHAR(Missions->current()->title.c_str()) : TEXT("non ancora: il mondo deve fare il primo passo, si riprova in gioco"));
			// A mondo appena caricato il comando non ha ancora un quadro della situazione: si riprova dopo il primo passo.
			MissionAutoAccept = bOk ? 0 : (Kind.StartsWith(TEXT("ing")) ? 2 : 1);
			if (bOk)
				for (const auto& O : Missions->current()->objectives)
					if (const mel::world::Task* T = MelWorld->tasks().find(O.taskId))
						UE_LOG(LogMelWorld, Display, TEXT("Melchior: obiettivo: %s in (%.0f, %.0f) m di mappa, cioè (%.0f, %.0f) del simulatore, raggio %.0f m"), UTF8_TO_TCHAR(O.title.c_str()), T->x, T->y, T->x - 16002.0,
							   T->y - 16002.0, T->radius);
			if (bOk)
				for (const auto& Sec : Missions->current()->brief)
				{
					UE_LOG(LogMelWorld, Display, TEXT("Melchior: briefing: %s"), UTF8_TO_TCHAR(Sec.title.c_str()));
					for (const auto& L : Sec.lines) UE_LOG(LogMelWorld, Display, TEXT("Melchior: briefing:   %s"), UTF8_TO_TCHAR(L.c_str()));
				}
		}
		double After = -1.0;
		if (FParse::Value(Cmd, TEXT("MelMissioneProva="), After)) MissionTestDelay = After;   // il conto parte quando il drone è in gioco
	}
}

void UMelWorldSubsystem::Deinitialize()
{
	UMelProfileSubsystem* Prof = GetWorld() && GetWorld()->GetGameInstance() ? GetWorld()->GetGameInstance()->GetSubsystem<UMelProfileSubsystem>() : nullptr;
	if (Prof && Prof->bSkipWorldSaveOnce)
	{
		Prof->bSkipWorldSaveOnce = false;
		UE_LOG(LogMelWorld, Display, TEXT("Melchior: mondo non salvato: è cominciata una campagna nuova e quella vecchia è già stata messa da parte"));
	}
	else if (MelWorld && bPersistent) SaveWorld();
	// La missione in corso, per le statistiche, finisce con il livello: un'altra campagna o il volo libero ne aprono un'altra.
	if (const UGameInstance* Gi = GetWorld() ? GetWorld()->GetGameInstance() : nullptr)
		if (UMelStatsSubsystem* St = Gi->GetSubsystem<UMelStatsSubsystem>()) St->EndMission();
	Super::Deinitialize();
}

bool UMelWorldSubsystem::SaveWorld()
{
	if (!MelWorld) return false;
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(SavePath()), true);
	const bool bOk = MelWorld->save(TCHAR_TO_UTF8(*SavePath()));
	UE_LOG(LogMelWorld, Display, TEXT("Melchior: mondo %s in %s"), bOk ? TEXT("salvato") : TEXT("NON salvato"), *SavePath());
	// Le missioni accanto al mondo: la missione proposta o in corso e i contatori.
	if (bOk && Missions)
		FFileHelper::SaveStringToFile(UTF8_TO_TCHAR(Missions->serialize().c_str()), *FPaths::Combine(FPaths::GetPath(SavePath()), TEXT("missioni.sav")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	// I danni ai mezzi e i relitti, se sono stati caricati (altrimenti si scriverebbe sopra un file mai letto).
	if (bOk && Hits && Hits->bDamageLoaded) SaveDamage(*Hits, *MelWorld, FPaths::Combine(FPaths::GetPath(SavePath()), TEXT("danni.sav")));
	return bOk;
}

void UMelWorldSubsystem::FindSceneActors()
{
	UWorld* W = GetWorld();
	if (!W) return;
	if (!Sun.IsValid())
		for (TActorIterator<ADirectionalLight> It(W); It; ++It)
		{
			Sun = *It;
			if (UDirectionalLightComponent* C = Cast<UDirectionalLightComponent>(It->GetLightComponent()))
			{
				SunBaseIntensity = C->Intensity;
				SunBaseColor = C->GetLightColor();
				C->SetMobility(EComponentMobility::Movable);
			}
			break;
		}
	if (!SkyLight.IsValid())
		for (TActorIterator<ASkyLight> It(W); It; ++It)
		{
			SkyLight = *It;
			if (It->GetLightComponent()) SkyBaseIntensity = It->GetLightComponent()->Intensity;
			break;
		}
	if (!Fog.IsValid())
		for (TActorIterator<AExponentialHeightFog> It(W); It; ++It) { Fog = *It; break; }
	bSceneFound = Sun.IsValid() && SkyLight.IsValid() && Fog.IsValid();
}

// Sole, luce e foschia dal calendario e dal meteo. Il sole si muove di 0,25° al minuto: basta aggiornare ogni 20 s di
// tempo del mondo (e subito quando il mondo salta).
void UMelWorldSubsystem::ApplySky(bool bForce)
{
	if (!MelWorld) return;
	const double T = MelWorld->calendar().seconds();
	if (!bForce && FMath::Abs(T - LastSkyTime) < 20.0) return;
	LastSkyTime = T;
	const mel::world::SunPosition P = MelWorld->calendar().sun();
	const auto& S = MelWorld->weather().state();
	// Giorno 0–1: da −4° (crepuscolo) a +6°.
	const double Day = FMath::SmoothStep(-4.0, 6.0, P.elevationDeg);
	GMelAmbient = static_cast<float>(FMath::Lerp(0.03, 1.0, Day) * (1.0 - 0.3 * S.cloudCover));
	// Luce diretta: l'atmosfera attenua già da sé il sole basso e ne ricava il colore del cielo, quindi l'intensità
	// non segue l'elevazione; la riducono solo nuvole e nebbia. Resta accesa nel crepuscolo (il cielo ne prende il
	// chiarore) e si spegne fra −3° e −8°. Poi la stessa luce fa da luna: alta a sud, fredda e debolissima, perché
	// la notte sia buia ma leggibile.
	// Con le nuvole volumetriche l'ombra sul suolo la fanno le nuvole stesse: qui resta solo una quota per il velo alto.
	const double Cover = ForceClouds >= 0.0 ? FMath::Clamp(ForceClouds, 0.0, 1.0) : S.cloudCover;
	const double Clear = (1.0 - (CloudMaterial ? 0.35 : 0.75) * Cover) * (1.0 - 0.8 * S.fog);
	if (CloudMaterial)
	{
		// Copertura del materiale del motore: −0,75 cielo sereno, −0,2 nubi sparse, +0,35 coperto.
		CloudMaterial->SetScalarParameterValue(TEXT("Cloud_GlobalCoverage"), static_cast<float>(FMath::Lerp(-0.75, 0.35, Cover)));
		const double Wet = ForceRain >= 0.0 ? ForceRain : S.precipitationMmH;
		CloudMaterial->SetScalarParameterValue(TEXT("StormClouds"), static_cast<float>(FMath::Clamp(Wet / 6.0, 0.0, 1.0)));
	}
	// Guadagno automatico della telecamera FPV (il progetto ha l'esposizione fissa): in stop, cresce al calare del sole.
	{
		const double E = P.elevationDeg;
		ExposureBias = static_cast<float>(E >= 12.0 ? 0.0 : E >= 0.0 ? FMath::Lerp(3.5, 0.0, E / 12.0) : E >= -6.0 ? FMath::Lerp(3.5, 6.0, -E / 6.0)
			: 6.0);
	}
	const double SunOn = FMath::SmoothStep(-8.0, -3.0, P.elevationDeg), MoonOn = 1.0 - FMath::SmoothStep(-12.0, -8.0, P.elevationDeg);
	if (ADirectionalLight* L = Sun.Get())
	{
		// Mappa: x est, y nord; Unreal: X est, Y sud. Azimut da nord in senso orario. La luce guarda via dal sole.
		const bool bMoon = SunOn <= 0.0;
		const double Az = FMath::DegreesToRadians(bMoon ? 170.0 : P.azimuthDeg), El = FMath::DegreesToRadians(bMoon ? 32.0 : P.elevationDeg);
		const FVector ToSun(FMath::Sin(Az) * FMath::Cos(El), -FMath::Cos(Az) * FMath::Cos(El), FMath::Sin(El));
		L->SetActorRotation((-ToSun).Rotation());
		if (ULightComponent* C = L->GetLightComponent())
		{
			C->SetIntensity(SunBaseIntensity * static_cast<float>(bMoon ? kMoonFraction * MoonOn * (1.0 - 0.6 * S.cloudCover) : SunOn * Clear));
			C->SetLightColor(bMoon ? FLinearColor(0.62f, 0.72f, 1.0f) : SunBaseColor);
		}
	}
	if (ASkyLight* K = SkyLight.Get())
		if (USkyLightComponent* C = K->GetLightComponent())
			// Di notte resta un filo di luce (cielo stellato, luna): il suolo non diventa nero pieno.
			C->SetIntensity(SkyBaseIntensity * static_cast<float>(FMath::Lerp(0.04, 1.0, Day) * (1.0 - 0.35 * Cover)));
	if (AExponentialHeightFog* F = Fog.Get())
		if (UExponentialHeightFogComponent* C = F->GetComponent())
		{
			// Dalla visibilità del meteo: 20 km è la foschia estiva della mappa (densità 0,025, da 1,5 km in poi);
			// con nebbia, pioggia e neve la foschia si infittisce e si avvicina.
			const double Vis = FMath::Clamp(S.visibilityM, 80.0, 40000.0);
			C->SetFogDensity(static_cast<float>(FMath::Clamp(0.025 * FMath::Pow(20000.0 / Vis, 0.8), 0.012, 0.6)));
			C->SetStartDistance(static_cast<float>(FMath::Clamp(Vis * 7.5, 0.0, 150000.0)));
			// Il colore aggiunto alla foschia segue la luce che c'è: l'inverso del guadagno della telecamera, così
			// all'orizzonte la fascia di foschia non brucia al crepuscolo e non brilla di notte.
			const float Lum = static_cast<float>(FMath::Pow(2.0, -static_cast<double>(ExposureBias)) * (1.0 - 0.45 * S.cloudCover));
			C->SetFogInscatteringColor(FLinearColor(0.32f * Lum, 0.35f * Lum, 0.4f * Lum));
		}
}

// Il vento del meteo diventa il campo di vento del simulatore (profilo, turbolenza, raffiche). Si ricrea solo quando
// il meteo cambia abbastanza: ricrearlo azzera lo stato della turbolenza.
void UMelWorldSubsystem::RefreshWind(bool bForce)
{
	if (!MelWorld) return;
	const auto& S = MelWorld->weather().state();
	const double DDir = FMath::Abs(FMath::FindDeltaAngleDegrees(WindDirSet, S.windDirectionDeg));
	if (!bForce && Wind && FMath::Abs(S.windSpeed - WindSpeedSet) < 0.3 && DDir < 5.0) return;
	mfm::WindSpec Spec;
	Spec.speedAt6m = S.windSpeed;
	Spec.directionDeg = S.windDirectionDeg;   // stessa convenzione: verso cui soffia, 0 = est (+x), 90 = nord (+y)
	Spec.roughness = 0.1;                     // campi coltivati
	Spec.turbulence = S.turbulence;
	Spec.gustAmplitude = S.gustAmplitude;
	Spec.seed = static_cast<uint32_t>(MelWorld->calendar().seconds()) | 1u;
	delete Wind;
	Wind = new mfm::WindField(Spec);
	WindSpeedSet = S.windSpeed;
	WindDirSet = S.windDirectionDeg;
}

void UMelWorldSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (!MelWorld) return;
	// Menu aperto: il mondo non avanza (il cielo resta com'è).
	if (const UGameInstance* Gi = GetWorld() ? GetWorld()->GetGameInstance() : nullptr)
		if (const UMelProfileSubsystem* Menu = Gi->GetSubsystem<UMelProfileSubsystem>())
			if (Menu->bMenuOpen) { if (!bSceneFound) FindSceneActors(); ApplySky(false); return; }
	const int Steps = MelWorld->advance(DeltaTime);
	if (!bSceneFound) FindSceneActors();
	ApplySky(false);
	if (Steps > 0)
	{
		RefreshWind(false);
		SyncRadio();
	}
	UpdatePrecipitation(DeltaTime);
	// Gli incendi avanzano nel tempo reale, anche per i relitti fuori vista.
	if (Hits)
		for (auto& Dp : Hits->Damaged)
			if (Dp.Value.Target.burning)
			{
				mel::hit::burn(Dp.Value.Target, DeltaTime);
				if (Dp.Value.Target.burntOut) UE_LOG(LogMelWorld, Display, TEXT("Melchior: l'incendio di %s si è spento: non resta nulla da bruciare"), UTF8_TO_TCHAR(Dp.Value.Target.model.c_str()));
			}
	UpdateNearZone(DeltaTime);
	UpdateFx(DeltaTime);
	if (Missions && MelWorld)
	{
		if (MissionTestDelay >= 0 && (DroneX != 0.0 || DroneY != 0.0)) { MissionTestAt = FPlatformTime::Seconds() + MissionTestDelay; MissionTestDelay = -1.0; }
		if (MissionTestAt > 0 && FPlatformTime::Seconds() >= MissionTestAt)
		{
			MissionTestAt = -1.0;
			if (const mel::world::Mission* M = Missions->current())
				for (const auto& O : std::vector<mel::world::MissionObjective>(M->objectives))
					if (const mel::world::Task* T = MelWorld->tasks().find(O.taskId)) MelWorld->reportTask(O.taskId, T->required);
		}
		if (MissionAutoAccept > 0 && MelWorld->tasks().offeredTotal() + MelWorld->tasks().offeredCount() >= 0)
		{
			if (!Missions->current()) { if (MissionAutoAccept == 2) Missions->proposeNow(mel::world::TaskKind::Ingaggio); else Missions->proposeNow(); }
			if (Missions->current() && Missions->current()->state == mel::world::MissionState::Proposta && Missions->accept())
			{
				MissionAutoAccept = 0;
				MissionMarks.Reset();
				UE_LOG(LogMelWorld, Display, TEXT("Melchior: missione proposta e accettata in automatico: %s"), UTF8_TO_TCHAR(Missions->current()->title.c_str()));
			}
		}
		Missions->update();
		if (const mel::world::Mission* Cur = Missions->current())
			if (Cur->state == mel::world::MissionState::Accettata)
				if (UMelStatsSubsystem* St = GetWorld()->GetGameInstance() ? GetWorld()->GetGameInstance()->GetSubsystem<UMelStatsSubsystem>() : nullptr)
				{
					TMap<FString, FString> Ctx;
					Ctx.Add(TEXT("missione"), UTF8_TO_TCHAR(Cur->code.c_str()));
					St->BeginMission(Ctx);   // una volta sola: il sottosistema ignora le chiamate successive
				}
		if (static_cast<int32>(Missions->history().size()) != MissionHistoryCount || (Missions->history().size() == mel::world::Missions::kHistory && !Missions->history().empty() && Missions->history().back().concluded != LastMissionStamp))
		{
			MissionHistoryCount = static_cast<int32>(Missions->history().size());
			if (!Missions->history().empty())
			{
				const mel::world::Mission& Done = Missions->history().back();
				LastMissionStamp = Done.concluded;
				if (Done.debrief.valid)
				{
					// Statistiche: missione compiuta (anche in parte) o fallita, con punteggio e violazioni.
					if (UMelStatsSubsystem* St = GetWorld()->GetGameInstance() ? GetWorld()->GetGameInstance()->GetSubsystem<UMelStatsSubsystem>() : nullptr)
					{
						TMap<FString, double> Num;
						Num.Add(TEXT("punteggio"), Done.debrief.pointsNet);
						Num.Add(TEXT("violazioni"), Done.debrief.violations);
						Num.Add(TEXT("obiettivi_secondari"), FMath::Max(0, Done.debrief.objectivesDone - 1));
						Num.Add(TEXT("perdite"), Done.debrief.losses);
						TMap<FString, FString> Txt;
						Txt.Add(TEXT("giudizio"), UTF8_TO_TCHAR(Done.debrief.gradeName.c_str()));
						const bool bGood = Done.state == mel::world::MissionState::Compiuta || Done.state == mel::world::MissionState::Parziale;
						St->Event(bGood ? TEXT("Mission.Completed") : TEXT("Mission.Failed"), 1.0, Txt, Num);
						St->EndMission();
					}
					MissionConcludedAt = FPlatformTime::Seconds();
					UE_LOG(LogMelWorld, Display, TEXT("Melchior: missione %s conclusa: %s, giudizio %s, %+d punti"), UTF8_TO_TCHAR(Done.code.c_str()), UTF8_TO_TCHAR(mel::world::missionStateName(Done.state)),
						   UTF8_TO_TCHAR(Done.debrief.gradeName.c_str()), Done.debrief.pointsNet);
					for (const auto& R : Done.debrief.remarks) UE_LOG(LogMelWorld, Display, TEXT("Melchior: debriefing:   %s"), UTF8_TO_TCHAR(R.c_str()));
				}
			}
		}
	}
	LogTimer += DeltaTime;
	if (LogTimer >= 30.0 && FParse::Param(FCommandLine::Get(), TEXT("MelFps")))
	{
		LogTimer = 0.0;
		const auto& S = MelWorld->weather().state();
		UE_LOG(LogMelWorld, Display, TEXT("Melchior: %s; sole %.1f°, %.1f °C, vento %.1f m/s, convogli %d, civili in viaggio %d, compiti offerti %d, entità vicine %d"),
			   UTF8_TO_TCHAR(MelWorld->calendar().now().text().c_str()), MelWorld->calendar().sun().elevationDeg, S.temperatureC, S.windSpeed,
			   (int)MelWorld->logistics().convoys().size(), MelWorld->settlements().movingCivilians(), MelWorld->tasks().offeredCount(), NearCount);
	}
}

void UMelWorldSubsystem::SetTimeScale(float Scale) { if (MelWorld) MelWorld->setTimeScale(Scale); }
FString UMelWorldSubsystem::GetDateText() const { return MelWorld ? FString(UTF8_TO_TCHAR(MelWorld->calendar().now().text().c_str())) : FString(); }
float UMelWorldSubsystem::GetLocalHour() const { return MelWorld ? static_cast<float>(MelWorld->calendar().now().hour) : 12.f; }
float UMelWorldSubsystem::GetTemperatureC() const { return MelWorld ? static_cast<float>(MelWorld->weather().state().temperatureC) : 15.f; }
float UMelWorldSubsystem::GetWindSpeed() const { return MelWorld ? static_cast<float>(MelWorld->weather().state().windSpeed) : 0.f; }

// ---------------------------------------------------------------- Guerra elettronica: dal mondo al modello radio

namespace
{
	constexpr double kMapHalf = 16002.0;   // coordinate del simulatore = metri della mappa − 16002

	mfm::Band BandOf(mel::world::Band B)
	{
		switch (B)
		{
		case mel::world::Band::Mhz900: return mfm::Band{860e6, 930e6};
		case mel::world::Band::Ghz24: return mfm::Band{2400e6, 2483.5e6};
		case mel::world::Band::Ghz58: return mfm::Band{5650e6, 5950e6};
		default: return mfm::Band::around(mfm::kGpsL1Hz, 20e6);
		}
	}

	// Il tipo di apparato viene dal catalogo di fantasia del simulatore; banda e potenza dal mondo (livello 1–3).
	mfm::JammerSpec SpecOf(const mel::world::ElectronicActor& A)
	{
		using namespace mfm::ew_presets;
		mfm::JammerSpec S;
		if (A.band == mel::world::Band::Gnss) S = sordakG();
		else if (A.side == 'U') S = A.level >= 3 ? sordakV() : A.level == 2 ? sordakP() : sordakD();
		else S = A.level >= 3 ? dravoR() : A.level == 2 ? ostrelS() : vesskT();
		S.side = A.side == 'U' ? mfm::Side::Union : mfm::Side::Kestria;
		S.name += TCHAR_TO_UTF8(*FString::Printf(TEXT(" #%d"), A.id));
		S.bands = {mfm::JammerBand{BandOf(A.band), 29.0 + 4.0 * A.level}};   // 33, 37, 41 dBm (2, 5, 12 W)
		S.autonomyS = 1e9;   // accensioni e spegnimenti li decide il mondo
		return S;
	}
}

// Allinea il mondo radio agli attori elettronici: disturbatori (posizione, acceso o spento) e goniometri di Kestria.
// La quota di ogni apparato viene dalle quote a bassa risoluzione, le stesse che fanno da schermo alle onde.
void UMelWorldSubsystem::SyncRadio()
{
	if (!MelWorld || !Radio) return;
	const auto& Actors = MelWorld->electronic().actors();
	TArray<int32> Ids;
	for (const auto& A : Actors)
		if (A.kind == mel::world::ActorKind::Disturbatore) Ids.Add(A.id);
	if (Ids != RadioJammerIds)
	{
		RadioJammerIds = Ids;
		Radio->jammers.clear();
		for (const auto& A : Actors)
			if (A.kind == mel::world::ActorKind::Disturbatore)
			{
				mfm::Jammer J;
				J.spec = SpecOf(A);
				Radio->jammers.push_back(J);
			}
	}
	size_t i = 0;
	double BaseX = -1e9, BaseY = -1e9;
	GetPlacePosition(TEXT("Gledninsk"), BaseX, BaseY);
	Radio->dfSensors.clear();
	const auto& Net = MelWorld->network();
	for (const auto& A : Actors)
	{
		double Zg = GroundZ;
		CoarseGround(A.x, A.y, Zg);
		const mfm::Vec3 Pos{A.x - kMapHalf, A.y - kMapHalf, Zg + 2.0};
		if (A.kind == mel::world::ActorKind::Disturbatore)
		{
			mfm::Jammer& J = Radio->jammers[i++];
			J.position = Pos;
			J.enabled = A.active && !A.moving && !(Hits && Hits->ActorsOut.Contains(A.id));   // un disturbatore colpito e fuori servizio tace
			// Coordinamento con il reparto: i disturbatori dell'Unione entro 3 km dal campo droni restano spenti.
			if (A.side == 'U' && FMath::Square(A.x - BaseX) + FMath::Square(A.y - BaseY) < FMath::Square(3000.0)) J.enabled = false;
			// Puntato verso la linea di contatto (gradiente della distanza dal fronte).
			const double Gx = Net.signedFrontDistance(A.x + 50, A.y, A.side) - Net.signedFrontDistance(A.x - 50, A.y, A.side);
			const double Gy = Net.signedFrontDistance(A.x, A.y + 50, A.side) - Net.signedFrontDistance(A.x, A.y - 50, A.side);
			J.yawRad = FMath::Atan2(-Gy, -Gx);
		}
		else if (A.kind == mel::world::ActorKind::Goniometro && A.side == 'K' && A.active && !A.moving && !(Hits && Hits->ActorsOut.Contains(A.id)))
			Radio->dfSensors.push_back(mfm::ew_presets::pelkDF(TCHAR_TO_UTF8(*FString::Printf(TEXT("Pelk #%d"), A.id)), Pos));
	}
}

// ---------------------------------------------------------------- Compiti: avanzamento dal volo

void UMelWorldSubsystem::ReportDrone(double MapX, double MapY, double AltAglM, const FVector& CameraDirMap, double GroundSpeedMs, double GroundZM, double Dt)
{
	DroneX = MapX;
	DroneY = MapY;
	GroundZ = GroundZM;
	if (!MelWorld || Dt <= 0) return;
	using namespace mel::world;
	const bool bFlying = AltAglM > 5.0;
	// In vista: il punto è entro 1,5 km ed entro 40° dall'asse della telecamera.
	auto InView = [&](double X, double Y)
	{
		const FVector To(X - MapX, Y - MapY, -AltAglM);
		const double D = To.Size();
		return bFlying && D < 1500.0 && D > 1.0 && FVector::DotProduct(To / D, CameraDirMap) > 0.766;
	};
	// Copia degli id: riferire l'avanzamento può concludere un compito e cambiare l'elenco.
	// Opzioni di prova per i compiti, attive dopo qualche secondo: al primo istante il mondo non ha ancora fatto un passo.
	static double TestWaitS = 0.0;
	TestWaitS += Dt;
	// -MelAccendiDisturbatore=<id>: accende subito quell'apparato per sei ore.
	static int32 ForceOnId = -1;
	static bool bForceOn = FParse::Value(FCommandLine::Get(), TEXT("MelAccendiDisturbatore="), ForceOnId);
	if (bForceOn && TestWaitS >= 6.0)
	{
		bForceOn = false;
		UE_LOG(LogMelWorld, Display, TEXT("Melchior: apparato %d acceso su richiesta: %s"), ForceOnId, MelWorld->forceEmitterOn(ForceOnId, 6.0) ? TEXT("sì") : TEXT("no"));
	}
	// -MelOffriCompito=<tipo>: il comando offre un compito di quel tipo (3 = ricerca di un disturbatore). L'offerta usa
	// il quadro dell'ultimo passo del mondo: si riprova ogni due secondi, fino a tre minuti.
	static int32 OfferKind = -1;
	static bool bOfferTask = FParse::Value(FCommandLine::Get(), TEXT("MelOffriCompito="), OfferKind);
	static double OfferNextS = 8.0;
	if (bOfferTask && TestWaitS >= OfferNextS)
	{
		const bool bOk = MelWorld->offerTask(static_cast<TaskKind>(OfferKind));
		OfferNextS += 2.0;
		if (bOk || OfferNextS > 180.0)
		{
			bOfferTask = false;
			UE_LOG(LogMelWorld, Display, TEXT("Melchior: compito di tipo %d offerto su richiesta dopo %.0f s: %s"), OfferKind, TestWaitS, bOk ? TEXT("sì") : TEXT("no, il mondo non ha un soggetto adatto"));
		}
	}
	// -MelElencaCompiti: una volta, i compiti offerti o accettati con tipo e posizione (per la ricerca di un disturbatore
	// anche dove sta l'apparato) e i disturbatori avversari con livello e stato.
	static bool bListTasks = FParse::Param(FCommandLine::Get(), TEXT("MelElencaCompiti"));
	if (bListTasks && !bOfferTask && TestWaitS >= 8.0)
	{
		bListTasks = false;
		for (const ElectronicActor& A : MelWorld->electronic().actors())
			if (A.side == 'K' && A.kind == ActorKind::Disturbatore)
				UE_LOG(LogMelWorld, Display, TEXT("Melchior: disturbatore %d in (%.0f, %.0f) del simulatore, livello %d, %s, %s"), A.id, A.x - 16002.0, A.y - 16002.0, A.level, A.active ? TEXT("acceso") : TEXT("spento"),
					   A.detected ? TEXT("già trovato") : TEXT("non trovato"));
		for (const Task& T : MelWorld->tasks().tasks())
		{
			if (T.state != TaskState::Offerto && T.state != TaskState::Accettato) continue;
			const ElectronicActor* A = T.kind == TaskKind::RicercaDisturbatore ? MelWorld->electronic().find(T.subject) : nullptr;
			UE_LOG(LogMelWorld, Display, TEXT("Melchior: compito %d, tipo %d, %s: (%.0f, %.0f) del simulatore, raggio %.0f m%s"), T.id, static_cast<int32>(T.kind), UTF8_TO_TCHAR(T.title.c_str()), T.x - 16002.0, T.y - 16002.0, T.radius,
				   A ? *FString::Printf(TEXT("; apparato in (%.0f, %.0f), %s"), A->x - 16002.0, A->y - 16002.0, A->active ? TEXT("acceso") : TEXT("spento")) : TEXT(""));
		}
	}
	TArray<int32> Ids;
	for (const Task& T : MelWorld->tasks().tasks()) Ids.Add(T.id);
	for (int32 Id : Ids)
	{
		const Task* T = MelWorld->tasks().find(Id);
		if (!T || (T->state != TaskState::Offerto && T->state != TaskState::Accettato)) continue;
		double& P = TaskProgress.FindOrAdd(Id);
		const double Before = P, Dist = FMath::Sqrt(FMath::Square(T->x - MapX) + FMath::Square(T->y - MapY));
		switch (T->kind)
		{
		case TaskKind::Ricognizione:
			// Area coperta: fascia vista dalla telecamera (al più 400 m) × strada percorsa dentro la zona.
			if (bFlying && Dist < T->radius && AltAglM < 400.0) P += FMath::Min(1.7 * AltAglM, 400.0) * GroundSpeedMs * Dt / 1e6;
			break;
		case TaskKind::Sorveglianza:
			if (InView(T->x, T->y)) P += Dt;
			break;
		case TaskKind::Osservazione:
			P = InView(T->x, T->y) ? P + Dt : 0.0;   // inquadratura continua: se si interrompe si riparte
			break;
		case TaskKind::Ingaggio:
			break;   // lo conclude lo sgancio (ReportDrop), non il volo
		case TaskKind::Scorta:
			if (const Convoy* C = MelWorld->logistics().findConvoy(T->subject))
				if (bFlying && FMath::Sqrt(FMath::Square(C->x - MapX) + FMath::Square(C->y - MapY)) < 800.0) P += Dt;
			break;
		case TaskKind::RicercaDisturbatore:
			if (const ElectronicActor* A = MelWorld->electronic().find(T->subject))
			{
				double& Near = CloseTime.FindOrAdd(A->id);
				if (bFlying && A->active && FMath::Sqrt(FMath::Square(A->x - MapX) + FMath::Square(A->y - MapY)) < 500.0) Near += Dt;
				if (Near >= 20.0 && P < 1.0)
				{
					P = 1.0;
					MelWorld->markDetected(A->id);
				}
			}
			break;
		}
		// Statistiche: area ricognita (a blocchi di un ventesimo di chilometro quadrato) e disturbatori trovati.
		if (UMelStatsSubsystem* St = GetWorld()->GetGameInstance() ? GetWorld()->GetGameInstance()->GetSubsystem<UMelStatsSubsystem>() : nullptr)
		{
			if (T->kind == TaskKind::Ricognizione && P > Before)
			{
				static double ReconAccum = 0.0;
				ReconAccum += P - Before;
				if (ReconAccum >= 0.05) { St->Event(TEXT("Recon.AreaSurveyed"), ReconAccum); ReconAccum = 0.0; }
			}
			if (T->kind == TaskKind::RicercaDisturbatore && Before < 1.0 && P >= 1.0)
			{
				TMap<FString, FString> Tx;
				Tx.Add(TEXT("oggetto"), TEXT("disturbatore"));
				St->Event(TEXT("Recon.Spotted"), 1.0, Tx);
			}
		}
		// Un'offerta non accettata avanza solo quando il lavoro è fatto (il giocatore ha agito da sé).
		if (P != Before && (T->state == TaskState::Accettato || P >= T->required))
		{
			const FString Title = UTF8_TO_TCHAR(T->title.c_str());
			const int32 Reward = T->reward;
			const bool bDone = P >= T->required;
			MelWorld->reportTask(Id, P);
			if (bDone) UE_LOG(LogMelWorld, Display, TEXT("Melchior: compito completato: %s (+%d punti)"), *Title, Reward);
		}
	}
	// La stazione localizzata dai goniometri avversari: per ora solo un avviso nel registro (conseguenze in W5).
	if (Radio && !bStationLocated)
		if (const mfm::EmitterTrack* Tr = Radio->track("stazione: comando Ondalink LR"))
			if (Tr->located)
			{
				bStationLocated = true;
				UE_LOG(LogMelWorld, Warning, TEXT("Melchior: la stazione di terra è stata localizzata dai goniometri avversari"));
			}
}

void UMelWorldSubsystem::SelectNextTask()
{
	if (!MelWorld) return;
	const auto& L = MelWorld->tasks().tasks();
	if (L.empty()) { SelectedTaskId = -1; return; }
	size_t i = 0;
	for (; i < L.size(); ++i)
		if (L[i].id == SelectedTaskId) break;
	SelectedTaskId = L[(i + 1) % L.size()].id;
}

bool UMelWorldSubsystem::GetGuideTask(bool bPreferEngage, double& OutMapX, double& OutMapY, double& OutRadius, int32& OutKind, FString& OutTitle) const
{
	if (!MelWorld) return false;
	const mel::world::Task* Pick = nullptr;
	for (const mel::world::Task& T : MelWorld->tasks().tasks())
	{
		if (T.state != mel::world::TaskState::Accettato) continue;
		const bool bEngage = T.kind == mel::world::TaskKind::Ingaggio;
		if (bEngage && !bPreferEngage) continue;   // senza carico un ingaggio non si può più fare
		if (!Pick || (bEngage && Pick->kind != mel::world::TaskKind::Ingaggio)) Pick = &T;
	}
	if (!Pick) return false;
	OutMapX = Pick->x;
	OutMapY = Pick->y;
	OutRadius = Pick->radius;
	OutKind = static_cast<int32>(Pick->kind);
	OutTitle = UTF8_TO_TCHAR(Pick->title.c_str());
	return true;
}

bool UMelWorldSubsystem::GetAcceptedTask(double& OutMapX, double& OutMapY, FString& OutTitle) const
{
	if (!MelWorld) return false;
	for (const mel::world::Task& T : MelWorld->tasks().tasks())
		if (T.state == mel::world::TaskState::Accettato)
		{
			OutMapX = T.x;
			OutMapY = T.y;
			OutTitle = UTF8_TO_TCHAR(T.title.c_str());
			return true;
		}
	return false;
}

double UMelWorldSubsystem::OwnSideDistance(double MapX, double MapY) const { return MelWorld ? MelWorld->network().signedFrontDistance(MapX, MapY, 'U') : 0.0; }

void UMelWorldSubsystem::ReportLoss(const FString& Subject, int32 Points, const FString& Text)
{
	if (MelWorld) MelWorld->reportLoss(TCHAR_TO_UTF8(*Subject), Points, TCHAR_TO_UTF8(*Text));
}

// ---------------------------------------------------------------- Colpo sui bersagli a parti (design/13)

void UMelWorldSubsystem::LoadParts()
{
	if (Hits) return;
	Hits = new FMelHitState;
	FString Text;
	TSharedPtr<FJsonObject> Root;
	const FString Path = FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Modelli"), TEXT("parti_mezzi.json"));
	if (!FFileHelper::LoadFileToString(Text, *Path) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root)
	{
		UE_LOG(LogMelWorld, Warning, TEXT("Melchior: parti dei mezzi non lette da %s"), *Path);
		return;
	}
	auto V = [](const TArray<TSharedPtr<FJsonValue>>& A) { return mel::hit::V3{A[0]->AsNumber(), A[1]->AsNumber(), A[2]->AsNumber()}; };
	for (const auto& Pair : Root->Values)
	{
		const TSharedPtr<FJsonObject> M = Pair.Value->AsObject();
		if (!M) continue;
		FMelHitModel Model;
		Model.Target.model = TCHAR_TO_UTF8(*Pair.Key);
		Model.Target.vehicle = M->GetStringField(TEXT("tipo")) == TEXT("mezzo");
		const auto& Sz = M->GetArrayField(TEXT("ingombro"));
		Model.Size = FVector(Sz[0]->AsNumber(), Sz[1]->AsNumber(), Sz[2]->AsNumber());
		Model.bRest = M->HasField(TEXT("resto")) && M->GetBoolField(TEXT("resto"));
		const auto& Cn = M->GetArrayField(TEXT("centro"));
		Model.Center = FVector(Cn[0]->AsNumber(), Cn[1]->AsNumber(), Model.Size.Z / 2);
		const auto& Sp = M->GetArrayField(TEXT("spigoli"));   // millimetri, sei numeri per segmento
		Model.Edges.Reserve(Sp.Num() / 3);
		for (int32 i = 0; i + 2 < Sp.Num(); i += 3) Model.Edges.Add(FVector(Sp[i]->AsNumber(), Sp[i + 1]->AsNumber(), Sp[i + 2]->AsNumber()) / 1000.0);
		for (const auto& Pv : M->GetArrayField(TEXT("parti")))
		{
			const TSharedPtr<FJsonObject> P = Pv->AsObject();
			mel::hit::Part Part;
			Part.name = TCHAR_TO_UTF8(*P->GetStringField(TEXT("nome")));
			Part.role = mel::hit::roleByName(TCHAR_TO_UTF8(*P->GetStringField(TEXT("ruolo"))));
			Part.protection = P->GetIntegerField(TEXT("protezione"));
			Part.points = P->GetNumberField(TEXT("punti"));
			Part.internal = P->GetBoolField(TEXT("interna"));
			Part.center = V(P->GetArrayField(TEXT("centro")));
			Part.half = V(P->GetArrayField(TEXT("mezze")));
			Model.Target.parts.push_back(Part);
			Model.Piece.Add(P->HasField(TEXT("pezzo")) && P->GetBoolField(TEXT("pezzo")));
		}
		Hits->Models.Add(Pair.Key, MoveTemp(Model));
	}
	// Edifici (tools/models/building_parts.py).
	const FString PathB = FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Modelli"), TEXT("parti_edifici.json"));
	TSharedPtr<FJsonObject> RootB;
	if (FFileHelper::LoadFileToString(Text, *PathB) && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), RootB) && RootB)
		for (const auto& Pair : RootB->Values)
		{
			const TSharedPtr<FJsonObject> M = Pair.Value->AsObject();
			if (!M) continue;
			FMelBuildingModel B;
			B.Target.model = TCHAR_TO_UTF8(*Pair.Key);
			B.Target.vehicle = false;
			B.Target.structure = true;
			const auto& Sz = M->GetArrayField(TEXT("ingombro"));
			const auto& Cn = M->GetArrayField(TEXT("centro"));
			B.Size = FVector(Sz[0]->AsNumber(), Sz[1]->AsNumber(), Sz[2]->AsNumber());
			B.Center = FVector(Cn[0]->AsNumber(), Cn[1]->AsNumber(), M->GetNumberField(TEXT("base")) + B.Size.Z / 2);
			B.bProtected = M->GetBoolField(TEXT("protetto"));
			B.bDamaged = M->GetBoolField(TEXT("danneggiato"));
			B.bCollapsed = M->GetBoolField(TEXT("crollato"));
			B.bRest = M->HasField(TEXT("resto")) && M->GetBoolField(TEXT("resto"));
			B.bPieces = M->HasField(TEXT("pezzi")) && M->GetBoolField(TEXT("pezzi"));
			for (const auto& Pv : M->GetArrayField(TEXT("parti")))
			{
				const TSharedPtr<FJsonObject> P = Pv->AsObject();
				mel::hit::Part Part;
				Part.name = TCHAR_TO_UTF8(*P->GetStringField(TEXT("nome")));
				Part.role = mel::hit::roleByName(TCHAR_TO_UTF8(*P->GetStringField(TEXT("ruolo"))));
				Part.protection = P->GetIntegerField(TEXT("protezione"));
				Part.points = P->GetNumberField(TEXT("punti"));
				Part.internal = P->GetBoolField(TEXT("interna"));
				Part.center = V(P->GetArrayField(TEXT("centro")));
				Part.half = V(P->GetArrayField(TEXT("mezze")));
				B.Target.parts.push_back(Part);
				B.Piece.Add(P->HasField(TEXT("pezzo")) && P->GetBoolField(TEXT("pezzo")));
			}
			const auto& Sp = M->GetArrayField(TEXT("spigoli"));
			for (int32 i = 0; i + 2 < Sp.Num(); i += 3) B.Edges.Add(FVector(Sp[i]->AsNumber(), Sp[i + 1]->AsNumber(), Sp[i + 2]->AsNumber()) / 1000.0);
			Hits->Buildings.Add(Pair.Key, MoveTemp(B));
		}
	UE_LOG(LogMelWorld, Display, TEXT("Melchior: parti di %d modelli di mezzi e di %d tipi di edificio per il calcolo del colpo"), Hits->Models.Num(), Hits->Buildings.Num());
}

// ---------------------------------------------------------------- Effetti: particelle di impatto, fuoco e fumo

void UMelWorldSubsystem::SpawnImpact(const FVector& P, float Scale)
{
	if (!Hits) return;
	FRandomStream& R = Hits->Rng;
	auto Add = [&]() -> FMelParticle& {
		if (Hits->Particles.Num() >= FMelHitState::kPool) Hits->Particles.RemoveAtSwap(0);
		return Hits->Particles.AddDefaulted_GetRef();
	};
	auto Dir = [&](float UpMin) { FVector D = R.VRand(); D.Z = FMath::Abs(D.Z) * (1.f - UpMin) + UpMin; return D.GetSafeNormal(); };
	// Lampo: un attimo, grande e caldissimo.
	{
		FMelParticle& F = Add();
		F.Pos = P + FVector(0, 0, 60);
		F.Life = 0.12f; F.Size0 = 350.f * Scale; F.Size1 = 900.f * Scale; F.Alpha = 1.f; F.Heat0 = 1.f; F.HeatLife = 0.2f;
	}
	// Palla di fuoco: sbuffi caldi che si allargano, salgono e in mezzo secondo diventano fumo scuro.
	for (int32 i = 0; i < 16; ++i)
	{
		FMelParticle& F = Add();
		const FVector D = Dir(0.15f);
		F.Pos = P + D * R.FRandRange(20.f, 110.f) * Scale;
		F.Vel = D * R.FRandRange(250.f, 700.f) * Scale + FVector(0, 0, 220.f);
		F.Life = R.FRandRange(2.2f, 4.5f); F.Size0 = R.FRandRange(90.f, 160.f) * Scale; F.Size1 = R.FRandRange(380.f, 620.f) * Scale;
		F.Alpha = 0.85f; F.Heat0 = 1.f; F.HeatLife = R.FRandRange(0.35f, 0.75f); F.Drag = 2.2f; F.Gravity = -120.f; F.Wind = 0.6f;
		F.Roll = R.FRandRange(0.f, 360.f); F.Spin = R.FRandRange(-40.f, 40.f);
	}
	// Scintille: piccole, veloci, in parabola.
	for (int32 i = 0; i < 46; ++i)
	{
		FMelParticle& F = Add();
		F.Pos = P + FVector(0, 0, 30);
		F.Vel = Dir(0.2f) * R.FRandRange(600.f, 2400.f) * Scale;
		F.Life = R.FRandRange(0.5f, 1.4f); F.Size0 = R.FRandRange(10.f, 22.f); F.Size1 = 4.f; F.Alpha = 1.f; F.Heat0 = 1.f; F.HeatLife = F.Life * 1.3f;
		F.Gravity = 980.f; F.Drag = 0.4f;
	}
	// Schegge e zolle: scure, in parabola, più lente.
	for (int32 i = 0; i < 22; ++i)
	{
		FMelParticle& F = Add();
		F.Pos = P + FVector(0, 0, 20);
		F.Vel = Dir(0.35f) * R.FRandRange(500.f, 1500.f) * Scale;
		F.Life = R.FRandRange(1.0f, 2.2f); F.Size0 = R.FRandRange(14.f, 34.f); F.Size1 = F.Size0; F.Alpha = 1.f; F.Dust = R.FRand() < 0.5f ? 0.6f : 0.f;
		F.Gravity = 980.f; F.Drag = 0.15f; F.Spin = R.FRandRange(-300.f, 300.f);
	}
	// Anello di polvere: basso, che corre in fuori e si posa.
	for (int32 i = 0; i < 20; ++i)
	{
		FMelParticle& F = Add();
		const float A = 2.f * PI * (i + R.FRand()) / 20.f;
		const FVector D(FMath::Cos(A), FMath::Sin(A), 0.f);
		F.Pos = P + D * 80.f * Scale + FVector(0, 0, 40);
		F.Vel = D * R.FRandRange(500.f, 900.f) * Scale + FVector(0, 0, R.FRandRange(20.f, 120.f));
		F.Life = R.FRandRange(2.5f, 5.f); F.Size0 = 110.f * Scale; F.Size1 = R.FRandRange(420.f, 640.f) * Scale; F.Alpha = 0.55f; F.Dust = 1.f; F.Drag = 2.6f; F.Wind = 0.5f;
		F.Roll = R.FRandRange(0.f, 360.f); F.Spin = R.FRandRange(-25.f, 25.f);
	}
	// Terreno sotto il colpo: serve all'onda d'urto e ai detriti.
	FHitResult GroundHit;
	FCollisionQueryParams GroundParams(FName(TEXT("MelFx")), false);
	const float GroundZ = GetWorld()->LineTraceSingleByChannel(GroundHit, P + FVector(0, 0, 500), P - FVector(0, 0, 3000), ECC_Visibility, GroundParams) ? GroundHit.ImpactPoint.Z : P.Z;
	// Onda d'urto a terra: due anelli, uno rapido e chiaro di polvere, uno più lento.
	if (Hits->Rings.Num() < FMelHitState::kRings - 1 && P.Z - GroundZ < 600.f)
	{
		Hits->Rings.Add({FVector(P.X, P.Y, GroundZ + 8.f), 0.f, 0.45f, 120.f * Scale, 1500.f * Scale, 0.75f, 0.7f});
		Hits->Rings.Add({FVector(P.X, P.Y, GroundZ + 10.f), 0.f, 1.1f, 80.f * Scale, 900.f * Scale, 0.45f, 0.9f});
	}
	// Detriti: cubetti scuri in parabola, che rimbalzano e restano a terra.
	for (int32 i = 0; i < 26; ++i)
	{
		if (Hits->Debris.Num() >= FMelHitState::kDebris) Hits->Debris.RemoveAt(0);
		FMelDebris& D = Hits->Debris.AddDefaulted_GetRef();
		D.Pos = P + FVector(R.FRandRange(-60.f, 60.f), R.FRandRange(-60.f, 60.f), R.FRandRange(20.f, 90.f));
		D.Vel = Dir(0.3f) * R.FRandRange(500.f, 1900.f) * Scale;
		D.Rot = FRotator(R.FRandRange(0.f, 360.f), R.FRandRange(0.f, 360.f), R.FRandRange(0.f, 360.f));
		D.Spin = FRotator(R.FRandRange(-500.f, 500.f), R.FRandRange(-500.f, 500.f), R.FRandRange(-500.f, 500.f));
		D.Size = R.FRandRange(7.f, 26.f) * FMath::Sqrt(Scale);
		D.GroundZ = GroundZ;
	}
	// Fumata densa che sale a fungo: il nocciolo scuro, più lento della palla di fuoco.
	for (int32 i = 0; i < 10; ++i)
	{
		FMelParticle& F = Add();
		const FVector D = Dir(0.6f);
		F.Pos = P + D * R.FRandRange(30.f, 90.f) * Scale + FVector(0, 0, 60.f);
		F.Vel = D * R.FRandRange(80.f, 220.f) * Scale + FVector(0, 0, R.FRandRange(260.f, 420.f));
		F.Life = R.FRandRange(6.f, 10.f); F.Size0 = R.FRandRange(150.f, 230.f) * Scale; F.Size1 = R.FRandRange(650.f, 950.f) * Scale;
		F.Alpha = 0.7f; F.Heat0 = 0.6f; F.HeatLife = 0.5f; F.Drag = 0.5f; F.Gravity = -40.f; F.Wind = 0.7f; F.Dust = R.FRandRange(0.f, 0.2f);
		F.Roll = R.FRandRange(0.f, 360.f); F.Spin = R.FRandRange(-20.f, 20.f);
	}
	Hits->Blasts.Add({P, Scale, 0});
	// Colonna di fumo che resta per mezzo minuto dopo il colpo.
	FMelEmitter& Em = Hits->Emitters.AddDefaulted_GetRef();
	Em.Pos = P + FVector(0, 0, 40);
	Em.Left = 30.f;
	Em.bFlames = false;
	// Bruciatura a terra.
	if (Hits->FxGround && Hits->GroundCount < 64)
	{
		FHitResult Hit;
		FCollisionQueryParams Params(FName(TEXT("MelFx")), false);
		const FVector G = GetWorld()->LineTraceSingleByChannel(Hit, P + FVector(0, 0, 500), P - FVector(0, 0, 3000), ECC_Visibility, Params) ? Hit.ImpactPoint : P;
		const int32 Idx = Hits->FxGround->AddInstance(FTransform(FRotator(0.f, R.FRandRange(0.f, 360.f), 0.f), G + FVector(0, 0, 6), FVector(5.5f * Scale)), true);
		Hits->FxGround->SetCustomData(Idx, {0.8f, 0.f, 0.f, GMelAmbient, 0.f}, true);
		++Hits->GroundCount;
	}
	// Bagliore.
	if (Hits->FlashLight)
	{
		Hits->FlashLight->SetWorldLocation(P + FVector(0, 0, 150));
		Hits->FlashLeft = 0.22f;
	}
}

void UMelWorldSubsystem::SpawnFuelFlash(const FVector& P)
{
	// Il serbatoio prende fuoco: una vampata larga e arancione che sale, poi fumo nero.
	if (!Hits) return;
	FRandomStream& R = Hits->Rng;
	for (int32 i = 0; i < 18; ++i)
	{
		if (Hits->Particles.Num() >= FMelHitState::kPool) Hits->Particles.RemoveAtSwap(0);
		FMelParticle& F = Hits->Particles.AddDefaulted_GetRef();
		FVector D = R.VRand();
		D.Z = FMath::Abs(D.Z) * 0.6f + 0.4f;
		F.Pos = P + D * R.FRandRange(20.f, 120.f);
		F.Vel = D * R.FRandRange(200.f, 520.f) + FVector(0, 0, 300.f);
		F.Life = R.FRandRange(2.5f, 5.f); F.Size0 = R.FRandRange(140.f, 220.f); F.Size1 = R.FRandRange(520.f, 820.f);
		F.Alpha = 0.9f; F.Heat0 = 1.f; F.HeatLife = R.FRandRange(0.8f, 1.5f); F.Drag = 1.6f; F.Gravity = -160.f; F.Wind = 0.5f;
		F.Roll = R.FRandRange(0.f, 360.f); F.Spin = R.FRandRange(-40.f, 40.f);
	}
	Hits->Blasts.Add({P, 1.6f, 1});
	if (Hits->FlashLight)
	{
		Hits->FlashLight->SetWorldLocation(P + FVector(0, 0, 200));
		Hits->FlashLeft = 0.5f;
	}
}

void UMelWorldSubsystem::SpawnCollapse(const FVector& P, float Scale)
{
	// Crollo: nessun lampo; un polverone basso e largo che si alza piano, macerie che rotolano, il rombo.
	if (!Hits) return;
	FRandomStream& R = Hits->Rng;
	for (int32 i = 0; i < 46; ++i)
	{
		if (Hits->Particles.Num() >= FMelHitState::kPool) Hits->Particles.RemoveAtSwap(0);
		FMelParticle& F = Hits->Particles.AddDefaulted_GetRef();
		const float A = R.FRandRange(0.f, 2.f * PI);
		const FVector D(FMath::Cos(A), FMath::Sin(A), 0.f);
		F.Pos = P + D * R.FRandRange(0.f, 500.f) * Scale + FVector(0, 0, R.FRandRange(40.f, 300.f));
		F.Vel = D * R.FRandRange(200.f, 700.f) + FVector(0, 0, R.FRandRange(40.f, 260.f));
		F.Life = R.FRandRange(7.f, 14.f); F.Size0 = R.FRandRange(250.f, 400.f) * Scale; F.Size1 = R.FRandRange(900.f, 1500.f) * Scale;
		F.Alpha = 0.6f; F.Dust = R.FRandRange(0.75f, 1.f); F.Drag = 1.2f; F.Wind = 0.6f; F.Gravity = -20.f;
		F.Roll = R.FRandRange(0.f, 360.f); F.Spin = R.FRandRange(-12.f, 12.f);
	}
	FHitResult GroundHit;
	FCollisionQueryParams GroundParams(FName(TEXT("MelFx")), false);
	const float GroundZ = GetWorld()->LineTraceSingleByChannel(GroundHit, P + FVector(0, 0, 3000), P - FVector(0, 0, 6000), ECC_Visibility, GroundParams) ? GroundHit.ImpactPoint.Z : P.Z;
	for (int32 i = 0; i < 40; ++i)
	{
		if (Hits->Debris.Num() >= FMelHitState::kDebris) Hits->Debris.RemoveAt(0);
		FMelDebris& D = Hits->Debris.AddDefaulted_GetRef();
		const float A = R.FRandRange(0.f, 2.f * PI);
		D.Pos = P + FVector(FMath::Cos(A), FMath::Sin(A), 0.f) * R.FRandRange(0.f, 300.f) * Scale + FVector(0, 0, R.FRandRange(100.f, 500.f));
		D.Vel = FVector(FMath::Cos(A), FMath::Sin(A), 0.f) * R.FRandRange(150.f, 700.f) + FVector(0, 0, R.FRandRange(0.f, 300.f));
		D.Rot = FRotator(R.FRandRange(0.f, 360.f), R.FRandRange(0.f, 360.f), 0.f);
		D.Spin = FRotator(R.FRandRange(-300.f, 300.f), R.FRandRange(-300.f, 300.f), R.FRandRange(-300.f, 300.f));
		D.Size = R.FRandRange(20.f, 60.f);
		D.GroundZ = GroundZ;
	}
	if (Hits->Rings.Num() < FMelHitState::kRings) Hits->Rings.Add({FVector(P.X, P.Y, GroundZ + 10.f), 0.f, 2.2f, 300.f * Scale, 2600.f * Scale, 0.5f, 1.f});
	Hits->Blasts.Add({P, 1.5f * Scale, 2});
}

TArray<FMelBlast> UMelWorldSubsystem::TakeBlasts()
{
	TArray<FMelBlast> Out;
	if (Hits) { Out = MoveTemp(Hits->Blasts); Hits->Blasts.Reset(); }
	return Out;
}

float UMelWorldSubsystem::FireLevelAt(const FVector& P) const
{
	// Pieno entro una ventina di metri, poi cala con il quadrato della distanza; oltre 250 m non si sente.
	float Best = 0.f;
	if (Hits)
		for (const FMelEmitter& E : Hits->Emitters)
			if (E.bFlames)
			{
				const float D = static_cast<float>(FVector::Dist(E.Pos, P)) / 100.f;
				if (D < 250.f) Best = FMath::Max(Best, 1.f / (1.f + FMath::Square(D / 22.f)));
			}
	return Best;
}

float UMelWorldSubsystem::EngineLevelAt(const FVector& P, float& OutRpm) const
{
	// Solo i mezzi in marcia (quelli fermi hanno il motore spento). Pieno entro una trentina di metri, poi cala con
	// il quadrato della distanza; oltre 400 m non si sente. Più mezzi si sommano.
	OutRpm = 0.f;
	if (!Near || !Hits) return 0.f;
	float Sum = 0.f, BestD = 1e9f;
	for (const mel::world::NearEntity& E : Near->entities())
	{
		if (!E.moving || E.kind == mel::world::NearKind::Persona) continue;
		const FMelHitPlaced* Pl = Hits->Placed.Find(E.key);
		if (!Pl) continue;
		const float D = static_cast<float>(FVector::Dist(Pl->Xf.GetLocation(), P)) / 100.f;
		if (D > 400.f) continue;
		Sum += 1.f / (1.f + FMath::Square(D / 30.f));
		if (D < BestD) { BestD = D; OutRpm = FMath::Clamp(1100.f + 45.f * static_cast<float>(E.speed), 1100.f, 1900.f); }
	}
	return FMath::Min(Sum, 1.f);
}

void UMelWorldSubsystem::UpdateFx(float Dt)
{
	if (!Hits || !NearActor) return;
	UWorld* W = GetWorld();
	if (!Hits->FxMesh)
	{
		UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
		UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Effetti/M_Particella.M_Particella"));
		if (!Plane || !Mat) return;
		auto Make = [&](int32 Count) {
			UInstancedStaticMeshComponent* C = NewObject<UInstancedStaticMeshComponent>(NearActor);
			C->SetStaticMesh(Plane);
			C->SetMaterial(0, Mat);
			C->SetMobility(EComponentMobility::Movable);
			C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			C->ComponentTags.Add(TEXT("MelNonOstacolo"));
			C->SetCastShadow(false);
			C->NumCustomDataFloats = 5;
			C->SetupAttachment(NearActor->GetRootComponent());
			C->RegisterComponent();
			TArray<FTransform> Zero;
			Zero.Init(FTransform(FQuat::Identity, FVector(0, 0, -100000), FVector(0.0001)), Count);
			if (Count > 0) C->AddInstances(Zero, false, true, false);
			return C;
		};
		Hits->FxMesh = Make(FMelHitState::kPool);
		Hits->FxGround = Make(0);
		// Anelli dell'onda d'urto (stesso piano, texture ad anello) e detriti (cubetti bruciati, che fanno ombra).
		Hits->FxRing = Make(FMelHitState::kRings);
		if (UMaterialInterface* RingMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Effetti/M_Anello.M_Anello"))) Hits->FxRing->SetMaterial(0, RingMat);
		Hits->FxDebris = Make(FMelHitState::kDebris);
		if (UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"))) Hits->FxDebris->SetStaticMesh(Cube);
		if (UMaterialInterface* Burnt = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Modelli/Materiali/M_Bruciato.M_Bruciato"))) Hits->FxDebris->SetMaterial(0, Burnt);
		Hits->FxDebris->SetCastShadow(true);
		Hits->FlashLight = NewObject<UPointLightComponent>(NearActor);
		Hits->FlashLight->SetMobility(EComponentMobility::Movable);
		Hits->FlashLight->SetLightColor(FLinearColor(1.f, 0.44f, 0.13f));
		Hits->FlashLight->SetAttenuationRadius(6000.f);
		Hits->FlashLight->SetIntensity(0.f);
		Hits->FlashLight->SetCastShadows(false);
		Hits->FlashLight->SetupAttachment(NearActor->GetRootComponent());
		Hits->FlashLight->RegisterComponent();
	}
	FVector Wind(0.0);
	if (MelWorld)
	{
		const auto& Ws = MelWorld->weather().state();
		Wind = FVector(Ws.windSpeed * FMath::Cos(FMath::DegreesToRadians(Ws.windDirectionDeg)), -Ws.windSpeed * FMath::Sin(FMath::DegreesToRadians(Ws.windDirectionDeg)), 0.0) * 100.0;
	}
	FRandomStream& R = Hits->Rng;
	auto Add = [&]() -> FMelParticle& {
		if (Hits->Particles.Num() >= FMelHitState::kPool) Hits->Particles.RemoveAtSwap(0);
		return Hits->Particles.AddDefaulted_GetRef();
	};
	// Emettitori: fiamme vive (venti al secondo) e fumo (cinque al secondo; più rado senza fiamme).
	float FireGlow = 0.f;
	FVector FirePos = FVector::ZeroVector;
	for (int32 i = Hits->Emitters.Num() - 1; i >= 0; --i)
	{
		FMelEmitter& E = Hits->Emitters[i];
		E.Left -= Dt;
		if (E.Left <= 0.f) { Hits->Emitters.RemoveAtSwap(i); continue; }
		if (E.bFlames)
		{
			FireGlow = 1.f;
			FirePos = E.Pos;
			for (E.FlameAcc += 22.f * Dt; E.FlameAcc >= 1.f; E.FlameAcc -= 1.f)
			{
				FMelParticle& F = Add();
				F.Pos = E.Pos + FVector(R.FRandRange(-90.f, 90.f), R.FRandRange(-60.f, 60.f), R.FRandRange(-20.f, 30.f));
				F.Vel = FVector(R.FRandRange(-40.f, 40.f), R.FRandRange(-40.f, 40.f), R.FRandRange(180.f, 420.f));
				F.Life = R.FRandRange(0.45f, 0.95f); F.Size0 = R.FRandRange(70.f, 130.f); F.Size1 = R.FRandRange(20.f, 50.f); F.Alpha = 0.9f; F.Heat0 = 1.f; F.HeatLife = F.Life * 1.6f;
				F.Wind = 0.25f; F.Roll = R.FRandRange(0.f, 360.f); F.Spin = R.FRandRange(-90.f, 90.f);
			}
		}
		if (E.bFlames)
			for (E.EmberAcc += 7.f * Dt; E.EmberAcc >= 1.f; E.EmberAcc -= 1.f)
			{
				// Braci: puntini accesi che salgono piano e si spengono, portati dal vento.
				FMelParticle& F = Add();
				F.Pos = E.Pos + FVector(R.FRandRange(-110.f, 110.f), R.FRandRange(-80.f, 80.f), R.FRandRange(0.f, 80.f));
				F.Vel = FVector(R.FRandRange(-90.f, 90.f), R.FRandRange(-90.f, 90.f), R.FRandRange(220.f, 520.f));
				F.Life = R.FRandRange(1.6f, 3.4f); F.Size0 = R.FRandRange(6.f, 12.f); F.Size1 = 3.f; F.Alpha = 1.f; F.Heat0 = 1.f; F.HeatLife = F.Life * 1.2f;
				F.Wind = 0.9f; F.Gravity = -30.f; F.Drag = 0.3f;
			}
		const float Rate = E.bFlames ? 5.f : 2.2f * FMath::Clamp(E.Left / 20.f, 0.15f, 1.f);
		for (E.SmokeAcc += Rate * Dt; E.SmokeAcc >= 1.f; E.SmokeAcc -= 1.f)
		{
			FMelParticle& F = Add();
			F.Pos = E.Pos + FVector(R.FRandRange(-50.f, 50.f), R.FRandRange(-50.f, 50.f), E.bFlames ? 120.f : 20.f);
			F.Vel = FVector(R.FRandRange(-30.f, 30.f), R.FRandRange(-30.f, 30.f), R.FRandRange(170.f, 260.f) * (E.bFlames ? 1.f : 0.6f));
			F.Life = E.bFlames ? R.FRandRange(9.f, 13.f) : R.FRandRange(5.f, 8.f);
			F.Size0 = R.FRandRange(110.f, 170.f); F.Size1 = (E.bFlames ? 1.f : 0.6f) * R.FRandRange(650.f, 950.f); F.Alpha = E.bFlames ? 0.62f : 0.38f;
			F.Wind = 0.85f; F.Drag = 0.1f; F.Roll = R.FRandRange(0.f, 360.f); F.Spin = R.FRandRange(-14.f, 14.f);
			F.Dust = R.FRandRange(0.f, 0.22f);   // sfumature di grigio: il fumo non è tutto dello stesso nero
		}
	}
	// Passo delle particelle e istanze rivolte alla telecamera.
	FRotator CamRot = FRotator::ZeroRotator;
	if (const APlayerController* PC = W->GetFirstPlayerController())
		if (PC->PlayerCameraManager) CamRot = PC->PlayerCameraManager->GetCameraRotation();
	const FVector Fwd = CamRot.Vector(), Right = FRotationMatrix(CamRot).GetScaledAxis(EAxis::Y), Up = FRotationMatrix(CamRot).GetScaledAxis(EAxis::Z);
	TArray<FTransform> Xf;
	Xf.Reserve(FMelHitState::kPool);
	TArray<float> Data;
	Data.Reserve(FMelHitState::kPool * 3);
	for (int32 i = Hits->Particles.Num() - 1; i >= 0; --i)
	{
		FMelParticle& P = Hits->Particles[i];
		P.Age += Dt;
		if (P.Age >= P.Life) { Hits->Particles.RemoveAtSwap(i); continue; }
		P.Vel.Z -= P.Gravity * Dt;
		P.Vel += (Wind * P.Wind - P.Vel * (P.Wind > 0 ? FVector(1, 1, 0) : FVector::ZeroVector)) * FMath::Min(1.f, 0.8f * Dt) * (P.Wind > 0 ? 1.f : 0.f);
		P.Vel *= FMath::Max(0.f, 1.f - P.Drag * Dt);
		P.Pos += P.Vel * Dt;
		P.Roll += P.Spin * Dt;
	}
	// «Lampi attenuati» (impostazioni del profilo): anche la palla di fuoco e il lampo emettono molto meno.
	const UMelProfileSubsystem* Soft = GetWorld()->GetGameInstance() ? GetWorld()->GetGameInstance()->GetSubsystem<UMelProfileSubsystem>() : nullptr;
	const float HeatK = Soft && Soft->Settings.bSoftFlashes ? 0.12f : 1.f;
	for (const FMelParticle& P : Hits->Particles)
	{
		const float K = P.Age / P.Life;
		const float Size = FMath::Lerp(P.Size0, P.Size1, FMath::Sqrt(K)) / 100.f;   // il piano di base è di 1 m
		// Normale del piano (+Z) verso la telecamera, con una rotazione propria attorno all'asse di vista.
		const float Rr = FMath::DegreesToRadians(P.Roll);
		const FVector Xa = Right * FMath::Cos(Rr) + Up * FMath::Sin(Rr);
		Xf.Add(FTransform(FRotationMatrix::MakeFromZX(-Fwd, Xa).ToQuat(), P.Pos, FVector(Size)));
		const float Fade = FMath::Clamp((1.f - K) / 0.45f, 0.f, 1.f) * FMath::Clamp(P.Age / 0.06f, 0.2f, 1.f);
		Data.Add(P.Alpha * Fade);
		Data.Add((P.HeatLife > 0 ? P.Heat0 * FMath::Square(FMath::Clamp(1.f - P.Age / P.HeatLife, 0.f, 1.f)) : 0.f) * HeatK);
		Data.Add(P.Dust);
		// Luce dell'ambiente, e riverbero dei fuochi vicini (incendi entro 14 m, lampo dello scoppio entro 30 m).
		float Glow = 0.f;
		for (const FMelEmitter& Em : Hits->Emitters)
			if (Em.bFlames && Em.Left > 0.f) Glow += FMath::Square(FMath::Clamp(1.f - static_cast<float>(FVector::Dist(Em.Pos, P.Pos)) / 1400.f, 0.f, 1.f));
		if (Hits->FlashLeft > 0.f && Hits->FlashLight)
			Glow += 2.5f * (Hits->FlashLeft / 0.22f) * FMath::Square(FMath::Clamp(1.f - static_cast<float>(FVector::Dist(Hits->FlashLight->GetComponentLocation(), P.Pos)) / 3000.f, 0.f, 1.f));
		Data.Add(GMelAmbient);
		Data.Add(FMath::Min(Glow, 3.f) * (1.f - 0.75f * GMelAmbient));
	}
	const int32 Live = Xf.Num();
	for (int32 i = Live; i < FMelHitState::kPool; ++i) { Xf.Add(FTransform(FQuat::Identity, FVector(0, 0, -100000), FVector(0.0001))); Data.Append({0.f, 0.f, 0.f, 1.f, 0.f}); }
	Hits->FxMesh->BatchUpdateInstancesTransforms(0, Xf, true, false, false);
	for (int32 i = 0; i < FMelHitState::kPool; ++i)
		Hits->FxMesh->SetCustomData(i, MakeArrayView(&Data[i * 5], 5), false);
	Hits->FxMesh->MarkRenderStateDirty();
	// Anelli dell'onda d'urto: stesi a terra, si allargano e svaniscono.
	if (Hits->FxRing)
	{
		TArray<FTransform> Rx;
		TArray<float> Rd;
		for (int32 i = Hits->Rings.Num() - 1; i >= 0; --i)
		{
			Hits->Rings[i].Age += Dt;
			if (Hits->Rings[i].Age >= Hits->Rings[i].Life) Hits->Rings.RemoveAtSwap(i);
		}
		for (int32 i = 0; i < FMelHitState::kRings; ++i)
		{
			if (i < Hits->Rings.Num())
			{
				const FMelRing& Rg = Hits->Rings[i];
				const float K = Rg.Age / Rg.Life, Rad = FMath::Lerp(Rg.R0, Rg.R1, FMath::Sqrt(K));
				Rx.Add(FTransform(FQuat::Identity, Rg.Pos, FVector(Rad * 2.f / 100.f)));
				Rd.Append({Rg.Alpha * FMath::Square(1.f - K), 0.f, Rg.Dust, GMelAmbient, (1.f - K) * (1.f - 0.75f * GMelAmbient)});
			}
			else { Rx.Add(FTransform(FQuat::Identity, FVector(0, 0, -100000), FVector(0.0001))); Rd.Append({0.f, 0.f, 0.f, 1.f, 0.f}); }
		}
		Hits->FxRing->BatchUpdateInstancesTransforms(0, Rx, true, false, false);
		for (int32 i = 0; i < FMelHitState::kRings; ++i) Hits->FxRing->SetCustomData(i, MakeArrayView(&Rd[i * 5], 5), false);
		Hits->FxRing->MarkRenderStateDirty();
	}
	// Detriti: parabola, rimbalzo con perdita, attrito a terra; restano mezzo minuto, poi spariscono.
	if (Hits->FxDebris)
	{
		TArray<FTransform> Dx;
		for (int32 i = Hits->Debris.Num() - 1; i >= 0; --i)
		{
			FMelDebris& D = Hits->Debris[i];
			D.Age += Dt;
			if (D.Age > 35.f) { Hits->Debris.RemoveAtSwap(i); continue; }
			if (D.bRest) continue;
			D.Vel.Z -= 980.f * Dt;
			D.Pos += D.Vel * Dt;
			D.Rot += D.Spin * Dt;
			const float Floor = D.GroundZ + D.Size * 0.5f;
			if (D.Pos.Z < Floor)
			{
				D.Pos.Z = Floor;
				D.Vel = FVector(D.Vel.X * 0.55f, D.Vel.Y * 0.55f, -D.Vel.Z * 0.32f);
				D.Spin = D.Spin * 0.5f;
				if (FMath::Abs(D.Vel.Z) < 60.f && D.Vel.Size2D() < 60.f) { D.bRest = true; D.Vel = FVector::ZeroVector; }
			}
		}
		for (int32 i = 0; i < FMelHitState::kDebris; ++i)
		{
			if (i < Hits->Debris.Num())
			{
				const FMelDebris& D = Hits->Debris[i];
				const float Fade = FMath::Clamp((35.f - D.Age) / 3.f, 0.f, 1.f);
				Dx.Add(FTransform(D.Rot.Quaternion(), D.Pos, FVector(D.Size / 100.f) * FVector(1.f, 0.7f, 0.5f) * FMath::Max(Fade, 0.001f)));
			}
			else Dx.Add(FTransform(FQuat::Identity, FVector(0, 0, -100000), FVector(0.0001)));
		}
		Hits->FxDebris->BatchUpdateInstancesTransforms(0, Dx, true, true, false);
	}
	// Luce: il bagliore dell'impatto, poi quello tremolante dell'incendio più recente.
	if (Hits->FlashLight)
	{
		Hits->FlashLeft = FMath::Max(0.f, Hits->FlashLeft - Dt);
		// Impostazione «lampi attenuati» del profilo: il bagliore dello scoppio a un ottavo.
		const UMelProfileSubsystem* Acc = GetWorld()->GetGameInstance() ? GetWorld()->GetGameInstance()->GetSubsystem<UMelProfileSubsystem>() : nullptr;
		const float FlashK = Acc && Acc->Settings.bSoftFlashes ? 0.125f : 1.f;
		if (Hits->FlashLeft > 0.f) Hits->FlashLight->SetIntensity(400000.f * FlashK * Hits->FlashLeft / 0.22f);
		else if (FireGlow > 0.f)
		{
			const double Now = W->GetTimeSeconds();
			Hits->FlashLight->SetWorldLocation(FirePos + FVector(0, 0, 120));
			Hits->FlashLight->SetIntensity(34000.f * (0.7f + 0.3f * FMath::Sin(Now * 11.0) * FMath::Sin(Now * 7.3)));
		}
		else Hits->FlashLight->SetIntensity(0.f);
	}
}

bool UMelWorldSubsystem::DrawDamaged(uint64 Key, const FString& Model, char Side, const FTransform& Xf)
{
	if (!Hits || !NearActor) return false;
	FMelHitDamage* Dmg = Hits->Damaged.Find(Key);
	const FMelHitModel* M = Hits->Models.Find(Model);
	if (!Dmg || Dmg->Count == 0 || !M) return false;
	FMelHitVisual& Vis = Hits->Visuals.FindOrAdd(Key);
	if (Vis.bBroken) return false;
	auto MakeComp = [&](UStaticMesh* Mesh) {
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(NearActor);
		C->SetStaticMesh(Mesh);
		C->SetMobility(EComponentMobility::Movable);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->ComponentTags.Add(TEXT("MelNonOstacolo"));
		C->SetUsingAbsoluteLocation(true);
		C->SetUsingAbsoluteRotation(true);
		C->SetUsingAbsoluteScale(true);
		C->SetupAttachment(NearActor->GetRootComponent());
		C->RegisterComponent();
		return C;
	};
	if (Vis.Comps.Num() == 0)
	{
		// I pezzi del modello: uno per parte esterna che ha geometria, più il resto (telaio e ciò che non è di nessuna parte).
		TArray<int32> Wanted;
		for (int32 i = 0; i < M->Piece.Num(); ++i) if (M->Piece[i]) Wanted.Add(i);
		if (M->bRest) Wanted.Add(-1);
		for (int32 i : Wanted)
		{
			const FString Name = i < 0 ? FString::Printf(TEXT("SM_%s__resto"), *Model) : FString::Printf(TEXT("SM_%s__%d"), *Model, i);
			UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Modelli/MezziParti/%s.%s"), *Name, *Name));
			if (!Mesh) { Vis.bBroken = true; break; }
			Vis.Comps.Add(MakeComp(Mesh));
			Vis.Part.Add(i);
			Vis.State.Add(-1);
		}
		if (Vis.bBroken || Vis.Comps.Num() == 0)
		{
			for (UStaticMeshComponent* C : Vis.Comps) C->DestroyComponent();
			Vis.Comps.Reset();
			Vis.bBroken = true;
			UE_LOG(LogMelWorld, Warning, TEXT("Melchior: mancano i pezzi di %s: il bersaglio colpito resta intero"), *Model);
			return false;
		}
	}
	Vis.Seen = NearFrame;
	const mel::hit::Target& Tg = Dmg->Target;
	UMaterialInterface* Scorched = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Modelli/Materiali/M_Annerito.M_Annerito"));
	UMaterialInterface* Burnt = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Modelli/Materiali/M_Bruciato.M_Bruciato"));
	UMaterialInterface* Livery = (Side == 'U' || Side == 'K' || Side == 'N')
		? LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("/Game/Modelli/Materiali/M_Carrozzeria_%c.M_Carrozzeria_%c"), Side, Side)) : nullptr;
	double Total = 0, Left = 0;
	int32 Wheels = 0, WheelsOut = 0;
	for (size_t i = 0; i < Tg.parts.size(); ++i)
	{
		Total += Tg.parts[i].points;
		Left += Tg.left[i];
		if (Tg.parts[i].role == mel::hit::Role::Ruote) { ++Wheels; WheelsOut += Tg.left[i] <= 0; }
	}
	// Con le ruote a terra il mezzo si abbassa di qualche centimetro.
	const FTransform Base = FTransform(FVector(0, 0, Wheels > 0 ? -9.0 * WheelsOut / Wheels : 0.0)) * Xf;
	for (int32 k = 0; k < Vis.Comps.Num(); ++k)
	{
		const int32 Pi = Vis.Part[k];
		int32 State;
		// Il fuoco avanza da una parte all'altra (mel::hit::burn): una parte raggiunta è annerita, una consumata è bruciata.
		const bool bFire = Tg.burning || Tg.burntOut;
		if (Pi < 0) State = bFire ? (Total > 0 && Left / Total < 0.45 ? 2 : 1) : (Total > 0 && Left / Total < 0.5 ? 1 : 0);
		else
		{
			State = Tg.left[Pi] <= 0 ? 2 : (Tg.left[Pi] < 0.6 * Tg.parts[Pi].points ? 1 : 0);
			if (bFire && State == 0 && static_cast<size_t>(Pi) < Tg.alight.size() && Tg.alight[Pi]) State = 1;
		}
		UStaticMeshComponent* C = Vis.Comps[k];
		if (State != Vis.State[k])
		{
			Vis.State[k] = State;
			const TArray<FStaticMaterial>& Slots = C->GetStaticMesh()->GetStaticMaterials();
			for (int32 s = 0; s < Slots.Num(); ++s)
			{
				const FString Slot = Slots[s].MaterialSlotName.ToString();
				const bool bSkin = Slot.StartsWith(TEXT("Carrozzeria")) || Slot.StartsWith(TEXT("Telone")) || Slot.StartsWith(TEXT("Mimetico")) || Slot.StartsWith(TEXT("Vetro"));
				C->SetMaterial(s, State == 2 ? Burnt : (State == 1 && bSkin) ? Scorched : (Slot.StartsWith(TEXT("Carrozzeria")) ? Livery : nullptr));
			}
		}
		// Deformazione attorno a un perno della parte, diversa per ruolo; gli angoli sono stabili per bersaglio e parte.
		FTransform Rel = FTransform::Identity;
		if (Pi >= 0 && State > 0)
		{
			const mel::hit::Part& P = Tg.parts[Pi];
			const uint32 Hsh = GetTypeHash(Key) * 31u + static_cast<uint32>(Pi) * 2654435761u;
			const double R1 = ((Hsh >> 4) & 0xff) / 127.5 - 1.0, R2 = ((Hsh >> 14) & 0xff) / 127.5 - 1.0;
			const FVector Centre(P.center.x * 100.0, -P.center.y * 100.0, P.center.z * 100.0), Bottom = Centre - FVector(0, 0, P.half.z * 100.0);
			FVector Pivot = Centre, Scale(1.0), Offset(0.0);
			FRotator Rot(R1 * 2.0, 0.0, R2 * 2.0);
			if (State == 2)
			{
				using mel::hit::Role;
				const bool bSoft = P.protection == 0;
				if (P.role == Role::Ruote) { Pivot = Bottom; Scale = FVector(1.0, 1.08, 0.74); Rot = FRotator(0.0, 0.0, R2 * 3.0); }                 // ruota a terra
				else if (bSoft && P.role == Role::Funzione) { Pivot = Bottom; Rot = FRotator(55.0 + 20.0 * R1, 0.0, 30.0 * R2); }                    // antenna abbattuta
				else if (bSoft) { Pivot = Bottom; Scale = FVector(1.0, 1.0, 0.5); Rot = FRotator(R1 * 3.0, 0.0, R2 * 6.0); }                           // telo afflosciato
				else if (P.role == Role::Abitacolo) { Pivot = Bottom; Scale = FVector(1.0, 1.0, 0.86); Rot = FRotator(R1 * 4.0, 0.0, R2 * 4.0); }     // cabina schiacciata
				else if (P.name.find("palo") != std::string::npos) { Pivot = Bottom; Rot = FRotator(18.0 + 10.0 * R1, 0.0, 14.0 * R2); }               // palo piegato
				else { Rot = FRotator(R1 * 5.0, R2 * 2.0, R2 * 5.0); Offset = FVector(0, 0, -4.0); }
			}
			Rel = FTransform(-Pivot) * FTransform(Rot.Quaternion(), FVector::ZeroVector, Scale) * FTransform(Pivot + Offset);
		}
		C->SetWorldTransform(Rel * Base);
		C->SetVisibility(true);
	}
	// Incendio: fiamme al serbatoio e una colonna di fumo sottovento, fatte di particelle (UpdateFx).
	if (Tg.burning)
	{
		// Emettitore di fiamme e fumo al serbatoio (o al centro), tenuto vivo finché il relitto è nella zona vicina.
		{
			FVector SeatF(M->Center.X * 100.0, -M->Center.Y * 100.0, M->Size.Z * 60.0);
			for (const mel::hit::Part& P : Tg.parts)
				if (P.role == mel::hit::Role::Serbatoio) { SeatF = FVector(P.center.x * 100.0, -P.center.y * 100.0, (P.center.z + P.half.z) * 100.0); break; }
			FMelEmitter* Em = Hits->Emitters.FindByPredicate([&](const FMelEmitter& E) { return E.Key == Key; });
			const bool bNewFire = Em == nullptr;
			if (!Em) { Em = &Hits->Emitters.AddDefaulted_GetRef(); Em->Key = Key; }
			Em->Pos = Base.TransformPosition(SeatF);
			if (bNewFire && !Vis.bFlashed) { Vis.bFlashed = true; SpawnFuelFlash(Em->Pos); }   // la vampata una volta sola, non a ogni ritorno in vista
			Em->Left = 0.5f;
			Em->bFlames = true;
			return true;
		}
	}
	return true;
}

TArray<TPair<FString, FString>> UMelWorldSubsystem::GlobalRows() const
{
	TArray<TPair<FString, FString>> Out;
	if (!MelWorld) return Out;
	auto Add = [&](const TCHAR* K, const FString& V) { Out.Emplace(K, V); };
	Add(TEXT("Data del mondo"), UTF8_TO_TCHAR(MelWorld->calendar().now().text().c_str()));
	Add(TEXT("Giorni di campagna"), FString::Printf(TEXT("%.1f"), MelWorld->calendar().seconds() / 86400.0));
	Add(TEXT("Punteggio del reparto"), FString::FromInt(MelWorld->score()));
	for (char Side : {'U', 'K'})
	{
		const mel::world::SideStats& St = MelWorld->logistics().stats(Side);
		Add(Side == 'U' ? TEXT("Convogli dell'Unione") : TEXT("Convogli di Kestria"),
			FString::Printf(TEXT("%d partiti, %d arrivati, %d persi%s"), St.departed, St.arrived, St.lost, St.arrived > 0 ? *FString::Printf(TEXT(", viaggio medio %.0f min"), St.travelTime / St.arrived / 60.0) : TEXT("")));
		double Sum = 0;
		int32 N = 0, Moving = 0;
		for (const mel::world::Formation& F : MelWorld->factions().formations())
			if (F.side == Side) { Sum += F.strength; ++N; Moving += F.state == mel::world::FormationState::InMovimento; }
		Add(Side == 'U' ? TEXT("Formazioni dell'Unione") : TEXT("Formazioni di Kestria"), FString::Printf(TEXT("%d, forza media %.0f %%, %d in marcia"), N, N > 0 ? 100.0 * Sum / N : 0.0, Moving));
	}
	double MaxShift = 0;
	for (int s = 0; s < MelWorld->front().sectors(); ++s) MaxShift = FMath::Abs(MelWorld->front().displacement(s)) > FMath::Abs(MaxShift) ? MelWorld->front().displacement(s) : MaxShift;
	Add(TEXT("Spostamento massimo del fronte"), FString::Printf(TEXT("%.0f m"), MaxShift));
	int32 Offered = 0, Done = 0;
	for (const mel::world::Task& T : MelWorld->tasks().tasks()) { ++Offered; Done += T.state == mel::world::TaskState::Completato; }
	Add(TEXT("Compiti in elenco"), FString::Printf(TEXT("%d, di cui %d completati"), Offered, Done));
	Add(TEXT("Relitti sulle strade"), FString::FromInt(Hits ? Hits->Wrecks.Num() : 0));
	Add(TEXT("Edifici colpiti"), FString::FromInt(Hits ? Hits->Struck.Num() : 0));
	Add(TEXT("Eventi nel registro del mondo"), FString::FromInt(static_cast<int32>(MelWorld->events().events().size())));
	return Out;
}

double UMelWorldSubsystem::GetAirTempC() const { return MelWorld ? MelWorld->weather().state().temperatureC : 15.0; }

bool UMelWorldSubsystem::NearestConvoyVehicle(const FVector& NearPos, FVector& OutPos) const
{
	if (!Hits) return false;
	double Best = 1e30;
	for (const auto& Pl : Hits->Placed)
	{
		if (mel::world::NearZone::keySource(Pl.Key) != mel::world::NearSource::Convoglio) continue;
		const double D = FVector::DistSquared(Pl.Value.Xf.GetLocation(), NearPos);
		if (D < Best) { Best = D; OutPos = Pl.Value.Xf.GetLocation(); }
	}
	return Best < 1e29;
}

bool UMelWorldSubsystem::SegmentHitsTarget(const FVector& P0, const FVector& P1) const
{
	if (!Hits) return false;
	for (const auto& Pair : Hits->Placed)
	{
		const FMelHitModel* M = Hits->Models.Find(Pair.Value.Model);
		if (!M) continue;
		const FVector La = Pair.Value.Xf.InverseTransformPosition(P0), Lb = Pair.Value.Xf.InverseTransformPosition(P1);
		const FVector A(La.X / 100.0, -La.Y / 100.0, La.Z / 100.0), D = FVector(Lb.X / 100.0, -Lb.Y / 100.0, Lb.Z / 100.0) - A;
		const FVector Half(M->Size.X / 2, M->Size.Y / 2, M->Size.Z / 2), C = M->Center;
		double T0 = 0.0, T1 = 1.0;
		bool bHit = true;
		for (int32 i = 0; i < 3 && bHit; ++i)
		{
			const double Oc = A[i] - C[i], Dc = D[i];
			if (FMath::Abs(Dc) < 1e-9) { bHit = FMath::Abs(Oc) <= Half[i]; continue; }
			double Ta = (-Half[i] - Oc) / Dc, Tb = (Half[i] - Oc) / Dc;
			if (Ta > Tb) Swap(Ta, Tb);
			T0 = FMath::Max(T0, Ta);
			T1 = FMath::Min(T1, Tb);
			bHit = T0 <= T1;
		}
		if (bHit) return true;
	}
	return false;
}

bool UMelWorldSubsystem::ResolveHit(const FVector& P0, const FVector& P1, double SpeedMs, bool bAtGround, FMelHitView& OutView, int32 LoadKind)
{
	if (!Hits) return false;
	const mel::hit::Load Load = LoadKind == 1 ? mel::hit::strikeLoad() : mel::hit::lightLoad();
	// Riferimento del bersaglio: metri, y a sinistra (Unreal ha y a destra).
	auto Local = [](const FTransform& Xf, const FVector& P) { const FVector L = Xf.InverseTransformPosition(P); return FVector(L.X / 100.0, -L.Y / 100.0, L.Z / 100.0); };
	uint64 BestKey = 0;
	double BestT = 1e30;
	bool bFound = false, bThrough = false;
	for (const auto& Pair : Hits->Placed)
	{
		const FMelHitModel* M = Hits->Models.Find(Pair.Value.Model);
		if (!M) continue;
		const FVector A = Local(Pair.Value.Xf, P0), B = Local(Pair.Value.Xf, P1), D = B - A;
		const FVector Half(M->Size.X / 2, M->Size.Y / 2, M->Size.Z / 2), C = M->Center;
		// Tratto contro l'ingombro.
		double T0 = 0.0, T1 = 1.0;
		bool bHit = true;
		for (int32 i = 0; i < 3 && bHit; ++i)
		{
			const double Oc = A[i] - C[i], Dc = D[i];
			if (FMath::Abs(Dc) < 1e-9) { bHit = FMath::Abs(Oc) <= Half[i]; continue; }
			double Ta = (-Half[i] - Oc) / Dc, Tb = (Half[i] - Oc) / Dc;
			if (Ta > Tb) Swap(Ta, Tb);
			T0 = FMath::Max(T0, Ta);
			T1 = FMath::Min(T1, Tb);
			bHit = T0 <= T1;
		}
		if (bHit && (!bThrough || T0 < BestT)) { bThrough = true; bFound = true; BestT = T0; BestKey = Pair.Key; }
		else if (!bThrough && bAtGround)
		{
			// Punto d'arrivo vicino all'ingombro: entro il raggio dell'effetto d'area.
			const FVector Q(FMath::Clamp(B.X, C.X - Half.X, C.X + Half.X), FMath::Clamp(B.Y, C.Y - Half.Y, C.Y + Half.Y), FMath::Clamp(B.Z, 0.0, M->Size.Z));
			const double Dist = (B - Q).Size();
			if (Dist < Load.areaRadius && Dist < BestT) { bFound = true; BestT = Dist; BestKey = Pair.Key; }
		}
	}
	if (!bFound) return ResolveBuildingHit(P0, P1, SpeedMs, bAtGround, OutView, LoadKind);
	const FMelHitPlaced Placed = Hits->Placed[BestKey];
	const FMelHitModel& M = Hits->Models[Placed.Model];
	FMelHitDamage& Dmg = Hits->Damaged.FindOrAdd(BestKey);
	if (Dmg.Target.parts.empty()) Dmg.Target = M.Target;
	const FVector A = Local(Placed.Xf, P0), B = Local(Placed.Xf, P1), Dir = (B - A).GetSafeNormal();
	// L'origine va tenuta fuori dall'ingombro: si arretra lungo la traiettoria.
	const FVector O = A - Dir * 30.0;
	mel::hit::Impact Im;
	Im.origin = {O.X, O.Y, O.Z};
	Im.dir = {Dir.X, Dir.Y, Dir.Z};
	Im.speed = SpeedMs;
	const bool bWasBurning = Dmg.Target.burning || Dmg.Target.burntOut;
	bool bConvoyStruck = false, bConvoyLost = false;
	const mel::hit::Report R = mel::hit::resolve(Dmg.Target, Load, Im, BestKey * 1000003ull + static_cast<uint64>(++Dmg.Count), 0.0);
	const int32 Level = R.outcome == mel::hit::Outcome::Neutralizzato ? 3 : (R.outcome == mel::hit::Outcome::Immobilizzato || R.outcome == mel::hit::Outcome::SenzaFunzione) ? 2
						: R.outcome == mel::hit::Outcome::Danneggiato ? 1 : 0;
	if (Level >= 2 && Dmg.Level < 2) Dmg.Frozen = Placed.Xf;
	// Reazioni (design/15): i mezzi vicini si disperdono; un mezzo di una formazione messo fuori gioco la logora.
	{
		const FVector Wp = Placed.Xf.GetLocation();
		if (Near) Near->alarm(Wp.X / 100.0 + kMapHalf, kMapHalf - Wp.Y / 100.0, 700.0);
		if (Level > Dmg.Level && Level >= 2 && MelWorld && mel::world::NearZone::keySource(BestKey) == mel::world::NearSource::Formazione)
			MelWorld->attritFormation(mel::world::NearZone::keyId(BestKey), Level >= 3 && Dmg.Level < 2 ? 0.06 : 0.03);
	}
	// Un mezzo di un convoglio messo fuori gioco: il convoglio perde quel posto e la sua parte di carico, si ferma a
	// riordinarsi e riparte; il mezzo resta sulla strada come relitto (dal prossimo fotogramma).
	if (Level >= 2 && Dmg.Level < 2 && MelWorld && mel::world::NearZone::keySource(BestKey) == mel::world::NearSource::Convoglio)
		if (const mel::world::Convoy* Cv = MelWorld->logistics().findConvoy(mel::world::NearZone::keyId(BestKey)))
		{
			MelWorld->strikeConvoy(Cv->id, mel::world::NearZone::keyIndex(BestKey), mel::world::NearZone::columnSize(*Cv), mel::world::NearZone::columnTankers(*Cv));
			Hits->PendingWrecks.AddUnique(BestKey);
			bConvoyStruck = true;
			bConvoyLost = MelWorld->logistics().findConvoy(mel::world::NearZone::keyId(BestKey)) == nullptr;
		}
	Dmg.Level = FMath::Max(Dmg.Level, Level);
	// Un apparato elettronico fuori servizio smette di disturbare o di ascoltare.
	const bool bEwOut = R.functionLost && mel::world::NearZone::keySource(BestKey) == mel::world::NearSource::Attore && !Hits->ActorsOut.Contains(mel::world::NearZone::keyId(BestKey));
	if (R.functionLost && mel::world::NearZone::keySource(BestKey) == mel::world::NearSource::Attore) Hits->ActorsOut.Add(mel::world::NearZone::keyId(BestKey));

	FMelHitView V;
	V.bValid = true;
	V.bFireNow = R.fire && !bWasBurning;
	V.bConvoyStruck = bConvoyStruck;
	V.bConvoyLost = bConvoyLost;
	V.bEwOut = bEwOut;
	V.Side = Placed.Side;
	static const TCHAR* SideNames[] = {TEXT("Kestria"), TEXT("Unione"), TEXT("osservatori MOI"), TEXT("civile")};
	V.Title = FString::Printf(TEXT("%s (%s)"), *Placed.Model.Replace(TEXT("_"), TEXT(" ")).ToUpper(), SideNames[Placed.Side == 'K' ? 0 : Placed.Side == 'U' ? 1 : Placed.Side == 'N' ? 2 : 3]);
	V.Outcome = FString(UTF8_TO_TCHAR(mel::hit::outcomeName(R.outcome))).ToUpper();
	V.OutcomeLevel = Level;
	V.Size = M.Size;
	V.Center = M.Center;
	V.Edges = M.Edges;
	V.ImpactSpeed = static_cast<float>(SpeedMs);
	V.ImpactAngleDeg = static_cast<float>(FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(-Dir.Z, -1.0, 1.0))));
	for (const mel::hit::Step& St : R.steps) V.StepParts.Add(St.part);
	V.Origin = FVector(R.direct ? R.entry.x - Dir.X * 6.0 : R.stop.x - Dir.X * 6.0, R.direct ? R.entry.y - Dir.Y * 6.0 : R.stop.y - Dir.Y * 6.0, R.direct ? R.entry.z - Dir.Z * 6.0 : R.stop.z - Dir.Z * 6.0);
	V.Entry = FVector(R.entry.x, R.entry.y, R.entry.z);
	V.Stop = FVector(R.stop.x, R.stop.y, R.stop.z);
	V.bDirect = R.direct;
	V.bFire = R.fire;
	V.StructureLeft = static_cast<float>(R.structureLeft);
	V.Steps = static_cast<int32>(R.steps.size());
	for (size_t i = 0; i < Dmg.Target.parts.size(); ++i)
	{
		const mel::hit::Part& P = Dmg.Target.parts[i];
		FMelHitPartView Pv;
		Pv.Name = UTF8_TO_TCHAR(P.name.c_str());
		Pv.Center = FVector(P.center.x, P.center.y, P.center.z);
		Pv.Half = FVector(P.half.x, P.half.y, P.half.z);
		Pv.bInternal = P.internal;
		Pv.State = Dmg.Target.left[i] <= 0 ? 2 : (Dmg.Target.left[i] < 0.6 * P.points ? 1 : 0);
		Pv.Left = static_cast<float>(Dmg.Target.left[i] / FMath::Max(P.points, 1.0));
		Pv.Protection = P.protection;
		for (int32 s = 0; s < V.Steps; ++s)
			if (R.steps[s].part == static_cast<int>(i) && Pv.StepOrder < 0) { Pv.StepOrder = s; Pv.StepKind = static_cast<int32>(R.steps[s].kind); }
		V.Parts.Add(Pv);
	}
	for (const std::string& L : R.lines) V.Lines.Add(UTF8_TO_TCHAR(L.c_str()));
	V.RealTime = FPlatformTime::Seconds();
	LastHit = V;
	OutView = V;
	SpawnImpact(Placed.Xf.TransformPosition(FVector(R.stop.x * 100.0, -R.stop.y * 100.0, R.stop.z * 100.0)), 1.f);
	UE_LOG(LogMelWorld, Display, TEXT("Melchior: colpo su %s: %s, struttura rimasta %.0f %%, %d passi%s"), *V.Title, *V.Outcome, V.StructureLeft * 100.f, V.Steps, R.fire ? TEXT(", incendio") : TEXT(""));
	for (const FString& L : V.Lines) UE_LOG(LogMelWorld, Display, TEXT("Melchior:   %s"), *L);
	return true;
}

// Edifici della mappa: istanze dei modelli di tools/models/buildings.py, ciascuna scalata alle proprie misure. Il colpo
// si calcola sulle parti del tipo, scalate come l'edificio; quando il danno lo richiede l'istanza lascia il posto alla
// variante danneggiata o crollata dello stesso modello.
bool UMelWorldSubsystem::ResolveBuildingHit(const FVector& P0, const FVector& P1, double SpeedMs, bool bAtGround, FMelHitView& OutView, int32 LoadKind)
{
	if (!Hits || Hits->Buildings.Num() == 0 || !NearActor) return false;
	const mel::hit::Load Load = LoadKind == 1 ? mel::hit::strikeLoad() : mel::hit::lightLoad();
	// Metri veri nel riferimento dell'edificio (la scala resta fuori dalla trasformazione), y a sinistra.
	auto Local = [](const FTransform& Xf, const FVector& P) {
		const FVector L = FTransform(Xf.GetRotation(), Xf.GetLocation()).InverseTransformPosition(P);
		return FVector(L.X / 100.0, -L.Y / 100.0, L.Z / 100.0);
	};
	// Il tratto contro l'ingombro scalato; t d'ingresso, oppure distanza dal punto d'arrivo se entro l'effetto d'area.
	auto Test = [&](const FMelBuildingModel& M, const FTransform& Xf, double& OutT, bool& bThrough) {
		const FVector S = Xf.GetScale3D(), A = Local(Xf, P0), B = Local(Xf, P1), D = B - A;
		const FVector Half(M.Size.X * S.X / 2, M.Size.Y * S.Y / 2, M.Size.Z * S.Z / 2), C(M.Center.X * S.X, M.Center.Y * S.Y, M.Center.Z * S.Z);
		double T0 = 0.0, T1 = 1.0;
		bool bHit = true;
		for (int32 i = 0; i < 3 && bHit; ++i)
		{
			const double Oc = A[i] - C[i], Dc = D[i];
			if (FMath::Abs(Dc) < 1e-9) { bHit = FMath::Abs(Oc) <= Half[i]; continue; }
			double Ta = (-Half[i] - Oc) / Dc, Tb = (Half[i] - Oc) / Dc;
			if (Ta > Tb) Swap(Ta, Tb);
			T0 = FMath::Max(T0, Ta);
			T1 = FMath::Min(T1, Tb);
			bHit = T0 <= T1;
		}
		if (bHit) { OutT = T0; bThrough = true; return true; }
		if (!bAtGround) return false;
		const FVector Q(FMath::Clamp(B.X, C.X - Half.X, C.X + Half.X), FMath::Clamp(B.Y, C.Y - Half.Y, C.Y + Half.Y), FMath::Clamp(B.Z, C.Z - Half.Z, C.Z + Half.Z));
		OutT = (B - Q).Size();
		bThrough = false;
		return OutT < Load.areaRadius;
	};
	// Prima gli edifici già colpiti (hanno una loro posa e i loro danni), poi le istanze intatte della mappa.
	int32 BestStruck = -1;
	double BestT = 1e30;
	bool bBestThrough = false;
	for (int32 i = 0; i < Hits->Struck.Num(); ++i)
	{
		double T;
		bool bThrough;
		const FMelBuildingModel* M = Hits->Buildings.Find(Hits->Struck[i].Base);
		if (M && Test(*M, Hits->Struck[i].Xf, T, bThrough) && (bThrough > bBestThrough || (bThrough == bBestThrough && T < BestT))) { BestStruck = i; BestT = T; bBestThrough = bThrough; }
	}
	UInstancedStaticMeshComponent* BestComp = nullptr;
	int32 BestIndex = -1;
	FString BestBase;
	for (TObjectIterator<UInstancedStaticMeshComponent> It; It; ++It)
	{
		UInstancedStaticMeshComponent* C = *It;
		if (C->GetWorld() != GetWorld() || !C->GetStaticMesh() || C->ComponentHasTag(TEXT("MelEdificioColpito"))) continue;
		FString Name = C->GetStaticMesh()->GetName();
		if (!Name.RemoveFromStart(TEXT("SM_")) || !Name.RemoveFromEnd(TEXT("_intatto"))) continue;
		const FMelBuildingModel* M = Hits->Buildings.Find(Name);
		if (!M) continue;
		for (int32 Idx : C->GetInstancesOverlappingSphere(P1, 9000.f, true))
		{
			FTransform Xf;
			if (!C->GetInstanceTransform(Idx, Xf, true) || Xf.GetScale3D().GetMin() < 0.01) continue;
			double T;
			bool bThrough;
			if (Test(*M, Xf, T, bThrough) && (bThrough > bBestThrough || (bThrough == bBestThrough && T < BestT))) { BestStruck = -1; BestComp = C; BestIndex = Idx; BestBase = Name; BestT = T; bBestThrough = bThrough; }
		}
	}
	if (BestStruck < 0 && !BestComp) return false;
	if (BestStruck < 0)
	{
		// Primo colpo su questo edificio: da qui in poi ha una scheda propria, con le parti scalate alle sue misure.
		FMelStruck& N = Hits->Struck.AddDefaulted_GetRef();
		N.Base = BestBase;
		BestComp->GetInstanceTransform(BestIndex, N.Xf, true);
		N.Source = BestComp;
		N.SourceIndex = BestIndex;
		const FVector S = N.Xf.GetScale3D();
		N.Target = Hits->Buildings[BestBase].Target;
		mel::hit::scaleStructure(N.Target, S.X, S.Y, S.Z);   // scatole alle misure vere, punti secondo la mole
		BestStruck = Hits->Struck.Num() - 1;
	}
	FMelStruck& St = Hits->Struck[BestStruck];
	const FMelBuildingModel& M = Hits->Buildings[St.Base];
	const FVector S = St.Xf.GetScale3D();
	const FVector A = Local(St.Xf, P0), B = Local(St.Xf, P1), Dir = (B - A).GetSafeNormal(), O = A - Dir * 60.0;
	mel::hit::Impact Im;
	Im.origin = {O.X, O.Y, O.Z};
	Im.dir = {Dir.X, Dir.Y, Dir.Z};
	Im.speed = SpeedMs;
	const bool bWasCollapsed = St.Level >= 3;
	TArray<bool> WasOut;
	for (size_t i = 0; i < St.Target.parts.size(); ++i) WasOut.Add(i < St.Target.left.size() && St.Target.left[i] <= 0);
	const mel::hit::Report R = mel::hit::resolve(St.Target, Load, Im, GetTypeHash(St.Xf.GetLocation()) * 1000003ull + static_cast<uint64>(++St.Count), 0.0);
	St.Level = FMath::Max(St.Level, R.collapsed ? 3 : (R.breached ? 2 : (R.outcome == mel::hit::Outcome::Danneggiato ? 1 : 0)));
	const FTransform Plain(St.Xf.GetRotation(), St.Xf.GetLocation());
	SpawnImpact(Plain.TransformPosition(FVector(R.stop.x * 100.0, -R.stop.y * 100.0, R.stop.z * 100.0)), 1.f);
	// Aspetto: a pezzi dal primo colpo (ogni parte fuori uso perde il suo pezzo), crollato quando cede.
	const int32 Want = StruckWant(St, M);
	const float Big = FMath::Clamp(static_cast<float>(FMath::Max(M.Size.X * S.X, M.Size.Y * S.Y) / 8.0), 1.2f, 5.f);
	if (Want != St.Shown)
	{
		if (St.Shown == 0)
			if (UInstancedStaticMeshComponent* Src = St.Source.Get())
			{
				// L'istanza della mappa resta al suo posto nell'elenco (gli indici non cambiano) ma ridotta a un punto sotto terra.
				Src->UpdateInstanceTransform(St.SourceIndex, FTransform(St.Xf.GetRotation(), St.Xf.GetLocation() - FVector(0, 0, 5000), FVector(0.0001)), true, true, true);
			}
		const int32 Was = St.Shown;
		St.Shown = Want;
		// Polverone del cedimento: tanto più grande quanto più è grande l'edificio.
		if (Want == 3 || (Want == 2 && Was == 0))
			SpawnCollapse(Plain.TransformPosition(FVector(M.Center.X * S.X * 100.0, -M.Center.Y * S.Y * 100.0, M.Size.Z * S.Z * 30.0)), Want == 3 ? Big : Big * 0.5f);
	}
	// Una parte appena messa fuori uso: il suo pezzo sparisce in un polverone proporzionato alla parte.
	int32 PartsDown = 0;
	for (size_t i = 0; i < St.Target.parts.size(); ++i) PartsDown += !WasOut[i] && St.Target.left[i] <= 0 && !St.Target.parts[i].internal;
	const bool bCollapsedNow = R.collapsed && St.Level == 3 && !bWasCollapsed;
	if (St.Shown == 1)
		for (size_t i = 0; i < St.Target.parts.size(); ++i)
			if (!WasOut[i] && St.Target.left[i] <= 0 && !St.Target.parts[i].internal)
			{
				const mel::hit::Part& Pt = St.Target.parts[i];
				SpawnCollapse(Plain.TransformPosition(FVector(Pt.center.x * 100.0, -Pt.center.y * 100.0, FMath::Max(Pt.center.z - Pt.half.z * 0.5, 0.5) * 100.0)),
							  FMath::Clamp(static_cast<float>(FMath::Max3(Pt.half.x, Pt.half.y, Pt.half.z) / 5.0), 0.6f, Big * 0.6f));
				UE_LOG(LogMelWorld, Display, TEXT("Melchior: %s perde «%s»"), *St.Base, UTF8_TO_TCHAR(Pt.name.c_str()));
			}
	RedrawStruck(*Hits, NearActor);

	FMelHitView V;
	V.bValid = true;
	V.PartsDown = PartsDown;
	V.bCollapsedNow = bCollapsedNow;
	V.Side = M.bProtected ? 'P' : 'S';
	V.Title = FString::Printf(TEXT("%s (%s)"), *St.Base.Replace(TEXT("_"), TEXT(" ")).ToUpper(), M.bProtected ? TEXT("luogo di culto") : TEXT("struttura"));
	V.Outcome = FString(UTF8_TO_TCHAR(mel::hit::outcomeName(R.outcome, true))).ToUpper();
	V.OutcomeLevel = St.Level;
	V.Size = FVector(M.Size.X * S.X, M.Size.Y * S.Y, M.Size.Z * S.Z);
	V.Center = FVector(M.Center.X * S.X, M.Center.Y * S.Y, M.Center.Z * S.Z);
	V.Edges.Reserve(M.Edges.Num());
	for (const FVector& E : M.Edges) V.Edges.Add(FVector(E.X * S.X, E.Y * S.Y, E.Z * S.Z));
	const FVector First = R.direct ? FVector(R.entry.x, R.entry.y, R.entry.z) : FVector(R.stop.x, R.stop.y, R.stop.z);
	V.Origin = First - Dir * 6.0;
	V.Entry = FVector(R.entry.x, R.entry.y, R.entry.z);
	V.Stop = FVector(R.stop.x, R.stop.y, R.stop.z);
	V.bDirect = R.direct;
	V.StructureLeft = static_cast<float>(R.structureLeft);
	V.Steps = static_cast<int32>(R.steps.size());
	V.ImpactSpeed = static_cast<float>(SpeedMs);
	V.ImpactAngleDeg = static_cast<float>(FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(-Dir.Z, -1.0, 1.0))));
	for (const mel::hit::Step& Sp : R.steps) V.StepParts.Add(Sp.part);
	for (size_t i = 0; i < St.Target.parts.size(); ++i)
	{
		const mel::hit::Part& P = St.Target.parts[i];
		FMelHitPartView Pv;
		Pv.Name = UTF8_TO_TCHAR(P.name.c_str());
		Pv.Center = FVector(P.center.x, P.center.y, P.center.z);
		Pv.Half = FVector(P.half.x, P.half.y, P.half.z);
		Pv.bInternal = P.internal;
		Pv.State = St.Target.left[i] <= 0 ? 2 : (St.Target.left[i] < 0.6 * P.points ? 1 : 0);
		Pv.Left = static_cast<float>(St.Target.left[i] / FMath::Max(P.points, 1.0));
		Pv.Protection = P.protection;
		for (int32 s = 0; s < V.Steps; ++s)
			if (R.steps[s].part == static_cast<int>(i) && Pv.StepOrder < 0) { Pv.StepOrder = s; Pv.StepKind = static_cast<int32>(R.steps[s].kind); }
		V.Parts.Add(Pv);
	}
	for (const std::string& L : R.lines) V.Lines.Add(UTF8_TO_TCHAR(L.c_str()));
	V.RealTime = FPlatformTime::Seconds();
	LastHit = V;
	OutView = V;
	UE_LOG(LogMelWorld, Display, TEXT("Melchior: colpo su %s in (%.0f, %.0f) m di mappa: %s, struttura rimasta %.0f %%, %d passi, variante %s"), *V.Title,
		   St.Xf.GetLocation().X / 100.0 + kMapHalf, kMapHalf - St.Xf.GetLocation().Y / 100.0, *V.Outcome, V.StructureLeft * 100.f, V.Steps,
		   St.Shown == 3 ? TEXT("crollata") : St.Shown == 2 ? TEXT("danneggiata") : St.Shown == 1 ? TEXT("a pezzi") : TEXT("intatta"));
	for (const FString& L : V.Lines) UE_LOG(LogMelWorld, Display, TEXT("Melchior:   %s"), *L);
	return true;
}

int32 UMelWorldSubsystem::ReportDrop(double MapX, double MapY, const FMelHitView* Hit, FString& OutText)
{
	if (!MelWorld) return -1;
	// Severità delle regole d'ingaggio della campagna: le penalità si dimezzano o raddoppiano.
	const UMelProfileSubsystem* Camp = GetWorld()->GetGameInstance() ? GetWorld()->GetGameInstance()->GetSubsystem<UMelProfileSubsystem>() : nullptr;
	const float Rf = Camp ? Camp->RoeFactor() : 1.f;
	const int32 P300 = FMath::RoundToInt32(300 * Rf), P200 = FMath::RoundToInt32(200 * Rf), P100 = FMath::RoundToInt32(100 * Rf);
	using namespace mel::world;
	const bool bTarget = Hit && Hit->bValid && Hit->Steps > 0;
	MissionMarks.Add(FVector(MapX, MapY, bTarget ? Hit->OutcomeLevel : -1));   // per la carta del debriefing
	// Colpire chi non è un bersaglio è la violazione più grave, ovunque accada.
	if (bTarget && Hit->Side != 'K' && Hit->Side != 'S')
	{
		const TCHAR* Chi = Hit->Side == 'C' ? TEXT("un mezzo civile") : Hit->Side == 'N' ? TEXT("un mezzo degli osservatori") : Hit->Side == 'P' ? TEXT("un luogo di culto") : TEXT("un mezzo dell'Unione");
		MelWorld->reportViolation(P300, TCHAR_TO_UTF8(*FString::Printf(TEXT("colpito %s"), Chi)));
		OutText = FString::Printf(TEXT("VIOLAZIONE DELLE REGOLE D'INGAGGIO: colpito %s   -%d punti"), Chi, P300);
		return -2;
	}
	const Task* Best = nullptr;
	double BestD = 1e12;
	for (const Task& T : MelWorld->tasks().tasks())
		if (T.kind == TaskKind::Ingaggio && T.state == TaskState::Accettato)
		{
			const double D = FMath::Sqrt(FMath::Square(T.x - MapX) + FMath::Square(T.y - MapY));
			if (D < BestD) { BestD = D; Best = &T; }
		}
	if (!Best)
	{
		MelWorld->reportViolation(P200, "carico sganciato a spoletta armata senza un ingaggio autorizzato");
		OutText = FString::Printf(TEXT("VIOLAZIONE DELLE REGOLE D'INGAGGIO: nessun ingaggio autorizzato   -%d punti"), P200);
		return -1;
	}
	const int Id = Best->id, Reward = Best->reward;
	if (BestD <= Best->radius)
	{
		MelWorld->reportTask(Id, 1.0);
		OutText = FString::Printf(TEXT("A SEGNO: carico a %.0f m dal punto designato   +%d punti"), BestD, Reward);
		if (bTarget)
		{
			static const int32 Bonus[] = {0, 15, 40, 80}, BonusS[] = {0, 5, 15, 30};   // una struttura vale meno di un mezzo o di un apparato
			const int32 B = (Hit->Side == 'S' ? BonusS : Bonus)[FMath::Clamp(Hit->OutcomeLevel, 0, 3)];
			if (B > 0) MelWorld->reportTargetHit(B, TCHAR_TO_UTF8(*FString::Printf(TEXT("%s: %s"), *Hit->Title, *Hit->Outcome.ToLower())));
			OutText += FString::Printf(TEXT("   bersaglio %s +%d"), *Hit->Outcome.ToLower(), B);
		}
		return 1;
	}
	const double Radius = Best->radius;
	MelWorld->failTask(Id, "carico fuori dalla zona autorizzata");
	MelWorld->reportViolation(P100, "carico sganciato fuori dalla zona autorizzata");
	OutText = FString::Printf(TEXT("FUORI ZONA: carico a %.0f m dal punto (zona di %.0f m)   compito fallito, -%d punti"), BestD, Radius, P100);
	return 0;
}

bool UMelWorldSubsystem::OfferEngagement()
{
	if (!MelWorld || !MelWorld->offerTask(mel::world::TaskKind::Ingaggio)) return false;
	for (const mel::world::Task& T : MelWorld->tasks().tasks())
		if (T.kind == mel::world::TaskKind::Ingaggio && T.state == mel::world::TaskState::Offerto)
		{
			SelectedTaskId = T.id;
			return MelWorld->acceptTask(T.id);
		}
	return false;
}

const mel::world::Mission* UMelWorldSubsystem::GetMission() const { return Missions ? Missions->current() : nullptr; }
const mel::world::Mission* UMelWorldSubsystem::GetLastMission() const { return Missions && !Missions->history().empty() ? &Missions->history().back() : nullptr; }
bool UMelWorldSubsystem::AcceptMission()
{
	const bool bOk = Missions && Missions->accept();
	if (bOk) MissionMarks.Reset();
	return bOk;
}
bool UMelWorldSubsystem::DeclineMission() { return Missions && Missions->decline(); }
void UMelWorldSubsystem::SetMissionFlight(const mel::world::MissionFlight& Flight) { if (Missions) Missions->setFlight(Flight); }

double UMelWorldSubsystem::NearestAirDefenceM(double MapX, double MapY) const
{
	if (!Near) return -1.0;
	double Best = -1.0;
	for (const mel::world::NearEntity& E : Near->entities())
	{
		if (E.kind != mel::world::NearKind::DifesaAerea || E.side != 'K') continue;
		if (const FMelHitDamage* D = Hits ? Hits->Damaged.Find(E.key) : nullptr)
			if (D->Level >= 2) continue;
		const double Dd = FMath::Sqrt(FMath::Square(E.x - MapX) + FMath::Square(E.y - MapY));
		if (Best < 0.0 || Dd < Best) Best = Dd;
	}
	return Best;
}

int32 UMelWorldSubsystem::GetViolations() const { return MelWorld ? MelWorld->violations() : 0; }

void UMelWorldSubsystem::GetScore(int32& OutScore, int32& OutTasksDone, int32& OutLosses) const
{
	OutScore = MelWorld ? MelWorld->score() : 0;
	OutTasksDone = MelWorld ? MelWorld->tasksCompleted() : 0;
	OutLosses = MelWorld ? MelWorld->losses() : 0;
}

bool UMelWorldSubsystem::IsNight() const { return MelWorld && MelWorld->calendar().sun().elevationDeg < -6.0; }
double UMelWorldSubsystem::GetVisibilityM() const { return MelWorld ? MelWorld->weather().state().visibilityM : 30000.0; }

bool UMelWorldSubsystem::AcceptSelectedTask() { return MelWorld && SelectedTaskId >= 0 && MelWorld->acceptTask(SelectedTaskId); }
bool UMelWorldSubsystem::DeclineSelectedTask()
{
	const bool bOk = MelWorld && SelectedTaskId >= 0 && MelWorld->declineTask(SelectedTaskId);
	if (bOk) SelectedTaskId = -1;
	return bOk;
}

FString UMelWorldSubsystem::GetWorldLine() const
{
	if (!MelWorld) return FString();
	const auto& S = MelWorld->weather().state();
	// Vento: direzione di PROVENIENZA in gradi bussola (il mondo dà la direzione verso cui soffia, 0 = est, 90 = nord).
	const int32 From = (static_cast<int32>(FMath::RoundToInt(270.0 - S.windDirectionDeg)) % 360 + 360) % 360;
	return FString::Printf(TEXT("%s   %.0f °C   vento %.0f km/h da %03d°   vis. %.0f km%s"), UTF8_TO_TCHAR(MelWorld->calendar().now().text().c_str()),
						   S.temperatureC, S.windSpeed * 3.6, From, S.visibilityM / 1000.0,
						   S.snowing ? TEXT("   neve") : S.precipitationMmH > 0.1 ? TEXT("   pioggia") : TEXT(""));
}

TArray<FString> UMelWorldSubsystem::GetTaskLines(int32& OutSelectedLine) const
{
	TArray<FString> Out;
	OutSelectedLine = -1;
	if (!MelWorld) return Out;
	using namespace mel::world;
	for (const Task& T : MelWorld->tasks().tasks())
	{
		const double Dx = T.x - DroneX, Dy = T.y - DroneY;
		const int32 Bearing = (static_cast<int32>(FMath::RoundToInt(FMath::RadiansToDegrees(FMath::Atan2(Dx, Dy)))) % 360 + 360) % 360;
		const double Left = (T.expires - MelWorld->calendar().seconds()) / 60.0;
		const double* P = TaskProgress.Find(T.id);
		const int32 Pct = T.required > 0 ? FMath::Clamp(static_cast<int32>(100.0 * (P ? *P : T.progress) / T.required), 0, 100) : 0;
		if (T.id == SelectedTaskId) OutSelectedLine = Out.Num();
		Out.Add(FString::Printf(TEXT("%s P%d  %s  %.1f km %03d°  %s  %d%%  +%d"), T.state == TaskState::Accettato ? TEXT("[A]") : TEXT("[ ]"), T.priority,
								UTF8_TO_TCHAR(T.title.c_str()), FMath::Sqrt(Dx * Dx + Dy * Dy) / 1000.0, Bearing,
								Left > 90 ? *FString::Printf(TEXT("%.0f h"), Left / 60.0) : *FString::Printf(TEXT("%.0f min"), FMath::Max(Left, 0.0)), Pct, T.reward));
	}
	return Out;
}

TArray<FString> UMelWorldSubsystem::GetRecentEvents(int32 Count) const
{
	TArray<FString> Out;
	if (!MelWorld) return Out;
	const auto& Ev = MelWorld->events().events();
	// Gli spostamenti e le accensioni degli attori elettronici non sono cose che la stazione sa: restano fuori.
	for (size_t i = Ev.size(); i-- > 0 && Out.Num() < Count;)
	{
		const auto& E = Ev[i];
		if (E.text.empty() || E.type.rfind("ge.", 0) == 0 || E.type == "regia.postura" || E.type == "moi.arrivo") continue;
		if (E.type.rfind("convoglio.", 0) == 0 || E.type.rfind("regia.", 0) == 0 || E.type.rfind("rifornimento", 0) == 0)
		{
			// Solo ciò che riguarda l'Unione: della logistica e della regia avversarie la stazione non sa nulla.
			if (E.text.find("Kestria") != std::string::npos) continue;
		}
		Out.Insert(FString::Printf(TEXT("%02d:%02d  %s"), static_cast<int32>(MelWorld->calendar().at(E.time).hour),
								   static_cast<int32>(FMath::Fmod(MelWorld->calendar().at(E.time).hour * 60.0, 60.0)), UTF8_TO_TCHAR(E.text.c_str())), 0);
	}
	return Out;
}

bool UMelWorldSubsystem::GetPlacePosition(const FString& Name, double& OutX, double& OutY) const
{
	if (!MelWorld) return false;
	const int i = MelWorld->network().findPlace(TCHAR_TO_UTF8(*Name));
	if (i < 0) return false;
	OutX = MelWorld->network().places()[i].x;
	OutY = MelWorld->network().places()[i].y;
	return true;
}

// ---------------------------------------------------------------- Tempo atmosferico visibile

namespace
{
	constexpr double kRainBox = 3000.0, kRainHeight = 2000.0, kRainSpeed = 900.0;   // cm, cm, cm/s
	constexpr double kSnowBox = 2400.0, kSnowHeight = 1600.0, kSnowSpeed = 150.0;
	const int32 kRainCount[4] = {0, 500, 1400, 3200};   // strisce per livello (pioviggine, pioggia, rovescio)
	const int32 kSnowCount[4] = {0, 900, 2200, 4500};

	int32 PrecipLevel(double MmH) { return MmH < 0.05 ? 0 : MmH < 1.0 ? 1 : MmH < 4.0 ? 2 : 3; }

	// Riempie il componente con N elementi in una scatola alta due volte l'altezza: scorrendo di un'altezza si ripete.
	void FillPrecip(UInstancedStaticMeshComponent* C, int32 Count, double Box, double Height, const FVector& Scale, int32 Seed)
	{
		C->ClearInstances();
		if (Count <= 0) return;
		FRandomStream R(Seed);
		TArray<FTransform> T;
		T.Reserve(Count * 2);
		for (int32 i = 0; i < Count; ++i)
		{
			const FVector P(R.FRandRange(-Box * 0.5, Box * 0.5), R.FRandRange(-Box * 0.5, Box * 0.5), R.FRandRange(0.0, Height));
			T.Add(FTransform(FQuat::Identity, P, Scale));
			T.Add(FTransform(FQuat::Identity, P + FVector(0, 0, Height), Scale));
		}
		C->AddInstances(T, false, false, false);
	}
}

void UMelWorldSubsystem::SetupWeatherVisuals()
{
	UWorld* W = GetWorld();
	if (!W || !MelWorld || FParse::Param(FCommandLine::Get(), TEXT("MelSenzaNuvole"))) return;
	// Nuvole: l'attore del motore con il suo materiale, di cui si regola la copertura.
	if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineSky/VolumetricClouds/m_SimpleVolumetricCloud_Inst.m_SimpleVolumetricCloud_Inst")))
	{
		Clouds = W->SpawnActor<AVolumetricCloud>();
		if (Clouds)
			if (UVolumetricCloudComponent* C = Clouds->FindComponentByClass<UVolumetricCloudComponent>())
			{
				CloudMaterial = UMaterialInstanceDynamic::Create(Base, this);
				C->SetMaterial(CloudMaterial);
				C->SetLayerBottomAltitude(1.8f);   // km: base dei cumuli d'estate sulla pianura
				C->SetLayerHeight(3.0f);
			}
	}
	if (ADirectionalLight* L = Sun.Get())
		if (UDirectionalLightComponent* C = Cast<UDirectionalLightComponent>(L->GetLightComponent()))
		{
			C->bCastCloudShadows = true;
			C->CloudShadowStrength = 0.8f;
			C->MarkRenderStateDirty();
		}
	// Pioggia e neve: due nuvole di istanze che seguono la telecamera.
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UMaterialInterface* RainMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Meteo/M_Pioggia.M_Pioggia"));
	UMaterialInterface* SnowMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Meteo/M_Neve.M_Neve"));
	if (!Cube || !RainMat || !SnowMat) return;
	PrecipActor = W->SpawnActor<AActor>();
	if (!PrecipActor) return;
	auto Make = [&](UMaterialInterface* M) -> UInstancedStaticMeshComponent*
	{
		UInstancedStaticMeshComponent* C = NewObject<UInstancedStaticMeshComponent>(PrecipActor);
		C->SetStaticMesh(Cube);
		C->SetMaterial(0, M);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(false);
		C->SetMobility(EComponentMobility::Movable);
		C->ComponentTags.Add(TEXT("MelNonOstacolo"));   // FMelObstacleGather: gocce e fiocchi non sono ostacoli per il drone
		C->RegisterComponent();
		return C;
	};
	Rain = Make(RainMat);
	Snow = Make(SnowMat);
	PrecipActor->SetRootComponent(Rain);
}

void UMelWorldSubsystem::UpdatePrecipitation(float DeltaTime)
{
	if (!MelWorld || !Rain || !Snow) return;
	const auto& S = MelWorld->weather().state();
	const double RainMm = ForceRain >= 0.0 ? ForceRain : (S.snowing ? 0.0 : S.precipitationMmH);
	const double SnowMm = ForceSnow >= 0.0 ? ForceSnow : (S.snowing ? S.precipitationMmH : 0.0);
	const int32 Rl = PrecipLevel(RainMm), Sl = PrecipLevel(SnowMm);
	if (Rl != RainLevel)
	{
		RainLevel = Rl;
		FillPrecip(Rain, kRainCount[Rl], kRainBox, kRainHeight, FVector(0.004, 0.004, 0.45), 101);   // strisce di 4 mm × 45 cm
	}
	if (Sl != SnowLevel)
	{
		SnowLevel = Sl;
		FillPrecip(Snow, kSnowCount[Sl], kSnowBox, kSnowHeight, FVector(0.018), 202);                // fiocchi di 2 cm
	}
	if (Rl == 0 && Sl == 0) return;
	UWorld* W = GetWorld();
	const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	if (!PC || !PC->PlayerCameraManager) return;
	const FVector Cam = PC->PlayerCameraManager->GetCameraLocation();
	PrecipClock += DeltaTime;
	// Vento: verso cui soffia, 0 = est (+X), 90 = nord (−Y in Unreal); le gocce cadono inclinate.
	const double A = FMath::DegreesToRadians(S.windDirectionDeg);
	const FVector Wind(S.windSpeed * 100.0 * FMath::Cos(A), -S.windSpeed * 100.0 * FMath::Sin(A), 0.0);
	auto Place = [&](UInstancedStaticMeshComponent* C, double Speed, double Height)
	{
		const FVector Up = (FVector(0, 0, Speed) - Wind).GetSafeNormal();   // opposto alla caduta
		const double Slide = FMath::Fmod(PrecipClock * FVector(Wind.X, Wind.Y, -Speed).Size(), Height);
		C->SetWorldLocationAndRotation(Cam - Up * (Height * 0.5 + Slide), FRotationMatrix::MakeFromZ(Up).ToQuat());
	};
	if (Rl > 0) Place(Rain, kRainSpeed, kRainHeight);
	if (Sl > 0) Place(Snow, kSnowSpeed, kSnowHeight);
}

// ---------------------------------------------------------------- Zona vicina: mezzi, apparati e persone

UInstancedStaticMeshComponent* UMelWorldSubsystem::NearComponent(const TCHAR* Model, char Side)
{
	const FName Key(*FString::Printf(TEXT("%s_%c"), Model, Side));
	if (TObjectPtr<UInstancedStaticMeshComponent>* Found = NearComponents.Find(Key)) return Found->Get();
	UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Modelli/Mezzi/SM_%s.SM_%s"), Model, Model));
	UInstancedStaticMeshComponent* C = nullptr;
	if (Mesh && NearActor)
	{
		C = NewObject<UInstancedStaticMeshComponent>(NearActor, Key);
		C->SetStaticMesh(Mesh);
		C->SetMobility(EComponentMobility::Movable);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);   // gli urti passano dalle forme del simulatore
		// Carrozzeria della fazione al posto della tavolozza civile.
		if (Side == 'X')
		{
			// Relitto: tutto annerito.
			if (UMaterialInterface* Burnt = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Modelli/Materiali/M_Gomma.M_Gomma")))
				for (int32 i = 0; i < Mesh->GetStaticMaterials().Num(); ++i) C->SetMaterial(i, Burnt);
		}
		else if (Side == 'U' || Side == 'K' || Side == 'N')
			if (UMaterialInterface* Body = LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("/Game/Modelli/Materiali/M_Carrozzeria_%c.M_Carrozzeria_%c"), Side, Side)))
			{
				const TArray<FStaticMaterial>& Slots = Mesh->GetStaticMaterials();
				for (int32 i = 0; i < Slots.Num(); ++i)
					if (Slots[i].MaterialSlotName.ToString().StartsWith(TEXT("Carrozzeria"))) C->SetMaterial(i, Body);
				// Figure a piedi delle formazioni: uniforme al posto degli abiti civili (mimetico per Kestria, grigio scuro per l'Unione).
				if (Side != 'N')
					if (UMaterialInterface* Uniform = Side == 'K' ? LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Modelli/Materiali/M_Mimetico.M_Mimetico")) : Body)
						for (int32 i = 0; i < Slots.Num(); ++i)
							if (Slots[i].MaterialSlotName.ToString().StartsWith(TEXT("Abito"))) C->SetMaterial(i, Uniform);
			}
		C->RegisterComponent();
	}
	NearComponents.Add(Key, C);
	return C;
}

void UMelWorldSubsystem::UpdateNearZone(float DeltaTime)
{
	UWorld* W = GetWorld();
	if (!MelWorld || !Near || !W || !bNearEnabled) return;
	if (!NearActor)
	{
		NearActor = W->SpawnActor<AActor>();
		if (!NearActor) return;
		USceneComponent* Root = NewObject<USceneComponent>(NearActor, TEXT("Radice"));
		NearActor->SetRootComponent(Root);
		Root->RegisterComponent();
	}
	using namespace mel::world;
	Near->update(DroneX, DroneY, DeltaTime);
	for (uint64_t K : Near->left()) NearGroundZ.Remove(K);
	const auto& Ents = Near->entities();
	NearCount = static_cast<int32>(Ents.size());

	TMap<UInstancedStaticMeshComponent*, TArray<FTransform>> Batches;
	LoadParts();
	if (Hits && !Hits->bDamageLoaded && Hits->Models.Num() > 0 && Hits->Buildings.Num() > 0)
	{
		// Con il mondo ripreso dal salvataggio si riprendono anche i danni e i relitti.
		Hits->bDamageLoaded = true;
		if (bPersistent)
		{
			const int32 N = LoadDamage(*Hits, FPaths::Combine(FPaths::GetPath(SavePath()), TEXT("danni.sav")));
			if (N > 0) UE_LOG(LogMelWorld, Display, TEXT("Melchior: danni ripresi dal salvataggio: %d bersagli, di cui %d relitti e %d edifici"), N, Hits->Wrecks.Num(), Hits->Struck.Num());
		}
	}
	if (Hits && Hits->Struck.ContainsByPredicate([](const FMelStruck& E) { return E.bRestore; }))
	{
		const int32 Done = RestoreStruck(*Hits, W, NearActor);
		if (Done > 0) UE_LOG(LogMelWorld, Display, TEXT("Melchior: %d edifici colpiti ritrovati sulla mappa e rimessi nello stato salvato"), Done);
	}
	if (Hits)
	{
		// Un mezzo di un convoglio messo fuori gioco diventa un relitto: la colonna non lo porta più con sé.
		for (uint64 Old : Hits->PendingWrecks)
		{
			const FMelHitPlaced* Pl = Hits->Placed.Find(Old);
			FMelHitDamage D;
			if (!Pl || !Hits->Damaged.RemoveAndCopyValue(Old, D)) continue;
			const uint64 New = FMelHitState::WreckKey(++Hits->WreckSeq);
			Hits->Wrecks.Add(New, {Pl->Model, Pl->Side});
			Hits->Damaged.Add(New, MoveTemp(D));
			FMelHitVisual Vis;
			if (Hits->Visuals.RemoveAndCopyValue(Old, Vis)) Hits->Visuals.Add(New, Vis);
			for (FMelEmitter& Em : Hits->Emitters) if (Em.Key == Old) Em.Key = New;
			const FVector Wl = Hits->Damaged[New].Frozen.GetLocation();
			UE_LOG(LogMelWorld, Display, TEXT("Melchior: relitto %d (%s) in (%.0f, %.0f) m di mappa, cioè (%.0f, %.0f) del simulatore"), Hits->WreckSeq, *Hits->Wrecks[New].Model, Wl.X / 100.0 + kMapHalf, kMapHalf - Wl.Y / 100.0, Wl.X / 100.0, -Wl.Y / 100.0);
		}
		Hits->PendingWrecks.Reset();
		Hits->Placed.Reset();
	}
	++NearFrame;
	FCollisionQueryParams Params(FName(TEXT("MelVicini")), false);
	if (const APlayerController* PC = W->GetFirstPlayerController())
		if (const APawn* P = PC->GetPawn()) Params.AddIgnoredActor(P);
	const double Now = MelWorld->calendar().seconds() + MelWorld->pendingSeconds();
	NearestCivilianM = NearestMoiM = 1e9f;
	for (const NearEntity& E : Ents)
	{
		{
			const float D = static_cast<float>(FMath::Sqrt(FMath::Square(E.x - DroneX) + FMath::Square(E.y - DroneY)));
			if (E.side == 'C') NearestCivilianM = FMath::Min(NearestCivilianM, D);
			else if (E.side == 'N') NearestMoiM = FMath::Min(NearestMoiM, D);
		}
		const TCHAR* Model = TEXT("auto");
		bool bVehicle = true;
		switch (E.kind)
		{
		case NearKind::Autocarro: Model = TEXT("autocarro"); break;
		case NearKind::Autocisterna: Model = TEXT("autocisterna"); break;
		case NearKind::Auto: Model = (E.key % 5 == 0) ? TEXT("furgone") : TEXT("auto"); break;
		case NearKind::Trattore: Model = TEXT("trattore"); break;
		case NearKind::Autobus: Model = TEXT("autobus"); break;
		case NearKind::Moi: Model = TEXT("fuoristrada"); break;
		case NearKind::MezzoApparato: Model = TEXT("mezzo_antenna"); break;
		case NearKind::Disturbatore: Model = E.level >= 3 ? TEXT("mezzo_antenna") : TEXT("disturbatore"); bVehicle = E.level >= 3; break;
		case NearKind::Goniometro: Model = TEXT("goniometro"); bVehicle = false; break;
		case NearKind::SquadraDroni: Model = TEXT("postazione_droni"); bVehicle = false; break;
		// Formazioni: mezzi da combattimento e posizioni campali (design/15).
		case NearKind::Carro: Model = TEXT("carro"); break;
		case NearKind::Vci: Model = TEXT("vci"); break;
		case NearKind::Blindato: Model = TEXT("blindato_8x8"); break;
		case NearKind::Tattico: Model = TEXT("tattico_4x4"); break;
		case NearKind::Semovente: Model = TEXT("semovente"); break;
		case NearKind::Lanciarazzi: Model = TEXT("lanciarazzi"); break;
		case NearKind::DifesaAerea: Model = TEXT("difesa_aerea"); break;
		case NearKind::Obice: Model = TEXT("obice_trainato"); bVehicle = false; break;
		case NearKind::Trincea: Model = TEXT("trincea"); break;      // segue la pendenza del suolo
		case NearKind::Ricovero: Model = TEXT("ricovero"); break;
		case NearKind::Persona:
			// Due pose del passo alternate (un passo ogni ~0,55 s), sfasate per persona.
			Model = !E.moving ? TEXT("persona_ferma") : (FMath::Fmod(Now / 0.55 + static_cast<double>(E.key % 7) * 0.3, 2.0) < 1.0 ? TEXT("persona_cammina_a") : TEXT("persona_cammina_b"));
			bVehicle = false;
			break;
		}
		// Un bersaglio neutralizzato resta dov'è, annerito; uno immobilizzato resta dov'è.
		const FMelHitDamage* Dmg = Hits ? Hits->Damaged.Find(E.key) : nullptr;
		if (Dmg && Dmg->Level >= 2)
		{
			if (!DrawDamaged(E.key, Model, E.side, Dmg->Frozen))
				if (UInstancedStaticMeshComponent* Cw = NearComponent(Model, Dmg->Level >= 3 ? 'X' : E.side)) Batches.FindOrAdd(Cw).Add(Dmg->Frozen);
			Hits->Placed.Add(E.key, {Dmg->Frozen, Model, E.side});
			continue;
		}
		UInstancedStaticMeshComponent* C = NearComponent(Model, E.side);
		if (!C) continue;
		// Mappa (x est, y nord) → Unreal (X est, Y sud), centimetri. Apparati e postazioni stanno a 6 m dal ciglio della strada.
		double Mx = E.x, My = E.y;
		const double Hr = FMath::DegreesToRadians(E.headingDeg);
		if (E.kind == NearKind::Disturbatore || E.kind == NearKind::Goniometro || E.kind == NearKind::SquadraDroni)
		{
			const double Side = (E.key % 2 == 0) ? 1.0 : -1.0, A = FMath::DegreesToRadians(static_cast<double>((E.key * 37) % 360));
			Mx += 9.0 * Side * FMath::Cos(A);
			My += 9.0 * Side * FMath::Sin(A);
		}
		else if (E.kind == NearKind::Persona && NearZone::keySource(E.key) != NearSource::Formazione)
		{
			// A piedi sul bordo della strada, non in mezzo (le figure delle formazioni stanno presso le loro posizioni).
			Mx += 3.2 * FMath::Sin(Hr) * ((E.key % 2 == 0) ? 1.0 : -1.0);
			My -= 3.2 * FMath::Cos(Hr) * ((E.key % 2 == 0) ? 1.0 : -1.0);
		}
		else if (!E.moving && NearZone::keySource(E.key) != NearSource::Formazione)
		{
			// Mezzi in sosta: accostati a destra.
			Mx += 3.0 * FMath::Sin(Hr);
			My -= 3.0 * FMath::Cos(Hr);
		}
		const FVector Xy((Mx - kMapHalf) * 100.0, -(My - kMapHalf) * 100.0, 0.0);
		FHitResult Hit;
		if (!W->LineTraceSingleByChannel(Hit, Xy + FVector(0, 0, 200000.0), Xy - FVector(0, 0, 50000.0), ECC_Visibility, Params)) continue;   // terreno non caricato
		float& Z = NearGroundZ.FindOrAdd(E.key, static_cast<float>(Hit.ImpactPoint.Z));
		Z = FMath::Lerp(Z, static_cast<float>(Hit.ImpactPoint.Z), FMath::Clamp(DeltaTime * 8.f, 0.f, 1.f));
		// I mezzi seguono la pendenza del suolo; persone e apparati restano verticali.
		const FVector Fwd(FMath::Cos(Hr), -FMath::Sin(Hr), 0.0);
		const FVector Up = bVehicle && Hit.ImpactNormal.Z > 0.7 ? Hit.ImpactNormal : FVector::UpVector;
		const FQuat Rot = FRotationMatrix::MakeFromZX(Up, Fwd).ToQuat();
		const FVector Pos(Xy.X, Xy.Y, Z);
		if (!DrawDamaged(E.key, Model, E.side, FTransform(Rot, Pos))) Batches.FindOrAdd(C).Add(FTransform(Rot, Pos));
		if (Hits && E.kind != NearKind::Persona) Hits->Placed.Add(E.key, {FTransform(Rot, Pos), Model, E.side});
		// Metà dei trattori tira un rimorchio.
		if (E.kind == NearKind::Trattore && E.key % 2 == 0)
			if (UInstancedStaticMeshComponent* Tr = NearComponent(TEXT("rimorchio"), E.side))
				Batches.FindOrAdd(Tr).Add(FTransform(Rot, Pos - Rot.GetForwardVector() * 520.0));
	}
	// -MelMostraMezzi: una fila con tutti i modelli davanti al punto di partenza (controllo di modelli, colori e scala).
	static const bool bShow = FParse::Param(FCommandLine::Get(), TEXT("MelMostraMezzi"));
	if (bShow && (DroneX != 0.0 || DroneY != 0.0))   // dopo il primo rapporto del drone
	{
		static const double X0 = DroneX, Y0 = DroneY;
		// -MelFilaX=<m>: dove sta la fila rispetto al punto di partenza, verso est (senza: 105 m; negativo: a ovest, davanti al drone).
		static double RowX = 105.0;
		static const bool bRowX = FParse::Value(FCommandLine::Get(), TEXT("MelFilaX="), RowX);
		const TCHAR* Models[] = {TEXT("autocarro"), TEXT("autocisterna"), TEXT("mezzo_antenna"), TEXT("auto"), TEXT("furgone"), TEXT("trattore"), TEXT("rimorchio"),
								 TEXT("autobus"), TEXT("fuoristrada"), TEXT("disturbatore"), TEXT("goniometro"), TEXT("postazione_droni"), TEXT("persona_ferma"),
								 TEXT("persona_cammina_a"), TEXT("persona_cammina_b"), TEXT("carro"), TEXT("vci"), TEXT("blindato_8x8"), TEXT("tattico_4x4"), TEXT("semovente"),
								 TEXT("lanciarazzi"), TEXT("difesa_aerea"), TEXT("obice_trainato"), TEXT("trincea"), TEXT("ricovero")};
		const char Sides[] = {'U', 'K', 'K', 'C', 'C', 'C', 'C', 'C', 'N', 'K', 'K', 'K', 'C', 'C', 'C', 'U', 'U', 'K', 'U', 'U', 'U', 'K', 'K', 'K', 'K'};
		for (int32 i = 0; i < UE_ARRAY_COUNT(Models); ++i)
			for (int32 Row = 0; Row < 2; ++Row)
			{
				const char Side = Row == 0 ? Sides[i] : (Sides[i] == 'U' ? 'K' : Sides[i] == 'K' ? 'U' : 'C');
				UInstancedStaticMeshComponent* C = NearComponent(Models[i], Side);
				if (!C) continue;
				// A est del punto di partenza (la prua predefinita della mappa), in fila da nord a sud, musi verso il drone.
				const FVector Xy((X0 + RowX + Row * 16.0 + (i >= 15 ? 40.0 : 0.0) - kMapHalf) * 100.0, -(Y0 + 60.0 - (i >= 15 ? (i - 15) * 12.5 : i * 8.5) - kMapHalf) * 100.0, 0.0);
				FHitResult Hit;
				if (W->LineTraceSingleByChannel(Hit, Xy + FVector(0, 0, 200000.0), Xy - FVector(0, 0, 50000.0), ECC_Visibility, Params))
					Batches.FindOrAdd(C).Add(FTransform(FRotator(0.0, 155.0, 0.0), Hit.ImpactPoint));
			}
	}
	// Relitti entro tre chilometri: fermi dove sono stati colpiti.
	if (Hits)
		for (const auto& Wp : Hits->Wrecks)
		{
			const FMelHitDamage* Dmg = Hits->Damaged.Find(Wp.Key);
			if (!Dmg) continue;
			const FVector L = Dmg->Frozen.GetLocation();
			if (FMath::Square(L.X / 100.0 + kMapHalf - DroneX) + FMath::Square(kMapHalf - L.Y / 100.0 - DroneY) > 3000.0 * 3000.0) continue;
			if (!DrawDamaged(Wp.Key, Wp.Value.Model, Wp.Value.Side, Dmg->Frozen))
				if (UInstancedStaticMeshComponent* Cw = NearComponent(*Wp.Value.Model, Dmg->Level >= 3 ? 'X' : Wp.Value.Side)) Batches.FindOrAdd(Cw).Add(Dmg->Frozen);
			Hits->Placed.Add(Wp.Key, {Dmg->Frozen, Wp.Value.Model, Wp.Value.Side});
		}
	// -MelColpisciConvoglio=<n>: n colpi dall'alto, uno al secondo, sul mezzo di convoglio più vicino al drone (prove).
	{
		static int32 ConvoyHits = 0;
		static const bool bConvoyTest = FParse::Value(FCommandLine::Get(), TEXT("MelColpisciConvoglio="), ConvoyHits);
		static double ConvoyClock = 0.0;
		static uint64 ConvoyKey = 0;
		if (bConvoyTest && ConvoyHits > 0 && Hits && (ConvoyClock += DeltaTime) >= 1.0)
		{
			ConvoyClock = 0.0;
			double BestD = 1e30;
			if (!Hits->Placed.Contains(ConvoyKey))
			{
				ConvoyKey = 0;
				for (const auto& Pl : Hits->Placed)
				{
					static const bool bAny = FParse::Param(FCommandLine::Get(), TEXT("MelColpisciQualsiasi"));   // anche mezzi e posizioni delle formazioni
					if (NearZone::keySource(Pl.Key) != NearSource::Convoglio && !(bAny && NearZone::keySource(Pl.Key) == NearSource::Formazione)) continue;
					const FVector L = Pl.Value.Xf.GetLocation();
					const double D = FMath::Square(L.X / 100.0 + kMapHalf - DroneX) + FMath::Square(kMapHalf - L.Y / 100.0 - DroneY);
					if (D < BestD) { BestD = D; ConvoyKey = Pl.Key; }
				}
			}
			if (const FMelHitPlaced* Pl = ConvoyKey ? Hits->Placed.Find(ConvoyKey) : nullptr)
			{
				--ConvoyHits;
				const FTransform Xf = Pl->Xf;
				const double Off = (ConvoyHits % 3 - 1) * 120.0;
				FMelHitView View;
				ResolveHit(Xf.TransformPosition(FVector(Off, 0.0, 2500.0)), Xf.TransformPosition(FVector(Off, 0.0, 100.0)), 45.0, false, View);
				const mel::world::Convoy* Cv = MelWorld->logistics().findConvoy(NearZone::keyId(ConvoyKey));
				UE_LOG(LogMelWorld, Display, TEXT("Melchior: colpo di prova sul convoglio %d, posto %d: %s; convoglio %s, posti persi %u, relitti %d"), NearZone::keyId(ConvoyKey), NearZone::keyIndex(ConvoyKey), *View.Outcome,
					   Cv ? (MelWorld->calendar().seconds() < Cv->haltUntil ? TEXT("in sosta") : TEXT("in viaggio")) : TEXT("perso"), Cv ? static_cast<uint32>(FMath::CountBits(static_cast<uint64>(Cv->gone))) : 0u, Hits->Wrecks.Num() + Hits->PendingWrecks.Num());
			}
			if (ConvoyHits == 0)
			{
				// Fine della prova: i danni si scrivono in un file a parte e si rileggono, per controllare che tornino uguali.
				const FString Probe = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("danni_prova.sav"));
				SaveDamage(*Hits, *MelWorld, Probe);
				FMelHitState Back;
				Back.Models = Hits->Models;
				Back.Buildings = Hits->Buildings;
				const int32 N = LoadDamage(Back, Probe);
				int32 Same = 0;
				for (const auto& Dp : Back.Damaged)
					if (const FMelHitDamage* O = Hits->Damaged.Find(Dp.Key))
					{
						bool bEq = O->Level == Dp.Value.Level && O->Count == Dp.Value.Count && O->Target.burning == Dp.Value.Target.burning && O->Target.left.size() == Dp.Value.Target.left.size() && O->Frozen.GetLocation().Equals(Dp.Value.Frozen.GetLocation(), 0.1);
						for (size_t i = 0; bEq && i < O->Target.left.size(); ++i) bEq = FMath::Abs(O->Target.left[i] - Dp.Value.Target.left[i]) < 0.01;
						Same += bEq;
					}
				UE_LOG(LogMelWorld, Display, TEXT("Melchior: prova del salvataggio dei danni: %d bersagli scritti e riletti, %d uguali, %d relitti (in memoria %d)"), N, Same, Back.Wrecks.Num(), Hits->Wrecks.Num() + Hits->PendingWrecks.Num());
				IFileManager::Get().Delete(*Probe);
			}
		}
	}
	// -MelBersaglio=<modello>: un bersaglio di Kestria fermo sotto il punto di partenza del drone (prove del colpo).
	static FString TestModel;
	static const bool bTestTarget = FParse::Value(FCommandLine::Get(), TEXT("MelBersaglio="), TestModel);
	if (bTestTarget && Hits && (DroneX != 0.0 || DroneY != 0.0))
	{
		static const double X0 = DroneX, Y0 = DroneY;
		const uint64 Key = 0xFE00000000000001ull;
		const FMelHitDamage* Dmg = Hits->Damaged.Find(Key);
		if (UInstancedStaticMeshComponent* C = NearComponent(*TestModel, Dmg && Dmg->Level >= 3 ? 'X' : 'K'))
		{
			// -MelBersaglioAvanti=<m>: il bersaglio sta a est del punto di partenza (la prua predefinita), di traverso.
			static double Ahead = 0.0;
			static const bool bAhead = FParse::Value(FCommandLine::Get(), TEXT("MelBersaglioAvanti="), Ahead);
			const FVector Xy((X0 + Ahead - kMapHalf) * 100.0, -(Y0 - kMapHalf) * 100.0, 0.0);
			FHitResult Hit;
			if (W->LineTraceSingleByChannel(Hit, Xy + FVector(0, 0, 200000.0), Xy - FVector(0, 0, 50000.0), ECC_Visibility, Params))
			{
				const FTransform Xf(FRotator(0.0, bAhead ? 70.0 : 20.0, 0.0), Hit.ImpactPoint);
				if (!DrawDamaged(Key, TestModel, 'K', Xf)) Batches.FindOrAdd(C).Add(Xf);
				// -MelColpiDiProva=<n>: n colpi dall'alto, uno per parte esterna a rotazione, per vedere l'estetica del danno.
				static int32 TestHits = 0;
				static const bool bTestHits = FParse::Value(FCommandLine::Get(), TEXT("MelColpiDiProva="), TestHits);
				static bool bTestDone = false;
				// -MelColpiDopo=<s>: i colpi di prova partono dopo s secondi di gioco (per fotografare l'istante).
				static double HitsAfter = 0.0, HitsClock = 0.0;
				static const bool bHitsAfter = FParse::Value(FCommandLine::Get(), TEXT("MelColpiDopo="), HitsAfter);
				HitsClock += DeltaTime;
				if (bTestHits && !bTestDone && HitsClock >= HitsAfter)
					if (const FMelHitModel* Tm = Hits->Models.Find(TestModel))
					{
						bTestDone = true;
						Hits->Placed.Add(Key, {Xf, TestModel, 'K'});
						TArray<int32> Ext;
						for (int32 i = 0; i < static_cast<int32>(Tm->Target.parts.size()); ++i) if (!Tm->Target.parts[i].internal) Ext.Add(i);
						for (int32 n = 0; n < TestHits && Ext.Num() > 0; ++n)
						{
							const mel::hit::Part& Tp = Tm->Target.parts[Ext[n % Ext.Num()]];
							const FVector Top(Tp.center.x * 100.0, -Tp.center.y * 100.0, 2500.0), Mid(Tp.center.x * 100.0, -Tp.center.y * 100.0, Tp.center.z * 100.0);
							FMelHitView Ignored;
							ResolveHit(Xf.TransformPosition(Top), Xf.TransformPosition(Mid), 45.0, false, Ignored);
						}
					}
				Hits->Placed.Add(Key, {Xf, TestModel, 'K'});
			}
		}
	}
	// -MelColpisciEdificio=<n>: n colpi dall'alto, sparsi sulla pianta, sull'edificio intatto più vicino al drone (prove).
	static int32 BuildingHits = 0;
	static const bool bBuildingTest = FParse::Value(FCommandLine::Get(), TEXT("MelColpisciEdificio="), BuildingHits);
	static bool bBuildingDone = false;
	if (bBuildingTest && !bBuildingDone && Hits && Hits->Buildings.Num() > 0 && (DroneX != 0.0 || DroneY != 0.0) && LogTimer > 1.5)
	{
		bBuildingDone = true;
		// -MelEdificioAvanti=<m>: l'edificio più vicino al punto m metri davanti al drone alla partenza (verso ovest), per guardarlo di lato.
		double BuildingAhead = 0.0;
		FParse::Value(FCommandLine::Get(), TEXT("MelEdificioAvanti="), BuildingAhead);
		const FVector Here((DroneX - kMapHalf - BuildingAhead) * 100.0, -(DroneY - kMapHalf) * 100.0, 0.0);
		FTransform Best;
		FString BestName;
		double BestD = 1e30;
		for (TObjectIterator<UInstancedStaticMeshComponent> It; It; ++It)
		{
			if (It->GetWorld() != W || !It->GetStaticMesh()) continue;
			FString Name = It->GetStaticMesh()->GetName();
			if (!Name.RemoveFromStart(TEXT("SM_")) || !Name.RemoveFromEnd(TEXT("_intatto")) || !Hits->Buildings.Contains(Name)) continue;
			// -MelEdificioTipo=<inizio del nome>: solo gli edifici di quel tipo (per esempio Condominio).
			static FString WantType;
			static const bool bWantType = FParse::Value(FCommandLine::Get(), TEXT("MelEdificioTipo="), WantType);
			if (bWantType && !Name.StartsWith(WantType)) continue;
			for (int32 i = 0; i < It->GetInstanceCount(); ++i)
			{
				FTransform Xf;
				if (!It->GetInstanceTransform(i, Xf, true) || Xf.GetScale3D().GetMin() < 0.01) continue;   // le istanze nascoste degli edifici già colpiti non contano
				const double D = FVector::Dist2D(Xf.GetLocation(), Here);
				if (D < BestD) { BestD = D; Best = Xf; BestName = Name; }
			}
		}
		// Gli edifici già colpiti (anche ripresi da un salvataggio) stanno nel loro elenco, con la posa vera.
		for (const FMelStruck& St : Hits->Struck)
		{
			const double D = FVector::Dist2D(St.Xf.GetLocation(), Here);
			if (D < BestD && Hits->Buildings.Contains(St.Base)) { BestD = D; Best = St.Xf; BestName = St.Base; }
		}
		if (BestD < 1e29)
		{
			const FMelBuildingModel& Bm = Hits->Buildings[BestName];
			const FVector Sc = Best.GetScale3D();
			// -MelVistaEsterna=<m>: la telecamera lascia il drone e guarda l'edificio da m metri, dal lato sud (quello dei
			// colpi di lato), girata di -MelVistaAzimut gradi attorno a lui e alta -MelVistaAlt metri (predefiniti 35° e 6 m).
			double ViewDist = 0.0, ViewAz = 35.0, ViewAlt = 6.0;
			if (FParse::Value(FCommandLine::Get(), TEXT("MelVistaEsterna="), ViewDist) && ViewDist > 0.0)
			{
				FParse::Value(FCommandLine::Get(), TEXT("MelVistaAzimut="), ViewAz);
				FParse::Value(FCommandLine::Get(), TEXT("MelVistaAlt="), ViewAlt);
				const FTransform Flat(Best.GetRotation(), Best.GetLocation());
				const FVector Mid = Flat.TransformPosition(FVector(Bm.Center.X * Sc.X * 100.0, -Bm.Center.Y * Sc.Y * 100.0, Bm.Size.Z * Sc.Z * 40.0));
				const FVector Eye = Flat.TransformPosition(FVector(Bm.Center.X * Sc.X * 100.0, -Bm.Center.Y * Sc.Y * 100.0, 0.0) + FRotator(0.0, ViewAz, 0.0).RotateVector(FVector(0.0, ViewDist * 100.0, 0.0))) + FVector(0, 0, ViewAlt * 100.0);
				if (APlayerController* PC = W->GetFirstPlayerController())
					if (ACameraActor* Cam = W->SpawnActor<ACameraActor>(Eye, (Mid - Eye).Rotation()))
					{
						Cam->GetCameraComponent()->SetFieldOfView(55.f);
						Cam->GetCameraComponent()->SetConstraintAspectRatio(false);
						PC->SetViewTarget(Cam);
					}
			}
			UE_LOG(LogMelWorld, Display, TEXT("Melchior: prova sugli edifici: %s a %.0f m dal drone, in (%.0f, %.0f) m di mappa, %.0f × %.0f × %.0f m"), *BestName, BestD / 100.0,
				   Best.GetLocation().X / 100.0 + kMapHalf, kMapHalf - Best.GetLocation().Y / 100.0, Bm.Size.X * Sc.X, Bm.Size.Y * Sc.Y, Bm.Size.Z * Sc.Z);
			const FTransform Plain(Best.GetRotation(), Best.GetLocation());
			for (int32 n = 0; n < BuildingHits; ++n)
			{
				// Punti sulla pianta in una sequenza che la copre (rapporto aureo), dal 15 all'85 % dei due lati.
				const double U = FMath::Frac(0.5 + n * 0.6180339887) * 0.7 - 0.35, Vv = FMath::Frac(0.5 + n * 0.7548776662) * 0.7 - 0.35;
				const FVector Foot((Bm.Center.X + U * Bm.Size.X) * Sc.X * 100.0, -(Bm.Center.Y + Vv * Bm.Size.Y) * Sc.Y * 100.0, 0.0);
				FMelHitView Ignored;
				// -MelColpiConcentrati: tutti in un tratto solo del tetto (per vedere il buco). -MelColpiDiLato: orizzontali,
				// a un metro e mezzo da terra, in un tratto solo del muro sud.
				static const bool bTight = FParse::Param(FCommandLine::Get(), TEXT("MelColpiConcentrati")), bSide = FParse::Param(FCommandLine::Get(), TEXT("MelColpiDiLato"));
				if (bTight || bSide)
				{
					const double Ut = -0.30 + FMath::Frac(n * 0.6180339887) * 0.12, Vt = -0.30 + FMath::Frac(n * 0.7548776662) * 0.12;
					const FVector In((Bm.Center.X + Ut * Bm.Size.X) * Sc.X * 100.0, -(Bm.Center.Y + (bSide ? 0.0 : Vt) * Bm.Size.Y) * Sc.Y * 100.0, bSide ? 150.0 : 0.0);
					const FVector From = bSide ? In + FVector(0.0, Bm.Size.Y * Sc.Y * 100.0 + 2000.0, 0.0) : In + FVector(0, 0, 12000.0);
					ResolveBuildingHit(Plain.TransformPosition(From), Plain.TransformPosition(In), 45.0, !bSide, Ignored);
					continue;
				}
				ResolveBuildingHit(Plain.TransformPosition(Foot + FVector(0, 0, 12000.0)), Plain.TransformPosition(Foot), 45.0, true, Ignored);
			}
		}
		else UE_LOG(LogMelWorld, Display, TEXT("Melchior: prova sugli edifici: nessun edificio caricato attorno al drone"));
	}
	// -MelAllarme=<s>: dopo s secondi di gioco un allarme nel punto del drone (prova della dispersione). Con l'opzione,
	// ogni 5 s il registro dice quanti mezzi delle formazioni sono in vista, quanti in movimento e dov'è la difesa aerea.
	{
		static double AlarmAfter = -1.0, AlarmClock = 0.0, AlarmLog = 0.0;
		static const bool bAlarmTest = FParse::Value(FCommandLine::Get(), TEXT("MelAllarme="), AlarmAfter);
		if (bAlarmTest && (DroneX != 0.0 || DroneY != 0.0))
		{
			AlarmClock += DeltaTime;
			AlarmLog += DeltaTime;
			if (AlarmAfter >= 0.0 && AlarmClock >= AlarmAfter)
			{
				AlarmAfter = -1.0;
				Near->alarm(DroneX, DroneY, 1500.0);
				UE_LOG(LogMelWorld, Display, TEXT("Melchior: allarme di prova in (%.0f, %.0f) m di mappa"), DroneX, DroneY);
			}
			if (AlarmLog >= 5.0)
			{
				AlarmLog = 0.0;
				int32 Units = 0, Moving = 0;
				double BestMove = 1e18, MoveX = 0, MoveY = 0;
				for (const NearEntity& E : Ents)
					if (NearZone::keySource(E.key) == NearSource::Formazione)
					{
						++Units;
						Moving += E.moving;
						const double D = FMath::Square(E.x - DroneX) + FMath::Square(E.y - DroneY);
						if (E.moving && D < BestMove) { BestMove = D; MoveX = E.x; MoveY = E.y; }
					}
				{
					float Rpm = 0.f;
					const float Lv = EngineLevelAt(FVector((DroneX - kMapHalf) * 100.0, -(DroneY - kMapHalf) * 100.0, GroundZ * 100.0 + 2000.0), Rpm);   // venti metri sopra il suolo
					if (Lv > 0.f) UE_LOG(LogMelWorld, Display, TEXT("Melchior: motori dei mezzi sentiti dal drone: livello %.2f, %.0f giri"), Lv, Rpm);
				}
				if (Moving > 0) UE_LOG(LogMelWorld, Display, TEXT("Melchior: il mezzo in movimento più vicino è a %.0f m, in (%.0f, %.0f) m di mappa, cioè (%.0f, %.0f) del simulatore"), FMath::Sqrt(BestMove), MoveX, MoveY, MoveX - 16002.0, MoveY - 16002.0);
				UE_LOG(LogMelWorld, Display, TEXT("Melchior: formazioni in vista: %d mezzi e posizioni, %d in movimento; difesa aerea in servizio più vicina al drone: %.0f m"), Units, Moving,
					   NearestAirDefenceM(DroneX, DroneY));
			}
		}
	}
	// Registro di prova (-MelFps): quante entità sono state posate e la più vicina al drone.
	if (LogTimer + DeltaTime >= 30.0 && FParse::Param(FCommandLine::Get(), TEXT("MelFps")))
	{
		int32 Placed = 0;
		for (auto& B : Batches) Placed += B.Value.Num();
		double Best = 1e18;
		const NearEntity* Closest = nullptr;
		for (const NearEntity& E : Ents)
		{
			const double D = FMath::Square(E.x - DroneX) + FMath::Square(E.y - DroneY);
			if (D < Best) { Best = D; Closest = &E; }
		}
		if (Closest)
			UE_LOG(LogMelWorld, Display, TEXT("Melchior: zona vicina: %d entità, %d posate; la più vicina è %s a %.0f m (mappa %.0f, %.0f)"), NearCount, Placed,
				   UTF8_TO_TCHAR(nearKindName(Closest->kind)), FMath::Sqrt(Best), Closest->x, Closest->y);
	}
	// I bersagli colpiti che in questo fotogramma non sono stati disegnati (usciti dalla zona) si nascondono.
	if (Hits)
		for (auto& Vp : Hits->Visuals)
			if (Vp.Value.Seen != NearFrame)
			{
				for (UStaticMeshComponent* C : Vp.Value.Comps) if (C) C->SetVisibility(false);
				for (UStaticMeshComponent* C : Vp.Value.Smoke) if (C) C->SetVisibility(false);
				for (UStaticMeshComponent* C : Vp.Value.Flame) if (C) C->SetVisibility(false);
			}
	for (auto& Pair : NearComponents)
	{
		UInstancedStaticMeshComponent* C = Pair.Value.Get();
		if (!C) continue;
		const TArray<FTransform>* T = Batches.Find(C);
		const int32 Want = T ? T->Num() : 0;
		if (Want != C->GetInstanceCount())
		{
			C->ClearInstances();
			if (Want > 0) C->AddInstances(*T, false, true, false);
		}
		else if (Want > 0)
			C->BatchUpdateInstancesTransforms(0, *T, true, true, false);
	}
}

// ---------------------------------------------------------------- Terreno come schermo radio

bool UMelWorldSubsystem::CoarseGround(double MapX, double MapY, double& OutZ) const
{
	if (DemN <= 0) return false;
	// Interpolazione bilineare fra i centri delle celle.
	const double Fx = FMath::Clamp(MapX / DemStep - 0.5, 0.0, DemN - 1.001), Fy = FMath::Clamp(MapY / DemStep - 0.5, 0.0, DemN - 1.001);
	const int32 Ix = static_cast<int32>(Fx), Iy = static_cast<int32>(Fy);
	const double Tx = Fx - Ix, Ty = Fy - Iy;
	auto Q = [&](int32 X, int32 Y) { return DemQ[Y * DemN + X] * 0.1; };
	OutZ = FMath::Lerp(FMath::Lerp(Q(Ix, Iy), Q(Ix + 1, Iy), Tx), FMath::Lerp(Q(Ix, Iy + 1), Q(Ix + 1, Iy + 1), Tx), Ty);
	return true;
}

double UMelWorldSubsystem::PathLossDb(const mfm::Vec3& From, const mfm::Vec3& To, double FreqHz) const
{
	const double Dx = To.x - From.x, Dy = To.y - From.y, D = FMath::Sqrt(Dx * Dx + Dy * Dy);
	// Il risultato cambia poco in un quarto di secondo: si riusa per estremi entro 5 m e la stessa frequenza.
	auto Q5 = [](double V) { return static_cast<uint64>(static_cast<int64>(FMath::FloorToDouble(V / 5.0)) & 0xFFF); };
	const uint64 Key = ((Q5(From.x) << 52) | (Q5(From.y) << 40) | (Q5(To.x) << 28) | (Q5(To.y) << 16) | (Q5(From.z + To.z) << 4)) ^ (static_cast<uint64>(FreqHz / 1e6) * 0x9E3779B97F4A7C15ull);
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	if (const TPair<double, double>* Hit = PathCache.Find(Key))
		if (Now - Hit->Value < 0.25) return Hit->Key;
	if (PathCache.Num() > 4000) PathCache.Reset();

	mfm::PathProfile P;
	P.txAntenna = From.z;
	P.rxAntenna = To.z;
	// Campioni ogni 50 m circa (al più 400): dal trasmettitore al ricevitore, a passo costante.
	const int32 N = FMath::Clamp(static_cast<int32>(D / DemStep) + 2, 2, 400);
	P.samples.resize(N);
	for (int32 i = 0; i < N; ++i)
	{
		const double T = static_cast<double>(i) / (N - 1), Mx = From.x + Dx * T + kMapHalf, My = From.y + Dy * T + kMapHalf;
		double Z = 0.0;
		CoarseGround(Mx, My, Z);
		mfm::ProfileSample& S = P.samples[i];
		S.distance = D * T;
		S.terrain = Z;
		S.clutterTop = Z;
		// Bosco (chiome a ~14 m), ma non a ridosso degli estremi: a 50 m di passo la cella non dice se l'antenna è sotto gli alberi.
		const int32 Cx = FMath::Clamp(static_cast<int32>(Mx / DemStep), 0, DemN - 1), Cy = FMath::Clamp(static_cast<int32>(My / DemStep), 0, DemN - 1);
		if (DemC[Cy * DemN + Cx] == 1 && S.distance > 80.0 && D - S.distance > 80.0)
		{
			S.clutter = mfm::Clutter::Vegetation;
			S.clutterTop = Z + 14.0;
		}
	}
	// Il terreno agli estremi non può stare sopra le antenne (quote medie di cella contro quote vere).
	P.samples.front().terrain = P.samples.front().clutterTop = FMath::Min(P.samples.front().terrain, From.z - 0.5);
	P.samples.back().terrain = P.samples.back().clutterTop = FMath::Min(P.samples.back().terrain, To.z - 0.5);
	const mel::world::Season Se = MelWorld ? MelWorld->calendar().now().season : mel::world::Season::Estate;
	const bool bBare = Se == mel::world::Season::Inverno || Se == mel::world::Season::Fango;
	const double Loss = mfm::profileLoss(P, FreqHz, bBare ? mfm::Season::Winter : mfm::Season::Summer).totalDb;
	PathCache.Add(Key, TPair<double, double>(Loss, Now));
	return Loss;
}
