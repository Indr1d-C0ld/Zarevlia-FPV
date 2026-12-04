#include "MelGameMode.h"
#include "MelDronePawn.h"
#include "MelHUD.h"

AMelGameMode::AMelGameMode()
{
	DefaultPawnClass = AMelDronePawn::StaticClass();
	HUDClass = AMelHUD::StaticClass();
}
