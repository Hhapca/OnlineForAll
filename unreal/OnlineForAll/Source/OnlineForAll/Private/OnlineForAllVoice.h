#pragma once

#include "CoreMinimal.h"
#include "OnlineForAllTypes.h"
#include "UObject/GCObject.h"

class IVoiceCapture;
class IVoiceDecoder;
class IVoiceEncoder;
class UAudioComponent;
class USoundWaveProcedural;
class UWorld;

/** Microphone, compression and playback, with Unreal's own Voice module (Opus). The core carries the packets. */
class FOFAVoice : public FGCObject
{
public:
	virtual ~FOFAVoice() override;
	/** False: no microphone. */
	bool Start();
	void Stop();
	bool IsOpen() const { return Capture.IsValid(); }
	/** A few times a frame at most: gives the packets ready to be sent. */
	void Collect(TFunctionRef<void(const TArray<uint8>&)> Send);
	/** Sound in, packet out; also without a microphone. Empty: more sound is needed. */
	TArray<uint8> Encode(const TArray<uint8>& Pcm);
	TArray<uint8> Decode(int64 Speaker, const uint8* Packet, int32 Size);
	/** At: null for a voice without a place (team, everybody). */
	void Play(UWorld* World, int64 Speaker, const uint8* Packet, int32 Size, float Volume, const FVector* At);
	void Forget(int64 Speaker);
	void StopAll();
	bool IsTalking(int64 Speaker) const;

	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString GetReferencerName() const override { return TEXT("FOFAVoice"); }

	static constexpr int32 Rate = 16000;

private:
	struct FSpeaker
	{
		TSharedPtr<IVoiceDecoder> Decoder;
		TObjectPtr<USoundWaveProcedural> Wave;
		TObjectPtr<UAudioComponent> Sound;
		double LastHeard = -1000;
	};
	TSharedPtr<IVoiceCapture> Capture;
	TSharedPtr<IVoiceEncoder> Encoder;
	TArray<uint8> Left;
	TMap<int64, FSpeaker> Speakers;
};
