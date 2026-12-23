#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"

THIRD_PARTY_INCLUDES_START
#include "ofa/gameplay.h"
THIRD_PARTY_INCLUDES_END

#include "OnlineForAllLagCompensation.generated.h"

class USkeletalMeshComponent;

/** Somebody hit, looking at the world as the shooter saw it. */
USTRUCT(BlueprintType)
struct ONLINEFORALL_API FOFARewindHit
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") TObjectPtr<AActor> Actor = nullptr;
	/** The bone of the body part; None for who has no Physics Asset. */
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") FName Bone;
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") FVector Location = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") float Distance = 0.f;
};

/**
 * Lag compensation for the server. Register who can be hit; for a shot, the client sends GetShotTime() with the request and
 * the server calls ConfirmShot with it. Works without a lobby too.
 */
UCLASS()
class ONLINEFORALL_API UOFALagCompensation : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	/** The body parts are those of the Physics Asset of the mesh; without one, the capsule or the bounds of the actor. */
	UFUNCTION(BlueprintCallable, Category = "OnlineForAll|Lag") void Register(AActor* Actor);
	UFUNCTION(BlueprintCallable, Category = "OnlineForAll|Lag") void Unregister(AActor* Actor);
	/** After a teleport or a respawn. */
	UFUNCTION(BlueprintCallable, Category = "OnlineForAll|Lag") void Forget(AActor* Actor);
	/** Client: the moment, in server time, of the world now on the screen. Delay: the smoothing of the others' movement. */
	UFUNCTION(BlueprintPure, Category = "OnlineForAll|Lag") double GetShotTime(float Delay = 0.05f) const;
	/**
	 * Server: who was on this line at that moment, nearest first. Walls are not looked at: trace them now, and take only
	 * the hits before them. Times too far in the past are brought to MaxRewindSeconds.
	 */
	UFUNCTION(BlueprintCallable, Category = "OnlineForAll|Lag") TArray<FOFARewindHit> ConfirmShot(double ShotTime, FVector Start, FVector Direction, float MaxDistance, AActor* Shooter);

	/** Set before Register. */
	UPROPERTY(BlueprintReadWrite, Category = "OnlineForAll|Lag") float MaxRewindSeconds = 0.25f;
	UPROPERTY(BlueprintReadWrite, Category = "OnlineForAll|Lag") float RecordsPerSecond = 30.f;

	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;

private:
	struct FTracked
	{
		TWeakObjectPtr<AActor> Actor;
		TWeakObjectPtr<USkeletalMeshComponent> Mesh;
		TArray<FName> Bones;
	};
	void Record(uint64 Id, FTracked& Tracked, uint64 TimeMs);
	uint64 ServerMs() const;
	ofa::LagCompensator Lag{ 250 };
	bool bStarted = false;
	TMap<uint64, FTracked> Tracked;
	float Wait = 0.f;
};
