#include "MelTerrainLibrary.h"
#include "Misc/FileHelper.h"
#if WITH_EDITOR
#include "AssetRegistry/AssetRegistryModule.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Editor.h"
#include "Modules/ModuleManager.h"
#include "StaticMeshEditorSubsystem.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Landscape.h"
#include "LandscapeInfo.h"
#include "LandscapeLayerInfoObject.h"
#include "LandscapeComponent.h"
#include "LandscapeSubsystem.h"
#include "UObject/UObjectHash.h"
#include "GameFramework/WorldSettings.h"
#include "WorldPartition/WorldPartition.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace
{
	// Oggetto dello strato salvato come asset (riusato se esiste già).
	ULandscapeLayerInfoObject* LayerInfoFor(const FString& Name)
	{
		const FString PackageName = TEXT("/Game/Terreno/Strati/LI_") + Name;
		const FString ObjectPath = PackageName + TEXT(".LI_") + Name;
		if (ULandscapeLayerInfoObject* Existing = LoadObject<ULandscapeLayerInfoObject>(nullptr, *ObjectPath, nullptr, LOAD_NoWarn | LOAD_Quiet))
			return Existing;
		UPackage* Package = CreatePackage(*PackageName);
		ULandscapeLayerInfoObject* Info = NewObject<ULandscapeLayerInfoObject>(Package, FName(*(TEXT("LI_") + Name)), RF_Public | RF_Standalone);
		Info->LayerName = FName(*Name);
		FAssetRegistryModule::AssetCreated(Info);
		Package->MarkPackageDirty();
		FSavePackageArgs Args;
		Args.TopLevelFlags = RF_Public | RF_Standalone;
		UPackage::SavePackage(Package, Info, *FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension()), Args);
		return Info;
	}
}
#endif

bool UMelTerrainLibrary::ImportHeightmapTile(const FString& R16Path, int32 Size, int32 SectionQuads, float StepCm, float OffsetCm, float ScaleZ,
											 float ActorZcm, const FString& Label, const FString& MaterialPath, const TArray<FString>& LayerNames,
											 const TArray<FString>& LayerFiles, int32 GridSizeComponents)
{
#if WITH_EDITOR
	const int64 Count = int64(Size) * Size;
	if ((Size - 1) % (2 * SectionQuads) != 0)
	{
		UE_LOG(LogTemp, Error, TEXT("Melchior: %d vertici non si dividono in componenti da 2 × 2 sezioni di %d quad"), Size, SectionQuads);
		return false;
	}
	TArray64<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *R16Path) || Bytes.Num() != Count * 2)
	{
		UE_LOG(LogTemp, Error, TEXT("Melchior: terreno %s mancante o di dimensione errata (%lld byte, attesi %lld)"), *R16Path, Bytes.Num(), Count * 2);
		return false;
	}
	TArray<uint16> Heights;
	Heights.SetNumUninitialized(Count);
	FMemory::Memcpy(Heights.GetData(), Bytes.GetData(), Bytes.Num());
	Bytes.Empty();

	TArray<FLandscapeImportLayerInfo> ImportLayers;
	TArray<ULandscapeLayerInfoObject*> LayerInfos;
	for (int32 i = 0; i < LayerNames.Num() && i < LayerFiles.Num(); ++i)
	{
		FLandscapeImportLayerInfo Layer{FName(*LayerNames[i])};
		if (!FFileHelper::LoadFileToArray(Layer.LayerData, *LayerFiles[i]) || Layer.LayerData.Num() != Count)
		{
			UE_LOG(LogTemp, Error, TEXT("Melchior: strato %s mancante o di dimensione errata"), *LayerFiles[i]);
			for (ULandscapeLayerInfoObject* L : LayerInfos) L->RemoveFromRoot();
			return false;
		}
		Layer.LayerInfo = LayerInfoFor(LayerNames[i]);
		// Protetto dal garbage collector finché il Landscape non lo referenzia: qui lo tiene solo un puntatore semplice.
		Layer.LayerInfo->AddToRoot();
		LayerInfos.Add(Layer.LayerInfo);
		ImportLayers.Add(MoveTemp(Layer));
	}

	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	ALandscape* Landscape = World ? World->SpawnActor<ALandscape>(FVector(OffsetCm, OffsetCm, ActorZcm), FRotator::ZeroRotator) : nullptr;
	if (!Landscape)
	{
		for (ULandscapeLayerInfoObject* L : LayerInfos) L->RemoveFromRoot();
		return false;
	}
	Landscape->SetActorRelativeScale3D(FVector(StepCm, StepCm, ScaleZ));
	// Niente strati di modifica (è il valore predefinito, qui reso esplicito): il terreno nasce dalla pipeline, non si
	// dipinge a mano, e con gli strati di modifica i pesi finali li ricompone il ciclo dell'editor, assente in uno script.
	Landscape->bCanHaveLayersContent = false;
	if (!MaterialPath.IsEmpty())
	{
		if (UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, *MaterialPath)) Landscape->LandscapeMaterial = Material;
		else UE_LOG(LogTemp, Warning, TEXT("Melchior: materiale %s non trovato"), *MaterialPath);
	}

	TMap<FGuid, TArray<uint16>> HeightData;
	HeightData.Add(FGuid(), MoveTemp(Heights));
	TMap<FGuid, TArray<FLandscapeImportLayerInfo>> Layers;
	Layers.Add(FGuid(), MoveTemp(ImportLayers));
	// I target layer vanno registrati prima di Import: senza, la correzione dei pesi che il motore esegue durante
	// l'importazione (FixupWeightmaps) li considera strati inutilizzati e li cancella ("Rimosso il livello di weightmap
	// inutilizzato" nel registro della mappa).
	for (int32 i = 0; i < LayerInfos.Num(); ++i)
		Landscape->AddTargetLayer(FName(*LayerNames[i]), FLandscapeTargetLayerSettings(LayerInfos[i], LayerFiles[i]), false);
	Landscape->Import(FGuid::NewGuid(), 0, 0, Size - 1, Size - 1, 2, SectionQuads, HeightData, nullptr, Layers,
					  ELandscapeImportAlphamapType::Additive, TArrayView<const FLandscapeLayer>());
	Landscape->SetActorLabel(Label);
	if (ULandscapeInfo* Info = Landscape->GetLandscapeInfo()) Info->UpdateLayerInfoMap(Landscape);
	// Controllo: i pesi devono arrivare a tutti i componenti.
	int32 WithLayers = 0;
	for (ULandscapeComponent* Comp : Landscape->LandscapeComponents)
		if (Comp->GetWeightmapLayerAllocations().Num() > 0) ++WithLayers;
	if (LayerInfos.Num() > 0 && WithLayers < Landscape->LandscapeComponents.Num())
		UE_LOG(LogTemp, Warning, TEXT("Melchior: solo %d componenti su %d hanno gli strati"), WithLayers, Landscape->LandscapeComponents.Num());
	const int32 Components = Landscape->LandscapeComponents.Num();
	// World Partition: Landscape diviso in parti caricate a richiesta (come fa lo strumento "Nuovo Landscape").
	if (GridSizeComponents > 0 && World->GetWorldPartition())
	{
		if (ULandscapeInfo* Info = Landscape->GetLandscapeInfo())
			World->GetSubsystem<ULandscapeSubsystem>()->ChangeGridSize(Info, GridSizeComponents);
	}
	for (ULandscapeLayerInfoObject* L : LayerInfos) L->RemoveFromRoot();
	UE_LOG(LogTemp, Display, TEXT("Melchior: Landscape '%s' creato da %s (%d × %d vertici, %d componenti, %d strati, parti di %d componenti)"), *Label,
		   *R16Path, Size, Size, Components, LayerNames.Num(), GridSizeComponents);
	return true;
#else
	return false;
#endif
}

#if WITH_EDITOR
namespace
{
	struct FInstanceSet
	{
		const TCHAR* Name;
		UStaticMesh* Mesh;
		UMaterialInterface* Material;
		double CullCm;  // 0 = nessun limite
		TArray<FTransform> Transforms;
	};

	// Attori con le istanze: uno solo all'origine, oppure uno per cella di CellCm al centro della cella (World Partition
	// carica un attore in base ai suoi limiti: con un solo attore grande quanto la mappa non ci sarebbe streaming).
	int32 SpawnSets(UWorld* World, const FString& Label, double CellCm, TArray<FInstanceSet>& Sets)
	{
		TMap<FIntPoint, TArray<TArray<FTransform>>> Buckets;
		for (int32 s = 0; s < Sets.Num(); ++s)
			for (const FTransform& T : Sets[s].Transforms)
			{
				const FVector P = T.GetLocation();
				const FIntPoint Key = CellCm > 0 ? FIntPoint(FMath::FloorToInt(P.X / CellCm), FMath::FloorToInt(P.Y / CellCm)) : FIntPoint(0, 0);
				TArray<TArray<FTransform>>& B = Buckets.FindOrAdd(Key);
				B.SetNum(Sets.Num());
				B[s].Add(T);
			}
		for (auto& [Key, PerSet] : Buckets)
		{
			const FVector Origin = CellCm > 0 ? FVector((Key.X + 0.5) * CellCm, (Key.Y + 0.5) * CellCm, 0.0) : FVector::ZeroVector;
			AActor* Actor = World->SpawnActor<AActor>(Origin, FRotator::ZeroRotator);
			USceneComponent* Root = NewObject<USceneComponent>(Actor, TEXT("Radice"));
			Actor->SetRootComponent(Root);
			Actor->AddInstanceComponent(Root);
			Root->SetWorldLocation(Origin);
			Root->RegisterComponent();
			for (int32 s = 0; s < Sets.Num(); ++s)
			{
				if (PerSet[s].IsEmpty()) continue;
				// Mesh Nanite: componente istanziato semplice (l'albero di culling dei gerarchici non serve a Nanite e costa
				// sulla CPU per ogni istanza); mesh tradizionali: gerarchico, con il culling per distanza.
				const bool bNanite = Sets[s].Mesh->IsNaniteEnabled();
				UInstancedStaticMeshComponent* C = bNanite ? NewObject<UInstancedStaticMeshComponent>(Actor, Sets[s].Name)
														   : NewObject<UHierarchicalInstancedStaticMeshComponent>(Actor, Sets[s].Name);
				C->SetStaticMesh(Sets[s].Mesh);
				if (Sets[s].Material) C->SetMaterial(0, Sets[s].Material);
				C->SetCollisionEnabled(ECollisionEnabled::NoCollision);  // gli urti li gestirà il simulatore
				if (Sets[s].CullCm > 0) C->SetCullDistances(0, Sets[s].CullCm);
				C->SetupAttachment(Root);
				Actor->AddInstanceComponent(C);
				C->RegisterComponent();
				for (FTransform& T : PerSet[s]) T.AddToTranslation(-Origin);
				C->AddInstances(PerSet[s], false);  // relative all'attore
			}
			Actor->SetActorLabel(CellCm > 0 ? FString::Printf(TEXT("%s_%d_%d"), *Label, Key.X, Key.Y) : Label);
			Actor->SetFolderPath(FName(*Label));
		}
		return Buckets.Num();
	}

	bool ReadCsv(const FString& Path, TFunctionRef<void(const TArray<double>&)> Row)
	{
		TArray<FString> Lines;
		if (!FFileHelper::LoadFileToStringArray(Lines, *Path)) return false;
		TArray<FString> F;
		TArray<double> V;
		for (const FString& Line : Lines)
		{
			Line.ParseIntoArray(F, TEXT(","));
			if (F.Num() < 6) continue;
			V.SetNum(F.Num());
			for (int32 i = 0; i < F.Num(); ++i) V[i] = FCString::Atod(*F[i]);
			Row(V);
		}
		return true;
	}
}
#endif

int32 UMelTerrainLibrary::SpawnTrees(const FString& CsvPath, const FString& TrunkMesh, const FString& CrownMesh, const FString& TrunkMaterial,
									 const FString& CrownMaterial, const FString& Label, float CellSizeCm)
{
#if WITH_EDITOR
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	UStaticMesh* Trunk = LoadObject<UStaticMesh>(nullptr, *TrunkMesh);
	UStaticMesh* Crown = LoadObject<UStaticMesh>(nullptr, *CrownMesh);
	if (!World || !Trunk || !Crown) return 0;
	TArray<FInstanceSet> Sets;
	// Distanze di disegno: un tronco di 35 cm sparisce oltre ~1 km, una chioma oltre ~3 km è un punto di pochi pixel. Con
	// 2 milioni di alberi disegnarli fino a 6 km costava un terzo del fotogramma.
	Sets.Add({TEXT("Tronchi"), Trunk, LoadObject<UMaterialInterface>(nullptr, *TrunkMaterial), 120000.0, {}});  // 1,2 km
	Sets.Add({TEXT("Chiome"), Crown, LoadObject<UMaterialInterface>(nullptr, *CrownMaterial), 350000.0, {}});   // 3,5 km
	const bool bRead = ReadCsv(CsvPath, [&](const TArray<double>& V)
	{
		const double X = V[0], Y = V[1], Z = V[2], H = V[3], D = V[4], Yaw = V[5];
		// Le forme di base misurano 1 m con l'origine al centro: tronco per il primo 45% dell'altezza, chioma sopra.
		const double TrunkH = 0.45 * H;
		Sets[0].Transforms.Add(FTransform(FRotator(0, Yaw, 0), FVector(X, Y, Z + TrunkH * 50.0), FVector(0.35, 0.35, TrunkH)));
		Sets[1].Transforms.Add(FTransform(FRotator(0, Yaw, 0), FVector(X, Y, Z + 0.65 * H * 100.0), FVector(D, D, 0.7 * H)));
	});
	if (!bRead) return 0;
	const int32 Actors = SpawnSets(World, Label, CellSizeCm, Sets);
	UE_LOG(LogTemp, Display, TEXT("Melchior: %d alberi da %s in %d attori"), Sets[0].Transforms.Num(), *CsvPath, Actors);
	return Sets[0].Transforms.Num();
#else
	return 0;
#endif
}

int32 UMelTerrainLibrary::SpawnTreeModels(const FString& CsvPath, const TArray<FString>& Meshes, const FString& Label, float CellSizeCm,
										  float CullDistanceCm)
{
#if WITH_EDITOR
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!World || Meshes.IsEmpty()) return 0;
	TArray<FInstanceSet> Sets;
	static TArray<FString> Names;   // i nomi dei componenti devono vivere quanto il passo di creazione
	Names.Reset();
	for (int32 i = 0; i < Meshes.Num(); ++i) Names.Add(FString::Printf(TEXT("Albero_%d"), i));
	for (int32 i = 0; i < Meshes.Num(); ++i)
	{
		UStaticMesh* M = LoadObject<UStaticMesh>(nullptr, *Meshes[i]);
		if (!M)
		{
			UE_LOG(LogTemp, Error, TEXT("Melchior: modello %s non trovato"), *Meshes[i]);
			return 0;
		}
		Sets.Add({*Names[i], M, nullptr, double(CullDistanceCm), {}});
	}
	int32 Trees = 0;
	const bool bRead = ReadCsv(CsvPath, [&](const TArray<double>& V)
	{
		const int32 K = V.Num() > 6 ? FMath::Clamp(int32(V[6]), 0, Meshes.Num() - 1) : 0;
		// Scala orizzontale un po' diversa da albero ad albero (dal diametro della chioma del CSV), per variare la sagoma.
		const double H = V[3];
		const double F = FMath::Clamp(V[4] / FMath::Max(H, 1.0) / 0.425, 0.8, 1.2);
		Sets[K].Transforms.Add(FTransform(FRotator(0, V[5], 0), FVector(V[0], V[1], V[2]), FVector(H * F, H * F, H)));
		++Trees;
	});
	if (!bRead) return 0;
	const int32 Actors = SpawnSets(World, Label, CellSizeCm, Sets);
	UE_LOG(LogTemp, Display, TEXT("Melchior: %d alberi veri da %s, %d modelli, %d attori"), Trees, *CsvPath, Meshes.Num(), Actors);
	return Trees;
#else
	return 0;
#endif
}

int32 UMelTerrainLibrary::SpawnInstances(const FString& CsvPath, const FString& MeshPath, const FString& MaterialPath, const FString& Label, float CellSizeCm,
										 float CullDistanceCm)
{
#if WITH_EDITOR
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *MeshPath);
	if (!World || !Mesh) return 0;
	TArray<FInstanceSet> Sets;
	Sets.Add({TEXT("Istanze"), Mesh, LoadObject<UMaterialInterface>(nullptr, *MaterialPath), double(CullDistanceCm), {}});
	if (!ReadCsv(CsvPath, [&](const TArray<double>& V)
		{
			// Colonne facoltative: direzione, beccheggio e rollio in gradi (il rollio serve ai tetti a falde: un cubo ruotato di 45°).
			const double Yaw = V.Num() > 6 ? V[6] : 0.0, PitchDeg = V.Num() > 7 ? V[7] : 0.0, RollDeg = V.Num() > 8 ? V[8] : 0.0;
			Sets[0].Transforms.Add(FTransform(FRotator(PitchDeg, Yaw, RollDeg), FVector(V[0], V[1], V[2]), FVector(V[3], V[4], V[5])));
		}))
		return 0;
	const int32 Actors = SpawnSets(World, Label, CellSizeCm, Sets);
	UE_LOG(LogTemp, Display, TEXT("Melchior: %d istanze di %s da %s in %d attori"), Sets[0].Transforms.Num(), *MeshPath, *CsvPath, Actors);
	return Sets[0].Transforms.Num();
#else
	return 0;
#endif
}

bool UMelTerrainLibrary::SetLodScreenSizes(UStaticMesh* Mesh, const TArray<float>& ScreenSizes)
{
#if WITH_EDITOR
	if (!Mesh) return false;
	Mesh->Modify();
	Mesh->bAutoComputeLODScreenSize = false;
	for (int32 i = 0; i < Mesh->GetNumSourceModels() && i < ScreenSizes.Num(); ++i)
		Mesh->GetSourceModel(i).ScreenSize.Default = ScreenSizes[i];
	Mesh->PostEditChange();
	return true;
#else
	return false;
#endif
}

int32 UMelTerrainLibrary::SetLodsFromMeshes(UStaticMesh* Mesh, const TArray<UStaticMesh*>& Lods, const TArray<float>& ScreenSizes)
{
#if WITH_EDITOR
	if (!Mesh || !GEditor) return 0;
	FModuleManager::Get().LoadModuleChecked<IModuleInterface>(TEXT("StaticMeshEditor"));
	UStaticMeshEditorSubsystem* S = GEditor->GetEditorSubsystem<UStaticMeshEditorSubsystem>();
	if (!S)
	{
		UE_LOG(LogTemp, Error, TEXT("Melchior: sottosistema dell'editor delle mesh non disponibile"));
		return Mesh->GetNumSourceModels();
	}
	for (int32 i = 0; i < Lods.Num(); ++i)
		if (Lods[i]) S->SetLodFromStaticMesh(Mesh, i + 1, Lods[i], 0, true);
	S->SetLodScreenSizes(Mesh, ScreenSizes);
	return Mesh->GetNumSourceModels();
#else
	return 0;
#endif
}

int32 UMelTerrainLibrary::ConfigureStreaming(int32 CellSizeCm, int32 LoadingRangeCm)
{
#if WITH_EDITOR
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	UWorldPartition* WP = World ? World->GetWorldPartition() : nullptr;
	UClass* GridClass = FindObject<UClass>(nullptr, TEXT("/Script/Engine.RuntimePartitionLHGrid"));
	if (!WP || !GridClass) return 0;
	// Le partizioni non espongono questi campi in C++: si impostano con la riflessione, solo sulla griglia principale.
	int32 Changed = 0;
	ForEachObjectWithOuter(WP, [&](UObject* Obj)
	{
		if (!Obj->IsA(GridClass)) return;
		UClass* C = Obj->GetClass();
		const FIntProperty* Hlod = CastField<FIntProperty>(C->FindPropertyByName(TEXT("HLODIndex")));
		if (Hlod && Hlod->GetPropertyValue_InContainer(Obj) != INDEX_NONE) return;
		const FNumericProperty* Cell = CastField<FNumericProperty>(C->FindPropertyByName(TEXT("CellSize")));
		const FNumericProperty* Range = CastField<FNumericProperty>(C->FindPropertyByName(TEXT("LoadingRange")));
		if (!Cell || !Range) return;
		Obj->Modify();
		Cell->SetIntPropertyValue(Cell->ContainerPtrToValuePtr<void>(Obj), int64(CellSizeCm));
		Range->SetIntPropertyValue(Range->ContainerPtrToValuePtr<void>(Obj), int64(LoadingRangeCm));
		UE_LOG(LogTemp, Display, TEXT("Melchior: streaming %s: celle di %d m, caricamento entro %d m"), *Obj->GetName(), CellSizeCm / 100,
			   LoadingRangeCm / 100);
		++Changed;
	}, true);
	if (Changed) World->GetWorldSettings()->MarkPackageDirty();
	return Changed;
#else
	return 0;
#endif
}
