#pragma once

#include "CoreMinimal.h"
#include "OnlineForAllTypes.generated.h"

/** The same numbers as ofa::Error. */
UENUM(BlueprintType)
enum class EOFAError : uint8
{
	None = 0,
	InvalidArgument,
	InvalidState,
	NotHost,
	NetworkUnavailable,
	Timeout,
	VersionMismatch,
	LobbyFull,
	WrongPassword,
	Banned,
	Kicked,
	AlreadyInLobby,
	NotFound,
	MatchInProgress,
	RateLimited,
	Rejected,
	HostLeft,
	Flood,
	Protocol,
	NotAllowed,
	SendFailed,
	Cancelled,
	AuthFailed,
	NotReady,
	ConnectionLost,
};

UENUM(BlueprintType)
enum class EOFAState : uint8 { Idle, Joining, Active, Reconnecting };

UENUM(BlueprintType)
enum class EOFAChannel : uint8 { All, Team, Group, Nearby, Private };

UENUM(BlueprintType)
enum class EOFALoudness : uint8 { Whisper, Normal, Shout };

UENUM(BlueprintType)
enum class EOFALifeRule : uint8
{
	Everyone,
	/** Those in play talk among them, those who are out among them. */
	Separated,
	/** As Separated, but those who are out also hear those in play. */
	OutMayListen,
};

/** What a new lobby is like. */
USTRUCT(BlueprintType)
struct ONLINEFORALL_API FOFALobbySettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OnlineForAll") FString Name = TEXT("Lobby");
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OnlineForAll") FString Mode;
	/** The map of the match, as for Open Level: /Game/Maps/MyMap. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OnlineForAll") FString Map;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OnlineForAll", meta = (ClampMin = 2, ClampMax = 64)) int32 MaxPlayers = 10;
	/** 0: no teams. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OnlineForAll", meta = (ClampMin = 0, ClampMax = 16)) int32 Teams = 2;
	/** Found only by who knows the code. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OnlineForAll") bool bPrivate = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OnlineForAll") FString Password;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OnlineForAll") bool bJoinDuringMatch = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OnlineForAll") bool bRequireReady = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OnlineForAll") bool bChooseTeam = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OnlineForAll") bool bAllowVoteKick = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OnlineForAll") TMap<FString, FString> Attributes;
};

USTRUCT(BlueprintType)
struct ONLINEFORALL_API FOFALobby
{
	GENERATED_BODY()

	/** Six letters and numbers, for the friends. */
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") FString Code;
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") FString Name;
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") FString Mode;
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") FString Map;
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") int32 MaxPlayers = 0;
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") int32 Teams = 0;
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") bool bInMatch = false;
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") TMap<FString, FString> Attributes;
};

USTRUCT(BlueprintType)
struct ONLINEFORALL_API FOFAPlayer
{
	GENERATED_BODY()

	/** 0: nobody. Bots have a number too; it may be negative. */
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") int64 Id = 0;
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") FString Name;
	/** -1: none. */
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") int32 Team = -1;
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") bool bHost = false;
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") bool bBot = false;
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") bool bReady = false;
	/** False: the connection fell, the place is kept for a while. */
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") bool bConnected = true;
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") bool bMe = false;
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") int32 PingMs = 0;
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") TMap<FString, FString> Attributes;
};

/** A lobby found by Search. */
USTRUCT(BlueprintType)
struct ONLINEFORALL_API FOFAListing
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") FString Address;
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") FString Name;
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") FString Mode;
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") FString Map;
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") int32 Players = 0;
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") int32 MaxPlayers = 0;
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") int32 PingMs = 0;
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") bool bHasPassword = false;
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") bool bInMatch = false;
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") bool bCanJoin = false;
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") TMap<FString, FString> Attributes;
};

USTRUCT(BlueprintType)
struct ONLINEFORALL_API FOFAChatMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") EOFAChannel Channel = EOFAChannel::All;
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") int64 From = 0;
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") FString FromName;
	/** Private messages: the receiver. */
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") int64 To = 0;
	/** Show it as plain text, not in a Rich Text. */
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") FString Text;
	/** -1: a text. Otherwise the number of a ready-made phrase, that every player reads in their language. */
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") int32 QuickId = -1;
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") int32 QuickValue = 0;
	/** Nearby: 0..1 by the distance. */
	UPROPERTY(BlueprintReadOnly, Category = "OnlineForAll") float Volume = 1.f;
};
