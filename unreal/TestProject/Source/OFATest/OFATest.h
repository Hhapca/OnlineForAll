#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "GameFramework/Character.h"
#include "GameFramework/GameModeBase.h"
#include "OnlineForAllTypes.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "OFATest.generated.h"

UCLASS()
class AOFATestGameMode : public AGameModeBase
{
	GENERATED_BODY()
public:
	AOFATestGameMode();
};

/** A body that floats where it is put. */
UCLASS()
class AOFATestCharacter : public ACharacter
{
	GENERATED_BODY()
public:
	AOFATestCharacter();
	virtual void BeginPlay() override;
};

/**
 * Plays by itself what two people would do: -OFARole=host and -OFARole=join, on the same computer. Writes "OFATEST PASS" or
 * "OFATEST FAIL" and closes.
 */
UCLASS()
class UOFATestDriver : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

private:
	bool Tick(float);
	void Next(const TCHAR* Done);
	void Finish(bool bPass, const TCHAR* Why);
	void HostStep();
	void JoinStep();
	UFUNCTION() void HandleChat(const FOFAChatMessage& Message);
	UFUNCTION() void HandleEntered(int64 PlayerId);
	UFUNCTION() void HandleFailed(EOFAError Error);
	class UOnlineForAllSubsystem* Online() const;

	FTSTicker::FDelegateHandle Handle;
	FString Role;
	int32 Step = 0;
	double Started = 0, StepAt = 0;
	bool bDone = false;
	int64 Entered = 0;
	TArray<FString> Heard;
	float NearbyVolume = 0.f;
};
