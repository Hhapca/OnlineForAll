#include "OFATest.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Modules/ModuleManager.h"
#include "OnlineForAllLagCompensation.h"
#include "OnlineForAllSubsystem.h"

IMPLEMENT_PRIMARY_GAME_MODULE(FDefaultGameModuleImpl, OFATest, "OFATest");
DEFINE_LOG_CATEGORY_STATIC(LogOFATest, Log, All);

AOFATestGameMode::AOFATestGameMode() { DefaultPawnClass = AOFATestCharacter::StaticClass(); }

AOFATestCharacter::AOFATestCharacter() { GetCharacterMovement()->GravityScale = 0.f; }

void AOFATestCharacter::BeginPlay()
{
	Super::BeginPlay();
	if (UOFALagCompensation* Lag = GetWorld()->GetSubsystem<UOFALagCompensation>()) { Lag->Register(this); }
}

void UOFATestDriver::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	if (!FParse::Value(FCommandLine::Get(), TEXT("OFARole="), Role)) { return; }
	Collection.InitializeDependency<UOnlineForAllSubsystem>();
	UOnlineForAllSubsystem* O = Online();
	O->SetPlayerName(Role == TEXT("host") ? TEXT("Anna") : TEXT("Bruno"));
	O->OnChat.AddDynamic(this, &UOFATestDriver::HandleChat);
	O->OnPlayerEntered.AddDynamic(this, &UOFATestDriver::HandleEntered);
	O->OnJoinFailed.AddDynamic(this, &UOFATestDriver::HandleFailed);
	Started = StepAt = FPlatformTime::Seconds();
	Handle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UOFATestDriver::Tick));
}

void UOFATestDriver::Deinitialize()
{
	FTSTicker::GetCoreTicker().RemoveTicker(Handle);
	Super::Deinitialize();
}

UOnlineForAllSubsystem* UOFATestDriver::Online() const { return GetGameInstance()->GetSubsystem<UOnlineForAllSubsystem>(); }
void UOFATestDriver::HandleChat(const FOFAChatMessage& M) { Heard.Add(M.Text); if (M.Channel == EOFAChannel::Nearby) { NearbyVolume = M.Volume; } }
void UOFATestDriver::HandleEntered(int64 PlayerId) { if (PlayerId != Online()->GetMyId()) { Entered = PlayerId; } }
void UOFATestDriver::HandleFailed(EOFAError Error) { Finish(false, *FString::Printf(TEXT("join failed, error %d"), static_cast<int32>(Error))); }

void UOFATestDriver::Next(const TCHAR* Done)
{
	UE_LOG(LogOFATest, Display, TEXT("OFATEST %s step %d: %s"), *Role, Step, Done);
	++Step;
	StepAt = FPlatformTime::Seconds();
}

void UOFATestDriver::Finish(bool bPass, const TCHAR* Why)
{
	if (bDone) { return; }
	bDone = true;
	UE_LOG(LogOFATest, Display, TEXT("OFATEST %s %s: %s"), bPass ? TEXT("PASS") : TEXT("FAIL"), *Role, Why);
	FPlatformMisc::RequestExit(false);
}

bool UOFATestDriver::Tick(float)
{
	if (bDone) { return true; }
	if (FPlatformTime::Seconds() - StepAt > 40.0) { Finish(false, *FString::Printf(TEXT("stuck at step %d"), Step)); return true; }
	if (Role == TEXT("host")) { HostStep(); }
	else { JoinStep(); }
	return true;
}

void UOFATestDriver::HostStep()
{
	UOnlineForAllSubsystem* O = Online();
	UWorld* World = GetWorld();
	const double Waited = FPlatformTime::Seconds() - StepAt;
	switch (Step)
	{
	case 0:
	{
		FOFALobbySettings S;
		S.Name = TEXT("Prova");
		S.Map = TEXT("/Engine/Maps/Entry");
		S.MaxPlayers = 4;
		S.bRequireReady = true;
		if (O->HostLobby(S) != EOFAError::None) { Finish(false, TEXT("cannot host")); return; }
		Next(TEXT("lobby open"));
		break;
	}
	case 1:
		if (O->GetPlayers().Num() == 2 && O->GetPlayers()[1].bReady && O->StartMatch() == EOFAError::None) { Next(TEXT("match starting")); }
		break;
	case 2:
		if (Entered && O->GetControllerOf(Entered) && O->GetControllerOf(Entered)->GetPawn() && World->GetFirstPlayerController() && World->GetFirstPlayerController()->GetPawn())
		{
			World->GetFirstPlayerController()->GetPawn()->SetActorLocation(FVector(0, 0, 500));
			O->GetControllerOf(Entered)->GetPawn()->SetActorLocation(FVector(900, 0, 500));
			Next(TEXT("the other one is in the match, with the right identity"));
		}
		break;
	case 3:
	{
		if (Waited < 1.0) { return; }
		APawn* Other = O->GetControllerOf(Entered)->GetPawn();
		APawn* Mine = World->GetFirstPlayerController()->GetPawn();
		UOFALagCompensation* Lag = World->GetSubsystem<UOFALagCompensation>();
		const FVector Before = Other->GetActorLocation();
		const double Seen = World->GetTimeSeconds() - 0.1;
		Other->SetActorLocation(Before + FVector(0, 1000, 0));
		const TArray<FOFARewindHit> Then = Lag->ConfirmShot(Seen, Mine->GetActorLocation(), Before - Mine->GetActorLocation(), 5000.f, Mine);
		Other->SetActorLocation(Before);
		if (Then.Num() != 1 || Then[0].Actor != Other) { Finish(false, TEXT("lag compensation missed")); return; }
		O->SendChat(EOFAChannel::Nearby, TEXT("vicino"));
		Next(TEXT("shot confirmed where the target was"));
		break;
	}
	case 4:
		if (Heard.Contains(TEXT("sentito"))) { Next(TEXT("answer heard")); }
		break;
	case 5:
		// the connection of the match is cut, not the one of the lobby: the other one must come back by itself
		if (Waited < 0.5) { return; }
		Entered = 0;
		O->GetControllerOf(O->GetPlayers()[1].Id)->Destroy();
		Next(TEXT("match connection cut"));
		break;
	case 6:
		if (Entered && O->GetControllerOf(Entered)) { Next(TEXT("the other one came back")); }
		break;
	case 7:
		if (Waited > 1.0 && O->EndMatch() == EOFAError::None) { Next(TEXT("match over")); }
		break;
	case 8:
		if (Waited > 2.0 && World && World->GetNetMode() == NM_Standalone && O->GetPlayers().Num() == 2) { Next(TEXT("lobby still together")); }
		break;
	case 9:
		if (O->GetPlayers().Num() == 1) { Finish(true, TEXT("all steps")); }
		break;
	}
}

void UOFATestDriver::JoinStep()
{
	UOnlineForAllSubsystem* O = Online();
	UWorld* World = GetWorld();
	const double Waited = FPlatformTime::Seconds() - StepAt;
	switch (Step)
	{
	case 0:
	{
		FOFALobbySettings S;
		S.Map = TEXT("/Engine/Maps/Entry");
		if (O->QuickMatch(S) != EOFAError::None) { Finish(false, TEXT("cannot search")); return; }
		Next(TEXT("searching"));
		break;
	}
	case 1:
		if (O->GetState() != EOFAState::Active || O->IsSearchingMatch()) { return; }
		if (O->IsHost()) { Finish(false, TEXT("the lobby was not found")); return; }
		O->SetReady(true);
		Next(TEXT("in the lobby"));
		break;
	case 2:
		if (World && World->GetNetMode() == NM_Client && Heard.Contains(TEXT("vicino")))
		{
			if (NearbyVolume <= 0.f || NearbyVolume >= 1.f) { Finish(false, TEXT("wrong volume")); return; }
			O->SendChat(EOFAChannel::Nearby, TEXT("sentito"));
			Next(*FString::Printf(TEXT("in the match, heard at volume %.2f"), NearbyVolume));
		}
		break;
	case 3:
		if (World && World->GetNetMode() != NM_Client) { Next(TEXT("thrown out of the match")); }
		break;
	case 4:
		if (World && World->GetNetMode() == NM_Client && World->GetFirstPlayerController()) { Next(TEXT("back in the match by itself")); }
		break;
	case 5:
		if (World && World->GetNetMode() == NM_Standalone && !O->GetLobby().bInMatch && O->GetState() == EOFAState::Active) { Next(TEXT("back in the lobby")); }
		break;
	case 6:
		if (Waited > 4.0) { O->LeaveLobby(); Finish(true, TEXT("all steps")); }
		break;
	}
}
