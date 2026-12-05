#include "MelProfileSubsystem.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "GameFramework/GameUserSettings.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

DEFINE_LOG_CATEGORY_STATIC(LogMelProfile, Display, All);

FString UMelProfileSubsystem::Root() { return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Profili")); }
FString UMelProfileSubsystem::DirOf(const FString& Name) { return FPaths::Combine(Root(), Name); }
FString UMelProfileSubsystem::Now() { return FDateTime::Now().ToString(TEXT("%Y-%m-%d %H:%M")); }

bool UMelProfileSubsystem::ValidName(const FString& Name)
{
	if (Name.Len() < 1 || Name.Len() > 24 || Name.StartsWith(TEXT("_")) || Name != Name.TrimStartAndEnd()) return false;
	for (TCHAR C : Name)
		if (!(FChar::IsAlnum(C) || C == TEXT(' ') || C == TEXT('-') || C == TEXT('_'))) return false;
	return true;
}

bool UMelProfileSubsystem::LoadCard(const FString& Name, FMelProfile& Out)
{
	Out = FMelProfile();
	Out.Name = Out.Callsign = Name;
	FString Text;
	TSharedPtr<FJsonObject> J;
	if (!FFileHelper::LoadFileToString(Text, *FPaths::Combine(DirOf(Name), TEXT("profilo.json"))) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), J) || !J) return false;
	J->TryGetStringField(TEXT("nominativo"), Out.Callsign);
	J->TryGetNumberField(TEXT("emblema"), Out.Emblem);
	J->TryGetNumberField(TEXT("modo_stick"), Out.StickMode);
	J->TryGetStringField(TEXT("unita"), Out.Units);
	J->TryGetNumberField(TEXT("aiuti"), Out.AidLevel);
	J->TryGetStringField(TEXT("creato"), Out.Created);
	J->TryGetStringField(TEXT("ultima_partita"), Out.LastPlayed);
	Out.StickMode = FMath::Clamp(Out.StickMode, 1, 4);
	Out.AidLevel = FMath::Clamp(Out.AidLevel, 0, 2);
	return true;
}

bool UMelProfileSubsystem::SaveCard(const FMelProfile& P) const
{
	TSharedRef<FJsonObject> J = MakeShared<FJsonObject>();
	J->SetNumberField(TEXT("versione"), 1);
	J->SetStringField(TEXT("nome"), P.Name);
	J->SetStringField(TEXT("nominativo"), P.Callsign);
	J->SetNumberField(TEXT("emblema"), P.Emblem);
	J->SetNumberField(TEXT("modo_stick"), P.StickMode);
	J->SetStringField(TEXT("unita"), P.Units);
	J->SetNumberField(TEXT("aiuti"), P.AidLevel);
	J->SetStringField(TEXT("creato"), P.Created);
	J->SetStringField(TEXT("ultima_partita"), P.LastPlayed);
	FString Text;
	const TSharedRef<TJsonWriter<>> Wr = TJsonWriterFactory<>::Create(&Text);
	if (!FJsonSerializer::Serialize(J, Wr)) return false;
	IFileManager::Get().MakeDirectory(*DirOf(P.Name), true);
	return FFileHelper::SaveStringToFile(Text, *FPaths::Combine(DirOf(P.Name), TEXT("profilo.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

bool UMelProfileSubsystem::Exists(const FString& Name) const { return ValidName(Name) && IFileManager::Get().DirectoryExists(*DirOf(Name)); }

TArray<FMelProfile> UMelProfileSubsystem::List() const
{
	TArray<FString> Dirs;
	IFileManager::Get().FindFiles(Dirs, *FPaths::Combine(Root(), TEXT("*")), false, true);
	Dirs.Sort();
	TArray<FMelProfile> Out;
	for (const FString& D : Dirs)
	{
		if (!ValidName(D)) continue;   // il cestino e le cartelle estranee non sono profili
		FMelProfile P;
		LoadCard(D, P);
		Out.Add(MoveTemp(P));
	}
	return Out;
}

bool UMelProfileSubsystem::Create(const FMelProfile& In, FString& OutError)
{
	if (!ValidName(In.Name)) { OutError = TEXT("nome non valido: da 1 a 24 caratteri fra lettere, cifre, spazio e trattino"); return false; }
	if (Exists(In.Name)) { OutError = TEXT("esiste già un profilo con questo nome"); return false; }
	FMelProfile P = In;
	if (P.Callsign.IsEmpty()) P.Callsign = P.Name;
	P.StickMode = FMath::Clamp(P.StickMode, 1, 4);
	P.AidLevel = FMath::Clamp(P.AidLevel, 0, 2);
	P.Created = Now();
	if (!SaveCard(P)) { OutError = TEXT("non riesco a scrivere la cartella del profilo"); return false; }
	return true;
}

bool UMelProfileSubsystem::Copy(const FString& From, const FString& To, FString& OutError)
{
	if (!Exists(From)) { OutError = TEXT("il profilo di partenza non esiste"); return false; }
	if (!ValidName(To)) { OutError = TEXT("nome nuovo non valido"); return false; }
	if (Exists(To)) { OutError = TEXT("esiste già un profilo con il nome nuovo"); return false; }
	if (!FPlatformFileManager::Get().GetPlatformFile().CopyDirectoryTree(*DirOf(To), *DirOf(From), false)) { OutError = TEXT("copia non riuscita"); return false; }
	FMelProfile P;
	LoadCard(To, P);
	if (P.Callsign == From) P.Callsign = To;
	P.Name = To;
	P.Created = Now();
	SaveCard(P);
	return true;
}

bool UMelProfileSubsystem::RenameProfile(const FString& From, const FString& To, FString& OutError)
{
	if (!Exists(From)) { OutError = TEXT("il profilo non esiste"); return false; }
	if (From == Current.Name) { OutError = TEXT("il profilo in uso non si rinomina: scegline un altro e riavvia"); return false; }
	if (!ValidName(To)) { OutError = TEXT("nome nuovo non valido"); return false; }
	if (Exists(To)) { OutError = TEXT("esiste già un profilo con il nome nuovo"); return false; }
	if (!IFileManager::Get().Move(*DirOf(To), *DirOf(From), false)) { OutError = TEXT("spostamento non riuscito"); return false; }
	FMelProfile P;
	LoadCard(To, P);
	if (P.Callsign == From) P.Callsign = To;
	P.Name = To;
	SaveCard(P);
	return true;
}

bool UMelProfileSubsystem::Trash(const FString& Name, FString& OutError)
{
	if (!Exists(Name)) { OutError = TEXT("il profilo non esiste"); return false; }
	if (Name == Current.Name) { OutError = TEXT("il profilo in uso non si cestina: scegline un altro e riavvia"); return false; }
	const FString Bin = FPaths::Combine(Root(), TEXT("_cestino"));
	IFileManager::Get().MakeDirectory(*Bin, true);
	const FString To = FPaths::Combine(Bin, FString::Printf(TEXT("%s %s"), *Name, *FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S"))));
	if (!IFileManager::Get().Move(*To, *DirOf(Name), false)) { OutError = TEXT("spostamento nel cestino non riuscito"); return false; }
	return true;
}

bool UMelProfileSubsystem::SetNext(const FString& Name, FString& OutError)
{
	if (!Exists(Name)) { OutError = TEXT("il profilo non esiste"); return false; }
	return FFileHelper::SaveStringToFile(Name, *FPaths::Combine(Root(), TEXT("attivo.txt")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

void UMelProfileSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	const TCHAR* Cmd = FCommandLine::Get();
	// Operazioni da riga di comando, finché non c'è il menu (e per le prove): -MelProfiloCrea=<nome>,
	// -MelProfiloCopia=<da>:<a>, -MelProfiloRinomina=<da>:<a>, -MelProfiloCestina=<nome>, -MelProfiloScegli=<nome>
	// (per le prossime partite), -MelProfiloElenca. -MelProfilo=<nome> vale solo per questa partita.
	// Profilo di questa partita: quello chiesto, altrimenti quello scelto l'ultima volta, altrimenti «Operatore».
	FString Name;
	if (!FParse::Value(Cmd, TEXT("MelProfilo="), Name))
	{
		FFileHelper::LoadFileToString(Name, *FPaths::Combine(Root(), TEXT("attivo.txt")));
		Name = Name.TrimStartAndEnd();
	}
	if (!ValidName(Name)) Name = TEXT("Operatore");
	const bool bHad = LoadCard(Name, Current);
	Current.Name = Name;
	// Le prove con un mondo nuovo non lasciano tracce: nemmeno la scheda del profilo.
	int32 Ii = 0;
	float Ff = 0.f;
	bTrial = FParse::Param(Cmd, TEXT("MelMondoNuovo")) || FParse::Value(Cmd, TEXT("MelSeme="), Ii) || FParse::Value(Cmd, TEXT("MelGiorni="), Ff) || FParse::Value(Cmd, TEXT("MelOra="), Ff);
	if (!bTrial)
	{
		if (!bHad) Current.Created = Now();
		Current.LastPlayed = Now();
		SaveCard(Current);
		// I salvataggi fatti prima dei profili stavano in Saved/Mondo: il primo profilo che parte li prende con sé.
		const FString Old = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Mondo"));
		if (!bHad && IFileManager::Get().FileExists(*FPaths::Combine(Old, TEXT("mondo.sav"))) && !IFileManager::Get().FileExists(*FPaths::Combine(Dir(), TEXT("mondo.sav"))))
		{
			int32 Moved = 0;
			for (const TCHAR* F : {TEXT("mondo.sav"), TEXT("mondo.sav.1"), TEXT("mondo.sav.2"), TEXT("mondo.sav.3"), TEXT("missioni.sav"), TEXT("danni.sav")})
				if (IFileManager::Get().FileExists(*FPaths::Combine(Old, F)) && IFileManager::Get().Move(*FPaths::Combine(Dir(), F), *FPaths::Combine(Old, F), false)) ++Moved;
			UE_LOG(LogMelProfile, Display, TEXT("Melchior: profili: %d file di salvataggio portati da Saved/Mondo nel profilo «%s»"), Moved, *Name);
		}
	}
	// Le operazioni chieste vengono dopo la scelta del profilo: quello in uso è protetto.
	auto Report = [](const TCHAR* What, const FString& Arg, bool bOk, const FString& Err) {
		UE_LOG(LogMelProfile, Display, TEXT("Melchior: profili: %s «%s»: %s"), What, *Arg, bOk ? TEXT("fatto") : *FString::Printf(TEXT("NON fatto, %s"), *Err));
	};
	FString Arg, Err, A, B;
	if (FParse::Value(Cmd, TEXT("MelProfiloCrea="), Arg)) { FMelProfile P; P.Name = Arg; Report(TEXT("crea"), Arg, Create(P, Err), Err); }
	if (FParse::Value(Cmd, TEXT("MelProfiloCopia="), Arg) && Arg.Split(TEXT(":"), &A, &B)) Report(TEXT("copia"), Arg, Copy(A, B, Err), Err);
	if (FParse::Value(Cmd, TEXT("MelProfiloRinomina="), Arg) && Arg.Split(TEXT(":"), &A, &B)) Report(TEXT("rinomina"), Arg, RenameProfile(A, B, Err), Err);
	if (FParse::Value(Cmd, TEXT("MelProfiloCestina="), Arg)) Report(TEXT("cestina"), Arg, Trash(Arg, Err), Err);
	if (FParse::Value(Cmd, TEXT("MelProfiloScegli="), Arg)) Report(TEXT("scegli"), Arg, SetNext(Arg, Err), Err);

	LoadSettings();
	LoadCampaign();
	{
		// -MelImposta=<voce>:<valore> (volume, modo_stick, campo_visivo, qualita): cambia un'impostazione del profilo, per le prove.
		FString Set, Key, Val;
		if (FParse::Value(Cmd, TEXT("MelImposta="), Set) && Set.Split(TEXT(":"), &Key, &Val))
		{
			const int32 V = FCString::Atoi(*Val);
			if (Key == TEXT("volume")) Settings.Volume = FMath::Clamp(V, 0, 150);
			else if (Key == TEXT("modo_stick")) Settings.StickMode = FMath::Clamp(V, 1, 4);
			else if (Key == TEXT("pad_preset")) Settings.ApplyPadPreset(V);
			else if (Key == TEXT("imbardata_max")) { Settings.YawMax = FMath::Clamp(V, 60, 600); Settings.PadPreset = 3; }
			else if (Key == TEXT("campo_visivo")) Settings.Fov = FMath::Clamp(V, 90, 150);
			else if (Key == TEXT("qualita")) Settings.Quality = FMath::Clamp(V, 0, 3);
			else if (Key == TEXT("scala_testi")) Settings.TextScale = FMath::Clamp(V, 100, 150);
			else if (Key == TEXT("lampi_attenuati")) Settings.bSoftFlashes = V != 0;
			SettingsChanged(false);
		}
	}
	if (!bTrial) ApplyGraphics();   // nelle prove la grafica resta quella della riga di comando
	UE_LOG(LogMelProfile, Display, TEXT("Melchior: profilo «%s» (%s, nominativo %s, modo %d degli stick)%s"), *Name, bHad ? TEXT("esistente") : TEXT("nuovo"), *Current.Callsign, Current.StickMode,
		   bTrial ? TEXT("; prova: non si salva") : TEXT(""));
	{
		// -MelNuovaCampagna=<preset 0–2>:<seme>: comincia una campagna nuova per il profilo (prove).
		FString Nc, Pa, Sa, Er;
		if (FParse::Value(Cmd, TEXT("MelNuovaCampagna="), Nc) && Nc.Split(TEXT(":"), &Pa, &Sa))
		{
			FMelCampaign C;
			C.ApplyPreset(FCString::Atoi(*Pa));
			C.Seed = FMath::Clamp(FCString::Atoi(*Sa), 1, 999999);
			if (!StartCampaign(C, Er)) UE_LOG(LogMelProfile, Display, TEXT("Melchior: nuova campagna NON cominciata: %s"), *Er);
		}
	}
	if (FParse::Param(Cmd, TEXT("MelProfiloElenca")))
		for (const FMelProfile& P : List())
			UE_LOG(LogMelProfile, Display, TEXT("Melchior: profili: «%s», nominativo %s, creato %s, ultima partita %s%s"), *P.Name, *P.Callsign, *P.Created, *P.LastPlayed, P.Name == Name ? TEXT("  ← in uso") : TEXT(""));
}

void UMelProfileSubsystem::LoadSettings()
{
	Settings = FMelSettings();
	Settings.StickMode = Current.StickMode;
	FString Text;
	TSharedPtr<FJsonObject> J;
	if (!FFileHelper::LoadFileToString(Text, *FPaths::Combine(Dir(), TEXT("impostazioni.json"))) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), J) || !J) return;
	FMelSettings& S = Settings;
	J->TryGetNumberField(TEXT("volume"), S.Volume);
	J->TryGetBoolField(TEXT("ascolto_realistico"), S.bRealisticAudio);
	J->TryGetNumberField(TEXT("volume_drone"), S.VolDrone);
	J->TryGetNumberField(TEXT("volume_ambiente"), S.VolAmbient);
	J->TryGetNumberField(TEXT("volume_scoppi"), S.VolBlast);
	J->TryGetNumberField(TEXT("volume_avvisi"), S.VolCue);
	J->TryGetBoolField(TEXT("lampi_attenuati"), S.bSoftFlashes);
	J->TryGetNumberField(TEXT("scala_testi"), S.TextScale);
	S.TextScale = FMath::Clamp(S.TextScale, 100, 150);
	for (int32* V : {&S.VolDrone, &S.VolAmbient, &S.VolBlast, &S.VolCue}) *V = FMath::Clamp(*V, 0, 150);
	J->TryGetNumberField(TEXT("modo_stick"), S.StickMode);
	J->TryGetNumberField(TEXT("zona_morta"), S.Deadzone);
	J->TryGetNumberField(TEXT("expo"), S.Expo);
	J->TryGetNumberField(TEXT("pad_preset"), S.PadPreset);
	J->TryGetNumberField(TEXT("imbardata_max"), S.YawMax);
	J->TryGetNumberField(TEXT("rollio_beccheggio_max"), S.RollPitchMax);
	J->TryGetNumberField(TEXT("ratei_al_centro"), S.CenterPct);
	J->TryGetNumberField(TEXT("curva_ratei"), S.RateExpo);
	J->TryGetNumberField(TEXT("inclinazione_max"), S.AngleLimit);
	J->TryGetNumberField(TEXT("velocita_posizione"), S.PosSpeed);
	J->TryGetNumberField(TEXT("curva_gas"), S.ThrottleExpo);
	J->TryGetNumberField(TEXT("smorzamento_levette"), S.Smoothing);
	S.PadPreset = FMath::Clamp(S.PadPreset, 0, 3);
	S.YawMax = FMath::Clamp(S.YawMax, 60, 600);
	S.RollPitchMax = FMath::Clamp(S.RollPitchMax, 120, 900);
	S.CenterPct = FMath::Clamp(S.CenterPct, 10, 60);
	S.RateExpo = FMath::Clamp(S.RateExpo, 0, 80);
	S.AngleLimit = FMath::Clamp(S.AngleLimit, 15, 60);
	S.PosSpeed = FMath::Clamp(S.PosSpeed, 3, 20);
	S.ThrottleExpo = FMath::Clamp(S.ThrottleExpo, 0, 60);
	S.Smoothing = FMath::Clamp(S.Smoothing, 0, 150);
	// Un preset salvato si rilegge dai valori di oggi: se la taratura dei preset cambia, il profilo la segue.
	if (S.PadPreset <= 2) S.ApplyPadPreset(S.PadPreset);
	J->TryGetNumberField(TEXT("campo_visivo"), S.Fov);
	J->TryGetBoolField(TEXT("scossa_telecamera"), S.bCameraShake);
	J->TryGetNumberField(TEXT("qualita"), S.Quality);
	J->TryGetNumberField(TEXT("scala_risoluzione"), S.ResolutionScale);
	J->TryGetBoolField(TEXT("sincronia_verticale"), S.bVSync);
	J->TryGetNumberField(TEXT("limite_fotogrammi"), S.FrameLimit);
	J->TryGetBoolField(TEXT("schermo_intero"), S.bFullscreen);
	S.Volume = FMath::Clamp(S.Volume, 0, 150);
	S.StickMode = FMath::Clamp(S.StickMode, 1, 4);
	S.Deadzone = FMath::Clamp(S.Deadzone, 0, 20);
	S.Expo = FMath::Clamp(S.Expo, 0, 50);
	S.Fov = FMath::Clamp(S.Fov, 90, 150);
	S.Quality = FMath::Clamp(S.Quality, 0, 3);
	S.ResolutionScale = FMath::Clamp(S.ResolutionScale, 50, 100);
	S.FrameLimit = FMath::Clamp(S.FrameLimit, 0, 240);
}

bool UMelProfileSubsystem::SaveSettings() const
{
	if (bTrial) return false;
	const FMelSettings& S = Settings;
	TSharedRef<FJsonObject> J = MakeShared<FJsonObject>();
	J->SetNumberField(TEXT("versione"), 1);
	J->SetNumberField(TEXT("volume"), S.Volume);
	J->SetBoolField(TEXT("ascolto_realistico"), S.bRealisticAudio);
	J->SetNumberField(TEXT("volume_drone"), S.VolDrone);
	J->SetNumberField(TEXT("volume_ambiente"), S.VolAmbient);
	J->SetNumberField(TEXT("volume_scoppi"), S.VolBlast);
	J->SetNumberField(TEXT("volume_avvisi"), S.VolCue);
	J->SetBoolField(TEXT("lampi_attenuati"), S.bSoftFlashes);
	J->SetNumberField(TEXT("scala_testi"), S.TextScale);
	J->SetNumberField(TEXT("modo_stick"), S.StickMode);
	J->SetNumberField(TEXT("zona_morta"), S.Deadzone);
	J->SetNumberField(TEXT("expo"), S.Expo);
	J->SetNumberField(TEXT("pad_preset"), S.PadPreset);
	J->SetNumberField(TEXT("imbardata_max"), S.YawMax);
	J->SetNumberField(TEXT("rollio_beccheggio_max"), S.RollPitchMax);
	J->SetNumberField(TEXT("ratei_al_centro"), S.CenterPct);
	J->SetNumberField(TEXT("curva_ratei"), S.RateExpo);
	J->SetNumberField(TEXT("inclinazione_max"), S.AngleLimit);
	J->SetNumberField(TEXT("velocita_posizione"), S.PosSpeed);
	J->SetNumberField(TEXT("curva_gas"), S.ThrottleExpo);
	J->SetNumberField(TEXT("smorzamento_levette"), S.Smoothing);
	J->SetNumberField(TEXT("campo_visivo"), S.Fov);
	J->SetBoolField(TEXT("scossa_telecamera"), S.bCameraShake);
	J->SetNumberField(TEXT("qualita"), S.Quality);
	J->SetNumberField(TEXT("scala_risoluzione"), S.ResolutionScale);
	J->SetBoolField(TEXT("sincronia_verticale"), S.bVSync);
	J->SetNumberField(TEXT("limite_fotogrammi"), S.FrameLimit);
	J->SetBoolField(TEXT("schermo_intero"), S.bFullscreen);
	FString Text;
	const TSharedRef<TJsonWriter<>> Wr = TJsonWriterFactory<>::Create(&Text);
	if (!FJsonSerializer::Serialize(J, Wr)) return false;
	IFileManager::Get().MakeDirectory(*Dir(), true);
	return FFileHelper::SaveStringToFile(Text, *FPaths::Combine(Dir(), TEXT("impostazioni.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

void UMelProfileSubsystem::SettingsChanged(bool bGraphics)
{
	++SettingsRevision;
	if (Current.StickMode != Settings.StickMode) { Current.StickMode = Settings.StickMode; if (!bTrial) SaveCard(Current); }
	SaveSettings();
	if (bGraphics) ApplyGraphics();
}

void UMelProfileSubsystem::ApplyGraphics() const
{
	UGameUserSettings* Gs = GEngine ? GEngine->GetGameUserSettings() : nullptr;
	if (!Gs) return;
	Gs->SetOverallScalabilityLevel(Settings.Quality);
	Gs->SetResolutionScaleValueEx(static_cast<float>(Settings.ResolutionScale));
	Gs->SetVSyncEnabled(Settings.bVSync);
	Gs->SetFrameRateLimit(static_cast<float>(Settings.FrameLimit));
	Gs->SetFullscreenMode(Settings.bFullscreen ? EWindowMode::WindowedFullscreen : EWindowMode::Windowed);
	Gs->ApplySettings(false);
	UE_LOG(LogMelProfile, Display, TEXT("Melchior: grafica: qualità %d, risoluzione %d %%, sincronia verticale %s, limite %d, %s"), Settings.Quality, Settings.ResolutionScale, Settings.bVSync ? TEXT("sì") : TEXT("no"),
		   Settings.FrameLimit, Settings.bFullscreen ? TEXT("schermo intero") : TEXT("finestra"));
}

void FMelCampaign::ApplyPreset(int32 P)
{
	Preset = FMath::Clamp(P, 0, 3);
	if (Preset == 0) { TimeScale = 1; bDroneDamage = false; bSafeDistance = true; Roe = 0; }
	else if (Preset == 1) { TimeScale = 1; bDroneDamage = true; bSafeDistance = true; Roe = 1; }
	else if (Preset == 2) { TimeScale = 1; bDroneDamage = true; bSafeDistance = true; Roe = 2; }
}

void UMelProfileSubsystem::LoadCampaign()
{
	Campaign = FMelCampaign();
	FString Text;
	TSharedPtr<FJsonObject> J;
	if (!FFileHelper::LoadFileToString(Text, *FPaths::Combine(Dir(), TEXT("campagna.json"))) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), J) || !J) return;
	FMelCampaign& C = Campaign;
	J->TryGetNumberField(TEXT("preset"), C.Preset);
	J->TryGetNumberField(TEXT("seme"), C.Seed);
	J->TryGetNumberField(TEXT("scala_tempo"), C.TimeScale);
	J->TryGetBoolField(TEXT("danni_drone"), C.bDroneDamage);
	J->TryGetBoolField(TEXT("sicura_distanza"), C.bSafeDistance);
	J->TryGetNumberField(TEXT("regole_ingaggio"), C.Roe);
	J->TryGetStringField(TEXT("iniziata"), C.Started);
	C.Preset = FMath::Clamp(C.Preset, 0, 3);
	C.Seed = FMath::Clamp(C.Seed, 1, 999999);
	C.TimeScale = FMath::Clamp(C.TimeScale, 1, 60);
	C.Roe = FMath::Clamp(C.Roe, 0, 2);
}

bool UMelProfileSubsystem::SaveCampaign() const
{
	const FMelCampaign& C = Campaign;
	TSharedRef<FJsonObject> J = MakeShared<FJsonObject>();
	J->SetNumberField(TEXT("versione"), 1);
	J->SetNumberField(TEXT("preset"), C.Preset);
	J->SetNumberField(TEXT("seme"), C.Seed);
	J->SetNumberField(TEXT("scala_tempo"), C.TimeScale);
	J->SetBoolField(TEXT("danni_drone"), C.bDroneDamage);
	J->SetBoolField(TEXT("sicura_distanza"), C.bSafeDistance);
	J->SetNumberField(TEXT("regole_ingaggio"), C.Roe);
	J->SetStringField(TEXT("iniziata"), C.Started);
	FString Text;
	const TSharedRef<TJsonWriter<>> Wr = TJsonWriterFactory<>::Create(&Text);
	if (!FJsonSerializer::Serialize(J, Wr)) return false;
	IFileManager::Get().MakeDirectory(*Dir(), true);
	return FFileHelper::SaveStringToFile(Text, *FPaths::Combine(Dir(), TEXT("campagna.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

bool UMelProfileSubsystem::StartCampaign(const FMelCampaign& C, FString& OutError)
{
	if (bTrial) { OutError = TEXT("questa è una prova: le campagne non si salvano"); return false; }
	// I salvataggi della campagna precedente si mettono da parte, non si cancellano.
	IFileManager& Fm = IFileManager::Get();
	if (Fm.FileExists(*FPaths::Combine(Dir(), TEXT("mondo.sav"))))
	{
		const FString Old = FPaths::Combine(Dir(), TEXT("campagne_precedenti"), FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S")));
		Fm.MakeDirectory(*Old, true);
		for (const TCHAR* F : {TEXT("mondo.sav"), TEXT("mondo.sav.1"), TEXT("mondo.sav.2"), TEXT("mondo.sav.3"), TEXT("missioni.sav"), TEXT("danni.sav"), TEXT("campagna.json")})
			if (Fm.FileExists(*FPaths::Combine(Dir(), F)) && !Fm.Move(*FPaths::Combine(Old, F), *FPaths::Combine(Dir(), F), false)) { OutError = FString::Printf(TEXT("non riesco a mettere da parte %s"), F); return false; }
	}
	Campaign = C;
	Campaign.Started = Now();
	if (!SaveCampaign()) { OutError = TEXT("non riesco a scrivere le regolazioni"); return false; }
	UE_LOG(LogMelProfile, Display, TEXT("Melchior: nuova campagna per «%s»: preset %d, seme %d, tempo ×%d, danni del drone %s, sicura di distanza %s, regole d'ingaggio %d"), *Current.Name, Campaign.Preset, Campaign.Seed,
		   Campaign.TimeScale, Campaign.bDroneDamage ? TEXT("sì") : TEXT("no"), Campaign.bSafeDistance ? TEXT("sì") : TEXT("no"), Campaign.Roe);
	return true;
}
