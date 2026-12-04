#include "MelSelfTestCommandlet.h"
#include "Misc/Paths.h"
#include "MelDronePawn.h"
#include "MelGameMode.h"
#include "mel/catalog.hpp"
#include "mel/input.hpp"
#include "mel/osd.hpp"
#include "mel/world/world.hpp"
#include "mfm/drone.hpp"
#include "mfm/presets.hpp"

DEFINE_LOG_CATEGORY_STATIC(LogMelSelfTest, Display, All);

int32 UMelSelfTestCommandlet::Main(const FString& Params)
{
	int32 Failures = 0;
	auto Check = [&](bool bOk, const FString& What)
	{
		UE_LOG(LogMelSelfTest, Display, TEXT("[%s] %s"), bOk ? TEXT(" OK ") : TEXT("FAIL"), *What);
		if (!bOk) ++Failures;
	};

	// Classi di gioco registrate nella riflessione.
	Check(AMelDronePawn::StaticClass() != nullptr && AMelGameMode::StaticClass() != nullptr, TEXT("classi AMelDronePawn e AMelGameMode registrate"));

	// Simulatore: volo in QUOTA per 5 s a 30 m.
	{
		mfm::Drone D(mfm::presets::vespra7(0));
		D.resetInFlight({0, 0, 30});
		mfm::Environment Env;
		mfm::PilotInput In;
		In.armSwitch = true;
		In.mode = mfm::FlightMode::AltHold;
		D.step(In, Env, 0.001);
		In.throttle = 0.5;
		for (int i = 0; i < 5000; ++i) D.step(In, Env, 0.001);
		const double Z = D.telemetry().position.z;
		Check(D.telemetry().armed && FMath::Abs(Z - 30.0) < 2.0, FString::Printf(TEXT("Vespra-7 in QUOTA per 5 s: quota %.2f m, tensione %.1f V"), Z, D.telemetry().batteryVoltage));
	}

	// Cataloghi del repository (statistiche e achievements, OSD).
	const FString Repo = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("../..")));
	{
		const mel::Catalog C = mel::Catalog::load(TCHAR_TO_UTF8(*FPaths::Combine(Repo, TEXT("design/achievements"))));
		Check(C.errors.empty() && C.stats.size() == 112 && C.achievements.size() == 475,
			  FString::Printf(TEXT("catalogo statistiche: %d statistiche, %d achievements, %d errori"), (int)C.stats.size(), (int)C.achievements.size(), (int)C.errors.size()));
	}
	{
		const mel::osd::OsdCatalog O = mel::osd::OsdCatalog::load(TCHAR_TO_UTF8(*FPaths::Combine(Repo, TEXT("design/hud"))));
		Check(O.errors.empty() && O.elements.size() == 36, FString::Printf(TEXT("catalogo OSD: %d elementi, %d avvisi"), (int)O.elements.size(), (int)O.warnings.size()));
	}

	// Nucleo del mondo: tre giorni a tempo accelerato dai dati del repository.
	{
		mel::world::World W(1);
		const bool bOk = W.start(TCHAR_TO_UTF8(*FPaths::Combine(Repo, TEXT("world/data"))));
		if (bOk) W.advanceWorld(3 * 86400.0);
		Check(bOk && W.calendar().now().day == 4 && W.logistics().stats('U').departed > 0 && W.settlements().totalPresent() > 10000,
			  FString::Printf(TEXT("nucleo del mondo: %s, %d eventi"), bOk ? UTF8_TO_TCHAR(W.calendar().now().text().c_str()) : TEXT("dati mancanti"), (int)W.events().total()));
		Check(bOk && W.front().sectors() == 12 && W.factions().formations().size() > 30 && W.electronic().actors().size() > 30 && W.tasks().offeredTotal() > 0,
			  FString::Printf(TEXT("fazioni e fronte: %d settori, %d formazioni, %d attori elettronici, %d compiti offerti"), bOk ? W.front().sectors() : 0,
							  bOk ? (int)W.factions().formations().size() : 0, bOk ? (int)W.electronic().actors().size() : 0, bOk ? W.tasks().offeredTotal() : 0));
	}

	// Comandi: gamepad predefinito, levetta del gas in alto in modo 2.
	{
		mel::input::Controller Ctl(mel::input::defaultGamepadProfile());
		mel::input::RawState S;
		S.axes = {0, -1.0, 0, 0, 0, 0};
		S.buttons.assign(mel::input::GamepadButtons, false);
		const mel::input::Command& K = Ctl.update(S, 0.01);
		Check(FMath::Abs(K.throttleStick - 1.0) < 1e-9, TEXT("comandi: profilo del gamepad TRUST, modo 2"));
	}

	UE_LOG(LogMelSelfTest, Display, TEXT("autoverifica: %d errori"), Failures);
	return Failures == 0 ? 0 : 1;
}
