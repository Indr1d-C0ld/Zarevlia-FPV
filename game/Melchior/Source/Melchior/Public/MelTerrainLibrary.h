// Strumenti del terreno per gli script dell'editor (Python): crea un Landscape dal terreno esportato da
// tools/terrain/export_tile.py (uint16 little-endian, riga 0 = nord), le istanze di alberi e acqua, e regola lo
// streaming di World Partition.
#pragma once
#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "MelTerrainLibrary.generated.h"

class UStaticMesh;

UCLASS()
class MELCHIOR_API UMelTerrainLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	// Solo nell'editor. Size: vertici per lato; SectionQuads: quad per sezione (componenti da 2 × 2 sezioni: 63 per il
	// riquadro di 4 km a 1 m, 127 per la mappa intera a 2 m); StepCm: passo fra i vertici; OffsetCm: posizione x e y
	// dell'angolo nord-ovest. MaterialPath (facoltativo): materiale con un nodo di fusione degli strati; LayerNames e
	// LayerFiles: strati e pesi 0–255 a 8 bit sulla stessa griglia. Gli oggetti degli strati stanno in
	// /Game/Terreno/Strati. GridSizeComponents > 0 in un mondo con World Partition: Landscape diviso in parti caricate a
	// richiesta di quel numero di componenti per lato.
	UFUNCTION(BlueprintCallable, Category = "Melchior|Terreno")
	static bool ImportHeightmapTile(const FString& R16Path, int32 Size, int32 SectionQuads, float StepCm, float OffsetCm, float ScaleZ,
									float ActorZcm, const FString& Label, const FString& MaterialPath, const TArray<FString>& LayerNames,
									const TArray<FString>& LayerFiles, int32 GridSizeComponents);

	// Alberi segnaposto da un file CSV (x, y, z in cm, altezza e diametro della chioma in m, rotazione in gradi): tronchi e
	// chiome come istanze. CellSizeCm > 0: un attore per cella (necessario per lo streaming di World Partition),
	// altrimenti un solo attore. Restituisce il numero di alberi.
	UFUNCTION(BlueprintCallable, Category = "Melchior|Terreno")
	static int32 SpawnTrees(const FString& CsvPath, const FString& TrunkMesh, const FString& CrownMesh, const FString& TrunkMaterial,
							const FString& CrownMaterial, const FString& Label, float CellSizeCm);

	// Alberi veri (tools/models): CSV come per SpawnTrees con una settima colonna, l'indice del modello in Meshes. Scala
	// uniforme all'altezza dell'albero (i modelli sono alti 1 m), un insieme di istanze per modello, celle come sopra.
	UFUNCTION(BlueprintCallable, Category = "Melchior|Terreno")
	static int32 SpawnTreeModels(const FString& CsvPath, const TArray<FString>& Meshes, const FString& Label, float CellSizeCm, float CullDistanceCm);

	// Istanze di una forma da un CSV "x,y,z,sx,sy,sz[,yaw[,pitch,roll]]" (posizione in cm, scala della forma, rotazione
	// facoltativa in gradi), senza collisioni; celle come per SpawnTrees. CullDistanceCm > 0: non si disegnano oltre.
	UFUNCTION(BlueprintCallable, Category = "Melchior|Terreno")
	static int32 SpawnInstances(const FString& CsvPath, const FString& Mesh, const FString& Material, const FString& Label, float CellSizeCm,
								float CullDistanceCm = 0.f);

	// Dimensioni a schermo dei passaggi fra i livelli di dettaglio di una mesh (solo editor; il sottosistema dell'editor
	// delle mesh non è caricato negli script senza finestra).
	UFUNCTION(BlueprintCallable, Category = "Melchior|Terreno")
	static bool SetLodScreenSizes(UStaticMesh* Mesh, const TArray<float>& ScreenSizes);

	// Copia il LOD0 di ciascuna mesh di Lods come LOD 1, 2, … di Mesh, poi fissa le dimensioni a schermo dei passaggi.
	// Restituisce il numero di livelli della mesh. Solo editor (carica il modulo dell'editor delle mesh).
	UFUNCTION(BlueprintCallable, Category = "Melchior|Terreno")
	static int32 SetLodsFromMeshes(UStaticMesh* Mesh, const TArray<UStaticMesh*>& Lods, const TArray<float>& ScreenSizes);

	// Streaming di World Partition del livello aperto: dimensione delle celle e distanza di caricamento della griglia
	// principale (le partizioni degli HLOD restano come sono). Restituisce il numero di partizioni modificate.
	UFUNCTION(BlueprintCallable, Category = "Melchior|Terreno")
	static int32 ConfigureStreaming(int32 CellSizeCm, int32 LoadingRangeCm);
};
