// Il nucleo del mondo (world/, design/08) dentro il gioco: fa avanzare tempo, meteo, villaggi e logistica, muove il
// sole, regola luce e foschia sul meteo e dà il vento al simulatore di volo. Il mondo si salva in Saved/Mondo.
#pragma once
#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "mfm/math.hpp"
#include "MelHit.h"
#include "MelWorldSubsystem.generated.h"

namespace mel::world { class World; class NearZone; class Missions; struct Mission; struct MissionFlight; }
namespace mfm { class WindField; class RadioEnvironment; }
class ADirectionalLight;
class ASkyLight;
class AExponentialHeightFog;
class AVolumetricCloud;
class UMaterialInstanceDynamic;
class UInstancedStaticMeshComponent;

UCLASS()
class MELCHIOR_API UMelWorldSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	UMelWorldSubsystem();
	virtual ~UMelWorldSubsystem() override;
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UMelWorldSubsystem, STATGROUP_Tickables); }

	// Il mondo (nullo se i dati non si sono caricati) e il campo di vento attuale per il simulatore di volo.
	mel::world::World* GetMelWorld() const { return MelWorld; }
	mfm::WindField* GetWindField() const { return Wind; }
	// Compensazione dell'esposizione (stop) per la telecamera FPV: il guadagno automatico al crepuscolo e di notte.
	float GetExposureBias() const { return ExposureBias; }
	// Entità visibili nella zona vicina in questo momento.
	UFUNCTION(BlueprintPure, Category = "Melchior|Mondo")
	int32 GetNearCount() const { return NearCount; }
	// Regole d'ingaggio: distanza (m) dal drone del civile e dell'osservatore MOI più vicini nella zona vicina
	// (un valore enorme se non ce ne sono entro 3 km).
	float GetNearestCivilianM() const { return NearestCivilianM; }
	float GetNearestMoiM() const { return NearestMoiM; }

	// Scala del tempo: 1 durante le sortite; a terra 1, 10, 60 o 360.
	UFUNCTION(BlueprintCallable, Category = "Melchior|Mondo")
	void SetTimeScale(float Scale);
	UFUNCTION(BlueprintPure, Category = "Melchior|Mondo")
	FString GetDateText() const;
	UFUNCTION(BlueprintPure, Category = "Melchior|Mondo")
	float GetLocalHour() const;
	UFUNCTION(BlueprintPure, Category = "Melchior|Mondo")
	float GetTemperatureC() const;
	UFUNCTION(BlueprintPure, Category = "Melchior|Mondo")
	float GetWindSpeed() const;
	UFUNCTION(BlueprintCallable, Category = "Melchior|Mondo")
	bool SaveWorld();

	// Mondo radio del simulatore (disturbatori e goniometri dagli attori elettronici del mondo); nullo senza mondo.
	mfm::RadioEnvironment* GetRadioEnvironment() const { return Radio; }
	// Perdita di percorso radio (dB) fra due punti del simulatore, col terreno e i boschi della mappa come schermo
	// (quote a 50 m di world/data/quote_50m.bin; profilo e diffrazione dal modello radio di sim/).
	double PathLossDb(const mfm::Vec3& From, const mfm::Vec3& To, double FreqHz) const;
	// Quota del terreno (m) in un punto della mappa dalle quote a bassa risoluzione; falso se mancano.
	bool CoarseGround(double MapX, double MapY, double& OutZ) const;
	// Posizione di una località in metri della mappa (x est, y nord). Falso se non esiste.
	bool GetPlacePosition(const FString& Name, double& OutX, double& OutY) const;
	// Il drone riferisce dove si trova e dove guarda (metri della mappa, x est e y nord): il sottosistema ne ricava
	// l'avanzamento dei compiti e la localizzazione ravvicinata dei disturbatori.
	void ReportDrone(double MapX, double MapY, double AltAglM, const FVector& CameraDirMap, double GroundSpeedMs, double GroundZM, double Dt);

	// Compiti della stazione di terra: scelta, accettazione, rifiuto.
	UFUNCTION(BlueprintCallable, Category = "Melchior|Compiti")
	void SelectNextTask();
	UFUNCTION(BlueprintCallable, Category = "Melchior|Compiti")
	bool AcceptSelectedTask();
	UFUNCTION(BlueprintCallable, Category = "Melchior|Compiti")
	bool DeclineSelectedTask();
	// Primo compito accettato: centro della zona (metri di mappa) e titolo. Falso se non ce n'è.
	bool GetAcceptedTask(double& OutMapX, double& OutMapY, FString& OutTitle) const;
	// Per la guida automatica delle prove: il compito accettato da fare adesso (un ingaggio per primo, se il drone ha
	// ancora il carico), con il raggio della zona e il tipo (indice di mel::world::TaskKind).
	bool GetGuideTask(bool bPreferEngage, double& OutMapX, double& OutMapY, double& OutRadius, int32& OutKind, FString& OutTitle) const;
	// Distanza dalla linea di contatto (m), positiva dalla parte dell'Unione.
	double OwnSideDistance(double MapX, double MapY) const;
	// Notte (sole sotto il crepuscolo civile) e visibilità del meteo, per l'esposizione dei velivoli.
	bool IsNight() const;
	// Punteggio del reparto: premi dei compiti completati meno il costo delle perdite.
	void GetScore(int32& OutScore, int32& OutTasksDone, int32& OutLosses) const;
	// Perdita di un mezzo del reparto: nel registro del mondo, con il costo in punti.
	void ReportLoss(const FString& Subject, int32 Points, const FString& Text);
	// Il carico sganciato a spoletta armata ha toccato terra in (MapX, MapY). Dentro la zona di un ingaggio accettato il
	// compito è completato (1), con un premio in più se un bersaglio di Kestria è stato colpito; un mezzo civile, degli
	// osservatori o proprio colpito è sempre una violazione (−2); con un ingaggio accettato ma fuori zona il compito fallisce ed è una violazione delle
	// regole d'ingaggio (0); senza alcun ingaggio accettato è una violazione più grave (−1). OutText descrive l'esito.
	int32 ReportDrop(double MapX, double MapY, const FMelHitView* Hit, FString& OutText);
	// Colpo sui mezzi e sugli apparati della zona vicina (design/13). Il tratto P0→P1 (Unreal, cm) è l'ultimo percorso
	// del carico o del drone: se attraversa l'ingombro di un bersaglio, il colpo è calcolato sulle sue parti; con
	// bAtGround, se non ne attraversa nessuno, vale il bersaglio più vicino entro il raggio dell'effetto d'area.
	// Vero se un bersaglio è stato raggiunto: OutView è il referto per lo schermo.
	// Il tratto attraversa l'ingombro di un mezzo o di un apparato posato in questo fotogramma (nessun danno: solo la domanda).
	bool SegmentHitsTarget(const FVector& P0, const FVector& P1) const;
	// Il mezzo di convoglio in vista più vicino a un punto (coordinate di Unreal); falso se non ce n'è (prove).
	bool NearestConvoyVehicle(const FVector& Near, FVector& OutPos) const;
	// LoadKind: 0 il carico leggero sganciato, 1 la carica d'urto portata sul bersaglio dal drone.
	bool ResolveHit(const FVector& P0, const FVector& P1, double SpeedMs, bool bAtGround, FMelHitView& OutView, int32 LoadKind = 0);
	const FMelHitView& GetLastHit() const { return LastHit; }
	// Missioni del reparto (design/14): l'ordine in corso o proposto, l'ultima conclusa con il suo debriefing.
	const mel::world::Mission* GetMission() const;
	const mel::world::Mission* GetLastMission() const;
	bool AcceptMission();
	bool DeclineMission();
	void SetMissionFlight(const mel::world::MissionFlight& Flight);
	// Punti colpiti durante la missione (m di mappa; Z = esito 0–3), per la carta del debriefing.
	const TArray<FVector>& GetMissionMarks() const { return MissionMarks; }
	// Secondi reali dell'ultima missione conclusa (0 = nessuna): l'HUD apre il debriefing quando cambia.
	double GetMissionConcludedAt() const { return MissionConcludedAt; }
	void GetBase(double& OutX, double& OutY) const { OutX = BaseMapX; OutY = BaseMapY; }
	// Distanza (m) del mezzo di difesa aerea di Kestria in servizio più vicino al punto, fra quelli della zona vicina; −1 se
	// non ce n'è. Uno messo fuori servizio dal reparto non conta più.
	double NearestAirDefenceM(double MapX, double MapY) const;
	bool ResolveBuildingHit(const FVector& P0, const FVector& P1, double SpeedMs, bool bAtGround, FMelHitView& OutView, int32 LoadKind = 0);
	// Prove: fa offrire subito un ingaggio e lo accetta. Falso se il mondo non ha un punto adatto (notte, nebbia).
	bool OfferEngagement();
	int32 GetViolations() const;
	double GetVisibilityM() const;
	double GetAirTempC() const;
	// Stato della campagna per la schermata delle statistiche globali: coppie voce e valore.
	TArray<TPair<FString, FString>> GlobalRows() const;
	// Righe per il pannello a schermo: stato del mondo, compiti (con distanza e rotta dal drone), ultimi eventi.
	UFUNCTION(BlueprintPure, Category = "Melchior|Mondo")
	FString GetWorldLine() const;
	TArray<FString> GetTaskLines(int32& OutSelectedLine) const;
	TArray<FString> GetRecentEvents(int32 Count) const;

private:
	void FindSceneActors();
	void ApplySky(bool bForce);
	void RefreshWind(bool bForce);
	void SyncRadio();
	void SetupWeatherVisuals();
	void UpdatePrecipitation(float DeltaTime);

	// Nuvole volumetriche e precipitazioni (istanze attorno alla telecamera).
	UPROPERTY()
	TObjectPtr<AVolumetricCloud> Clouds;
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> CloudMaterial;
	UPROPERTY()
	TObjectPtr<AActor> PrecipActor;
	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> Rain;
	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> Snow;
	// Zona vicina (design/10): mezzi, apparati e persone attorno al drone, come istanze per modello e fazione.
	void UpdateNearZone(float DeltaTime);
	UInstancedStaticMeshComponent* NearComponent(const TCHAR* Model, char Side);
	mel::world::NearZone* Near = nullptr;    // posseduto
	mel::world::Missions* Missions = nullptr;   // posseduto
	TArray<FVector> MissionMarks;
	double MissionConcludedAt = 0.0, MissionTestAt = -1.0, BaseMapX = 0.0, BaseMapY = 0.0;
	int32 MissionHistoryCount = 0, MissionAutoAccept = 0;   // 1 una missione qualsiasi, 2 con un ingaggio
	double LastMissionStamp = -1.0, MissionTestDelay = -1.0;
	UPROPERTY()
	TObjectPtr<AActor> NearActor;
	UPROPERTY()
	TMap<FName, TObjectPtr<UInstancedStaticMeshComponent>> NearComponents;
	TMap<uint64, float> NearGroundZ;         // quota del suolo filtrata per entità (cm)
	int32 NearCount = 0;
	float NearestCivilianM = 1e9f, NearestMoiM = 1e9f;
	struct FMelHitState* Hits = nullptr;     // posseduto: parti dei modelli, bersagli posati, danni accumulati
	FMelHitView LastHit;
	void LoadParts();
	// Estetica del danno: un bersaglio già colpito non è più un'istanza del suo modello ma i suoi pezzi, uno per parte,
	// ognuno con l'aspetto del proprio stato. Falso se il bersaglio è illeso o i pezzi non ci sono.
	bool DrawDamaged(uint64 Key, const FString& Model, char Side, const FTransform& Xf);
	int32 NearFrame = 0;
	void UpdateFx(float DeltaTime);

public:
	// Effetti di un impatto in un punto del mondo (Unreal, cm): lampo, palla di fuoco, scintille, schegge, polvere,
	// bruciatura a terra. Scale 1 = il carico leggero.
	void SpawnImpact(const FVector& WorldPos, float Scale = 1.f);
	// Vampata di un serbatoio che prende fuoco; polverone e rombo di un crollo.
	void SpawnFuelFlash(const FVector& WorldPos);
	void SpawnCollapse(const FVector& WorldPos, float Scale);
	// Gli scoppi avvenuti dall'ultima chiamata (li prende l'audio, che ne calcola distanza e ritardo).
	TArray<FMelBlast> TakeBlasts();
	// Quanto si sente un incendio da un punto (0–1): il più vicino fra quelli accesi.
	float FireLevelAt(const FVector& WorldPos) const;
	// Motori dei mezzi a terra in marcia sentiti da un punto: livello 0–1 e giri del più vicino.
	float EngineLevelAt(const FVector& WorldPos, float& OutRpm) const;

private:
	bool bNearEnabled = true;
	int32 RainLevel = -1, SnowLevel = -1;
	double PrecipClock = 0.0;
	// Prove: -MelNuvole=<0..1>, -MelPioggia=<mm/h>, -MelNeve=<mm/h> forzano la resa (non il meteo del mondo).
	double ForceClouds = -1.0, ForceRain = -1.0, ForceSnow = -1.0;
	FString SavePath() const;
	mutable FString SaveDir;   // cartella del profilo in uso, ricordata: all'uscita il gioco non la sa più dire

	mel::world::World* MelWorld = nullptr;   // posseduto (tipo completo solo nel .cpp)
	mfm::WindField* Wind = nullptr;          // posseduto
	mfm::RadioEnvironment* Radio = nullptr;  // posseduto
	TArray<int32> RadioJammerIds;            // attore del mondo per ogni disturbatore di Radio
	TMap<int32, double> TaskProgress;        // avanzamento locale per compito (nelle unità del compito)
	TMap<int32, double> CloseTime;           // s passati vicino a un disturbatore acceso
	int32 SelectedTaskId = -1;
	// Quote a bassa risoluzione: lato in celle, passo in m, quote in dm (riga 0 = sud), copertura (1 = bosco).
	int32 DemN = 0;
	double DemStep = 50.0;
	TArray<int16> DemQ;
	TArray<uint8> DemC;
	mutable TMap<uint64, TPair<double, double>> PathCache;   // perdita e istante del calcolo
	double DroneX = 0.0, DroneY = 0.0, GroundZ = 0.0;
	bool bStationLocated = false;
	TWeakObjectPtr<ADirectionalLight> Sun;
	TWeakObjectPtr<ASkyLight> SkyLight;
	TWeakObjectPtr<AExponentialHeightFog> Fog;
	float SunBaseIntensity = 0.f, SkyBaseIntensity = 1.f;
	FLinearColor SunBaseColor = FLinearColor::White;
	float ExposureBias = 0.f;
	bool bSceneFound = false, bPersistent = true;
	double WindSpeedSet = -1.0, WindDirSet = 0.0, LastSkyTime = -1e18, LogTimer = 0.0;
};
