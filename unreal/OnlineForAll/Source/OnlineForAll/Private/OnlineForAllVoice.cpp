#include "OnlineForAllVoice.h"

#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "Interfaces/VoiceCapture.h"
#include "Interfaces/VoiceCodec.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundWaveProcedural.h"
#include "VoiceModule.h"

FOFAVoice::~FOFAVoice()
{
	Stop();
	StopAll();
}

bool FOFAVoice::Start()
{
	if (Capture) { return true; }
	Capture = FVoiceModule::Get().CreateVoiceCapture(FString(), Rate, 1);
	if (Capture && !Capture->Start()) { Capture.Reset(); }
	Left.Reset();
	return Capture.IsValid();
}

void FOFAVoice::Stop()
{
	if (Capture)
	{
		Capture->Stop();
		Capture->Shutdown();
		Capture.Reset();
	}
}

void FOFAVoice::Collect(TFunctionRef<void(const TArray<uint8>&)> Send)
{
	if (!Capture) { return; }
	uint32 Available = 0;
	if (Capture->GetCaptureState(Available) != EVoiceCaptureState::Ok || Available == 0) { return; }
	TArray<uint8> Pcm;
	Pcm.SetNumUninitialized(static_cast<int32>(Available));
	uint32 Written = 0;
	if (Capture->GetVoiceData(Pcm.GetData(), Available, Written) != EVoiceCaptureState::Ok || Written == 0) { return; }
	Pcm.SetNum(static_cast<int32>(Written));
	// 100 ms at a time: a packet stays small, and a slow frame does not make a big one
	constexpr int32 Piece = Rate / 10 * 2;
	for (int32 At = 0; At < Pcm.Num(); At += Piece)
	{
		const TArray<uint8> Packet = Encode(TArray<uint8>(Pcm.GetData() + At, FMath::Min(Piece, Pcm.Num() - At)));
		if (Packet.Num() > 0) { Send(Packet); }
	}
}

TArray<uint8> FOFAVoice::Encode(const TArray<uint8>& Pcm)
{
	if (!Encoder) { Encoder = FVoiceModule::Get().CreateVoiceEncoder(Rate, 1, EAudioEncodeHint::VoiceEncode_Voice); }
	TArray<uint8> Out;
	if (!Encoder) { return Out; }
	Left.Append(Pcm);
	Out.SetNumUninitialized(900);
	uint32 Size = static_cast<uint32>(Out.Num());
	// the encoder takes whole pieces of 20 ms and says how much is left for the next time
	const int32 Rest = Encoder->Encode(Left.GetData(), static_cast<uint32>(Left.Num()), Out.GetData(), Size);
	Left.RemoveAt(0, Left.Num() - FMath::Clamp(Rest, 0, Left.Num()));
	Out.SetNum(static_cast<int32>(Size));
	return Out;
}

TArray<uint8> FOFAVoice::Decode(int64 Speaker, const uint8* Packet, int32 Size)
{
	// what comes from the network may be forged: the table at its beginning must be all there before the engine reads it
	if (!Packet || Size < 2 || Size < 2 + 2 * static_cast<int32>(Packet[0])) { return TArray<uint8>(); }
	FSpeaker& S = Speakers.FindOrAdd(Speaker);
	if (!S.Decoder) { S.Decoder = FVoiceModule::Get().CreateVoiceDecoder(Rate, 1); }
	TArray<uint8> Pcm;
	if (!S.Decoder) { return Pcm; }
	Pcm.SetNumUninitialized(Rate * 2);
	uint32 Written = static_cast<uint32>(Pcm.Num());
	S.Decoder->Decode(Packet, static_cast<uint32>(Size), Pcm.GetData(), Written);
	Pcm.SetNum(FMath::Min(static_cast<int32>(Written), Pcm.Num()));
	return Pcm;
}

void FOFAVoice::Play(UWorld* World, int64 Speaker, const uint8* Packet, int32 Size, float Volume, const FVector* At)
{
	const TArray<uint8> Pcm = Decode(Speaker, Packet, Size);
	FSpeaker& S = Speakers.FindOrAdd(Speaker);
	S.LastHeard = FPlatformTime::Seconds();
	if (Pcm.Num() == 0 || !World || !World->GetAudioDeviceRaw()) { return; }
	if (!S.Wave)
	{
		S.Wave = NewObject<USoundWaveProcedural>();
		S.Wave->SetSampleRate(Rate);
		S.Wave->NumChannels = 1;
		S.Wave->Duration = INDEFINITELY_LOOPING_DURATION;
		S.Wave->SoundGroup = SOUNDGROUP_Voice;
		S.Wave->bLooping = false;
	}
	if (!IsValid(S.Sound) || S.Sound->GetWorld() != World)
	{
		S.Sound = NewObject<UAudioComponent>(World);
		S.Sound->bAutoActivate = false;
		S.Sound->bAutoDestroy = false;
		S.Sound->bIsUISound = false;
		// the volume by the distance has been decided by the host; here only the direction
		S.Sound->bOverrideAttenuation = true;
		S.Sound->AttenuationOverrides.bAttenuate = false;
		S.Sound->AttenuationOverrides.bSpatialize = true;
		S.Sound->SetSound(S.Wave);
		S.Sound->RegisterComponentWithWorld(World);
	}
	S.Sound->bAllowSpatialization = At != nullptr;
	if (At) { S.Sound->SetWorldLocation(*At); }
	S.Sound->SetVolumeMultiplier(Volume);
	// more than half a second waiting: the clocks have drifted, better to skip than to answer late
	if (S.Wave->GetAvailableAudioByteCount() > Rate) { S.Wave->ResetAudio(); }
	S.Wave->QueueAudio(Pcm.GetData(), Pcm.Num());
	if (!S.Sound->IsPlaying()) { S.Sound->Play(); }
}

void FOFAVoice::Forget(int64 Speaker)
{
	if (FSpeaker* S = Speakers.Find(Speaker))
	{
		if (IsValid(S->Sound)) { S->Sound->Stop(); S->Sound->DestroyComponent(); }
		Speakers.Remove(Speaker);
	}
}

void FOFAVoice::StopAll()
{
	TArray<int64> Ids;
	Speakers.GetKeys(Ids);
	for (const int64 Id : Ids) { Forget(Id); }
}

bool FOFAVoice::IsTalking(int64 Speaker) const
{
	const FSpeaker* S = Speakers.Find(Speaker);
	return S && FPlatformTime::Seconds() - S->LastHeard < 0.3;
}

void FOFAVoice::AddReferencedObjects(FReferenceCollector& Collector)
{
	for (auto& S : Speakers)
	{
		Collector.AddReferencedObject(S.Value.Wave);
		Collector.AddReferencedObject(S.Value.Sound);
	}
}
