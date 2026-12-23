#include "OnlineForAllLagCompensation.h"

#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/SkeletalBodySetup.h"

namespace
{
ofa::Vec3 ToVec(const FVector& V) { return { V.X, V.Y, V.Z }; }
ofa::HitShape MakeShape(ofa::HitShapeKind Kind, const FTransform& Where, const FVector& Size, uint32 Tag)
{
	const FVector C = Where.GetLocation();
	const FQuat Q = Where.GetRotation();
	return { Kind, ToVec(C), { Q.X, Q.Y, Q.Z, Q.W }, ToVec(Size), Tag };
}
}

bool UOFALagCompensation::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld() && Super::ShouldCreateSubsystem(Outer);
}

TStatId UOFALagCompensation::GetStatId() const { RETURN_QUICK_DECLARE_CYCLE_STAT(UOFALagCompensation, STATGROUP_Tickables); }

uint64 UOFALagCompensation::ServerMs() const { return static_cast<uint64>(FMath::Max(0.0, GetWorld()->GetTimeSeconds()) * 1000.0); }

void UOFALagCompensation::Register(AActor* Actor)
{
	if (!Actor || GetWorld()->GetNetMode() == NM_Client) { return; }
	if (!bStarted)
	{
		Lag = ofa::LagCompensator(static_cast<uint32>(FMath::Clamp(MaxRewindSeconds, 0.f, 2.f) * 1000.f));
		bStarted = true;
	}
	FTracked T;
	T.Actor = Actor;
	USkeletalMeshComponent* Mesh = Actor->FindComponentByClass<USkeletalMeshComponent>();
	if (Mesh && Mesh->GetPhysicsAsset()) { T.Mesh = Mesh; }
	Tracked.Add(Actor->GetUniqueID(), MoveTemp(T));
}

void UOFALagCompensation::Unregister(AActor* Actor)
{
	if (!Actor) { return; }
	Tracked.Remove(Actor->GetUniqueID());
	Lag.Reset(Actor->GetUniqueID());
}

void UOFALagCompensation::Forget(AActor* Actor) { if (Actor) { Lag.Reset(Actor->GetUniqueID()); } }

void UOFALagCompensation::Record(uint64 Id, FTracked& T, uint64 TimeMs)
{
	std::vector<ofa::HitShape> Shapes;
	T.Bones.Reset();
	const USkeletalMeshComponent* Mesh = T.Mesh.Get();
	if (const UPhysicsAsset* Asset = Mesh ? Mesh->GetPhysicsAsset() : nullptr)
	{
		for (const USkeletalBodySetup* Body : Asset->SkeletalBodySetups)
		{
			if (!Body || Mesh->GetBoneIndex(Body->BoneName) == INDEX_NONE) { continue; }
			const FTransform Bone = Mesh->GetSocketTransform(Body->BoneName);
			const double Scale = Bone.GetScale3D().GetAbsMin();
			const uint32 Tag = static_cast<uint32>(T.Bones.Add(Body->BoneName));
			for (const FKSphereElem& S : Body->AggGeom.SphereElems) { Shapes.push_back(MakeShape(ofa::HitShapeKind::Sphere, S.GetTransform() * Bone, FVector(S.Radius * Scale), Tag)); }
			for (const FKSphylElem& S : Body->AggGeom.SphylElems) { Shapes.push_back(MakeShape(ofa::HitShapeKind::Capsule, S.GetTransform() * Bone, FVector(S.Radius, 0, S.Length * 0.5 + S.Radius) * Scale, Tag)); }
			for (const FKBoxElem& S : Body->AggGeom.BoxElems) { Shapes.push_back(MakeShape(ofa::HitShapeKind::Box, S.GetTransform() * Bone, FVector(S.X, S.Y, S.Z) * 0.5 * Scale, Tag)); }
		}
	}
	if (Shapes.empty())
	{
		T.Bones.Reset();
		T.Bones.Add(NAME_None);
		if (const UCapsuleComponent* Capsule = T.Actor->FindComponentByClass<UCapsuleComponent>())
		{
			Shapes.push_back(MakeShape(ofa::HitShapeKind::Capsule, Capsule->GetComponentTransform(), FVector(Capsule->GetScaledCapsuleRadius(), 0, Capsule->GetScaledCapsuleHalfHeight()), 0));
		}
		else
		{
			FVector Center, Half;
			T.Actor->GetActorBounds(true, Center, Half);
			Shapes.push_back(MakeShape(ofa::HitShapeKind::Box, FTransform(Center), Half, 0));
		}
	}
	Lag.Record(Id, TimeMs, Shapes);
}

void UOFALagCompensation::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (Tracked.Num() == 0) { return; }
	Wait -= DeltaTime;
	if (Wait > 0.f) { return; }
	Wait = FMath::Max(0.f, Wait + 1.f / FMath::Clamp(RecordsPerSecond, 5.f, 120.f));
	const uint64 Now = ServerMs();
	for (auto It = Tracked.CreateIterator(); It; ++It)
	{
		if (!It->Value.Actor.IsValid()) { Lag.Reset(It->Key); It.RemoveCurrent(); continue; }
		Record(It->Key, It->Value, Now);
	}
}

double UOFALagCompensation::GetShotTime(float Delay) const
{
	const UWorld* World = GetWorld();
	const AGameStateBase* State = World->GetGameState();
	if (World->GetNetMode() != NM_Client || !State) { return World->GetTimeSeconds(); }
	// what is on the screen left the server half a round trip ago
	const APlayerController* Controller = World->GetFirstPlayerController();
	const double Trip = Controller && Controller->PlayerState ? Controller->PlayerState->ExactPing * 0.0005 : 0.0;
	return State->GetServerWorldTimeSeconds() - Trip - Delay;
}

TArray<FOFARewindHit> UOFALagCompensation::ConfirmShot(double ShotTime, FVector Start, FVector Direction, float MaxDistance, AActor* Shooter)
{
	TArray<FOFARewindHit> Out;
	if (!FMath::IsFinite(ShotTime) || Start.ContainsNaN() || Direction.ContainsNaN()) { return Out; }
	const uint64 Now = ServerMs();
	const uint64 Time = static_cast<uint64>(FMath::Clamp(ShotTime * 1000.0, 0.0, static_cast<double>(Now)));
	for (const ofa::RewindHit& Hit : Lag.Raycast(Time, Now, ToVec(Start), ToVec(Direction), MaxDistance, Shooter ? Shooter->GetUniqueID() : 0))
	{
		const FTracked* T = Tracked.Find(Hit.entity);
		if (!T || !T->Actor.IsValid()) { continue; }
		FOFARewindHit& H = Out.AddDefaulted_GetRef();
		H.Actor = T->Actor.Get();
		H.Bone = T->Bones.IsValidIndex(static_cast<int32>(Hit.tag)) ? T->Bones[static_cast<int32>(Hit.tag)] : NAME_None;
		H.Location = FVector(Hit.point.x, Hit.point.y, Hit.point.z);
		H.Distance = static_cast<float>(Hit.distance);
	}
	return Out;
}
