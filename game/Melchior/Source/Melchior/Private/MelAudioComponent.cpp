#include "MelAudioComponent.h"

UMelAudioComponent::UMelAudioComponent(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	NumChannels = 1;
	bAllowSpatialization = false;   // il pilota lo sente negli occhiali, non nello spazio
	bIsUISound = true;              // suona anche a gioco in pausa e non risente dell'ascoltatore
}

bool UMelAudioComponent::Init(int32& SampleRate)
{
	NumChannels = 1;
	FScopeLock L(&Lock);
	Synth = MakeUnique<mel::audio::Synth>(static_cast<double>(SampleRate));
	return true;
}

void UMelAudioComponent::SetState(const mel::audio::State& S)
{
	FScopeLock L(&Lock);
	Pending = S;
}

void UMelAudioComponent::Trigger(mel::audio::Cue C, float Gain)
{
	FScopeLock L(&Lock);
	if (Cues.Num() < 32) Cues.Emplace(C, Gain);
}

void UMelAudioComponent::Blast(mel::audio::Blast Kind, float Size, double DistanceM)
{
	FScopeLock L(&Lock);
	if (Blasts.Num() < 16) Blasts.Add({Kind, Size, DistanceM});
}

int32 UMelAudioComponent::OnGenerateAudio(float* OutAudio, int32 NumSamples)
{
	FScopeLock L(&Lock);
	if (!Synth)
	{
		FMemory::Memzero(OutAudio, sizeof(float) * NumSamples);
		return NumSamples;
	}
	Synth->setState(Pending);
	for (const TPair<mel::audio::Cue, float>& C : Cues) Synth->trigger(C.Key, C.Value);
	Cues.Reset();
	for (const FPendingBlast& B : Blasts) Synth->blast(B.Kind, B.Size, B.DistanceM);
	Blasts.Reset();
	Synth->render(OutAudio, NumSamples);
	double Sum = 0.0;
	for (int32 i = 0; i < NumSamples; ++i) Sum += static_cast<double>(OutAudio[i]) * OutAudio[i];
	Level.store(NumSamples > 0 ? static_cast<float>(FMath::Sqrt(Sum / NumSamples)) : 0.f);
	Blocks.fetch_add(1);
	return NumSamples;
}
