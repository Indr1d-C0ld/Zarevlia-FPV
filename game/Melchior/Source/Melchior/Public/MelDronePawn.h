// Drone FPV nel mondo di gioco: il simulatore di volo (sim/) gira a 1 kHz a passi fissi e muove l'attore.
#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "MelHit.h"
#include "MelDronePawn.generated.h"

namespace mfm { class Drone; }
namespace mel::input { class Controller; }
class FMelObstacleGather;
struct FMelAvionics;
class UStaticMeshComponent;
class UCameraComponent;
class UMelAudioComponent;

// Dati per la stazione di terra Orvel GCS (li riempie il pawn, li disegna AMelHUD).
struct FMelGcsData
{
	bool bOpen = false;
	FVector2D Station = FVector2D::ZeroVector, Drone = FVector2D::ZeroVector;   // m della mappa (x est, y nord)
	float HeadingDeg = 0.f;                    // prua del drone, 0 = est, 90 = nord
	float StationYawDeg = 0.f;                 // puntamento delle antenne della stazione
	TArray<FVector2D> Track;                   // traccia di volo (m della mappa)
	// Collegamento: valori attuali e storia degli ultimi 60 s (un campione ogni mezzo secondo).
	float Rssi = -200.f, Lq = 0.f, Snr = -99.f, VideoSnr = -99.f, VideoNoise = 0.f, Distance = 0.f, Interference = -200.f;
	bool bJammed = false, bLinkValid = true, bGpsJammed = false;
	TArray<float> LqHistory, SnrHistory, VideoHistory;
	// Analizzatore di spettro: per banda, potenza per cella (dBm) e cascata (righe dal più recente).
	struct FBand { FString Name; float LowMhz = 0.f, HighMhz = 0.f; TArray<float> Dbm; TArray<TArray<float>> Waterfall; };
	TArray<FBand> Bands;
	// Rischio di localizzazione (stima della stazione).
	float TimeOnPositionS = 0.f, RiskErrorM = 1e9f, TimeToLocateS = 1e9f;
	bool bHeard = false;
	FString OsdPreset, VtxChannel, CameraMode, FlightMode;
	int32 VtxPowerMw = 600;
	bool bDigitalVideo = false;
	// Video digitale degradato: blocchi e perdita di dettaglio (0–1), immagine ferma, nessuna immagine; flusso e ritardo
	// come li mostrano gli occhiali.
	float VideoBlocking = 0.f, VideoMbps = 25.f, VideoLatencyMs = 28.f;
	bool bVideoFrozen = false, bVideoLost = false;
	// Schede del pannello: 0 collegamenti, 1 missione, 2 drone.
	int32 Page = 0;
	// Copertura prevista (design/05 §4.2): stato per cella attorno alla stazione, a una quota sopra il terreno.
	// 0 buona, 1 video degradato, 2 video perso, 3 comando perso. Vuota finché non si chiede (tasto K).
	struct FCoverage { int32 Nx = 0, Ny = 0; double X0 = 0, Y0 = 0, Cell = 0, AltitudeAgl = 0; TArray<uint8> State; } Coverage;
	// Goniometria: rilevamenti presi dalla stazione con l'antenna direttiva (tasto B) e incrocio, se ce n'è uno.
	struct FBearing { FVector2D From; float AzimuthDeg = 0.f, SigmaDeg = 3.f; FString Band; };
	TArray<FBearing> Bearings;
	bool bFix = false;
	FVector2D FixPos = FVector2D::ZeroVector;
	float FixMajorM = 0.f, FixMinorM = 0.f, FixAngleDeg = 0.f;
	// Scheda del drone: tutti i valori del catalogo dell'OSD, e la storia di quota, velocità e corrente (60 s).
	TArray<TPair<FString, FString>> DroneRows;
	TArray<float> AltHistory, SpeedHistory, CurrentHistory;
	// Menu rapido in volo (Q o dorsale sinistro tenuto).
	bool bQuickMenu = false;
	// Comandi del pilota, per la guida all'armamento a schermo: pad visto (almeno un asse o un pulsante mosso),
	// armato, frizione del gas innestata, levetta del gas (−1..1), avanzamento della pressione che arma (0..1),
	// modalità di volo (0 ACRO, 1 ANGOLO, 2 QUOTA), comandi automatici delle prove.
	bool bPadSeen = false, bPilotArmed = false, bClutch = false, bAutoPilot = false;
	float ThrottleStick = -1.f, ArmHold = 0.f;
	int32 PilotMode = 1;
	// Carico e spoletta; avviso dell'esito dello sgancio (NoticeKind: 0 informazione, 1 buon esito, 2 cattivo esito).
	bool bPayload = false, bFuse = false, bLoadFalling = false;
	// Carica d'urto (attacco in prima persona): tipo di carico, sicura di distanza rimasta (m, 0 = tolta), ciò che sta
	// sulla traiettoria (distanza in m e secondi all'urto; < 0 = niente entro 600 m), esito dell'innesco, drone impiegato.
	// Il terreno sotto il punto di partenza non è ancora caricato: il volo non è cominciato.
	bool bLoading = true;
	// Addestramento: percorso a porte (porta da passare, giro in corso, tempi, dove sta la prossima).
	bool bCourse = false;
	int32 GateIndex = 0, GateCount = 0, Lap = 0;
	float LapS = 0.f, BestLapS = 0.f, LastLapS = 0.f, GateDistM = 0.f, GateBearingDeg = 0.f, GateUpM = 0.f;
	bool bStrike = false, bStrikeReady = false, bExpended = false;
	int32 GoneKind = 0;   // il drone non vola più: 1 distrutto, 2 impiegato sul bersaglio, 3 perso per la fibra rotta (0: vola)
	float StrikeSafeM = 0.f, StrikeDistM = -1.f, StrikeTimeS = -1.f, StrikeSpeed = 0.f;
	FString StrikeState;
	float PayloadKg = 0.f, NoticeS = 0.f;
	int32 NoticeKind = 0;
	FString Notice;
	FMelHitView Hit;
	float MotherAirDefenceM = -1.f;   // difesa aerea avversaria in servizio più vicina al drone madre (−1: nessuna vista)
	bool bBellyCam = false;   // telecamera ventrale, che guarda in giù, al posto di quella di volo          // ultimo colpo su un bersaglio, per il riquadro di analisi
	// Drone in fibra (Vespra-F): metri srotolati e rimasti, tensione, rottura. bFiber falso sul drone radio.
	bool bFiber = false, bFiberIntact = true;
	float FiberPaidM = 0.f, FiberLeftM = 0.f, FiberTensionN = 0.f, FiberMaxTensionN = 0.f, FiberBreakTensionN = 12.f, FiberSpeed = 0.f, FiberBreakDistanceM = 0.f;
	int32 FiberSnags = 0;
	FString FiberBreakCause;
	FVector2D FiberBreakPoint = FVector2D::ZeroVector;
	// Ripetitore in uso (vuoto = collegamento diretto): nome, posizione, autonomia, qualità delle due tratte.
	FString RelayName;
	FVector2D RelayPos = FVector2D::ZeroVector;
	float RelayLeftS = 0.f, RelayHopLq[2] = {0.f, 0.f}, RelayHopVideoSnr[2] = {0.f, 0.f};
	bool bRelayWorking = false, bViaRelay = false;
	// Drone madre Albatra-M: l'FPV è nel vano (bCarried) finché il pilota non arma; stato del volo del velivolo.
	bool bMother = false, bCarried = false, bMotherOrbit = false;
	float MotherAglM = 0.f, MotherSpeed = 0.f, MotherEnduranceS = 0.f, MotherToOrbitM = 0.f;
	// Orbita assegnata (centro in metri di mappa) e compito che serve: vuoto = orbita di attesa dietro Yavalivtsi.
	FVector2D MotherOrbit = FVector2D::ZeroVector;
	FString MotherTask;
	// Esposizione del velivolo oltre la linea (indice astratto 0–1: a 1 è perso) e stima del tempo che resta (s, <0 = non cresce).
	float MotherExposure = 0.f, MotherLossInS = -1.f, MotherNowOwnSideM = 0.f, MotherNearestDfM = -1.f;   // goniometro avversario attivo più vicino (<0 = nessuno)
	float MotherOrbitToTaskM = 0.f, MotherOwnSideM = 0.f;   // distanza dell'orbita dalla linea: negativa = oltre la linea
	FString DroneName;
};

UCLASS()
class MELCHIOR_API AMelDronePawn : public APawn
{
	GENERATED_BODY()

public:
	AMelDronePawn();
	virtual ~AMelDronePawn() override;
	virtual void Tick(float DeltaSeconds) override;

	// Carico (kg) del Vespra-7; 0 = addestramento.
	UPROPERTY(EditAnywhere, Category = "Melchior|Drone")
	float PayloadKg = 0.f;

	// Comandi manuali (prove e automazioni): se attivi sostituiscono gamepad e tastiera. Levette −1..1, gas 0..1.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Melchior|Comandi")
	bool bManualInput = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Melchior|Comandi")
	float Roll = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Melchior|Comandi")
	float Pitch = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Melchior|Comandi")
	float Yaw = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Melchior|Comandi")
	float Throttle = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Melchior|Comandi")
	bool bArmed = false;

	// Telemetria per l'HUD provvisorio.
	UFUNCTION(BlueprintPure, Category = "Melchior|Drone")
	float GetAltitudeM() const;
	UFUNCTION(BlueprintPure, Category = "Melchior|Drone")
	float GetBatteryVoltage() const;

	// OSD del visore come griglia di caratteri (righe già pronte da disegnare; glifi grafici semplificati).
	const TArray<FString>& GetOsdRows() const { return OsdRows; }
	int32 GetOsdCols() const { return OsdCols; }
	// La stessa griglia come indici nell'atlante del font Melchior (/Game/HUD/T_OsdFont, 16 colonne): 0 = spazio.
	const TArray<uint8>& GetOsdCells() const { return OsdCells; }
	int32 GetOsdRowCount() const { return OsdRowCount; }
	// Stato del collegamento radio (per l'HUD e le prove).
	UFUNCTION(BlueprintPure, Category = "Melchior|Radio")
	float GetLinkQuality() const { return LinkQuality; }
	UFUNCTION(BlueprintPure, Category = "Melchior|Radio")
	float GetVideoNoise() const { return VideoNoise; }
	const FMelGcsData& GetGcs() const { return Gcs; }

protected:
	virtual void BeginPlay() override;
	// Il pilota lascia il livello (uscita, nuova campagna, volo libero): la sortita in corso si chiude.
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	UPROPERTY(VisibleAnywhere, Category = "Melchior")
	TObjectPtr<UStaticMeshComponent> Body;
	UPROPERTY(VisibleAnywhere, Category = "Melchior")
	TObjectPtr<UCameraComponent> FpvCamera;
	// Modello visibile del drone madre Albatra-M (creato quando lo si allestisce; segue il velivolo del simulatore).
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> MotherMesh;
	// Eliche del quadricottero: la pala vera, che si vede ferma o lenta, e il disco semitrasparente dei giri di volo.
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> PropBlades;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> PropDiscs;
	// Audio sintetizzato (audio/): motori dai giri del simulatore, aria, urti, toni d'avviso.
	UPROPERTY(Transient)
	TObjectPtr<UMelAudioComponent> Audio;

private:
	mfm::Drone* Drone = nullptr;  // posseduto; creato e distrutto nel .cpp (tipo completo solo lì)
	mel::input::Controller* Pad = nullptr;  // nucleo dei comandi (gamepad TRUST predefinito)
	void ReadInput(double Dt);
	void UpdateAudio(double Dt);
	void BuildProps();
	// Carico: sgancio (massa via dal simulatore, il carico cade per conto suo) e arrivo a terra (esito dal mondo).
	void DropPayload();
	void UpdateMissionFlight(double Dt);
	// Scossa della telecamera per uno scoppio vicino: ampiezza in gradi e secondi che restano.
	float ShakeDeg = 0.f, ShakeLeftS = 0.f;
	// Dati del volo raccolti mentre una missione è in corso (per il debriefing).
	int32 MfMissionId = -1, MfSorties = 0, MfLost = 0, MfDrops = 0, MfHits = 0;
	double MfFlightS = 0.0, MfDistM = 0.0, MfMaxAgl = 0.0, MfMinLq = 100.0, MfVideoS = 0.0, MfJamS = 0.0, MfMah0 = 0.0, MfMah = 0.0, MfSendS = 0.0;
	bool bMfArmed = false, bMfDestroyed = false;
	FVector MfPrev = FVector::ZeroVector;
	void SetBellyCam(bool bOn);
	FRotator FlightCamRot = FRotator(25.0, 0.0, 0.0);
	void UpdateLoad(double Dt);
	bool bDropOnTask = false, bAutoFuse = false, bLoadFalling = false;   // (Gcs.bLoadFalling è la copia per l'HUD)
	FVector LoadPos = FVector::ZeroVector, LoadVel = FVector::ZeroVector;   // m e m/s, coordinate del simulatore
	double LoadFallS = 0.0, DropAfterS = -1.0;
	bool bPrevContact = true;
	// Carica d'urto: tipo di carico montato, punto di decollo o di rilascio (per la sicura di distanza), posizione al
	// fotogramma precedente (il tratto percorso può attraversare un bersaglio), prova automatica.
	bool bStrike = false, bStrikeHomeSet = false, bExpended = false;
	FVector StrikeHome = FVector::ZeroVector, StrikePrevPos = FVector::ZeroVector, StrikeStart = FVector::ZeroVector;
	double StrikeTestAfterS = -1.0;
	// Pilota di prova che mira (-MelAttaccoGuidato): vola verso il bersaglio di prova con i soli comandi (imbardata,
	// beccheggio, gas), poi picchia tenendolo sulla traiettoria. Nessuno stato imposto: è un volo vero.
	bool bStrikeGuide = false, bStrikeDive = false;
	bool bStrikeInert = false;   // il drone si è distrutto in uno schianto senza innesco: la carica non può più agire
	FVector StrikeGuideTarget = FVector::ZeroVector;
	double StrikeGuideLogS = 0.0;
	FVector StrikeGuideSeen = FVector::ZeroVector, StrikeGuideVel = FVector::ZeroVector;   // bersaglio mobile: ultima posizione vista e velocità stimata
	bool bStrikeTestRun = false;
	FVector StrikeTestVel = FVector::ZeroVector;
	int32 MfStrikes = 0;
	void Detonate(const FVector& P0, const FVector& P1, double SpeedMs, bool bAtGround);
	// Statistiche e achievements (design/02): la sortita va dall'armamento al disarmo o alla perdita del drone.
	void UpdateStats(double Dt);
	// Impostazioni del profilo (piano M3): applicate all'avvio e ogni volta che cambiano.
	void ApplySettings();
	// Addestramento (piano M1): otto porte attorno al punto di partenza, da passare in ordine; la prima è partenza e
	// traguardo. Le porte non sono ostacoli: si vedono e si contano, non fermano il drone.
	struct FMelGate { FVector Pos; double Yaw = 0.0; };   // centro (m, simulatore) e direzione di passaggio (rad)
	TArray<FMelGate> Gates;
	bool bCourse = false, bCourseBuilt = false, bLapRunning = false, bCourseDone = false;
	int32 GateNext = 0, GateShown = -1, CourseLaps = 0, CourseTestGate = 0;
	double CourseLapS = 0.0, CourseBestS = 0.0, CourseLastS = 0.0, CourseTestAfterS = -1.0;
	FVector CoursePrev = FVector::ZeroVector;
	UPROPERTY(Transient)
	TObjectPtr<class UInstancedStaticMeshComponent> GateMesh;
	UPROPERTY(Transient)
	TObjectPtr<class UInstancedStaticMeshComponent> GateNextMesh;
	void UpdateCourse(double Dt);
	int32 SettingsSeen = -1;
	bool bShakeAllowed = true;
	float VolDrone = 1.f, VolAmbient = 1.f, VolBlast = 1.f, VolCue = 1.f;
	void StatsCombat(bool bHit, const struct FMelHitView& View, int32 Esito);
	bool bStArmed = false, bStAir = false, bStDestroyed = false, bStFailsafe = false;
	FVector StPrev = FVector::ZeroVector, StHome = FVector::ZeroVector;
	double StTickS = 0.0, StTickDist = 0.0, StMaxSpeed = 0.0, StMah = 0.0, StFiberM = 0.0, StRollDeg = 0.0, StPitchDeg = 0.0, StMaxCurrent = 0.0;
	double StickSmoothS = 0.03, StickSmooth[4] = {0, 0, 0, 0};   // smorzamento delle levette (s) e stato del filtro
	bool bStProp = false, bStFiberCut = false, bStFiberLost = false;   // Lost: fibra rotta in volo, il drone non rientra
	int32 StChannel = -1;
	FVector PrevVel = FVector::ZeroVector;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> LoadMesh;
	void UpdateProps(double Dt);
	TArray<double> PropAngleDeg;
	// Audio: ascolto realistico (il drone si sente solo vicino alla stazione), volume, stato precedente per gli eventi.
	bool bAudioRealistic = false, bAudioSynced = false, bAudArmed = false, bAudFailsafe = false, bAudDestroyed = false, bAudGround = true, bAudCarried = false,
		 bAudVideoLost = false, bAudPowerOn = false;
	float AudioVolume = 1.f;
	int32 AudMode = -1, AudContacts = 0, AudScore = 0, AudLosses = 0, AudTaskLines = 0;
	double AudLowBatteryS = 0.0, AudPollS = 0.0, AudLogS = 0.0, AudPrevSpeed = 0.0, AudPrevVz = 0.0;
	double Accumulator = 0.0;
	// Opzioni da riga di comando: -MelStartAlt=<m> (partenza in volo stazionario, comandi automatici in QUOTA),
	// -MelScreenshot=<s> (immagine dopo s secondi, poi uscita dal gioco).
	double StartAltitudeM = -1.0, ScreenshotAfterS = -1.0, ElapsedS = 0.0;
	bool bScreenshotTaken = false;
	// -MelFps: fotogrammi al secondo e tempo medio e massimo per fotogramma nel registro, ogni 5 s.
	bool bLogFps = false;
	int32 FpsFrames = 0;
	double FpsTime = 0.0, FpsWorst = 0.0;
	double GroundHeightM = 0.0;
	// Vero se il raggio verso il basso ha trovato il suolo (con World Partition può non essere ancora caricato).
	bool UpdateGround();
	// Appoggio al suolo o partenza in volo: si fa quando il suolo sotto il pawn è caricato (al più dopo 10 s).
	void StartSimulation();
	bool bStarted = false;
	// Ostacoli vicini (alberi, edifici, ponti) per gli urti del simulatore; stato degli urti per il registro.
	FMelObstacleGather* Gather = nullptr;
	bool bWasTouching = false, bWasInFoliage = false;
	double WaitGroundS = 0.0;
	// Radio (comando e video), mondo radio e OSD: tipi completi solo nel .cpp.
	FMelAvionics* Avionics = nullptr;
	void StepAvionics(const struct FMelPilot& Pilot, double Dt);
	TArray<FString> OsdRows;
	TArray<uint8> OsdCells;
	int32 OsdCols = 0, OsdRowCount = 0;
	float LinkQuality = 100.f, VideoNoise = 0.f;
	bool bLinkValid = true, bWasLinkValid = true, bWasJammed = false;
	double RadioLogS = 0.0, JamQuietS = 0.0;
	// Stazione di terra e comandi rapidi (disposizione dell'OSD, canale video, modo della telecamera).
	FMelGcsData Gcs;
	void UpdateGcs(double Dt);
	double GcsSampleS = 0.0, GcsSpectrumS = 0.0, GcsRiskS = 0.0;
	int32 OsdPresetIndex = 0, VtxChannelIndex = 0, CameraModeIndex = 0, VtxPowerIndex = 2, CoverageAltIndex = -1;
	void ComputeCoverage(double AltitudeAgl);
	// Allestimento: drone radio (Vespra-7) o in fibra (Vespra-F); ripetitore 0 nessuno, 1 aerostato Celvo-A a Kosogino,
	// 2 ripetitore a terra Torvi-R dietro Yavalivtsi. Si cambiano a terra e disarmati (stazione, scheda drone: D e R).
	bool bFiberDrone = false;
	int32 RelayIndex = 0;   // 3: drone madre Albatra-M (porta l'FPV in orbita e fa da ripetitore)
	bool bMotherArrived = false, bPrevArmSwitch = false;
	double AutoReleaseS = -1.0, CarriedS = 0.0;
	// Centro dell'orbita del drone madre: verso il compito accettato, restando dalla nostra parte della linea.
	bool PickMotherOrbit(double& OutMapX, double& OutMapY);
	double MotherPlanS = 0.0;
	bool bMotherFixed = false;
	bool bAutoAccepted = false;
	// Video digitale degradato: la telecamera aggiorna l'immagine a scatti o resta ferma (tipi completi nel .cpp).
	void UpdateDigitalVideo(float Blocking, bool bFrozen, bool bLost, double Dt);
	bool bCamHeld = false;
	int32 VideoStateLogged = 0;
	double CamHoldS = 0.0;
	FVector CamRelLoc = FVector::ZeroVector;
	FRotator CamRelRot = FRotator::ZeroRotator;
	// Guida automatica verso la zona del compito accettato (prove).
	bool bGuideToTask = false, bGuideHold = false;
	float GuidePitch = 0.f;
	double DropPrevMiss = 1e9;
	int32 ReconLeg = 0;
	double GuideLogS = 0.0;
	// Indice di esposizione del drone madre e rilascio d'emergenza se viene perso con l'FPV a bordo.
	double MotherExposure = 0.0;
	bool bForceRelease = false;
	void ApplyRelay();
	void TakeBearings();
	double GcsRowsS = 0.0;
	TArray<FString> OsdPresets;
};
