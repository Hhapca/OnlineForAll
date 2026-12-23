#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Engine/EngineBaseTypes.h"
#include "OnlineForAllTypes.h"
#include "Subsystems/GameInstanceSubsystem.h"

THIRD_PARTY_INCLUDES_START
#include "ofa/directory.h"
THIRD_PARTY_INCLUDES_END

#include "OnlineForAllSubsystem.generated.h"

class AController;
class AGameModeBase;
class APlayerController;
class FOFAVoice;
class UNetDriver;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOFASimpleEvent);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOFAErrorEvent, EOFAError, Error);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOFAPlayerEvent, int64, PlayerId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOFAChatEvent, const FOFAChatMessage&, Message);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOFAReportEvent, int64, Reported, int64, By, const FString&, Text);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOFAMessageEvent, int64, From, int32, Channel, const TArray<uint8>&, Data);

/**
 * Everything online, from anywhere: Get Game Instance Subsystem > OnlineForAll Subsystem. It lives as long as the game, so
 * the lobby and the chat go on from one map to the next.
 *
 * The match itself is Unreal's own replication: this class brings the players into it and knows who is who.
 */
UCLASS()
class ONLINEFORALL_API UOnlineForAllSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// ---- me ----
	UFUNCTION(BlueprintCallable, Category = "OnlineForAll") void SetPlayerName(const FString& Name) { MyName = Name; }
	/** Friends with the same number (not 0) are put in the same team and share the Group channel. */
	UFUNCTION(BlueprintCallable, Category = "OnlineForAll") void SetGroup(int64 Group) { MyGroup = Group; }

	// ---- lobby ----
	UFUNCTION(BlueprintCallable, Category = "OnlineForAll") EOFAError HostLobby(const FOFALobbySettings& Settings);
	/** "192.168.1.20" or "192.168.1.20:47700". The answer is On Joined or On Join Failed. */
	UFUNCTION(BlueprintCallable, Category = "OnlineForAll") EOFAError JoinLobby(const FString& Address, const FString& Password);
	/** Looks for the lobby with this code in the local network and enters it. */
	UFUNCTION(BlueprintCallable, Category = "OnlineForAll") EOFAError JoinByCode(const FString& Code, const FString& Password);
	/** Finds a lobby like this one, or opens it. */
	UFUNCTION(BlueprintCallable, Category = "OnlineForAll") EOFAError QuickMatch(const FOFALobbySettings& Settings);
	UFUNCTION(BlueprintCallable, Category = "OnlineForAll") void CancelQuickMatch();
	UFUNCTION(BlueprintCallable, Category = "OnlineForAll") void LeaveLobby();
	/** Public lobbies of the local network. Results arrive with On Search Updated, for a couple of seconds. */
	UFUNCTION(BlueprintCallable, Category = "OnlineForAll") EOFAError Search();
	UFUNCTION(BlueprintPure, Category = "OnlineForAll") TArray<FOFAListing> GetSearchResults() const;

	UFUNCTION(BlueprintPure, Category = "OnlineForAll") EOFAState GetState() const;
	UFUNCTION(BlueprintPure, Category = "OnlineForAll") bool IsHost() const;
	UFUNCTION(BlueprintPure, Category = "OnlineForAll") bool IsSearchingMatch() const;
	UFUNCTION(BlueprintPure, Category = "OnlineForAll") FOFALobby GetLobby() const;
	UFUNCTION(BlueprintPure, Category = "OnlineForAll") TArray<FOFAPlayer> GetPlayers() const;
	UFUNCTION(BlueprintPure, Category = "OnlineForAll") bool GetPlayer(int64 PlayerId, FOFAPlayer& Player) const;
	UFUNCTION(BlueprintPure, Category = "OnlineForAll") int64 GetMyId() const;

	UFUNCTION(BlueprintCallable, Category = "OnlineForAll") EOFAError SetReady(bool bReady);
	UFUNCTION(BlueprintCallable, Category = "OnlineForAll") EOFAError SetTeam(int32 Team);
	/** An empty value removes it. */
	UFUNCTION(BlueprintCallable, Category = "OnlineForAll") EOFAError SetAttribute(const FString& Key, const FString& Value);
	UFUNCTION(BlueprintCallable, Category = "OnlineForAll") EOFAError VoteKick(int64 PlayerId);

	// ---- host ----
	UFUNCTION(BlueprintCallable, Category = "OnlineForAll|Host") EOFAError ChangeSettings(const FOFALobbySettings& Settings);
	UFUNCTION(BlueprintCallable, Category = "OnlineForAll|Host") EOFAError MovePlayer(int64 PlayerId, int32 Team);
	/** Equal teams. SkillAttribute: the attribute with a number; empty: not considered. */
	UFUNCTION(BlueprintCallable, Category = "OnlineForAll|Host") EOFAError BalanceTeams(const FString& SkillAttribute);
	UFUNCTION(BlueprintCallable, Category = "OnlineForAll|Host") EOFAError Kick(int64 PlayerId, bool bBan);
	UFUNCTION(BlueprintCallable, Category = "OnlineForAll|Host") EOFAError AddBot(const FString& Name, int32 Team, int64& BotId);
	UFUNCTION(BlueprintCallable, Category = "OnlineForAll|Host") EOFAError RemoveBot(int64 BotId);
	/** Opens the map of the lobby as a server and brings everybody in. */
	UFUNCTION(BlueprintCallable, Category = "OnlineForAll|Host") EOFAError StartMatch();
	/** Everybody back to the lobby map, still together. */
	UFUNCTION(BlueprintCallable, Category = "OnlineForAll|Host") EOFAError EndMatch();

	// ---- who is who during the match (server) ----
	/** 0: not a member of the lobby. */
	UFUNCTION(BlueprintPure, Category = "OnlineForAll|Match") int64 GetPlayerIdOf(const AController* Controller) const;
	UFUNCTION(BlueprintPure, Category = "OnlineForAll|Match") APlayerController* GetControllerOf(int64 PlayerId) const;
	/** For the chat rules: is this player in play? Players are until the game says no. */
	UFUNCTION(BlueprintCallable, Category = "OnlineForAll|Match") void SetInPlay(int64 PlayerId, bool bInPlay);
	/** Between two rounds everybody may hear everybody. */
	UFUNCTION(BlueprintCallable, Category = "OnlineForAll|Match") void SetChatOpen(bool bOpen);
	/** Listens from somewhere else: a camera, a drone, a radio. Null: from the body again. */
	UFUNCTION(BlueprintCallable, Category = "OnlineForAll|Match") void SetEar(int64 PlayerId, AActor* Ear);

	// ---- chat ----
	/** PrivateTo: only for the Private channel. */
	UFUNCTION(BlueprintCallable, Category = "OnlineForAll|Chat", meta = (AdvancedDisplay = "PrivateTo,Loudness")) EOFAError SendChat(EOFAChannel Channel, const FString& Text, int64 PrivateTo = 0, EOFALoudness Loudness = EOFALoudness::Normal);
	/** What was typed: /t team, /n nearby, /g group, /a all, /w Name private; without a command it goes to Channel. */
	UFUNCTION(BlueprintCallable, Category = "OnlineForAll|Chat") EOFAError SendChatLine(const FString& Line, EOFAChannel Channel);
	/** A ready-made phrase, that every player reads in their language. */
	UFUNCTION(BlueprintCallable, Category = "OnlineForAll|Chat") EOFAError SendQuick(EOFAChannel Channel, int32 QuickId, int32 Value);
	UFUNCTION(BlueprintCallable, Category = "OnlineForAll|Chat") void Mute(int64 PlayerId, bool bText, bool bVoice);
	UFUNCTION(BlueprintCallable, Category = "OnlineForAll|Chat") EOFAError Report(int64 PlayerId, const FString& Reason);
	/** Opens the microphone until Stop Talking. NetworkUnavailable: there is no microphone, or voice is off. */
	UFUNCTION(BlueprintCallable, Category = "OnlineForAll|Chat") EOFAError StartTalking(EOFAChannel Channel, EOFALoudness Loudness = EOFALoudness::Normal);
	UFUNCTION(BlueprintCallable, Category = "OnlineForAll|Chat") void StopTalking();
	/** Heard in the last moments; for an icon next to the name. */
	UFUNCTION(BlueprintPure, Category = "OnlineForAll|Chat") bool IsTalking(int64 PlayerId) const;

	// ---- messages of the game, outside the match too ----
	/** Channel 0..199. From the host: to one player, or to everybody with 0. From the others: always to the host. */
	UFUNCTION(BlueprintCallable, Category = "OnlineForAll|Messages") EOFAError SendGameMessage(int32 Channel, const TArray<uint8>& Data, int64 To = 0, bool bReliable = true);

	// ---- events ----
	UPROPERTY(BlueprintAssignable, Category = "OnlineForAll") FOFASimpleEvent OnJoined;
	UPROPERTY(BlueprintAssignable, Category = "OnlineForAll") FOFAErrorEvent OnJoinFailed;
	/** Out of the lobby. None: we chose it. */
	UPROPERTY(BlueprintAssignable, Category = "OnlineForAll") FOFAErrorEvent OnLeft;
	/** Somebody came, left or changed. */
	UPROPERTY(BlueprintAssignable, Category = "OnlineForAll") FOFASimpleEvent OnPlayersChanged;
	UPROPERTY(BlueprintAssignable, Category = "OnlineForAll") FOFASimpleEvent OnLobbyChanged;
	UPROPERTY(BlueprintAssignable, Category = "OnlineForAll") FOFASimpleEvent OnMatchStarted;
	UPROPERTY(BlueprintAssignable, Category = "OnlineForAll") FOFASimpleEvent OnMatchEnded;
	UPROPERTY(BlueprintAssignable, Category = "OnlineForAll") FOFASimpleEvent OnReconnecting;
	UPROPERTY(BlueprintAssignable, Category = "OnlineForAll") FOFASimpleEvent OnReconnected;
	UPROPERTY(BlueprintAssignable, Category = "OnlineForAll") FOFASimpleEvent OnSearchUpdated;
	UPROPERTY(BlueprintAssignable, Category = "OnlineForAll") FOFAChatEvent OnChat;
	/** Something asked to the host was refused. */
	UPROPERTY(BlueprintAssignable, Category = "OnlineForAll") FOFAErrorEvent OnRefused;
	/** Host. */
	UPROPERTY(BlueprintAssignable, Category = "OnlineForAll|Host") FOFAReportEvent OnReported;
	/** Host: a player keeps sending what no honest game sends. */
	UPROPERTY(BlueprintAssignable, Category = "OnlineForAll|Host") FOFAPlayerEvent OnSuspicious;
	/** Server of the match: this member has entered and Get Player Id Of works. */
	UPROPERTY(BlueprintAssignable, Category = "OnlineForAll|Match") FOFAPlayerEvent OnPlayerEntered;
	UPROPERTY(BlueprintAssignable, Category = "OnlineForAll|Messages") FOFAMessageEvent OnGameMessage;

	/** The core, for what is not here. Null if no port was free. */
	ofa::Session* GetSession() const { return Session.Get(); }

private:
	struct FMatchPlayer
	{
		FString Ticket;
		TWeakObjectPtr<APlayerController> Controller;
		TWeakObjectPtr<AActor> Ear;
		bool bInPlay = true;
	};

	bool OpenSession();
	bool Tick(float DeltaSeconds);
	void Handle(const ofa::Event& Event);
	ofa::LocalPlayer MakeMe() const;
	void SendTicket(int64 PlayerId);
	/** Client: goes to the server of the match, once it knows the way and has the ticket. */
	void TravelToMatch();
	void TravelToLobby();
	void OnMapLoaded(UWorld* World);
	void OnPostLogin(AGameModeBase* GameMode, APlayerController* NewPlayer);
	void OnNetworkFailure(UWorld* World, UNetDriver* Driver, ENetworkFailure::Type Type, const FString& Message);
	void UpdatePresence();
	double Occlusion(const ofa::Vec3& Mouth, const ofa::Vec3& Ear) const;

	TUniquePtr<ofa::Session> Session;
	TUniquePtr<ofa::LanDirectory> Directory;
	TUniquePtr<ofa::QuickMatch> Quick;
	TSharedPtr<FOFAVoice> Voice;
	FTSTicker::FDelegateHandle TickHandle;
	FDelegateHandle MapHandle, LoginHandle, FailureHandle;

	EOFAChannel TalkingChannel = EOFAChannel::Team;
	EOFALoudness TalkingLoudness = EOFALoudness::Normal;
	FString MyName;
	int64 MyGroup = 0;
	FString CodeWanted, CodePassword;
	double CodeUntil = 0;
	int32 ResultsShown = -1;

	TMap<int64, FMatchPlayer> MatchPlayers;
	FString MyTicket;
	bool bWaitingForMap = false;
	bool bInMatchMap = false;
	bool bGoToMatch = false;
	double NextTravel = 0;
	double NextPresence = 0;
};
