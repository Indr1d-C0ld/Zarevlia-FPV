#include "MelStatsSubsystem.h"
#include "MelProfileSubsystem.h"
#include "Subsystems/SubsystemCollection.h"
#include "Containers/Ticker.h"
#include "Engine/GameInstance.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "mel/engine.hpp"

DEFINE_LOG_CATEGORY_STATIC(LogMelStats, Display, All);

FString UMelStatsSubsystem::SavePath() const { return FPaths::Combine(UMelProfileSubsystem::DirOf(Profile), TEXT("carriera.sav")); }

void UMelStatsSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	const TCHAR* Cmd = FCommandLine::Get();
	// Con le opzioni di prova che fanno partire un
	// mondo nuovo (le stesse che non salvano il mondo) il profilo non si legge e non si salva: le prove non sporcano la carriera.
	Profile = Collection.InitializeDependency<UMelProfileSubsystem>()->Active().Name;   // il profilo lo decide il sottosistema dei profili
	int32 IgnoredI = 0;
	float IgnoredF = 0.f;
	bPersistent = !(FParse::Param(Cmd, TEXT("MelMondoNuovo")) || FParse::Value(Cmd, TEXT("MelSeme="), IgnoredI) || FParse::Value(Cmd, TEXT("MelGiorni="), IgnoredF) || FParse::Value(Cmd, TEXT("MelOra="), IgnoredF));
	const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("../../design/achievements")));
	Catalog = new mel::Catalog(mel::Catalog::load(TCHAR_TO_UTF8(*Dir)));
	if (!Catalog->errors.empty() || Catalog->stats.empty())
	{
		UE_LOG(LogMelStats, Warning, TEXT("Melchior: catalogo di statistiche e achievements non letto da %s (%d errori): statistiche spente"), *Dir, static_cast<int32>(Catalog->errors.size()));
		delete Catalog;
		Catalog = nullptr;
		return;
	}
	Engine = new mel::StatsEngine(*Catalog);
	Engine->profileName = TCHAR_TO_UTF8(*Profile);
	bool bLoaded = false;
	if (bPersistent)
	{
		std::string Used;
		bLoaded = Engine->load(TCHAR_TO_UTF8(*SavePath()), &Used);
	}
	Engine->beginSession();
	// La campagna in corso del profilo ha il suo ambito (le statistiche «di campagna» ripartono con una campagna nuova).
	if (const UMelProfileSubsystem* Pc = Collection.InitializeDependency<UMelProfileSubsystem>())
		Engine->beginCampaign(TCHAR_TO_UTF8(*(Pc->Campaign.Started.IsEmpty() ? FString(TEXT("predefinita")) : Pc->Campaign.Started)));
	Collect();
	Notices.Reset();   // gli sblocchi già nel profilo non si annunciano di nuovo
	UE_LOG(LogMelStats, Display, TEXT("Melchior: statistiche: profilo «%s» %s, %d statistiche, %d achievements (%d sbloccati, %d punti, grado %s)%s"), *Profile,
		   bLoaded ? TEXT("ripreso") : TEXT("nuovo"), static_cast<int32>(Catalog->stats.size()), static_cast<int32>(Catalog->achievements.size()), Unlocked(), Points(), *RankName(),
		   bPersistent ? TEXT("") : TEXT("; prova: non si salva"));
	// Una volta al secondo. Il tempo passato si misura con l'orologio: il valore che arriva al contatore è la durata
	// dell'ultimo fotogramma, non dell'intervallo (sommandolo, il «tempo di gioco» contava un sessantesimo del vero).
	Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this, Last = FPlatformTime::Seconds()](float) mutable {
		const double Now = FPlatformTime::Seconds(), Dt = FMath::Clamp(Now - Last, 0.0, 5.0);   // un blocco lungo (caricamento) non conta per intero
		Last = Now;
		if (!Engine) return true;
		Engine->publish(mel::GameEvent("Session.Tick", Dt));
		SaveClock += Dt;
		if (SaveClock >= 60.0) { SaveClock = 0.0; Save(); }
		Collect();
		return true;
	}), 1.0f);
}

void UMelStatsSubsystem::Deinitialize()
{
	FTSTicker::GetCoreTicker().RemoveTicker(Ticker);
	if (Engine)
	{
		if (bSortie) Engine->endSortie(false);
		if (bMission) Engine->endMission();
		Engine->endSession();
		Save();
		if (FParse::Param(FCommandLine::Get(), TEXT("MelEsporta"))) Export();   // prove dell'esportazione
		UE_LOG(LogMelStats, Display, TEXT("Melchior: statistiche: fine sessione, %d achievements sbloccati, %d punti"), Unlocked(), Points());
		// Le statistiche di carriera che hanno un valore, in una riga (per le prove e per chi legge il registro).
		FString Line;
		for (const FMelStatRow& R : StatRows())
			if (R.Value != TEXT("—") && R.Value != TEXT("0") && R.Value != TEXT("0 min 00 s") && !(R.Value.StartsWith(TEXT("0 ")) && !R.Value.Contains(TEXT("min")))) Line += FString::Printf(TEXT("%s%s %s"), Line.IsEmpty() ? TEXT("") : TEXT("; "), *R.Name, *R.Value);
		UE_LOG(LogMelStats, Display, TEXT("Melchior: statistiche di carriera: %s"), Line.IsEmpty() ? TEXT("nessuna") : *Line);
	}
	delete Engine;
	delete Catalog;
	Engine = nullptr;
	Catalog = nullptr;
	Super::Deinitialize();
}

bool UMelStatsSubsystem::Save()
{
	if (!Engine || !bPersistent) return false;
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(SavePath()), true);
	return Engine->save(TCHAR_TO_UTF8(*SavePath()));
}

void UMelStatsSubsystem::Event(const TCHAR* Tag, double Value, const TMap<FString, FString>& Text, const TMap<FString, double>& Numbers)
{
	if (!Engine) return;
	mel::GameEvent E(TCHAR_TO_UTF8(Tag), Value);
	for (const auto& P : Text) E.with(TCHAR_TO_UTF8(*P.Key), std::string(TCHAR_TO_UTF8(*P.Value)));
	for (const auto& P : Numbers) E.with(TCHAR_TO_UTF8(*P.Key), P.Value);
	Engine->publish(E);
	Collect();
}

static mel::Attrs ToAttrs(const TMap<FString, FString>& M)
{
	mel::Attrs A;
	for (const auto& P : M) A[TCHAR_TO_UTF8(*P.Key)] = TCHAR_TO_UTF8(*P.Value);
	return A;
}

void UMelStatsSubsystem::BeginSortie(const TMap<FString, FString>& Context)
{
	if (!Engine || bSortie) return;
	Engine->beginSortie(ToAttrs(Context));
	bSortie = true;
	SortieUnlocks.Reset();
	SortiePoints = 0;
}

void UMelStatsSubsystem::EndSortie(bool bDroneLost)
{
	if (!Engine || !bSortie) return;
	const bool bAssisted = Engine->assisted();
	Engine->endSortie(bDroneLost);
	Collect();   // gli sblocchi decisi a fine sortita contano ancora per questa
	bSortie = false;
	// Riepilogo: le statistiche della sortita che hanno un valore, e ciò che si è sbloccato.
	Sortie = FMelSortieSummary();
	Sortie.bValid = true;
	Sortie.bLost = bDroneLost;
	Sortie.bAssisted = bAssisted;
	Sortie.When = FDateTime::Now().ToString(TEXT("%H:%M"));
	for (FMelStatRow& R : StatRows(0))
		if (R.Value != TEXT("—") && R.Value != TEXT("0") && R.Value != TEXT("0 min 00 s") && !(R.Value.StartsWith(TEXT("0 ")) && !R.Value.Contains(TEXT("min")))) Sortie.Rows.Add(MoveTemp(R));
	Sortie.Unlocks = SortieUnlocks;
	Sortie.Points = SortiePoints;
	++SortiesEnded;
	UE_LOG(LogMelStats, Display, TEXT("Melchior: sortita conclusa (%s): %d statistiche con un valore, %d sblocchi, %d punti"), bDroneLost ? TEXT("drone perso") : TEXT("drone salvo o impiegato"), Sortie.Rows.Num(), Sortie.Unlocks.Num(), Sortie.Points);
	Save();
}

void UMelStatsSubsystem::RestartCampaign(const FString& Id)
{
	if (!Engine) return;
	Engine->endCampaign();
	Engine->beginCampaign(TCHAR_TO_UTF8(*Id));
}

void UMelStatsSubsystem::BeginMission(const TMap<FString, FString>& Context)
{
	if (!Engine || bMission) return;
	Engine->beginMission(ToAttrs(Context));
	bMission = true;
	Engine->publish(mel::GameEvent("Mission.Started"));
}

void UMelStatsSubsystem::EndMission()
{
	if (!Engine || !bMission) return;
	Engine->endMission();
	bMission = false;
	Collect();
	Save();
}

void UMelStatsSubsystem::Collect()
{
	if (!Engine) return;
	for (const mel::Unlock& U : Engine->drainNotifications())
	{
		const auto It = Catalog->achIndex.find(U.id);
		FMelStatsNotice N;
		N.Points = U.points;
		if (It != Catalog->achIndex.end())
		{
			const mel::AchievementDef& A = Catalog->achievements[It->second];
			N.Title = UTF8_TO_TCHAR(A.titleIt.c_str());
			N.Detail = UTF8_TO_TCHAR(A.descIt.c_str());
		}
		else N.Title = UTF8_TO_TCHAR(U.id.c_str());
		UE_LOG(LogMelStats, Display, TEXT("Melchior: achievement sbloccato: %s (%s)  +%d punti"), *N.Title, UTF8_TO_TCHAR(U.id.c_str()), U.points);
		if (bSortie) { SortieUnlocks.Add(FString::Printf(TEXT("%s   +%d"), *N.Title, U.points)); SortiePoints += U.points; }
		Notices.Add(MoveTemp(N));
	}
	for (int32 R : Engine->drainRankUps())
		if (R >= 0 && R < static_cast<int32>(Catalog->ranks.size()))
		{
			FMelStatsNotice N;
			N.bRank = true;
			N.Title = UTF8_TO_TCHAR(Catalog->ranks[R].nameIt.c_str());
			N.Points = Engine->points();
			UE_LOG(LogMelStats, Display, TEXT("Melchior: grado raggiunto: %s (%d punti)"), *N.Title, N.Points);
			Notices.Add(MoveTemp(N));
		}
}

TArray<FMelStatsNotice> UMelStatsSubsystem::TakeNotices()
{
	TArray<FMelStatsNotice> Out = MoveTemp(Notices);
	Notices.Reset();
	return Out;
}

// Il valore di una statistica scritto per esteso, secondo tipo e unità.
static FString FormatStat(const mel::StatDef& D, double V)
{
	const FString Unit = UTF8_TO_TCHAR(D.unit.c_str());
	if (D.type == mel::StatType::Time || Unit == TEXT("s"))
	{
		const int32 S = FMath::RoundToInt32(V);
		return S >= 3600 ? FString::Printf(TEXT("%d h %02d min"), S / 3600, (S % 3600) / 60) : FString::Printf(TEXT("%d min %02d s"), S / 60, S % 60);
	}
	if (D.type == mel::StatType::Ratio) return FString::Printf(TEXT("%.0f %%"), V);   // il motore dà già la percentuale
	if (Unit == TEXT("m") && V >= 10000.0) return FString::Printf(TEXT("%.1f km"), V / 1000.0);
	if (FMath::Abs(V - FMath::RoundToDouble(V)) < 1e-6) return FString::Printf(TEXT("%.0f %s"), V, *Unit).TrimEnd();
	return FString::Printf(TEXT("%.1f %s"), V, *Unit).TrimEnd();
}

TArray<FMelStatRow> UMelStatsSubsystem::Breakdown(const FString& StatId, int32 Scope) const
{
	TArray<FMelStatRow> Out;
	if (!Engine) return Out;
	const int32 Idx = Catalog->stat(TCHAR_TO_UTF8(*StatId));
	if (Idx < 0) return Out;
	const mel::StatDef& D = Catalog->stats[Idx];
	const mel::Scope Sc = static_cast<mel::Scope>(FMath::Clamp(Scope, 0, mel::kScopes - 1));
	for (size_t i = 0; i < D.declaredDims && i < D.dims.size(); ++i)
		for (const auto& Pv : Engine->breakdown(D.id, Sc, D.dims[i]))
		{
			FMelStatRow R;
			R.Category = UTF8_TO_TCHAR(D.dims[i].c_str());
			R.Name = UTF8_TO_TCHAR(Pv.first.c_str());
			R.Value = FormatStat(D, Pv.second);
			Out.Add(MoveTemp(R));
		}
	return Out;
}

FString UMelStatsSubsystem::Export()
{
	if (!Engine) return FString();
	const FString Dir = UMelProfileSubsystem::DirOf(Profile);
	IFileManager::Get().MakeDirectory(*Dir, true);
	const bool bCsv = Engine->exportCsv(TCHAR_TO_UTF8(*FPaths::Combine(Dir, TEXT("carriera.csv"))));
	const bool bJson = Engine->exportJson(TCHAR_TO_UTF8(*FPaths::Combine(Dir, TEXT("carriera.json"))));
	UE_LOG(LogMelStats, Display, TEXT("Melchior: statistiche esportate in %s: csv %s, json %s"), *Dir, bCsv ? TEXT("sì") : TEXT("no"), bJson ? TEXT("sì") : TEXT("no"));
	return bCsv && bJson ? Dir : FString();
}

TArray<FMelStatRow> UMelStatsSubsystem::StatRows(int32 Scope) const
{
	TArray<FMelStatRow> Out;
	if (!Engine) return Out;
	for (const mel::StatDef& D : Catalog->stats)
	{
		FMelStatRow R;
		R.Category = UTF8_TO_TCHAR(D.category.c_str());
		R.Name = UTF8_TO_TCHAR(D.nameIt.c_str());
		const mel::Scope Sc = static_cast<mel::Scope>(FMath::Clamp(Scope, 0, mel::kScopes - 1));
		if (!D.has(Sc) && !(Sc == mel::Campaign && D.has(mel::Career))) continue;   // la statistica non esiste in questo ambito
		const std::optional<double> V = Engine->value(D.id, Sc);
		R.Id = UTF8_TO_TCHAR(D.id.c_str());
		R.Value = V ? FormatStat(D, *V) : FString(TEXT("—"));
		if (Sc == mel::Career)
			if (const mel::Record* Rec = Engine->record(D.id))
				R.Record = FString::Printf(TEXT("primato: %s, il %s%s"), *FormatStat(D, Rec->value), *FDateTime::FromUnixTimestamp(Rec->time).ToString(TEXT("%d/%m/%Y")),
										   Rec->drone.empty() ? TEXT("") : *FString::Printf(TEXT(", con %s"), UTF8_TO_TCHAR(Rec->drone.c_str())));
		Out.Add(MoveTemp(R));
	}
	return Out;
}

TArray<FMelAchRow> UMelStatsSubsystem::AchievementRows() const
{
	TArray<FMelAchRow> Out;
	if (!Engine) return Out;
	for (const mel::AchievementDef& A : Catalog->achievements)
	{
		FMelAchRow R;
		R.Category = UTF8_TO_TCHAR(A.category.c_str());
		R.bUnlocked = Engine->unlocked(A.id);
		R.Points = A.points;
		// Un achievement nascosto mostra titolo e descrizione solo dopo lo sblocco.
		if (A.hidden && !R.bUnlocked) { R.Title = TEXT("???"); R.Detail = TEXT("Achievement nascosto."); }
		else
		{
			R.Title = UTF8_TO_TCHAR(A.titleIt.c_str());
			R.Detail = UTF8_TO_TCHAR(A.descIt.c_str());
			if (!R.bUnlocked)
				if (const auto Pr = Engine->progress(A.id))
					if (Pr->second > 0)
					{
						R.Progress = static_cast<float>(FMath::Clamp(Pr->first / Pr->second, 0.0, 1.0));
						R.ProgressText = FString::Printf(TEXT("%.0f %%"), 100.0 * FMath::Clamp(Pr->first / Pr->second, 0.0, 1.0));   // le unità grezze (secondi, metri) non dicono nulla
					}
		}
		Out.Add(MoveTemp(R));
	}
	return Out;
}

TArray<FMelProfileSummary> UMelStatsSubsystem::ProfileSummaries() const
{
	TArray<FMelProfileSummary> Out;
	const UMelProfileSubsystem* Pr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMelProfileSubsystem>() : nullptr;
	if (!Engine || !Pr) return Out;
	auto Fill = [](const mel::StatsEngine& E, FMelProfileSummary& S) {
		S.Points = E.points();
		S.Unlocked = static_cast<int32>(E.unlocks().size());
		if (const mel::RankDef* R = E.rank()) S.Rank = UTF8_TO_TCHAR(R->nameIt.c_str());
		const int32 T = FMath::RoundToInt32(E.value("Stat.Flight.Time", mel::Career).value_or(0));
		S.FlightTime = T >= 3600 ? FString::Printf(TEXT("%d h %02d min"), T / 3600, (T % 3600) / 60) : FString::Printf(TEXT("%d min %02d s"), T / 60, T % 60);
		S.Sorties = FMath::RoundToInt32(E.value("Stat.Flight.Sorties", mel::Career).value_or(0));
		S.Hits = FMath::RoundToInt32(E.value("Stat.Combat.Hits", mel::Career).value_or(0));
		S.Missions = FMath::RoundToInt32(E.value("Stat.Mission.Completed", mel::Career).value_or(0));
	};
	TArray<FString> Names;
	for (const FMelProfile& P : Pr->List()) Names.Add(P.Name);
	Names.AddUnique(Profile);   // quello in uso c'è anche se non è ancora sul disco
	for (const FString& N : Names)
	{
		FMelProfileSummary S;
		S.Name = N;
		S.bCurrent = N == Profile;
		if (S.bCurrent) Fill(*Engine, S);
		else
		{
			mel::StatsEngine Other(*Catalog);
			if (Other.load(TCHAR_TO_UTF8(*FPaths::Combine(UMelProfileSubsystem::DirOf(N), TEXT("carriera.sav"))))) Fill(Other, S);
			else S.Rank = TEXT("nessuna carriera salvata");
		}
		Out.Add(MoveTemp(S));
	}
	Out.Sort([](const FMelProfileSummary& A, const FMelProfileSummary& B) { return A.Points > B.Points; });
	return Out;
}

int32 UMelStatsSubsystem::Points() const { return Engine ? Engine->points() : 0; }
int32 UMelStatsSubsystem::Unlocked() const { return Engine ? static_cast<int32>(Engine->unlocks().size()) : 0; }
FString UMelStatsSubsystem::RankName() const
{
	const mel::RankDef* R = Engine ? Engine->rank() : nullptr;
	return R ? FString(UTF8_TO_TCHAR(R->nameIt.c_str())) : FString(TEXT("—"));
}

bool UMelStatsSubsystem::CareerValue(const TCHAR* Stat, double& Out) const
{
	if (!Engine) return false;
	const std::optional<double> V = Engine->value(TCHAR_TO_UTF8(Stat), mel::Career);
	if (!V) return false;
	Out = *V;
	return true;
}
