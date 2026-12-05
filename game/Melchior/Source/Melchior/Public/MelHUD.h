// Schermo del pilota: OSD del visore (griglia di caratteri del nucleo hud/) e pannello della stazione di terra con
// stato del mondo, compiti e ultimi eventi. Provvisorio: il font Melchior e la stazione Orvel GCS completa verranno poi.
#pragma once
#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "MelHUD.generated.h"

UCLASS()
class MELCHIOR_API AMelHUD : public AHUD
{
	GENERATED_BODY()
public:
	virtual void DrawHUD() override;
	// G mostra o nasconde il riquadro dei compiti; M (o la levetta destra premuta) apre la stazione di terra;
	// -MelSenzaHud nasconde tutto (immagini pulite); -MelGcs apre la stazione all'avvio (prove).
	bool bShowPanel = false;
	bool bShowHelp = false;   // schermata dei comandi (H, o Start sul pad)
	TArray<struct FMelStatsNotice> StatNotices;   // avvisi di achievements e gradi in coda
	float StatNoticeS = 0.f;
	bool bGoneReload = false;
	float GoneS = 0.f;   // da quanti secondi il drone non vola più (riquadro «drone distrutto»)
	int32 SortiesSeen = -1;
	void DrawHelp();
	// Menu di gioco (piano M1): 0 chiuso, 1 principale, 2 pausa, 3 profili, 4 statistiche, 5 achievements, 6 comandi.
	int32 MenuScreen = 0, MenuBack = 1, MenuSel = 0, MenuTab = 0, MenuScroll = 0, MenuEdit = 0;   // MenuEdit: 0 no, 1 nuovo, 2 copia, 3 rinomina
	bool bMenuStarted = false;
	FString MenuText, MenuNote, MenuConfirm;
	void DrawMenu();
	void OpenMenu(int32 Screen);
	// Missioni (design/14): briefing dell'ordine proposto o in corso, debriefing dell'ultima missione conclusa.
	bool bShowMission = false;
	double DebriefSeenAt = 0.0;
	void DrawBriefing(const class AMelDronePawn* Pawn, const class UMelWorldSubsystem* Mondo);
	void DrawDebrief(const class AMelDronePawn* Pawn, const class UMelWorldSubsystem* Mondo);
	float DrawWrapped(const FString& Text, float X, float Y, float MaxW, const FLinearColor& C, float Scale);
	void DrawMapSquare(float X, float Y, float Size, double Wx0, double Wy1, double Span);
	void DrawHit(const struct FMelHitView& V);

private:
	// Atlante del font Melchior (tenuto vivo qui: un puntatore statico verrebbe raccolto dal garbage collector).
	UPROPERTY()
	TObjectPtr<class UTexture2D> FontTexture;
	UPROPERTY()
	TObjectPtr<class UTexture2D> FontTextureHd;
	bool bFontLoaded = false;
	// Stazione di terra Orvel GCS: carta, pannelli e striscia degli eventi (a schermo intero sopra il video).
	void DrawGcs(const class AMelDronePawn* Pawn, const class UMelWorldSubsystem* Mondo);
	UPROPERTY()
	TObjectPtr<class UTexture2D> MapTexture;
	int32 ZoomIndex = 2;        // 32, 16, 8, 4, 2 km di lato
	bool bFollowDrone = true;
};
