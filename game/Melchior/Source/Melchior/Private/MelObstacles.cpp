#include "MelObstacles.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "MelCoords.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/UObjectIterator.h"

namespace
{
	// Forma di collisione di un modello, in metri del modello (prima della scala dell'istanza).
	struct FModelShape
	{
		mfm::ObstacleShape Shape = mfm::ObstacleShape::Box;
		mfm::ObstacleMaterial Material = mfm::ObstacleMaterial::Rigid;
		FVector Center, Half;
	};

	// Forme dei modelli procedurali (Content/Modelli/collisioni_*.json, scritti da tools/ue/import_models.py).
	const TMap<FName, TArray<FModelShape>>& ModelShapes()
	{
		static TMap<FName, TArray<FModelShape>> Table;
		static bool bLoaded = false;
		if (bLoaded) return Table;
		bLoaded = true;
		const FString Dir = FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Modelli"));
		TArray<FString> Files;
		IFileManager::Get().FindFiles(Files, *FPaths::Combine(Dir, TEXT("collisioni_*.json")), true, false);
		for (const FString& F : Files)
		{
			FString Text;
			if (!FFileHelper::LoadFileToString(Text, *FPaths::Combine(Dir, F))) continue;
			TSharedPtr<FJsonObject> Root;
			if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root) continue;
			for (const auto& [MeshName, Value] : Root->Values)
			{
				const TSharedPtr<FJsonObject>* Obj;
				const TArray<TSharedPtr<FJsonValue>>* List;
				if (!Value->TryGetObject(Obj) || !(*Obj)->TryGetArrayField(TEXT("forme"), List)) continue;
				TArray<FModelShape>& Shapes = Table.FindOrAdd(FName(*MeshName));
				for (const TSharedPtr<FJsonValue>& V : *List)
				{
					const TSharedPtr<FJsonObject> S = V->AsObject();
					FModelShape M;
					const FString Kind = S->GetStringField(TEXT("forma"));
					M.Shape = Kind == TEXT("cilindro") ? mfm::ObstacleShape::Cylinder : Kind == TEXT("cono") ? mfm::ObstacleShape::Cone : mfm::ObstacleShape::Box;
					M.Material = S->GetStringField(TEXT("materiale")) == TEXT("fogliame") ? mfm::ObstacleMaterial::Foliage : mfm::ObstacleMaterial::Rigid;
					const TArray<TSharedPtr<FJsonValue>>& C = S->GetArrayField(TEXT("centro"));
					const TArray<TSharedPtr<FJsonValue>>& H = S->GetArrayField(TEXT("mezze"));
					// Sistema del modello (x avanti, y sinistra, z su, m) → Unreal (y a destra, cm).
					M.Center = FVector(C[0]->AsNumber(), -C[1]->AsNumber(), C[2]->AsNumber()) * 100.0;
					M.Half = FVector(H[0]->AsNumber(), H[1]->AsNumber(), H[2]->AsNumber());
					Shapes.Add(M);
				}
			}
		}
		UE_LOG(LogTemp, Display, TEXT("Melchior: forme di collisione di %d modelli da %d file"), Table.Num(), Files.Num());
		return Table;
	}
}

void FMelObstacleGather::Gather(UWorld* World, const FVector& CenterCm, double RadiusM, double TimeS)
{
	Obstacles.clear();
	if (!World) return;
	if (TimeS - LastScanS > 1.0)
	{
		LastScanS = TimeS;
		Comps.Reset();
		for (TObjectIterator<UInstancedStaticMeshComponent> It; It; ++It)
		{
			UInstancedStaticMeshComponent* C = *It;
			if (C->GetWorld() != World || !C->IsRegistered() || !C->GetStaticMesh()) continue;
			const FString Mesh = C->GetStaticMesh()->GetName();
			if (Mesh == TEXT("Plane")) continue;   // acqua: la gestirà il simulatore a parte
			if (C->ComponentHasTag(TEXT("MelNonOstacolo"))) continue;   // pioggia, neve e altri effetti: non sono ostacoli
			Comps.Add(C);
		}
	}
	const TMap<FName, TArray<FModelShape>>& Models = ModelShapes();
	const double R = RadiusM * 100.0;
	for (const TWeakObjectPtr<UInstancedStaticMeshComponent>& W : Comps)
	{
		const UInstancedStaticMeshComponent* C = W.Get();
		if (!C || !C->IsRegistered()) continue;
		if (FVector::Dist(C->Bounds.Origin, CenterCm) > C->Bounds.SphereRadius + R) continue;
		const FName MeshName = C->GetStaticMesh()->GetFName();
		const TArray<FModelShape>* ModelList = Models.Find(MeshName);
		const FString Mesh = MeshName.ToString();
		mfm::ObstacleShape Shape = mfm::ObstacleShape::Box;
		if (Mesh == TEXT("Cylinder")) Shape = mfm::ObstacleShape::Cylinder;
		else if (Mesh == TEXT("Cone")) Shape = mfm::ObstacleShape::Cone;
		const mfm::ObstacleMaterial Mat = C->GetName().StartsWith(TEXT("Chiome")) ? mfm::ObstacleMaterial::Foliage : mfm::ObstacleMaterial::Rigid;
		for (const int32 I : C->GetInstancesOverlappingSphere(CenterCm, float(R), true))
		{
			FTransform T;
			if (!C->GetInstanceTransform(I, T, true)) continue;
			if (ModelList)
			{
				// Modello procedurale: le sue forme, trasformate come l'istanza.
				const FVector S = T.GetScale3D();
				for (const FModelShape& M : *ModelList)
				{
					mfm::Obstacle O;
					O.shape = M.Shape;
					O.material = M.Material;
					O.center = MelCoords::FromUnreal(T.TransformPosition(M.Center));
					O.orientation = MelCoords::FromUnreal(T.GetRotation());
					O.halfExtents = mfm::Vec3{M.Half.X * S.X, M.Half.Y * S.Y, M.Half.Z * S.Z};
					Obstacles.push_back(O);
				}
				continue;
			}
			const FVector S = T.GetScale3D() * 0.5;   // forme di base di 1 m: mezze dimensioni in metri
			mfm::Obstacle O;
			O.shape = Shape;
			O.material = Mat;
			O.center = MelCoords::FromUnreal(T.GetLocation());
			O.orientation = MelCoords::FromUnreal(T.GetRotation());
			O.halfExtents = mfm::Vec3{S.X, S.Y, S.Z};
			Obstacles.push_back(O);
		}
	}
}
