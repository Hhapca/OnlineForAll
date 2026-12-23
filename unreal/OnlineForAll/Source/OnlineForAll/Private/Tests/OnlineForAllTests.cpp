#include "CoreMinimal.h"
#include "Math/RandomStream.h"
#include "Misc/AutomationTest.h"
#include "../OnlineForAllVoice.h"

#if WITH_DEV_AUTOMATION_TESTS

/** Sound in, small packets, the same sound out: without a microphone and without loudspeakers. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOFAVoiceCodecTest, "OnlineForAll.Voice.Codec", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FOFAVoiceCodecTest::RunTest(const FString&)
{
	FOFAVoice Voice;
	const int32 Samples = FOFAVoice::Rate / 10;
	double In = 0, Out = 0;
	int32 Biggest = 0, Heard = 0;
	for (int32 Piece = 0; Piece < 10; ++Piece)
	{
		TArray<uint8> Pcm;
		Pcm.SetNumUninitialized(Samples * 2);
		int16* Values = reinterpret_cast<int16*>(Pcm.GetData());
		for (int32 I = 0; I < Samples; ++I)
		{
			Values[I] = static_cast<int16>(8000.0 * FMath::Sin(2.0 * UE_DOUBLE_PI * 220.0 * (Piece * Samples + I) / FOFAVoice::Rate));
			In += FMath::Square(static_cast<double>(Values[I]));
		}
		const TArray<uint8> Packet = Voice.Encode(Pcm);
		Biggest = FMath::Max(Biggest, Packet.Num());
		const TArray<uint8> Back = Voice.Decode(1, Packet.GetData(), Packet.Num());
		const int16* Played = reinterpret_cast<const int16*>(Back.GetData());
		for (int32 I = 0; I < Back.Num() / 2; ++I) { Out += FMath::Square(static_cast<double>(Played[I])); }
		Heard += Back.Num() / 2;
	}
	AddInfo(FString::Printf(TEXT("biggest packet %d bytes, %d samples of %d"), Biggest, Heard, Samples * 10));
	TestTrue(TEXT("packets fit the network"), Biggest > 0 && Biggest <= 900);
	TestTrue(TEXT("nothing is lost"), Heard >= Samples * 9);
	TestTrue(TEXT("the sound is as loud as before"), Out > In * 0.5 && Out < In * 1.5);
	return true;
}

/** Packets that no honest program would send. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOFAVoiceForgedTest, "OnlineForAll.Voice.Forged", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FOFAVoiceForgedTest::RunTest(const FString&)
{
	FOFAVoice Voice;
	FRandomStream Random(7);
	AddExpectedError(TEXT("decode"), EAutomationExpectedErrorFlags::Contains, -1);
	for (int32 Try = 0; Try < 2000; ++Try)
	{
		TArray<uint8> Packet;
		Packet.SetNumUninitialized(Random.RandRange(0, 900));
		for (uint8& Byte : Packet) { Byte = static_cast<uint8>(Random.RandRange(0, 255)); }
		if (Packet.Num() > 0 && Try % 2) { Packet[0] = static_cast<uint8>(Random.RandRange(0, 6)); }
		if (Voice.Decode(1, Packet.GetData(), Packet.Num()).Num() > FOFAVoice::Rate * 2) { AddError(TEXT("too much sound")); }
	}
	return true;
}

#endif
