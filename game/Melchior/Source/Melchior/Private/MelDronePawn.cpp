#include "MelDronePawn.h"
#include "MelAudioComponent.h"
#include "mel/world/missions.hpp"
#include "mel/world/hit.hpp"
#include "MelStatsSubsystem.h"
#include "MelProfileSubsystem.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/GameInstance.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformMisc.h"
#include "MelObstacles.h"
#include "MelWorldSubsystem.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#include "InputCoreTypes.h"
#include "MelCoords.h"
#include "mel/flight_bridge.hpp"
#include "UObject/ConstructorHelpers.h"
#include "mel/gcs.hpp"
#include "mel/osd.hpp"
#include "mel/sim_feed.hpp"
#include "mfm/drone.hpp"
#include "mfm/ew.hpp"
#include "mfm/fiber.hpp"
#include "mfm/relay.hpp"
#include "mfm/presets.hpp"

namespace
{
	constexpr double kStep = 0.001;  // 1 kHz, come nella specifica del volo
	constexpr int kMaxStepsPerFrame = 100;
}

// Radio e OSD del drone: collegamento di comando Ondalink LR (868 MHz) e video analogico a 5,8 GHz verso la stazione
// di terra, che sta nel punto di partenza.
struct FMelAvionics
{
	mfm::RadioSystem Radio;
	mel::osd::OsdCatalog Catalog;
	mel::osd::OsdRenderer Renderer;
	mel::osd::SimOsdFeed Feed;
	mel::gcs::Track Track;
	mel::gcs::RiskEstimator Risk;
	std::vector<mfm::Emission> Emissions;   // le nostre emissioni dell'ultimo fotogramma
	mfm::VideoRadioSpec Video;
	mfm::Rng Rng{4711};
	TUniquePtr<mfm::FiberLink> Fiber;   // solo sul Vespra-F
	mfm::Relay Relay;                   // usato se bRelay
	bool bRelay = false;
	// Con un ripetitore ci sono due catene, la diretta (Radio) e quella via ripetitore: vale la migliore, con isteresi.
	TUniquePtr<mfm::RadioSystem> RelayRadio;
	bool bViaRelay = false;
	// Drone madre Albatra-M: porta l'FPV nel vano fino all'orbita e fa da ripetitore volante (il suo ripetitore sta
	// dentro MotherDrone, non in Relay).
	TUniquePtr<mfm::MotherDrone> Mother;
	bool bCarried = false, bMotherOrbit = false;
	mfm::Vec3 OrbitCentre;
	mfm::Relay& RelayRef() { return Mother ? Mother->relay() : Relay; }
	const mfm::RadioStatus* Active = nullptr;
	mfm::RadioStatus FiberStatus;       // stato del collegamento visto come quello radio (per OSD e stazione)
	static mel::osd::OsdSettings Settings(bool bDigital)
	{
		mel::osd::OsdSettings S;
		S.video = bDigital ? mel::osd::VideoKind::Digital : mel::osd::VideoKind::Analog;
		return S;
	}
	// bDigital: video digitale Ondalink D58 con l'OSD in alta definizione (53×20) al posto dell'analogico (30×16).
	FMelAvionics(const mfm::Vec3& Station, const FString& CatalogDir, bool bDigital)
		: Radio(mfm::defaultGroundStation(Station), mfm::defaultDroneRadio(), mfm::radio_presets::ondalinkLR(), 0,
				bDigital ? mfm::radio_presets::ondalinkD58() : mfm::radio_presets::ondalinkA58()),
		  Catalog(mel::osd::OsdCatalog::load(TCHAR_TO_UTF8(*CatalogDir))), Renderer(Catalog, Settings(bDigital)),
		  Video(bDigital ? mfm::radio_presets::ondalinkD58() : mfm::radio_presets::ondalinkA58())
	{
	}
};
struct FMelPilot { double Throttle = 0.0; };

namespace
{
	// Glifi grafici del font dell'OSD resi con caratteri semplici, in attesa del font Melchior.
	TCHAR OsdChar(uint16_t G)
	{
		using mel::osd::Glyph;
		if (G < 0x7F) return static_cast<TCHAR>(G < 0x20 ? 0x20 : G);
		const auto In = [G](Glyph A, int N) { return G >= static_cast<uint16_t>(A) && G < static_cast<uint16_t>(A) + N; };
		if (In(Glyph::Ah0, 10)) return TEXT('-');
		if (In(Glyph::CrossL, 3)) return G == static_cast<uint16_t>(Glyph::CrossC) ? TEXT('+') : TEXT('-');
		if (In(Glyph::Arrow0, 16)) return TEXT("^^>>>>vvvv<<<<^^")[G - static_cast<uint16_t>(Glyph::Arrow0)];
		if (In(Glyph::Bar0, 5)) return TEXT(" .:|#")[G - static_cast<uint16_t>(Glyph::Bar0)];
		switch (static_cast<Glyph>(G))
		{
		case Glyph::Volt: return TEXT('V');
		case Glyph::Amp: return TEXT('A');
		case Glyph::Pct: return TEXT('%');
		case Glyph::M: return TEXT('m');
		case Glyph::Deg: return TEXT('\u00B0');
		case Glyph::Celsius: return TEXT('C');
		case Glyph::HeadingN: return TEXT('N');
		case Glyph::HeadingE: return TEXT('E');
		case Glyph::HeadingS: return TEXT('S');
		case Glyph::HeadingW: return TEXT('W');
		case Glyph::HeadingTick: return TEXT('.');
		case Glyph::HeadingMajor: return TEXT('|');
		case Glyph::Sidebar0: case Glyph::Sidebar1: case Glyph::Sidebar2: return TEXT('|');
		case Glyph::Home: return TEXT('H');
		default: return TEXT(' ');
		}
	}
}

AMelDronePawn::AMelDronePawn()
{
	PrimaryActorTick.bCanEverTick = true;
	Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Corpo"));
	RootComponent = Body;
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);  // urti e contatti li gestisce il simulatore
	// Vespra-7 (tools/models/aircraft.py): origine nel baricentro, come la posizione del simulatore.
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Frame(TEXT("/Game/Modelli/Velivoli/SM_vespra7.SM_vespra7"));
	if (Frame.Succeeded()) Body->SetStaticMesh(Frame.Object);
	FpvCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("TelecameraFPV"));
	FpvCamera->SetupAttachment(Body);
	// Sull'obiettivo, nella gabbia a prua: le estremità delle eliche anteriori entrano negli angoli bassi dell'immagine.
	FpvCamera->SetRelativeLocation(FVector(11.6, 0.0, 3.9));
	FpvCamera->SetRelativeRotation(FRotator(25.0, 0.0, 0.0));  // inclinazione verso l'alto della telecamera
	FpvCamera->SetFieldOfView(120.f);
}

AMelDronePawn::~AMelDronePawn()
{
	delete Drone;
	delete Pad;
	delete Gather;
	delete Avionics;
}

void AMelDronePawn::BeginPlay()
{
	Super::BeginPlay();
	delete Drone;
	FParse::Value(FCommandLine::Get(), TEXT("MelCarico="), PayloadKg);
	FParse::Value(FCommandLine::Get(), TEXT("MelSganciaDopo="), DropAfterS);   // prove: sgancio dopo tanti secondi, a spoletta armata
	if (DropAfterS >= 0) bAutoFuse = true;   // kg di carico sotto il drone (0 = nessuno)
	bDropOnTask = FParse::Param(FCommandLine::Get(), TEXT("MelSganciaSulCompito"));
	bAutoFuse = bDropOnTask || DropAfterS >= 0;
	// -MelCarica=<kg>: carica d'urto al posto del carico da sgancio. -MelAttaccoDiProva=<s>: dopo s secondi il drone
	// viene messo in picchiata verso il bersaglio di prova (-MelBersaglio) con l'innesco armato (prove).
	if (FParse::Value(FCommandLine::Get(), TEXT("MelCarica="), PayloadKg)) bStrike = PayloadKg > 0.f;
	if (FParse::Value(FCommandLine::Get(), TEXT("MelAttaccoDiProva="), StrikeTestAfterS)) bAutoFuse = true;
	// -MelAttaccoGuidato: con -MelStartAlt, -MelCarica e -MelBersaglio con -MelBersaglioAvanti (negativo: davanti alla prua).
	if (FParse::Param(FCommandLine::Get(), TEXT("MelAttaccoGuidato"))) { bStrikeGuide = true; bAutoFuse = true; }
	// Volo libero scelto dal menu: carico e drone vengono da lì.
	const UMelProfileSubsystem* Sess = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMelProfileSubsystem>() : nullptr;
	const bool bFree = Sess && Sess->SessionMode == 1 && !Sess->IsTrial();
	if (bFree) { PayloadKg = Sess->Free.Load > 0 ? 0.6f : 0.f; bStrike = Sess->Free.Load == 2; }
	Drone = new mfm::Drone(mfm::presets::vespra7(PayloadKg));
	delete Pad;
	{
		// Col pad si parte in POSIZIONE: a levette al centro il drone si ferma e resta dov'è, a quella quota. Poi QUOTA
		// (tiene solo la quota), ANGOLO (si livella, gas a mano) e ACRO per chi lo vuole.
		mel::input::Profile Profilo = mel::input::defaultGamepadProfile();
		Profilo.modeCycle = {mel::input::FlightModeSel::Position, mel::input::FlightModeSel::AltHold, mel::input::FlightModeSel::Angle, mel::input::FlightModeSel::Acro};
		Pad = new mel::input::Controller(Profilo);
	}
	delete Gather;
	Gather = new FMelObstacleGather;
	GNearClippingPlane = 1.0f;   // le eliche stanno a una decina di centimetri dall'obiettivo
	BuildProps();
	// Audio: -MelSenzaAudio lo spegne, -MelAudio=realistico fa sentire il drone solo vicino alla stazione, -MelVolume=<0–2>.
	if (!FParse::Param(FCommandLine::Get(), TEXT("MelSenzaAudio")) && !Audio)
	{
		FString Ascolto;
		FParse::Value(FCommandLine::Get(), TEXT("MelAudio="), Ascolto);
		bAudioRealistic = Ascolto.StartsWith(TEXT("real"), ESearchCase::IgnoreCase);
		FParse::Value(FCommandLine::Get(), TEXT("MelVolume="), AudioVolume);
		Audio = NewObject<UMelAudioComponent>(this, TEXT("Audio"));
		Audio->SetupAttachment(GetRootComponent());
		Audio->RegisterComponent();
		Audio->Start();
		UE_LOG(LogTemp, Display, TEXT("Melchior: audio sintetizzato avviato, ascolto %s, volume %.2f"), bAudioRealistic ? TEXT("realistico") : TEXT("a bordo"), AudioVolume);
	}
	FParse::Value(FCommandLine::Get(), TEXT("MelStartAlt="), StartAltitudeM);
	FParse::Value(FCommandLine::Get(), TEXT("MelScreenshot="), ScreenshotAfterS);
	bLogFps = FParse::Param(FCommandLine::Get(), TEXT("MelFps"));
	Gcs.bOpen = FParse::Param(FCommandLine::Get(), TEXT("MelGcs"));   // prove: stazione di terra aperta dall'avvio
	FParse::Value(FCommandLine::Get(), TEXT("MelGcsScheda="), Gcs.Page);
	// -MelDrone=F: Vespra-F in fibra ottica; -MelRipetitore=1|2: aerostato Celvo-A o ripetitore a terra Torvi-R.
	FString DroneKind;
	FParse::Value(FCommandLine::Get(), TEXT("MelDrone="), DroneKind);
	bFiberDrone = DroneKind.StartsWith(TEXT("F"), ESearchCase::IgnoreCase) || DroneKind.Contains(TEXT("fibra"));
	if (bFree) bFiberDrone = Sess->Free.bFiber;
	// Percorso a porte: dal volo libero del menu, oppure -MelPercorso; -MelPercorsoDiProva=<s> lo fa percorrere da solo dopo s secondi (prove).
	bCourse = (bFree && Sess->Free.bCourse) || FParse::Param(FCommandLine::Get(), TEXT("MelPercorso"));
	if (FParse::Value(FCommandLine::Get(), TEXT("MelPercorsoDiProva="), CourseTestAfterS)) bCourse = true;
	FParse::Value(FCommandLine::Get(), TEXT("MelRipetitore="), RelayIndex);
	RelayIndex = FMath::Clamp(RelayIndex, 0, 3);
	// Drone madre (-MelRipetitore=3). -MelMadreArrivata: parte già in orbita; -MelRilascio=<s>: rilascio automatico
	// dopo s secondi, poi volo in QUOTA con i comandi automatici (prove).
	// -MelVtx=25|200|600: potenza del trasmettitore video alla partenza (mW).
	int32 VtxMw = 0;
	if (FParse::Value(FCommandLine::Get(), TEXT("MelVtx="), VtxMw)) VtxPowerIndex = VtxMw <= 25 ? 0 : VtxMw <= 200 ? 1 : 2;
	bMotherArrived = FParse::Param(FCommandLine::Get(), TEXT("MelMadreArrivata"));
	FParse::Value(FCommandLine::Get(), TEXT("MelRilascio="), AutoReleaseS);
	float CamPitch = 0.f;
	if (FParse::Value(FCommandLine::Get(), TEXT("MelCamPitch="), CamPitch)) FpvCamera->SetRelativeRotation(FRotator(CamPitch, 0.0, 0.0));
	FlightCamRot = FpvCamera->GetRelativeRotation();
	if (FParse::Param(FCommandLine::Get(), TEXT("MelVentrale"))) SetBellyCam(true);
	// -MelStartX= / -MelStartY= (m, coordinate del simulatore): partenza altrove che dal punto di partenza della mappa. Il
	// pawn sale a 1500 m e aspetta che sotto di lui si carichi il terreno.
	double StartX = 0, StartY = 0;
	const bool bX = FParse::Value(FCommandLine::Get(), TEXT("MelStartX="), StartX);
	const bool bY = FParse::Value(FCommandLine::Get(), TEXT("MelStartY="), StartY);
	if (bX || bY)
	{
		const mfm::Vec3 Here = MelCoords::FromUnreal(GetActorLocation());
		SetActorLocation(MelCoords::ToUnreal(mfm::Vec3{bX ? StartX : Here.x, bY ? StartY : Here.y, 1500.0}));
	}
	else if (!FParse::Param(FCommandLine::Get(), TEXT("MelPartenzaMappa")))
	{
		// Senza indicazioni si parte dal campo droni del reparto (Gledninsk), prua a ovest verso la linea di contatto.
		// -MelPartenzaMappa: dal punto di partenza della mappa (il centro).
		double Gx = 0, Gy = 0;
		const UMelWorldSubsystem* Mondo = GetWorld()->GetSubsystem<UMelWorldSubsystem>();
		if (Mondo && Mondo->GetPlacePosition(TEXT("Gledninsk"), Gx, Gy))
		{
			SetActorLocation(MelCoords::ToUnreal(mfm::Vec3{Gx - 16002.0 + 150.0, Gy - 16002.0, 1500.0}));
			SetActorRotation(FRotator(0.0, 180.0, 0.0));
		}
	}
}

void AMelDronePawn::StartSimulation()
{
	// Parte dal punto in cui si trova il pawn, appoggiato al suolo, con la stessa prua.
	bStarted = true;
	bExpended = false;
	bStrikeInert = false;
	bStrikeHomeSet = false;
	StrikePrevPos = FVector::ZeroVector;
	const double YawRad = -FMath::DegreesToRadians(GetActorRotation().Yaw);  // Unreal: orario verso Y destra
	// Allestimento: il Vespra-F porta sul dorso la bobina Lumafil da 15 km al posto del trasmettitore video.
	mfm::FiberSpec Spool = mfm::fiber_presets::lumafil15();
	// -MelBobina=<m> (prove): una bobina più corta, per vedere la fibra finire e rompersi dopo pochi metri di volo.
	FParse::Value(FCommandLine::Get(), TEXT("MelBobina="), Spool.lengthM);
	{
		delete Drone;
		if (bFiberDrone)
		{
			const mfm::FiberLink Probe(Spool, mfm::Vec3{});
			Drone = new mfm::Drone(mfm::presets::vespraF(PayloadKg, Probe.status().spoolMassKg));
		}
		else Drone = new mfm::Drone(mfm::presets::vespra7(PayloadKg));
	}
	Drone->reset(MelCoords::FromUnreal(GetActorLocation()), YawRad);
	Drone->placeOnGround(GroundHeightM, YawRad);
	if (StartAltitudeM > 0)
	{
		// Partenza in volo: stazionario in QUOTA con i comandi automatici (prove e immagini).
		const auto& P0 = Drone->body().state().position;
		Drone->resetInFlight({P0.x, P0.y, GroundHeightM + StartAltitudeM}, {}, YawRad);
		// Armamento come nei test del simulatore: un passo con il gas a zero, poi gas al centro (stazionario).
		mfm::Environment Env;
		Env.groundHeight = GroundHeightM;
		mfm::PilotInput Arm;
		Arm.armSwitch = true;
		Arm.mode = mfm::FlightMode::AltHold;
		Arm.throttle = 0.0;
		Drone->step(Arm, Env, kStep);
		bManualInput = true;
		bArmed = true;
		Throttle = 0.5f;
		FParse::Value(FCommandLine::Get(), TEXT("MelPitch="), Pitch);  // > 0: volo in avanti automatico (prove dello streaming)
		GuidePitch = Pitch;
	}
	// Stazione di terra nel punto di partenza, antenne a 2 m, puntate lungo la prua iniziale.
	{
		const auto& P0 = Drone->body().state().position;
		delete Avionics;
		// -MelVideo=digitale: collegamento video digitale e OSD in alta definizione.
		FString VideoKind;
		FParse::Value(FCommandLine::Get(), TEXT("MelVideo="), VideoKind);
		Gcs.bDigitalVideo = VideoKind.StartsWith(TEXT("dig"), ESearchCase::IgnoreCase);
		Avionics = new FMelAvionics(mfm::Vec3{P0.x, P0.y, GroundHeightM + 2.0},
									FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("../../design/hud"))), Gcs.bDigitalVideo);
		Avionics->Radio.station().yawRad = YawRad;
		if (bFiberDrone)
		{
			// Il capo della fibra sta a terra dietro la coda del drone (5 m; nelle partenze in volo delle prove, quanto la
			// quota): con il cavo dritto sotto, il drone che scende lo taglierebbe con le eliche, come succede davvero.
			const double Back = StartAltitudeM > 0 ? FMath::Max(StartAltitudeM, 20.0) : 5.0;
			Avionics->Fiber = MakeUnique<mfm::FiberLink>(Spool, mfm::Vec3{P0.x - Back * FMath::Cos(YawRad), P0.y - Back * FMath::Sin(YawRad), GroundHeightM + 1.0});
			if (UMelWorldSubsystem* M2 = GetWorld()->GetSubsystem<UMelWorldSubsystem>())
			{
				double Probe2 = 0.0;
				if (M2->CoarseGround(16002.0, 16002.0, Probe2))
					Avionics->Fiber->setGround([M2](double X, double Y) { double Z = 0.0; M2->CoarseGround(X + 16002.0, Y + 16002.0, Z); return Z; });
			}
			OsdPresets.Reset();   // la disposizione predefinita diventa "Fibra"
		}
		Gcs = FMelGcsData(Gcs);   // (i dati della stazione restano; la traccia riparte sotto)
		Gcs.Track.Reset();
		Gcs.bFiber = bFiberDrone;
		Gcs.DroneName = bFiberDrone ? TEXT("Vespra-F (fibra Lumafil 15 km)") : TEXT("Vespra-7");
		if (UMelWorldSubsystem* Mondo = GetWorld()->GetSubsystem<UMelWorldSubsystem>())
		{
			Avionics->Radio.setEnvironment(Mondo->GetRadioEnvironment());
			// Terreno e boschi della mappa fra drone e stazione.
			double Probe = 0.0;
			if (Mondo->CoarseGround(16002.0, 16002.0, Probe))
				Avionics->Radio.setPathLossProvider([Mondo](const mfm::Vec3& A, const mfm::Vec3& B, double F) { return Mondo->PathLossDb(A, B, F); });
		}
	}
	// -MelAccetta: sceglie e accetta il primo compito offerto prima dell'allestimento (prove), così il drone madre parte
	// già verso l'orbita giusta.
	if (!bAutoAccepted)
	{
		bAutoAccepted = true;
		UMelWorldSubsystem* Mw = GetWorld()->GetSubsystem<UMelWorldSubsystem>();
		// -MelIngaggio: il comando offre subito un ingaggio, accettato (prove).
		if (Mw && FParse::Param(FCommandLine::Get(), TEXT("MelIngaggio")))
		{
			const bool bOk = Mw->OfferEngagement();
			double Tx = 0, Ty = 0;
			FString Titolo;
			Mw->GetAcceptedTask(Tx, Ty, Titolo);
			UE_LOG(LogTemp, Display, TEXT("Melchior: ingaggio offerto e accettato in automatico: %s | %s in (%.0f, %.0f) m di mappa, cioè (%.0f, %.0f) del simulatore"),
				   bOk ? TEXT("sì") : TEXT("no, il mondo non ha un punto adatto"), *Titolo, Tx, Ty, Tx - 16002.0, Ty - 16002.0);
		}
		else if (Mw && FParse::Param(FCommandLine::Get(), TEXT("MelAccetta")))
		{
			Mw->SelectNextTask();
			UE_LOG(LogTemp, Display, TEXT("Melchior: compito accettato in automatico: %s"), Mw->AcceptSelectedTask() ? TEXT("sì") : TEXT("no, nessuno offerto"));
		}
	}
	bGuideToTask = FParse::Param(FCommandLine::Get(), TEXT("MelVolaAlCompito"));
	ApplyRelay();
	const auto& P = Drone->body().state().position;
	UE_LOG(LogTemp, Display, TEXT("Melchior: %s pronto in (%.1f, %.1f, %.2f) m, suolo a %.2f m, massa %.2f kg (suolo atteso %.1f s)"), *Gcs.DroneName, P.x, P.y,
		   P.z, GroundHeightM, Drone->totalMass(), WaitGroundS);
}

bool AMelDronePawn::UpdateGround()
{
	// Quota del suolo sotto il drone con un raggio verso il basso (in seguito: terreno e materiali della mappa).
	UWorld* World = GetWorld();
	if (!World) return false;
	FHitResult Hit;
	const FVector From = GetActorLocation() + FVector(0, 0, 50);
	const FVector To = From - FVector(0, 0, 200000);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(MelGround), false, this);
	if (!World->LineTraceSingleByChannel(Hit, From, To, ECC_WorldStatic, Params)) return false;
	GroundHeightM = Hit.Location.Z / 100.0;
	return true;
}

void AMelDronePawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!Drone) return;
	Gcs.bLoading = !bStarted;
	ApplySettings();
	// Menu aperto: il volo sta fermo e il drone tace.
	if (const UMelProfileSubsystem* Menu = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMelProfileSubsystem>() : nullptr)
		if (Menu->bMenuOpen)
		{
			if (Audio) { mel::audio::State Quiet; Quiet.master = 0.f; Audio->SetState(Quiet); }
			// La foto di prova (-MelScreenshot) scatta anche a gioco fermo, contando il tempo passato nel menu.
			static double MenuClockS = 0.0;
			MenuClockS += DeltaSeconds;
			if (ScreenshotAfterS > 0 && !bScreenshotTaken && MenuClockS >= ScreenshotAfterS)
			{
				FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Immagini"), TEXT("drone.png")), true, false);
				bScreenshotTaken = true;
			}
			if (bScreenshotTaken && MenuClockS >= ScreenshotAfterS + 3.0) FPlatformMisc::RequestExit(false);
			return;
		}
	const bool bGround = UpdateGround();
	if (!bStarted)
	{
		WaitGroundS += DeltaSeconds;
		if (!bGround && WaitGroundS < 10.0) return;
		if (!bGround) UE_LOG(LogTemp, Warning, TEXT("Melchior: suolo non trovato sotto il punto di partenza dopo 10 s"));
		StartSimulation();
	}
	mfm::Environment Env;
	Env.groundHeight = GroundHeightM;
	// Vento del meteo del mondo (profilo, turbolenza e raffiche).
	if (const UMelWorldSubsystem* Mondo = GetWorld()->GetSubsystem<UMelWorldSubsystem>())
	{
		Env.windField = Mondo->GetWindField();
		FpvCamera->PostProcessSettings.bOverride_AutoExposureBias = true;
		FpvCamera->PostProcessSettings.AutoExposureBias = Mondo->GetExposureBias();
	}
	// Disturbo e falsificazione del GPS dal mondo radio.
	if (Avionics)
		if (const UMelWorldSubsystem* Mondo = GetWorld()->GetSubsystem<UMelWorldSubsystem>())
			if (const mfm::RadioEnvironment* R = Mondo->GetRadioEnvironment())
			{
				const auto& St = Drone->body().state();
				R->gnssAt(St.position, St.orientation, FMath::Max(St.position.z - GroundHeightM, 0.0)).applyTo(Env.sensorEnv);
			}
	// Ostacoli entro 25 m: in un fotogramma il drone percorre al più un paio di metri.
	if (Gather)
	{
		Gather->Gather(GetWorld(), GetActorLocation(), 25.0, ElapsedS);
		Env.obstacles = &Gather->Obstacles;
	}
	// -MelVolaAlCompito (prove, con i comandi automatici): prua verso la zona del compito accettato, avanti fino a
	// 700 m dal centro, poi fermo a guardarla; se la deriva lo porta oltre 900 m riparte.
	if (bGuideToTask && bManualInput && bArmed)
		if (const UMelWorldSubsystem* Mg = GetWorld()->GetSubsystem<UMelWorldSubsystem>())
		{
			double Tx = 0, Ty = 0, Tr = 0;
			int32 Kind = 0;
			FString Title;
			const bool bLoaded = bDropOnTask && Drone->config().payloadMass > 0;
			if (Mg->GetGuideTask(bLoaded, Tx, Ty, Tr, Kind, Title))
			{
				const auto& Sp = Drone->body().state().position;
				// Ricognizione: non ci si ferma a guardare, si gira dentro la zona a 230 m dal suolo (fascia vista più
				// larga) passando per otto punti su un cerchio a poco più di metà raggio.
				const bool bRecon = Kind == 0 && !(bLoaded && Kind == 5);
				if (bRecon)
				{
					const double A = ReconLeg * PI / 4.0, Wx = Tx + 0.55 * Tr * FMath::Cos(A), Wy = Ty + 0.55 * Tr * FMath::Sin(A);
					if (FMath::Sqrt(FMath::Square(Wx - 16002.0 - Sp.x) + FMath::Square(Wy - 16002.0 - Sp.y)) < 200.0) ++ReconLeg;
					Tx = Wx;
					Ty = Wy;
				}
				const double Dx = Tx - 16002.0 - Sp.x, Dy = Ty - 16002.0 - Sp.y, Dist = FMath::Sqrt(Dx * Dx + Dy * Dy);
				double Err = FMath::FindDeltaAngleDegrees(Drone->telemetry().yaw, FMath::RadiansToDegrees(FMath::Atan2(Dy, Dx)));   // > 0: a sinistra
				const bool bDropRun = bLoaded && Kind == 5;
				if (bDropRun)
				{
					// -MelSganciaSulCompito: passa sopra il punto e sgancia quando il punto di caduta previsto (caduta
					// libera dalla quota attuale con la velocità attuale) è il più vicino al centro della zona.
					const mfm::Vec3 V = Drone->body().state().velocity;
					const double Vh = FMath::Sqrt(V.x * V.x + V.y * V.y);
					// Con la prua già verso il punto, corregge anche lo scarto fra rotta e rilevamento (il vento sposta di lato).
					if (Vh > 5.0 && FMath::Abs(Err) < 25.0)
						Err += 0.7 * FMath::Clamp(FMath::FindDeltaAngleDegrees(FMath::RadiansToDegrees(FMath::Atan2(V.y, V.x)), FMath::RadiansToDegrees(FMath::Atan2(Dy, Dx))), -20.0, 20.0);
					const double Tf = FMath::Sqrt(2.0 * FMath::Max(GetAltitudeM(), 1.f) / 9.81);
					const double Px = Dx - V.x * Tf, Py = Dy - V.y * Tf, Miss = FMath::Sqrt(Px * Px + Py * Py);
					if (Miss < 8.0 || (DropPrevMiss < 60.0 && Miss > DropPrevMiss + 0.5)) DropPayload();
					DropPrevMiss = Miss;
				}
				Yaw = static_cast<float>(FMath::Clamp(-Err / 45.0, -1.0, 1.0));
				if (bDropRun || bRecon) bGuideHold = false;
				else if (Dist < 700.0) bGuideHold = true;
				else if (Dist > 900.0) bGuideHold = false;
				Pitch = bGuideHold || FMath::Abs(Err) > 30.0 ? 0.f : GuidePitch;
				// Quota: 120–130 m dal suolo, dove il vento è meno forte; in ricognizione 225–235 m.
				const float AltGoal = bRecon ? 230.f : 125.f;
				Throttle = GetAltitudeM() > AltGoal + 5.f ? 0.3f : (GetAltitudeM() < AltGoal - 5.f ? 0.64f : 0.5f);
				GuideLogS += DeltaSeconds;
				if (GuideLogS >= 10.0)
				{
					GuideLogS = 0.0;
					int32 Sel = -1;
					const TArray<FString> Lines = Mg->GetTaskLines(Sel);
					UE_LOG(LogTemp, Display, TEXT("Melchior: guida al compito: %.0f m dal centro della zona, errore di prua %.0f°, %s, %.1f m/s | %s | esposizione %.0f %%"), Dist, Err,
						   bRecon ? TEXT("in ricognizione") : bGuideHold ? TEXT("fermo in osservazione") : TEXT("in avvicinamento"), Drone->body().state().velocity.norm(), *Title,
						   MotherExposure * 100.0);
				}
			}
		}
	// -MelAtterraDopo=<s> (con -MelStartAlt): dopo s secondi il pilota automatico scende piano in QUOTA, e una volta a
	// terra disarma. Serve a provare atterraggio, atterraggio di precisione e fine della sortita per disarmo.
	{
		static double LandAfter = -1.0;
		static const bool bLandTest = FParse::Value(FCommandLine::Get(), TEXT("MelAtterraDopo="), LandAfter);
		if (bLandTest && bManualInput && bArmed && ElapsedS >= LandAfter)
		{
			// Con -MelAtterraPreciso prima torna sopra il punto di decollo (prua verso il punto, avanti piano), poi
			// scende correggendo la deriva del vento: è la prova dell'atterraggio di precisione.
			static const bool bPrecise = FParse::Param(FCommandLine::Get(), TEXT("MelAtterraPreciso"));
			const mfm::Vec3 Lp = Drone->body().state().position, Lv = Drone->body().state().velocity;
			const double Hx = StHome.X - Lp.x, Hy = StHome.Y - Lp.y, Hd = FMath::Sqrt(Hx * Hx + Hy * Hy), Hv = FMath::Sqrt(Lv.x * Lv.x + Lv.y * Lv.y);
			Pitch = Roll = Yaw = 0.f;
			bool bDescend = true;
			if (bPrecise && Hd > 0.8)
			{
				const double Err = FMath::FindDeltaAngleDegrees(Drone->telemetry().yaw, FMath::RadiansToDegrees(FMath::Atan2(Hy, Hx)));
				Yaw = static_cast<float>(FMath::Clamp(-Err / 30.0, -1.0, 1.0));
				// Avanti in proporzione alla distanza, frenando se si arriva troppo in fretta.
				// Il termine che si accumula compensa il vento, che altrimenti lascia il drone fermo a qualche metro dal punto.
				static double HomeI = 0.0, HomeLogS = 0.0;
				HomeI = FMath::Clamp(HomeI + Hd * DeltaSeconds, 0.0, 12.0);
				if (FMath::Abs(Err) < 25.0) Pitch = static_cast<float>(FMath::Clamp(Hd / 14.0 - Hv / 10.0 + 0.02 * HomeI, -0.2, 0.4));
				bDescend = Hd < 2.0;
				HomeLogS += DeltaSeconds;
				if (HomeLogS >= 2.0)
				{
					HomeLogS = 0.0;
					UE_LOG(LogTemp, Display, TEXT("Melchior: atterraggio di prova: punto di decollo a %.1f m, errore di prua %.0f°, %.1f m/s, quota %.1f m, beccheggio %.2f"), Hd, Err, Hv, GetAltitudeM(), Pitch);
				}
			}
			Throttle = !bDescend ? 0.5f : (GetAltitudeM() > 4.f ? 0.28f : 0.40f);   // sotto i quattro metri più piano
			if (Drone->telemetry().onGround)
			{
				bArmed = false;
				UE_LOG(LogTemp, Display, TEXT("Melchior: atterraggio di prova: a terra dopo %.1f s, a %.1f m dal punto di decollo, disarmato"), ElapsedS, Hd);
			}
		}
	}
	// Pilota di prova che mira (prove dell'attacco): crociera in QUOTA con la prua sul bersaglio, poi picchiata in ANGOLO.
	if (bStrikeGuide && bManualInput && bArmed && !bExpended && Drone->config().payloadMass > 0)
		if (const UMelWorldSubsystem* Mg = GetWorld()->GetSubsystem<UMelWorldSubsystem>())
		{
			const mfm::Vec3 Sp = Drone->body().state().position, Sv = Drone->body().state().velocity;
			static const bool bChaseOnly = FParse::Param(FCommandLine::Get(), TEXT("MelGuidaConvoglio"));   // il punto di mira arriva solo dal convoglio
			if (StrikeGuideTarget.IsZero() && (Sp.x != 0.0 || Sp.y != 0.0) && !bChaseOnly)
			{
				double Ahead = 0.0, Gz = GroundHeightM;
				FParse::Value(FCommandLine::Get(), TEXT("MelBersaglioAvanti="), Ahead);
				Mg->CoarseGround(Sp.x + Ahead + 16002.0, Sp.y + 16002.0, Gz);
				StrikeGuideTarget = FVector(Sp.x + Ahead, Sp.y, Gz + 1.4);
				// -MelGuidaX/-MelGuidaY (coordinate del simulatore) e -MelGuidaAlt (m dal suolo): un altro punto di mira, per esempio un edificio.
				double Gx = 0.0, Gy = 0.0, Ga = 1.4;
				if (FParse::Value(FCommandLine::Get(), TEXT("MelGuidaX="), Gx) && FParse::Value(FCommandLine::Get(), TEXT("MelGuidaY="), Gy))
				{
					FParse::Value(FCommandLine::Get(), TEXT("MelGuidaAlt="), Ga);
					Mg->CoarseGround(Gx + 16002.0, Gy + 16002.0, Gz);
					StrikeGuideTarget = FVector(Gx, Gy, Gz + Ga);
				}
				UE_LOG(LogTemp, Display, TEXT("Melchior: attacco guidato: bersaglio a %.0f m, in (%.0f, %.0f) del simulatore"), FMath::Abs(Ahead), StrikeGuideTarget.X, StrikeGuideTarget.Y);
			}
			// -MelGuidaConvoglio: il punto di mira è il mezzo di convoglio più vicino, con l'anticipo per la sua velocità
			// (dove sarà quando il drone ci arriva, alla velocità di avvicinamento attuale).
			static const bool bChase = FParse::Param(FCommandLine::Get(), TEXT("MelGuidaConvoglio"));
			if (bChase)
			{
				FVector Up;
				if (Mg->NearestConvoyVehicle(MelCoords::ToUnreal(Sp), Up))
				{
					const mfm::Vec3 Tp = MelCoords::FromUnreal(Up);
					const FVector Now(Tp.x, Tp.y, Tp.z + 1.4);
					if (!StrikeGuideSeen.IsZero() && DeltaSeconds > 0) StrikeGuideVel = FMath::Lerp(StrikeGuideVel, (Now - StrikeGuideSeen) / DeltaSeconds, 0.1);
					StrikeGuideSeen = Now;
					const double Range = FVector::Dist(Now, FVector(Sp.x, Sp.y, Sp.z)), Tgo = FMath::Min(Range / FMath::Max(Drone->body().state().velocity.norm(), 8.0), 12.0);
					StrikeGuideTarget = Now + StrikeGuideVel * Tgo;
				}
				else if (!bStrikeDive) { Pitch = 0.f; Throttle = 0.5f; Yaw = 0.f; }   // nessun convoglio in vista: fermo in quota ad aspettare
			}
			if (!StrikeGuideTarget.IsZero())
			{
				const double Dx = StrikeGuideTarget.X - Sp.x, Dy = StrikeGuideTarget.Y - Sp.y, D = FMath::Sqrt(Dx * Dx + Dy * Dy), Hh = Sp.z - StrikeGuideTarget.Z;
				const double Vh = FMath::Sqrt(Sv.x * Sv.x + Sv.y * Sv.y);
				double Err = FMath::FindDeltaAngleDegrees(Drone->telemetry().yaw, FMath::RadiansToDegrees(FMath::Atan2(Dy, Dx)));   // > 0: bersaglio a sinistra
				// Con la prua già sul bersaglio si corregge anche lo scarto fra rotta e rilevamento (il vento sposta di lato).
				if (Vh > 5.0 && FMath::Abs(Err) < 25.0)
					Err += 0.8 * FMath::Clamp(FMath::FindDeltaAngleDegrees(FMath::RadiansToDegrees(FMath::Atan2(Sv.y, Sv.x)), FMath::RadiansToDegrees(FMath::Atan2(Dy, Dx))), -20.0, 20.0);
				Yaw = static_cast<float>(FMath::Clamp(-Err / 30.0, -1.0, 1.0));
				Roll = 0.f;
				// La picchiata comincia quando il bersaglio è 32° sotto l'orizzonte.
				if (!bStrikeDive && FMath::Abs(Err) < 8.0 && D < Hh / FMath::Tan(FMath::DegreesToRadians(32.0)))
				{
					bStrikeDive = true;
					UE_LOG(LogTemp, Display, TEXT("Melchior: attacco guidato: picchiata da %.0f m di quota, a %.0f m dal bersaglio, %.1f m/s"), Hh, D, Vh);
				}
				if (!bStrikeDive)
				{
					// Da lontano in fretta; nell'ultimo chilometro e mezzo piano, per entrare in picchiata a pochi metri al secondo.
					Pitch = FMath::Abs(Err) > 30.0 ? 0.f : (D > 1500.0 ? 0.9f : (Vh > 9.0 ? 0.f : 0.35f));
					Throttle = 0.5f;   // in QUOTA: tiene la quota
				}
				else
				{
					// Muso giù; il gas regola la pendenza: se la traiettoria è più ripida della linea al bersaglio, più gas.
					const double Want = FMath::Atan2(Hh, FMath::Max(D, 0.5)), Have = FMath::Atan2(-Sv.z, FMath::Max(Vh, 0.5));
					Pitch = 0.8f;
					Throttle = static_cast<float>(FMath::Clamp(0.42 + 1.6 * (Have - Want), 0.08, 0.95));
				}
				StrikeGuideLogS += DeltaSeconds;
				if (StrikeGuideLogS >= 1.0)
				{
					StrikeGuideLogS = 0.0;
					UE_LOG(LogTemp, Display, TEXT("Melchior: attacco guidato: %s, bersaglio a %.0f m, %.0f m più in basso, errore di prua %.0f°, %.1f m/s, gas %.2f"), bStrikeDive ? TEXT("in picchiata") : TEXT("in avvicinamento"), D, Hh, Err,
						   Drone->body().state().velocity.norm(), Throttle);
				}
			}
		}
	mfm::PilotInput In;
	Gcs.bAutoPilot = bManualInput || !Pad;
	if (bManualInput || !Pad)
	{
		In.roll = Roll;
		In.pitch = Pitch;
		In.yaw = Yaw;
		In.throttle = Throttle;
		In.armSwitch = bArmed;
		In.mode = StartAltitudeM > 0 && !bStrikeDive ? mfm::FlightMode::AltHold : mfm::FlightMode::Angle;
	}
	else
	{
		ReadInput(DeltaSeconds);
		const double Hover = Drone->telemetry().hoverEstimate > 0 ? Drone->telemetry().hoverEstimate : Drone->config().fc.hoverThrottle;
		In = mel::input::toPilotInput(*Pad, Hover);
	}
	In.linkValid = bLinkValid;   // dal collegamento radio del fotogramma precedente: senza, interviene il failsafe
	// Comandi rapidi del pad (azioni a impulso del nucleo dei comandi) e tasti della stazione di terra.
	if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		bool bToggleGcs = PC->WasInputKeyJustPressed(EKeys::M) || PC->WasInputKeyJustPressed(EKeys::Gamepad_RightThumbstick);
		if (Pad && !bManualInput)
			for (const mel::input::Action A : Pad->command().pulses)
			{
				if (A == mel::input::Action::OsdProfile && OsdPresets.Num() > 0) OsdPresetIndex = (OsdPresetIndex + 1) % OsdPresets.Num();
				else if (A == mel::input::Action::VtxChannelNext) VtxChannelIndex = (VtxChannelIndex + 1) % 8;
				else if (A == mel::input::Action::CameraMode) CameraModeIndex = (CameraModeIndex + 1) % 2;
				else if (A == mel::input::Action::OpenGcs) bToggleGcs = true;
				else if (A == mel::input::Action::PayloadRelease) DropPayload();   // il nucleo dei comandi lo dà solo a spoletta armata
			}
		if (bToggleGcs) Gcs.bOpen = !Gcs.bOpen;
		// Telecamera ventrale (V, o dorsale destro): guarda in giù, per lo sgancio dall'alto.
		if (!Gcs.bOpen && (PC->WasInputKeyJustPressed(EKeys::V) || PC->WasInputKeyJustPressed(EKeys::Gamepad_RightShoulder))) SetBellyCam(!Gcs.bBellyCam);
		// Potenza del trasmettitore video: 25, 200, 600 mW (P, o dorsale sinistro + croce a sinistra dal menu rapido).
		Gcs.bQuickMenu = !Gcs.bOpen && (PC->IsInputKeyDown(EKeys::Q) || PC->IsInputKeyDown(EKeys::Gamepad_LeftShoulder));
		if (PC->WasInputKeyJustPressed(EKeys::P) || (Gcs.bQuickMenu && PC->WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Left)))
			VtxPowerIndex = (VtxPowerIndex + 1) % 3;
		if (Gcs.bOpen)
		{
			// Schede: 1, 2, 3 (dal pad: Back le scorre). K: copertura prevista a 20, 50 o 120 m, poi spenta. B: rilevamento.
			if (PC->WasInputKeyJustPressed(EKeys::One)) Gcs.Page = 0;
			if (PC->WasInputKeyJustPressed(EKeys::Two)) Gcs.Page = 1;
			if (PC->WasInputKeyJustPressed(EKeys::Three)) Gcs.Page = 2;
			if (PC->WasInputKeyJustPressed(EKeys::Gamepad_Special_Left)) Gcs.Page = (Gcs.Page + 1) % 3;
			if (PC->WasInputKeyJustPressed(EKeys::K) && Avionics)
			{
				static const double Alts[] = {20.0, 50.0, 120.0};
				CoverageAltIndex = CoverageAltIndex >= 2 ? -1 : CoverageAltIndex + 1;
				if (CoverageAltIndex < 0) Gcs.Coverage = FMelGcsData::FCoverage();
				else ComputeCoverage(Alts[CoverageAltIndex]);
			}
			if (PC->WasInputKeyJustPressed(EKeys::B) && Avionics) TakeBearings();
			// Allestimento, solo a terra e disarmati: D cambia drone (radio o fibra), R cambia ripetitore.
			const bool bCarriedNow = Avionics && Avionics->bCarried;
			const bool bOnGround = Drone && !Drone->telemetry().armed && (GetAltitudeM() < 1.0f || bCarriedNow);
			if (bOnGround && PC->WasInputKeyJustPressed(EKeys::D))
			{
				bFiberDrone = !bFiberDrone;
				bStarted = false;      // al prossimo fotogramma StartSimulation riallestisce drone, radio e fibra
				WaitGroundS = 0.0;
				StartAltitudeM = -1.0;
			}
			// L: nessun carico → carico da sgancio da 0,6 kg → carica d'urto da 0,6 kg → nessuno (cambia massa e gambe: il
			// drone si riallestisce).
			if (bOnGround && !bCarriedNow && PC->WasInputKeyJustPressed(EKeys::L))
			{
				if (PayloadKg <= 0.f) { PayloadKg = 0.6f; bStrike = false; }
				else if (!bStrike) bStrike = true;
				else { PayloadKg = 0.f; bStrike = false; }
				UE_LOG(LogTemp, Display, TEXT("Melchior: allestimento: %s"), PayloadKg <= 0.f ? TEXT("nessun carico") : bStrike ? TEXT("carica d'urto da 0,6 kg") : TEXT("carico da sgancio da 0,6 kg"));
				bStarted = false;
				WaitGroundS = 0.0;
				StartAltitudeM = -1.0;
			}
			if (bOnGround && PC->WasInputKeyJustPressed(EKeys::R))
			{
				RelayIndex = (RelayIndex + 1) % 4;
				if (bCarriedNow)
				{
					// L'FPV era nel vano del drone madre: torna a terra accanto alla stazione e si riallestisce.
					SetActorLocation(MelCoords::ToUnreal(Avionics->Radio.station().position));
					bStarted = false;
					WaitGroundS = 0.0;
					return;
				}
				ApplyRelay();
			}
			// T: salta il trasferimento del drone madre fino all'orbita (il volo è calcolato lo stesso, batteria compresa).
			if (bCarriedNow && Avionics->Mother && !Avionics->bMotherOrbit && PC->WasInputKeyJustPressed(EKeys::T))
			{
				UMelWorldSubsystem* Mw = GetWorld()->GetSubsystem<UMelWorldSubsystem>();
				for (int32 i = 0; i < 4000 && !Avionics->Mother->arrived(); ++i)
				{
					double Gz = 0.0;
					const mfm::Vec3 Mp = Avionics->Mother->position();
					if (Mw) Mw->CoarseGround(Mp.x + 16002.0, Mp.y + 16002.0, Gz);
					Avionics->Mother->step(0.25, Drone->telemetry().wind, Gz);
				}
			}
		}
		// Compiti: N sceglie il successivo, Invio accetta, Backspace rifiuta (dal pad, con la stazione aperta: Y, A, B).
		if (UMelWorldSubsystem* Mondo = GetWorld()->GetSubsystem<UMelWorldSubsystem>())
		{
			const bool bPad = Gcs.bOpen;
			if (PC->WasInputKeyJustPressed(EKeys::N) || (bPad && PC->WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Top))) Mondo->SelectNextTask();
			if (PC->WasInputKeyJustPressed(EKeys::Enter) || (bPad && PC->WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Bottom))) Mondo->AcceptSelectedTask();
			if (PC->WasInputKeyJustPressed(EKeys::BackSpace) || (bPad && PC->WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Right))) Mondo->DeclineSelectedTask();
		}
	}
	// Con la stazione aperta il pilota guarda il tablet: il drone continua da solo nella modalità corrente, con le
	// levette al centro (design/05, decisione 2). In ACRO è un rischio vero.
	if (Gcs.bOpen && !bManualInput)
	{
		In.roll = In.pitch = In.yaw = 0.0;
		In.throttle = Drone->telemetry().hoverEstimate > 0 ? Drone->telemetry().hoverEstimate : Drone->config().fc.hoverThrottle;
	}
	// Nel vano del drone madre l'FPV è spento e viaggia con lui; armare lo rilascia (oppure -MelRilascio=<s>).
	bool bInBay = false;
	if (Avionics && Avionics->bCarried && Avionics->Mother)
	{
		mfm::MotherDrone& M = *Avionics->Mother;
		CarriedS += DeltaSeconds;
		const bool bWant = (In.armSwitch && !bPrevArmSwitch && CarriedS > 1.0) || (AutoReleaseS >= 0 && CarriedS >= AutoReleaseS) || bForceRelease;
		std::optional<mfm::FpvRelease> Rel;
		if (bWant) Rel = M.release(0);
		if (Rel)
		{
			Avionics->bCarried = false;
			Drone->resetInFlight(Rel->position, Rel->velocity, Rel->yawRad);
			if (AutoReleaseS >= 0)
			{
				bManualInput = true;
				bArmed = true;
				Throttle = 0.5f;
				StartAltitudeM = 300.0;   // da qui in poi comandi automatici in QUOTA, come nelle partenze in volo
				FParse::Value(FCommandLine::Get(), TEXT("MelPitch="), Pitch);
				GuidePitch = Pitch;
				In.mode = mfm::FlightMode::AltHold;
				In.roll = In.yaw = 0.0;
				In.pitch = Pitch;
				In.throttle = Throttle;
			}
			// Armamento al rilascio: un passo con il gas a zero, poi i comandi del pilota.
			mfm::PilotInput Arm = In;
			Arm.armSwitch = true;
			Arm.throttle = 0.0;
			Arm.roll = Arm.pitch = Arm.yaw = 0.0;
			Drone->step(Arm, Env, kStep);
			In.armSwitch = true;
			Accumulator = 0.0;
			UE_LOG(LogTemp, Display, TEXT("Melchior: RILASCIO dal drone madre a %.0f m dal suolo, %.1f m/s, a %.1f km dalla stazione"), Rel->position.z - GroundHeightM,
				   Rel->velocity.norm(), (Rel->position - Avionics->Radio.station().position).norm() / 1000.0);
		}
		else
		{
			bInBay = true;
			const mfm::Vec3 Bay = M.position() + M.relay().attitude.rotate(M.spec().bayOffset);
			Drone->resetInFlight(Bay, M.velocity(), M.heading());
			Accumulator = 0.0;
		}
	}
	bPrevArmSwitch = In.armSwitch;
	if (!bInBay) Accumulator += DeltaSeconds;
	int Steps = 0;
	while (Accumulator >= kStep && Steps < kMaxStepsPerFrame)
	{
		if (Avionics && Avionics->Fiber)
		{
			// La fibra si svolge, pesa e tira: forza nel punto d'uscita e massa della bobina che cala (come nelle prove del simulatore).
			const auto& Fs = Drone->body().state();
			const mfm::Vec3 Exit = Fs.position + Fs.orientation.rotate(Drone->config().fiberExitPosition - Drone->body().massProperties().centerOfMass);
			Avionics->Fiber->step(Exit, Fs.velocity, kStep, Drone->telemetry().wind);
			Env.externalForceWorld = Avionics->Fiber->status().forceOnDrone;
			Env.externalForcePointBody = Drone->config().fiberExitPosition;
			Drone->setSpoolMass(Avionics->Fiber->status().spoolMassKg);
		}
		Drone->step(In, Env, kStep);
		Accumulator -= kStep;
		++Steps;
	}
	if (Steps == kMaxStepsPerFrame) Accumulator = 0.0;  // fotogramma troppo lungo: niente spirale di recupero
	{
		// Registro degli urti: inizio di un contatto con un ostacolo rigido e ingresso in una chioma.
		const auto& T = Drone->telemetry();
		const bool Touching = T.obstacleContacts > 0;
		if (Touching && !bWasTouching)
			UE_LOG(LogTemp, Display, TEXT("Melchior: urto contro un ostacolo a %.1f m/s (%d punti, danno %.2f)"), T.velocity.norm(), T.obstacleContacts,
				   Drone->damage().severityScore());
		if (T.inFoliage && !bWasInFoliage)
			UE_LOG(LogTemp, Display, TEXT("Melchior: dentro una chioma a %.1f m/s"), T.velocity.norm());
		bWasTouching = Touching;
		bWasInFoliage = T.inFoliage;
	}
	FMelPilot Pilot;
	Pilot.Throttle = In.throttle;
	StepAvionics(Pilot, DeltaSeconds);
	UpdateAudio(DeltaSeconds);
	UpdateProps(DeltaSeconds);
	UpdateLoad(DeltaSeconds);
	UpdateStats(DeltaSeconds);
	UpdateCourse(DeltaSeconds);
	UpdateMissionFlight(DeltaSeconds);
	// Scossa della telecamera: qualche grado che si smorza in mezzo secondo (non con il video digitale fermo).
	if (ShakeLeftS > 0.f && !bCamHeld)
	{
		ShakeLeftS = FMath::Max(0.f, ShakeLeftS - DeltaSeconds);
		const float Amp = ShakeDeg * FMath::Square(ShakeLeftS / 0.55f);
		const FRotator Base = Gcs.bBellyCam ? FRotator(-90.0, 0.0, 0.0) : FlightCamRot;
		const double Tm = ElapsedS * 40.0;
		FpvCamera->SetRelativeRotation(Base + FRotator(Amp * FMath::Sin(Tm * 1.3), Amp * 0.6f * FMath::Sin(Tm * 1.7 + 1.0), Amp * 0.8f * FMath::Sin(Tm * 2.1 + 2.0)));
		if (ShakeLeftS <= 0.f) { ShakeDeg = 0.f; FpvCamera->SetRelativeRotation(Base); }
	}
	const auto& S = Drone->body().state();
	SetActorLocationAndRotation(MelCoords::ToUnreal(S.position), MelCoords::ToUnreal(S.orientation));
	// Telecamera inferiore stabilizzata: guarda dritto in giù qualunque sia l'inclinazione del drone, con la prua in
	// alto nell'immagine. Fissa al telaio oscillava a ogni correzione e non si capiva più dove andava il drone.
	if (Gcs.bBellyCam && !bCamHeld) FpvCamera->SetWorldRotation(FRotator(-90.0, GetActorRotation().Yaw, 0.0));

	ElapsedS += DeltaSeconds;
	if (bLogFps)
	{
		++FpsFrames;
		FpsTime += DeltaSeconds;
		FpsWorst = FMath::Max(FpsWorst, double(DeltaSeconds));
		if (FpsTime >= 5.0)
		{
			UE_LOG(LogTemp, Display, TEXT("Melchior: %.1f fotogrammi/s (medio %.1f ms, peggiore %.1f ms) a %.0f m dal suolo"), FpsFrames / FpsTime,
				   1000.0 * FpsTime / FpsFrames, 1000.0 * FpsWorst, GetAltitudeM());
			FpsFrames = 0;
			FpsTime = FpsWorst = 0.0;
		}
	}
	if (ScreenshotAfterS > 0 && !bScreenshotTaken && ElapsedS >= ScreenshotAfterS)
	{
		const FString Path = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Immagini"), TEXT("drone.png"));
		FScreenshotRequest::RequestScreenshot(Path, false, false);
		bScreenshotTaken = true;
		const auto& Pos = Drone->body().state().position;
		UE_LOG(LogTemp, Display, TEXT("Melchior: immagine richiesta in %s (drone in (%.0f, %.0f) m, a %.1f m dal suolo, %.1f m/s)"), *Path, Pos.x,
			   Pos.y, GetAltitudeM(), Drone->body().state().velocity.norm());
		if (Avionics && Avionics->Mother)
			UE_LOG(LogTemp, Display, TEXT("Melchior: Albatra-M in (%.0f, %.0f, %.0f) m, prua %.0f°"), Avionics->Mother->position().x, Avionics->Mother->position().y,
				   Avionics->Mother->position().z, FMath::RadiansToDegrees(Avionics->Mother->heading()));
			UE_LOG(LogTemp, Display, TEXT("Melchior: Albatra-M: esposizione %.1f %%, difesa aerea avversaria in servizio a %.0f m"), MotherExposure * 100.0, Gcs.MotherAirDefenceM);
	}
	if (bScreenshotTaken && ElapsedS >= ScreenshotAfterS + 3.0) FPlatformMisc::RequestExit(false);
}

void AMelDronePawn::ReadInput(double Dt)
{
	// Gamepad tramite l'input di Unreal (su Linux viene da SDL) e tastiera di riserva, verso il formato grezzo del
	// nucleo dei comandi: assi come SDL (y positivo in basso), grilletti 0..1, pulsanti standard.
	APlayerController* PC = Cast<APlayerController>(GetController());
	mel::input::RawState S;
	S.axes.assign(mel::input::GamepadAxes, 0.0);
	S.buttons.assign(mel::input::GamepadButtons, false);
	if (PC)
	{
		using namespace mel::input;
		auto Axis = [&](const FKey& K) { return static_cast<double>(PC->GetInputAnalogKeyState(K)); };
		auto Down = [&](const FKey& K) { return PC->IsInputKeyDown(K); };
		auto Key = [&](const FKey& Pos, const FKey& Neg) { return (Down(Pos) ? 1.0 : 0.0) - (Down(Neg) ? 1.0 : 0.0); };
		S.axes[LeftX] = FMath::Clamp(Axis(EKeys::Gamepad_LeftX) + Key(EKeys::D, EKeys::A), -1.0, 1.0);
		S.axes[LeftY] = FMath::Clamp(-Axis(EKeys::Gamepad_LeftY) - Key(EKeys::W, EKeys::S), -1.0, 1.0);
		S.axes[RightX] = FMath::Clamp(Axis(EKeys::Gamepad_RightX) + Key(EKeys::Right, EKeys::Left), -1.0, 1.0);
		S.axes[RightY] = FMath::Clamp(-Axis(EKeys::Gamepad_RightY) - Key(EKeys::Up, EKeys::Down), -1.0, 1.0);
		// Smorzamento delle levette (regolazione del pad): filtro del primo ordine sui quattro assi.
		if (StickSmoothS > 1e-4 && Dt > 0)
		{
			const double A = 1.0 - FMath::Exp(-Dt / StickSmoothS);
			int32 n = 0;
			for (int Ax : {LeftX, LeftY, RightX, RightY}) { StickSmooth[n] += (S.axes[Ax] - StickSmooth[n]) * A; S.axes[Ax] = StickSmooth[n]; ++n; }
		}
		S.axes[TriggerLeft] = FMath::Max(Axis(EKeys::Gamepad_LeftTriggerAxis), Down(EKeys::SpaceBar) ? 1.0 : 0.0);
		S.axes[TriggerRight] = FMath::Max(Axis(EKeys::Gamepad_RightTriggerAxis), Down(EKeys::R) ? 1.0 : 0.0);
		S.buttons[South] = Down(EKeys::Gamepad_FaceButton_Bottom);
		S.buttons[East] = Down(EKeys::Gamepad_FaceButton_Right);
		S.buttons[West] = Down(EKeys::Gamepad_FaceButton_Left) || Down(EKeys::T);
		S.buttons[North] = Down(EKeys::Gamepad_FaceButton_Top) || Down(EKeys::Tab);
		S.buttons[Back] = Down(EKeys::Gamepad_Special_Left) || Down(EKeys::F);
		S.buttons[Start] = Down(EKeys::Gamepad_Special_Right) || Down(EKeys::F);
		S.buttons[LeftStick] = Down(EKeys::Gamepad_LeftThumbstick);
		S.buttons[RightStick] = Down(EKeys::Gamepad_RightThumbstick);
		S.buttons[LeftShoulder] = Down(EKeys::Gamepad_LeftShoulder);
		S.buttons[RightShoulder] = Down(EKeys::Gamepad_RightShoulder);
		S.buttons[DpadUp] = Down(EKeys::Gamepad_DPad_Up) || Down(EKeys::C);
		S.buttons[DpadDown] = Down(EKeys::Gamepad_DPad_Down);
		S.buttons[DpadLeft] = Down(EKeys::Gamepad_DPad_Left) || Down(EKeys::X);
		S.buttons[DpadRight] = Down(EKeys::Gamepad_DPad_Right) || Down(EKeys::O);
		// Il pad si considera visto al primo asse o pulsante mosso: lo dice il registro e lo mostra la guida a schermo.
		if (!Gcs.bPadSeen)
		{
			bool bAny = false;
			for (const FKey& K : {EKeys::Gamepad_LeftX, EKeys::Gamepad_LeftY, EKeys::Gamepad_RightX, EKeys::Gamepad_RightY, EKeys::Gamepad_LeftTriggerAxis, EKeys::Gamepad_RightTriggerAxis})
				bAny |= FMath::Abs(Axis(K)) > 0.25;
			for (const FKey& K : {EKeys::Gamepad_FaceButton_Bottom, EKeys::Gamepad_FaceButton_Right, EKeys::Gamepad_FaceButton_Left, EKeys::Gamepad_FaceButton_Top, EKeys::Gamepad_Special_Left,
								  EKeys::Gamepad_Special_Right, EKeys::Gamepad_LeftShoulder, EKeys::Gamepad_RightShoulder, EKeys::Gamepad_DPad_Up, EKeys::Gamepad_DPad_Down, EKeys::Gamepad_DPad_Left,
								  EKeys::Gamepad_DPad_Right, EKeys::Gamepad_LeftThumbstick, EKeys::Gamepad_RightThumbstick})
				bAny |= Down(K);
			if (bAny)
			{
				Gcs.bPadSeen = true;
				UE_LOG(LogTemp, Display, TEXT("Melchior: pad visto dal gioco (levette %.2f %.2f | %.2f %.2f, grilletti %.2f %.2f)"), Axis(EKeys::Gamepad_LeftX), Axis(EKeys::Gamepad_LeftY),
					   Axis(EKeys::Gamepad_RightX), Axis(EKeys::Gamepad_RightY), Axis(EKeys::Gamepad_LeftTriggerAxis), Axis(EKeys::Gamepad_RightTriggerAxis));
			}
		}
	}
	const bool bWasArmed = Pad->command().armed;
	Pad->update(S, Dt);
	const mel::input::Command& Cmd = Pad->command();
	Gcs.bPilotArmed = Cmd.armed;
	Gcs.bClutch = Pad->clutchEngaged();
	Gcs.ThrottleStick = static_cast<float>(Cmd.throttleStick);
	Gcs.ArmHold = static_cast<float>(Pad->armHold());
	Gcs.PilotMode = Cmd.mode == mel::input::FlightModeSel::Acro ? 0 : Cmd.mode == mel::input::FlightModeSel::Angle ? 1 : Cmd.mode == mel::input::FlightModeSel::Position ? 3 : 2;
	if (Cmd.armed != bWasArmed) UE_LOG(LogTemp, Display, TEXT("Melchior: comandi del pilota: %s"), Cmd.armed ? TEXT("armato") : TEXT("disarmato"));
}

float AMelDronePawn::GetAltitudeM() const { return Drone ? static_cast<float>(Drone->telemetry().position.z - GroundHeightM) : 0.f; }
float AMelDronePawn::GetBatteryVoltage() const { return Drone ? static_cast<float>(Drone->telemetry().batteryVoltage) : 0.f; }

// Radio, mondo radio, compiti e OSD: una volta per fotogramma.
void AMelDronePawn::StepAvionics(const FMelPilot& Pilot, double Dt)
{
	if (!Avionics || !Drone || Dt <= 0) return;
	const auto& St = Drone->body().state();
	const double Agl = FMath::Max(St.position.z - GroundHeightM, 0.0);
	UMelWorldSubsystem* Mondo = GetWorld()->GetSubsystem<UMelWorldSubsystem>();
	// Il mondo radio avanza con le nostre emissioni (i goniometri avversari le ascoltano), poi il collegamento.
	const bool bFiberLink = Avionics->Fiber.IsValid();
	if (Mondo)
	{
		// In fibra il drone e la stazione non emettono nulla: i goniometri non hanno niente da ascoltare.
		if (bFiberLink) Avionics->Emissions.clear();
		else Avionics->Emissions = (Avionics->bViaRelay && Avionics->RelayRadio ? *Avionics->RelayRadio : Avionics->Radio).emissions(St.position, St.orientation, Agl);
		if (mfm::RadioEnvironment* R = Mondo->GetRadioEnvironment()) R->step(Dt, Avionics->Emissions);
	}
	if (Avionics->bRelay) Avionics->RelayRef().step(Dt);
	if (Avionics->Mother)
	{
		mfm::MotherDrone& M = *Avionics->Mother;
		double Gz = 0.0;
		if (Mondo) Mondo->CoarseGround(M.position().x + 16002.0, M.position().y + 16002.0, Gz);
		M.step(Dt, Drone->telemetry().wind, Gz);
		// Ogni 2 s: se il compito accettato è cambiato, il velivolo va alla nuova orbita.
		MotherPlanS += Dt;
		if (MotherPlanS >= 2.0 && Mondo)
		{
			MotherPlanS = 0.0;
			double Ox = 0, Oy = 0, Oz = 0;
			// Finito il compito, il velivolo non torna in attesa finché l'FPV è in volo: gli toglierebbe il video.
			double Ax = 0, Ay = 0;
			FString At;
			const bool bFpvFlying = !Avionics->bCarried && Drone->telemetry().armed && Agl > 2.0;
			if (bFpvFlying && !Mondo->GetAcceptedTask(Ax, Ay, At)) { /* resta dov'è */ }
			else if (PickMotherOrbit(Ox, Oy) && FMath::Sqrt(FMath::Square(Ox - 16002.0 - Avionics->OrbitCentre.x) + FMath::Square(Oy - 16002.0 - Avionics->OrbitCentre.y)) > 300.0)
			{
				Mondo->CoarseGround(Ox, Oy, Oz);
				Avionics->OrbitCentre = mfm::Vec3{Ox - 16002.0, Oy - 16002.0, Oz};
				M.goTo(Avionics->OrbitCentre, 300.0);
				Avionics->bMotherOrbit = false;
				UE_LOG(LogTemp, Display, TEXT("Melchior: Albatra-M verso la nuova orbita in (%.0f, %.0f) di mappa, a %.1f km%s"), Ox, Oy,
					   (Avionics->OrbitCentre - M.position()).norm() / 1000.0, Gcs.MotherTask.IsEmpty() ? TEXT(" (attesa)") : *FString::Printf(TEXT(", a %.1f km dalla zona di \"%s\""), Gcs.MotherOrbitToTaskM / 1000.f, *Gcs.MotherTask));
			}
		}
		// Esposizione oltre la linea: indice astratto, senza armi. Cresce quando il velivolo è a meno di 1 km dalla linea
		// o oltre (al massimo, da 2 km oltre in poi, si perde in 20 minuti). Se sta ripetendo (emette) conta il
		// goniometro avversario attivo più vicino: ×2 entro 3 km, ×1 oltre 8 km, in proporzione in mezzo; se nessuno è
		// attivo le emissioni non pesano. La metà di notte e la metà con meno di 5 km di visibilità. Dalla nostra parte
		// cala in 15 minuti.
		if (Mondo && Mondo->GetMelWorld() && M.alive())
		{
			const double Own = Mondo->OwnSideDistance(M.position().x + 16002.0, M.position().y + 16002.0);
			double Rate = FMath::Clamp((1000.0 - Own) / 3000.0, 0.0, 1.0) / 1200.0;
			double NearDf = -1.0;
			if (const mfm::RadioEnvironment* Re = Mondo->GetRadioEnvironment())
				for (const mfm::DfSensor& S : Re->dfSensors)
				{
					const double Dd = FMath::Sqrt(FMath::Square(S.position.x - M.position().x) + FMath::Square(S.position.y - M.position().y));
					if (NearDf < 0.0 || Dd < NearDf) NearDf = Dd;
				}
			Gcs.MotherNearestDfM = static_cast<float>(NearDf);
			if (Avionics->bViaRelay && NearDf >= 0.0) Rate *= 1.0 + FMath::Clamp((8000.0 - NearDf) / 5000.0, 0.0, 1.0);
			if (Mondo->IsNight()) Rate *= 0.5;
			if (Mondo->GetVisibilityM() < 5000.0) Rate *= 0.5;
			// Difesa aerea avversaria in servizio (design/15): il suo radar non guarda né la linea né la luce. Entro
			// 6 km l'indice cresce comunque; a 2 km o meno il velivolo è perso in cinque minuti. Metterla fuori servizio
			// toglie la minaccia.
			const double Ada = Mondo->NearestAirDefenceM(M.position().x + 16002.0, M.position().y + 16002.0);
			Gcs.MotherAirDefenceM = static_cast<float>(Ada);
			if (Ada >= 0.0) Rate = FMath::Max(Rate, 0.0) + FMath::Clamp((6000.0 - Ada) / 4000.0, 0.0, 1.0) / 300.0;
			if (Rate <= 0.0) Rate = -1.0 / 900.0;
			MotherExposure = FMath::Clamp(MotherExposure + Rate * Dt, 0.0, 1.0);
			Gcs.MotherExposure = static_cast<float>(MotherExposure);
			Gcs.MotherLossInS = Rate > 0.0 ? static_cast<float>((1.0 - MotherExposure) / Rate) : -1.f;
			Gcs.MotherNowOwnSideM = static_cast<float>(Own);
			if (MotherExposure >= 1.0)
			{
				// Perso. Se l'FPV è ancora nel vano parte il rilascio d'emergenza, e il velivolo cade al fotogramma dopo.
				if (Avionics->bCarried) bForceRelease = true;
				else
				{
					M.lose();
					bForceRelease = false;
					UE_LOG(LogTemp, Display, TEXT("Melchior: ALBATRA-M PERSO a %.1f km oltre la linea di contatto, %.1f km dalla stazione"), -Own / 1000.0,
						   (M.position() - Avionics->Radio.station().position).norm() / 1000.0);
					Mondo->ReportLoss(TEXT("Albatra-M"), 150, FString::Printf(TEXT("Albatra-M perso %.1f km oltre la linea: -150 punti"), FMath::Max(-Own, 0.0) / 1000.0));
				}
			}
		}
		if (MotherMesh) MotherMesh->SetWorldLocationAndRotation(MelCoords::ToUnreal(M.position()), MelCoords::ToUnreal(M.relay().attitude));
		if (!Avionics->bMotherOrbit && M.arrived())
		{
			M.orbit(Avionics->OrbitCentre, 600.0, 300.0);
			Avionics->bMotherOrbit = true;
			UE_LOG(LogTemp, Display, TEXT("Melchior: Albatra-M in orbita a %.1f km dalla stazione (energia usata %.0f Wh, autonomia %.1f h)"),
				   (M.position() - Avionics->Radio.station().position).norm() / 1000.0, M.energyUsedWh(), M.enduranceS() / 3600.0);
		}
	}
	// Inseguitore d'antenna della stazione: le antenne direttive seguono il drone in azimut e in elevazione (oltre 20 m,
	// per non impazzire quando il drone è sopra la stazione), con la lentezza di un brandeggio vero (30°/s).
	{
		mfm::GroundStation& Gs = Avionics->Radio.station();
		// Con il ripetitore la stazione punta il ripetitore, non il drone.
		const mfm::Vec3 Aim = Avionics->bRelay && Avionics->bViaRelay ? Avionics->RelayRef().position : St.position;
		const mfm::Vec3 To{Aim.x - Gs.position.x, Aim.y - Gs.position.y, Aim.z - Gs.position.z};
		const double Horiz = FMath::Sqrt(To.x * To.x + To.y * To.y);
		if (Horiz > 20.0)
		{
			const double MaxStep = FMath::DegreesToRadians(30.0) * Dt;
			const double WantYaw = FMath::Atan2(To.y, To.x), WantPitch = FMath::Clamp(FMath::Atan2(To.z, Horiz), 0.0, FMath::DegreesToRadians(70.0));
			Gs.yawRad += FMath::Clamp(FMath::FindDeltaAngleRadians(Gs.yawRad, WantYaw), -MaxStep, MaxStep);
			Gs.pitchRad += FMath::Clamp(WantPitch - Gs.pitchRad, -MaxStep, MaxStep);
		}
	}
	if (bFiberLink)
	{
		// Collegamento in fibra: comando e video passano dal cavo finché è intero; immune ai disturbi.
		mfm::RadioStatus& F = Avionics->FiberStatus;
		F = mfm::RadioStatus();
		F.control = Avionics->Fiber->control();
		F.video = Avionics->Fiber->video();
		const mfm::GroundStation& G0 = Avionics->Radio.station();
		F.distanceM = (St.position - G0.position).norm();
	}
	const mfm::RadioStatus* Chosen = &Avionics->FiberStatus;
	if (!bFiberLink)
	{
		const mfm::RadioStatus& Direct = Avionics->Radio.step(St.position, St.orientation, Agl, Dt);
		Chosen = &Direct;
		if (Avionics->bRelay && Avionics->RelayRadio)
		{
			// Passaggio automatico: la stazione usa la catena con il video migliore (3 dB di isteresi), purché il comando regga.
			Avionics->RelayRadio->station() = Avionics->Radio.station();
			Avionics->RelayRadio->drone() = Avionics->Radio.drone();
			const mfm::RadioStatus& Via = Avionics->RelayRadio->step(St.position, St.orientation, Agl, Dt);
			const double Bias = Avionics->bViaRelay ? 3.0 : -3.0;
			const bool bWant = Via.control.valid && (!Direct.control.valid || Via.video.snrDb + Bias > Direct.video.snrDb);
			if (bWant != Avionics->bViaRelay)
			{
				Avionics->bViaRelay = bWant;
				UE_LOG(LogTemp, Display, TEXT("Melchior: collegamento %s a %.0f m dalla stazione (video diretto %.0f dB, via ripetitore %.0f dB)"),
					   bWant ? TEXT("passato al RIPETITORE") : TEXT("tornato DIRETTO"), Direct.distanceM, Direct.video.snrDb, Via.video.snrDb);
			}
			if (Avionics->bViaRelay) Chosen = &Via;
		}
		else Avionics->bViaRelay = false;
	}
	Avionics->Active = Chosen;
	const mfm::RadioStatus& Rs = *Chosen;
	bLinkValid = Rs.control.valid;
	LinkQuality = static_cast<float>(Rs.control.lqPercent);
	VideoNoise = static_cast<float>(Rs.video.noise);
	if (bLinkValid != bWasLinkValid)
		UE_LOG(LogTemp, Display, TEXT("Melchior: collegamento di comando %s a %.0f m dalla stazione (RSSI %.0f dBm, disturbo %.0f dBm)"),
			   bLinkValid ? TEXT("ripreso") : TEXT("PERSO"), Rs.distanceM, Rs.control.rssiDbm, Rs.control.interferenceDbm);
	// Il disturbo al limite della soglia va e viene: nel registro "cessato" compare solo dopo 10 s senza disturbo.
	JamQuietS = Rs.control.jammed ? 0.0 : JamQuietS + Dt;
	const bool bJamNow = Rs.control.jammed || (bWasJammed && JamQuietS < 10.0);
	if (bJamNow != bWasJammed)
		UE_LOG(LogTemp, Display, TEXT("Melchior: disturbo sul comando %s (%.0f dBm, qualità %.0f %%)"), bJamNow ? TEXT("rilevato") : TEXT("cessato"),
			   Rs.control.interferenceDbm, Rs.control.lqPercent);
	bWasLinkValid = bLinkValid;
	bWasJammed = bJamNow;
	RadioLogS += Dt;
	if (bLogFps && RadioLogS >= 5.0)
	{
		RadioLogS = 0.0;
		UE_LOG(LogTemp, Display, TEXT("Melchior: radio a %.0f m: comando %.0f %% (RSSI %.0f dBm), video SNR %.0f dB, rumore %.2f%s"), Rs.distanceM,
			   Rs.control.lqPercent, Rs.control.rssiDbm, Rs.video.snrDb, Rs.video.noise, Rs.control.jammed ? TEXT(", DISTURBATO") : TEXT(""));
	}
	// Il video analogico degradato si vede: neve (grana) e perdita di colore.
	FpvCamera->PostProcessSettings.bOverride_FilmGrainIntensity = true;
	// Quadratica: un collegamento appena imperfetto dà una grana lieve, uno debole la neve piena.
	FpvCamera->PostProcessSettings.FilmGrainIntensity = static_cast<float>(FMath::Clamp(Rs.video.noise * Rs.video.noise * 8.0, 0.0, 6.0));
	FpvCamera->PostProcessSettings.bOverride_ColorSaturation = true;
	const float Sat = static_cast<float>(1.0 - FMath::Clamp(Rs.video.colorLoss, 0.0, 1.0));
	FpvCamera->PostProcessSettings.ColorSaturation = FVector4(Sat, Sat, Sat, 1.f);
	// Il video digitale degradato si vede in un altro modo: niente neve, ma dettaglio che si perde, blocchi, scatti,
	// immagine ferma e poi nessuna immagine. Il flusso cala da 25 a 3 Mbit/s e il ritardo cresce.
	{
		const bool bDig = Gcs.bDigitalVideo && !bFiberLink;
		Gcs.VideoBlocking = bDig ? static_cast<float>(FMath::Clamp(Rs.video.blocking, 0.0, 1.0)) : 0.f;
		Gcs.bVideoFrozen = bDig && Rs.video.frozen;
		Gcs.bVideoLost = bDig && Rs.video.lost;
		// -MelProvaVideo=<0–1>: forza i blocchi; 2 = immagine ferma, 3 = nessuna immagine (prove dell'aspetto).
		static float Forced = -1.f;
		static const bool bForced = FParse::Value(FCommandLine::Get(), TEXT("MelProvaVideo="), Forced);
		if (bForced && bDig && ElapsedS > 8.0)
		{
			Gcs.VideoBlocking = FMath::Clamp(Forced, 0.f, 1.f);
			Gcs.bVideoFrozen = Forced >= 2.f;
			Gcs.bVideoLost = Forced >= 3.f;
		}
		// Registro dei passaggi di stato del video digitale, e -MelFotoVideo=<0–1|2|3>: immagine nel momento in cui il
		// volo arriva da solo a quel grado di blocchi (2 = immagine ferma, 3 = nessun segnale), poi uscita (prove).
		{
			const int32 State = Gcs.bVideoLost ? 3 : Gcs.bVideoFrozen ? 2 : Gcs.VideoBlocking > 0.05f ? 1 : 0;
			if (State != VideoStateLogged)
			{
				static const TCHAR* Names[] = {TEXT("pulito"), TEXT("BLOCCHI"), TEXT("IMMAGINE FERMA"), TEXT("NESSUN SEGNALE")};
				if (bDig) UE_LOG(LogTemp, Display, TEXT("Melchior: video digitale %s a %.0f m dalla stazione (SNR %.1f dB)"), Names[State], Rs.distanceM, Rs.video.snrDb);
				VideoStateLogged = State;
			}
			static float Shot = -1.f;
			static const bool bShot = FParse::Value(FCommandLine::Get(), TEXT("MelFotoVideo="), Shot);
			if (bShot && bDig && ScreenshotAfterS < 0 && (Shot >= 3.f ? Gcs.bVideoLost : Shot >= 2.f ? Gcs.bVideoFrozen : Gcs.VideoBlocking >= Shot && Shot > 0.f))
				ScreenshotAfterS = ElapsedS + 0.3;
		}
		Gcs.VideoMbps = 25.f - 22.f * Gcs.VideoBlocking;
		Gcs.VideoLatencyMs = static_cast<float>(Rs.video.latencyMs) + 60.f * Gcs.VideoBlocking;
		UpdateDigitalVideo(Gcs.VideoBlocking, Gcs.bVideoFrozen, Gcs.bVideoLost, Dt);
	}

	// Compiti: posizione sulla mappa (x est, y nord) e direzione della telecamera negli stessi assi.
	if (Mondo)
	{
		const FVector F = FpvCamera->GetForwardVector();
		const mfm::Vec3& V = St.velocity;
		Mondo->ReportDrone(St.position.x + 16002.0, St.position.y + 16002.0, Agl, FVector(F.X, -F.Y, F.Z), FMath::Sqrt(V.x * V.x + V.y * V.y), GroundHeightM, Dt);
	}

	// OSD: dati dal simulatore e dalla radio, impaginati sulla griglia di caratteri.
	mel::osd::FeedInputs Fi;
	Fi.throttle = Pilot.Throttle;
	if (bFiberLink) Fi.fiber = Avionics->Fiber.Get();
	else Fi.radio = &Rs;
	Fi.vtxPowerMw = Gcs.VtxPowerMw;
	Fi.payloadPresent = Drone->config().payloadMass > 0;
	Fi.fuseArmed = bAutoFuse || (Pad && Pad->command().fuseArmed);
	static const TCHAR* CameraModes[] = {TEXT("GIORNO"), TEXT("BASSA LUCE")};
	Fi.camera = TCHAR_TO_UTF8(CameraModes[CameraModeIndex]);
	Fi.channel = TCHAR_TO_UTF8(*FString::Printf(TEXT("R%d"), VtxChannelIndex + 1));
	if (OsdPresets.Num() == 0)
	{
		for (const auto& Pr : Avionics->Catalog.presets) OsdPresets.Add(UTF8_TO_TCHAR(Pr.first.c_str()));
		OsdPresetIndex = FMath::Max(OsdPresets.IndexOfByKey(FString(bFiberDrone ? TEXT("Completo fibra") : TEXT("Completo"))), 0);
	}
	if (OsdPresets.IsValidIndex(OsdPresetIndex)) Avionics->Renderer.settings().preset = TCHAR_TO_UTF8(*OsdPresets[OsdPresetIndex]);
	// Bassa luce: la telecamera alza il guadagno di un altro stop e mezzo e perde colore.
	if (CameraModeIndex == 1)
	{
		FpvCamera->PostProcessSettings.AutoExposureBias += 1.5f;
		FpvCamera->PostProcessSettings.ColorSaturation = FVector4(0.25f, 0.25f, 0.25f, 1.f);
	}
	Gcs.OsdPreset = OsdPresets.IsValidIndex(OsdPresetIndex) ? OsdPresets[OsdPresetIndex] : FString();
	Gcs.VtxChannel = FString::Printf(TEXT("R%d"), VtxChannelIndex + 1);
	Gcs.CameraMode = CameraModes[CameraModeIndex];
	static const int32 VtxPowers[] = {25, 200, 600};
	Gcs.VtxPowerMw = VtxPowers[VtxPowerIndex];
	Avionics->Radio.drone().vtxPowerDbm = mfm::mwToDbm(Gcs.VtxPowerMw);
	UpdateGcs(Dt);
	Avionics->Feed.sample(*Drone, Fi, Dt);
	const mel::osd::Grid& G = Avionics->Renderer.update(Avionics->Feed.data(), ElapsedS, !Rs.video.lost);
	// Indici dell'atlante: prima i 95 caratteri ASCII da 0x20, poi i glifi speciali nell'ordine di mel::osd::Glyph
	// (lo stesso di tools/hud/font.py).
	static_assert(static_cast<int>(mel::osd::Glyph::Last) - static_cast<int>(mel::osd::Glyph::First) == 74, "tools/hud/font.py va aggiornato con i glifi nuovi");
	OsdRowCount = G.rows;
	OsdCells.SetNumUninitialized(G.cols * G.rows);
	for (int i = 0; i < G.cols * G.rows; ++i)
	{
		const uint16_t C = G.cells[static_cast<size_t>(i)];
		const uint16_t First = static_cast<uint16_t>(mel::osd::Glyph::First);
		OsdCells[i] = static_cast<uint8>(C >= First ? FMath::Min(95 + (C - First), 168) : (C >= 0x20 && C <= 0x7E ? C - 0x20 : 0));
	}
	OsdCols = G.cols;
	OsdRows.SetNum(G.rows);
	for (int y = 0; y < G.rows; ++y)
	{
		FString& Row = OsdRows[y];
		Row.Reset(G.cols);
		for (int x = 0; x < G.cols; ++x) Row.AppendChar(OsdChar(G.at(x, y)));
	}
}

// Dati della stazione di terra: traccia, storia del collegamento, analizzatore di spettro, rischio di localizzazione.
void AMelDronePawn::SetBellyCam(bool bOn)
{
	Gcs.bBellyCam = bOn;
	// Ventrale: sotto la prua, davanti al carico e al livello della sua punta (il carico scende fino a 17 cm sotto il
	// telaio: più in alto riempiva mezza immagine), asse verso il basso; in alto nell'immagine c'è la prua del drone.
	const FVector Loc = bOn ? FVector(9.0, 0.0, -17.5) : FVector(11.6, 0.0, 3.9);
	const FRotator Rot = bOn ? FRotator(-90.0, 0.0, 0.0) : FlightCamRot;
	if (bCamHeld) { CamRelLoc = Loc; CamRelRot = Rot; }   // video digitale fermo: vale alla prossima immagine
	else FpvCamera->SetRelativeLocationAndRotation(Loc, Rot);
}

void AMelDronePawn::UpdateMissionFlight(double Dt)
{
	UMelWorldSubsystem* Mondo = GetWorld()->GetSubsystem<UMelWorldSubsystem>();
	const mel::world::Mission* M = Mondo ? Mondo->GetMission() : nullptr;
	if (!M || M->state != mel::world::MissionState::Accettata || !Drone) { MfMissionId = -1; return; }
	const mfm::DroneTelemetry& T = Drone->telemetry();
	const FVector Pos(T.position.x, T.position.y, T.position.z);
	if (M->id != MfMissionId)
	{
		// Nuova missione: si azzera il conto.
		MfMissionId = M->id;
		MfSorties = MfLost = MfDrops = MfHits = MfStrikes = 0;
		MfFlightS = MfDistM = MfMaxAgl = MfVideoS = MfJamS = MfMah = 0.0;
		MfMinLq = 100.0;
		MfMah0 = T.consumedMah;
		bMfArmed = false;
		bMfDestroyed = T.destroyed;
		MfPrev = Pos;
	}
	const bool bCarried = Avionics && Avionics->bCarried;
	const bool bFlying = T.armed && !bCarried && !T.onGround;
	if (T.armed && !bMfArmed && !bCarried) ++MfSorties;
	bMfArmed = T.armed;
	if (T.destroyed && !bMfDestroyed && !bExpended) ++MfLost;   // un drone impiegato in un attacco non è una perdita
	bMfDestroyed = T.destroyed;
	if (bFlying)
	{
		MfFlightS += Dt;
		const double Step = FVector::Dist(Pos, MfPrev);
		if (Step < 200.0) MfDistM += Step;   // un salto (riallestimento, rilascio) non è strada volata
		MfMaxAgl = FMath::Max(MfMaxAgl, static_cast<double>(GetAltitudeM()));
		MfMinLq = FMath::Min(MfMinLq, static_cast<double>(Gcs.Lq));
		if (Gcs.bVideoLost || Gcs.bVideoFrozen || Gcs.VideoBlocking > 0.3f) MfVideoS += Dt;
		if (bWasJammed) MfJamS += Dt;
	}
	MfPrev = Pos;
	if (T.consumedMah < MfMah0) MfMah0 = T.consumedMah;   // batteria cambiata
	MfMah = FMath::Max(MfMah, T.consumedMah - MfMah0);
	MfSendS += Dt;
	if (MfSendS >= 1.0)
	{
		MfSendS = 0.0;
		mel::world::MissionFlight F;
		F.flightMin = MfFlightS / 60.0;
		F.distanceKm = MfDistM / 1000.0;
		F.maxAglM = MfMaxAgl;
		F.minLinkQuality = MfSorties > 0 ? MfMinLq : 100.0;
		F.degradedVideoS = MfVideoS;
		F.jammedS = MfJamS;
		F.consumedMah = MfMah;
		F.sorties = MfSorties;
		F.dronesLost = MfLost;
		F.loadsDropped = MfDrops;
		F.dronesExpended = MfStrikes;
		F.targetsHit = MfHits;
		Mondo->SetMissionFlight(F);
		if (bLogFps) UE_LOG(LogTemp, Display, TEXT("Melchior: dati di volo della missione: %d sortite, %.1f min, %.2f km, quota massima %.0f m, collegamento minimo %.0f %%, %.0f mAh"), F.sorties, F.flightMin, F.distanceKm, F.maxAglM, F.minLinkQuality, F.consumedMah);
	}
}

void AMelDronePawn::EndPlay(const EEndPlayReason::Type Reason)
{
	// Senza questo, dopo un ricaricamento del livello la sortita vecchia resterebbe aperta e quella nuova non comincerebbe.
	if (UMelStatsSubsystem* St = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMelStatsSubsystem>() : nullptr)
		if (St->InSortie())
		{
			St->EndSortie(false);
			UE_LOG(LogTemp, Display, TEXT("Melchior: sortita chiusa all'uscita dal livello"));
		}
	Super::EndPlay(Reason);
}

void AMelDronePawn::UpdateCourse(double Dt)
{
	Gcs.bCourse = bCourse;
	if (!bCourse || !Drone) return;
	UMelWorldSubsystem* Mondo = GetWorld()->GetSubsystem<UMelWorldSubsystem>();
	const mfm::Vec3 P3 = Drone->body().state().position;
	const FVector Pos(P3.x, P3.y, P3.z);
	if (!bCourseBuilt)
	{
		if (!Mondo || (P3.x == 0.0 && P3.y == 0.0)) return;
		bCourseBuilt = true;
		// Otto porte su un anello di circa 350 m attorno alla partenza: avanti a est, giro a sinistra, ritorno.
		struct FDef { double Dx, Dy, Agl, YawDeg; };
		static const FDef Defs[] = {{30, 0, 3.0, 0}, {75, 14, 5.0, 28}, {104, 52, 6.5, 88}, {84, 94, 4.5, 158}, {40, 104, 3.0, 182}, {-2, 84, 5.5, 236}, {-22, 42, 4.0, 272}, {-4, 6, 3.0, 318}};
		for (const FDef& D : Defs)
		{
			double Gz = GroundHeightM;
			Mondo->CoarseGround(P3.x + D.Dx + 16002.0, P3.y + D.Dy + 16002.0, Gz);
			Gates.Add({FVector(P3.x + D.Dx, P3.y + D.Dy, Gz + D.Agl), FMath::DegreesToRadians(D.YawDeg)});
		}
		auto Make = [&](const TCHAR* Mat) {
			UInstancedStaticMeshComponent* C = NewObject<UInstancedStaticMeshComponent>(this);
			C->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
			if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, Mat)) C->SetMaterial(0, M);
			C->SetMobility(EComponentMobility::Movable);
			C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			C->ComponentTags.Add(TEXT("MelNonOstacolo"));
			C->SetUsingAbsoluteLocation(true);
			C->SetUsingAbsoluteRotation(true);
			C->SetUsingAbsoluteScale(true);
			C->SetupAttachment(GetRootComponent());
			C->RegisterComponent();
			return C;
		};
		GateMesh = Make(TEXT("/Game/Modelli/Materiali/M_Oro.M_Oro"));
		GateNextMesh = Make(TEXT("/Game/Modelli/Materiali/M_Fiamma.M_Fiamma"));
		CoursePrev = Pos;
		UE_LOG(LogTemp, Display, TEXT("Melchior: percorso a porte: %d porte attorno a (%.0f, %.0f) del simulatore"), Gates.Num(), P3.x, P3.y);
	}
	// Le porte: un telaio di 3,2 m di luce su due pali; quella da passare è accesa.
	if (GateShown != GateNext && GateMesh && GateNextMesh)
	{
		GateShown = GateNext;
		GateMesh->ClearInstances();
		GateNextMesh->ClearInstances();
		for (int32 i = 0; i < Gates.Num(); ++i)
		{
			UInstancedStaticMeshComponent* C = i == GateNext ? GateNextMesh.Get() : GateMesh.Get();
			const FTransform Xf(FRotator(0.0, -FMath::RadiansToDegrees(Gates[i].Yaw), 0.0), MelCoords::ToUnreal(mfm::Vec3{Gates[i].Pos.X, Gates[i].Pos.Y, Gates[i].Pos.Z}));
			const double Agl = FMath::Max(Gates[i].Pos.Z - GroundHeightM, 2.0);
			auto Bar = [&](const FVector& Off, const FVector& Scale) { C->AddInstance(FTransform(Xf.GetRotation(), Xf.TransformPosition(Off), Scale), true); };
			Bar(FVector(0, 0, 172), FVector(0.24, 3.68, 0.24));
			Bar(FVector(0, 0, -172), FVector(0.24, 3.68, 0.24));
			Bar(FVector(0, 172, 0), FVector(0.24, 0.24, 3.2));
			Bar(FVector(0, -172, 0), FVector(0.24, 0.24, 3.2));
			Bar(FVector(0, 172, -160 - Agl * 50.0), FVector(0.12, 0.12, Agl));   // pali fino a terra
			Bar(FVector(0, -172, -160 - Agl * 50.0), FVector(0.12, 0.12, Agl));
		}
	}
	// Prova automatica: il drone viene portato attraverso le porte, in ordine, a 14 m/s, per due giri.
	if (CourseTestAfterS >= 0 && ElapsedS >= CourseTestAfterS && CourseLaps < 2 && Gates.Num() > 0)
	{
		if (CourseTestGate == 0 && !bLapRunning && CourseLaps == 0 && Drone->telemetry().onGround) Drone->resetInFlight(mfm::Vec3{Pos.X, Pos.Y, Pos.Z + 3.0}, mfm::Vec3{}, 0.0);
		// Due punti per porta: otto metri prima, sull'asse (per arrivare dritti), e quattro metri oltre il telaio.
		const FMelGate& G = Gates[(CourseTestGate / 2) % Gates.Num()];
		const FVector Aim = G.Pos + FVector(FMath::Cos(G.Yaw), FMath::Sin(G.Yaw), 0.0) * (CourseTestGate % 2 == 0 ? -8.0 : 4.0);
		const FVector To = Aim - Pos;
		const FVector V = To.GetSafeNormal() * 14.0;
		Drone->body().state().velocity = mfm::Vec3{V.X, V.Y, V.Z};
		if (To.Size() < 1.5) ++CourseTestGate;
	}
	// Passaggio: il tratto percorso attraversa il piano della porta nel verso giusto, dentro la luce del telaio.
	if (Gates.IsValidIndex(GateNext) && !Drone->telemetry().onGround)
	{
		const FMelGate& G = Gates[GateNext];
		const FVector N(FMath::Cos(G.Yaw), FMath::Sin(G.Yaw), 0.0), Side(-FMath::Sin(G.Yaw), FMath::Cos(G.Yaw), 0.0);
		const double D0 = FVector::DotProduct(CoursePrev - G.Pos, N), D1 = FVector::DotProduct(Pos - G.Pos, N);
		if (D0 < 0.0 && D1 >= 0.0)
		{
			const FVector X = FMath::Lerp(CoursePrev, Pos, D0 / (D0 - D1)) - G.Pos;
			if (FMath::Abs(FVector::DotProduct(X, Side)) < 1.6 && FMath::Abs(X.Z) < 1.6)
			{
				UMelStatsSubsystem* St = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMelStatsSubsystem>() : nullptr;
				if (St) St->Event(TEXT("Training.Gate"));
				if (GateNext == 0)
				{
					// La prima porta è partenza e traguardo.
					if (bLapRunning)
					{
						++CourseLaps;
						CourseLastS = CourseLapS;
						CourseBestS = CourseBestS > 0.0 ? FMath::Min(CourseBestS, CourseLapS) : CourseLapS;
						TMap<FString, double> Num;
						Num.Add(TEXT("tempo"), CourseLapS);
						if (St) St->Event(TEXT("Training.Lap"), 1.0, TMap<FString, FString>(), Num);
						if (!bCourseDone && St)
						{
							bCourseDone = true;
							TMap<FString, FString> Txt;
							Txt.Add(TEXT("corso"), TEXT("anello_otto_porte"));
							St->Event(TEXT("Training.CourseCompleted"), 1.0, Txt);
						}
						Gcs.Notice = FString::Printf(TEXT("GIRO %d  ·  %d:%04.1f%s"), CourseLaps, static_cast<int32>(CourseLapS) / 60, FMath::Fmod(CourseLapS, 60.0), CourseLapS <= CourseBestS + 1e-6 && CourseLaps > 1 ? TEXT("  ·  MIGLIOR GIRO") : TEXT(""));
						Gcs.NoticeKind = 1;
						Gcs.NoticeS = 6.f;
						UE_LOG(LogTemp, Display, TEXT("Melchior: percorso: giro %d in %.1f s (migliore %.1f s)"), CourseLaps, CourseLapS, CourseBestS);
					}
					bLapRunning = true;
					CourseLapS = 0.0;
				}
				GateNext = (GateNext + 1) % Gates.Num();
			}
		}
	}
	if (bLapRunning) CourseLapS += Dt;
	CoursePrev = Pos;
	// Per lo schermo: porta, giro, tempi, e dove sta la prossima porta rispetto alla prua.
	Gcs.GateIndex = GateNext;
	Gcs.GateCount = Gates.Num();
	Gcs.Lap = CourseLaps + (bLapRunning ? 1 : 0);
	Gcs.LapS = static_cast<float>(CourseLapS);
	Gcs.BestLapS = static_cast<float>(CourseBestS);
	Gcs.LastLapS = static_cast<float>(CourseLastS);
	if (Gates.IsValidIndex(GateNext))
	{
		const FVector To = Gates[GateNext].Pos - Pos;
		Gcs.GateDistM = static_cast<float>(To.Size());
		Gcs.GateUpM = static_cast<float>(To.Z);
		Gcs.GateBearingDeg = static_cast<float>(FMath::FindDeltaAngleDegrees(FMath::RadiansToDegrees(FMath::Atan2(To.Y, To.X)), Drone->telemetry().yaw));   // > 0: a destra della prua
	}
}

void AMelDronePawn::ApplySettings()
{
	const UMelProfileSubsystem* Pr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMelProfileSubsystem>() : nullptr;
	if (!Pr || Pr->SettingsRevision == SettingsSeen) return;
	const bool bFirst = SettingsSeen < 0;
	SettingsSeen = Pr->SettingsRevision;
	const FMelSettings& S = Pr->Settings;
	const TCHAR* Cmd = FCommandLine::Get();
	// Le opzioni da riga di comando, quando ci sono, vincono sul profilo (prove).
	float Vol = 0.f;
	FString Listen;
	if (!(bFirst && FParse::Value(Cmd, TEXT("MelVolume="), Vol))) AudioVolume = S.Volume / 100.f;
	if (!(bFirst && FParse::Value(Cmd, TEXT("MelAudio="), Listen))) bAudioRealistic = S.bRealisticAudio;
	bShakeAllowed = S.bCameraShake;
	VolDrone = S.VolDrone / 100.f;
	VolAmbient = S.VolAmbient / 100.f;
	VolBlast = S.VolBlast / 100.f;
	VolCue = S.VolCue / 100.f;
	if (FpvCamera) FpvCamera->SetFieldOfView(static_cast<float>(S.Fov));
	// I comandi si rifanno con modo degli stick, zona morta ed expo nuovi; mai da armati.
	if (Pad && Drone && !Drone->telemetry().armed)
	{
		mel::input::Profile P = mel::input::defaultGamepadProfile();
		P.modeCycle = {mel::input::FlightModeSel::Position, mel::input::FlightModeSel::AltHold, mel::input::FlightModeSel::Angle, mel::input::FlightModeSel::Acro};
		P.mode = static_cast<mel::input::StickMode>(FMath::Clamp(S.StickMode, 1, 4));
		P.deadzone = S.Deadzone / 100.0;
		P.expo = S.Expo / 100.0;
		// Ratei del controllore dalla regolazione del pad: quelli da volo acrobatico del drone di base (670°/s, imbardata
		// 500°/s, 200°/s già vicino al centro) sono troppo bruschi per la corsa corta delle levette di un gamepad.
		// I piloti automatici delle prove (comandi dalla riga di comando) tengono i ratei del drone di base.
		if (!bManualInput)
		{
			mfm::FcConfig& Fc = Drone->fc().config();
			Fc.rates.type = mfm::RatesType::Actual;
			const double Ce = S.CenterPct / 100.0, Re = S.RateExpo / 100.0;
			Fc.rates.roll = Fc.rates.pitch = {1.0, 0.0, Re, S.RollPitchMax * Ce, static_cast<double>(S.RollPitchMax)};
			Fc.rates.yaw = {1.0, 0.0, Re, S.YawMax * Ce, static_cast<double>(S.YawMax)};
			Fc.angleLimitDeg = S.AngleLimit;
			Fc.position.maxSpeed = S.PosSpeed;
			Fc.position.maxTiltDeg = FMath::Min(S.AngleLimit, 35);
			Fc.throttleExpo = S.ThrottleExpo / 100.0;
			StickSmoothS = S.Smoothing / 1000.0;
			static const TCHAR* const PresetName[] = {TEXT("dolce"), TEXT("normale"), TEXT("sportivo"), TEXT("personale")};
			UE_LOG(LogTemp, Display, TEXT("Melchior: regolazione del pad «%s»: imbardata %.0f°/s a un quarto di levetta, %.0f a metà, %d a fondo corsa; rollio e beccheggio fino a %d°/s; inclinazione massima %d°; smorzamento %d ms"),
				   PresetName[FMath::Clamp(S.PadPreset, 0, 3)], mfm::applyRates(Fc.rates.type, Fc.rates.yaw, Pad ? 0.25 * (1.0 - P.expo) + P.expo * 0.015625 : 0.25),
				   mfm::applyRates(Fc.rates.type, Fc.rates.yaw, 0.5 * (1.0 - P.expo) + P.expo * 0.125), S.YawMax, S.RollPitchMax, S.AngleLimit, S.Smoothing);
		}
		delete Pad;
		Pad = new mel::input::Controller(P);
	}
	else if (Pad) SettingsSeen = -2;   // armati: si riprova quando il drone è disarmato
	UE_LOG(LogTemp, Display, TEXT("Melchior: impostazioni applicate: volume %d %%, ascolto %s, modo %d, zona morta %d %%, expo %d %%, campo visivo %d°, scossa %s"), S.Volume,
		   S.bRealisticAudio ? TEXT("realistico") : TEXT("a bordo"), S.StickMode, S.Deadzone, S.Expo, S.Fov, S.bCameraShake ? TEXT("sì") : TEXT("no"));
}

void AMelDronePawn::UpdateStats(double Dt)
{
	UMelStatsSubsystem* St = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMelStatsSubsystem>() : nullptr;
	if (!St || !Drone) return;
	const mfm::DroneTelemetry& T = Drone->telemetry();
	const bool bCarried = Avionics && Avionics->bCarried;
	const FVector Pos(T.position.x, T.position.y, T.position.z);
	const FString DroneName = bFiberDrone ? TEXT("Vespra-F") : TEXT("Vespra-7");
	// Sortita: dall'armamento (o dal rilascio dal drone madre) al disarmo o alla perdita.
	const bool bArmedNow = T.armed && !bCarried && !T.destroyed;
	// Per l'HUD: il drone non vola più, e perché (da lì si chiede un drone nuovo).
	Gcs.GoneKind = bExpended ? 2 : T.destroyed ? 1 : (bStFiberLost && !St->InSortie()) ? 3 : 0;
	// Regolazione «danni del drone: no» della campagna: il drone torna intero a ogni fotogramma. È un aiuto: la
	// sortita va nell'archivio assistito e non sblocca achievements (design/02).
	const UMelProfileSubsystem* Camp = GetGameInstance()->GetSubsystem<UMelProfileSubsystem>();
	const bool bNoDamage = Camp && !Camp->IsTrial() && !Camp->DroneDamageOn();
	if (bNoDamage && !bExpended && Drone->damage().severityScore() > 0.0) Drone->repair();
	if (bArmedNow && !bStArmed)
	{
		TMap<FString, FString> Ctx;
		Ctx.Add(TEXT("drone"), DroneName);
		Ctx.Add(TEXT("mappa"), TEXT("Zarevlia"));
		Ctx.Add(TEXT("comando"), bManualInput || !Pad ? TEXT("automatico") : TEXT("pad"));
		Ctx.Add(TEXT("collegamento"), bFiberDrone ? TEXT("fibra") : TEXT("radio"));
		if (bNoDamage) Ctx.Add(TEXT("assistito"), TEXT("sì"));
		Ctx.Add(TEXT("modalita_gioco"), bCourse ? TEXT("poligono") : Camp && Camp->SessionMode == 1 ? TEXT("volo_libero") : TEXT("campagna"));
		Ctx.Add(TEXT("carico"), Drone->config().payloadMass <= 0 ? TEXT("nessuno") : bStrike ? TEXT("carica_urto") : TEXT("sgancio"));
		St->BeginSortie(Ctx);
		St->Event(TEXT("Flight.Armed"));
		bStAir = false;
		StHome = StPrev = Pos;
		bStFiberLost = false;
		StTickS = StTickDist = StMaxSpeed = StRollDeg = StPitchDeg = StMaxCurrent = 0.0;
		StMah = T.consumedMah;
		StFiberM = bFiberDrone && Avionics && Avionics->Fiber ? Avionics->Fiber->status().paidOutM : 0.0;
		StChannel = VtxChannelIndex;
	}
	// Dopo la perdita per fibra rotta il drone può restare armato e rimbalzare o strisciare: non sono decolli né atterraggi.
	if (bArmedNow && !(bStFiberLost && !St->InSortie()))
	{
		if (!T.onGround && !bStAir)
		{
			bStAir = true;
			TMap<FString, double> Num;
			Num.Add(TEXT("peso_decollo"), Drone->totalMass() * 1000.0);   // grammi, come nel catalogo
			Num.Add(TEXT("temperatura_aria"), T.batteryTempC);   // il drone è alla temperatura dell'aria quando parte
			TMap<FString, FString> Txt;
			Txt.Add(TEXT("mappa"), TEXT("Zarevlia"));
			Txt.Add(TEXT("drone"), DroneName);
			St->Event(TEXT("Flight.Takeoff"), 1.0, Txt, Num);
		}
		if (!T.onGround)
		{
			const double Speed = T.velocity.norm();
			StTickS += Dt;
			StTickDist += FVector::Dist(Pos, StPrev);
			StMaxSpeed = FMath::Max(StMaxSpeed, Speed);
			StMaxCurrent = FMath::Max(StMaxCurrent, T.batteryCurrent);
			// Capriole: un giro intero attorno all'asse di rollio o di beccheggio. Il conto riparte quando il drone torna livellato e fermo sugli assi.
			StRollDeg += T.gyroDps.x * Dt;
			StPitchDeg += T.gyroDps.y * Dt;
			if (FMath::RadiansToDegrees(T.tilt) < 12.0 && FMath::Abs(T.gyroDps.x) < 40.0 && FMath::Abs(T.gyroDps.y) < 40.0 && FMath::Abs(StRollDeg) < 300.0 && FMath::Abs(StPitchDeg) < 300.0) StRollDeg = StPitchDeg = 0.0;
			if (FMath::Abs(StRollDeg) >= 360.0 || FMath::Abs(StPitchDeg) >= 360.0)
			{
				TMap<FString, FString> Tf;
				Tf.Add(TEXT("asse"), FMath::Abs(StRollDeg) >= 360.0 ? TEXT("rollio") : TEXT("beccheggio"));
				St->Event(TEXT("Flight.Flip"), 1.0, Tf);
				StRollDeg = StPitchDeg = 0.0;
			}
			// Eliche che toccano qualcosa, cambio di canale video.
			bool bProp = false;
			for (bool b : T.propStriking) bProp = bProp || b;
			if (bProp && !bStProp) St->Event(TEXT("Loss.PropStrike"));
			bStProp = bProp;
			if (VtxChannelIndex != StChannel) { St->Event(TEXT("Link.ChannelHop")); StChannel = VtxChannelIndex; }
			if (StTickS >= 0.5)
			{
				TMap<FString, double> Num;
				Num.Add(TEXT("distanza"), StTickDist);
				Num.Add(TEXT("velocita"), StMaxSpeed * 3.6);
				Num.Add(TEXT("quota"), Pos.Z - StHome.Z);
				Num.Add(TEXT("distanza_pilota"), FVector::Dist(Pos, StHome));   // dal punto di decollo: il pilota è lì vicino
				TMap<FString, FString> Txt;
				Txt.Add(TEXT("radente"), GetAltitudeM() < 5.f && Speed > 10.0 ? TEXT("sì") : TEXT("no"));
				// Condizioni del volo: modalità, luce, meteo, energia, collegamento.
				const UMelWorldSubsystem* Mw = GetWorld()->GetSubsystem<UMelWorldSubsystem>();
				Txt.Add(TEXT("stazionario"), Speed < 1.0 && GetAltitudeM() > 1.f ? TEXT("sì") : TEXT("no"));
				Txt.Add(TEXT("modalita"), T.activeMode == mfm::FlightMode::Acro ? TEXT("ACRO") : T.activeMode == mfm::FlightMode::Angle ? TEXT("ANGOLO") : TEXT("QUOTA"));
				if (Mw)
				{
					Txt.Add(TEXT("luce"), Mw->IsNight() ? TEXT("notte") : TEXT("giorno"));
					Txt.Add(TEXT("meteo"), Mw->GetVisibilityM() < 2000.0 ? TEXT("nebbia") : TEXT("sereno"));
					Num.Add(TEXT("temperatura_aria"), Mw->GetAirTempC());
				}
				Num.Add(TEXT("vento"), T.wind.norm());
				const double Mah = FMath::Max(0.0, T.consumedMah - StMah);
				Num.Add(TEXT("mah"), Mah);
				Num.Add(TEXT("wh"), Mah * T.batteryVoltage / 1000.0);
				Num.Add(TEXT("corrente"), StMaxCurrent);
				Num.Add(TEXT("tensione_cella"), T.batteryVoltage / 6.0);
				StMah = T.consumedMah;
				Txt.Add(TEXT("sotto_disturbo"), bWasJammed ? TEXT("sì") : TEXT("no"));
				Txt.Add(TEXT("video_degradato"), Gcs.bVideoLost || Gcs.bVideoFrozen || Gcs.VideoBlocking > 0.3f ? TEXT("sì") : TEXT("no"));
				Txt.Add(TEXT("ripetitore"), RelayIndex != 0 ? TEXT("sì") : TEXT("no"));
				if (!(bManualInput || !Pad)) Txt.Add(TEXT("comando"), TEXT("gamepad"));
				if (bFiberDrone && Avionics && Avionics->Fiber)
				{
					const double Out = Avionics->Fiber->status().paidOutM;
					Num.Add(TEXT("fibra"), FMath::Max(0.0, Out - StFiberM));
					StFiberM = Out;
				}
				St->Event(TEXT("Flight.Tick"), StTickS, Txt, Num);
				StTickS = StTickDist = StMaxSpeed = StMaxCurrent = 0.0;
			}
		}
		else if (bStAir && T.velocity.norm() < 0.5 && bStFiberLost)
		{
			// A terra dopo la rottura della fibra: nessuno lo comanda più né lo ritrova, è perso (vedi sotto).
		}
		else if (bStAir && T.velocity.norm() < 0.5)
		{
			// Di nuovo a terra, fermo e intero: un atterraggio.
			bStAir = false;
			TMap<FString, double> Num;
			Num.Add(TEXT("carica"), T.soc * 100.0);
			// Atterraggio di precisione: entro tre metri dal punto di decollo.
			TMap<FString, FString> Tl;
			Tl.Add(TEXT("precisione"), FVector::Dist2D(Pos, StHome) <= 3.0 ? TEXT("sì") : TEXT("no"));
			St->Event(TEXT("Flight.Landed"), 1.0, Tl, Num);
		}
		// La fibra si è rotta in volo.
		const bool bCut = bFiberDrone && Avionics && Avionics->Fiber && !Avionics->Fiber->status().intact;
		if (bCut && !bStFiberCut) St->Event(TEXT("Link.FiberBreak"));
		if (bCut && !bStFiberCut && bStAir) bStFiberLost = true;
		bStFiberCut = bCut;
		const bool bFs = T.failsafe != mfm::FailsafeStage::None;
		if (bFs != bStFailsafe) St->Event(bFs ? TEXT("Link.Lost") : TEXT("Link.Recovered"));
		bStFailsafe = bFs;
	}
	StPrev = Pos;
	if (T.destroyed && !bStDestroyed && St->InSortie())
	{
		TMap<FString, FString> Txt;
		Txt.Add(TEXT("causa"), bExpended ? TEXT("impatto_bersaglio") : T.soc < 0.03 ? TEXT("batteria_scarica") : TEXT("schianto"));
		if (!bExpended) St->Event(TEXT("Loss.Crash"), 1.0, Txt);
		St->Event(TEXT("Loss.Drone"), 1.0, Txt);
		St->EndSortie(!bExpended);
	}
	else if (bStFiberLost && St->InSortie() && (!bArmedNow || (T.onGround && T.velocity.norm() < 0.5)))
	{
		// Un drone a fibra con la fibra rotta in volo non ha altro collegamento: dove scende resta. Non è un atterraggio
		// e non è un rientro: la sortita si chiude con il drone perso, anche se a terra è arrivato intero.
		TMap<FString, FString> Txt;
		Txt.Add(TEXT("causa"), TEXT("fibra_rotta"));
		St->Event(TEXT("Loss.Drone"), 1.0, Txt);
		St->EndSortie(true);
		++MfLost;
		bStAir = false;   // bStFiberLost resta vero fino al prossimo armamento
		UE_LOG(LogTemp, Display, TEXT("Melchior: drone a fibra a terra dopo la rottura della fibra, a %.0f m dal decollo: perso"), FVector::Dist2D(Pos, StHome));
	}
	else if (!bArmedNow && bStArmed && St->InSortie())
	{
		// Disarmo a terra dopo un volo, con il drone intero: è un atterraggio anche se il pilota disarma appena tocca
		// (prima si contava solo se restava armato e fermo, e chi disarmava subito non lo vedeva mai contato).
		UE_LOG(LogTemp, Display, TEXT("Melchior: disarmo: in volo prima %s, a terra %s, distrutto %s, %.1f m dal decollo"), bStAir ? TEXT("sì") : TEXT("no"), T.onGround ? TEXT("sì") : TEXT("no"), T.destroyed ? TEXT("sì") : TEXT("no"), FVector::Dist2D(Pos, StHome));
		if (bStAir && T.onGround && !T.destroyed)
		{
			bStAir = false;
			TMap<FString, double> Num;
			Num.Add(TEXT("carica"), T.soc * 100.0);
			TMap<FString, FString> Tl;
			Tl.Add(TEXT("precisione"), FVector::Dist2D(Pos, StHome) <= 3.0 ? TEXT("sì") : TEXT("no"));
			St->Event(TEXT("Flight.Landed"), 1.0, Tl, Num);
		}
		St->EndSortie(false);
	}
	bStArmed = bArmedNow;
	bStDestroyed = T.destroyed;
}

void AMelDronePawn::StatsCombat(bool bHit, const FMelHitView& View, int32 Esito)
{
	UMelStatsSubsystem* St = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMelStatsSubsystem>() : nullptr;
	if (!St) return;
	// Esito delle regole d'ingaggio: > 0 a segno, 0 fuori zona, −1 senza autorizzazione, −2 colpito chi non è un
	// bersaglio. Tutto ciò che non è a segno è una violazione: non conta fra i colpi e non sblocca nulla.
	TMap<FString, FString> Txt;
	Txt.Add(TEXT("violazione"), Esito <= 0 ? TEXT("sì") : TEXT("no"));
	Txt.Add(TEXT("arma"), bStrike ? TEXT("carica_urto") : TEXT("sgancio"));
	if (Esito <= 0) St->Event(TEXT("ROE.Violation"), 1.0, Txt);
	if (Esito == -2 && bHit && View.Side == 'U') St->Event(TEXT("ROE.FriendlyFire"), 1.0, Txt);
	if (!bHit || View.Steps <= 0) return;
	// Conseguenze del colpo (statistiche del 2026-12-04): campate, crolli, incendi, convogli.
	for (int32 i = 0; i < View.PartsDown; ++i) St->Event(TEXT("Structure.PartDown"), 1.0, Txt);
	if (View.bCollapsedNow) St->Event(TEXT("Structure.Collapsed"), 1.0, Txt);
	if (View.bFireNow) St->Event(TEXT("Combat.Fire"), 1.0, Txt);
	if (View.bConvoyStruck) St->Event(TEXT("Convoy.Struck"), 1.0, Txt);
	if (View.bConvoyLost) St->Event(TEXT("Convoy.Destroyed"), 1.0, Txt);
	if (View.bEwOut && Esito > 0) St->Event(TEXT("EW.Neutralized"), 1.0, Txt);
	Txt.Add(TEXT("bersaglio"), View.Title);
	Txt.Add(TEXT("critico"), View.OutcomeLevel >= 2 ? TEXT("sì") : TEXT("no"));
	St->Event(TEXT("Combat.Hit"), 1.0, Txt);
	TMap<FString, double> Num;
	Num.Add(TEXT("valore_bersaglio"), 1.0);
	if (View.OutcomeLevel >= 3) St->Event(TEXT("Combat.Destroyed"), 1.0, Txt, Num);
	else if (View.OutcomeLevel == 2) St->Event(TEXT("Combat.Disabled"), 1.0, Txt);
}

void AMelDronePawn::Detonate(const FVector& P0, const FVector& P1, double SpeedMs, bool bAtGround)
{
	// La carica d'urto agisce: il colpo parte dal punto e dalla direzione d'arrivo del drone, che finisce qui.
	UMelWorldSubsystem* Mondo = GetWorld()->GetSubsystem<UMelWorldSubsystem>();
	const mfm::Vec3 A{P0.X, P0.Y, P0.Z}, B{P1.X, P1.Y, P1.Z};
	Drone->releasePayload();
	FMelHitView View;
	const bool bHit = Mondo && Mondo->ResolveHit(MelCoords::ToUnreal(A), MelCoords::ToUnreal(B), SpeedMs, bAtGround, View, 1);
	if (!bHit && Mondo) Mondo->SpawnImpact(MelCoords::ToUnreal(B), 1.f);
	FString Text = TEXT("carica d'urto a segno");
	const int32 Esito = Mondo ? Mondo->ReportDrop(P1.X + 16002.0, P1.Y + 16002.0, bHit ? &View : nullptr, Text) : -1;
	if (bHit) { Gcs.Hit = View; ++MfHits; }
	if (UMelStatsSubsystem* StR = GetGameInstance()->GetSubsystem<UMelStatsSubsystem>()) StR->Event(TEXT("Combat.Release"));
	StatsCombat(bHit, View, Esito);
	if (UMelStatsSubsystem* StS = GetGameInstance()->GetSubsystem<UMelStatsSubsystem>())
	{
		TMap<FString, FString> Tx;
		Tx.Add(TEXT("a_segno"), bHit && View.Steps > 0 ? TEXT("sì") : TEXT("no"));
		Tx.Add(TEXT("violazione"), Esito <= 0 ? TEXT("sì") : TEXT("no"));
		TMap<FString, double> Nm;
		Nm.Add(TEXT("velocita"), SpeedMs * 3.6);
		StS->Event(TEXT("Strike.Detonated"), 1.0, Tx, Nm);
	}
	++MfDrops;
	++MfStrikes;
	bExpended = true;
	bStrikeTestRun = false;
	mfm::DamageState Dm = Drone->damage();
	Dm.destroyed = true;
	Drone->setDamage(Dm);
	Gcs.Notice = FString::Printf(TEXT("DRONE IMPIEGATO  ·  %s"), *Text);
	Gcs.NoticeKind = Esito > 0 ? 1 : 2;
	Gcs.NoticeS = 14.f;
	UE_LOG(LogTemp, Display, TEXT("Melchior: carica d'urto innescata a %.1f m/s in (%.0f, %.0f) m di mappa, %s: %s"), SpeedMs, P1.X + 16002.0, P1.Y + 16002.0, bHit ? *View.Title : TEXT("nessun bersaglio"), *Text);
}

void AMelDronePawn::DropPayload()
{
	if (bStrike && Drone && Drone->config().payloadMass > 0)
	{
		Gcs.Notice = TEXT("CARICA D'URTO: FISSA, NON SI SGANCIA");
		Gcs.NoticeKind = 0;
		Gcs.NoticeS = 4.f;
		return;
	}
	if (!Drone || bLoadFalling || Drone->config().payloadMass <= 0 || !Drone->telemetry().armed || (Avionics && Avionics->bCarried)) return;
	const auto& St = Drone->body().state();
	const double Kg = Drone->releasePayload();
	LoadPos = FVector(St.position.x, St.position.y, St.position.z - 0.15);
	LoadVel = FVector(St.velocity.x, St.velocity.y, St.velocity.z);
	LoadFallS = 0.0;
	bLoadFalling = true;
	++MfDrops;
	if (UMelStatsSubsystem* StR = GetGameInstance()->GetSubsystem<UMelStatsSubsystem>()) StR->Event(TEXT("Combat.Release"));
	Gcs.Notice = TEXT("CARICO SGANCIATO");
	Gcs.NoticeKind = 0;
	Gcs.NoticeS = 4.f;
	if (Audio) Audio->Trigger(mel::audio::Cue::Release, 0.7f);
	UE_LOG(LogTemp, Display, TEXT("Melchior: carico di %.2f kg sganciato a %.0f m dal suolo, velocità %.1f m/s; massa del drone %.2f kg"), Kg, GetAltitudeM(), St.velocity.norm(), Drone->totalMass());
}

void AMelDronePawn::UpdateLoad(double Dt)
{
	if (!Drone) return;
	const bool bOnDrone = Drone->config().payloadMass > 0;
	Gcs.bPayload = bOnDrone;
	Gcs.PayloadKg = static_cast<float>(Drone->config().payloadMass);
	Gcs.bFuse = bAutoFuse || (Pad && Pad->command().fuseArmed);
	Gcs.bLoadFalling = bLoadFalling;
	Gcs.NoticeS = FMath::Max(0.f, Gcs.NoticeS - static_cast<float>(Dt));
	UMelWorldSubsystem* Mondo = GetWorld()->GetSubsystem<UMelWorldSubsystem>();
	if (DropAfterS >= 0 && ElapsedS >= DropAfterS && bOnDrone) DropPayload();
	// Il drone stesso contro un bersaglio o contro il suolo con il carico a bordo e la spoletta armata: il colpo parte
	// dal punto e dalla direzione dell'urto.
	{
		const mfm::DroneTelemetry& T = Drone->telemetry();
		const FVector Vel(T.velocity.x, T.velocity.y, T.velocity.z);
		const bool bContact = T.destroyed || T.obstacleContacts > 0 || T.onGround;
		const bool bCarriedNow = Avionics && Avionics->bCarried;
		const mfm::Vec3 Now3 = Drone->body().state().position;
		const FVector NowPos(Now3.x, Now3.y, Now3.z);
		// Punto di decollo o di rilascio: da lì si misura la sicura di distanza.
		if (bCarriedNow || (!T.armed && T.onGround)) { bStrikeHomeSet = false; }
		else if (!bStrikeHomeSet) { bStrikeHomeSet = true; StrikeHome = NowPos; }
		Gcs.bStrike = bStrike && bOnDrone;
		Gcs.bExpended = bExpended;
		Gcs.bStrikeReady = false;
		Gcs.StrikeDistM = Gcs.StrikeTimeS = -1.f;
		if (bStrike && bOnDrone && !bExpended && !bCarriedNow && !bStrikeInert)
		{
			// -MelAttaccoDiProva: il drone viene messo a una settantina di metri dal bersaglio di prova, in picchiata verso di lui.
			if (StrikeStart.IsZero()) StrikeStart = NowPos;
			if (StrikeTestAfterS >= 0 && ElapsedS >= StrikeTestAfterS && Mondo)
			{
				StrikeTestAfterS = -1.0;
				double Ahead = 0.0;
				FParse::Value(FCommandLine::Get(), TEXT("MelBersaglioAvanti="), Ahead);
				double Gz0 = GroundHeightM;
				Mondo->CoarseGround(StrikeStart.X + Ahead + 16002.0, StrikeStart.Y + 16002.0, Gz0);
				const mfm::Vec3 Tgt{StrikeStart.X + Ahead, StrikeStart.Y, Gz0 + 1.4};
				const mfm::Vec3 From{Tgt.x - 62.0, Tgt.y + 9.0, Tgt.z + 24.0};
				mfm::Vec3 Dir{Tgt.x - From.x, Tgt.y - From.y, Tgt.z - From.z};
				const double Ln = Dir.norm();
				Dir = Dir * (1.0 / Ln);
				StrikeHome = FVector(From.x - 300.0, From.y, From.z);   // come se fosse partito da 300 m più in là
				bStrikeHomeSet = true;
				Drone->resetInFlight(From, Dir * 26.0, FMath::Atan2(Dir.y, Dir.x));
				StrikePrevPos = FVector(From.x, From.y, From.z);
				PrevVel = FVector(Dir.x, Dir.y, Dir.z) * 26.0;
				StrikeTestVel = PrevVel;
				bStrikeTestRun = true;
				bPrevContact = false;
				UE_LOG(LogTemp, Display, TEXT("Melchior: attacco di prova: drone a %.0f m dal bersaglio, in picchiata a 26 m/s"), Ln);
				return;
			}
			// Durante la prova la traiettoria è imposta (il pilota automatico rimetterebbe il drone in volo livellato).
			if (bStrikeTestRun && !bContact) Drone->body().state().velocity = mfm::Vec3{StrikeTestVel.X, StrikeTestVel.Y, StrikeTestVel.Z};
			// «Di muso» vuol dire lungo l'asse della telecamera di volo, cioè dove guarda il pilota: in volo veloce il telaio è
			// inclinato in avanti di decine di gradi e la telecamera, alzata di altrettanto, guarda lungo la traiettoria.
			const double CamUp = FMath::DegreesToRadians(FlightCamRot.Pitch);
			const mfm::Vec3 Nose3 = Drone->body().state().orientation.rotate(mfm::Vec3{FMath::Cos(CamUp), 0, FMath::Sin(CamUp)});
			mel::hit::FuzeState Fs;
			Fs.armed = Gcs.bFuse;
			Fs.fromLaunch = bStrikeHomeSet ? FVector::Dist(NowPos, StrikeHome) : 0.0;
			const UMelProfileSubsystem* Camp = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMelProfileSubsystem>() : nullptr;
			if (Camp && !Camp->Campaign.bSafeDistance && !Camp->IsTrial()) Fs.safeDistance = 0.0;
			// Si giudica con la velocità d'arrivo: al contatto quella attuale è già quella del rimbalzo.
			const FVector Vin = bContact ? PrevVel : Vel;
			Fs.velocity = {Vin.X, Vin.Y, Vin.Z};
			Fs.nose = {Nose3.x, Nose3.y, Nose3.z};
			const mel::hit::Fuze Fz = mel::hit::frontFuze(Fs);
			Gcs.StrikeSafeM = static_cast<float>(FMath::Max(0.0, Fs.safeDistance - Fs.fromLaunch));
			Gcs.StrikeSpeed = static_cast<float>(Vin.Size());
			Gcs.bStrikeReady = Fz == mel::hit::Fuze::Innescata;
			Gcs.StrikeState = FString(UTF8_TO_TCHAR(mel::hit::fuzeName(Fz))).ToUpper();
			// Che cosa c'è sulla traiettoria, e fra quanto.
			if (Vel.Size() > 3.0)
			{
				FHitResult Ahead;
				FCollisionQueryParams Qp(FName(TEXT("MelAttacco")), false, this);
				const FVector U0 = MelCoords::ToUnreal(Now3), Ud = (MelCoords::ToUnreal(mfm::Vec3{Now3.x + Vel.X, Now3.y + Vel.Y, Now3.z + Vel.Z}) - U0).GetSafeNormal();
				if (GetWorld()->LineTraceSingleByChannel(Ahead, U0 + Ud * 60.0, U0 + Ud * 60000.0, ECC_Visibility, Qp))
				{
					Gcs.StrikeDistM = static_cast<float>(Ahead.Distance / 100.0 + 0.6);
					Gcs.StrikeTimeS = Gcs.StrikeDistM / static_cast<float>(Vel.Size());
				}
			}
			if (Fz == mel::hit::Fuze::Innescata)
			{
				// Il tratto percorso in questo fotogramma attraversa un mezzo, un apparato o un edificio: la carica agisce lì.
				// Altrimenti agisce al primo contatto, con il suolo o con un ostacolo.
				FMelHitView Probe;
				const FVector Lead = NowPos + Vin.GetSafeNormal() * 0.6;
				if (!StrikePrevPos.IsZero() && FVector::Dist(StrikePrevPos, Lead) < 12.0 && Mondo && !bContact)
				{
					if (Mondo->SegmentHitsTarget(MelCoords::ToUnreal(mfm::Vec3{StrikePrevPos.X, StrikePrevPos.Y, StrikePrevPos.Z}), MelCoords::ToUnreal(mfm::Vec3{Lead.X, Lead.Y, Lead.Z})))
						Detonate(StrikePrevPos, Lead, Vin.Size(), false);
				}
				if (!bExpended && bContact && !bPrevContact) Detonate(NowPos - Vin.GetSafeNormal() * 1.5, NowPos, Vin.Size(), true);
			}
			else if (bContact && !bPrevContact && PrevVel.Size() > 4.0)
			{
				if (UMelStatsSubsystem* StD = GetGameInstance()->GetSubsystem<UMelStatsSubsystem>())
				{
					TMap<FString, FString> Tx;
					Tx.Add(TEXT("causa"), Gcs.StrikeState.ToLower());
					StD->Event(TEXT("Strike.Dud"), 1.0, Tx);
				}
				Gcs.Notice = FString::Printf(TEXT("CARICA NON INNESCATA: %s"), *Gcs.StrikeState);
				Gcs.NoticeKind = 2;
				Gcs.NoticeS = 10.f;
				UE_LOG(LogTemp, Display, TEXT("Melchior: urto a %.1f m/s con la carica d'urto a bordo, non innescata: %s%s"), PrevVel.Size(), *Gcs.StrikeState, T.destroyed ? TEXT("; drone distrutto, carica inerte") : TEXT(""));
				// Uno schianto che distrugge il drone senza innesco chiude la partita: i rimbalzi successivi non contano.
				if (T.destroyed) bStrikeInert = true;
			}
			StrikePrevPos = NowPos;
		}
		if (bOnDrone && !bStrike && Gcs.bFuse && bContact && !bPrevContact && PrevVel.Size() > 8.0 && !(Avionics && Avionics->bCarried))
		{
			const mfm::Vec3 Pp = Drone->body().state().position;
			const FVector P1(Pp.x, Pp.y, Pp.z), P0 = P1 - PrevVel.GetSafeNormal() * 1.5;
			Drone->releasePayload();
			FMelHitView View;
			const bool bHit = Mondo && Mondo->ResolveHit(MelCoords::ToUnreal(mfm::Vec3{P0.X, P0.Y, P0.Z}), MelCoords::ToUnreal(Pp), PrevVel.Size(), true, View);
			FString Text = TEXT("urto con il carico a bordo");
			const int32 Esito = Mondo ? Mondo->ReportDrop(Pp.x + 16002.0, Pp.y + 16002.0, bHit ? &View : nullptr, Text) : -1;
			if (bHit) Gcs.Hit = View;
			if (UMelStatsSubsystem* StR = GetGameInstance()->GetSubsystem<UMelStatsSubsystem>()) StR->Event(TEXT("Combat.Release"));
			StatsCombat(bHit, View, Esito);
			Gcs.Notice = Text;
			Gcs.NoticeKind = Esito > 0 ? 1 : 2;
			Gcs.NoticeS = 10.f;
			UE_LOG(LogTemp, Display, TEXT("Melchior: urto del drone a %.1f m/s con il carico a bordo e la spoletta armata: %s"), PrevVel.Size(), *Text);
		}
		bPrevContact = bContact;
		PrevVel = Vel;
	}
	if (bLoadFalling)
	{
		// Caduta libera: il carico tiene la velocità che aveva il drone. All'arrivo a terra il mondo dà l'esito.
		const FVector Prev = LoadPos;
		LoadVel.Z -= 9.81 * Dt;
		LoadPos += LoadVel * Dt;
		LoadFallS += Dt;
		double Gz = GroundHeightM;
		if (Mondo) Mondo->CoarseGround(LoadPos.X + 16002.0, LoadPos.Y + 16002.0, Gz);
		// Lungo la caduta il tratto percorso in questo fotogramma può attraversare un mezzo o un apparato: in quel caso
		// il colpo è calcolato sulle sue parti; a terra vale anche l'effetto d'area sul bersaglio più vicino.
		const bool bGround = LoadPos.Z <= Gz || LoadFallS > 60.0;
		const FVector U0 = MelCoords::ToUnreal(mfm::Vec3{Prev.X, Prev.Y, Prev.Z}), U1 = MelCoords::ToUnreal(mfm::Vec3{LoadPos.X, LoadPos.Y, FMath::Max(LoadPos.Z, Gz)});
		FMelHitView View;
		const bool bHit = Mondo && Mondo->ResolveHit(U0, U1, LoadVel.Size(), bGround, View);
		if (bHit || bGround)
		{
			bLoadFalling = false;
			FString Text = TEXT("carico a terra");
			const int32 Esito = Mondo ? Mondo->ReportDrop(LoadPos.X + 16002.0, LoadPos.Y + 16002.0, bHit ? &View : nullptr, Text) : -1;
			if (bHit) { Gcs.Hit = View; ++MfHits; }
			StatsCombat(bHit, View, Esito);
			if (!bHit && Mondo) Mondo->SpawnImpact(U1, 1.f);   // a terra senza bersaglio: gli effetti dell'impatto ci sono lo stesso
			Gcs.Notice = Text;
			Gcs.NoticeKind = Esito > 0 ? 1 : 2;
			Gcs.NoticeS = 10.f;
			UE_LOG(LogTemp, Display, TEXT("Melchior: carico a terra dopo %.1f s in (%.0f, %.0f) m di mappa: %s"), LoadFallS, LoadPos.X + 16002.0, LoadPos.Y + 16002.0, *Text);
		}
	}
	// Modello del carico: sotto il drone finché c'è, poi lungo la caduta.
	if ((bOnDrone || bLoadFalling) && !LoadMesh)
		if (UStaticMesh* Cyl = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")))
		{
			LoadMesh = NewObject<UStaticMeshComponent>(this, TEXT("Carico"));
			LoadMesh->SetStaticMesh(Cyl);
			LoadMesh->SetMobility(EComponentMobility::Movable);
			LoadMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			LoadMesh->ComponentTags.Add(TEXT("MelNonOstacolo"));
			LoadMesh->SetUsingAbsoluteLocation(true);
			LoadMesh->SetUsingAbsoluteRotation(true);
			LoadMesh->SetUsingAbsoluteScale(true);
			LoadMesh->SetWorldScale3D(FVector(0.08, 0.08, 0.15));
			if (UMaterialInterface* Dark = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Modelli/Materiali/M_Metallo_scuro.M_Metallo_scuro"))) LoadMesh->SetMaterial(0, Dark);
			LoadMesh->SetupAttachment(Body);
			LoadMesh->RegisterComponent();
		}
	if (LoadMesh)
	{
		LoadMesh->SetVisibility((bOnDrone && Body->IsVisible()) || bLoadFalling);
		if (bLoadFalling) LoadMesh->SetWorldLocationAndRotation(MelCoords::ToUnreal(mfm::Vec3{LoadPos.X, LoadPos.Y, LoadPos.Z}), FRotator::ZeroRotator);
		else if (bOnDrone) LoadMesh->SetWorldLocationAndRotation(GetActorTransform().TransformPosition(FVector(0.0, 0.0, -9.5)), GetActorRotation());
	}
}

void AMelDronePawn::BuildProps()
{
	// Carrozzeria del reparto sul telaio; un'elica e un disco per motore, alle posizioni del simulatore.
	UMaterialInterface* Livery = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Modelli/Materiali/M_Carrozzeria_U.M_Carrozzeria_U"));
	if (UStaticMesh* Frame = Body->GetStaticMesh(); Frame && Livery)
	{
		const TArray<FStaticMaterial>& Slots = Frame->GetStaticMaterials();
		for (int32 i = 0; i < Slots.Num(); ++i)
			if (Slots[i].MaterialSlotName.ToString().StartsWith(TEXT("Carrozzeria"))) Body->SetMaterial(i, Livery);
	}
	if (PropBlades.Num() > 0 || !Drone) return;
	UStaticMesh* Blade = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Modelli/Velivoli/SM_elica_7.SM_elica_7"));
	UStaticMesh* Disc = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Modelli/Velivoli/SM_disco_elica.SM_disco_elica"));
	if (!Blade || !Disc) return;
	const auto& Layout = Drone->config().motorLayout;
	for (size_t i = 0; i < Layout.size(); ++i)
	{
		// Corpo del simulatore: x avanti, y a sinistra; Unreal: y a destra. Piano delle eliche 2 cm sopra il baricentro.
		const FVector Pos(Layout[i].position.x * 100.0, -Layout[i].position.y * 100.0, 2.0);
		auto Make = [&](UStaticMesh* Mesh, const TCHAR* Prefix, bool bShadow) {
			UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this, *FString::Printf(TEXT("%s%d"), Prefix, static_cast<int32>(i)));
			C->SetStaticMesh(Mesh);
			C->SetMobility(EComponentMobility::Movable);
			C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			C->ComponentTags.Add(TEXT("MelNonOstacolo"));
			C->SetCastShadow(bShadow);
			C->SetupAttachment(Body);
			C->SetRelativeLocation(Pos);
			C->RegisterComponent();
			return C;
		};
		PropBlades.Add(Make(Blade, TEXT("Elica"), true));
		PropDiscs.Add(Make(Disc, TEXT("DiscoElica"), false));
		PropAngleDeg.Add(37.0 * static_cast<double>(i));
	}
}

void AMelDronePawn::UpdateProps(double Dt)
{
	if (!Drone || PropBlades.Num() == 0) return;
	const mfm::DroneTelemetry& T = Drone->telemetry();
	const auto& Layout = Drone->config().motorLayout;
	const mfm::DamageState& Dm = Drone->damage();
	const bool bShown = Body->IsVisible() && !(Avionics && Avionics->bCarried);
	for (int32 i = 0; i < PropBlades.Num(); ++i)
	{
		const size_t k = static_cast<size_t>(i);
		const double Rpm = k < T.motorRpm.size() ? FMath::Abs(T.motorRpm[k]) : 0.0;
		const bool bGone = k < Dm.propChip.size() && Dm.propChip[k] >= 0.999;   // elica spezzata: resta il mozzo nudo
		// Antiorario visto dall'alto = imbardata negativa in Unreal. Sopra i 2000 giri la pala non si distingue più.
		const int Spin = k < Layout.size() ? Layout[k].spin : 1;
		PropAngleDeg[i] = FMath::Fmod(PropAngleDeg[i] - Spin * Rpm * 6.0 * Dt, 360.0);
		const bool bBlur = Rpm >= 2000.0;
		PropBlades[i]->SetRelativeRotation(FRotator(0.0, PropAngleDeg[i], 0.0));
		PropBlades[i]->SetVisibility(bShown && !bGone && !bBlur);
		PropDiscs[i]->SetVisibility(bShown && !bGone && bBlur);
	}
}

void AMelDronePawn::UpdateAudio(double Dt)
{
	if (!Audio || !Drone) return;
	using mel::audio::Cue;
	const mfm::DroneTelemetry& T = Drone->telemetry();
	const bool bCarried = Avionics && Avionics->bCarried;
	const mfm::MotherDrone* Mother = Avionics && Avionics->Mother && Avionics->Mother->alive() ? Avionics->Mother.Get() : nullptr;
	const mfm::Vec3 StationPos = Avionics ? Avionics->Radio.station().position : T.position;
	// ---- Stato continuo.
	mel::audio::State A;
	const mfm::DamageState& Dm = Drone->damage();
	for (size_t i = 0; i < static_cast<size_t>(mel::audio::kRotors) && i < T.motorRpm.size(); ++i)
	{
		A.rpm[i] = bCarried ? 0.f : static_cast<float>(FMath::Abs(T.motorRpm[i]));
		A.imbalance[i] = i < Dm.propChip.size() ? static_cast<float>(FMath::Clamp(Dm.propChip[i] * 1.5, 0.0, 1.0)) : 0.f;
		A.strike[i] = !bCarried && i < T.propStriking.size() && T.propStriking[i];
	}
	A.blades = Drone->config().propeller.blades;
	A.airspeed = bCarried && Mother ? static_cast<float>(Mother->airspeed()) * 0.5f : static_cast<float>((T.velocity - T.wind).norm());
	A.foliage = T.inFoliage ? 1.f : 0.f;
	A.droneGain = bAudioRealistic ? mel::audio::listenerGain((T.position - StationPos).norm()) : 1.f;
	A.videoHiss = !Gcs.bDigitalVideo && !bFiberDrone && !bAudioRealistic ? FMath::Clamp(VideoNoise, 0.f, 1.f) : 0.f;
	if (Mother)
	{
		A.motherRpm = 3200.f + 90.f * static_cast<float>(Mother->airspeed());
		const double D = bAudioRealistic ? (Mother->position() - StationPos).norm() : (Mother->position() - T.position).norm();
		A.motherGain = bCarried && !bAudioRealistic ? 0.85f : 0.85f * mel::audio::listenerGain(D);
	}
	// Scoppi: il boato arriva con il ritardo e l'attenuazione della distanza dall'ascoltatore (il drone, oppure la
	// stazione nell'ascolto realistico). Uno scoppio vicino al drone scuote la telecamera. Incendi: crepitio da vicino.
	if (UMelWorldSubsystem* Mb = GetWorld()->GetSubsystem<UMelWorldSubsystem>())
	{
		const FVector Ear = MelCoords::ToUnreal(bAudioRealistic ? StationPos : T.position), Here = MelCoords::ToUnreal(T.position);
		for (const FMelBlast& B : Mb->TakeBlasts())
		{
			Audio->Blast(B.Kind == 1 ? mel::audio::Blast::FuelFire : B.Kind == 2 ? mel::audio::Blast::Collapse : mel::audio::Blast::Explosion, B.Size, FVector::Dist(B.Pos, Ear) / 100.0);
			const float Near = static_cast<float>(FVector::Dist(B.Pos, Here)) / 100.f;
			if (Near < 150.f && !bCarried)
			{
				if (bShakeAllowed) ShakeDeg = FMath::Max(ShakeDeg, 3.2f * B.Size * FMath::Square(1.f - Near / 150.f));
				ShakeLeftS = 0.55f;
			}
		}
		A.fire = Mb->FireLevelAt(Ear);
		A.engines = Mb->EngineLevelAt(Ear, A.engineRpm);
	}
	A.master = AudioVolume;
	A.droneVolume = VolDrone;
	A.ambientVolume = VolAmbient;
	A.blastVolume = VolBlast;
	A.cueVolume = VolCue;
	Audio->SetState(A);

	// ---- Eventi: confronto con il fotogramma precedente. Al primo giro si allinea soltanto.
	int32 Score = AudScore, Done = 0, Losses = AudLosses, TaskLines = AudTaskLines;
	AudPollS -= Dt;
	if (AudPollS <= 0.0)
	{
		AudPollS = 0.5;
		if (const UMelWorldSubsystem* Mondo = GetWorld()->GetSubsystem<UMelWorldSubsystem>())
		{
			Mondo->GetScore(Score, Done, Losses);
			int32 Sel = -1;
			TaskLines = Mondo->GetTaskLines(Sel).Num();
		}
	}
	const bool bFailsafe = T.failsafe != mfm::FailsafeStage::None;
	const double Speed = T.velocity.norm();
	if (bAudioSynced)
	{
		if (bAudCarried && !bCarried) Audio->Trigger(Cue::Release);
		else if (T.armed != bAudArmed) Audio->Trigger(T.armed ? Cue::Arm : Cue::Disarm);
		if (Gcs.PilotMode != AudMode && !Gcs.bAutoPilot) Audio->Trigger(Cue::ModeChange);
		if (bFailsafe != bAudFailsafe && T.armed) Audio->Trigger(bFailsafe ? Cue::Failsafe : Cue::LinkBack);
		if (T.destroyed && !bAudDestroyed) Audio->Trigger(Cue::Crash);
		else if (!bCarried && !T.destroyed)
		{
			// Urti: l'arrivo a terra pesa con la velocità di discesa, il contatto con un ostacolo con la velocità.
			if (T.onGround && !bAudGround && AudPrevVz < -0.8) Audio->Trigger(Cue::Impact, static_cast<float>(FMath::Clamp(-AudPrevVz / 5.0, 0.15, 1.6)));
			else if (T.obstacleContacts > AudContacts && AudPrevSpeed > 1.0) Audio->Trigger(Cue::Impact, static_cast<float>(FMath::Clamp(AudPrevSpeed / 8.0, 0.2, 1.6)));
		}
		if (Gcs.bVideoLost && !bAudVideoLost) Audio->Trigger(Cue::VideoLost);
		if (Score > AudScore) Audio->Trigger(Cue::TaskDone);
		if (Losses > AudLosses) Audio->Trigger(Cue::Loss);
		if (TaskLines > AudTaskLines) Audio->Trigger(Cue::TaskOffered);
		// Batteria bassa: due toni ogni 12 s sotto 3,5 V per cella, da armati.
		AudLowBatteryS -= Dt;
		const double Cell = T.batteryVoltage / FMath::Max(1, Drone->config().battery.series);
		if (T.armed && Cell < 3.5 && AudLowBatteryS <= 0.0)
		{
			Audio->Trigger(Cue::LowBattery);
			AudLowBatteryS = 12.0;
		}
		// Accensione: i toni dei regolatori, una volta, quando il drone è pronto a terra.
		if (!bAudPowerOn && !bCarried && ElapsedS > 0.6)
		{
			bAudPowerOn = true;
			if (!T.armed) Audio->Trigger(Cue::PowerOn);
		}
	}
	bAudioSynced = true;
	bAudArmed = T.armed;
	bAudFailsafe = bFailsafe;
	bAudDestroyed = T.destroyed;
	bAudGround = T.onGround;
	bAudCarried = bCarried;
	bAudVideoLost = Gcs.bVideoLost;
	AudMode = Gcs.PilotMode;
	AudContacts = T.obstacleContacts;
	AudScore = Score;
	AudLosses = Losses;
	AudTaskLines = TaskLines;
	AudPrevSpeed = Speed;
	AudPrevVz = T.velocity.z;
	// Registro: ogni 5 s con -MelFps, per verificare che la sintesi giri e a che livello.
	AudLogS += Dt;
	if (bLogFps && AudLogS >= 5.0)
	{
		AudLogS = 0.0;
		UE_LOG(LogTemp, Display, TEXT("Melchior: audio: livello %.3f, %d blocchi generati, giri %.0f %.0f %.0f %.0f, aria %.1f m/s"), Audio->GetLevel(), Audio->GetBlocks(), A.rpm[0], A.rpm[1],
			   A.rpm[2], A.rpm[3], A.airspeed);
	}
}

void AMelDronePawn::UpdateGcs(double Dt)
{
	const auto& St = Drone->body().state();
	const mfm::RadioStatus& Rs = Avionics->Active ? *Avionics->Active : Avionics->Radio.status();
	const mfm::GroundStation& Gs = Avionics->Radio.station();
	if (Avionics->Fiber)
	{
		const mfm::FiberStatus& F = Avionics->Fiber->status();
		const bool bWasIntact = Gcs.bFiberIntact;
		Gcs.bFiberIntact = F.intact;
		Gcs.FiberPaidM = static_cast<float>(F.paidOutM);
		Gcs.FiberLeftM = static_cast<float>(F.remainingM);
		Gcs.FiberTensionN = static_cast<float>(F.tensionN);
		Gcs.FiberMaxTensionN = static_cast<float>(F.maxTensionN);
		Gcs.FiberBreakTensionN = static_cast<float>(Avionics->Fiber->spec().breakTensionN);
		Gcs.FiberSpeed = static_cast<float>(F.payoutSpeed);
		Gcs.FiberSnags = F.snags;
		if (!F.intact)
		{
			Gcs.FiberBreakCause = UTF8_TO_TCHAR(mfm::fiberBreakCauseName(F.cause));
			Gcs.FiberBreakDistanceM = static_cast<float>(F.breakDistanceM);
			// Il riflettometro dà i metri di cavo fino alla rottura: la stazione li riporta lungo la traccia di volo.
			const mfm::Vec3 Bp = Avionics->Track.pointAt(F.breakDistanceM);
			Gcs.FiberBreakPoint = FVector2D(Bp.x + 16002.0, Bp.y + 16002.0);
			if (bWasIntact) UE_LOG(LogTemp, Display, TEXT("Melchior: FIBRA ROTTA (%s) a %.0f m di cavo dalla stazione"), *Gcs.FiberBreakCause, F.breakDistanceM);
		}
	}
	if (Avionics->bRelay)
	{
		Gcs.RelayName = UTF8_TO_TCHAR(Avionics->RelayRef().spec.name.c_str());
		Gcs.bViaRelay = Avionics->bViaRelay;
		Gcs.RelayPos = FVector2D(Avionics->RelayRef().position.x + 16002.0, Avionics->RelayRef().position.y + 16002.0);
		Gcs.RelayLeftS = static_cast<float>(FMath::Min(Avionics->RelayRef().remainingS(), 1e9));
		Gcs.bRelayWorking = Avionics->RelayRef().working();
		Gcs.bMother = Avionics->Mother.IsValid();
		if (Avionics->Mother)
		{
			const mfm::MotherDrone& M = *Avionics->Mother;
			Gcs.bCarried = Avionics->bCarried;
			Gcs.bMotherOrbit = Avionics->bMotherOrbit;
			Gcs.MotherAglM = static_cast<float>(M.relay().heightAgl);
			Gcs.MotherSpeed = static_cast<float>(M.airspeed());
			Gcs.MotherEnduranceS = static_cast<float>(M.enduranceS());
			Gcs.MotherToOrbitM = static_cast<float>(FMath::Sqrt(FMath::Square(Avionics->OrbitCentre.x - M.position().x) + FMath::Square(Avionics->OrbitCentre.y - M.position().y)));
		}
		for (int32 h = 0; h < 2; ++h)
		{
			Gcs.RelayHopLq[h] = Rs.controlLinks.size() > static_cast<size_t>(h) ? static_cast<float>(Rs.controlLinks[h].lqPercent) : 0.f;
			Gcs.RelayHopVideoSnr[h] = Rs.videoHops.size() > static_cast<size_t>(h) ? static_cast<float>(Rs.videoHops[h].snrDb) : 0.f;
		}
	}
	else { Gcs.RelayName.Reset(); Gcs.bMother = Gcs.bCarried = false; }
	Gcs.Station = FVector2D(Gs.position.x + 16002.0, Gs.position.y + 16002.0);
	Gcs.Drone = FVector2D(St.position.x + 16002.0, St.position.y + 16002.0);
	Gcs.StationYawDeg = static_cast<float>(FMath::RadiansToDegrees(Gs.yawRad));
	Gcs.HeadingDeg = -static_cast<float>(GetActorRotation().Yaw);
	Gcs.Rssi = static_cast<float>(Rs.control.rssiDbm);
	Gcs.Lq = static_cast<float>(Rs.control.lqPercent);
	Gcs.Snr = static_cast<float>(Rs.control.snrDb);
	Gcs.VideoSnr = static_cast<float>(Rs.video.snrDb);
	Gcs.VideoNoise = static_cast<float>(Rs.video.noise);
	Gcs.Distance = static_cast<float>(Rs.distanceM);
	Gcs.Interference = static_cast<float>(Rs.control.interferenceDbm);
	Gcs.bJammed = Rs.control.jammed;
	Gcs.bLinkValid = Rs.control.valid;
	// Traccia: la stazione la riceve in telemetria, quindi solo finché il collegamento regge.
	if (Rs.control.valid)
	{
		const size_t Before = Avionics->Track.points().size();
		Avionics->Track.add(St.position, ElapsedS);
		if (Avionics->Track.points().size() != Before)
		{
			Gcs.Track.Add(Gcs.Drone);
			if (Gcs.Track.Num() > 4000) Gcs.Track.RemoveAt(0, 1000);
		}
	}
	GcsSampleS += Dt;
	if (GcsSampleS >= 0.5)
	{
		GcsSampleS = 0.0;
		auto Push = [](TArray<float>& A, float V) { A.Add(V); if (A.Num() > 120) A.RemoveAt(0); };
		Push(Gcs.LqHistory, Gcs.Lq);
		Push(Gcs.SnrHistory, Gcs.Snr);
		Push(Gcs.VideoHistory, Gcs.VideoSnr);
		const mel::osd::OsdData& D = Avionics->Feed.data();
		Push(Gcs.AltHistory, static_cast<float>(D.get("quota")));
		Push(Gcs.SpeedHistory, static_cast<float>(D.get("velocita_kmh")));
		Push(Gcs.CurrentHistory, static_cast<float>(D.get("batt_a")));
	}
	// Scheda del drone: i valori del catalogo dell'OSD come arrivano in telemetria (due volte al secondo, a stazione aperta).
	GcsRowsS += Dt;
	if (Gcs.bOpen && Gcs.Page == 2 && GcsRowsS >= 0.5)
	{
		GcsRowsS = 0.0;
		Gcs.DroneRows.Reset();
		const mel::osd::OsdData& D = Avionics->Feed.data();
		for (const mel::osd::ElementDef& E : Avionics->Catalog.elements)
		{
			if (E.source.empty()) continue;
			FString Value;
			const auto Tx = D.text.find(E.source);
			if (Tx != D.text.end()) Value = UTF8_TO_TCHAR(Tx->second.c_str());
			else
			{
				const double V = D.get(E.source);
				if (FMath::IsNaN(V)) Value = TEXT("\u2014");
				else if (E.type == mel::osd::ElementType::Time) Value = FString::Printf(TEXT("%d:%02d"), static_cast<int32>(V) / 60, static_cast<int32>(V) % 60);
				else Value = FString::Printf(TEXT("%.*f"), E.decimals, V);
			}
			Gcs.DroneRows.Emplace(FString::Printf(TEXT("%s  \u00B7  %s"), UTF8_TO_TCHAR(E.group.c_str()), UTF8_TO_TCHAR(E.nameIt.c_str())), Value);
		}
	}
	// Prove (-MelGcsProva): copertura a 50 m e un rilevamento dopo 20 s di volo.
	static const bool bProbe = FParse::Param(FCommandLine::Get(), TEXT("MelGcsProva"));
	if (bProbe && ElapsedS > 20.0 && Gcs.Coverage.Nx == 0)
	{
		ComputeCoverage(50.0);
		TakeBearings();
	}
	// Rischio di localizzazione: stima della stazione su due goniometri ipotetici (cinque volte al secondo).
	GcsRiskS += Dt;
	if (GcsRiskS >= 0.2)
	{
		const mel::gcs::RiskStatus& R = Avionics->Risk.step(Gs.position, Gs.yawRad, Avionics->Emissions, GcsRiskS);
		GcsRiskS = 0.0;
		Gcs.TimeOnPositionS = static_cast<float>(R.timeOnPositionS);
		Gcs.RiskErrorM = static_cast<float>(R.estimatedErrorM);
		Gcs.TimeToLocateS = static_cast<float>(R.timeToLocateS);
		Gcs.bHeard = R.heard;
	}
	// Analizzatore di spettro della stazione: solo a stazione aperta, due volte al secondo.
	GcsSpectrumS += Dt;
	if (Gcs.bOpen && GcsSpectrumS >= 0.5)
	{
		GcsSpectrumS = 0.0;
		const UMelWorldSubsystem* Mondo = GetWorld()->GetSubsystem<UMelWorldSubsystem>();
		const mfm::RadioEnvironment* Env = Mondo ? Mondo->GetRadioEnvironment() : nullptr;
		if (Env)
		{
			static const struct { const TCHAR* Name; double Low, High; } Defs[] = {
				{TEXT("868 MHz comando"), 840e6, 940e6}, {TEXT("GNSS L1"), 1555e6, 1595e6}, {TEXT("2,4 GHz"), 2390e6, 2490e6}, {TEXT("5,8 GHz video"), 5640e6, 5960e6}};
			constexpr int32 Bins = 48, Rows = 14;
			if (Gcs.Bands.Num() == 0) Gcs.Bands.SetNum(UE_ARRAY_COUNT(Defs));
			for (int32 b = 0; b < UE_ARRAY_COUNT(Defs); ++b)
			{
				mfm::AnalyzerSpec A = mfm::ew_presets::orvelOmni();
				A.span = mfm::Band{Defs[b].Low, Defs[b].High};
				A.rbwHz = (Defs[b].High - Defs[b].Low) / Bins;
				const mfm::SpectrumTrace T = mfm::sweepSpectrum(*Env, A, Gs.position, mfm::Quat{}, Gs.heightAgl, Avionics->Emissions);
				FMelGcsData::FBand& B = Gcs.Bands[b];
				B.Name = Defs[b].Name;
				B.LowMhz = static_cast<float>(Defs[b].Low / 1e6);
				B.HighMhz = static_cast<float>(Defs[b].High / 1e6);
				B.Dbm.SetNum(Bins);
				for (int32 i = 0; i < Bins; ++i)
				{
					// Più celle dell'analizzatore per colonna: vale la più forte.
					const size_t I0 = static_cast<size_t>(i) * T.binDbm.size() / Bins, I1 = FMath::Max<size_t>(I0 + 1, static_cast<size_t>(i + 1) * T.binDbm.size() / Bins);
					double V = -200.0;
					for (size_t k = I0; k < I1 && k < T.binDbm.size(); ++k) V = FMath::Max(V, T.binDbm[k]);
					B.Dbm[i] = static_cast<float>(V);
				}
				B.Waterfall.Insert(B.Dbm, 0);
				if (B.Waterfall.Num() > Rows) B.Waterfall.SetNum(Rows);
			}
		}
	}
}

// Copertura prevista attorno alla stazione, con le antenne e le radio attuali e il terreno della mappa (design/05 §4.2).
void AMelDronePawn::ComputeCoverage(double AltitudeAgl)
{
	UMelWorldSubsystem* Mondo = GetWorld()->GetSubsystem<UMelWorldSubsystem>();
	if (!Avionics || !Mondo) return;
	const mfm::GroundStation& Gs = Avionics->Radio.station();
	mel::gcs::CoverageRequest R;
	R.station = Gs;
	R.drone = Avionics->Radio.drone();
	R.control = mfm::radio_presets::ondalinkLR();
	R.controlMode = 0;
	R.video = Avionics->Video;
	R.altitudeAgl = AltitudeAgl;
	// ±6 km a celle di 250 m. La stazione ha l'inseguitore d'antenna: ogni cella si valuta con le antenne puntate
	// verso di lei (una richiesta di una cella sola per volta), altrimenti la carta mostrerebbe solo il cono attuale.
	const double Half = 6000.0, Cell = 250.0;
	const int32 N = static_cast<int32>(2.0 * Half / Cell);
	R.cellM = Cell;
	R.ground = [Mondo](double X, double Y) { double Z = 0.0; Mondo->CoarseGround(X + 16002.0, Y + 16002.0, Z); return Z; };
	R.pathLoss = [Mondo](const mfm::Vec3& A, const mfm::Vec3& B, double F) { return Mondo->PathLossDb(A, B, F); };
	FMelGcsData::FCoverage& C = Gcs.Coverage;
	C.Nx = C.Ny = N;
	C.X0 = Gs.position.x - Half + 16002.0;
	C.Y0 = Gs.position.y - Half + 16002.0;
	C.Cell = Cell;
	C.AltitudeAgl = AltitudeAgl;
	C.State.SetNumZeroed(N * N);
	int32 Count[4] = {0, 0, 0, 0};
	for (int32 j = 0; j < N; ++j)
		for (int32 i = 0; i < N; ++i)
		{
			const double Cx = Gs.position.x - Half + (i + 0.5) * Cell, Cy = Gs.position.y - Half + (j + 0.5) * Cell;
			double Zc = 0.0;
			Mondo->CoarseGround(Cx + 16002.0, Cy + 16002.0, Zc);
			const double Dx = Cx - Gs.position.x, Dy = Cy - Gs.position.y, Horiz = FMath::Sqrt(Dx * Dx + Dy * Dy);
			R.station.yawRad = FMath::Atan2(Dy, Dx);
			R.station.pitchRad = FMath::Clamp(FMath::Atan2(Zc + AltitudeAgl - Gs.position.z, FMath::Max(Horiz, 1.0)), 0.0, FMath::DegreesToRadians(70.0));
			R.minX = Cx - Cell * 0.5; R.maxX = Cx + Cell * 0.5;
			R.minY = Cy - Cell * 0.5; R.maxY = Cy + Cell * 0.5;
			const mel::gcs::CoverageMap M = mel::gcs::computeCoverage(R);
			const uint8 St = M.cells.empty() ? 3 : static_cast<uint8>(M.cells[0].state);
			C.State[j * N + i] = St;
			++Count[FMath::Min<int32>(St, 3)];
		}
	const double Tot = FMath::Max(N * N, 1);
	UE_LOG(LogTemp, Display, TEXT("Melchior: copertura prevista a %.0f m: %d × %d celle, buona %.0f %%, video degradato %.0f %%, video perso %.0f %%, comando perso %.0f %%"),
		   AltitudeAgl, N, N, 100.0 * Count[0] / Tot, 100.0 * Count[1] / Tot, 100.0 * Count[2] / Tot, 100.0 * Count[3] / Tot);
}

// Goniometria dalla stazione: con l'antenna direttiva dell'analizzatore si cerca la direzione dell'emissione più forte su
// ogni banda. Un rilevamento solo dà una linea; due da posti diversi danno l'incrocio (design/05 §4.4).
void AMelDronePawn::TakeBearings()
{
	const UMelWorldSubsystem* Mondo = GetWorld()->GetSubsystem<UMelWorldSubsystem>();
	const mfm::RadioEnvironment* Env = Mondo ? Mondo->GetRadioEnvironment() : nullptr;
	if (!Avionics || !Env) return;
	const mfm::GroundStation& Gs = Avionics->Radio.station();
	static const struct { const TCHAR* Name; double Low, High; } Defs[] = {{TEXT("868 MHz"), 840e6, 940e6}, {TEXT("2,4 GHz"), 2390e6, 2490e6}, {TEXT("5,8 GHz"), 5640e6, 5960e6}};
	int32 Taken = 0;
	for (const auto& D : Defs)
	{
		// Senza le nostre emissioni fra gli "extra": la stazione cerca gli altri, non se stessa.
		const std::optional<mel::gcs::Bearing> B = mel::gcs::measureBearing(*Env, mfm::ew_presets::orvelDirectional(), Gs.position, Gs.heightAgl,
																			mfm::Band{D.Low, D.High}, Avionics->Rng, ElapsedS);
		if (!B) continue;
		FMelGcsData::FBearing Fb;
		Fb.From = FVector2D(B->from.x + 16002.0, B->from.y + 16002.0);
		Fb.AzimuthDeg = static_cast<float>(FMath::RadiansToDegrees(B->azimuthRad));
		Fb.SigmaDeg = static_cast<float>(FMath::RadiansToDegrees(B->sigmaRad));
		Fb.Band = D.Name;
		Gcs.Bearings.Add(Fb);
		++Taken;
	}
	if (Gcs.Bearings.Num() > 12) Gcs.Bearings.RemoveAt(0, Gcs.Bearings.Num() - 12);
	// Incrocio per banda fra rilevamenti presi da posti distanti almeno 200 m.
	Gcs.bFix = false;
	for (const auto& D : Defs)
	{
		std::vector<mel::gcs::Bearing> Set;
		for (const FMelGcsData::FBearing& Fb : Gcs.Bearings)
			if (Fb.Band == D.Name)
				Set.push_back({mfm::Vec3{Fb.From.X - 16002.0, Fb.From.Y - 16002.0, 0.0}, FMath::DegreesToRadians(Fb.AzimuthDeg), FMath::DegreesToRadians(Fb.SigmaDeg), 0.0});
		bool bSpread = false;
		for (size_t i = 1; i < Set.size(); ++i) bSpread |= (Set[i].from - Set[0].from).norm() > 200.0;
		if (!bSpread) continue;
		const mel::gcs::Fix F = mel::gcs::triangulate(Set);
		if (!F.valid) continue;
		Gcs.bFix = true;
		Gcs.FixPos = FVector2D(F.position.x + 16002.0, F.position.y + 16002.0);
		Gcs.FixMajorM = static_cast<float>(F.semiMajorM);
		Gcs.FixMinorM = static_cast<float>(F.semiMinorM);
		Gcs.FixAngleDeg = static_cast<float>(FMath::RadiansToDegrees(F.orientationRad));
	}
	UE_LOG(LogTemp, Display, TEXT("Melchior: goniometria dalla stazione: %d rilevamenti%s"), Taken, Gcs.bFix ? TEXT(", incrocio trovato") : TEXT(""));
}

// Video digitale degradato. Con i blocchi la telecamera rende a risoluzione più bassa (dettaglio perso) e l'immagine si
// aggiorna a scatti, fino a 4 volte al secondo; ferma o persa, resta sull'ultimo quadro. La telecamera viene tenuta
// in coordinate assolute sull'ultima posa trasmessa; il volo continua sotto.
void AMelDronePawn::UpdateDigitalVideo(float Blocking, bool bFrozen, bool bLost, double Dt)
{
	static IConsoleVariable* ScreenPct = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage"));
	const bool bDegraded = Blocking > 0.05f || bFrozen || bLost;
	if (ScreenPct) ScreenPct->Set(bDegraded ? 100.f - 72.f * Blocking : 100.f, ECVF_SetByCode);
	if (!bDegraded)
	{
		if (bCamHeld)
		{
			FpvCamera->SetUsingAbsoluteLocation(false);
			FpvCamera->SetUsingAbsoluteRotation(false);
			FpvCamera->SetRelativeLocationAndRotation(CamRelLoc, CamRelRot);
			bCamHeld = false;
			Body->SetVisibility(true);
		}
		return;
	}
	if (!bCamHeld)
	{
		CamRelLoc = FpvCamera->GetRelativeLocation();
		CamRelRot = FpvCamera->GetRelativeRotation();
		FpvCamera->SetUsingAbsoluteLocation(true);
		FpvCamera->SetUsingAbsoluteRotation(true);
		bCamHeld = true;
		CamHoldS = 1e9;
		Body->SetVisibility(false);   // la telecamera resta indietro: il corpo del drone le passerebbe davanti
	}
	CamHoldS += Dt;
	if (!bFrozen && !bLost && CamHoldS >= 0.25 * Blocking)
	{
		CamHoldS = 0.0;
		const FTransform Pose = FTransform(CamRelRot, CamRelLoc) * GetActorTransform();
		FpvCamera->SetRelativeLocationAndRotation(Pose.GetLocation(), Pose.Rotator());
	}
}

// Dove orbita il drone madre. Con un compito accettato: sulla retta fra la stazione e la zona del compito, 1,5 km prima
// della zona, anche oltre la linea di contatto (il video dell'FPV lo raggiunge solo entro un paio di chilometri: restando
// dalla nostra parte i compiti in profondità sarebbero fuori portata). La stazione dice di quanto l'orbita passa la linea.
// Senza compiti: orbita di attesa 1,5 km dietro Yavalivtsi. -MelMadreX/-MelMadreY la fissano.
bool AMelDronePawn::PickMotherOrbit(double& OutMapX, double& OutMapY)
{
	UMelWorldSubsystem* Mondo = GetWorld()->GetSubsystem<UMelWorldSubsystem>();
	if (!Mondo || !Avionics) return false;
	Gcs.MotherTask.Reset();
	Gcs.MotherOrbitToTaskM = 0.f;
	if (!Mondo->GetPlacePosition(TEXT("Yavalivtsi"), OutMapX, OutMapY)) return false;
	OutMapX += 1500.0;
	const bool bX = FParse::Value(FCommandLine::Get(), TEXT("MelMadreX="), OutMapX), bY = FParse::Value(FCommandLine::Get(), TEXT("MelMadreY="), OutMapY);
	bMotherFixed = bX || bY;
	double Tx = 0, Ty = 0;
	FString Title;
	if (!bMotherFixed && Mondo->GetAcceptedTask(Tx, Ty, Title))
	{
		const mfm::Vec3 Sp = Avionics->Radio.station().position;
		const double Sx = Sp.x + 16002.0, Sy = Sp.y + 16002.0, D = FMath::Sqrt(FMath::Square(Tx - Sx) + FMath::Square(Ty - Sy));
		if (D > 3000.0)
		{
			const double Ux = (Sx - Tx) / D, Uy = (Sy - Ty) / D;   // dalla zona verso la stazione
			const double Back = 1500.0;
			OutMapX = Tx + Ux * Back;
			OutMapY = Ty + Uy * Back;
			Gcs.MotherTask = Title;
			Gcs.MotherOrbitToTaskM = static_cast<float>(Back);
		}
	}
	Gcs.MotherOrbit = FVector2D(OutMapX, OutMapY);
	Gcs.MotherOwnSideM = static_cast<float>(Mondo->OwnSideDistance(OutMapX, OutMapY));
	return true;
}

// Ripetitore: 0 nessuno; 1 aerostato vincolato Celvo-A a Kosogino (150 m dal suolo, alimentato dal cavo); 2 ripetitore
// a terra Torvi-R su palo dietro Yavalivtsi (8 m, a batteria). La quota viene dalle quote della mappa.
void AMelDronePawn::ApplyRelay()
{
	if (!Avionics) return;
	UMelWorldSubsystem* Mondo = GetWorld()->GetSubsystem<UMelWorldSubsystem>();
	Avionics->bRelay = false;
	Avionics->bViaRelay = false;
	Avionics->Active = nullptr;
	Avionics->RelayRadio.Reset();
	Avionics->Mother.Reset();
	if (MotherMesh) { MotherMesh->DestroyComponent(); MotherMesh = nullptr; }
	Avionics->bCarried = Avionics->bMotherOrbit = false;
	Gcs.bMother = Gcs.bCarried = false;
	CarriedS = 0.0;
	MotherExposure = 0.0;
	bForceRelease = false;
	Gcs.MotherExposure = 0.f;
	Gcs.MotherLossInS = -1.f;
	if (RelayIndex == 0 || bFiberDrone || !Mondo) { Gcs.RelayName.Reset(); return; }
	double X = 0, Y = 0, Z = 0;
	if (RelayIndex == 3)
	{
		// Drone madre Albatra-M: decolla dal campo con l'FPV nel vano, va in orbita (raggio 600 m, 300 m dal suolo)
		// 1,5 km dietro Yavalivtsi e da lì ripete comando e video. Nelle partenze in volo delle prove non porta l'FPV.
		if (!Drone || !PickMotherOrbit(X, Y)) return;
		Mondo->CoarseGround(X, Y, Z);
		Avionics->OrbitCentre = mfm::Vec3{X - 16002.0, Y - 16002.0, Z};
		const mfm::Vec3 Sp = Avionics->Radio.station().position;
		const bool bCarry = StartAltitudeM <= 0;
		const bool bThere = bMotherArrived || !bCarry;
		const mfm::Vec3 From = bThere ? mfm::Vec3{Avionics->OrbitCentre.x + 600.0, Avionics->OrbitCentre.y, Z + 300.0} : mfm::Vec3{Sp.x, Sp.y, Sp.z + 300.0};
		const double Heading = bThere ? UE_DOUBLE_HALF_PI : FMath::Atan2(Avionics->OrbitCentre.y - Sp.y, Avionics->OrbitCentre.x - Sp.x);
		Avionics->Mother = MakeUnique<mfm::MotherDrone>(mfm::MotherDroneSpec{}, From, Heading);
		if (bThere) { Avionics->Mother->orbit(Avionics->OrbitCentre, 600.0, 300.0); Avionics->bMotherOrbit = true; }
		else Avionics->Mother->goTo(Avionics->OrbitCentre, 300.0);
		if (bCarry)
		{
			Avionics->bCarried = Avionics->Mother->load(0, TCHAR_TO_UTF8(*Gcs.DroneName), Drone->totalMass());
			if (!Avionics->bCarried) UE_LOG(LogTemp, Warning, TEXT("Melchior: il drone (%.2f kg) è troppo pesante per il vano di Albatra-M"), Drone->totalMass());
		}
		Avionics->bRelay = true;
		Avionics->RelayRadio = MakeUnique<mfm::RadioSystem>(Avionics->Radio.station(), Avionics->Radio.drone(), mfm::radio_presets::ondalinkLR(), 0, Avionics->Video);
		Avionics->RelayRadio->setEnvironment(Mondo->GetRadioEnvironment());
		double Probe3 = 0.0;
		if (Mondo->CoarseGround(16002.0, 16002.0, Probe3))
			Avionics->RelayRadio->setPathLossProvider([Mondo](const mfm::Vec3& A, const mfm::Vec3& B, double F) { return Mondo->PathLossDb(A, B, F); });
		Avionics->RelayRadio->setRelay(&Avionics->Mother->relay());
		FParse::Value(FCommandLine::Get(), TEXT("MelEsposizione="), MotherExposure);   // valore di partenza dell'indice (prove)
		// Modello visibile (tools/models/aircraft.py), con la carrozzeria del reparto; gli urti non lo riguardano.
		if (UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Modelli/Velivoli/SM_albatra_m.SM_albatra_m")))
		{
			MotherMesh = NewObject<UStaticMeshComponent>(this, TEXT("Albatra"));
			MotherMesh->SetStaticMesh(Mesh);
			MotherMesh->SetMobility(EComponentMobility::Movable);
			MotherMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			MotherMesh->ComponentTags.Add(TEXT("MelNonOstacolo"));
			MotherMesh->SetUsingAbsoluteLocation(true);
			MotherMesh->SetUsingAbsoluteRotation(true);
			MotherMesh->SetUsingAbsoluteScale(true);
			if (UMaterialInterface* Livery = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Modelli/Materiali/M_Carrozzeria_U.M_Carrozzeria_U")))
			{
				const TArray<FStaticMaterial>& Slots = Mesh->GetStaticMaterials();
				for (int32 i = 0; i < Slots.Num(); ++i)
					if (Slots[i].MaterialSlotName.ToString().StartsWith(TEXT("Carrozzeria"))) MotherMesh->SetMaterial(i, Livery);
			}
			MotherMesh->RegisterComponent();
			MotherMesh->SetWorldLocationAndRotation(MelCoords::ToUnreal(Avionics->Mother->position()), MelCoords::ToUnreal(Avionics->Mother->relay().attitude));
		}
		else UE_LOG(LogTemp, Warning, TEXT("Melchior: manca il modello di Albatra-M (tools/models/aircraft.py e tools/ue/import_models.py)"));
		UE_LOG(LogTemp, Display, TEXT("Melchior: drone madre Albatra-M, orbita a %.1f km dalla stazione; %s; autonomia %.1f h"),
			   (Avionics->OrbitCentre - Sp).norm() / 1000.0, Avionics->bCarried ? TEXT("FPV nel vano") : TEXT("senza carico"), Avionics->Mother->enduranceS() / 3600.0);
		return;
	}
	// Il video del drone arriva a un ripetitore solo entro un paio di chilometri: l'aerostato sta a metà strada fra il
	// campo droni e il fronte (Kosogino), il ripetitore a terra più avanti, dietro Yavalivtsi.
	if (!Mondo->GetPlacePosition(RelayIndex == 1 ? TEXT("Kosogino") : TEXT("Yavalivtsi"), X, Y)) return;
	if (RelayIndex == 2) X += 900.0;   // fuori dall'abitato, verso le retrovie
	Mondo->CoarseGround(X, Y, Z);
	const double H = RelayIndex == 1 ? 150.0 : 8.0;
	Avionics->Relay = mfm::Relay();
	Avionics->RelayRef().spec = RelayIndex == 1 ? mfm::relay_presets::celvoA() : mfm::relay_presets::torviR();
	Avionics->RelayRef().position = mfm::Vec3{X - 16002.0, Y - 16002.0, Z + H};
	Avionics->RelayRef().heightAgl = H;
	Avionics->bRelay = true;
	Avionics->RelayRadio = MakeUnique<mfm::RadioSystem>(Avionics->Radio.station(), Avionics->Radio.drone(), mfm::radio_presets::ondalinkLR(), 0, Avionics->Video);
	Avionics->RelayRadio->setEnvironment(Mondo->GetRadioEnvironment());
	double Probe = 0.0;
	if (Mondo->CoarseGround(16002.0, 16002.0, Probe))
		Avionics->RelayRadio->setPathLossProvider([Mondo](const mfm::Vec3& A, const mfm::Vec3& B, double F) { return Mondo->PathLossDb(A, B, F); });
	Avionics->RelayRadio->setRelay(&Avionics->Relay);
	UE_LOG(LogTemp, Display, TEXT("Melchior: ripetitore %s a %.1f km dalla stazione, antenne a %.0f m dal suolo"), UTF8_TO_TCHAR(Avionics->RelayRef().spec.name.c_str()),
		   (Avionics->RelayRef().position - Avionics->Radio.station().position).norm() / 1000.0, H);
}
