// Profili del giocatore (piano M2): più profili sullo stesso computer, uno attivo per volta. Ogni profilo è una cartella
// in Saved/Profili con la sua scheda (profilo.json), la carriera (statistiche e achievements) e i salvataggi del mondo.
#pragma once
#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "MelProfileSubsystem.generated.h"

struct FMelProfile
{
	FString Name;                 // nome della cartella e del giocatore
	FString Callsign;             // nominativo radio
	int32 Emblem = 0;             // indice dell'emblema
	int32 StickMode = 2;          // 1–4
	FString Units = TEXT("metriche");
	int32 AidLevel = 1;           // 0 nessun aiuto, 1 normale, 2 addestramento
	FString Created, LastPlayed;  // data e ora locali, AAAA-MM-GG hh:mm
};

// Impostazioni del profilo (piano M3): impostazioni.json nella sua cartella.
struct FMelSettings
{
	// Audio.
	int32 Volume = 100;            // % (0–150)
	bool bRealisticAudio = false;  // ascolto realistico: il drone si sente solo vicino al pilota
	int32 VolDrone = 100, VolAmbient = 100, VolBlast = 100, VolCue = 100;   // % per gruppo (0–150)
	// Comandi.
	int32 StickMode = 2;           // 1–4
	int32 Deadzone = 8;            // % (0–20)
	int32 Expo = 30;               // % (0–50)
	// Regolazione fine del pad (schermata «Regolazione del pad»). I valori predefiniti sono quelli del preset «normale».
	int32 PadPreset = 1;           // 0 dolce, 1 normale, 2 sportivo, 3 personale (un valore cambiato a mano)
	int32 YawMax = 150;            // °/s d'imbardata a fondo corsa (60–600)
	int32 RollPitchMax = 360;      // °/s di rollio e beccheggio a fondo corsa, in acrobatico (120–900)
	int32 CenterPct = 20;          // % del massimo che vale vicino al centro (10–60): più bassa, più fine
	int32 RateExpo = 40;           // % di curva dei ratei (0–80)
	int32 AngleLimit = 30;         // ° d'inclinazione massima nelle modalità stabilizzate (15–60)
	int32 PosSpeed = 9;            // m/s di velocità massima in POSIZIONE (3–20)
	int32 ThrottleExpo = 30;       // % di curva del gas attorno al punto di sostentamento (0–60)
	int32 Smoothing = 60;          // ms di smorzamento delle levette (0–150)
	// Scrive i valori di un preset del pad (0–2); con 3 lascia tutto com'è.
	void ApplyPadPreset(int32 P)
	{
		PadPreset = FMath::Clamp(P, 0, 3);
		static const int32 T[3][10] = {
			// imbardata, rollio/beccheggio, centro, curva ratei, expo levette, zona morta, inclinazione, velocità, curva gas, smorzamento
			{100, 300, 20, 50, 40, 10, 22, 6, 40, 90},
			{150, 360, 20, 40, 30, 8, 30, 9, 30, 60},
			{500, 670, 30, 0, 10, 5, 60, 15, 0, 0}};
		if (PadPreset > 2) return;
		const int32* V = T[PadPreset];
		YawMax = V[0]; RollPitchMax = V[1]; CenterPct = V[2]; RateExpo = V[3]; Expo = V[4]; Deadzone = V[5]; AngleLimit = V[6]; PosSpeed = V[7]; ThrottleExpo = V[8]; Smoothing = V[9];
	}
	// Video.
	int32 Fov = 120;               // gradi, telecamera di volo (90–150)
	bool bCameraShake = true;      // scossa della telecamera agli scoppi vicini
	bool bSoftFlashes = false;     // lampi degli scoppi attenuati (accessibilità)
	int32 TextScale = 100;         // % dei testi di menu, avvisi e riquadri (100–150)
	// Grafica.
	int32 Quality = 3;             // 0 bassa, 1 media, 2 alta, 3 massima
	int32 ResolutionScale = 100;   // % (50–100)
	bool bVSync = true;
	int32 FrameLimit = 0;          // 0 nessuno, altrimenti fotogrammi al secondo
	bool bFullscreen = false;
};

// Regolazioni della campagna (piano M4): campagna.json nella cartella del profilo, fissate quando la campagna comincia.
struct FMelCampaign
{
	int32 Preset = 1;              // 0 addestramento, 1 normale, 2 realistico, 3 personalizzato
	int32 Seed = 1;                // seme del mondo
	int32 TimeScale = 1;           // quante volte più in fretta del tempo vero scorre il mondo
	bool bDroneDamage = true;      // il drone si danneggia e si perde; senza, è un aiuto (carriera «assistita»)
	bool bSafeDistance = true;     // sicura di distanza della carica d'urto
	int32 Roe = 1;                 // regole d'ingaggio: 0 leggere (metà penalità), 1 normali, 2 severe (doppie)
	FString Started;               // data e ora d'inizio
	// Con queste regolazioni la campagna conta per la carriera? (No se c'è un aiuto.)
	bool CountsForCareer() const { return bDroneDamage; }
	void ApplyPreset(int32 P);
};

// Volo libero (piano M1): una sessione fuori dalla campagna. Il mondo parte dal seme della campagna all'ora scelta e
// non si salva; la carriera sì (salvo aiuti).
struct FMelFreeFlight
{
	int32 Hour = 1;        // 0 alba (6), 1 giorno (11), 2 tramonto (19), 3 notte (23)
	bool bFiber = false;   // Vespra-F in fibra al posto del Vespra-7
	int32 Load = 0;        // 0 nessun carico, 1 da sgancio, 2 carica d'urto
	bool bDamage = true;   // senza danni è un aiuto
	bool bCourse = false;  // addestramento: percorso a porte attorno al punto di partenza
	double LocalHour() const { static const double H[] = {6.0, 11.0, 19.0, 23.0}; return H[FMath::Clamp(Hour, 0, 3)]; }
};

UCLASS()
class UMelProfileSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	const FMelProfile& Active() const { return Current; }
	// Menu aperto (piano M1): il mondo e il volo stanno fermi finché non si chiude.
	bool bMenuOpen = false;
	// Impostazioni del profilo in uso. Chi le cambia chiama SettingsChanged: il gioco le rilegge (Revision sale), e
	// si scrivono sul disco (non nelle prove). ApplyGraphics porta qualità, risoluzione e schermo al motore.
	FMelSettings Settings;
	int32 SettingsRevision = 0;
	void SettingsChanged(bool bGraphics);
	void ApplyGraphics() const;
	bool IsTrial() const { return bTrial; }
	// Campagna in corso del profilo. StartCampaign mette da parte i salvataggi della precedente (in
	// campagne_precedenti, con data e ora: non li cancella) e scrive le regolazioni nuove; vale dal prossimo caricamento del mondo.
	FMelCampaign Campaign;
	// Sessione in corso: 0 la campagna, 1 volo libero. Si decide dal menu e vale dal prossimo caricamento del livello.
	int32 SessionMode = 0;
	FMelFreeFlight Free;
	bool bSkipMenuOnce = false;   // dopo un ricaricamento chiesto dal menu si va dritti in volo
	// Una campagna nuova è appena cominciata dal menu: il mondo che sta per essere chiuso è quello vecchio, già messo
	// da parte, e non va risalvato sopra la campagna nuova.
	bool bSkipWorldSaveOnce = false;
	bool DroneDamageOn() const { return SessionMode == 1 ? Free.bDamage : Campaign.bDroneDamage; }
	bool StartCampaign(const FMelCampaign& C, FString& OutError);
	float RoeFactor() const { return Campaign.Roe == 0 ? 0.5f : Campaign.Roe == 2 ? 2.f : 1.f; }
	// Cartella del profilo attivo (o di un altro per nome).
	FString Dir() const { return DirOf(Current.Name); }
	static FString Root();
	static FString DirOf(const FString& Name);
	// Nomi accettati: da 1 a 24 caratteri fra lettere, cifre, spazio, trattino e trattino basso; non comincia con «_».
	static bool ValidName(const FString& Name);

	TArray<FMelProfile> List() const;
	bool Exists(const FString& Name) const;
	// Ogni operazione dice perché non è riuscita. Il profilo attivo non si rinomina né si cestina.
	bool Create(const FMelProfile& P, FString& OutError);
	bool Copy(const FString& From, const FString& To, FString& OutError);
	bool RenameProfile(const FString& From, const FString& To, FString& OutError);
	// Non cancella: sposta la cartella in Saved/Profili/_cestino con data e ora, da dove si può riprendere a mano.
	bool Trash(const FString& Name, FString& OutError);
	// Sceglie il profilo per la prossima partita (scritto in attivo.txt); quello in uso cambia al riavvio.
	bool SetNext(const FString& Name, FString& OutError);
	bool SaveCard(const FMelProfile& P) const;

private:
	FMelProfile Current;
	bool bTrial = false;
	void LoadSettings();
	void LoadCampaign();
	bool SaveCampaign() const;
	bool SaveSettings() const;
	static bool LoadCard(const FString& Name, FMelProfile& Out);
	static FString Now();
};
