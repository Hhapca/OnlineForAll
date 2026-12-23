#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "OnlineForAllTypes.h"
#include "OnlineForAllSettings.generated.h"

/** Project Settings > Plugins > OnlineForAll. */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "OnlineForAll"))
class ONLINEFORALL_API UOnlineForAllSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }

	/** Different games never hear each other. Empty: the name of the project. */
	UPROPERTY(Config, EditAnywhere, Category = "Network") FString GameId;
	/** To be raised when two versions of the game cannot play together. */
	UPROPERTY(Config, EditAnywhere, Category = "Network", meta = (ClampMin = 1)) int32 GameVersion = 1;
	/** Lobbies use this port or one of the 7 after it (UDP). */
	UPROPERTY(Config, EditAnywhere, Category = "Network", meta = (ClampMin = 1024, ClampMax = 65000)) int32 Port = 47700;
	/** Silence after which a connection is lost. Loading a map may silence a computer for many seconds. */
	UPROPERTY(Config, EditAnywhere, Category = "Network", meta = (ClampMin = 3)) float TimeoutSeconds = 30.f;
	/** How long the place of who lost the connection is kept. */
	UPROPERTY(Config, EditAnywhere, Category = "Network", meta = (ClampMin = 0)) float KeepPlaceSeconds = 90.f;
	/** If the host leaves, the lobby goes on with somebody else. The players then know each other's address. */
	UPROPERTY(Config, EditAnywhere, Category = "Network") bool bHostMigration = false;

	/** Start Match and End Match also move everybody to the right map. Off: the game does it. */
	UPROPERTY(Config, EditAnywhere, Category = "Match") bool bTravel = true;
	/** Where everybody goes when the match ends or the lobby is left during one. Empty: the default map of the game. */
	UPROPERTY(Config, EditAnywhere, Category = "Match", meta = (AllowedClasses = "/Script/Engine.World")) FSoftObjectPath LobbyMap;
	/** During a match only the members of the lobby may enter the server of the game. */
	UPROPERTY(Config, EditAnywhere, Category = "Match") bool bOnlyMembers = true;

	UPROPERTY(Config, EditAnywhere, Category = "Chat", meta = (ClampMin = 1, ClampMax = 1000)) int32 MaxChatCharacters = 200;
	UPROPERTY(Config, EditAnywhere, Category = "Chat", meta = (ClampMin = 0.1)) float MessagesPerSecond = 1.f;
	UPROPERTY(Config, EditAnywhere, Category = "Chat", meta = (ClampMin = 1)) int32 MessagesTogether = 5;
	/** Replaced by asterisks, whole words. */
	UPROPERTY(Config, EditAnywhere, Category = "Chat") TArray<FString> ForbiddenWords;
	UPROPERTY(Config, EditAnywhere, Category = "Chat") EOFALifeRule LifeRule = EOFALifeRule::Separated;

	/** Up to the first distance at full volume, beyond the second nothing (centimetres). */
	UPROPERTY(Config, EditAnywhere, Category = "Nearby chat") FVector2D WhisperRange = FVector2D(100, 400);
	UPROPERTY(Config, EditAnywhere, Category = "Nearby chat") FVector2D NormalRange = FVector2D(300, 1500);
	UPROPERTY(Config, EditAnywhere, Category = "Nearby chat") FVector2D ShoutRange = FVector2D(800, 4000);
	UPROPERTY(Config, EditAnywhere, Category = "Nearby chat", meta = (ClampMin = 0.1, ClampMax = 8)) float Falloff = 1.5f;
	UPROPERTY(Config, EditAnywhere, Category = "Nearby chat") bool bHearOpponents = true;
	/** What is left of the volume behind a wall (Visibility channel). 1: walls do not count. */
	UPROPERTY(Config, EditAnywhere, Category = "Nearby chat", meta = (ClampMin = 0, ClampMax = 1)) float VolumeBehindWalls = 1.f;

	/** The microphone is opened only by Start Talking. */
	UPROPERTY(Config, EditAnywhere, Category = "Voice") bool bVoice = true;
	UPROPERTY(Config, EditAnywhere, Category = "Voice", meta = (ClampMin = 0, ClampMax = 4)) float VoiceVolume = 1.f;
};
