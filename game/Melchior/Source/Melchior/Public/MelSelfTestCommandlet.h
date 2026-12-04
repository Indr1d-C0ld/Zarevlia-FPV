// Autoverifica del progetto dentro Unreal: classi di gioco, simulatore di volo, cataloghi, comandi.
// Uso: UnrealEditor-Cmd Melchior.uproject -run=MelSelfTest -unattended -nullrhi
#pragma once
#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "MelSelfTestCommandlet.generated.h"

UCLASS()
class UMelSelfTestCommandlet : public UCommandlet
{
	GENERATED_BODY()
public:
	virtual int32 Main(const FString& Params) override;
};
