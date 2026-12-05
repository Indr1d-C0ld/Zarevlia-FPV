#include "MelHUD.h"
#include "MelStatsSubsystem.h"
#include "InputKeyEventArgs.h"
#include "UnrealClient.h"
#include "Kismet/GameplayStatics.h"
#include "MelProfileSubsystem.h"
#include "Engine/GameInstance.h"
#include "mel/world/missions.hpp"
#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Texture2D.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Texture2D.h"
#include "GameFramework/PlayerController.h"
#include "MelDronePawn.h"
#include "MelWorldSubsystem.h"
#include "Misc/CommandLine.h"

namespace { bool ClipSegment(FVector2D& A, FVector2D& B, float X0, float Y0, float X1, float Y1); }   // definita più sotto, con la carta
#include "Misc/Parse.h"
#include "mel/world/world.hpp"

void AMelHUD::DrawHUD()
{
	Super::DrawHUD();
	if (!Canvas || !GEngine) return;
	static const bool bHidden = FParse::Param(FCommandLine::Get(), TEXT("MelSenzaHud"));
	if (bHidden) return;
	if (PlayerOwner && PlayerOwner->WasInputKeyJustPressed(EKeys::G)) bShowPanel = !bShowPanel;
	// Schermata dei comandi: H sulla tastiera (dal pad ci si arriva dal menu di pausa). -MelComandi la apre all'avvio.
	static bool bHelpAtStart = FParse::Param(FCommandLine::Get(), TEXT("MelComandi"));
	if (bHelpAtStart) { bShowHelp = true; bHelpAtStart = false; }
	if (PlayerOwner && PlayerOwner->WasInputKeyJustPressed(EKeys::H)) bShowHelp = !bShowHelp;
	// -MelTasti=<elenco>: preme da solo una sequenza di tasti, uno ogni 0,35 s dopo 3 s (prove dei menu senza mani).
	// Nomi separati da virgole: i nomi dei tasti di Unreal (Down, Enter, Escape, N, Delete, Tab, Gamepad_Special_Right…);
	// «Wait» aspetta un passo; «Foto» scrive un'immagine numerata in Saved/Immagini/tasti_N.png; «Tasto*secondi» tiene
	// premuto (per esempio Space*1.5, o S*3 insieme a un altro: i tasti tenuti restano giù mentre la sequenza prosegue).
	{
		static TArray<FString> Keys;
		static bool bKeysInit = false;
		static double KeyClock = -3.0;
		static int32 KeyIndex = 0, Shots = 0;
		static FKey Held;
		static TArray<TPair<FKey, double>> Long;   // tasti tenuti premuti e quando rilasciarli
		static double KeyTime = 0.0;
		if (!bKeysInit)
		{
			bKeysInit = true;
			FString List;
			if (FParse::Value(FCommandLine::Get(), TEXT("MelTasti="), List, false)) List.ParseIntoArray(Keys, TEXT(","), true);
		}
		if (Keys.Num() > 0 && PlayerOwner)
		{
			KeyTime += RenderDelta;
			for (int32 i = Long.Num() - 1; i >= 0; --i)
				if (KeyTime >= Long[i].Value)
				{
					PlayerOwner->InputKey(FInputKeyEventArgs(nullptr, FInputDeviceId::CreateFromInternalId(0), Long[i].Key, IE_Released, 0.f, false, FPlatformTime::Cycles64()));
					Long.RemoveAt(i);
				}
			if (Held.IsValid()) { PlayerOwner->InputKey(FInputKeyEventArgs(nullptr, FInputDeviceId::CreateFromInternalId(0), Held, IE_Released, 0.f, false, FPlatformTime::Cycles64())); Held = FKey(); }
			KeyClock += RenderDelta;
			if (KeyClock >= 0.35 && KeyIndex < Keys.Num())
			{
				KeyClock = 0.0;
				FString Name = Keys[KeyIndex++].TrimStartAndEnd(), HoldText;
				double HoldS = 0.0;
				if (Name.Split(TEXT("*"), &Name, &HoldText)) HoldS = FCString::Atod(*HoldText);
				if (Name == TEXT("Foto"))
				{
					FScreenshotRequest::RequestScreenshot(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Immagini"), FString::Printf(TEXT("tasti_%d.png"), ++Shots)), true, false);
					UE_LOG(LogTemp, Display, TEXT("Melchior: tasti di prova: foto %d (schermata %d, voce %d)"), Shots, MenuScreen, MenuSel);
				}
				else if (Name == TEXT("Wait"))
				{
					// Durante le attese il registro dice quali tasti tenuti risultano davvero premuti al gioco.
					for (const auto& L : Long) UE_LOG(LogTemp, Display, TEXT("Melchior: tasti di prova: %s tenuto, il gioco lo vede %s"), *L.Key.ToString(), PlayerOwner->IsInputKeyDown(L.Key) ? TEXT("premuto") : TEXT("NON premuto"));
				}
				else
				{
					const FKey Key(*Name);
					if (Key.IsValid())
					{
						PlayerOwner->InputKey(FInputKeyEventArgs(nullptr, FInputDeviceId::CreateFromInternalId(0), Key, IE_Pressed, 1.f, false, FPlatformTime::Cycles64()));
						if (HoldS > 0.0) Long.Emplace(Key, KeyTime + HoldS);
						else Held = Key;
						UE_LOG(LogTemp, Display, TEXT("Melchior: tasti di prova: %s (schermata %d, voce %d)"), *Name, MenuScreen, MenuSel);
					}
					else UE_LOG(LogTemp, Warning, TEXT("Melchior: tasti di prova: «%s» non è un tasto"), *Name);
				}
				if (KeyIndex == Keys.Num()) UE_LOG(LogTemp, Display, TEXT("Melchior: tasti di prova: sequenza finita (schermata %d)"), MenuScreen);
			}
		}
	}
	// Menu di gioco: all'avvio (se non è una prova da riga di comando) e con Esc in volo. Mentre è aperto disegna solo lui.
	if (!bMenuStarted)
	{
		bMenuStarted = true;
		const FString Cl = FCommandLine::Get();
		FString Which;
		const bool bAsk = FParse::Value(*Cl, TEXT("MelMenu="), Which) || FParse::Param(*Cl, TEXT("MelMenu"));
		// Senza opzioni di prova si parte dal menu; -MelProfilo e -MelVolume non contano come prove.
		bool bTrial = false;
		TArray<FString> Tokens;
		Cl.ParseIntoArrayWS(Tokens);
		for (const FString& T : Tokens)
			if (T.StartsWith(TEXT("-Mel")) && !T.StartsWith(TEXT("-MelProfilo")) && !T.StartsWith(TEXT("-MelVolume")) && !T.StartsWith(TEXT("-MelMenu")) && !T.StartsWith(TEXT("-MelScreenshot")) && !T.StartsWith(TEXT("-MelTasti"))) bTrial = true;
		// Dopo un ricaricamento chiesto dal menu (nuova campagna, volo libero, ritorno alla campagna) si va dritti in volo.
		UMelProfileSubsystem* Once = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMelProfileSubsystem>() : nullptr;
		const bool bSkip = Once && Once->bSkipMenuOnce;
		if (Once) Once->bSkipMenuOnce = false;
		if (bSkip) { /* niente menu */ }
		else if (bAsk || !bTrial)
			OpenMenu(Which.StartsWith(TEXT("pro")) ? 3 : Which.StartsWith(TEXT("sta")) ? 4 : Which.StartsWith(TEXT("ach")) ? 5 : Which.StartsWith(TEXT("pau")) ? 2 : Which.StartsWith(TEXT("imp")) ? 7 : Which.StartsWith(TEXT("cam")) ? 8 : Which.StartsWith(TEXT("glo")) ? 9 : Which.StartsWith(TEXT("sor")) ? 10 : Which.StartsWith(TEXT("lib")) ? 11 : 1);
		// -MelMenuAmbito=<0–4>: la schermata delle statistiche si apre su quell'ambito (prove).
		FParse::Value(*Cl, TEXT("MelMenuAmbito="), MenuEdit);
	}
	// -MelRicaricaDopo=<s>: dopo s secondi fa ciò che fa «Decolla» nella schermata del volo libero (notte, carica
	// d'urto): cambia sessione e ricarica il livello. Una volta sola (prove del ricaricamento).
	{
		static float ReloadAfter = -1.f;
		static const bool bReload = FParse::Value(FCommandLine::Get(), TEXT("MelRicaricaDopo="), ReloadAfter);
		static double ReloadClock = 0.0;
		if (bReload && ReloadAfter >= 0.f && (ReloadClock += RenderDelta) >= ReloadAfter)
			if (UMelProfileSubsystem* Pr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMelProfileSubsystem>() : nullptr)
			{
				ReloadAfter = -1.f;
				Pr->Free.Hour = 3;
				Pr->Free.Load = 2;
				Pr->SessionMode = 1;
				Pr->bSkipMenuOnce = true;
				UE_LOG(LogTemp, Display, TEXT("Melchior: prova del ricaricamento: si passa al volo libero"));
				UGameplayStatics::OpenLevel(this, FName(*UGameplayStatics::GetCurrentLevelName(this)));
				return;
			}
	}
	// -MelMenuDopo=<s>: apre «Ultima sortita» dopo s secondi (prove del riepilogo).
	{
		static float MenuAfter = -1.f;
		static const bool bMenuAfter = FParse::Value(FCommandLine::Get(), TEXT("MelMenuDopo="), MenuAfter);
		static double MenuAfterClock = 0.0;
		if (bMenuAfter && MenuAfter >= 0.f && (MenuAfterClock += RenderDelta) >= MenuAfter) { MenuAfter = -1.f; int32 Scr = 10; FParse::Value(FCommandLine::Get(), TEXT("MelMenuDopoSchermata="), Scr); OpenMenu(Scr); MenuBack = 2; }
	}
	// Menu di pausa: Esc, oppure Start da solo sul pad. Back + Start tenuti resta la spoletta: il menu si apre al
	// rilascio di Start, e solo se la pressione è stata breve e Back non era premuto in quel mentre.
	bool bStartTap = false;
	if (PlayerOwner)
	{
		static double StartDownAt = -1.0;
		static bool bStartWithBack = false;
		const double NowS = FPlatformTime::Seconds();
		if (PlayerOwner->WasInputKeyJustPressed(EKeys::Gamepad_Special_Right)) { StartDownAt = NowS; bStartWithBack = false; }
		if (StartDownAt >= 0.0 && PlayerOwner->IsInputKeyDown(EKeys::Gamepad_Special_Left)) bStartWithBack = true;
		if (PlayerOwner->WasInputKeyJustReleased(EKeys::Gamepad_Special_Right))
		{
			bStartTap = StartDownAt >= 0.0 && !bStartWithBack && NowS - StartDownAt < 0.4;
			StartDownAt = -1.0;
		}
	}
	// (Si esce subito: lo stesso Esc, in questo fotogramma, per il menu vorrebbe dire «indietro» e lo richiuderebbe.)
	if (MenuScreen == 0 && PlayerOwner && (PlayerOwner->WasInputKeyJustPressed(EKeys::Escape) || bStartTap) && !bShowHelp) { OpenMenu(2); return; }
	else if (MenuScreen == 2 && bStartTap) { OpenMenu(0); return; }   // Start di nuovo: si riprende il volo
	if (MenuScreen == 6) { DrawHelp(); if (PlayerOwner && (PlayerOwner->WasInputKeyJustPressed(EKeys::Escape) || PlayerOwner->WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Right))) MenuScreen = MenuBack; return; }
	if (MenuScreen != 0) { DrawMenu(); return; }
	// Schermata di caricamento (piano M1): finché il terreno sotto il punto di partenza non c'è, lo stato del mondo in
	// cui si sta per entrare. -MelCaricamento=<s> la tiene a schermo per s secondi (prove).
	{
		static float HoldLoading = 0.f;
		static const bool bHold = FParse::Value(FCommandLine::Get(), TEXT("MelCaricamento="), HoldLoading);
		static double LoadClock = 0.0;
		LoadClock += RenderDelta;
		const AMelDronePawn* Lp = Cast<AMelDronePawn>(GetOwningPawn());
		if (Lp && (Lp->GetGcs().bLoading || (bHold && LoadClock < HoldLoading)))
		{
			const UMelProfileSubsystem* Pr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMelProfileSubsystem>() : nullptr;
			const UMelStatsSubsystem* St = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMelStatsSubsystem>() : nullptr;
			const UMelWorldSubsystem* Mw = GetWorld() ? GetWorld()->GetSubsystem<UMelWorldSubsystem>() : nullptr;
			const float W = Canvas->ClipX, H = Canvas->ClipY, S = FMath::Max(H / 1080.f, 0.6f) * (Pr ? Pr->Settings.TextScale / 100.f : 1.f), X0 = W * 0.09f;
			UFont* F = GEngine->GetMediumFont();
			const FLinearColor Gold(1.f, 0.8f, 0.35f), Txt(0.9f, 0.92f, 0.95f), Dim(0.6f, 0.63f, 0.68f);
			DrawRect(FLinearColor(0.015f, 0.02f, 0.03f, 1.f), 0.f, 0.f, W, H);
			DrawText(TEXT("ZAREVLIA FPV"), Gold, X0, H * 0.07f, GEngine->GetLargeFont(), S * 2.6f);
			float Y = H * 0.26f;
			auto Line = [&](const FString& K, const FString& V) { DrawText(K, Dim, X0, Y, F, S * 1.2f); DrawText(V, Txt, X0 + W * 0.16f, Y, F, S * 1.2f); Y += 34.f * S; };
			if (Pr)
			{
				Line(TEXT("Profilo"), St ? FString::Printf(TEXT("%s   ·   %s   ·   %d punti"), *Pr->Active().Name, *St->RankName(), St->Points()) : Pr->Active().Name);
				static const TCHAR* Presets[] = {TEXT("addestramento"), TEXT("normale"), TEXT("realistico"), TEXT("personalizzato")};
				Line(TEXT("Sessione"), Pr->SessionMode == 1 ? FString(Pr->Free.bCourse ? TEXT("volo libero, con il percorso a porte") : TEXT("volo libero: la campagna non viene toccata"))
											   : Pr->IsTrial() ? FString(TEXT("prova: nulla viene salvato"))
											   : FString::Printf(TEXT("campagna %s, seme %d%s"), Presets[FMath::Clamp(Pr->Campaign.Preset, 0, 3)], Pr->Campaign.Seed, Pr->Campaign.Started.IsEmpty() ? TEXT("") : *FString::Printf(TEXT(", cominciata il %s"), *Pr->Campaign.Started)));
			}
			if (Mw)
			{
				Line(TEXT("Il mondo"), Mw->GetWorldLine());
				for (const auto& R : Mw->GlobalRows())
					if (R.Key.StartsWith(TEXT("Convogli")) || R.Key.StartsWith(TEXT("Formazioni")) || R.Key.StartsWith(TEXT("Spostamento"))) Line(R.Key, R.Value);
			}
			const int32 Dots = static_cast<int32>(LoadClock * 2.0) % 4;
			DrawText(FString(TEXT("Caricamento del terreno")) + FString::ChrN(Dots, TEXT('.')), Gold, X0, H * 0.84f, F, S * 1.4f);
			DrawText(TEXT("Esc o Start in volo aprono il menu di pausa; i comandi sono lì, o con H."), Dim, X0, H * 0.90f, F, S * 1.1f);
			return;
		}
	}
	if (bShowHelp) { DrawHelp(); return; }
	// Drone impiegato in un attacco: il video non c'è più. Lo schermo nero va sotto a tutto il resto (riquadro del colpo compreso).
	if (const AMelDronePawn* Spent = Cast<AMelDronePawn>(GetOwningPawn()))
		if (Spent->GetGcs().bExpended) DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.94f), 0.f, 0.f, Canvas->SizeX, Canvas->SizeY);
	// Achievements e gradi: avviso in alto a destra, uno alla volta, per sei secondi (fuori dalla finzione, design/05 §2).
	if (UMelStatsSubsystem* Stats = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMelStatsSubsystem>() : nullptr)
	{
		for (FMelStatsNotice& N : Stats->TakeNotices()) StatNotices.Add(MoveTemp(N));
		// Sortita conclusa: un avviso rimanda al riepilogo nel menu di pausa.
		if (Stats->SortieCount() != SortiesSeen)
		{
			if (SortiesSeen >= 0)
			{
				FMelStatsNotice N;
				N.bRank = true;   // stessa forma dell'avviso di grado, senza punti
				N.Title = TEXT("SORTITA CONCLUSA");
				N.Detail = TEXT("Il riepilogo è nel menu di pausa (Esc o Start): «Ultima sortita».");
				StatNotices.Add(MoveTemp(N));
			}
			SortiesSeen = Stats->SortieCount();
		}
		if (StatNotices.Num() > 0)
		{
			StatNoticeS += RenderDelta;
			const FMelStatsNotice& N = StatNotices[0];
			UFont* F = GEngine->GetMediumFont();
			const UMelProfileSubsystem* Tp = GetGameInstance()->GetSubsystem<UMelProfileSubsystem>();
			const float Sc = FMath::Max(Canvas->SizeY / 1080.f, 0.6f) * 1.25f * (Tp ? Tp->Settings.TextScale / 100.f : 1.f);
			const FString L1 = N.bRank ? (N.Title == TEXT("SORTITA CONCLUSA") ? N.Title : FString::Printf(TEXT("GRADO RAGGIUNTO  ·  %s"), *N.Title)) : FString::Printf(TEXT("ACHIEVEMENT  ·  %s   +%d"), *N.Title, N.Points);
			float W1 = 0.f, H1 = 0.f, W2 = 0.f, H2 = 0.f;
			GetTextSize(L1, W1, H1, F, Sc);
			if (!N.Detail.IsEmpty()) GetTextSize(N.Detail, W2, H2, F, Sc * 0.8f);
			const float Bw = FMath::Max(W1, W2) + 28.f, Bx = Canvas->SizeX - Bw - 24.f, By = Canvas->SizeY * 0.06f;
			const float Fade = FMath::Clamp(FMath::Min(StatNoticeS / 0.3f, (6.f - StatNoticeS) / 0.5f), 0.f, 1.f);
			DrawRect(FLinearColor(0.02f, 0.03f, 0.04f, 0.88f * Fade), Bx, By, Bw, H1 + H2 + 18.f);
			DrawRect(FLinearColor(1.f, 0.78f, 0.3f, Fade), Bx, By, 4.f, H1 + H2 + 18.f);
			DrawText(L1, FLinearColor(1.f, 0.85f, 0.45f, Fade), Bx + 16.f, By + 6.f, F, Sc);
			if (!N.Detail.IsEmpty()) DrawText(N.Detail, FLinearColor(0.85f, 0.87f, 0.9f, Fade), Bx + 16.f, By + 10.f + H1, F, Sc * 0.8f);
			if (StatNoticeS >= 6.f) { StatNotices.RemoveAt(0); StatNoticeS = 0.f; }
		}
	}
	// Missioni: J apre e chiude il briefing (o il debriefing dell'ultima conclusa); il debriefing si apre da solo
	// quando una missione finisce. -MelBriefing apre la schermata all'avvio.
	if (const AMelDronePawn* MPawn = Cast<AMelDronePawn>(GetOwningPawn()))
		if (UMelWorldSubsystem* MWorld = GetWorld() ? GetWorld()->GetSubsystem<UMelWorldSubsystem>() : nullptr)
		{
			static bool bBriefAtStart = FParse::Param(FCommandLine::Get(), TEXT("MelBriefing"));
			if (bBriefAtStart && MWorld->GetMission()) { bShowMission = true; bBriefAtStart = false; }
			// Dal pad: dorsale sinistro tenuto + croce in giù apre e chiude; nella schermata A accetta e B rifiuta (in
			// volo A e B non hanno altra funzione).
			if (PlayerOwner && (PlayerOwner->WasInputKeyJustPressed(EKeys::J) || (PlayerOwner->IsInputKeyDown(EKeys::Gamepad_LeftShoulder) && PlayerOwner->WasInputKeyJustPressed(EKeys::Gamepad_DPad_Down))))
				bShowMission = !bShowMission;
			if (MWorld->GetMissionConcludedAt() > DebriefSeenAt) { DebriefSeenAt = MWorld->GetMissionConcludedAt(); bShowMission = true; }
			if (bShowMission)
			{
				const mel::world::Mission* Cur = MWorld->GetMission();
				// Subito dopo una missione conclusa si vede il suo debriefing, anche se il comando ne ha già proposta un'altra.
				const bool bDebrief = MWorld->GetLastMission() && MWorld->GetLastMission()->debrief.valid && (!Cur || FPlatformTime::Seconds() - DebriefSeenAt < 120.0) && DebriefSeenAt > 0.0;
				if (Cur && !bDebrief)
				{
					if (PlayerOwner && Cur->state == mel::world::MissionState::Proposta)
					{
						if (PlayerOwner->WasInputKeyJustPressed(EKeys::I) || PlayerOwner->WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Bottom)) MWorld->AcceptMission();
						else if (PlayerOwner->WasInputKeyJustPressed(EKeys::U) || PlayerOwner->WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Right)) { MWorld->DeclineMission(); bShowMission = false; }
					}
					if (MWorld->GetMission()) { DrawBriefing(MPawn, MWorld); return; }
				}
				else if (MWorld->GetLastMission() && MWorld->GetLastMission()->debrief.valid) { DrawDebrief(MPawn, MWorld); return; }
				else bShowMission = false;
			}
		}
	const float W = Canvas->ClipX, H = Canvas->ClipY;
	UFont* Font = GEngine->GetMediumFont();
	const FLinearColor White(1.f, 1.f, 1.f, 0.95f), Shadow(0.f, 0.f, 0.f, 0.85f);

	// Stazione di terra aperta: copre il video e l'OSD (il pilota guarda il tablet).
	if (const AMelDronePawn* GcsPawn = Cast<AMelDronePawn>(GetOwningPawn()))
		if (const UMelWorldSubsystem* GcsWorld = GetWorld() ? GetWorld()->GetSubsystem<UMelWorldSubsystem>() : nullptr)
			if (GcsPawn->GetGcs().bOpen && GcsWorld->GetMelWorld())
			{
				DrawGcs(GcsPawn, GcsWorld);
				return;
			}

	// OSD: la griglia di caratteri del visore con il font Melchior (atlante di 16 colonne, celle 12×18), in un'area 4:3
	// centrata. Il video analogico degradato si porta dietro anche l'OSD: tremolio orizzontale delle righe e caratteri
	// che si perdono nella neve.
	if (const AMelDronePawn* Pawn = Cast<AMelDronePawn>(GetOwningPawn()))
	{
		if (!bFontLoaded)
		{
			bFontLoaded = true;
			FontTexture = LoadObject<UTexture2D>(nullptr, TEXT("/Game/HUD/T_OsdFont.T_OsdFont"));
			FontTextureHd = LoadObject<UTexture2D>(nullptr, TEXT("/Game/HUD/T_OsdFontHD.T_OsdFontHD"));
		}
		// La risorsa della texture può non essere ancora pronta nei primi fotogrammi. Il video digitale usa il font in
		// alta definizione (contorni arrotondati), l'analogico quello a pixel del generatore di caratteri.
		UTexture2D* FontPick = Pawn->GetGcs().bDigitalVideo && FontTextureHd ? FontTextureHd.Get() : FontTexture.Get();
		UTexture2D* FontTex = FontPick && FontPick->GetResource() ? FontPick : nullptr;
		const TArray<uint8>& Cells = Pawn->GetOsdCells();
		const int32 Cols = Pawn->GetOsdCols(), Rows = Pawn->GetOsdRowCount();
		if (Cols > 0 && Rows > 0 && Cells.Num() == Cols * Rows)
		{
			// Analogico: quadro 4:3 al centro. Digitale: tutto lo schermo, griglia in alta definizione, e l'OSD non si
			// sporca (lo sovrappongono gli occhiali dopo la decodifica).
			const bool bHd = Pawn->GetGcs().bDigitalVideo;
			const float AreaH = H * 0.94f, AreaW = bHd ? W * 0.96f : FMath::Min(W * 0.96f, AreaH * 4.f / 3.f);
			const float CellW = AreaW / Cols, CellH = AreaH / Rows, X0 = (W - AreaW) * 0.5f, Y0 = (H - AreaH) * 0.5f;
			const float Noise = bHd ? 0.f : FMath::Clamp(Pawn->GetVideoNoise(), 0.f, 1.f);
			const float Time = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
			const int32 Frame = static_cast<int32>(Time * 25.f);   // quadri PAL
			if (bHd)
			{
				// Video digitale degradato, sotto l'OSD (che lo sovrappongono gli occhiali e resta nitido): macroblocchi
				// che cambiano qualche volta al secondo, poi lo schermo nero senza segnale. In basso la riga di stato
				// degli occhiali: flusso e ritardo.
				const FMelGcsData& V = Pawn->GetGcs();
				if (V.bVideoLost)
				{
					DrawRect(FLinearColor(0.f, 0.f, 0.f, 1.f), 0.f, 0.f, W, H);
					const float Sm = FMath::Max(H / 1080.f, 0.6f) * 2.2f;
					float Tw = 0.f, Th = 0.f;
					GetTextSize(TEXT("NESSUN SEGNALE VIDEO"), Tw, Th, Font, Sm);
					DrawText(TEXT("NESSUN SEGNALE VIDEO"), FLinearColor(0.9f, 0.9f, 0.9f), (W - Tw) * 0.5f, H * 0.24f, Font, Sm);
				}
				else if (V.VideoBlocking > 0.05f || V.bVideoFrozen)
				{
					const float B = V.bVideoFrozen ? 1.f : V.VideoBlocking, Bs = H / 18.f;
					const int32 Step = V.bVideoFrozen ? 0 : static_cast<int32>(Time * 6.f), Nx = FMath::CeilToInt(W / Bs), Ny = 18;
					for (int32 by = 0; by < Ny; ++by)
						for (int32 bx = 0; bx < Nx; ++bx)
						{
							const float R = FMath::Frac(FMath::Sin(bx * 12.9898f + by * 78.233f + Step * 37.719f) * 43758.5453f);
							if (R > B * 0.2f) continue;
							const float Gy = 0.18f + 0.35f * FMath::Frac(R * 91.7f);
							DrawRect(FLinearColor(Gy, Gy * 1.05f, Gy * 0.95f, 0.3f + 0.3f * B), bx * Bs, by * Bs, Bs * (R * 7.f < B ? 2.f : 1.f), Bs);
						}
				}
				const float Ss = FMath::Max(H / 1080.f, 0.6f) * 1.1f;
				const FString Status = V.bVideoLost ? FString(TEXT("0.0 Mbps   --- ms")) : V.bVideoFrozen ? FString::Printf(TEXT("0.0 Mbps   %.0f ms   IMMAGINE FERMA"), V.VideoLatencyMs)
																					  : FString::Printf(TEXT("%.1f Mbps   %.0f ms"), V.VideoMbps, V.VideoLatencyMs);
				DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.5f), W * 0.5f - 130.f * Ss, H - 26.f * Ss, 260.f * Ss, 22.f * Ss);
				DrawText(Status, V.bVideoLost || V.bVideoFrozen ? FLinearColor(1.f, 0.3f, 0.25f) : V.VideoBlocking > 0.3f ? FLinearColor(1.f, 0.85f, 0.2f) : FLinearColor(0.85f, 0.9f, 1.f),
						 W * 0.5f - 120.f * Ss, H - 24.f * Ss, Font, Ss);
			}
			if (FontTex)
			{
				const float Du = 1.f / 16.f, Dv = 1.f / 11.f;
				for (int32 y = 0; y < Rows; ++y)
				{
					// Con il segnale debole le righe scivolano di lato, ognuna per conto suo e a ogni quadro.
					const float Jitter = Noise > 0.25f ? CellW * (Noise - 0.25f) * 1.6f * (FMath::Frac(FMath::Sin((y * 12.9898f + Frame * 78.233f)) * 43758.5453f) - 0.5f) : 0.f;
					for (int32 x = 0; x < Cols; ++x)
					{
						const int32 Idx = Cells[y * Cols + x];
						if (Idx == 0) continue;
						// Caratteri persi nella neve, sempre più spesso oltre metà rumore.
						if (Noise > 0.5f && FMath::Frac(FMath::Sin((x * 3.71f + y * 17.3f + Frame * 5.13f)) * 9631.77f) < (Noise - 0.5f) * 1.2f) continue;
						DrawTexture(FontTex, X0 + x * CellW + Jitter, Y0 + y * CellH, CellW, CellH, (Idx % 16) * Du, (Idx / 16) * Dv, Du, Dv,
									FLinearColor(1.f, 1.f, 1.f, 1.f - 0.45f * Noise), BLEND_Translucent);
					}
				}
			}
			else
			{
				// Senza l'atlante (tools/ue/import_osd_font.py non eseguito): caratteri semplici.
				const TArray<FString>& Text = Pawn->GetOsdRows();
				for (int32 y = 0; y < Text.Num(); ++y)
					for (int32 x = 0; x < Text[y].Len(); ++x)
					{
						const TCHAR C = Text[y][x];
						if (C != TEXT(' ')) DrawText(FString(1, &C), White, X0 + x * CellW, Y0 + y * CellH, Font, CellH / 22.f);
					}
			}
		}
	}

	// Nel vano del drone madre: avviso al centro in basso.
	if (const AMelDronePawn* Carried = Cast<AMelDronePawn>(GetOwningPawn()))
		if (Carried->GetGcs().bCarried)
		{
			const FMelGcsData& Q = Carried->GetGcs();
			const float S3 = FMath::Max(H / 1080.f, 0.6f) * 1.3f;
			const FString Msg = Q.bMotherOrbit ? FString(TEXT("NEL VANO DI ALBATRA-M   in orbita   ARMARE PER IL RILASCIO"))
											   : FString::Printf(TEXT("NEL VANO DI ALBATRA-M   %.1f km all'orbita   ARMARE PER IL RILASCIO"), Q.MotherToOrbitM / 1000.f);
			DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.7f), W * 0.5f - 330.f * S3, H * 0.86f - 6.f, 660.f * S3, 30.f * S3);
			DrawText(Msg, FLinearColor(1.f, 0.8f, 0.35f), W * 0.5f - 318.f * S3, H * 0.86f, Font, S3);
		}

	// Analisi del colpo: per una ventina di secondi dopo che un bersaglio è stato raggiunto.
	if (const AMelDronePawn* Striker = Cast<AMelDronePawn>(GetOwningPawn()))
	{
		const FMelHitView& Hv = Striker->GetGcs().Hit;
		if (Hv.bValid && FPlatformTime::Seconds() - Hv.RealTime < 18.0 + 0.4 * Hv.Steps) DrawHit(Hv);
	}

	// Telecamera ventrale: etichetta e croce al centro, che segna la verticale sotto il drone.
	if (const AMelDronePawn* Belly = Cast<AMelDronePawn>(GetOwningPawn()))
		if (Belly->GetGcs().bBellyCam && !Belly->GetGcs().bOpen)
		{
			const float S3 = FMath::Max(H / 1080.f, 0.6f) * 1.2f, Cx = W * 0.5f, Cy = H * 0.5f, R = 26.f * S3;
			const FLinearColor C(1.f, 0.8f, 0.35f);
			DrawLine(Cx - R, Cy, Cx - R * 0.3f, Cy, C, 2.f); DrawLine(Cx + R * 0.3f, Cy, Cx + R, Cy, C, 2.f);
			DrawLine(Cx, Cy - R, Cx, Cy - R * 0.3f, C, 2.f); DrawLine(Cx, Cy + R * 0.3f, Cx, Cy + R, C, 2.f);
			DrawRect(FLinearColor(0.02f, 0.03f, 0.04f, 0.8f), Cx - 340.f * S3, H * 0.215f - 4.f, 680.f * S3, 26.f * S3);
			DrawText(FString::Printf(TEXT("TELECAMERA VENTRALE   verticale sotto il drone, %.0f m dal suolo   V torna a quella di volo"), Belly->GetAltitudeM()), C, Cx - 330.f * S3, H * 0.215f, Font, S3);
		}

	// Avviso del carico: sgancio ed esito, sotto la bussola.
	if (const AMelDronePawn* Loader = Cast<AMelDronePawn>(GetOwningPawn()))
	{
		const FMelGcsData& Q = Loader->GetGcs();
		// Addestramento: porta da passare, giro, tempi e dove sta la prossima porta.
		if (Q.bCourse && Q.GateCount > 0)
		{
			const float Sc = FMath::Max(H / 1080.f, 0.6f) * 1.45f;
			auto Time = [](float T) { return FString::Printf(TEXT("%d:%04.1f"), static_cast<int32>(T) / 60, FMath::Fmod(T, 60.f)); };
			FString L = FString::Printf(TEXT("PERCORSO  ·  porta %d/%d"), Q.GateIndex + 1, Q.GateCount);
			if (Q.Lap > 0) L += FString::Printf(TEXT("  ·  giro %d  ·  %s"), Q.Lap, *Time(Q.LapS));
			if (Q.BestLapS > 0.f) L += FString::Printf(TEXT("  ·  migliore %s"), *Time(Q.BestLapS));
			const FString L2 = FString::Printf(TEXT("prossima a %.0f m, %s, %s"), Q.GateDistM,
											   FMath::Abs(Q.GateBearingDeg) < 8.f ? TEXT("dritto") : *FString::Printf(TEXT("%.0f° a %s"), FMath::Abs(Q.GateBearingDeg), Q.GateBearingDeg > 0.f ? TEXT("destra") : TEXT("sinistra")),
											   FMath::Abs(Q.GateUpM) < 1.f ? TEXT("alla tua quota") : *FString::Printf(TEXT("%.0f m più %s"), FMath::Abs(Q.GateUpM), Q.GateUpM > 0.f ? TEXT("in alto") : TEXT("in basso")));
			float Lw = 0.f, Lh = 0.f, Mw = 0.f, Mh = 0.f;
			GetTextSize(L, Lw, Lh, Font, Sc);
			GetTextSize(L2, Mw, Mh, Font, Sc * 0.85f);
			const float Bw = FMath::Max(Lw, Mw) + 28.f;
			DrawRect(FLinearColor(0.02f, 0.03f, 0.04f, 0.75f), (W - Bw) * 0.5f, H * 0.215f - 6.f, Bw, Lh + Mh + 16.f);
			DrawText(L, FLinearColor(1.f, 0.8f, 0.35f), (W - Lw) * 0.5f, H * 0.215f, Font, Sc);
			DrawText(L2, FLinearColor(0.9f, 0.92f, 0.95f), (W - Mw) * 0.5f, H * 0.215f + Lh + 4.f, Font, Sc * 0.85f);
		}
		// Carica d'urto: stato dell'innesco e ciò che sta sulla traiettoria. Dopo l'attacco il collegamento non c'è più.
		if (Q.bExpended)
		{
			const FString Lost = TEXT("COLLEGAMENTO PERSO ALL'IMPATTO");
			const float Sl = FMath::Max(H / 1080.f, 0.6f) * 1.6f;
			float Lw = 0.f, Lh = 0.f;
			GetTextSize(Lost, Lw, Lh, Font, Sl);
			DrawText(Lost, FLinearColor(0.85f, 0.87f, 0.9f), (W - Lw) * 0.5f, H * 0.30f, Font, Sl);
		}
		else if (Q.bStrike && Q.bPilotArmed)   // a terra e disarmati c'è la guida all'armamento nello stesso posto
		{
			const float Ss = FMath::Max(H / 1080.f, 0.6f) * 1.7f;
			const FString L1 = !Q.bFuse ? FString(TEXT("CARICA D'URTO  ·  INNESCO IN SICURA")) : Q.StrikeSafeM > 0.f ? FString::Printf(TEXT("CARICA D'URTO  ·  SICURA DI DISTANZA: ANCORA %.0f m"), Q.StrikeSafeM)
								 : Q.bStrikeReady ? FString(TEXT("CARICA D'URTO  ·  INNESCO ARMATO")) : FString::Printf(TEXT("CARICA D'URTO  ·  ARMATO, %s"), *Q.StrikeState);
			const FLinearColor C1 = !Q.bFuse ? FLinearColor(0.85f, 0.87f, 0.9f) : Q.bStrikeReady ? FLinearColor(1.f, 0.35f, 0.25f) : FLinearColor(1.f, 0.8f, 0.35f);
			float Aw = 0.f, Ah = 0.f;
			GetTextSize(L1, Aw, Ah, Font, Ss);
			DrawRect(FLinearColor(0.02f, 0.03f, 0.04f, 0.7f), (W - Aw) * 0.5f - 10.f, H * 0.535f - 4.f, Aw + 20.f, Ah + 8.f);
			DrawText(L1, C1, (W - Aw) * 0.5f, H * 0.535f, Font, Ss);
			if (Q.bFuse && Q.StrikeDistM >= 0.f && Q.StrikeTimeS < 20.f)
			{
				const FString L2 = FString::Printf(TEXT("SULLA TRAIETTORIA A %.0f m  ·  %.1f s  ·  %.0f m/s"), Q.StrikeDistM, Q.StrikeTimeS, Q.StrikeSpeed);
				float Bw = 0.f, Bh = 0.f;
				GetTextSize(L2, Bw, Bh, Font, Ss);
				DrawRect(FLinearColor(0.02f, 0.03f, 0.04f, 0.7f), (W - Bw) * 0.5f - 10.f, H * 0.535f + Ah + 8.f, Bw + 20.f, Bh + 8.f);
				DrawText(L2, FLinearColor(0.9f, 0.92f, 0.95f), (W - Bw) * 0.5f, H * 0.535f + Ah + 12.f, Font, Ss);
			}
		}
		// Drone distrutto, impiegato o perso: lo dice in chiaro e offre un drone nuovo o il menu. Dopo due secondi, per
		// lasciare vedere l'urto.
		GoneS = Q.GoneKind != 0 ? GoneS + RenderDelta : 0.f;
		if (Q.GoneKind != 0 && GoneS > 2.f && MenuScreen == 0)
		{
			const float Sg = FMath::Max(H / 1080.f, 0.6f);
			const TCHAR* Title = Q.GoneKind == 2 ? TEXT("DRONE IMPIEGATO SUL BERSAGLIO") : Q.GoneKind == 3 ? TEXT("DRONE PERSO: FIBRA ROTTA") : TEXT("DRONE DISTRUTTO");
			const FString Why = Q.GoneKind == 2 ? FString(TEXT("La carica ha agito: l'analisi del colpo è in basso a destra."))
								: Q.GoneKind == 3 ? FString(TEXT("Senza la fibra non c'è altro collegamento: dove è sceso, resta."))
								: Q.bStrike ? FString(TEXT("La carica d'urto non era innescata: l'urto da solo non provoca scoppi."))
											: FString(TEXT("Nessuna carica a bordo: l'urto da solo non provoca scoppi. Per colpire serve la carica d'urto (L a terra, o «Carico» nel volo libero) con l'innesco armato (F)."));
			const FString Keys = TEXT("Invio o A: nuovo drone al punto di partenza      Esc o Start: menu");
			float Tw = 0.f, Th = 0.f, Ww = 0.f, Wh = 0.f, Kw = 0.f, Kh = 0.f;
			GetTextSize(Title, Tw, Th, Font, Sg * 2.0f);
			GetTextSize(Why, Ww, Wh, Font, Sg * 1.15f);
			GetTextSize(Keys, Kw, Kh, Font, Sg * 1.25f);
			const float Bw = FMath::Max3(Tw, Ww, Kw) + 60.f, Y0 = H * 0.27f;
			DrawRect(FLinearColor(0.02f, 0.03f, 0.04f, 0.88f), (W - Bw) * 0.5f, Y0, Bw, Th + Wh + Kh + 64.f);
			DrawText(Title, Q.GoneKind == 2 ? FLinearColor(1.f, 0.8f, 0.35f) : FLinearColor(1.f, 0.4f, 0.3f), (W - Tw) * 0.5f, Y0 + 14.f, Font, Sg * 2.0f);
			DrawText(Why, FLinearColor(0.9f, 0.92f, 0.95f), (W - Ww) * 0.5f, Y0 + 26.f + Th, Font, Sg * 1.15f);
			DrawText(Keys, FLinearColor(1.f, 0.8f, 0.35f), (W - Kw) * 0.5f, Y0 + 44.f + Th + Wh, Font, Sg * 1.25f);
			if (PlayerOwner && !Q.bOpen && !bGoneReload && (PlayerOwner->WasInputKeyJustPressed(EKeys::Enter) || PlayerOwner->WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Bottom)))
				if (UMelProfileSubsystem* Pr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMelProfileSubsystem>() : nullptr)
				{
					// Il livello si ricarica nella stessa sessione (campagna o volo libero), dritti in volo.
					UE_LOG(LogTemp, Display, TEXT("Melchior: nuovo drone chiesto dopo la perdita (%d)"), Q.GoneKind);
					Pr->bSkipMenuOnce = true;
					bGoneReload = true;   // il livello non si ricarica nello stesso fotogramma: una richiesta sola
					UGameplayStatics::OpenLevel(this, FName(*UGameplayStatics::GetCurrentLevelName(this)));
					return;
				}
		}
		if (Q.NoticeS > 0.f && !Q.Notice.IsEmpty())
		{
			const float S3 = FMath::Max(H / 1080.f, 0.6f) * 1.35f;
			float Tw = 0.f, Th = 0.f;
			GetTextSize(Q.Notice, Tw, Th, Font, S3);
			const FLinearColor C = Q.NoticeKind == 1 ? FLinearColor(0.45f, 0.95f, 0.5f) : Q.NoticeKind == 2 ? FLinearColor(1.f, 0.4f, 0.3f) : FLinearColor(1.f, 0.8f, 0.35f);
			DrawRect(FLinearColor(0.02f, 0.03f, 0.04f, 0.85f), (W - Tw) * 0.5f - 14.f, H * 0.165f - 6.f, Tw + 28.f, Th + 12.f);
			DrawText(Q.Notice, C, (W - Tw) * 0.5f, H * 0.165f, Font, S3);
		}
	}

	// Guida all'armamento, al centro in basso finché il drone non è in volo: le due condizioni con il loro stato dal
	// vivo, e se il gioco ha visto il pad. Sparisce con la frizione del gas innestata.
	if (const AMelDronePawn* Pilot = Cast<AMelDronePawn>(GetOwningPawn()))
	{
		const FMelGcsData& Q = Pilot->GetGcs();
		if (!Q.bAutoPilot && !Q.bCarried && !Q.bOpen && !(Q.bPilotArmed && Q.bClutch))
		{
			const float S3 = FMath::Max(H / 1080.f, 0.6f) * 1.25f, Bw = 760.f * S3, Bx = W * 0.5f - Bw * 0.5f, By = H * 0.535f, Lh = 24.f * S3;
			const FLinearColor Amber(1.f, 0.8f, 0.35f), Ok(0.45f, 0.95f, 0.5f), No(1.f, 0.4f, 0.3f), Dim(0.7f, 0.73f, 0.78f);
			static const TCHAR* Modes[] = {TEXT("ACRO"), TEXT("ANGOLO"), TEXT("QUOTA"), TEXT("POSIZIONE")};
			DrawRect(FLinearColor(0.02f, 0.03f, 0.04f, 0.9f), Bx, By - 10.f, Bw, Lh * 4.f + 22.f);
			float Y = By;
			if (Q.bPilotArmed)
			{
				DrawText(TEXT("ARMATO   eliche al minimo"), Amber, Bx + 12.f, Y, Font, S3);
				Y += Lh;
				DrawText(TEXT("Porta il gas sopra il centro per decollare (levetta sinistra in su, o W)"), Ok, Bx + 12.f, Y, Font, S3);
				Y += Lh;
				DrawText(TEXT("Al centro il drone resta in hovering. Grilletto sinistro o Spazio: disarma"), Dim, Bx + 12.f, Y, Font, S3);
			}
			else
			{
				const bool bGas = Q.ThrottleStick <= -0.8f;
				DrawText(TEXT("DISARMATO   per armare, le due cose insieme:"), Amber, Bx + 12.f, Y, Font, S3);
				Y += Lh;
				DrawText(FString::Printf(TEXT("%s  gas tutto in basso (levetta sinistra in giù, o S)   ora %+.2f"), bGas ? TEXT("[SI]") : TEXT("[NO]"), Q.ThrottleStick), bGas ? Ok : No, Bx + 12.f, Y, Font, S3);
				Y += Lh;
				DrawText(FString::Printf(TEXT("%s  grilletto sinistro (o Spazio) tenuto 1 s"), Q.ArmHold >= 1.f ? TEXT("[SI]") : TEXT("[NO]")), Q.ArmHold >= 1.f ? Ok : No, Bx + 12.f, Y, Font, S3);
				DrawRect(FLinearColor(0.25f, 0.27f, 0.3f, 1.f), Bx + Bw - 172.f * S3, Y + 6.f * S3, 160.f * S3, 10.f * S3);
				DrawRect(Q.ArmHold >= 1.f ? Ok : Amber, Bx + Bw - 172.f * S3, Y + 6.f * S3, 160.f * S3 * FMath::Clamp(Q.ArmHold, 0.f, 1.f), 10.f * S3);
			}
			Y += Lh;
			DrawText(FString::Printf(TEXT("Pad: %s     Modalità: %s (Y o Tab la cambia)     H: tutti i comandi"), Q.bPadSeen ? TEXT("visto") : TEXT("nessun segnale, muovi una levetta"),
									 Modes[FMath::Clamp(Q.PilotMode, 0, 3)]), Q.bPadSeen ? Dim : Amber, Bx + 12.f, Y, Font, S3);
		}
	}

	const UMelWorldSubsystem* Mondo = GetWorld() ? GetWorld()->GetSubsystem<UMelWorldSubsystem>() : nullptr;
	// Menu rapido (Q o dorsale sinistro tenuto): i comandi che si danno senza lasciare il volo, a croce come sul pad.
	if (const AMelDronePawn* Pawn = Cast<AMelDronePawn>(GetOwningPawn()))
		if (Pawn->GetGcs().bQuickMenu)
		{
			const FMelGcsData& Q = Pawn->GetGcs();
			const float S2 = FMath::Max(H / 1080.f, 0.6f) * 1.2f, Cx = W * 0.5f, Cy = H * 0.5f, R = 150.f * S2, Bw = 250.f * S2, Bh = 54.f * S2;
			auto Box = [&](float X, float Y, const FString& A, const FString& B)
			{
				DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.72f), X - Bw * 0.5f, Y - Bh * 0.5f, Bw, Bh);
				DrawText(A, FLinearColor(1.f, 0.8f, 0.35f), X - Bw * 0.5f + 10.f, Y - Bh * 0.5f + 5.f, Font, S2);
				DrawText(B, White, X - Bw * 0.5f + 10.f, Y - Bh * 0.5f + 5.f + 22.f * S2, Font, S2);
			};
			Box(Cx, Cy - R, TEXT("SU (C)  telecamera"), Q.CameraMode);
			Box(Cx + R * 1.6f, Cy, TEXT("DESTRA (O)  disposizione OSD"), Q.OsdPreset);
			Box(Cx - R * 1.6f, Cy, TEXT("SINISTRA  canale video"), Q.VtxChannel);
			Box(Cx, Cy + R, TEXT("X (P)  potenza video"), FString::Printf(TEXT("%d mW"), Q.VtxPowerMw));
		}
	// Riquadro dei compiti (in volo, a stazione chiusa).
	if (!Mondo) return;
	const float S = FMath::Max(H / 1080.f, 0.6f) * 1.15f, Line = 20.f * S;
	float X = 16.f * S, Y = 12.f * S;
	if (!bShowPanel)
	{
		// Chiuso (predefinito): una sola riga sottile sopra la prima riga dell'OSD, che resta tutto leggibile. G lo apre.
		int32 Sel = -1;
		int32 Pts = 0, Done = 0, Lost = 0;
		Mondo->GetScore(Pts, Done, Lost);
		const FString Strip = FString::Printf(TEXT("%s    COMPITI (%d)  G apre    PUNTI %+d    H comandi"), *Mondo->GetWorldLine(), Mondo->GetTaskLines(Sel).Num(), Pts);
		DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.5f), 6.f * S, 3.f * S, 820.f * S, Line + 2.f * S);
		DrawText(Strip, FLinearColor(0.85f, 0.9f, 1.f), X, 5.f * S, Font, S * 0.9f);
		return;
	}
	auto Put = [&](const FString& T, const FLinearColor& C)
	{
		DrawText(T, Shadow, X + 1.f, Y + 1.f, Font, S);
		DrawText(T, C, X, Y, Font, S);
		Y += Line;
	};
	int32 Selected = -1;
	const TArray<FString> Tasks = Mondo->GetTaskLines(Selected);
	const TArray<FString> Events = Mondo->GetRecentEvents(4);
	// Fondo scuro: il pannello sta sopra l'immagine e sopra l'OSD.
	DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.6f), 6.f * S, 6.f * S, 640.f * S, (2 + Tasks.Num() + Events.Num()) * Line + 22.f * S);
	Put(Mondo->GetWorldLine(), FLinearColor(0.85f, 0.9f, 1.f));
	Put(FString::Printf(TEXT("COMPITI (%d)   N scegli  Invio accetta  Backspace rifiuta  G chiude  M stazione"), Tasks.Num()), FLinearColor(1.f, 0.8f, 0.35f));
	for (int32 i = 0; i < Tasks.Num(); ++i)
		Put((i == Selected ? TEXT("> ") : TEXT("  ")) + Tasks[i], i == Selected ? FLinearColor(1.f, 1.f, 0.6f) : Tasks[i].StartsWith(TEXT("[A]")) ? FLinearColor(0.6f, 1.f, 0.6f) : White);
	Y += Line * 0.4f;
	for (const FString& E : Events) Put(E, FLinearColor(0.8f, 0.8f, 0.8f, 0.9f));
}

// ---------------------------------------------------------------- Schermata dei comandi

// Riquadro di analisi del colpo (design/13), come una tavola tecnica a raggi X: il profilo vero del modello (i suoi
// spigoli vivi) in assonometria, con le parti come volumi in trasparenza, la traiettoria che avanza e il volume
// dell'effetto d'area; accanto le due proiezioni quotate (di lato e dall'alto); sotto, il referto con i richiami
// numerati e la struttura rimasta di ogni parte. Le parti prendono colore nell'ordine in cui il colpo le raggiunge.
void AMelHUD::DrawHit(const FMelHitView& V)
{
	const float W = Canvas->ClipX, H = Canvas->ClipY, S = FMath::Max(H / 1080.f, 0.6f);
	UFont* Font = GEngine->GetMediumFont();
	const float Pw = 800.f * S, Ph = 590.f * S, X0 = W - Pw - 12.f * S, Y0 = H - Ph - 12.f * S;
	const double T = FPlatformTime::Seconds() - V.RealTime;
	const double TravelS = 1.2, StepS = 0.4;
	const FLinearColor Frame(0.55f, 0.78f, 0.95f), Dim(0.55f, 0.62f, 0.7f), Line(0.35f, 0.75f, 0.95f), Ok(0.45f, 0.7f, 0.88f), Warn(1.f, 0.78f, 0.25f), Bad(1.f, 0.32f, 0.25f),
		White(0.95f, 0.97f, 1.f), Shot(1.f, 0.95f, 0.6f), Area(1.f, 0.6f, 0.2f);
	for (int32 i = 0; i < 2; ++i) DrawRect(FLinearColor(0.01f, 0.03f, 0.06f, 1.f), X0, Y0, Pw, Ph);   // due volte: l'OSD sotto non deve trasparire
	struct FBox2 { float X0, Y0, X1, Y1; };
	auto Seg = [&](const FBox2& B, FVector2D A, FVector2D C, const FLinearColor& Col, float Th) {
		// Segmento tagliato sul rettangolo della vista (Liang–Barsky).
		double T0 = 0.0, T1 = 1.0;
		const double Dx = C.X - A.X, Dy = C.Y - A.Y;
		const double Pk[4] = {-Dx, Dx, -Dy, Dy}, Qk[4] = {A.X - B.X0, B.X1 - A.X, A.Y - B.Y0, B.Y1 - A.Y};
		for (int32 i = 0; i < 4; ++i)
		{
			if (FMath::Abs(Pk[i]) < 1e-9) { if (Qk[i] < 0) return; continue; }
			const double R = Qk[i] / Pk[i];
			if (Pk[i] < 0) T0 = FMath::Max(T0, R); else T1 = FMath::Min(T1, R);
		}
		if (T0 <= T1) DrawLine(A.X + Dx * T0, A.Y + Dy * T0, A.X + Dx * T1, A.Y + Dy * T1, Col, Th);
	};
	auto Outline = [&](const FBox2& B, const FLinearColor& C, float Th) {
		DrawLine(B.X0, B.Y0, B.X1, B.Y0, C, Th); DrawLine(B.X1, B.Y0, B.X1, B.Y1, C, Th); DrawLine(B.X1, B.Y1, B.X0, B.Y1, C, Th); DrawLine(B.X0, B.Y1, B.X0, B.Y0, C, Th);
	};
	Outline({X0, Y0, X0 + Pw, Y0 + Ph}, Frame, 1.5f);
	DrawText(FString::Printf(TEXT("ANALISI DEL COLPO   %s"), *V.Title), Frame, X0 + 12.f * S, Y0 + 8.f * S, Font, S * 1.05f);
	DrawText(FString::Printf(TEXT("%.1f x %.1f x %.1f m"), V.Size.X, V.Size.Y, V.Size.Z), Dim, X0 + Pw - 150.f * S, Y0 + 10.f * S, Font, S * 0.85f);

	const float Top0 = Y0 + 38.f * S, Vh = 290.f * S, Gap = 10.f * S, W3 = 468.f * S, Wo = Pw - W3 - Gap - 24.f * S, Ho = (Vh - Gap) * 0.5f;
	const FBox2 B3{X0 + 12.f * S, Top0, X0 + 12.f * S + W3, Top0 + Vh};
	const FBox2 Bs{B3.X1 + Gap, Top0, B3.X1 + Gap + Wo, Top0 + Ho}, Bt{Bs.X0, Bs.Y1 + Gap, Bs.X1, Top0 + Vh};
	for (const FBox2& B : {B3, Bs, Bt})
	{
		DrawRect(FLinearColor(0.f, 0.01f, 0.03f, 0.55f), B.X0, B.Y0, B.X1 - B.X0, B.Y1 - B.Y0);
		Outline(B, FLinearColor(Frame.R, Frame.G, Frame.B, 0.35f), 1.f);
	}
	DrawText(TEXT("assonometria"), Dim, B3.X0 + 5.f * S, B3.Y0 + 3.f * S, Font, S * 0.78f);
	DrawText(TEXT("di lato"), Dim, Bs.X0 + 5.f * S, Bs.Y0 + 3.f * S, Font, S * 0.78f);
	DrawText(TEXT("dall'alto"), Dim, Bt.X0 + 5.f * S, Bt.Y0 + 3.f * S, Font, S * 0.78f);

	// ---- Proiezioni. Assonometria: il punto di vista gira piano attorno al bersaglio, 28° sopra l'orizzonte.
	const FVector Cn = V.Center;
	const double Psi = FMath::DegreesToRadians(218.0 + 22.0 * FMath::Sin(T * 0.45)), Phi = FMath::DegreesToRadians(28.0);
	const FVector Rv(-FMath::Sin(Psi), FMath::Cos(Psi), 0.0), Uv(-FMath::Cos(Psi) * FMath::Sin(Phi), -FMath::Sin(Psi) * FMath::Sin(Phi), FMath::Cos(Phi));
	const float Margin = 2.2f;
	const float Sc3 = FMath::Min((B3.X1 - B3.X0) / (FMath::Sqrt(V.Size.X * V.Size.X + V.Size.Y * V.Size.Y) + 2.f * Margin), (B3.Y1 - B3.Y0) / (V.Size.Z + 0.6f * FMath::Max(V.Size.X, V.Size.Y) + 1.6f * Margin));
	const float ScO = FMath::Min3((Bs.X1 - Bs.X0) / (V.Size.X + 2.f * Margin), (Bs.Y1 - Bs.Y0) / (V.Size.Z + 1.4f * Margin), (Bt.Y1 - Bt.Y0) / (V.Size.Y + 1.6f * Margin));
	const FVector2D C3((B3.X0 + B3.X1) * 0.5f, (B3.Y0 + B3.Y1) * 0.5f + 6.f * S), Cs((Bs.X0 + Bs.X1) * 0.5f, (Bs.Y0 + Bs.Y1) * 0.5f + 4.f * S), Ct((Bt.X0 + Bt.X1) * 0.5f, (Bt.Y0 + Bt.Y1) * 0.5f + 4.f * S);
	auto P3 = [&](const FVector& P) { const FVector D = P - Cn; return FVector2D(C3.X + FVector::DotProduct(D, Rv) * Sc3, C3.Y - FVector::DotProduct(D, Uv) * Sc3); };
	auto Ps = [&](const FVector& P) { return FVector2D(Cs.X + (P.X - Cn.X) * ScO, Cs.Y - (P.Z - Cn.Z) * ScO); };
	auto Pt = [&](const FVector& P) { return FVector2D(Ct.X + (P.X - Cn.X) * ScO, Ct.Y - (P.Y - Cn.Y) * ScO); };
	auto Proj = [&](int32 View, const FVector& P) { return View == 0 ? P3(P) : View == 1 ? Ps(P) : Pt(P); };
	const FBox2 Boxes[3] = {B3, Bs, Bt};

	// Suolo: reticolo a passo di un metro nell'assonometria, linea con le tacche di lato, scala grafica.
	{
		const int32 Nx = FMath::CeilToInt(V.Size.X * 0.5f + 1.5f), Ny = FMath::CeilToInt(V.Size.Y * 0.5f + 1.5f);
		const FLinearColor Grid(Frame.R, Frame.G, Frame.B, 0.13f);
		for (int32 i = -Nx; i <= Nx; ++i) Seg(B3, P3(FVector(Cn.X + i, Cn.Y - Ny, 0)), P3(FVector(Cn.X + i, Cn.Y + Ny, 0)), Grid, 1.f);
		for (int32 j = -Ny; j <= Ny; ++j) Seg(B3, P3(FVector(Cn.X - Nx, Cn.Y + j, 0)), P3(FVector(Cn.X + Nx, Cn.Y + j, 0)), Grid, 1.f);
		Seg(Bs, Ps(FVector(Cn.X - 50, 0, 0)), Ps(FVector(Cn.X + 50, 0, 0)), Dim, 1.f);
		for (int32 i = -Nx - 2; i <= Nx + 2; ++i)
		{
			const FVector2D A = Ps(FVector(Cn.X + i, 0, 0));
			Seg(Bs, A, A + FVector2D(0, 4.f * S), Dim, 1.f);
		}
		for (const FBox2& B : {B3, Bs, Bt})
		{
			const float Sc = &B == &B3 ? Sc3 : ScO;
			DrawLine(B.X1 - 10.f * S - Sc, B.Y1 - 9.f * S, B.X1 - 10.f * S, B.Y1 - 9.f * S, White, 2.f);
			DrawText(TEXT("1 m"), Dim, B.X1 - 12.f * S - Sc - 26.f * S, B.Y1 - 17.f * S, Font, S * 0.72f);
		}
	}
	// Profilo del modello: gli spigoli vivi della sua geometria.
	for (int32 View = 0; View < 3; ++View)
	{
		const FLinearColor C(Line.R, Line.G, Line.B, View == 0 ? 0.55f : 0.42f);
		for (int32 i = 0; i + 1 < V.Edges.Num(); i += 2) Seg(Boxes[View], Proj(View, V.Edges[i]), Proj(View, V.Edges[i + 1]), C, 1.f);
	}

	// ---- Parti: volumi in trasparenza. Prima del loro momento hanno il colore di una parte intatta.
	auto Shown = [&](const FMelHitPartView& P) { return P.StepOrder >= 0 && T >= TravelS + StepS * P.StepOrder; };
	auto ColorOf = [&](const FMelHitPartView& P, bool bNow) { return !bNow ? Ok : P.State == 2 ? Bad : P.State == 1 ? Warn : White; };
	static const int32 Quads[6][4] = {{0, 1, 3, 2}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 3, 7, 5}};
	static const int32 BoxEdges[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
	for (int32 Pass = 0; Pass < 2; ++Pass)   // prima le esterne, poi gli organi interni sopra
		for (const FMelHitPartView& P : V.Parts)
		{
			if ((Pass == 1) != P.bInternal) continue;
			const bool bNow = Shown(P);
			const FLinearColor C = ColorOf(P, bNow);
			const float Fill = bNow ? 0.30f : 0.16f, Alpha = bNow ? 1.f : (P.bInternal ? 0.75f : 0.4f), Th = bNow ? 2.f : 1.f;
			FVector2D Q[8];
			for (int32 k = 0; k < 8; ++k) Q[k] = P3(P.Center + FVector((k & 1) ? P.Half.X : -P.Half.X, (k & 2) ? P.Half.Y : -P.Half.Y, (k & 4) ? P.Half.Z : -P.Half.Z));
			// Tratteggio delle facce, come in una tavola: fitto e pieno sulle parti raggiunte, appena accennato sulle altre.
			const int32 Hatch = bNow ? 7 : (P.bInternal ? 2 : 0);
			for (const auto& F : Quads)
				for (int32 h = 1; h <= Hatch; ++h)
				{
					const float U = static_cast<float>(h) / (Hatch + 1);
					Seg(B3, FMath::Lerp(Q[F[0]], Q[F[1]], U), FMath::Lerp(Q[F[3]], Q[F[2]], U), FLinearColor(C.R, C.G, C.B, Fill), 1.f);
				}
			for (const auto& E : BoxEdges) Seg(B3, Q[E[0]], Q[E[1]], FLinearColor(C.R, C.G, C.B, Alpha), Th);
			const FVector A = P.Center - P.Half, B = P.Center + P.Half;
			for (int32 View = 1; View < 3; ++View)
			{
				const FVector2D Pa = View == 1 ? Ps(FVector(A.X, 0, B.Z)) : Pt(FVector(A.X, B.Y, 0)), Pb = View == 1 ? Ps(FVector(B.X, 0, A.Z)) : Pt(FVector(B.X, A.Y, 0));
				DrawRect(FLinearColor(C.R, C.G, C.B, bNow ? 0.32f : (P.bInternal ? 0.10f : 0.04f)), Pa.X, Pa.Y, Pb.X - Pa.X, Pb.Y - Pa.Y);
				Outline({static_cast<float>(Pa.X), static_cast<float>(Pa.Y), static_cast<float>(Pb.X), static_cast<float>(Pb.Y)}, FLinearColor(C.R, C.G, C.B, Alpha), Th);
			}
		}

	// ---- Traiettoria: avanza dall'arrivo al punto in cui il colpo si ferma; poi il volume dell'effetto d'area.
	const float K = static_cast<float>(FMath::Clamp(T / TravelS, 0.0, 1.0));
	const FVector First = V.bDirect ? V.Entry : V.Stop, Along = (First - V.Origin).GetSafeNormal();
	const FVector Start = First - Along * 4.0, Tip = FMath::Lerp(Start, V.Stop, K);
	const float Grow = static_cast<float>(FMath::Clamp((T - TravelS) / 0.5, 0.0, 1.0));
	for (int32 View = 0; View < 3; ++View)
	{
		const FBox2& B = Boxes[View];
		Seg(B, Proj(View, Start), Proj(View, Tip), Shot, 2.f);
		// A terra, la proiezione verticale della traiettoria: fa leggere la direzione nell'assonometria.
		if (View == 0) Seg(B, P3(FVector(Start.X, Start.Y, 0)), P3(FVector(Tip.X, Tip.Y, 0)), FLinearColor(Shot.R, Shot.G, Shot.B, 0.3f), 1.f);
		const FVector2D Tp = Proj(View, Tip);
		if (Tp.X > B.X0 && Tp.X < B.X1 && Tp.Y > B.Y0 && Tp.Y < B.Y1) DrawRect(Shot, Tp.X - 3.f, Tp.Y - 3.f, 6.f, 6.f);
		if (K < 1.f) continue;
		// Sfera dell'effetto d'area: tre cerchi nell'assonometria, uno nelle proiezioni.
		const float R = 3.5f * Grow;
		for (int32 Plane = 0; Plane < (View == 0 ? 3 : 1); ++Plane)
			for (int32 i = 0; i < 36; ++i)
			{
				const float A0 = 2.f * PI * i / 36.f, A1 = 2.f * PI * (i + 1) / 36.f;
				auto On = [&](float A) {
					const float Ca = R * FMath::Cos(A), Sa = R * FMath::Sin(A);
					const int32 Pl = View == 0 ? Plane : (View == 1 ? 1 : 0);
					return V.Stop + (Pl == 0 ? FVector(Ca, Sa, 0) : Pl == 1 ? FVector(Ca, 0, Sa) : FVector(0, Ca, Sa));
				};
				Seg(B, Proj(View, On(A0)), Proj(View, On(A1)), FLinearColor(Area.R, Area.G, Area.B, Plane == 0 ? 0.75f : 0.35f), 1.f);
			}
		if (V.bDirect)
		{
			const FVector2D E = Proj(View, V.Entry);
			DrawRect(White, E.X - 3.f, E.Y - 3.f, 6.f, 6.f);
		}
	}
	// Richiami numerati sulle parti, nell'ordine del referto.
	for (int32 i = 0; i < V.StepParts.Num(); ++i)
	{
		if (T < TravelS + StepS * i || !V.Parts.IsValidIndex(V.StepParts[i]) || V.Parts[V.StepParts[i]].StepOrder != i) continue;
		const FMelHitPartView& P = V.Parts[V.StepParts[i]];
		const FVector2D A = P3(P.Center);
		const FLinearColor C = ColorOf(P, true);
		DrawRect(FLinearColor(0.01f, 0.03f, 0.06f, 1.f), A.X - 9.f * S, A.Y - 9.f * S, 18.f * S, 17.f * S);
		Outline({static_cast<float>(A.X - 9.f * S), static_cast<float>(A.Y - 9.f * S), static_cast<float>(A.X + 9.f * S), static_cast<float>(A.Y + 8.f * S)}, C, 1.f);
		DrawText(FString::FromInt(i + 1), C, A.X - (i >= 9 ? 8.f : 4.f) * S, A.Y - 9.f * S, Font, S * 0.8f);
	}

	// ---- Dati del colpo e referto: una riga per passo, al suo momento, con la struttura rimasta della parte.
	float Y = Top0 + Vh + 8.f * S;
	DrawText(FString::Printf(TEXT("velocità all'impatto %.0f m/s     direzione a %.0f° dalla verticale     %s"), V.ImpactSpeed, V.ImpactAngleDeg,
							 V.bDirect ? TEXT("colpo diretto") : TEXT("nessuna parte sulla traiettoria: solo effetto d'area")), Frame, X0 + 14.f * S, Y, Font, S * 0.85f);
	Y += 22.f * S;
	const float Lh = 18.f * S, BarX = X0 + Pw - 150.f * S, BarW = 100.f * S;
	const int32 MaxLines = 9;
	int32 Drawn = 0;
	for (int32 i = 0; i < V.Lines.Num(); ++i)
	{
		const bool bStepLine = i < V.Steps;
		if (T < TravelS + StepS * FMath::Min(i, V.Steps)) break;
		if (Drawn >= MaxLines) { DrawText(FString::Printf(TEXT("... altre %d righe nel registro"), V.Lines.Num() - i), Dim, X0 + 14.f * S, Y, Font, S * 0.82f); break; }
		const FLinearColor C = !bStepLine ? Warn : V.Lines[i].EndsWith(TEXT("fuori uso")) ? Bad : V.Lines[i].EndsWith(TEXT("danneggiata")) ? Warn : White;
		const FString Row = (bStepLine ? FString::Printf(TEXT("%d  %s"), i + 1, *V.Lines[i]) : FString::Printf(TEXT(">  %s"), *V.Lines[i])).Replace(TEXT("—"), TEXT("-"));
		DrawText(Row, C, X0 + 14.f * S, Y, Font, S * 0.82f);
		if (bStepLine && V.StepParts.IsValidIndex(i) && V.Parts.IsValidIndex(V.StepParts[i]))
		{
			const FMelHitPartView& P = V.Parts[V.StepParts[i]];
			DrawRect(FLinearColor(0.2f, 0.24f, 0.3f, 1.f), BarX, Y + 5.f * S, BarW, 8.f * S);
			DrawRect(ColorOf(P, true), BarX, Y + 5.f * S, BarW * FMath::Clamp(P.Left, 0.f, 1.f), 8.f * S);
			DrawText(FString::Printf(TEXT("%.0f%%"), P.Left * 100.f), Dim, BarX + BarW + 6.f * S, Y, Font, S * 0.78f);
		}
		Y += Lh;
		++Drawn;
	}
	if (T >= TravelS + StepS * V.Steps + 0.4)
	{
		const FLinearColor C = V.OutcomeLevel >= 3 ? Bad : V.OutcomeLevel >= 1 ? Warn : White;
		DrawRect(FLinearColor(C.R, C.G, C.B, 0.16f), X0 + 10.f * S, Y0 + Ph - 36.f * S, Pw - 20.f * S, 28.f * S);
		DrawText(FString::Printf(TEXT("ESITO: %s%s     struttura rimasta %.0f %%"), *V.Outcome, V.bFire ? TEXT(", IN FIAMME") : TEXT(""), V.StructureLeft * 100.f), C, X0 + 18.f * S, Y0 + Ph - 32.f * S, Font, S * 1.05f);
	}
}

// ---------------------------------------------------------------- Missioni: briefing e debriefing

float AMelHUD::DrawWrapped(const FString& Text, float X, float Y, float MaxW, const FLinearColor& C, float Scale)
{
	// A capo fra le parole; restituisce la Y dopo l'ultima riga.
	UFont* Font = GEngine->GetMediumFont();
	TArray<FString> Words;
	Text.ParseIntoArray(Words, TEXT(" "));
	FString Line;
	float Tw = 0.f, Th = 0.f;
	const float Lh = 19.f * Scale;
	for (const FString& Wd : Words)
	{
		const FString Try = Line.IsEmpty() ? Wd : Line + TEXT(" ") + Wd;
		GetTextSize(Try, Tw, Th, Font, Scale);
		if (Tw > MaxW && !Line.IsEmpty())
		{
			DrawText(Line, C, X, Y, Font, Scale);
			Y += Lh;
			Line = Wd;
		}
		else Line = Try;
	}
	if (!Line.IsEmpty()) { DrawText(Line, C, X, Y, Font, Scale); Y += Lh; }
	return Y;
}

void AMelHUD::DrawMapSquare(float X, float Y, float Size, double Wx0, double Wy1, double Span)
{
	const double Side = 32004.0;
	if (!MapTexture) MapTexture = LoadObject<UTexture2D>(nullptr, TEXT("/Game/HUD/T_Carta.T_Carta"));
	DrawRect(FLinearColor(0.10f, 0.12f, 0.10f, 1.f), X, Y, Size, Size);
	if (MapTexture && MapTexture->GetResource())
		DrawTexture(MapTexture, X, Y, Size, Size, static_cast<float>(Wx0 / Side), static_cast<float>(1.0 - Wy1 / Side), static_cast<float>(Span / Side), static_cast<float>(Span / Side));
	const FLinearColor Fr(0.55f, 0.78f, 0.95f, 0.8f);
	DrawLine(X, Y, X + Size, Y, Fr, 1.f); DrawLine(X + Size, Y, X + Size, Y + Size, Fr, 1.f); DrawLine(X + Size, Y + Size, X, Y + Size, Fr, 1.f); DrawLine(X, Y + Size, X, Y, Fr, 1.f);
}

void AMelHUD::DrawBriefing(const AMelDronePawn* Pawn, const UMelWorldSubsystem* Mondo)
{
	using namespace mel::world;
	const Mission& M = *Mondo->GetMission();
	const float W = Canvas->ClipX, H = Canvas->ClipY, S = FMath::Max(H / 1080.f, 0.6f) * 1.12f;
	UFont* Font = GEngine->GetMediumFont();
	const FLinearColor Head(1.f, 0.8f, 0.35f), Txt(0.9f, 0.92f, 0.95f), Dim(0.6f, 0.65f, 0.72f), Good(0.45f, 0.95f, 0.5f), Bad(1.f, 0.4f, 0.3f), Line(0.55f, 0.78f, 0.95f);
	DrawRect(FLinearColor(0.02f, 0.03f, 0.045f, 1.f), 0.f, 0.f, W, H);
	const float X0 = W * 0.035f;
	float Y = H * 0.035f;
	DrawText(FString::Printf(TEXT("ORDINE DI MISSIONE   «%s»"), UTF8_TO_TCHAR(M.code.c_str())), Head, X0, Y, Font, S * 1.5f);
	const bool bProposed = M.state == MissionState::Proposta;
	DrawText(FString(UTF8_TO_TCHAR(missionStateName(M.state))).ToUpper(), bProposed ? Head : Good, W * 0.80f, Y + 6.f * S, Font, S * 1.2f);
	Y += 34.f * S;
	DrawText(UTF8_TO_TCHAR(M.title.c_str()), Txt, X0, Y, Font, S * 1.2f);
	Y += 30.f * S;
	DrawLine(X0, Y, W - X0, Y, Line, 1.f);
	Y += 10.f * S;

	// A sinistra la carta: base, rotta, obiettivi con la loro zona.
	const float MapS = FMath::Min(W * 0.36f, H - Y - 150.f * S);
	double Bx = 0, By = 0;
	Mondo->GetBase(Bx, By);
	double MinX = FMath::Min(Bx, M.x), MaxX = FMath::Max(Bx, M.x), MinY = FMath::Min(By, M.y), MaxY = FMath::Max(By, M.y);
	const World* Wd = Mondo->GetMelWorld();
	for (const MissionObjective& O : M.objectives)
		if (const Task* T = Wd ? Wd->tasks().find(O.taskId) : nullptr) { MinX = FMath::Min(MinX, T->x); MaxX = FMath::Max(MaxX, T->x); MinY = FMath::Min(MinY, T->y); MaxY = FMath::Max(MaxY, T->y); }
	const double Span = FMath::Clamp(FMath::Max(MaxX - MinX, MaxY - MinY) * 1.35 + 1500.0, 3000.0, 32004.0);
	const double Cx = FMath::Clamp((MinX + MaxX) * 0.5, Span * 0.5, 32004.0 - Span * 0.5), Cy = FMath::Clamp((MinY + MaxY) * 0.5, Span * 0.5, 32004.0 - Span * 0.5);
	const double Wx0 = Cx - Span * 0.5, Wy1 = Cy + Span * 0.5;
	DrawMapSquare(X0, Y, MapS, Wx0, Wy1, Span);
	auto ToScreen = [&](double Px, double Py) { return FVector2D(X0 + (Px - Wx0) / Span * MapS, Y + (Wy1 - Py) / Span * MapS); };
	const FVector2D Bs = ToScreen(Bx, By), Ms = ToScreen(M.x, M.y);
	DrawLine(Bs.X, Bs.Y, Ms.X, Ms.Y, FLinearColor(1.f, 0.95f, 0.6f, 0.9f), 2.f);
	DrawRect(Good, Bs.X - 5.f, Bs.Y - 5.f, 10.f, 10.f);
	auto Label = [&](const FString& T, float Lx, float Ly) {
		float Tw = 0.f, Th = 0.f;
		GetTextSize(T, Tw, Th, Font, S * 0.9f);
		DrawRect(FLinearColor(0.02f, 0.03f, 0.045f, 0.85f), Lx - 3.f, Ly - 1.f, Tw + 6.f, Th + 2.f);
		DrawText(T, Txt, Lx, Ly, Font, S * 0.9f);
	};
	DrawLine(Bs.X, Bs.Y, Ms.X, Ms.Y, FLinearColor(0.05f, 0.05f, 0.08f, 0.9f), 3.f);
	DrawLine(Bs.X, Bs.Y, Ms.X, Ms.Y, FLinearColor(1.f, 0.9f, 0.3f), 1.5f);
	Label(TEXT("base"), Bs.X + 9.f, Bs.Y - 9.f);
	Label(FString::Printf(TEXT("%.1f km  %03.0f°"), M.distanceKm, M.routeDeg), (Bs.X + Ms.X) * 0.5f + 9.f, (Bs.Y + Ms.Y) * 0.5f);
	int32 N = 0;
	for (const MissionObjective& O : M.objectives)
		if (const Task* T = Wd ? Wd->tasks().find(O.taskId) : nullptr)
		{
			const FVector2D P = ToScreen(T->x, T->y);
			const float R = FMath::Max(9.f, static_cast<float>(T->radius / Span * MapS));
			for (int32 i = 0; i < 28; ++i)
			{
				const float A0 = 2.f * PI * i / 28.f, A1 = 2.f * PI * (i + 1) / 28.f;
				DrawLine(P.X + R * FMath::Cos(A0), P.Y + R * FMath::Sin(A0), P.X + R * FMath::Cos(A1), P.Y + R * FMath::Sin(A1), FLinearColor(0.75f, 0.1f, 0.05f), 2.5f);
			}
			Label(FString::FromInt(++N), FMath::Min(P.X + R + 5.f, X0 + MapS - 22.f), P.Y - 9.f);
		}
	Label(FString::Printf(TEXT("lato della carta %.0f km"), Span / 1000.0), X0 + 6.f, Y + MapS - 22.f * S);
	// Sotto la carta: gli obiettivi e il loro stato.
	float Yo = Y + MapS + 10.f * S;
	N = 0;
	for (const MissionObjective& O : M.objectives)
	{
		const FLinearColor C = O.state == TaskState::Completato ? Good : (O.state == TaskState::Fallito || O.state == TaskState::Scaduto) ? Bad : Txt;
		Yo = DrawWrapped(FString::Printf(TEXT("%d  %s  [%s]  +%d"), ++N, UTF8_TO_TCHAR(O.title.c_str()), UTF8_TO_TCHAR(taskStateName(O.state)), O.reward), X0, Yo, MapS, C, S * 0.92f);
	}

	// A destra i paragrafi del briefing.
	const float Xr = X0 + MapS + W * 0.03f, Wr = W - Xr - X0;
	float Yr = Y;
	for (const BriefSection& Sec : M.brief)
	{
		if (Yr > H - 90.f * S) break;
		DrawText(UTF8_TO_TCHAR(Sec.title.c_str()), Head, Xr, Yr, Font, S * 0.95f);
		Yr += 21.f * S;
		for (const std::string& L : Sec.lines)
		{
			const FString Fs = UTF8_TO_TCHAR(L.c_str());
			const FLinearColor C = Fs.StartsWith(TEXT("grave")) ? Bad : Fs.StartsWith(TEXT("seria")) ? Head : Txt;
			Yr = DrawWrapped(Fs, Xr + 10.f * S, Yr, Wr - 10.f * S, C, S * 0.86f);
		}
		Yr += 7.f * S;
	}
	DrawLine(X0, H - 52.f * S, W - X0, H - 52.f * S, Line, 1.f);
	DrawText(bProposed ? TEXT("I o A  accetta la missione        U o B  la rifiuta        J  chiude") : TEXT("J  chiude        in volo: la striscia in alto e la scheda Missione seguono gli obiettivi"), Head, X0, H - 40.f * S, Font, S * 1.05f);
	(void)Pawn;
}

void AMelHUD::DrawDebrief(const AMelDronePawn* Pawn, const UMelWorldSubsystem* Mondo)
{
	using namespace mel::world;
	const Mission& M = *Mondo->GetLastMission();
	const Debrief& D = M.debrief;
	const float W = Canvas->ClipX, H = Canvas->ClipY, S = FMath::Max(H / 1080.f, 0.6f) * 1.12f;
	UFont* Font = GEngine->GetMediumFont();
	const FLinearColor Head(1.f, 0.8f, 0.35f), Txt(0.9f, 0.92f, 0.95f), Dim(0.6f, 0.65f, 0.72f), Good(0.45f, 0.95f, 0.5f), Bad(1.f, 0.4f, 0.3f), Line(0.55f, 0.78f, 0.95f);
	DrawRect(FLinearColor(0.02f, 0.03f, 0.045f, 1.f), 0.f, 0.f, W, H);
	const float X0 = W * 0.035f;
	float Y = H * 0.035f;
	DrawText(FString::Printf(TEXT("DEBRIEFING   «%s»"), UTF8_TO_TCHAR(M.code.c_str())), Head, X0, Y, Font, S * 1.5f);
	const FLinearColor Gc = D.grade >= 3 ? Good : D.grade == 2 ? Head : Bad;
	DrawText(FString::Printf(TEXT("GIUDIZIO: %s"), *FString(UTF8_TO_TCHAR(D.gradeName.c_str())).ToUpper()), Gc, W * 0.70f, Y + 2.f * S, Font, S * 1.45f);
	Y += 34.f * S;
	DrawText(FString::Printf(TEXT("%s: %s   —   obiettivi %d su %d   —   %.0f minuti"), UTF8_TO_TCHAR(M.title.c_str()), UTF8_TO_TCHAR(missionStateName(M.state)), D.objectivesDone, D.objectivesTotal, D.minutes).Replace(TEXT("—"), TEXT("-")),
			 Txt, X0, Y, Font, S * 1.1f);
	Y += 30.f * S;
	DrawLine(X0, Y, W - X0, Y, Line, 1.f);
	Y += 10.f * S;

	// Carta: la rotta volata, la base, gli obiettivi, i punti in cui il carico è arrivato.
	const float MapS = FMath::Min(W * 0.36f, H - Y - 60.f * S);
	double Bx = 0, By = 0;
	Mondo->GetBase(Bx, By);
	const FMelGcsData& G = Pawn->GetGcs();
	double MinX = FMath::Min(Bx, M.x), MaxX = FMath::Max(Bx, M.x), MinY = FMath::Min(By, M.y), MaxY = FMath::Max(By, M.y);
	for (const FVector2D& P : G.Track) { MinX = FMath::Min(MinX, P.X); MaxX = FMath::Max(MaxX, P.X); MinY = FMath::Min(MinY, P.Y); MaxY = FMath::Max(MaxY, P.Y); }
	const double Span = FMath::Clamp(FMath::Max(MaxX - MinX, MaxY - MinY) * 1.3 + 1500.0, 3000.0, 32004.0);
	const double Cx = FMath::Clamp((MinX + MaxX) * 0.5, Span * 0.5, 32004.0 - Span * 0.5), Cy = FMath::Clamp((MinY + MaxY) * 0.5, Span * 0.5, 32004.0 - Span * 0.5);
	const double Wx0 = Cx - Span * 0.5, Wy1 = Cy + Span * 0.5;
	DrawMapSquare(X0, Y, MapS, Wx0, Wy1, Span);
	auto ToScreen = [&](double Px, double Py) { return FVector2D(X0 + (Px - Wx0) / Span * MapS, Y + (Wy1 - Py) / Span * MapS); };
	for (int32 i = 1; i < G.Track.Num(); ++i)
	{
		FVector2D A = ToScreen(G.Track[i - 1].X, G.Track[i - 1].Y), B = ToScreen(G.Track[i].X, G.Track[i].Y);
		if (ClipSegment(A, B, X0, Y, X0 + MapS, Y + MapS)) DrawLine(A.X, A.Y, B.X, B.Y, FLinearColor(0.f, 0.25f, 0.9f), 2.5f);
	}
	const FVector2D Bs = ToScreen(Bx, By);
	DrawRect(Good, Bs.X - 5.f, Bs.Y - 5.f, 10.f, 10.f);
	auto Label = [&](const FString& T, float Lx, float Ly) {
		float Tw = 0.f, Th = 0.f;
		GetTextSize(T, Tw, Th, Font, S * 0.9f);
		DrawRect(FLinearColor(0.02f, 0.03f, 0.045f, 0.85f), Lx - 3.f, Ly - 1.f, Tw + 6.f, Th + 2.f);
		DrawText(T, Txt, Lx, Ly, Font, S * 0.9f);
	};
	Label(TEXT("base"), Bs.X + 9.f, Bs.Y - 9.f);
	const World* Wd = Mondo->GetMelWorld();
	int32 N = 0;
	for (const MissionObjective& O : M.objectives)
	{
		++N;
		if (const Task* T = Wd ? Wd->tasks().find(O.taskId) : nullptr)
		{
			const FVector2D P = ToScreen(T->x, T->y);
			const FLinearColor C = O.state == TaskState::Completato ? FLinearColor(0.f, 0.45f, 0.1f) : FLinearColor(0.75f, 0.1f, 0.05f);
			const float R = FMath::Max(9.f, static_cast<float>(T->radius / Span * MapS));
			for (int32 i = 0; i < 28; ++i)
			{
				const float A0 = 2.f * PI * i / 28.f, A1 = 2.f * PI * (i + 1) / 28.f;
				DrawLine(P.X + R * FMath::Cos(A0), P.Y + R * FMath::Sin(A0), P.X + R * FMath::Cos(A1), P.Y + R * FMath::Sin(A1), C, 2.f);
			}
			Label(FString::FromInt(N), FMath::Min(P.X + R + 5.f, X0 + MapS - 22.f), P.Y - 9.f);
		}
	}
	for (const FVector& Mk : Mondo->GetMissionMarks())
	{
		const FVector2D P = ToScreen(Mk.X, Mk.Y);
		const FLinearColor C = Mk.Z >= 2 ? FLinearColor(0.8f, 0.f, 0.f) : Mk.Z >= 0 ? FLinearColor(0.85f, 0.4f, 0.f) : FLinearColor(0.1f, 0.1f, 0.1f);
		DrawLine(P.X - 7.f, P.Y - 7.f, P.X + 7.f, P.Y + 7.f, C, 2.5f);
		DrawLine(P.X - 7.f, P.Y + 7.f, P.X + 7.f, P.Y - 7.f, C, 2.5f);
	}
	Label(FString::Printf(TEXT("rotta volata in blu, colpi con la croce   lato %.0f km"), Span / 1000.0), X0 + 6.f, Y + MapS - 22.f * S);

	// A destra: il conto dei punti, i dati del volo, l'analisi, la cronologia.
	const float Xr = X0 + MapS + W * 0.03f, Wr = W - Xr - X0, Lh = 21.f * S;
	float Yr = Y;
	auto Title = [&](const TCHAR* T) { DrawText(T, Head, Xr, Yr, Font, S * 0.95f); Yr += Lh; };
	auto Points = [&](const TCHAR* Label, int32 V, bool bTotal = false) {
		if (V == 0 && !bTotal) return;
		DrawText(Label, bTotal ? Txt : Dim, Xr + 10.f * S, Yr, Font, S * (bTotal ? 1.0f : 0.9f));
		DrawText(FString::Printf(TEXT("%+d"), V), V > 0 ? Good : V < 0 ? Bad : Txt, Xr + Wr * 0.36f, Yr, Font, S * (bTotal ? 1.0f : 0.9f));
		Yr += Lh * 0.95f;
	};
	const float YTop = Yr;
	Title(TEXT("PUNTI"));
	Points(TEXT("obiettivi"), D.pointsTasks);
	Points(TEXT("bersagli colpiti"), D.pointsHits);
	Points(TEXT("missione compiuta"), D.pointsBonus);
	Points(TEXT("violazioni"), D.pointsViolations);
	Points(TEXT("perdite"), D.pointsLosses);
	DrawLine(Xr + 10.f * S, Yr, Xr + Wr * 0.44f, Yr, Dim, 1.f);
	Yr += 3.f * S;
	Points(TEXT("TOTALE"), D.pointsNet, true);
	const float YAfterPoints = Yr;
	// Dati del volo, nella colonna accanto.
	{
		const float Xf = Xr + Wr * 0.50f;
		float Yf = YTop;
		DrawText(TEXT("IL VOLO"), Head, Xf, Yf, Font, S * 0.95f);
		Yf += Lh;
		auto Stat = [&](const TCHAR* Label, const FString& V, const FLinearColor& C) {
			DrawText(Label, Dim, Xf + 10.f * S, Yf, Font, S * 0.9f);
			DrawText(V, C, Xf + Wr * 0.27f, Yf, Font, S * 0.9f);
			Yf += Lh * 0.95f;
		};
		const MissionFlight& F = D.flight;
		Stat(TEXT("sortite"), F.dronesExpended > 0 ? FString::Printf(TEXT("%d   droni persi %d   impiegati in attacco %d"), F.sorties, F.dronesLost, F.dronesExpended) : FString::Printf(TEXT("%d   droni persi %d"), F.sorties, F.dronesLost), F.dronesLost > 0 ? Bad : Txt);
		Stat(TEXT("in volo"), FString::Printf(TEXT("%.1f min   %.1f km"), F.flightMin, F.distanceKm), Txt);
		Stat(TEXT("quota massima"), FString::Printf(TEXT("%.0f m dal suolo"), F.maxAglM), Txt);
		Stat(TEXT("collegamento minimo"), FString::Printf(TEXT("%.0f %%"), F.minLinkQuality), F.minLinkQuality < 50 ? Bad : F.minLinkQuality < 80 ? Head : Good);
		Stat(TEXT("video degradato"), FString::Printf(TEXT("%.0f s   disturbo %.0f s"), F.degradedVideoS, F.jammedS), F.degradedVideoS > 30 || F.jammedS > 20 ? Head : Txt);
		Stat(TEXT("batteria"), FString::Printf(TEXT("%.0f mAh"), F.consumedMah), Txt);
		Stat(TEXT("carichi impiegati"), FString::Printf(TEXT("%d   bersagli colpiti %d"), F.loadsDropped, D.targetsHit), Txt);
		Yr = FMath::Max(YAfterPoints, Yf);
	}
	Yr += 8.f * S;
	Title(TEXT("ANALISI"));
	for (const std::string& R : D.remarks)
	{
		const FString Fs = UTF8_TO_TCHAR(R.c_str());
		const FLinearColor C = Fs.Contains(TEXT("violazion")) || Fs.Contains(TEXT("perdut")) ? Bad : Fs.StartsWith(TEXT("Tutti")) || Fs.StartsWith(TEXT("Regole")) ? Good : Txt;
		Yr = DrawWrapped(Fs, Xr + 10.f * S, Yr, Wr - 10.f * S, C, S * 0.88f);
	}
	Yr += 8.f * S;
	Title(TEXT("CRONOLOGIA"));
	for (const DebriefEntry& E : D.timeline)
	{
		if (Yr > H - 80.f * S) { DrawText(TEXT("..."), Dim, Xr + 10.f * S, Yr, Font, S * 0.86f); break; }
		const FLinearColor C = E.kind == 1 ? Good : E.kind == 2 ? Bad : Txt;
		DrawText(FString::Printf(TEXT("%5.1f min"), E.minute), Dim, Xr + 10.f * S, Yr, Font, S * 0.86f);
		if (E.points != 0) DrawText(FString::Printf(TEXT("%+d"), E.points), C, Xr + 90.f * S, Yr, Font, S * 0.86f);
		Yr = DrawWrapped(UTF8_TO_TCHAR(E.text.c_str()), Xr + 150.f * S, Yr, Wr - 150.f * S, C, S * 0.86f);
	}
	DrawLine(X0, H - 52.f * S, W - X0, H - 52.f * S, Line, 1.f);
	DrawText(TEXT("J  chiude        il comando proporrà una nuova missione fra qualche minuto"), Head, X0, H - 40.f * S, Font, S * 1.05f);
}

void AMelHUD::DrawHelp()
{
	const float W = Canvas->ClipX, H = Canvas->ClipY, S = FMath::Max(H / 1080.f, 0.6f) * 1.25f, Lh = 23.f * S;
	UFont* Font = GEngine->GetMediumFont();
	const FLinearColor Head(1.f, 0.8f, 0.35f), Txt(0.9f, 0.92f, 0.95f), Dim(0.6f, 0.63f, 0.68f);
	DrawRect(FLinearColor(0.02f, 0.03f, 0.04f, 0.9f), 0.f, 0.f, W, H);
	struct FRow { const TCHAR* What; const TCHAR* Key; const TCHAR* Pad; };
	static const FRow Rows[] = {
		{TEXT("VOLO"), nullptr, nullptr},
		{TEXT("Gas e imbardata"), TEXT("W S  /  A D"), TEXT("levetta sinistra")},
		{TEXT("Beccheggio e rollio"), TEXT("frecce"), TEXT("levetta destra")},
		{TEXT("Armare (gas in basso, tenere 1 s); da armati disarma"), TEXT("Spazio"), TEXT("grilletto sinistro")},
		{TEXT("Modalità di volo: POSIZIONE, QUOTA, ANGOLO, ACRO"), TEXT("Tab"), TEXT("Y")},
		{TEXT("Raddrizzare il drone capovolto (tenere)"), TEXT("T"), TEXT("X")},
		{TEXT("Spoletta: arma o mette in sicura (tenere)"), TEXT("F"), TEXT("Back + Start")},
		{TEXT("Sgancio del carico, con la spoletta armata"), TEXT("R"), TEXT("grilletto destro")},
		{TEXT("Nel vano del drone madre: armare rilascia l'FPV"), TEXT("Spazio"), TEXT("grilletto sinistro")},
		{TEXT("SCHERMO E RADIO"), nullptr, nullptr},
		{TEXT("Disposizione dell'OSD"), TEXT("O"), TEXT("croce a destra")},
		{TEXT("Modalità della telecamera: giorno, bassa luce"), TEXT("C"), TEXT("croce in su")},
		{TEXT("Canale video"), TEXT("X"), TEXT("croce a sinistra")},
		{TEXT("Telecamera ventrale (guarda in giù) o di volo"), TEXT("V"), TEXT("dorsale destro")},
		{TEXT("Potenza video: 25, 200, 600 mW"), TEXT("P"), TEXT("dorsale sinistro + X")},
		{TEXT("Menu rapido (tenere)"), TEXT("Q"), TEXT("dorsale sinistro")},
		{TEXT("Riquadro dei compiti"), TEXT("G"), TEXT("—")},
		{TEXT("Missione: briefing o debriefing; accetta, rifiuta"), TEXT("J  /  I  U"), TEXT("dorsale sin. + croce giù  /  A  B")},
		{TEXT("STAZIONE DI TERRA"), nullptr, nullptr},
		{TEXT("Aprire e chiudere (il drone resta nella modalità corrente)"), TEXT("M"), TEXT("clic levetta destra")},
		{TEXT("Schede: collegamenti, missione, drone"), TEXT("1  2  3"), TEXT("Back")},
		{TEXT("Zoom della carta; vista larga o sul drone"), TEXT("+  −  /  V"), TEXT("dorsali")},
		{TEXT("Compiti: scegli, accetta, rifiuta"), TEXT("N  Invio  Backspace"), TEXT("Y  A  B")},
		{TEXT("Copertura prevista; rilevamento goniometrico"), TEXT("K  /  B"), TEXT("—")},
		{TEXT("A terra e disarmati: cambia drone, cambia ripetitore"), TEXT("D  /  R"), TEXT("—")},
		{TEXT("A terra e disarmati: nessun carico, carico da sgancio, carica d'urto"), TEXT("L"), TEXT("—")},
		{TEXT("Nel vano del drone madre: salta il trasferimento"), TEXT("T"), TEXT("—")},
	};
	const float X0 = W * 0.12f, X1 = W * 0.56f, X2 = W * 0.73f;
	float Y = H * 0.06f;
	DrawText(TEXT("COMANDI"), Head, X0, Y, Font, S * 1.5f);
	DrawText(TEXT("H o Start chiude"), Dim, X2, Y + 8.f * S, Font, S);
	Y += Lh * 2.2f;
	DrawText(TEXT("tastiera"), Dim, X1, Y, Font, S);
	DrawText(TEXT("pad"), Dim, X2, Y, Font, S);
	Y += Lh * 1.2f;
	for (const FRow& R : Rows)
	{
		if (!R.Key)
		{
			Y += Lh * 0.5f;
			DrawText(R.What, Head, X0, Y, Font, S);
			DrawRect(FLinearColor(1.f, 0.8f, 0.35f, 0.4f), X0, Y + Lh, W * 0.76f, 1.f);
			Y += Lh * 1.3f;
			continue;
		}
		DrawText(R.What, Txt, X0, Y, Font, S);
		DrawText(R.Key, Txt, X1, Y, Font, S);
		DrawText(R.Pad, Txt, X2, Y, Font, S);
		Y += Lh;
	}
}

// ---------------------------------------------------------------- Stazione di terra Orvel GCS

namespace
{
	constexpr double kSide = 32004.0;
	// Colori con significato fisso (design/05 §6).
	const FLinearColor kOurs(0.30f, 0.62f, 1.f), kEnemy(1.f, 0.52f, 0.10f), kCivil(0.78f, 0.50f, 0.98f), kGood(0.35f, 0.9f, 0.4f), kWarn(1.f, 0.85f, 0.2f),
		kBad(1.f, 0.3f, 0.25f), kText(0.88f, 0.9f, 0.92f), kDim(0.55f, 0.58f, 0.62f), kPanel(0.045f, 0.055f, 0.07f, 0.97f), kLine(0.2f, 0.24f, 0.3f);

	// Reticolo di fantasia ZRV a quadrati di 1 km: "ZRV 41 27 · 4512 7731" (quadrato, poi decimetri dentro il quadrato).
	FString Zrv(double X, double Y)
	{
		const int32 Kx = FMath::Clamp(static_cast<int32>(X / 1000.0), 0, 32), Ky = FMath::Clamp(static_cast<int32>(Y / 1000.0), 0, 32);
		return FString::Printf(TEXT("ZRV %02d %02d \u00B7 %04d %04d"), 30 + Kx, 20 + Ky, static_cast<int32>(FMath::Fmod(FMath::Max(X, 0.0), 1000.0) * 10.0),
							   static_cast<int32>(FMath::Fmod(FMath::Max(Y, 0.0), 1000.0) * 10.0));
	}

	// Taglia un segmento sul rettangolo (Liang–Barsky). Falso se è tutto fuori.
	bool ClipSegment(FVector2D& A, FVector2D& B, float X0, float Y0, float X1, float Y1)
	{
		float T0 = 0.f, T1 = 1.f;
		const float Dx = B.X - A.X, Dy = B.Y - A.Y;
		const float P[4] = {-Dx, Dx, -Dy, Dy}, Q[4] = {static_cast<float>(A.X) - X0, X1 - static_cast<float>(A.X), static_cast<float>(A.Y) - Y0, Y1 - static_cast<float>(A.Y)};
		for (int i = 0; i < 4; ++i)
		{
			if (FMath::IsNearlyZero(P[i])) { if (Q[i] < 0) return false; continue; }
			const float R = Q[i] / P[i];
			if (P[i] < 0) T0 = FMath::Max(T0, R); else T1 = FMath::Min(T1, R);
			if (T0 > T1) return false;
		}
		const FVector2D A0 = A;
		A = A0 + FVector2D(Dx, Dy) * T0;
		B = A0 + FVector2D(Dx, Dy) * T1;
		return true;
	}

	FLinearColor Heat(float Dbm)   // cascata dello spettro: dal fondo (−104 dBm) ai segnali forti (−45 dBm)
	{
		const float T = FMath::Clamp((Dbm + 104.f) / 59.f, 0.f, 1.f);
		return T < 0.5f ? FMath::Lerp(FLinearColor(0.02f, 0.03f, 0.10f), FLinearColor(0.1f, 0.6f, 0.75f), T * 2.f)
						: FMath::Lerp(FLinearColor(0.1f, 0.6f, 0.75f), FLinearColor(1.f, 0.85f, 0.2f), (T - 0.5f) * 2.f);
	}
}

void AMelHUD::DrawGcs(const AMelDronePawn* Pawn, const UMelWorldSubsystem* Mondo)
{
	using namespace mel::world;
	const World& Wd = *Mondo->GetMelWorld();
	const FMelGcsData& G = Pawn->GetGcs();
	const float W = Canvas->ClipX, H = Canvas->ClipY, S = FMath::Max(H / 1080.f, 0.6f);
	UFont* Font = GEngine->GetMediumFont();
	if (!MapTexture) MapTexture = LoadObject<UTexture2D>(nullptr, TEXT("/Game/HUD/T_Carta.T_Carta"));
	// Tasti: più e meno (o i dorsali del pad) per l'ingrandimento, F per seguire il drone o vedere tutta la carta.
	if (PlayerOwner)
	{
		if (PlayerOwner->WasInputKeyJustPressed(EKeys::Equals) || PlayerOwner->WasInputKeyJustPressed(EKeys::Add) || PlayerOwner->WasInputKeyJustPressed(EKeys::Gamepad_RightShoulder)) ZoomIndex = FMath::Min(ZoomIndex + 1, 4);
		if (PlayerOwner->WasInputKeyJustPressed(EKeys::Hyphen) || PlayerOwner->WasInputKeyJustPressed(EKeys::Subtract) || PlayerOwner->WasInputKeyJustPressed(EKeys::Gamepad_LeftShoulder)) ZoomIndex = FMath::Max(ZoomIndex - 1, 0);
		if (PlayerOwner->WasInputKeyJustPressed(EKeys::V)) bFollowDrone = !bFollowDrone;
	}
	auto Text = [&](const FString& T, float X, float Y, const FLinearColor& C, float Scale = 1.f) { DrawText(T, C, X, Y, Font, S * Scale); };
	DrawRect(kPanel, 0, 0, W, H);

	// ---- Carta
	const float Strip = 118.f * S, Pad = 10.f * S, MapS = H - Strip - 2 * Pad, Mx0 = Pad, My0 = Pad, Mx1 = Mx0 + MapS, My1 = My0 + MapS;
	static const double Spans[] = {kSide, 16000.0, 8000.0, 4000.0, 2000.0};
	const double Span = Spans[ZoomIndex];
	const FVector2D Focus = bFollowDrone ? G.Drone : FVector2D((G.Drone.X + G.Station.X) * 0.5, (G.Drone.Y + G.Station.Y) * 0.5);
	const double Cx = FMath::Clamp(Focus.X, Span * 0.5, kSide - Span * 0.5), Cy = FMath::Clamp(Focus.Y, Span * 0.5, kSide - Span * 0.5);
	const double Wx0 = Cx - Span * 0.5, Wy1 = Cy + Span * 0.5;
	auto ToScreen = [&](double X, double Y) { return FVector2D(Mx0 + (X - Wx0) / Span * MapS, My0 + (Wy1 - Y) / Span * MapS); };
	auto Inside = [&](const FVector2D& P) { return P.X >= Mx0 && P.X <= Mx1 && P.Y >= My0 && P.Y <= My1; };
	auto Line = [&](double Ax, double Ay, double Bx, double By, const FLinearColor& C, float Thick)
	{
		FVector2D A = ToScreen(Ax, Ay), B = ToScreen(Bx, By);
		if (ClipSegment(A, B, Mx0, My0, Mx1, My1)) DrawLine(A.X, A.Y, B.X, B.Y, C, Thick);
	};
	auto Circle = [&](double X, double Y, double R, const FLinearColor& C, float Thick)
	{
		for (int i = 0; i < 32; ++i)
		{
			const double A0 = i * PI / 16.0, A1 = (i + 1) * PI / 16.0;
			Line(X + R * FMath::Cos(A0), Y + R * FMath::Sin(A0), X + R * FMath::Cos(A1), Y + R * FMath::Sin(A1), C, Thick);
		}
	};
	auto Marker = [&](double X, double Y, const FLinearColor& C, float Half, const FString& Label)
	{
		const FVector2D P = ToScreen(X, Y);
		if (!Inside(P)) return;
		DrawRect(FLinearColor::Black, P.X - Half - 1.5f, P.Y - Half - 1.5f, 2 * Half + 3.f, 2 * Half + 3.f);
		DrawRect(C, P.X - Half, P.Y - Half, 2 * Half, 2 * Half);
		if (!Label.IsEmpty())
		{
			DrawText(Label, FLinearColor::Black, P.X + Half + 5.f, P.Y - 8.f * S + 1.f, Font, S * 0.95f);
			DrawText(Label, C, P.X + Half + 4.f, P.Y - 8.f * S, Font, S * 0.95f);
		}
	};
	if (MapTexture && MapTexture->GetResource())
		DrawTexture(MapTexture, Mx0, My0, MapS, MapS, static_cast<float>(Wx0 / kSide), static_cast<float>(1.0 - Wy1 / kSide), static_cast<float>(Span / kSide),
					static_cast<float>(Span / kSide), FLinearColor(0.82f, 0.82f, 0.82f, 1.f), BLEND_Opaque);
	else
		DrawRect(FLinearColor(0.75f, 0.73f, 0.66f), Mx0, My0, MapS, MapS);
	// Copertura prevista: solo dove NON va bene (giallo video degradato, arancione video perso, rosso comando perso).
	if (G.Coverage.Nx > 0)
	{
		static const FLinearColor Cov[4] = {FLinearColor(0, 0, 0, 0), FLinearColor(1.f, 0.9f, 0.1f, 0.30f), FLinearColor(1.f, 0.5f, 0.05f, 0.38f), FLinearColor(0.9f, 0.1f, 0.1f, 0.45f)};
		const auto& C = G.Coverage;
		for (int32 j = 0; j < C.Ny; ++j)
			for (int32 i = 0; i < C.Nx; ++i)
			{
				const uint8 St = C.State[j * C.Nx + i];
				if (St == 0 || St > 3) continue;
				FVector2D A = ToScreen(C.X0 + i * C.Cell, C.Y0 + (j + 1) * C.Cell), B = ToScreen(C.X0 + (i + 1) * C.Cell, C.Y0 + j * C.Cell);
				A.X = FMath::Max<double>(A.X, Mx0); A.Y = FMath::Max<double>(A.Y, My0); B.X = FMath::Min<double>(B.X, Mx1); B.Y = FMath::Min<double>(B.Y, My1);
				if (B.X > A.X && B.Y > A.Y) DrawRect(Cov[St], A.X, A.Y, B.X - A.X, B.Y - A.Y);
			}
	}
	// Reticolo ZRV: linee ogni chilometro (ogni due sopra i 16 km), numeri sul bordo.
	{
		const int32 Step = Span > 16000.0 ? 4 : Span > 8000.0 ? 2 : 1;
		const FLinearColor GridC(0.f, 0.f, 0.f, 0.28f);
		for (int32 K = 0; K <= 32; K += Step)
		{
			const double V = K * 1000.0;
			Line(V, 0, V, kSide, GridC, 1.f);
			Line(0, V, kSide, V, GridC, 1.f);
			const FVector2D Px = ToScreen(V, Wy1), Py = ToScreen(Wx0, V);
			if (Px.X > Mx0 + 4 && Px.X < Mx1 - 24) DrawText(FString::Printf(TEXT("%02d"), 30 + K), FLinearColor(0.f, 0.f, 0.f, 0.75f), Px.X + 3.f, My0 + 2.f, Font, S * 0.8f);
			if (Py.Y > My0 + 16 && Py.Y < My1 - 4) DrawText(FString::Printf(TEXT("%02d"), 20 + K), FLinearColor(0.f, 0.f, 0.f, 0.75f), Mx0 + 3.f, Py.Y - 14.f * S, Font, S * 0.8f);
		}
	}
	// Linea di contatto (com'è adesso) e località.
	{
		const auto& Fr = Wd.network().front();
		for (size_t i = 0; i + 1 < Fr.size(); ++i) Line(Fr[i].first, Fr[i].second, Fr[i + 1].first, Fr[i + 1].second, kEnemy, 3.f);
		for (const Place& P : Wd.network().places())
		{
			const FVector2D Sp = ToScreen(P.x, P.y);
			if (!Inside(Sp) || Sp.X > Mx1 - 90.f * S) continue;
			const FString Name = UTF8_TO_TCHAR(P.name.c_str());
			DrawText(Name, FLinearColor(1.f, 1.f, 1.f, 0.9f), Sp.X + 7.f, Sp.Y - 18.f * S + 1.f, Font, S * 1.05f);
			DrawText(Name, FLinearColor(0.05f, 0.05f, 0.05f), Sp.X + 6.f, Sp.Y - 18.f * S, Font, S * 1.05f);
		}
	}
	// Ciò che la stazione sa: compiti (zone gialle), convogli dell'Unione, pattuglie MOI, disturbatori nostri e quelli
	// avversari già localizzati.
	int32 SelLine = -1;
	const TArray<FString> TaskLines = Mondo->GetTaskLines(SelLine);
	{
		int32 i = 0;
		for (const Task& T : Wd.tasks().tasks())
		{
			const FLinearColor C = i == SelLine ? FLinearColor(1.f, 1.f, 0.5f) : (T.state == TaskState::Accettato ? kGood : kWarn);
			Circle(T.x, T.y, FMath::Max(T.radius, 150.0), C, i == SelLine ? 3.f : 2.f);
			Marker(T.x, T.y, C, 3.f * S, FString::Printf(TEXT("%d"), i + 1));
			++i;
		}
		for (const Convoy& C : Wd.logistics().convoys())
			if (C.side == 'U') Marker(C.x, C.y, kOurs, 3.5f * S, TEXT("convoglio"));
		for (const auto& P : Wd.settlements().pawns())
			if (P.kind == PawnKind::Moi) Marker(P.x, P.y, kCivil, 3.5f * S, TEXT("MOI"));
		for (const ElectronicActor& A : Wd.electronic().actors())
		{
			if (A.kind != ActorKind::Disturbatore) continue;
			if (A.side == 'U') Marker(A.x, A.y, kOurs, 2.5f * S, FString());
			else if (A.detected) Marker(A.x, A.y, kEnemy, 4.f * S, FString::Printf(TEXT("disturbatore %s"), UTF8_TO_TCHAR(bandName(A.band))));
		}
	}
	// Goniometria: linee di rilevamento (con il ventaglio dell'incertezza) e incrocio, se c'è.
	for (const FMelGcsData::FBearing& Bg : G.Bearings)
	{
		const double Len = 20000.0;
		for (double Off : {0.0, static_cast<double>(Bg.SigmaDeg), -static_cast<double>(Bg.SigmaDeg)})
		{
			const double A = FMath::DegreesToRadians(Bg.AzimuthDeg + Off);
			Line(Bg.From.X, Bg.From.Y, Bg.From.X + Len * FMath::Cos(A), Bg.From.Y + Len * FMath::Sin(A), FLinearColor(1.f, 0.52f, 0.10f, Off == 0.0 ? 0.95f : 0.4f), Off == 0.0 ? 2.5f : 1.f);
		}
		const double A = FMath::DegreesToRadians(Bg.AzimuthDeg);
		const FVector2D Lp = ToScreen(Bg.From.X + Span * 0.2 * FMath::Cos(A), Bg.From.Y + Span * 0.2 * FMath::Sin(A));
		if (Inside(Lp)) DrawText(Bg.Band, kEnemy, Lp.X + 4.f, Lp.Y, Font, S * 0.85f);
	}
	if (G.bFix)
	{
		const double Fa = FMath::DegreesToRadians(G.FixAngleDeg);
		for (int i = 0; i < 32; ++i)
		{
			auto Pt = [&](double T) { const double Ex = G.FixMajorM * FMath::Cos(T), Ey = G.FixMinorM * FMath::Sin(T);
				return FVector2D(G.FixPos.X + Ex * FMath::Cos(Fa) - Ey * FMath::Sin(Fa), G.FixPos.Y + Ex * FMath::Sin(Fa) + Ey * FMath::Cos(Fa)); };
			const FVector2D P0 = Pt(i * PI / 16.0), P1 = Pt((i + 1) * PI / 16.0);
			Line(P0.X, P0.Y, P1.X, P1.Y, kEnemy, 2.5f);
		}
		Marker(G.FixPos.X, G.FixPos.Y, kEnemy, 4.f * S, TEXT("emittente stimata"));
	}
	// Traccia di volo, stazione con il fascio delle antenne, drone con la prua.
	{
		const int32 N = G.Track.Num(), Stride = FMath::Max(1, N / 400);
		for (int32 i = Stride; i < N; i += Stride) Line(G.Track[i - Stride].X, G.Track[i - Stride].Y, G.Track[i].X, G.Track[i].Y, kOurs, 2.f);
		const double Ya = FMath::DegreesToRadians(G.StationYawDeg), Beam = Span * 0.12;
		for (double Off : {-0.26, 0.26}) Line(G.Station.X, G.Station.Y, G.Station.X + Beam * FMath::Cos(Ya + Off), G.Station.Y + Beam * FMath::Sin(Ya + Off), FLinearColor(0.3f, 0.62f, 1.f, 0.7f), 1.5f);
		Marker(G.Station.X, G.Station.Y, kOurs, 5.f * S, TEXT("stazione"));
		if (!G.RelayName.IsEmpty())
		{
			Line(G.Station.X, G.Station.Y, G.RelayPos.X, G.RelayPos.Y, FLinearColor(0.3f, 0.62f, 1.f, 0.6f), 1.5f);
			Line(G.RelayPos.X, G.RelayPos.Y, G.Drone.X, G.Drone.Y, FLinearColor(0.3f, 0.62f, 1.f, 0.6f), 1.5f);
			Marker(G.RelayPos.X, G.RelayPos.Y, G.bRelayWorking ? kOurs : kBad, 4.5f * S, G.RelayName);
			if (G.bMother)
				for (int32 k = 0; k < 24; ++k)   // l'orbita assegnata, raggio 600 m
				{
					const double A0 = k * UE_DOUBLE_TWO_PI / 24.0, A1 = (k + 1) * UE_DOUBLE_TWO_PI / 24.0;
					Line(G.MotherOrbit.X + 600.0 * FMath::Cos(A0), G.MotherOrbit.Y + 600.0 * FMath::Sin(A0), G.MotherOrbit.X + 600.0 * FMath::Cos(A1), G.MotherOrbit.Y + 600.0 * FMath::Sin(A1), FLinearColor(0.3f, 0.62f, 1.f, 0.5f), 1.f);
				}
		}
		if (G.bFiber && !G.bFiberIntact) Marker(G.FiberBreakPoint.X, G.FiberBreakPoint.Y, kBad, 4.5f * S, TEXT("rottura della fibra"));
		const double Ha = FMath::DegreesToRadians(G.HeadingDeg), L = Span * 0.022;
		const FVector2D Nose(G.Drone.X + L * FMath::Cos(Ha), G.Drone.Y + L * FMath::Sin(Ha));
		for (double Off : {2.5, -2.5}) Line(Nose.X, Nose.Y, G.Drone.X + L * 0.8 * FMath::Cos(Ha + Off), G.Drone.Y + L * 0.8 * FMath::Sin(Ha + Off), FLinearColor::Black, 5.f);
		for (double Off : {2.5, -2.5}) Line(Nose.X, Nose.Y, G.Drone.X + L * 0.8 * FMath::Cos(Ha + Off), G.Drone.Y + L * 0.8 * FMath::Sin(Ha + Off), G.bLinkValid ? FLinearColor(0.45f, 0.8f, 1.f) : kBad, 3.f);
	}
	// Cornice e intestazione della carta.
	DrawLine(Mx0, My0, Mx1, My0, kLine, 2.f); DrawLine(Mx1, My0, Mx1, My1, kLine, 2.f); DrawLine(Mx1, My1, Mx0, My1, kLine, 2.f); DrawLine(Mx0, My1, Mx0, My0, kLine, 2.f);
	DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.7f), Mx0, My1 - 26.f * S, MapS, 26.f * S);
	Text(FString::Printf(TEXT("Drone %s   lato %.0f km   %s   +/- zoom   V %s   K copertura%s   B rilevamento"), *Zrv(G.Drone.X, G.Drone.Y), Span / 1000.0,
						 G.bLinkValid ? TEXT("telemetria attiva") : TEXT("TELEMETRIA PERSA"), bFollowDrone ? TEXT("vista larga") : TEXT("segui il drone"),
						 G.Coverage.Nx > 0 ? *FString::Printf(TEXT(" (%.0f m)"), G.Coverage.AltitudeAgl) : TEXT("")),
		 Mx0 + 8.f * S, My1 - 22.f * S, G.bLinkValid ? kText : kBad);

	// ---- Pannelli a destra
	const float Px0 = Mx1 + 14.f * S, Pw = W - Px0 - Pad, Lh = 21.f * S;
	float Y = Pad;
	auto Title = [&](const TCHAR* T)
	{
		DrawRect(kLine, Px0, Y + Lh - 3.f, Pw, 1.5f);
		Text(T, Px0, Y, FLinearColor(0.6f, 0.75f, 0.95f), 1.05f);
		Y += Lh * 1.25f;
	};
	auto Row = [&](const FString& L, const FString& V, const FLinearColor& C)
	{
		Text(L, Px0, Y, kDim);
		Text(V, Px0 + 190.f * S, Y, C);
		Y += Lh;
	};
	auto Graph = [&](const TArray<float>& A, float Lo, float Hi, const FLinearColor& C, const TCHAR* Label, float Gh)
	{
		DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.5f), Px0, Y, Pw, Gh);
		for (int32 i = 1; i < A.Num(); ++i)
		{
			const float X0 = Px0 + Pw * (i - 1) / 119.f, X1 = Px0 + Pw * i / 119.f;
			const float V0 = FMath::Clamp((A[i - 1] - Lo) / (Hi - Lo), 0.f, 1.f), V1 = FMath::Clamp((A[i] - Lo) / (Hi - Lo), 0.f, 1.f);
			DrawLine(X0, Y + Gh * (1.f - V0), X1, Y + Gh * (1.f - V1), C, 2.f);
		}
		Text(Label, Px0 + 4.f, Y + 2.f, kDim, 0.8f);
		Y += Gh + 6.f * S;
	};
	Text(FString::Printf(TEXT("ORVEL GCS      %s"), *Mondo->GetWorldLine()), Px0, Y, kText, 1.05f);
	Y += Lh * 1.4f;

	// Schede: 1 collegamenti, 2 missione, 3 drone.
	{
		static const TCHAR* Names[] = {TEXT("1 COLLEGAMENTI"), TEXT("2 MISSIONE"), TEXT("3 DRONE")};
		float Tx = Px0;
		for (int32 i = 0; i < 3; ++i)
		{
			const bool bOn = i == G.Page;
			DrawRect(bOn ? FLinearColor(0.16f, 0.24f, 0.36f) : FLinearColor(0.f, 0.f, 0.f, 0.4f), Tx, Y, 170.f * S, Lh * 1.2f);
			Text(Names[i], Tx + 10.f * S, Y + 3.f * S, bOn ? kText : kDim);
			Tx += 176.f * S;
		}
		Y += Lh * 1.7f;
	}
	if (G.Page == 0)
	{
	Title(TEXT("COLLEGAMENTI"));
	if (G.bFiber)
	{
		const float Frac = G.FiberBreakTensionN > 0 ? G.FiberTensionN / G.FiberBreakTensionN : 0.f;
		Row(TEXT("Fibra ottica"), G.bFiberIntact ? FString(TEXT("INTERA   comando e video sul cavo, nessuna emissione")) : FString::Printf(TEXT("ROTTA (%s) a %.0f m di cavo"), *G.FiberBreakCause, G.FiberBreakDistanceM),
			G.bFiberIntact ? kGood : kBad);
		Row(TEXT("Srotolata"), FString::Printf(TEXT("%.0f m a %.0f m/s   rimasti %.1f km"), G.FiberPaidM, G.FiberSpeed, G.FiberLeftM / 1000.f), G.FiberLeftM < 1000.f ? kWarn : kText);
		Row(TEXT("Tensione"), FString::Printf(TEXT("%.1f N (massima %.1f, rottura a %.0f)   appoggi %d"), G.FiberTensionN, G.FiberMaxTensionN, G.FiberBreakTensionN, G.FiberSnags),
			Frac > 0.7f ? kBad : Frac > 0.4f ? kWarn : kGood);
	}
	else if (!G.RelayName.IsEmpty())
	{
		Row(TEXT("Catena in uso"), G.bViaRelay ? FString(TEXT("via ripetitore")) : G.bRelayWorking ? FString(TEXT("diretta (il ripetitore è pronto)")) : FString(TEXT("diretta (il ripetitore è perso)")), G.bViaRelay ? kOurs : kText);
		if (G.bMother)
		{
			Row(TEXT("Drone madre"), FString::Printf(TEXT("%s   %s   %.0f m dal suolo, %.0f m/s   autonomia %.1f h"), *G.RelayName, !G.bRelayWorking ? TEXT("CADUTO") : G.bMotherOrbit ? TEXT("in orbita") : *FString::Printf(TEXT("in trasferimento, %.1f km all'orbita"), G.MotherToOrbitM / 1000.f),
				G.MotherAglM, G.MotherSpeed, G.MotherEnduranceS / 3600.f), G.bRelayWorking ? kGood : kBad);
			Row(TEXT("Orbita"), G.MotherTask.IsEmpty() ? FString(TEXT("di attesa dietro Yavalivtsi (nessun compito accettato)")) : FString::Printf(TEXT("a %.1f km dalla zona di \"%s\""), G.MotherOrbitToTaskM / 1000.f, *G.MotherTask), G.MotherTask.IsEmpty() ? kDim : kText);
			Row(TEXT("Linea di contatto"), G.MotherOwnSideM >= 600.f ? FString::Printf(TEXT("orbita dalla nostra parte, a %.1f km"), G.MotherOwnSideM / 1000.f)
										   : G.MotherOwnSideM >= -600.f ? FString(TEXT("orbita A CAVALLO della linea")) : FString::Printf(TEXT("orbita OLTRE la linea di %.1f km"), -G.MotherOwnSideM / 1000.f),
				G.MotherOwnSideM >= 600.f ? kGood : G.MotherOwnSideM >= -600.f ? kWarn : kBad);
			Row(TEXT("Esposizione"), !G.bRelayWorking ? FString(TEXT("velivolo perso")) : FString::Printf(TEXT("%.0f %%   %s   %s"), G.MotherExposure * 100.f,
					G.MotherNowOwnSideM >= 1000.f ? TEXT("al sicuro dalla nostra parte") : G.MotherNowOwnSideM >= 0.f ? TEXT("a ridosso della linea") : *FString::Printf(TEXT("%.1f km oltre la linea"), -G.MotherNowOwnSideM / 1000.f),
					G.MotherLossInS >= 0.f ? *FString::Printf(TEXT("perso fra %.0f min"), FMath::CeilToFloat(G.MotherLossInS / 60.f)) : TEXT("in calo")),
				!G.bRelayWorking || G.MotherExposure > 0.7f ? kBad : G.MotherExposure > 0.3f ? kWarn : kGood);
			if (G.bRelayWorking)
			{
				Row(TEXT("Difesa aerea avversaria"), G.MotherAirDefenceM < 0.f ? FString(TEXT("nessuna in servizio nella zona")) : FString::Printf(TEXT("in servizio a %.1f km dal velivolo%s"), G.MotherAirDefenceM / 1000.f,
					G.MotherAirDefenceM < 6000.f ? TEXT(": l'esposizione cresce") : TEXT("")), G.MotherAirDefenceM >= 0.f && G.MotherAirDefenceM < 6000.f ? kBad : kText);
				Row(TEXT("Goniometri avversari"), G.MotherNearestDfM < 0.f ? FString(TEXT("nessuno attivo: le emissioni non pesano")) : FString::Printf(TEXT("il più vicino a %.1f km dal velivolo%s"), G.MotherNearestDfM / 1000.f, G.bViaRelay ? TEXT("") : TEXT("   (non sta ripetendo)")),
					G.MotherNearestDfM >= 0.f && G.MotherNearestDfM < 3000.f && G.bViaRelay ? kBad : G.MotherNearestDfM >= 0.f && G.MotherNearestDfM < 8000.f && G.bViaRelay ? kWarn : kText);
			}
			Row(TEXT("Carico"), G.bLoadFalling ? FString(TEXT("sganciato, in caduta")) : G.bPayload ? FString::Printf(TEXT("%s da %.1f kg, %s (a terra: L lo cambia)"), G.bStrike ? TEXT("carica d'urto") : TEXT("da sgancio"), G.PayloadKg, G.bFuse ? TEXT("ARMATO") : TEXT("in sicura"))
																	  : FString(TEXT("nessuno (a terra e disarmati: L monta il carico da sgancio o la carica d'urto)")), G.bFuse && G.bPayload ? FLinearColor(1.f, 0.4f, 0.3f) : FLinearColor(0.9f, 0.92f, 0.95f));
			if (G.bCarried) Row(TEXT("Vano"), G.bMotherOrbit ? FString(TEXT("FPV a bordo: armare per il rilascio")) : FString(TEXT("FPV a bordo: armare per il rilascio, T salta il trasferimento")), kWarn);
		}
		else
		Row(TEXT("Ripetitore"), FString::Printf(TEXT("%s   %s"), *G.RelayName, !G.bRelayWorking ? TEXT("FUORI SERVIZIO") : G.RelayLeftS > 1e8f ? TEXT("alimentato dal cavo") : *FString::Printf(TEXT("batteria per %.1f h"), G.RelayLeftS / 3600.f)),
			G.bRelayWorking ? kGood : kBad);
		Row(TEXT("Tratta stazione\u2013ripetitore"), FString::Printf(TEXT("comando LQ %.0f %%   video SNR %.0f dB"), G.RelayHopLq[0], G.RelayHopVideoSnr[1]), G.RelayHopLq[0] > 80 ? kGood : kWarn);
		Row(TEXT("Tratta ripetitore\u2013drone"), FString::Printf(TEXT("comando LQ %.0f %%   video SNR %.0f dB"), G.RelayHopLq[1], G.RelayHopVideoSnr[0]), G.RelayHopLq[1] > 80 ? kGood : kWarn);
	}
	if (!G.bFiber)
	Row(TEXT("Comando 868 MHz"), FString::Printf(TEXT("LQ %.0f %%   RSSI %.0f dBm   SNR %.0f dB"), G.Lq, G.Rssi, G.Snr), G.Lq > 80 ? kGood : G.Lq > 40 ? kWarn : kBad);
	if (!G.bFiber)
	Row(TEXT("Video 5,8 GHz"), FString::Printf(TEXT("SNR %.0f dB   canale %s   %s"), G.VideoSnr, *G.VtxChannel, G.VideoNoise < 0.15f ? TEXT("pulito") : G.VideoNoise < 0.5f ? TEXT("disturbato") : TEXT("debole")),
		G.VideoNoise < 0.15f ? kGood : G.VideoNoise < 0.5f ? kWarn : kBad);
	Row(TEXT("Distanza"), FString::Printf(TEXT("%.0f m   antenne a %03.0f\u00B0 (inseguitore)"), G.Distance, FMath::Fmod(450.0 - G.StationYawDeg, 360.0)), kText);
	Row(TEXT("Disturbo"), G.bJammed ? FString::Printf(TEXT("SUL COMANDO   %.0f dBm"), G.Interference) : FString(TEXT("nessuno sul comando")), G.bJammed ? kBad : kGood);
	Row(TEXT("OSD e telecamera"), FString::Printf(TEXT("%s   %s"), *G.OsdPreset, *G.CameraMode), kText);
	Graph(G.LqHistory, 0.f, 100.f, kGood, TEXT("LQ, ultimi 60 s"), 44.f * S);
	Graph(G.VideoHistory, 0.f, 45.f, kOurs, TEXT("SNR del video, ultimi 60 s"), 44.f * S);

	Title(TEXT("ANALIZZATORE DI SPETTRO"));
	{
		const int32 Nb = G.Bands.Num();
		const float Gap = 8.f * S, Bw = Nb > 0 ? (Pw - Gap * (Nb - 1)) / Nb : Pw, Sh = 58.f * S, Wh = 5.f * S;
		for (int32 b = 0; b < Nb; ++b)
		{
			const FMelGcsData::FBand& B = G.Bands[b];
			const float X0 = Px0 + b * (Bw + Gap);
			DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.55f), X0, Y, Bw, Sh);
			const int32 Bins = B.Dbm.Num();
			for (int32 i = 0; i < Bins; ++i)
			{
				const float T = FMath::Clamp((B.Dbm[i] + 104.f) / 59.f, 0.f, 1.f);
				if (T > 0.01f) DrawRect(Heat(B.Dbm[i]), X0 + Bw * i / Bins, Y + Sh * (1.f - T), Bw / Bins + 0.5f, Sh * T);
			}
			for (int32 r = 0; r < B.Waterfall.Num(); ++r)
				for (int32 i = 0; i < B.Waterfall[r].Num(); ++i)
					DrawRect(Heat(B.Waterfall[r][i]), X0 + Bw * i / Bins, Y + Sh + 2.f + r * Wh, Bw / Bins + 0.5f, Wh);
			Text(B.Name, X0 + 3.f, Y + 2.f, kText, 0.78f);
			Text(FString::Printf(TEXT("%.0f\u2013%.0f MHz"), B.LowMhz, B.HighMhz), X0 + 3.f, Y + Sh + 14 * Wh + 4.f, kDim, 0.75f);
		}
		if (Nb == 0) Text(TEXT("in ascolto\u2026"), Px0, Y, kDim);
		Y += Sh + 14 * Wh + 26.f * S;
	}

	Title(TEXT("RISCHIO DI LOCALIZZAZIONE (stima)"));
	{
		const bool bSoon = G.TimeToLocateS < 600.f;
		Row(TEXT("Su questa posizione"), FString::Printf(TEXT("%.0f min"), G.TimeOnPositionS / 60.f), kText);
		Row(TEXT("Errore stimato"), G.RiskErrorM > 5e4f ? FString(TEXT("non ancora uditi")) : FString::Printf(TEXT("%.0f m"), G.RiskErrorM), G.RiskErrorM < 150.f ? kBad : G.RiskErrorM < 600.f ? kWarn : kGood);
		Row(TEXT("Localizzati fra"), G.TimeToLocateS > 1e8f ? FString(TEXT("\u2014")) : FString::Printf(TEXT("%.0f min%s"), G.TimeToLocateS / 60.f, bSoon ? TEXT("   SPOSTARSI") : TEXT("")), bSoon ? kBad : kText);
	}

	}
	else if (G.Page == 1)
	{
	{
		int32 Pts = 0, Done = 0, Lost = 0;
		Mondo->GetScore(Pts, Done, Lost);
		Title(TEXT("REPARTO"));
		Row(TEXT("Punteggio"), FString::Printf(TEXT("%+d punti   compiti completati %d   mezzi persi %d"), Pts, Done, Lost), Pts < 0 ? kBad : Pts > 0 ? kGood : kText);
		Y += Lh * 0.4f;
	}
	if (const mel::world::Mission* Ms = Mondo->GetMission())
	{
		Title(TEXT("ORDINE DI MISSIONE   J briefing"));
		const bool bProp = Ms->state == mel::world::MissionState::Proposta;
		Row(FString::Printf(TEXT("«%s»"), UTF8_TO_TCHAR(Ms->code.c_str())), FString::Printf(TEXT("%s   %s   %.1f km per %03.0f°"), UTF8_TO_TCHAR(Ms->title.c_str()),
			bProp ? TEXT("PROPOSTA: J per leggerla, poi I accetta o U rifiuta") : TEXT("IN CORSO"), Ms->distanceKm, Ms->routeDeg), bProp ? kWarn : kGood);
		for (const mel::world::MissionObjective& O : Ms->objectives)
			Row(TEXT("  obiettivo"), FString::Printf(TEXT("%s   [%s]   +%d"), UTF8_TO_TCHAR(O.title.c_str()), UTF8_TO_TCHAR(mel::world::taskStateName(O.state)), O.reward), O.state == TaskState::Completato ? kGood : kText);
		Y += Lh * 0.4f;
	}
	else if (const mel::world::Mission* Last = Mondo->GetLastMission())
	{
		if (Last->debrief.valid)
		{
			Title(TEXT("ULTIMA MISSIONE   J debriefing"));
			Row(FString::Printf(TEXT("«%s»"), UTF8_TO_TCHAR(Last->code.c_str())), FString::Printf(TEXT("%s   giudizio %s   %+d punti"), UTF8_TO_TCHAR(mel::world::missionStateName(Last->state)),
				UTF8_TO_TCHAR(Last->debrief.gradeName.c_str()), Last->debrief.pointsNet), Last->debrief.grade >= 3 ? kGood : kWarn);
			Y += Lh * 0.4f;
		}
	}
	Title(TEXT("COMPITI   N scegli   Invio accetta   Backspace rifiuta"));
	{
		int32 i = 0;
		for (const Task& T : Wd.tasks().tasks())
		{
			if (Y > My1 - Lh * 2) break;
			const bool bSel = i == SelLine;
			const FLinearColor C = bSel ? FLinearColor(1.f, 1.f, 0.5f) : (T.state == TaskState::Accettato ? kGood : kText);
			if (bSel) DrawRect(FLinearColor(1.f, 1.f, 0.5f, 0.10f), Px0 - 4.f, Y - 2.f, Pw + 8.f, Lh * (T.text.empty() ? 2.f : 3.f));
			Text(TaskLines.IsValidIndex(i) ? FString::Printf(TEXT("%d  %s"), i + 1, *TaskLines[i]) : FString(), Px0, Y, C);
			Y += Lh;
			Text(FString::Printf(TEXT("    %s   raggio %.0f m"), *Zrv(T.x, T.y), T.radius), Px0, Y, kDim, 0.9f);
			Y += Lh;
			if (bSel && !T.text.empty())
			{
				Text(FString::Printf(TEXT("    %s"), UTF8_TO_TCHAR(T.text.c_str())), Px0, Y, kDim, 0.9f);
				Y += Lh;
			}
			++i;
		}
		if (i == 0) Text(TEXT("nessun compito dal comando"), Px0, Y, kDim);
	}


		// Lista di controllo prima dell'attacco (design/05 §4.8): ciò che la stazione può verificare da sé, attorno al drone.
		Y = FMath::Max(Y + Lh, My0 + MapS * 0.55f);
		Title(TEXT("REGOLE D'INGAGGIO   attorno al drone"));
		const float Civ = Mondo->GetNearestCivilianM(), Moi = Mondo->GetNearestMoiM();
		double Village = 1e9;
		FString VillageName;
		for (size_t i = 0; i < Wd.settlements().villages().size(); ++i)
		{
			const auto& V = Wd.settlements().villages()[i];
			const Place& P = Wd.network().places()[i];
			const double D = FMath::Sqrt(FMath::Square(P.x - G.Drone.X) + FMath::Square(P.y - G.Drone.Y));
			if (V.present > 0 && D < Village) { Village = D; VillageName = UTF8_TO_TCHAR(P.name.c_str()); }
		}
		Row(TEXT("Civili entro 300 m"), Civ < 300.f ? FString::Printf(TEXT("SÌ, a %.0f m"), Civ) : FString(TEXT("nessuno in vista")), Civ < 300.f ? kBad : kGood);
		Row(TEXT("Osservatori MOI entro 500 m"), Moi < 500.f ? FString::Printf(TEXT("SÌ, a %.0f m"), Moi) : FString(TEXT("nessuno")), Moi < 500.f ? kBad : kGood);
		Row(TEXT("Abitato più vicino"), Village > 1e8 ? FString(TEXT("\u2014")) : FString::Printf(TEXT("%s a %.1f km"), *VillageName, Village / 1000.0), Village < 600.0 ? kWarn : kText);
		Row(TEXT("Identificazione positiva"), TEXT("da confermare a vista dal pilota"), kDim);
		Y += Lh * 0.5f;
		Title(TEXT("GONIOMETRIA   B prende un rilevamento dalla stazione"));
		if (G.Bearings.Num() == 0) Text(TEXT("nessun rilevamento"), Px0, Y, kDim);
		for (int32 i = FMath::Max(0, G.Bearings.Num() - 4); i < G.Bearings.Num(); ++i)
		{
			const FMelGcsData::FBearing& Bg = G.Bearings[i];
			Row(Bg.Band, FString::Printf(TEXT("%03.0f\u00B0 \u00B1 %.0f\u00B0 da %s"), FMath::Fmod(450.0 - Bg.AzimuthDeg, 360.0), Bg.SigmaDeg, *Zrv(Bg.From.X, Bg.From.Y)), kEnemy);
		}
		if (G.bFix) Row(TEXT("Emittente stimata"), FString::Printf(TEXT("%s   \u00B1 %.0f m"), *Zrv(G.FixPos.X, G.FixPos.Y), G.FixMajorM), kEnemy);
		else if (G.Bearings.Num() > 0) { Y += 2.f; Text(TEXT("Un rilevamento dà una direzione: per l'incrocio ne serve uno da un altro posto."), Px0, Y, kDim, 0.9f); Y += Lh; }
	}
	else
	{
		Title(TEXT("DRONE   a terra e disarmati: D cambia drone, R cambia ripetitore"));
		Row(TEXT("Drone"), G.DroneName, kText);
		if (G.bFiber) Row(TEXT("Fibra ottica"), FString::Printf(TEXT("%.1f km sulla bobina   %s"), (G.FiberLeftM) / 1000.f, G.bFiberIntact ? TEXT("intera") : TEXT("ROTTA")), G.bFiberIntact ? kGood : kBad);
		else Row(TEXT("Video"), FString::Printf(TEXT("%s   %d mW   canale %s"), G.bDigitalVideo ? TEXT("digitale") : TEXT("analogico"), G.VtxPowerMw, *G.VtxChannel), kText);
		Row(TEXT("Ripetitore"), G.bFiber ? FString(TEXT("non serve: il collegamento è sul cavo")) : G.RelayName.IsEmpty() ? FString(TEXT("nessuno: collegamento diretto")) : G.RelayName, G.RelayName.IsEmpty() ? kDim : kOurs);
		Y += Lh * 0.3f;
		const float ColW = Pw * 0.5f;
		const float Y0c = Y;
		for (int32 i = 0; i < G.DroneRows.Num(); ++i)
		{
			const float X = Px0 + (i % 2) * ColW, Yy = Y0c + (i / 2) * Lh * 0.95f;
			if (Yy > My1 - 190.f * S) break;
			Text(G.DroneRows[i].Key, X, Yy, kDim, 0.88f);
			Text(G.DroneRows[i].Value, X + ColW * 0.68f, Yy, kText, 0.88f);
			Y = Yy + Lh;
		}
		Y += Lh * 0.4f;
		Title(TEXT("REGISTRO DI VOLO   ultimi 60 s"));
		Graph(G.AltHistory, 0.f, 200.f, kGood, TEXT("quota (0\u2013200 m)"), 40.f * S);
		Graph(G.SpeedHistory, 0.f, 150.f, kOurs, TEXT("velocità (0\u2013150 km/h)"), 40.f * S);
		Graph(G.CurrentHistory, 0.f, 80.f, kWarn, TEXT("corrente (0\u201380 A)"), 40.f * S);
	}

	// ---- Striscia degli eventi
	DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.55f), Pad, H - Strip, W - 2 * Pad, Strip - Pad);
	Text(TEXT("REGISTRO"), Pad + 8.f * S, H - Strip + 4.f * S, FLinearColor(0.6f, 0.75f, 0.95f));
	{
		float Ey = H - Strip + 4.f * S;
		for (const FString& E : Mondo->GetRecentEvents(4))
		{
			Text(E, Pad + 110.f * S, Ey, kText, 0.95f);
			Ey += Lh;
		}
		Text(TEXT("M chiude la stazione: il drone resta nella modalità corrente con le levette al centro"), W - 640.f * S, H - Strip + 4.f * S + 3 * Lh, kDim, 0.85f);
	}
}
