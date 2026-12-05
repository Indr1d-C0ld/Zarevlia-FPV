// Menu di gioco (piano M1): principale, pausa, profili, statistiche, achievements. Disegnato sul Canvas dell'HUD come il
// resto dell'interfaccia; tastiera (frecce, Invio, Esc) e pad (croce, A, B). Mentre è aperto il mondo e il volo stanno fermi.
#include "MelHUD.h"
#include "MelProfileSubsystem.h"
#include "MelStatsSubsystem.h"
#include "MelWorldSubsystem.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
const FLinearColor kGold(1.f, 0.8f, 0.35f), kText(0.9f, 0.92f, 0.95f), kDim(0.6f, 0.63f, 0.68f), kOk(0.45f, 0.95f, 0.5f), kBad(1.f, 0.4f, 0.3f);
struct FKeys
{
	APlayerController* PC;
	bool Up() const { return PC->WasInputKeyJustPressed(EKeys::Up) || PC->WasInputKeyJustPressed(EKeys::Gamepad_DPad_Up); }
	bool Down() const { return PC->WasInputKeyJustPressed(EKeys::Down) || PC->WasInputKeyJustPressed(EKeys::Gamepad_DPad_Down); }
	bool Left() const { return PC->WasInputKeyJustPressed(EKeys::Left) || PC->WasInputKeyJustPressed(EKeys::Gamepad_DPad_Left) || PC->WasInputKeyJustPressed(EKeys::Gamepad_LeftShoulder); }
	bool Right() const { return PC->WasInputKeyJustPressed(EKeys::Right) || PC->WasInputKeyJustPressed(EKeys::Gamepad_DPad_Right) || PC->WasInputKeyJustPressed(EKeys::Gamepad_RightShoulder); }
	bool Ok() const { return PC->WasInputKeyJustPressed(EKeys::Enter) || PC->WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Bottom); }
	bool Back() const { return PC->WasInputKeyJustPressed(EKeys::Escape) || PC->WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Right); }
	bool PageUp() const { return PC->WasInputKeyJustPressed(EKeys::PageUp); }
	bool PageDown() const { return PC->WasInputKeyJustPressed(EKeys::PageDown); }
};
// Scrittura di un nome di profilo: lettere, cifre, spazio, trattino; Backspace cancella.
void TypeInto(APlayerController* PC, FString& Text)
{
	static const FKey Letters[] = {EKeys::A, EKeys::B, EKeys::C, EKeys::D, EKeys::E, EKeys::F, EKeys::G, EKeys::H, EKeys::I, EKeys::J, EKeys::K, EKeys::L, EKeys::M,
								   EKeys::N, EKeys::O, EKeys::P, EKeys::Q, EKeys::R, EKeys::S, EKeys::T, EKeys::U, EKeys::V, EKeys::W, EKeys::X, EKeys::Y, EKeys::Z};
	static const FKey Digits[] = {EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine};
	const bool bShift = PC->IsInputKeyDown(EKeys::LeftShift) || PC->IsInputKeyDown(EKeys::RightShift);
	if (PC->WasInputKeyJustPressed(EKeys::BackSpace) && Text.Len() > 0) Text.LeftChopInline(1);
	if (Text.Len() >= 24) return;
	for (int32 i = 0; i < 26; ++i)
		if (PC->WasInputKeyJustPressed(Letters[i])) Text.AppendChar(static_cast<TCHAR>((bShift || Text.IsEmpty() ? TEXT('A') : TEXT('a')) + i));
	for (int32 i = 0; i < 10; ++i)
		if (PC->WasInputKeyJustPressed(Digits[i])) Text.AppendChar(static_cast<TCHAR>(TEXT('0') + i));
	if (PC->WasInputKeyJustPressed(EKeys::SpaceBar) && !Text.IsEmpty()) Text.AppendChar(TEXT(' '));
	if (PC->WasInputKeyJustPressed(EKeys::Hyphen)) Text.AppendChar(TEXT('-'));
}
}

void AMelHUD::OpenMenu(int32 Screen)
{
	MenuScreen = Screen;
	if (Screen == 1 || Screen == 2) MenuBack = Screen;
	MenuSel = MenuScroll = MenuTab = MenuEdit = 0;
	MenuNote.Reset();
	MenuConfirm.Reset();
	if (UMelProfileSubsystem* Pr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMelProfileSubsystem>() : nullptr) Pr->bMenuOpen = Screen != 0;
	UE_LOG(LogTemp, Display, TEXT("Melchior: menu: schermata %d"), Screen);
}

void AMelHUD::DrawMenu()
{
	UGameInstance* Gi = GetGameInstance();
	UMelProfileSubsystem* Pr = Gi ? Gi->GetSubsystem<UMelProfileSubsystem>() : nullptr;
	UMelStatsSubsystem* St = Gi ? Gi->GetSubsystem<UMelStatsSubsystem>() : nullptr;
	if (!Pr || !PlayerOwner) { MenuScreen = 0; return; }
	const FKeys K{PlayerOwner};
	// La grandezza dei testi segue l'impostazione del profilo (100–150 %).
	const float W = Canvas->ClipX, H = Canvas->ClipY, S = FMath::Max(H / 1080.f, 0.6f) * Pr->Settings.TextScale / 100.f;
	UFont* F = GEngine->GetMediumFont();
	UFont* Big = GEngine->GetLargeFont();
	DrawRect(FLinearColor(0.015f, 0.02f, 0.03f, MenuScreen == 1 || MenuScreen == 2 ? 0.78f : 0.93f), 0.f, 0.f, W, H);
	const float X0 = W * 0.09f;
	// Intestazione: titolo e profilo in uso.
	DrawText(TEXT("ZAREVLIA FPV"), kGold, X0, H * 0.07f, Big, S * 2.6f);
	const FString Who = St ? FString::Printf(TEXT("Profilo: %s   ·   %s   ·   %d punti   ·   %d achievements"), *Pr->Active().Name, *St->RankName(), St->Points(), St->Unlocked())
						   : FString::Printf(TEXT("Profilo: %s"), *Pr->Active().Name);
	DrawText(Who, kDim, X0, H * 0.07f + 62.f * S, F, S * 1.25f);
	// Con i testi più grandi l'intestazione occupa più spazio: il contenuto scende di conseguenza.
	const float Top = H * (0.24f + 0.0012f * (Pr->Settings.TextScale - 100)), Lh = 40.f * S;
	auto Foot = [&](const TCHAR* Text) { DrawText(Text, kDim, X0, H * 0.93f, F, S * 1.1f); };

	if (MenuScreen == 1 || MenuScreen == 2)
	{
		// ---- Menu principale e menu di pausa.
		struct FItem { const TCHAR* Label; int32 Act; };
		static const FItem Main[] = {{TEXT("Vola"), 0}, {TEXT("Volo libero"), 11}, {TEXT("Nuova campagna"), 8}, {TEXT("Profili"), 3}, {TEXT("Statistiche"), 4}, {TEXT("Statistiche globali"), 9}, {TEXT("Achievements"), 5}, {TEXT("Impostazioni"), 7}, {TEXT("Comandi"), 6}, {TEXT("Esci dal gioco"), -1}};
		static const FItem Pause[] = {{TEXT("Riprendi il volo"), 0}, {TEXT("Nuovo drone (riparti dal punto di partenza)"), -2}, {TEXT("Ultima sortita"), 10}, {TEXT("Statistiche"), 4}, {TEXT("Statistiche globali"), 9}, {TEXT("Achievements"), 5}, {TEXT("Impostazioni"), 7}, {TEXT("Comandi"), 6}, {TEXT("Menu principale"), -3}, {TEXT("Salva ed esci dal gioco"), -1}};
		const FItem* Items = MenuScreen == 1 ? Main : Pause;
		const int32 N = MenuScreen == 1 ? UE_ARRAY_COUNT(Main) : UE_ARRAY_COUNT(Pause);
		DrawText(MenuScreen == 1 ? TEXT("Menu principale") : TEXT("Pausa"), kText, X0, Top - 46.f * S, F, S * 1.5f);
		if (K.Up()) MenuSel = (MenuSel + N - 1) % N;
		if (K.Down()) MenuSel = (MenuSel + 1) % N;
		for (int32 i = 0; i < N; ++i)
		{
			const bool bSel = i == MenuSel;
			if (bSel) DrawRect(FLinearColor(1.f, 0.8f, 0.35f, 0.16f), X0 - 14.f, Top + i * Lh * 1.25f - 6.f, 520.f * S, Lh * 1.1f);
			if (bSel) DrawRect(kGold, X0 - 14.f, Top + i * Lh * 1.25f - 6.f, 4.f, Lh * 1.1f);
			DrawText(Items[i].Label, bSel ? kGold : kText, X0, Top + i * Lh * 1.25f, F, S * 1.7f);
		}
		Foot(TEXT("frecce o croce: scegli   ·   Invio o A: conferma   ·   Esc o B: indietro"));
		const bool bBack = K.Back();
		if (K.Ok() || (bBack && MenuScreen == 2))
		{
			const int32 Act = bBack ? 0 : Items[MenuSel].Act;
			if (Act == -1) { OpenMenu(0); FPlatformMisc::RequestExit(false); }
			else if (Act == -2 || Act == -3)
			{
				// Il livello si ricarica (il mondo si salva uscendo): con un drone nuovo dritti in volo, oppure al menu principale.
				Pr->bSkipMenuOnce = Act == -2;
				OpenMenu(0);
				UGameplayStatics::OpenLevel(this, FName(*UGameplayStatics::GetCurrentLevelName(this)));
				return;
			}
			else if (Act == 6) MenuScreen = 6;
			else if (Act == 0)
			{
				// «Vola» dal menu principale torna alla campagna: se si era in volo libero il livello si ricarica.
				if (MenuScreen == 1 && Pr->SessionMode != 0)
				{
					Pr->SessionMode = 0;
					Pr->bSkipMenuOnce = true;
					OpenMenu(0);
					UGameplayStatics::OpenLevel(this, FName(*UGameplayStatics::GetCurrentLevelName(this)));
					return;
				}
				OpenMenu(0);
			}
			else { const int32 Bk = MenuBack; OpenMenu(Act); MenuBack = Bk; }
		}
		return;
	}

	if (MenuScreen == 3)
	{
		// ---- Profili.
		DrawText(TEXT("Profili del giocatore"), kText, X0, Top - 46.f * S, F, S * 1.5f);
		const TArray<FMelProfile> List = Pr->List();
		FString Next;
		FFileHelper::LoadFileToString(Next, *FPaths::Combine(UMelProfileSubsystem::Root(), TEXT("attivo.txt")));
		Next = Next.TrimStartAndEnd();
		if (MenuEdit == 0)
		{
			if (List.Num() > 0) { if (K.Up()) MenuSel = (MenuSel + List.Num() - 1) % List.Num(); if (K.Down()) MenuSel = (MenuSel + 1) % List.Num(); }
			MenuSel = FMath::Clamp(MenuSel, 0, FMath::Max(List.Num() - 1, 0));
		}
		for (int32 i = 0; i < List.Num(); ++i)
		{
			const FMelProfile& P = List[i];
			const bool bSel = i == MenuSel, bUsed = P.Name == Pr->Active().Name;
			const float Y = Top + i * Lh * 1.15f;
			if (bSel) DrawRect(FLinearColor(1.f, 0.8f, 0.35f, 0.16f), X0 - 14.f, Y - 5.f, W * 0.8f, Lh);
			DrawText(P.Name, bSel ? kGold : kText, X0, Y, F, S * 1.45f);
			DrawText(FString::Printf(TEXT("nominativo %s   ·   creato %s   ·   ultima partita %s"), *P.Callsign, *P.Created, P.LastPlayed.IsEmpty() ? TEXT("mai") : *P.LastPlayed), kDim, X0 + 330.f * S, Y + 5.f * S, F, S * 1.05f);
			if (bUsed) DrawText(TEXT("in uso"), kOk, X0 + W * 0.66f, Y + 5.f * S, F, S * 1.05f);
			else if (P.Name == Next) DrawText(TEXT("dalla prossima partita"), kGold, X0 + W * 0.66f, Y + 5.f * S, F, S * 1.05f);
		}
		if (List.Num() == 0) DrawText(FString::Printf(TEXT("Nessun profilo salvato. Quello in uso, «%s», viene scritto alla prima partita che non sia una prova. N ne crea uno."), *Pr->Active().Name), kDim, X0, Top, F, S * 1.2f);
		const float Yb = Top + FMath::Max(List.Num(), 1) * Lh * 1.15f + 24.f * S;
		if (MenuEdit != 0)
		{
			static const TCHAR* What[] = {TEXT(""), TEXT("Nome del nuovo profilo"), TEXT("Nome della copia"), TEXT("Nuovo nome")};
			TypeInto(PlayerOwner, MenuText);
			DrawText(FString::Printf(TEXT("%s:  %s_"), What[MenuEdit], *MenuText), kGold, X0, Yb, F, S * 1.4f);
			Foot(TEXT("scrivi il nome (lettere, cifre, spazio, trattino)   ·   Invio: conferma   ·   Esc: annulla"));
			if (PlayerOwner->WasInputKeyJustPressed(EKeys::Escape)) { MenuEdit = 0; MenuNote.Reset(); }
			else if (PlayerOwner->WasInputKeyJustPressed(EKeys::Enter))
			{
				FString Err;
				bool bOk = false;
				const FString Name = MenuText.TrimStartAndEnd();
				if (MenuEdit == 1) { FMelProfile P; P.Name = Name; bOk = Pr->Create(P, Err); }
				else if (List.IsValidIndex(MenuSel)) bOk = MenuEdit == 2 ? Pr->Copy(List[MenuSel].Name, Name, Err) : Pr->RenameProfile(List[MenuSel].Name, Name, Err);
				MenuNote = bOk ? FString::Printf(TEXT("Fatto: «%s»."), *Name) : FString::Printf(TEXT("Non fatto: %s."), *Err);
				if (bOk) MenuEdit = 0;
			}
		}
		else
		{
			Foot(TEXT("Invio o A: usa dalla prossima partita   ·   N: nuovo   ·   C: copia   ·   R: rinomina   ·   Canc: cestina   ·   Esc o B: indietro"));
			if (K.Ok() && List.IsValidIndex(MenuSel))
			{
				FString Err;
				const bool bOk = Pr->SetNext(List[MenuSel].Name, Err);
				MenuNote = !bOk ? FString::Printf(TEXT("Non fatto: %s."), *Err) : List[MenuSel].Name == Pr->Active().Name ? FString(TEXT("È già il profilo in uso.")) : FString::Printf(TEXT("«%s» sarà il profilo dalla prossima partita: esci e riavvia."), *List[MenuSel].Name);
				MenuConfirm.Reset();
			}
			else if (PlayerOwner->WasInputKeyJustPressed(EKeys::N)) { MenuEdit = 1; MenuText.Reset(); MenuNote.Reset(); }
			else if (PlayerOwner->WasInputKeyJustPressed(EKeys::C) && List.IsValidIndex(MenuSel)) { MenuEdit = 2; MenuText.Reset(); MenuNote.Reset(); }
			else if (PlayerOwner->WasInputKeyJustPressed(EKeys::R) && List.IsValidIndex(MenuSel)) { MenuEdit = 3; MenuText.Reset(); MenuNote.Reset(); }
			else if (PlayerOwner->WasInputKeyJustPressed(EKeys::Delete) && List.IsValidIndex(MenuSel))
			{
				// Due volte Canc sullo stesso profilo: la prima chiede conferma.
				if (MenuConfirm != List[MenuSel].Name) { MenuConfirm = List[MenuSel].Name; MenuNote = FString::Printf(TEXT("Cestinare «%s»? Premi di nuovo Canc per confermare (finisce in Saved/Profili/_cestino, non viene cancellato)."), *MenuConfirm); }
				else
				{
					FString Err;
					MenuNote = Pr->Trash(MenuConfirm, Err) ? FString::Printf(TEXT("«%s» è nel cestino."), *MenuConfirm) : FString::Printf(TEXT("Non fatto: %s."), *Err);
					MenuConfirm.Reset();
				}
			}
			else if (K.Back()) { OpenMenu(MenuBack); return; }
		}
		if (!MenuNote.IsEmpty()) DrawText(MenuNote, MenuNote.StartsWith(TEXT("Non")) ? kBad : kText, X0, Yb + (MenuEdit != 0 ? 44.f * S : 0.f), F, S * 1.2f);
		return;
	}

	if (MenuScreen == 11)
	{
		// ---- Volo libero: una sessione fuori dalla campagna.
		DrawText(TEXT("Volo libero"), kText, X0, Top - 46.f * S, F, S * 1.5f);
		DrawText(TEXT("Si vola nel mondo della campagna, all'ora scelta. La campagna non viene toccata; la carriera conta, salvo aiuti."), kDim, X0, Top - 12.f * S, F, S * 1.1f);
		FMelFreeFlight& G = Pr->Free;
		static const TCHAR* Hours[] = {TEXT("alba (6)"), TEXT("giorno (11)"), TEXT("tramonto (19)"), TEXT("notte (23)")};
		static const TCHAR* Loads[] = {TEXT("nessuno"), TEXT("da sgancio, 0,6 kg"), TEXT("carica d'urto, 0,6 kg")};
		const int32 N = 6;
		if (K.Up()) MenuSel = (MenuSel + N - 1) % N;
		if (K.Down()) MenuSel = (MenuSel + 1) % N;
		const int32 Dir = K.Right() ? 1 : K.Left() ? -1 : 0;
		if (Dir != 0)
		{
			if (MenuSel == 4) G.bCourse = !G.bCourse;
			if (MenuSel == 0) G.Hour = (G.Hour + Dir + 4) % 4;
			else if (MenuSel == 1) G.bFiber = !G.bFiber;
			else if (MenuSel == 2) G.Load = (G.Load + Dir + 3) % 3;
			else if (MenuSel == 3) G.bDamage = !G.bDamage;
		}
		const FString Vals[] = {Hours[G.Hour], G.bFiber ? TEXT("Vespra-F in fibra") : TEXT("Vespra-7"), Loads[G.Load], G.bDamage ? TEXT("sì") : TEXT("no (aiuto)"), G.bCourse ? TEXT("sì: otto porte attorno alla partenza") : TEXT("no"), TEXT("")};
		static const TCHAR* Labels[] = {TEXT("Ora"), TEXT("Drone"), TEXT("Carico"), TEXT("Danni del drone"), TEXT("Addestramento: percorso a porte"), TEXT("Decolla")};
		float Y = Top + 26.f * S;
		for (int32 i = 0; i < N; ++i)
		{
			const bool bSel = i == MenuSel;
			if (i == N - 1) Y += 14.f * S;
			if (bSel) DrawRect(FLinearColor(1.f, 0.8f, 0.35f, 0.16f), X0 - 14.f, Y - 4.f, W * 0.62f, 32.f * S);
			DrawText(Labels[i], bSel ? kGold : kText, X0 + 18.f * S, Y, F, S * 1.3f);
			if (!Vals[i].IsEmpty()) DrawText(bSel ? FString::Printf(TEXT("‹  %s  ›"), *Vals[i]) : Vals[i], bSel ? kGold : kText, X0 + W * 0.36f, Y, F, S * 1.3f);
			Y += 36.f * S;
		}
		DrawText(G.bDamage ? TEXT("Questa sessione conta per la carriera.") : TEXT("Senza danni è un aiuto: la sessione va nell'archivio assistito."), G.bDamage ? kOk : kGold, X0, Y + 14.f * S, F, S * 1.15f);
		if (Pr->IsTrial()) DrawText(TEXT("Il gioco è partito con opzioni di prova: il volo libero dal menu qui non vale."), kBad, X0, Y + 42.f * S, F, S * 1.1f);
		Foot(TEXT("su e giù: voce   ·   sinistra e destra: valore   ·   Invio o A su «Decolla»   ·   Esc o B: indietro"));
		if (K.Ok() && MenuSel == N - 1 && !Pr->IsTrial())
		{
			Pr->SessionMode = 1;
			Pr->bSkipMenuOnce = true;
			OpenMenu(0);
			UGameplayStatics::OpenLevel(this, FName(*UGameplayStatics::GetCurrentLevelName(this)));
			return;
		}
		if (K.Back()) OpenMenu(MenuBack);
		return;
	}

	if (MenuScreen == 10 && St)
	{
		// ---- Riepilogo dell'ultima sortita: ciò che è successo dall'armamento al disarmo o alla perdita del drone.
		DrawText(TEXT("Ultima sortita"), kText, X0, Top - 46.f * S, F, S * 1.5f);
		const FMelSortieSummary& L = St->LastSortie();
		if (!L.bValid) DrawText(TEXT("Nessuna sortita conclusa in questa partita."), kDim, X0, Top, F, S * 1.25f);
		else
		{
			DrawText(FString::Printf(TEXT("Conclusa alle %s   ·   %s%s"), *L.When, L.bLost ? TEXT("drone perso") : TEXT("drone salvo o impiegato in attacco"), L.bAssisted ? TEXT("   ·   con aiuti: non conta per la carriera") : TEXT("")),
					 L.bLost ? kBad : kOk, X0, Top - 10.f * S, F, S * 1.15f);
			// Le statistiche su due colonne, raggruppate per categoria.
			float Y = Top + 26.f * S;
			const float Y0 = Y, ColW = W * 0.40f;
			int32 Col = 0;
			FString Cat;
			for (const FMelStatRow& R : L.Rows)
			{
				if (R.Category != Cat)
				{
					if (Y > H * 0.78f && Col == 0) { Col = 1; Y = Y0; }
					Cat = R.Category;
					Y += 6.f * S;
					DrawText(Cat.ToUpper(), kGold, X0 + Col * ColW, Y, F, S * 1.0f);
					Y += 24.f * S;
				}
				DrawText(R.Name, kText, X0 + 16.f * S + Col * ColW, Y, F, S * 1.12f);
				DrawText(R.Value, kGold, X0 + Col * ColW + W * 0.24f, Y, F, S * 1.12f);
				Y += 25.f * S;
				if (Y > H * 0.86f && Col == 0) { Col = 1; Y = Y0; Cat.Reset(); }
			}
			// Sblocchi, a destra.
			float Yu = Top + 26.f * S;
			const float Xu = X0 + W * 0.62f;
			DrawText(L.Unlocks.Num() > 0 ? *FString::Printf(TEXT("SBLOCCATI IN QUESTA SORTITA   +%d punti"), L.Points) : TEXT("NESSUNO SBLOCCO IN QUESTA SORTITA"), kGold, Xu, Yu, F, S * 1.0f);
			Yu += 28.f * S;
			for (const FString& U : L.Unlocks) { DrawText(U, kOk, Xu + 10.f * S, Yu, F, S * 1.15f); Yu += 27.f * S; }
		}
		Foot(TEXT("Esc o B: indietro"));
		if (K.Back()) OpenMenu(MenuBack);
		return;
	}

	if (MenuScreen == 9 && St)
	{
		// ---- Statistiche globali: lo stato della campagna e il confronto fra i profili di questo computer.
		DrawText(TEXT("Statistiche globali"), kText, X0, Top - 46.f * S, F, S * 1.5f);
		static TArray<FMelProfileSummary> Sums;
		if (MenuTab == 0) { Sums = St->ProfileSummaries(); MenuTab = 1; }   // si leggono una volta, all'apertura
		float Y = Top;
		DrawText(TEXT("LA CAMPAGNA IN CORSO"), kGold, X0, Y, F, S * 1.05f);
		Y += 28.f * S;
		const UMelWorldSubsystem* Mw = GetWorld() ? GetWorld()->GetSubsystem<UMelWorldSubsystem>() : nullptr;
		if (Mw)
			for (const auto& R : Mw->GlobalRows())
			{
				DrawText(R.Key, kText, X0 + 18.f * S, Y, F, S * 1.2f);
				DrawText(R.Value, kGold, X0 + W * 0.30f, Y, F, S * 1.2f);
				Y += 28.f * S;
			}
		Y += 18.f * S;
		DrawText(TEXT("I PROFILI DI QUESTO COMPUTER"), kGold, X0, Y, F, S * 1.05f);
		Y += 28.f * S;
		const float Cx[] = {0.f, 0.17f, 0.36f, 0.45f, 0.56f, 0.67f, 0.75f, 0.83f};
		static const TCHAR* Heads[] = {TEXT("profilo"), TEXT("grado"), TEXT("punti"), TEXT("achievements"), TEXT("tempo di volo"), TEXT("sortite"), TEXT("colpi"), TEXT("missioni")};
		for (int32 c = 0; c < 8; ++c) DrawText(Heads[c], kDim, X0 + 18.f * S + W * Cx[c], Y, F, S * 1.0f);
		Y += 26.f * S;
		for (const FMelProfileSummary& P : Sums)
		{
			const FLinearColor C = P.bCurrent ? kGold : kText;
			if (P.bCurrent) DrawRect(FLinearColor(1.f, 0.8f, 0.35f, 0.12f), X0 - 10.f, Y - 3.f, W * 0.86f, 28.f * S);
			const FString Cols[] = {P.Name, P.Rank, FString::FromInt(P.Points), FString::FromInt(P.Unlocked), P.FlightTime, FString::FromInt(P.Sorties), FString::FromInt(P.Hits), FString::FromInt(P.Missions)};
			for (int32 c = 0; c < 8; ++c) DrawText(Cols[c], C, X0 + 18.f * S + W * Cx[c], Y, F, S * 1.15f);
			Y += 30.f * S;
		}
		Foot(TEXT("Esc o B: indietro"));
		if (K.Back()) OpenMenu(MenuBack);
		return;
	}

	if (MenuScreen == 8)
	{
		// ---- Nuova campagna: regolazioni fissate all'inizio. La campagna in corso viene messa da parte, non cancellata.
		static FMelCampaign Draft;
		static bool bDraftInit = false;
		if (!bDraftInit || MenuTab == 0) { Draft = FMelCampaign(); Draft.Seed = FMath::RandRange(1, 9999); bDraftInit = true; MenuTab = 1; }
		DrawText(TEXT("Nuova campagna"), kText, X0, Top - 46.f * S, F, S * 1.5f);
		const FMelCampaign& Cur = Pr->Campaign;
		DrawText(Cur.Started.IsEmpty() ? FString(TEXT("Campagna in corso: quella predefinita (seme 1, regolazioni normali).")) : FString::Printf(TEXT("Campagna in corso: cominciata il %s, seme %d."), *Cur.Started, Cur.Seed), kDim, X0, Top - 12.f * S, F, S * 1.1f);
		static const TCHAR* Presets[] = {TEXT("addestramento"), TEXT("normale"), TEXT("realistico"), TEXT("personalizzato")};
		static const TCHAR* Roes[] = {TEXT("leggere (penalità dimezzate)"), TEXT("normali"), TEXT("severe (penalità doppie)")};
		static const int32 Scales[] = {1, 2, 5, 10, 30};
		const int32 N = 7;
		if (K.Up()) MenuSel = (MenuSel + N - 1) % N;
		if (K.Down()) MenuSel = (MenuSel + 1) % N;
		const int32 Dir = K.Right() ? 1 : K.Left() ? -1 : 0;
		if (Dir != 0)
		{
			if (MenuSel == 0) Draft.ApplyPreset((Draft.Preset + Dir + 3) % 3);
			else if (MenuSel == 1) Draft.Seed = FMath::Clamp(Draft.Seed + Dir * (PlayerOwner->IsInputKeyDown(EKeys::LeftShift) ? 100 : 1), 1, 999999);
			else if (MenuSel == 2) { int32 i = 0; while (i < 4 && Scales[i] < Draft.TimeScale) ++i; Draft.TimeScale = Scales[FMath::Clamp(i + Dir, 0, 4)]; Draft.Preset = 3; }
			else if (MenuSel == 3) { Draft.bDroneDamage = !Draft.bDroneDamage; Draft.Preset = 3; }
			else if (MenuSel == 4) { Draft.bSafeDistance = !Draft.bSafeDistance; Draft.Preset = 3; }
			else if (MenuSel == 5) { Draft.Roe = FMath::Clamp(Draft.Roe + Dir, 0, 2); Draft.Preset = 3; }
			MenuConfirm.Reset();
		}
		const FString Vals[] = {Presets[Draft.Preset], FString::FromInt(Draft.Seed), FString::Printf(TEXT("×%d"), Draft.TimeScale), Draft.bDroneDamage ? TEXT("sì") : TEXT("no (aiuto)"),
								Draft.bSafeDistance ? TEXT("sì") : TEXT("no"), Roes[Draft.Roe], TEXT("")};
		static const TCHAR* Labels[] = {TEXT("Preset"), TEXT("Seme del mondo"), TEXT("Scala del tempo"), TEXT("Danni del drone"), TEXT("Sicura di distanza della carica d'urto"), TEXT("Regole d'ingaggio"), TEXT("Comincia la campagna")};
		static const TCHAR* Hints[] = {TEXT("Addestramento: il drone non si danneggia e le penalità sono dimezzate. Realistico: penalità doppie."),
									   TEXT("Lo stesso seme dà lo stesso mondo: meteo, convogli, fronte. Maiusc: di cento in cento."),
									   TEXT("Quanto in fretta scorrono le ore del mondo rispetto al tempo vero."),
									   TEXT("Senza danni è un aiuto: le sortite vanno nell'archivio assistito e non sbloccano achievements."),
									   TEXT("La carica non agisce a meno di 150 m dal decollo o dal rilascio."),
									   TEXT("Quanto costano le violazioni: colpire chi non è un bersaglio, ingaggi non autorizzati, carichi fuori zona."),
									   TEXT("Invio due volte. La campagna in corso viene messa da parte in campagne_precedenti, non cancellata.")};
		float Y = Top + 26.f * S;
		for (int32 i = 0; i < N; ++i)
		{
			const bool bSel = i == MenuSel;
			if (i == N - 1) Y += 14.f * S;
			if (bSel) DrawRect(FLinearColor(1.f, 0.8f, 0.35f, 0.16f), X0 - 14.f, Y - 4.f, W * 0.62f, 32.f * S);
			DrawText(Labels[i], bSel ? kGold : kText, X0 + 18.f * S, Y, F, S * 1.3f);
			if (!Vals[i].IsEmpty()) DrawText(bSel ? FString::Printf(TEXT("‹  %s  ›"), *Vals[i]) : Vals[i], bSel ? kGold : kText, X0 + W * 0.36f, Y, F, S * 1.3f);
			Y += 36.f * S;
		}
		DrawText(Hints[MenuSel], kDim, X0, Y + 12.f * S, F, S * 1.1f);
		DrawText(Draft.CountsForCareer() ? TEXT("Questa campagna conta per la carriera.") : TEXT("Questa campagna NON conta per la carriera (c'è un aiuto)."), Draft.CountsForCareer() ? kOk : kGold, X0, Y + 40.f * S, F, S * 1.15f);
		if (!MenuNote.IsEmpty()) DrawText(MenuNote, MenuNote.StartsWith(TEXT("Non")) ? kBad : kText, X0, Y + 70.f * S, F, S * 1.2f);
		Foot(TEXT("su e giù: voce   ·   sinistra e destra: valore   ·   Invio o A su «Comincia»: conferma   ·   Esc o B: indietro"));
		if (K.Ok() && MenuSel == N - 1)
		{
			if (MenuConfirm != TEXT("campagna")) { MenuConfirm = TEXT("campagna"); MenuNote = TEXT("Premi di nuovo per cominciare: la campagna in corso viene messa da parte e il mondo riparte da capo."); }
			else
			{
				FString Err;
				// Prima si salva la campagna in corso così com'è (solo se è lei che sta girando), poi la si mette da parte.
				UMelWorldSubsystem* Mw = GetWorld() ? GetWorld()->GetSubsystem<UMelWorldSubsystem>() : nullptr;
				if (Mw && Pr->SessionMode == 0 && !Pr->IsTrial()) Mw->SaveWorld();
				if (Pr->StartCampaign(Draft, Err))
				{
					Pr->bSkipWorldSaveOnce = true;
					// Il livello si ricarica: il mondo riparte con il seme nuovo, senza salvataggio da riprendere.
					bDraftInit = false;
					if (St) St->RestartCampaign(Pr->Campaign.Started);
					Pr->SessionMode = 0;
					Pr->bSkipMenuOnce = true;
					OpenMenu(0);
					UGameplayStatics::OpenLevel(this, FName(*UGameplayStatics::GetCurrentLevelName(this)));
					return;
				}
				MenuNote = FString::Printf(TEXT("Non fatto: %s."), *Err);
				MenuConfirm.Reset();
			}
		}
		if (K.Back()) { bDraftInit = false; OpenMenu(MenuBack); }
		return;
	}

	if (MenuScreen == 12)
	{
		// ---- Regolazione del pad: un preset scrive tutti i valori; cambiarne uno a mano lo fa diventare «personale».
		DrawText(TEXT("Regolazione del pad"), kText, X0, Top - 46.f * S, F, S * 1.5f);
		FMelSettings& G = Pr->Settings;
		struct FPad { const TCHAR* Group; const TCHAR* Label; int32* Int; int32 Min, Max, Step; const TCHAR* Unit; const TCHAR* Names[4]; const TCHAR* Hint; };
		const FPad Opts[] = {
			{TEXT("PRESET"), TEXT("Preset"), &G.PadPreset, 0, 3, 1, TEXT(""), {TEXT("dolce"), TEXT("normale"), TEXT("sportivo"), TEXT("personale")}, TEXT("Dolce: lento e fine, per cominciare e per mirare. Normale: predefinito per il gamepad. Sportivo: i ratei da radiocomando del drone di base.")},
			{TEXT("SENSIBILITÀ"), TEXT("Imbardata a fondo corsa"), &G.YawMax, 60, 600, 10, TEXT("°/s"), {}, TEXT("Quanto in fretta ruota sull'asse verticale con la levetta tutta di lato.")},
			{nullptr, TEXT("Rollio e beccheggio a fondo corsa"), &G.RollPitchMax, 120, 900, 30, TEXT("°/s"), {}, TEXT("Vale in acrobatico; nelle modalità stabilizzate la levetta comanda l'inclinazione.")},
			{nullptr, TEXT("Finezza vicino al centro"), &G.CenterPct, 10, 60, 5, TEXT("% del massimo"), {}, TEXT("Più bassa: piccoli movimenti della levetta danno correzioni più piccole.")},
			{nullptr, TEXT("Curva dei ratei"), &G.RateExpo, 0, 80, 5, TEXT("%"), {}, TEXT("Più alta: la risposta resta fine più a lungo e cresce verso il fondo corsa.")},
			{nullptr, TEXT("Inclinazione massima da stabilizzato"), &G.AngleLimit, 15, 60, 5, TEXT("°"), {}, TEXT("Vale in ANGOLO e QUOTA. Più bassa: il drone è più docile e più lento; più alta: più veloce e più difficile da fermare.")},
			{nullptr, TEXT("Velocità massima in POSIZIONE"), &G.PosSpeed, 3, 20, 1, TEXT("m/s"), {}, TEXT("In POSIZIONE la levetta destra comanda la velocità; al centro il drone frena e resta fermo dov'è.")},
			{TEXT("LEVETTE"), TEXT("Zona morta"), &G.Deadzone, 0, 20, 1, TEXT("%"), {}, TEXT("Alzala se il drone deriva o ruota da solo con le levette al centro.")},
			{nullptr, TEXT("Curva delle levette (expo)"), &G.Expo, 0, 50, 5, TEXT("%"), {}, TEXT("Più alta: più dolce al centro, più brusca ai bordi. Si somma alla curva dei ratei.")},
			{nullptr, TEXT("Smorzamento"), &G.Smoothing, 0, 150, 10, TEXT("ms"), {}, TEXT("Addolcisce gli scatti della levetta; troppo alto dà un ritardo che si sente.")},
			{TEXT("GAS"), TEXT("Curva del gas"), &G.ThrottleExpo, 0, 60, 5, TEXT("%"), {}, TEXT("Più alta: il gas è più fine attorno al punto in cui il drone si sostiene.")},
		};
		const int32 N = UE_ARRAY_COUNT(Opts);
		if (K.Up()) MenuSel = (MenuSel + N - 1) % N;
		if (K.Down()) MenuSel = (MenuSel + 1) % N;
		const int32 Dir = K.Right() ? 1 : K.Left() ? -1 : 0;
		if (Dir != 0)
		{
			const FPad& O = Opts[MenuSel];
			if (MenuSel == 0) G.ApplyPadPreset(FMath::Clamp(G.PadPreset + Dir, 0, 3));
			else { *O.Int = FMath::Clamp(*O.Int + Dir * O.Step, O.Min, O.Max); G.PadPreset = 3; }
			Pr->SettingsChanged(false);
		}
		float Y = Top;
		for (int32 i = 0; i < N; ++i)
		{
			const FPad& O = Opts[i];
			if (O.Group) { Y += 8.f * S; DrawText(O.Group, kGold, X0, Y, F, S * 1.05f); Y += 26.f * S; }
			const bool bSel = i == MenuSel;
			if (bSel) DrawRect(FLinearColor(1.f, 0.8f, 0.35f, 0.16f), X0 - 14.f, Y - 4.f, W * 0.62f, 30.f * S);
			DrawText(O.Label, bSel ? kGold : kText, X0 + 18.f * S, Y, F, S * 1.15f);
			const FString Val = O.Names[0] ? FString(O.Names[FMath::Clamp(*O.Int, 0, 3)]) : FString::Printf(TEXT("%d %s"), *O.Int, O.Unit);
			DrawText(bSel ? FString::Printf(TEXT("‹  %s  ›"), *Val) : Val, bSel ? kGold : kText, X0 + W * 0.36f, Y, F, S * 1.25f);
			Y += 27.f * S;
		}
		// Che cosa vuol dire in pratica: la velocità d'imbardata a un quarto, a metà e a fondo corsa, con tutte le curve.
		{
			const double C = G.YawMax * G.CenterPct / 100.0, E = G.RateExpo / 100.0, Se = G.Expo / 100.0;
			auto Rate = [&](double X) { const double R = X * (1.0 - Se) + Se * X * X * X; return R * C + (G.YawMax - C) * R * (R * R * R * R * R * E + R * (1.0 - E)); };
			DrawText(FString::Printf(TEXT("Imbardata con queste regolazioni: %.0f °/s a un quarto di levetta, %.0f °/s a metà, %.0f °/s a fondo corsa."), Rate(0.25), Rate(0.5), Rate(1.0)), kText, X0, Y + 14.f * S, F, S * 1.1f);
		}
		if (Opts[MenuSel].Hint[0]) DrawText(Opts[MenuSel].Hint, kDim, X0, Y + 42.f * S, F, S * 1.1f);
		DrawText(TEXT("Le regolazioni valgono dal prossimo armamento: se il drone è armato, si applicano quando lo disarmi."), kDim, X0, Y + 68.f * S, F, S * 1.1f);
		Foot(TEXT("su e giù: voce   ·   sinistra e destra: valore   ·   Esc o B: indietro"));
		if (K.Back()) { OpenMenu(7); MenuSel = 7; }
		return;
	}

	if (MenuScreen == 7)
	{
		// ---- Impostazioni del profilo: su e giù scelgono la voce, sinistra e destra cambiano il valore.
		DrawText(TEXT("Impostazioni"), kText, X0, Top - 46.f * S, F, S * 1.5f);
		FMelSettings& G = Pr->Settings;
		struct FOpt { const TCHAR* Group; const TCHAR* Label; int32* Int; bool* Flag; int32 Min, Max, Step; const TCHAR* Unit; bool bGraphics; const TCHAR* Names[4]; const TCHAR* Hint; };
		const FOpt Opts[] = {
			{TEXT("AUDIO"), TEXT("Volume generale"), &G.Volume, nullptr, 0, 150, 5, TEXT("%"), false, {}, TEXT("")},
			{nullptr, TEXT("Volume del drone"), &G.VolDrone, nullptr, 0, 150, 5, TEXT("%"), false, {}, TEXT("Motori, eliche, cicalino.")},
			{nullptr, TEXT("Volume dell'ambiente"), &G.VolAmbient, nullptr, 0, 150, 5, TEXT("%"), false, {}, TEXT("Vento, chiome, drone madre, mezzi a terra, incendi, fruscio del video.")},
			{nullptr, TEXT("Volume di scoppi e crolli"), &G.VolBlast, nullptr, 0, 150, 5, TEXT("%"), false, {}, TEXT("")},
			{nullptr, TEXT("Volume degli avvisi"), &G.VolCue, nullptr, 0, 150, 5, TEXT("%"), false, {}, TEXT("Toni di armamento, compiti, allarmi.")},
			{nullptr, TEXT("Ascolto"), nullptr, &G.bRealisticAudio, 0, 1, 1, TEXT(""), false, {TEXT("a bordo"), TEXT("realistico")}, TEXT("Realistico: il drone si sente solo quando è vicino al pilota.")},
			{TEXT("COMANDI"), TEXT("Modo degli stick"), &G.StickMode, nullptr, 1, 4, 1, TEXT(""), false, {}, TEXT("Modo 2: gas e imbardata a sinistra, beccheggio e rollio a destra. Vale da disarmati.")},
			{nullptr, TEXT("Regolazione del pad"), nullptr, nullptr, 0, 0, 0, TEXT(""), false, {}, TEXT("Invio o A: sensibilità, curve, zona morta, smorzamento e preset delle levette.")},
			{TEXT("VIDEO"), TEXT("Campo visivo della telecamera"), &G.Fov, nullptr, 90, 150, 5, TEXT("°"), false, {}, TEXT("")},
			{nullptr, TEXT("Scossa agli scoppi vicini"), nullptr, &G.bCameraShake, 0, 1, 1, TEXT(""), false, {TEXT("no"), TEXT("sì")}, TEXT("")},
			{nullptr, TEXT("Grandezza dei testi"), &G.TextScale, nullptr, 100, 150, 10, TEXT("%"), false, {}, TEXT("Menu, avvisi e riquadri. L'OSD del visore resta com'è: è l'immagine che arriva dal drone.")},
			{nullptr, TEXT("Lampi degli scoppi attenuati"), nullptr, &G.bSoftFlashes, 0, 1, 1, TEXT(""), false, {TEXT("no"), TEXT("sì")}, TEXT("Per chi è sensibile ai lampi di luce: il bagliore dello scoppio è molto più debole.")},
			{TEXT("GRAFICA"), TEXT("Qualità"), &G.Quality, nullptr, 0, 3, 1, TEXT(""), true, {TEXT("bassa"), TEXT("media"), TEXT("alta"), TEXT("massima")}, TEXT("Ombre, vegetazione, distanza di vista, effetti.")},
			{nullptr, TEXT("Scala della risoluzione"), &G.ResolutionScale, nullptr, 50, 100, 5, TEXT("%"), true, {}, TEXT("Più bassa: più fotogrammi, immagine meno nitida.")},
			{nullptr, TEXT("Sincronia verticale"), nullptr, &G.bVSync, 0, 1, 1, TEXT(""), true, {TEXT("no"), TEXT("sì")}, TEXT("")},
			{nullptr, TEXT("Limite dei fotogrammi"), &G.FrameLimit, nullptr, 0, 240, 30, TEXT("al secondo"), true, {}, TEXT("0: nessun limite.")},
			{nullptr, TEXT("Schermo"), nullptr, &G.bFullscreen, 0, 1, 1, TEXT(""), true, {TEXT("finestra"), TEXT("intero")}, TEXT("")},
		};
		const int32 N = UE_ARRAY_COUNT(Opts);
		if (K.Up()) MenuSel = (MenuSel + N - 1) % N;
		if (K.Down()) MenuSel = (MenuSel + 1) % N;
		// La voce senza valore apre la schermata di regolazione del pad (la grafica in sospeso si applica prima).
		if (K.Ok() && !Opts[MenuSel].Int && !Opts[MenuSel].Flag)
		{
			if (MenuTab == 1) Pr->SettingsChanged(true);
			OpenMenu(12);
			return;
		}
		const int32 Dir = K.Right() ? 1 : K.Left() ? -1 : 0;
		if (Dir != 0)
		{
			const FOpt& O = Opts[MenuSel];
			if (O.Flag) *O.Flag = !*O.Flag;
			else if (O.Int) *O.Int = FMath::Clamp(*O.Int + Dir * O.Step, O.Min, O.Max);
			// Audio, comandi e video valgono subito; la grafica si applica uscendo dalla schermata.
			Pr->SettingsChanged(false);
			if (O.bGraphics) MenuTab = 1;
		}
		float Y = Top;
		for (int32 i = 0; i < N; ++i)
		{
			const FOpt& O = Opts[i];
			if (O.Group) { Y += 8.f * S; DrawText(O.Group, kGold, X0, Y, F, S * 1.05f); Y += 26.f * S; }
			const bool bSel = i == MenuSel;
			if (bSel) DrawRect(FLinearColor(1.f, 0.8f, 0.35f, 0.16f), X0 - 14.f, Y - 4.f, W * 0.62f, 30.f * S);
			DrawText(O.Label, bSel ? kGold : kText, X0 + 18.f * S, Y, F, S * 1.15f);
			const int32 V = O.Flag ? (*O.Flag ? 1 : 0) : O.Int ? *O.Int : 0;
			const bool bNamed = O.Names[0] != nullptr;
			const FString Val = !O.Flag && !O.Int ? FString(TEXT("apri")) : bNamed ? FString(O.Names[FMath::Clamp(V - (O.Flag ? 0 : O.Min), 0, 3)]) : FString::Printf(TEXT("%d %s"), V, O.Unit).TrimEnd();
			DrawText(bSel ? FString::Printf(TEXT("‹  %s  ›"), *Val) : Val, bSel ? kGold : kText, X0 + W * 0.36f, Y, F, S * 1.25f);
			Y += 27.f * S;
		}
		// Canc due volte: tutte le impostazioni tornano ai valori predefiniti.
		if (PlayerOwner->WasInputKeyJustPressed(EKeys::Delete))
		{
			if (MenuConfirm != TEXT("predefiniti")) { MenuConfirm = TEXT("predefiniti"); MenuNote = TEXT("Riportare tutte le impostazioni ai valori predefiniti? Premi di nuovo Canc."); }
			else { const int32 Mode = G.StickMode; G = FMelSettings(); G.StickMode = Mode; Pr->SettingsChanged(false); MenuTab = 1; MenuConfirm.Reset(); MenuNote = TEXT("Impostazioni riportate ai valori predefiniti (il modo degli stick resta com'era)."); }
		}
		if (!MenuNote.IsEmpty()) DrawText(MenuNote, kGold, X0 + W * 0.64f, Top, F, S * 1.05f);
		if (Opts[MenuSel].Hint[0]) DrawText(Opts[MenuSel].Hint, kDim, X0, Y + 14.f * S, F, S * 1.1f);
		if (Pr->IsTrial()) DrawText(TEXT("Questa è una prova: le impostazioni valgono ora ma non si salvano."), kDim, X0, Y + 40.f * S, F, S * 1.1f);
		Foot(TEXT("su e giù: voce   ·   sinistra e destra: valore   ·   Canc due volte: predefiniti   ·   Esc o B: indietro (la grafica si applica uscendo)"));
		if (K.Back())
		{
			if (MenuTab == 1) Pr->SettingsChanged(true);
			OpenMenu(MenuBack);
		}
		return;
	}

	if ((MenuScreen == 4 || MenuScreen == 5) && St)
	{
		// ---- Statistiche di carriera e achievements: una categoria per volta.
		const bool bAch = MenuScreen == 5;
		// Ambito delle statistiche: Tab (o Y) passa da carriera a campagna, sessione, missione, sortita. E esporta la carriera.
		static const int32 ScopeOrder[] = {3, 4, 2, 1, 0};
		static const TCHAR* ScopeNames[] = {TEXT("di carriera"), TEXT("della campagna in corso"), TEXT("di questa sessione di gioco"), TEXT("della missione in corso"), TEXT("della sortita in corso")};
		if (!bAch && (PlayerOwner->WasInputKeyJustPressed(EKeys::Tab) || PlayerOwner->WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Top))) { MenuEdit = (MenuEdit + 1) % 5; MenuScroll = 0; MenuNote.Reset(); }
		if (!bAch && PlayerOwner->WasInputKeyJustPressed(EKeys::E))
		{
			const FString Dir = St->Export();
			MenuNote = Dir.IsEmpty() ? FString(TEXT("Non riesco a esportare.")) : FString::Printf(TEXT("Esportate carriera.csv e carriera.json in %s"), *Dir);
		}
		const TArray<FMelStatRow> Rows = bAch ? TArray<FMelStatRow>() : St->StatRows(ScopeOrder[FMath::Clamp(MenuEdit, 0, 4)]);
		const TArray<FMelAchRow> Achs = bAch ? St->AchievementRows() : TArray<FMelAchRow>();
		TArray<FString> Cats;
		if (bAch) { for (const FMelAchRow& A : Achs) Cats.AddUnique(A.Category); }
		else { for (const FMelStatRow& R : Rows) Cats.AddUnique(R.Category); }
		if (Cats.Num() == 0) { DrawText(TEXT("Catalogo non caricato."), kBad, X0, Top, F, S * 1.4f); if (K.Back()) OpenMenu(MenuBack); return; }
		if (K.Left()) { MenuTab = (MenuTab + Cats.Num() - 1) % Cats.Num(); MenuScroll = 0; MenuSel = 0; }
		if (K.Right()) { MenuTab = (MenuTab + 1) % Cats.Num(); MenuScroll = 0; MenuSel = 0; }
		MenuTab = FMath::Clamp(MenuTab, 0, Cats.Num() - 1);
		DrawText(bAch ? FString(TEXT("Achievements")) : FString::Printf(TEXT("Statistiche %s"), ScopeNames[FMath::Clamp(MenuEdit, 0, 4)]), kText, X0, Top - 46.f * S, F, S * 1.5f);
		if (!bAch && !MenuNote.IsEmpty()) DrawText(MenuNote, MenuNote.StartsWith(TEXT("Non")) ? kBad : kOk, X0 + W * 0.36f, Top - 40.f * S, F, S * 1.05f);
		// Linguette delle categorie, su una o due righe.
		float Tx = X0, Ty = Top;
		for (int32 i = 0; i < Cats.Num(); ++i)
		{
			int32 Have = 0, All = 0;
			if (bAch) for (const FMelAchRow& A : Achs) if (A.Category == Cats[i]) { ++All; Have += A.bUnlocked; }
			const FString Label = bAch ? FString::Printf(TEXT("%s %d/%d"), *Cats[i], Have, All) : Cats[i];
			float Tw = 0.f, Th = 0.f;
			GetTextSize(Label, Tw, Th, F, S * 1.1f);
			if (Tx + Tw + 20.f > W * 0.93f) { Tx = X0; Ty += Th + 14.f; }
			if (i == MenuTab) DrawRect(FLinearColor(1.f, 0.8f, 0.35f, 0.2f), Tx - 8.f, Ty - 4.f, Tw + 16.f, Th + 8.f);
			DrawText(Label, i == MenuTab ? kGold : kDim, Tx, Ty, F, S * 1.1f);
			Tx += Tw + 26.f;
		}
		const float Y0 = Ty + 46.f * S, RowH = bAch ? 52.f * S : 30.f * S;
		const int32 Fit = FMath::Max(1, static_cast<int32>((H * 0.90f - Y0) / RowH));
		TArray<int32> Idx;
		if (bAch) { for (int32 i = 0; i < Achs.Num(); ++i) if (Achs[i].Category == Cats[MenuTab]) Idx.Add(i); }
		else { for (int32 i = 0; i < Rows.Num(); ++i) if (Rows[i].Category == Cats[MenuTab]) Idx.Add(i); }
		const int32 MaxScroll = FMath::Max(0, Idx.Num() - Fit);
		if (bAch)
		{
			if (K.Down()) ++MenuScroll;
			if (K.Up()) --MenuScroll;
			if (K.PageDown()) MenuScroll += Fit;
			if (K.PageUp()) MenuScroll -= Fit;
		}
		else
		{
			// Statistiche: su e giù muovono un cursore; a destra la ripartizione della statistica scelta.
			if (K.Down()) ++MenuSel;
			if (K.Up()) --MenuSel;
			if (K.PageDown()) MenuSel += Fit;
			if (K.PageUp()) MenuSel -= Fit;
			MenuSel = FMath::Clamp(MenuSel, 0, FMath::Max(Idx.Num() - 1, 0));
			if (MenuSel < MenuScroll) MenuScroll = MenuSel;
			if (MenuSel >= MenuScroll + Fit) MenuScroll = MenuSel - Fit + 1;
		}
		MenuScroll = FMath::Clamp(MenuScroll, 0, MaxScroll);
		for (int32 r = 0; r < Fit && r + MenuScroll < Idx.Num(); ++r)
		{
			const float Y = Y0 + r * RowH;
			if (r % 2 == 0) DrawRect(FLinearColor(1.f, 1.f, 1.f, 0.03f), X0 - 10.f, Y - 3.f, W * 0.84f, RowH);
			if (!bAch)
			{
				const FMelStatRow& R = Rows[Idx[r + MenuScroll]];
				const bool bCur = r + MenuScroll == MenuSel;
				if (bCur) DrawRect(FLinearColor(1.f, 0.8f, 0.35f, 0.16f), X0 - 10.f, Y - 3.f, W * 0.46f, RowH);
				DrawText(R.Name, bCur ? kGold : kText, X0, Y, F, S * 1.2f);
				DrawText(R.Value, R.Value == TEXT("—") ? kDim : kGold, X0 + W * 0.30f, Y, F, S * 1.2f);
			}
			else
			{
				const FMelAchRow& A = Achs[Idx[r + MenuScroll]];
				DrawRect(A.bUnlocked ? kOk : FLinearColor(0.3f, 0.32f, 0.36f), X0 - 2.f, Y + 4.f, 14.f * S, 14.f * S);
				DrawText(A.Title, A.bUnlocked ? kGold : kText, X0 + 26.f * S, Y, F, S * 1.25f);
				DrawText(A.Detail, kDim, X0 + 26.f * S, Y + 22.f * S, F, S * 1.0f);
				DrawText(FString::Printf(TEXT("%d punti"), A.Points), A.bUnlocked ? kOk : kDim, X0 + W * 0.74f, Y, F, S * 1.1f);
				if (A.Progress >= 0.f)
				{
					const float Bx = X0 + W * 0.56f, Bw = W * 0.15f;
					DrawRect(FLinearColor(0.2f, 0.22f, 0.25f), Bx, Y + 6.f, Bw, 8.f * S);
					DrawRect(kGold, Bx, Y + 6.f, Bw * A.Progress, 8.f * S);
					DrawText(A.ProgressText, kDim, Bx, Y + 22.f * S, F, S * 0.95f);
				}
			}
		}
		if (!bAch && Idx.IsValidIndex(MenuSel))
		{
			// Riquadro a destra: il primato (in carriera) e la ripartizione per dimensione della statistica sotto il cursore.
			const FMelStatRow& Cur = Rows[Idx[MenuSel]];
			const float Px = X0 + W * 0.50f;
			float Py = Y0;
			DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.25f), Px - 14.f, Y0 - 8.f, W * 0.36f, H * 0.90f - Y0);
			DrawText(Cur.Name, kGold, Px, Py, F, S * 1.25f);
			Py += 30.f * S;
			if (!Cur.Record.IsEmpty()) { DrawText(Cur.Record, kText, Px, Py, F, S * 1.05f); Py += 28.f * S; }
			const TArray<FMelStatRow> Parts = St->Breakdown(Cur.Id, ScopeOrder[FMath::Clamp(MenuEdit, 0, 4)]);
			if (Parts.Num() == 0) DrawText(Cur.Value == TEXT("—") ? TEXT("Ancora nessun valore.") : TEXT("Nessuna ripartizione per questa statistica."), kDim, Px, Py, F, S * 1.05f);
			FString Dim;
			for (const FMelStatRow& P : Parts)
			{
				if (Py > H * 0.86f) { DrawText(TEXT("…"), kDim, Px, Py, F, S * 1.1f); break; }
				if (P.Category != Dim) { Dim = P.Category; Py += 6.f * S; DrawText(FString::Printf(TEXT("per %s"), *Dim).ToUpper(), kDim, Px, Py, F, S * 0.95f); Py += 22.f * S; }
				DrawText(P.Name, kText, Px + 14.f * S, Py, F, S * 1.08f);
				DrawText(P.Value, kGold, Px + W * 0.20f, Py, F, S * 1.08f);
				Py += 24.f * S;
			}
		}
		if (MaxScroll > 0) DrawText(FString::Printf(TEXT("%d–%d di %d"), MenuScroll + 1, FMath::Min(MenuScroll + Fit, Idx.Num()), Idx.Num()), kDim, W * 0.82f, H * 0.93f, F, S * 1.1f);
		Foot(bAch ? TEXT("sinistra e destra (o LB, RB): categoria   ·   su e giù, Pag: scorri   ·   Esc o B: indietro")
				  : TEXT("sinistra e destra (o LB, RB): categoria   ·   su e giù: statistica   ·   Tab o Y: ambito   ·   E: esporta   ·   Esc o B: indietro"));
		if (K.Back()) OpenMenu(MenuBack);
		return;
	}
	OpenMenu(MenuBack);
}
