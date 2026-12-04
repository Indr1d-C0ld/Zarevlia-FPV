// Statistiche e achievements nel gioco (design/02, piano M5–M6): il motore `stats/` con il catalogo del repository, un
// profilo salvato sul disco e gli eventi pubblicati dai sistemi di gioco. Nessun servizio esterno.
#pragma once
#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "MelStatsSubsystem.generated.h"

namespace mel { struct Catalog; class StatsEngine; }

// Avviso da mostrare al giocatore: un achievement sbloccato o un grado raggiunto.
// Righe per le schermate (piano M5–M6).
struct FMelStatRow { FString Category, Name, Value, Id, Record; };   // Record: quando e con quale drone è stato fatto il primato (solo carriera)
struct FMelAchRow { FString Category, Title, Detail, ProgressText; int32 Points = 0; bool bUnlocked = false; float Progress = -1.f; };

// Riassunto della carriera di un profilo, per il confronto fra profili.
struct FMelProfileSummary { FString Name, Rank, FlightTime; int32 Points = 0, Unlocked = 0, Sorties = 0, Hits = 0, Missions = 0; bool bCurrent = false; };

// Riepilogo dell'ultima sortita conclusa: le statistiche della sortita che hanno un valore e ciò che si è sbloccato.
struct FMelSortieSummary { bool bValid = false, bLost = false, bAssisted = false; FString When; TArray<FMelStatRow> Rows; TArray<FString> Unlocks; int32 Points = 0; };

struct FMelStatsNotice { FString Title, Detail; int32 Points = 0; bool bRank = false; };

UCLASS()
class UMelStatsSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// Un evento di gioco: nome del catalogo (per esempio Flight.Takeoff), valore, attributi di testo e numerici.
	void Event(const TCHAR* Tag, double Value = 1.0, const TMap<FString, FString>& Text = TMap<FString, FString>(), const TMap<FString, double>& Numbers = TMap<FString, double>());
	void BeginSortie(const TMap<FString, FString>& Context);
	void EndSortie(bool bDroneLost);
	void BeginMission(const TMap<FString, FString>& Context);
	void EndMission();
	bool InSortie() const { return bSortie; }
	// Una campagna nuova: l'ambito «campagna» delle statistiche riparte da zero.
	void RestartCampaign(const FString& Id);

	// Avvisi accumulati dall'ultima lettura (sblocchi e gradi).
	TArray<FMelStatsNotice> TakeNotices();
	int32 Points() const;
	int32 Unlocked() const;
	FString RankName() const;
	FString ProfileName() const { return Profile; }
	// Valore di una statistica in carriera (per le prove e le schermate); falso se non c'è.
	bool CareerValue(const TCHAR* Stat, double& Out) const;
	bool Save();
	// Scrive carriera.csv e carriera.json nella cartella del profilo; restituisce la cartella, vuota se non riesce.
	FString Export();
	// Tutte le statistiche di carriera con il loro valore scritto per esteso, e tutti gli achievements.
	TArray<FMelStatRow> StatRows(int32 Scope = 3) const;   // 0 sortita, 1 missione, 2 sessione, 3 carriera, 4 campagna
	// Ripartizione di una statistica lungo le sue dimensioni (drone, modalità, luce…): Category è la dimensione, Name il valore.
	TArray<FMelStatRow> Breakdown(const FString& StatId, int32 Scope = 3) const;
	const FMelSortieSummary& LastSortie() const { return Sortie; }
	int32 SortieCount() const { return SortiesEnded; }
	TArray<FMelAchRow> AchievementRows() const;
	// Legge la carriera di ogni profilo del computer (quello in uso dalla memoria, gli altri dal disco).
	TArray<FMelProfileSummary> ProfileSummaries() const;
	bool IsPersistent() const { return bPersistent; }

private:
	mel::Catalog* Catalog = nullptr;
	mel::StatsEngine* Engine = nullptr;
	FString Profile = TEXT("Operatore");
	FString SavePath() const;
	bool bPersistent = true, bSortie = false, bMission = false;
	FTSTicker::FDelegateHandle Ticker;
	double SaveClock = 0.0;
	TArray<FMelStatsNotice> Notices;
	FMelSortieSummary Sortie;
	TArray<FString> SortieUnlocks;
	int32 SortiePoints = 0, SortiesEnded = 0;
	void Collect();
};
