#pragma once

#include "CoreMinimal.h"
#include "Components/SynthComponent.h"
#include "mel/audio.hpp"
#include "MelAudioComponent.generated.h"

/** Suona il nucleo audio di Melchior (audio/): motori dai giri del simulatore, aria, urti, toni d'avviso.
 *  Il gioco aggiorna lo stato a ogni fotogramma; la sintesi gira nel filo dell'audio. */
UCLASS()
class MELCHIOR_API UMelAudioComponent : public USynthComponent
{
	GENERATED_BODY()

public:
	UMelAudioComponent(const FObjectInitializer& ObjectInitializer);
	void SetState(const mel::audio::State& S);
	void Trigger(mel::audio::Cue C, float Gain = 1.f);
	/** Scoppio di grandezza Size a DistanceM metri dall'ascoltatore: arriva con il ritardo del suono. */
	void Blast(mel::audio::Blast Kind, float Size, double DistanceM);
	/** Livello efficace dell'ultimo blocco generato e numero di blocchi (per il registro e le prove). */
	float GetLevel() const { return Level.load(); }
	int32 GetBlocks() const { return Blocks.load(); }

protected:
	virtual bool Init(int32& SampleRate) override;
	virtual int32 OnGenerateAudio(float* OutAudio, int32 NumSamples) override;

private:
	FCriticalSection Lock;
	mel::audio::State Pending;
	TArray<TPair<mel::audio::Cue, float>> Cues;
	struct FPendingBlast { mel::audio::Blast Kind; float Size; double DistanceM; };
	TArray<FPendingBlast> Blasts;
	TUniquePtr<mel::audio::Synth> Synth;
	std::atomic<float> Level{0.f};
	std::atomic<int32> Blocks{0};
};
