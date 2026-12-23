#include "OnlineForAllSubsystem.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/NetConnection.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameSession.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameMapsSettings.h"
#include "IPAddress.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "OnlineForAllSettings.h"
#include "OnlineForAllVoice.h"

DEFINE_LOG_CATEGORY_STATIC(LogOnlineForAll, Log, All);

namespace
{
constexpr uint8 TicketChannel = 254;
constexpr int32 LastGameChannel = 199;

std::string ToStd(const FString& S) { const FTCHARToUTF8 U(*S); return std::string(U.Get(), static_cast<size_t>(U.Length())); }
FString ToFString(const std::string& S) { const FUTF8ToTCHAR T(S.data(), static_cast<int32>(S.size())); return FString(T.Length(), T.Get()); }
int64 ToId(ofa::PlayerId Id) { return static_cast<int64>(Id); }
ofa::PlayerId FromId(int64 Id) { return static_cast<ofa::PlayerId>(Id); }
EOFAError ToError(ofa::Error E) { return static_cast<EOFAError>(E); }
ofa::Vec3 ToVec(const FVector& V) { return { V.X, V.Y, V.Z }; }
ofa::Attributes ToAttributes(const TMap<FString, FString>& Map)
{
	ofa::Attributes Out;
	for (const auto& Pair : Map) { Out[ToStd(Pair.Key)] = ToStd(Pair.Value); }
	return Out;
}
TMap<FString, FString> ToMap(const ofa::Attributes& Attributes)
{
	TMap<FString, FString> Out;
	for (const auto& Pair : Attributes) { Out.Add(ToFString(Pair.first), ToFString(Pair.second)); }
	return Out;
}
ofa::LobbySettings ToSettings(const FOFALobbySettings& S)
{
	ofa::LobbySettings Out;
	Out.name = ToStd(S.Name);
	Out.mode = ToStd(S.Mode);
	Out.map = ToStd(S.Map);
	Out.maxPlayers = static_cast<uint32>(FMath::Max(0, S.MaxPlayers));
	Out.teams = S.Teams;
	Out.visibility = S.bPrivate ? ofa::Visibility::Private : ofa::Visibility::Public;
	Out.password = ToStd(S.Password);
	Out.joinDuringMatch = S.bJoinDuringMatch;
	Out.requireReady = S.bRequireReady;
	Out.chooseTeam = S.bChooseTeam;
	Out.allowVoteKick = S.bAllowVoteKick;
	Out.attributes = ToAttributes(S.Attributes);
	return Out;
}
FOFAPlayer ToPlayer(const ofa::Member& M, ofa::PlayerId Me)
{
	FOFAPlayer P;
	P.Id = ToId(M.id);
	P.Name = ToFString(M.name);
	P.Team = M.team;
	P.bHost = M.host;
	P.bBot = M.bot;
	P.bReady = M.ready;
	P.bConnected = M.connected;
	P.bMe = M.id == Me;
	P.PingMs = static_cast<int32>(M.pingMs);
	P.Attributes = ToMap(M.attributes);
	return P;
}
bool SameTicket(const FString& A, const FString& B)
{
	uint32 Diff = A.Len() == B.Len() && A.Len() > 0 ? 0 : 1;
	for (int32 I = 0; I < FMath::Min(A.Len(), B.Len()); ++I) { Diff |= static_cast<uint32>(A[I]) ^ static_cast<uint32>(B[I]); }
	return Diff == 0;
}
/** The secret that makes the player the same person every time, kept in the folder of the saved files. */
ofa::Bytes LoadSecret()
{
	const FString Path = FPaths::ProjectSavedDir() / TEXT("OnlineForAll") / TEXT("player.key");
	TArray<uint8> Data;
	if (!FFileHelper::LoadFileToArray(Data, *Path, FILEREAD_Silent) || Data.Num() != 16)
	{
		const ofa::Bytes Fresh = ofa::MakePlayerSecret();
		Data = TArray<uint8>(Fresh.data(), static_cast<int32>(Fresh.size()));
		if (!FFileHelper::SaveArrayToFile(Data, *Path)) { UE_LOG(LogOnlineForAll, Warning, TEXT("Cannot write %s: this player will be a new one every time."), *Path); }
	}
	return ofa::Bytes(Data.GetData(), Data.GetData() + Data.Num());
}
}

void UOnlineForAllSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	MyName = TEXT("Player");
	TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UOnlineForAllSubsystem::Tick));
	MapHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &UOnlineForAllSubsystem::OnMapLoaded);
	LoginHandle = FGameModeEvents::OnGameModePostLoginEvent().AddUObject(this, &UOnlineForAllSubsystem::OnPostLogin);
	if (GEngine) { FailureHandle = GEngine->OnNetworkFailure().AddUObject(this, &UOnlineForAllSubsystem::OnNetworkFailure); }
}

void UOnlineForAllSubsystem::Deinitialize()
{
	FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
	FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(MapHandle);
	FGameModeEvents::OnGameModePostLoginEvent().Remove(LoginHandle);
	if (GEngine) { GEngine->OnNetworkFailure().Remove(FailureHandle); }
	Voice.Reset();
	Quick.Reset();
	Directory.Reset();
	Session.Reset(); // says goodbye to the others
	Super::Deinitialize();
}

/** The ports are taken the first time they are needed: a player who never goes online opens nothing. */
bool UOnlineForAllSubsystem::OpenSession()
{
	if (Session) { return true; }
	const UOnlineForAllSettings& S = *GetDefault<UOnlineForAllSettings>();
	const uint16 Port = static_cast<uint16>(FMath::Clamp(S.Port, 1024, 65000));
	std::unique_ptr<ofa::IDatagramSocket> Socket = ofa::OpenUdpSocket(Port, ofa::DefaultPortCount);
	std::unique_ptr<ofa::IDatagramSocket> Finder = ofa::OpenUdpSocket(0);
	if (!Socket || !Finder)
	{
		UE_LOG(LogOnlineForAll, Error, TEXT("No free UDP port from %d to %d."), Port, Port + ofa::DefaultPortCount - 1);
		return false;
	}
	ofa::SessionConfig C;
	C.net.gameId = ToStd(S.GameId.IsEmpty() ? FString(FApp::GetProjectName()) : S.GameId);
	C.net.gameVersion = static_cast<uint32>(S.GameVersion);
	C.net.timeoutMs = static_cast<uint32>(FMath::Max(3.f, S.TimeoutSeconds) * 1000.f);
	C.keepPlaceMs = static_cast<uint32>(FMath::Max(0.f, S.KeepPlaceSeconds) * 1000.f);
	C.hostMigration = S.bHostMigration;
	C.maxChatCharacters = static_cast<size_t>(FMath::Clamp(S.MaxChatCharacters, 1, 1000));
	C.chatPerSecond = S.MessagesPerSecond;
	C.chatBurst = S.MessagesTogether;
	C.chat.lifeRule = static_cast<ofa::LifeRule>(S.LifeRule);
	C.chat.proximity.whisper = { S.WhisperRange.X, S.WhisperRange.Y };
	C.chat.proximity.normal = { S.NormalRange.X, S.NormalRange.Y };
	C.chat.proximity.shout = { S.ShoutRange.X, S.ShoutRange.Y };
	C.chat.proximity.falloff = S.Falloff;
	C.chat.proximity.hearOpponents = S.bHearOpponents;
	if (S.VolumeBehindWalls < 1.f)
	{
		C.chat.occlusion = [this](const ofa::Vec3& Mouth, const ofa::Vec3& Ear) { return Occlusion(Mouth, Ear); };
	}
	if (S.ForbiddenWords.Num() > 0)
	{
		ofa::WordFilter Filter;
		for (const FString& Word : S.ForbiddenWords) { Filter.Add(ToStd(Word)); }
		C.textFilter = [Filter](ofa::PlayerId, std::string& Text) { Text = Filter.Apply(Text); return true; };
	}
	const std::string GameId = C.net.gameId;
	Session = MakeUnique<ofa::Session>(std::move(Socket), std::move(C));
	Directory = MakeUnique<ofa::LanDirectory>(std::move(Finder), GameId, Port, ofa::DefaultPortCount);
	Quick = MakeUnique<ofa::QuickMatch>(*Session, *Directory);
	if (S.bVoice && !IsRunningDedicatedServer()) { Voice = MakeShared<FOFAVoice>(); }
	return true;
}

ofa::LocalPlayer UOnlineForAllSubsystem::MakeMe() const
{
	ofa::LocalPlayer Me;
	ofa::Bytes Secret = LoadSecret();
#if !UE_BUILD_SHIPPING
	// several copies on the same computer, to try the game alone: each one is a different person
	const uint16 First = static_cast<uint16>(GetDefault<UOnlineForAllSettings>()->Port);
	if (Session->GetPort() != First) { Secret.push_back(static_cast<uint8>(Session->GetPort() - First)); }
#endif
	Me.id = ofa::MakePlayerId(Secret);
	Me.name = ToStd(MyName);
	Me.group = static_cast<uint64>(MyGroup);
	return Me;
}

// ---- lobby ---------------------------------------------------------------------------------------------------------

EOFAError UOnlineForAllSubsystem::HostLobby(const FOFALobbySettings& Settings)
{
	return OpenSession() ? ToError(Session->Host(ToSettings(Settings), MakeMe())) : EOFAError::NetworkUnavailable;
}

EOFAError UOnlineForAllSubsystem::JoinLobby(const FString& Address, const FString& Password)
{
	ofa::Address To;
	if (!ofa::ParseAddress(ToStd(Address.TrimStartAndEnd()), static_cast<uint16>(GetDefault<UOnlineForAllSettings>()->Port), To)) { return EOFAError::InvalidArgument; }
	return OpenSession() ? ToError(Session->Join(To, MakeMe(), ToStd(Password))) : EOFAError::NetworkUnavailable;
}

EOFAError UOnlineForAllSubsystem::JoinByCode(const FString& Code, const FString& Password)
{
	if (Code.TrimStartAndEnd().IsEmpty()) { return EOFAError::InvalidArgument; }
	if (!OpenSession()) { return EOFAError::NetworkUnavailable; }
	if (Session->GetState() != ofa::SessionState::Idle || IsSearchingMatch()) { return EOFAError::InvalidState; }
	CodeWanted = Code.TrimStartAndEnd();
	CodePassword = Password;
	CodeUntil = FPlatformTime::Seconds() + 3.0;
	return ToError(Directory->Search(ToStd(CodeWanted)));
}

EOFAError UOnlineForAllSubsystem::QuickMatch(const FOFALobbySettings& Settings)
{
	if (!OpenSession()) { return EOFAError::NetworkUnavailable; }
	ofa::QuickMatchRequest Request;
	Request.me = MakeMe();
	Request.create = ToSettings(Settings);
	Request.preferred = Request.create.attributes;
	return ToError(Quick->Start(Request));
}

void UOnlineForAllSubsystem::CancelQuickMatch() { if (Quick) { Quick->Cancel(); } }
bool UOnlineForAllSubsystem::IsSearchingMatch() const { return Quick && (Quick->GetState() == ofa::QuickMatchState::Searching || Quick->GetState() == ofa::QuickMatchState::Joining); }

void UOnlineForAllSubsystem::LeaveLobby()
{
	CodeWanted.Reset();
	CancelQuickMatch();
	if (Session) { Session->Leave(); }
}

EOFAError UOnlineForAllSubsystem::Search()
{
	if (!OpenSession()) { return EOFAError::NetworkUnavailable; }
	if (IsSearchingMatch() || !CodeWanted.IsEmpty()) { return EOFAError::InvalidState; }
	ResultsShown = -1;
	return ToError(Directory->Search());
}

TArray<FOFAListing> UOnlineForAllSubsystem::GetSearchResults() const
{
	TArray<FOFAListing> Out;
	if (!Directory) { return Out; }
	for (const ofa::LobbyListing& L : Directory->GetResults())
	{
		FOFAListing& Item = Out.AddDefaulted_GetRef();
		Item.Address = ToFString(ofa::FormatAddress(L.address));
		Item.Name = ToFString(L.name);
		Item.Mode = ToFString(L.mode);
		Item.Map = ToFString(L.map);
		Item.Players = static_cast<int32>(L.players);
		Item.MaxPlayers = static_cast<int32>(L.maxPlayers);
		Item.PingMs = static_cast<int32>(L.pingMs);
		Item.bHasPassword = L.hasPassword;
		Item.bInMatch = L.inMatch;
		Item.bCanJoin = L.IsJoinable();
		Item.Attributes = ToMap(L.attributes);
	}
	return Out;
}

EOFAState UOnlineForAllSubsystem::GetState() const { return Session ? static_cast<EOFAState>(Session->GetState()) : EOFAState::Idle; }
bool UOnlineForAllSubsystem::IsHost() const { return Session && Session->IsHost(); }
int64 UOnlineForAllSubsystem::GetMyId() const { return Session && Session->GetState() != ofa::SessionState::Idle ? ToId(Session->GetMyId()) : 0; }

FOFALobby UOnlineForAllSubsystem::GetLobby() const
{
	FOFALobby Out;
	if (!Session) { return Out; }
	const ofa::LobbyInfo& L = Session->GetLobby();
	Out.Code = ToFString(L.code);
	Out.Name = ToFString(L.name);
	Out.Mode = ToFString(L.mode);
	Out.Map = ToFString(L.map);
	Out.MaxPlayers = static_cast<int32>(L.maxPlayers);
	Out.Teams = L.teams;
	Out.bInMatch = L.phase == ofa::LobbyPhase::Match;
	Out.Attributes = ToMap(L.attributes);
	return Out;
}

TArray<FOFAPlayer> UOnlineForAllSubsystem::GetPlayers() const
{
	TArray<FOFAPlayer> Out;
	if (Session) { for (const ofa::Member& M : Session->GetMembers()) { Out.Add(ToPlayer(M, Session->GetMyId())); } }
	return Out;
}

bool UOnlineForAllSubsystem::GetPlayer(int64 PlayerId, FOFAPlayer& Player) const
{
	const ofa::Member* M = Session ? Session->FindMember(FromId(PlayerId)) : nullptr;
	Player = M ? ToPlayer(*M, Session->GetMyId()) : FOFAPlayer();
	return M != nullptr;
}

#define OFA_ASK(Call) (Session ? ToError(Session->Call) : EOFAError::InvalidState)
EOFAError UOnlineForAllSubsystem::SetReady(bool bReady) { return OFA_ASK(SetReady(bReady)); }
EOFAError UOnlineForAllSubsystem::SetTeam(int32 Team) { return OFA_ASK(SetTeam(Team)); }
EOFAError UOnlineForAllSubsystem::SetAttribute(const FString& Key, const FString& Value) { return OFA_ASK(SetAttribute(ToStd(Key), ToStd(Value))); }
EOFAError UOnlineForAllSubsystem::VoteKick(int64 PlayerId) { return OFA_ASK(VoteKick(FromId(PlayerId))); }
EOFAError UOnlineForAllSubsystem::ChangeSettings(const FOFALobbySettings& Settings) { return OFA_ASK(ChangeSettings(ToSettings(Settings))); }
EOFAError UOnlineForAllSubsystem::MovePlayer(int64 PlayerId, int32 Team) { return OFA_ASK(MovePlayer(FromId(PlayerId), Team)); }
EOFAError UOnlineForAllSubsystem::BalanceTeams(const FString& SkillAttribute) { return OFA_ASK(Balance(ToStd(SkillAttribute))); }
EOFAError UOnlineForAllSubsystem::RemoveBot(int64 BotId) { return OFA_ASK(RemoveBot(FromId(BotId))); }
EOFAError UOnlineForAllSubsystem::Report(int64 PlayerId, const FString& Reason) { return OFA_ASK(Report(FromId(PlayerId), ToStd(Reason))); }
EOFAError UOnlineForAllSubsystem::SendChat(EOFAChannel Channel, const FString& Text, int64 PrivateTo, EOFALoudness Loudness)
{
	return OFA_ASK(SendChat(static_cast<uint8>(Channel), ToStd(Text), FromId(PrivateTo), static_cast<ofa::Loudness>(Loudness)));
}
EOFAError UOnlineForAllSubsystem::SendChatLine(const FString& Line, EOFAChannel Channel) { return OFA_ASK(SendChatLine(ToStd(Line), static_cast<uint8>(Channel))); }
EOFAError UOnlineForAllSubsystem::SendQuick(EOFAChannel Channel, int32 QuickId, int32 Value)
{
	if (QuickId < 0 || QuickId > 65535) { return EOFAError::InvalidArgument; }
	return OFA_ASK(SendQuick(static_cast<uint8>(Channel), static_cast<uint16>(QuickId), static_cast<uint32>(Value)));
}

EOFAError UOnlineForAllSubsystem::Kick(int64 PlayerId, bool bBan)
{
	if (!Session) { return EOFAError::InvalidState; }
	APlayerController* Controller = GetControllerOf(PlayerId);
	const EOFAError Result = ToError(bBan ? Session->Ban(FromId(PlayerId)) : Session->Kick(FromId(PlayerId)));
	if (Result == EOFAError::None && Controller && !Controller->IsLocalController())
	{
		const AGameModeBase* Mode = GetWorld() ? GetWorld()->GetAuthGameMode() : nullptr;
		if (Mode && Mode->GameSession) { Mode->GameSession->KickPlayer(Controller, NSLOCTEXT("OnlineForAll", "Kicked", "Removed from the match")); }
	}
	return Result;
}

EOFAError UOnlineForAllSubsystem::AddBot(const FString& Name, int32 Team, int64& BotId)
{
	BotId = 0;
	if (!Session) { return EOFAError::InvalidState; }
	ofa::PlayerId Id = 0;
	const ofa::Error Error = Session->AddBot(ToStd(Name), Team, &Id);
	BotId = ToId(Id);
	return ToError(Error);
}

void UOnlineForAllSubsystem::Mute(int64 PlayerId, bool bText, bool bVoice)
{
	if (Session) { Session->Mute(FromId(PlayerId), bText, bVoice); }
	if (bVoice && Voice) { Voice->Forget(PlayerId); }
}

EOFAError UOnlineForAllSubsystem::SendGameMessage(int32 Channel, const TArray<uint8>& Data, int64 To, bool bReliable)
{
	if (!Session) { return EOFAError::InvalidState; }
	if (Channel < 0 || Channel > LastGameChannel) { return EOFAError::InvalidArgument; }
	const ofa::Bytes Bytes(Data.GetData(), Data.GetData() + Data.Num());
	const uint8 C = static_cast<uint8>(Channel);
	const ofa::Delivery Delivery = bReliable ? ofa::Delivery::Reliable : ofa::Delivery::Unreliable;
	if (!Session->IsHost()) { return ToError(Session->SendToHost(C, Bytes, Delivery)); }
	return ToError(To ? Session->SendTo(FromId(To), C, Bytes, Delivery) : Session->SendToAll(C, Bytes, Delivery));
}

// ---- voice ---------------------------------------------------------------------------------------------------------

EOFAError UOnlineForAllSubsystem::StartTalking(EOFAChannel Channel, EOFALoudness Loudness)
{
	if (!Session || !Session->IsActive()) { return EOFAError::InvalidState; }
	if (!Voice || !Voice->Start()) { return EOFAError::NetworkUnavailable; }
	TalkingChannel = Channel;
	TalkingLoudness = Loudness;
	return EOFAError::None;
}
void UOnlineForAllSubsystem::StopTalking() { if (Voice) { Voice->Stop(); } }
bool UOnlineForAllSubsystem::IsTalking(int64 PlayerId) const { return Voice && (PlayerId == GetMyId() ? Voice->IsOpen() : Voice->IsTalking(PlayerId)); }

// ---- match ---------------------------------------------------------------------------------------------------------

EOFAError UOnlineForAllSubsystem::StartMatch()
{
	if (!Session) { return EOFAError::InvalidState; }
	if (!Session->IsHost()) { return EOFAError::NotHost; }
	if (Session->GetLobby().phase == ofa::LobbyPhase::Match || bWaitingForMap) { return EOFAError::MatchInProgress; }
	if (!GetDefault<UOnlineForAllSettings>()->bTravel) { return ToError(Session->StartMatch("")); }
	const FString Map = ToFString(Session->GetLobby().map);
	if (Map.IsEmpty()) { return EOFAError::InvalidArgument; }
	if (Session->GetSettings().requireReady)
	{
		for (const ofa::Member& M : Session->GetMembers()) { if (!M.host && !M.bot && !M.ready) { return EOFAError::NotReady; } }
	}
	// first the server, then the others: who arrives must find the door open
	bWaitingForMap = true;
	MatchPlayers.Reset();
	UGameplayStatics::OpenLevel(GetGameInstance(), FName(*Map), true, TEXT("listen"));
	return EOFAError::None;
}

EOFAError UOnlineForAllSubsystem::EndMatch()
{
	return OFA_ASK(EndMatch()); // everybody travels when the event arrives, the host too
}

void UOnlineForAllSubsystem::OnMapLoaded(UWorld* World)
{
	if (!World && bWaitingForMap)
	{
		bWaitingForMap = false; // the map did not open at all: Start Match may be tried again
		OnRefused.Broadcast(EOFAError::NotFound);
	}
	if (!World || World->GetGameInstance() != GetGameInstance() || !Session) { return; }
	if (Voice) { Voice->StopAll(); }
	if (!bWaitingForMap) { bInMatchMap = World->GetNetMode() != NM_Standalone; return; }
	bWaitingForMap = false;
	UNetDriver* Driver = World->GetNetDriver();
	if (World->GetNetMode() != NM_ListenServer || !Driver || !Driver->GetLocalAddr().IsValid())
	{
		UE_LOG(LogOnlineForAll, Error, TEXT("The map did not open as a server: wrong name, or no free port."));
		OnRefused.Broadcast(EOFAError::NetworkUnavailable);
		return;
	}
	bInMatchMap = true;
	for (const ofa::Member& M : Session->GetMembers()) { if (!M.bot && !M.host) { SendTicket(ToId(M.id)); } }
	const ofa::Error Error = Session->StartMatch(std::to_string(Driver->GetLocalAddr()->GetPort()));
	if (Error != ofa::Error::None) { OnRefused.Broadcast(ToError(Error)); }
}

/** Without it the server of the match cannot know who is who: a name or a number in the address could be anybody's. */
void UOnlineForAllSubsystem::SendTicket(int64 PlayerId)
{
	FMatchPlayer& P = MatchPlayers.FindOrAdd(PlayerId);
	uint8 Raw[16];
	ofa::SecureRandom(Raw, sizeof(Raw));
	P.Ticket = BytesToHex(Raw, sizeof(Raw));
	const std::string Text = ToStd(P.Ticket);
	Session->SendTo(FromId(PlayerId), TicketChannel, ofa::Bytes(Text.begin(), Text.end()));
}

void UOnlineForAllSubsystem::TravelToMatch()
{
	if (!bGoToMatch || !Session || Session->IsHost() || !Session->IsActive() || Session->GetLobby().phase != ofa::LobbyPhase::Match || MyTicket.IsEmpty()) { return; }
	if (FPlatformTime::Seconds() < NextTravel) { return; }
	APlayerController* Controller = GetGameInstance()->GetFirstLocalPlayerController();
	const int32 Port = FCString::Atoi(*ToFString(Session->GetLobby().matchData));
	if (!Controller || Port <= 0 || Port > 65535) { return; }
	bGoToMatch = false;
	const FString Url = FString::Printf(TEXT("%s:%d?OFATicket=%s"), *ToFString(ofa::FormatIp(Session->GetHostAddress())), Port, *MyTicket);
	Controller->ClientTravel(Url, TRAVEL_Absolute);
}

void UOnlineForAllSubsystem::TravelToLobby()
{
	bGoToMatch = false;
	bWaitingForMap = false;
	MyTicket.Reset();
	MatchPlayers.Reset();
	if (!bInMatchMap || !GetDefault<UOnlineForAllSettings>()->bTravel) { return; }
	bInMatchMap = false;
	const FSoftObjectPath& Lobby = GetDefault<UOnlineForAllSettings>()->LobbyMap;
	const FString Map = Lobby.IsNull() ? UGameMapsSettings::GetGameDefaultMap() : Lobby.GetLongPackageName();
	UGameplayStatics::OpenLevel(GetGameInstance(), FName(*Map), true);
}

void UOnlineForAllSubsystem::OnPostLogin(AGameModeBase* GameMode, APlayerController* NewPlayer)
{
	if (!GameMode || !NewPlayer || GameMode->GetGameInstance() != GetGameInstance() || !Session || !Session->IsHost()) { return; }
	int64 Id = 0;
	if (NewPlayer->IsLocalController()) { Id = ToId(Session->GetMyId()); }
	else if (const UNetConnection* Connection = Cast<UNetConnection>(NewPlayer->Player))
	{
		const FString Ticket = FURL(nullptr, *Connection->RequestURL, TRAVEL_Absolute).GetOption(TEXT("OFATicket="), TEXT(""));
		for (auto& Pair : MatchPlayers) { if (SameTicket(Pair.Value.Ticket, Ticket)) { Id = Pair.Key; } }
	}
	const ofa::Member* Member = Id ? Session->FindMember(FromId(Id)) : nullptr;
	if (!Member)
	{
		const UOnlineForAllSettings& S = *GetDefault<UOnlineForAllSettings>();
		if (S.bOnlyMembers && S.bTravel && bInMatchMap && GameMode->GameSession)
		{
			UE_LOG(LogOnlineForAll, Warning, TEXT("Somebody who is not in the lobby was turned away."));
			GameMode->GameSession->KickPlayer(NewPlayer, NSLOCTEXT("OnlineForAll", "NotMember", "Not a member of the lobby"));
		}
		return;
	}
	MatchPlayers.FindOrAdd(Id).Controller = NewPlayer;
	GameMode->ChangeName(NewPlayer, ToFString(Member->name), false);
	OnPlayerEntered.Broadcast(Id);
}

void UOnlineForAllSubsystem::OnNetworkFailure(UWorld* World, UNetDriver*, ENetworkFailure::Type Type, const FString& Message)
{
	if (!World || World->GetGameInstance() != GetGameInstance() || !Session || Session->IsHost() || !Session->IsActive()) { return; }
	UE_LOG(LogOnlineForAll, Warning, TEXT("Match connection: %s %s"), ENetworkFailure::ToString(Type), *Message);
	// Unreal goes back to its default map by itself; the lobby is still there, so we return to the match from it
	if (GetDefault<UOnlineForAllSettings>()->bTravel) { bGoToMatch = true; NextTravel = FPlatformTime::Seconds() + 3.0; }
}

int64 UOnlineForAllSubsystem::GetPlayerIdOf(const AController* Controller) const
{
	if (Controller) { for (const auto& Pair : MatchPlayers) { if (Pair.Value.Controller == Controller) { return Pair.Key; } } }
	return 0;
}
APlayerController* UOnlineForAllSubsystem::GetControllerOf(int64 PlayerId) const
{
	const FMatchPlayer* P = MatchPlayers.Find(PlayerId);
	return P ? P->Controller.Get() : nullptr;
}
void UOnlineForAllSubsystem::SetInPlay(int64 PlayerId, bool bInPlay)
{
	if (IsHost()) { MatchPlayers.FindOrAdd(PlayerId).bInPlay = bInPlay; NextPresence = 0; UpdatePresence(); }
}
void UOnlineForAllSubsystem::SetEar(int64 PlayerId, AActor* Ear) { if (IsHost()) { MatchPlayers.FindOrAdd(PlayerId).Ear = Ear; } }
void UOnlineForAllSubsystem::SetChatOpen(bool bOpen) { if (Session) { Session->GetChatRules().open = bOpen; } }

void UOnlineForAllSubsystem::UpdatePresence()
{
	const double Now = FPlatformTime::Seconds();
	if (!Session || !Session->IsHost() || Now < NextPresence) { return; }
	NextPresence = Now + 0.1;
	for (const auto& Pair : MatchPlayers)
	{
		ofa::Presence P;
		P.alive = Pair.Value.bInPlay;
		const APlayerController* Controller = Pair.Value.Controller.Get();
		if (const APawn* Pawn = Controller ? Controller->GetPawn() : nullptr)
		{
			P.position = ToVec(Pawn->GetPawnViewLocation());
			P.placed = true;
		}
		if (const AActor* Ear = Pair.Value.Ear.Get())
		{
			P.ear = ToVec(Ear->GetActorLocation());
			P.earElsewhere = true;
		}
		Session->SetPresence(FromId(Pair.Key), P);
	}
}

double UOnlineForAllSubsystem::Occlusion(const ofa::Vec3& Mouth, const ofa::Vec3& Ear) const
{
	const UWorld* World = GetWorld();
	if (!World) { return 1; }
	FCollisionQueryParams Params(SCENE_QUERY_STAT(OnlineForAllVoice), false);
	for (const auto& Pair : MatchPlayers)
	{
		if (const APlayerController* C = Pair.Value.Controller.Get()) { if (C->GetPawn()) { Params.AddIgnoredActor(C->GetPawn()); } }
	}
	const bool bWall = World->LineTraceTestByChannel(FVector(Mouth.x, Mouth.y, Mouth.z), FVector(Ear.x, Ear.y, Ear.z), ECC_Visibility, Params);
	return bWall ? GetDefault<UOnlineForAllSettings>()->VolumeBehindWalls : 1.0;
}

// ---- every frame ---------------------------------------------------------------------------------------------------

bool UOnlineForAllSubsystem::Tick(float)
{
	if (!Session) { return true; }
	const uint64 Now = ofa::SteadyNowMs();
	const bool bWasSearching = IsSearchingMatch();
	Session->Update(Now);
	Quick->Update(Now); // updates the directory too
	if (Voice && Voice->IsOpen())
	{
		if (!Session->IsActive()) { Voice->Stop(); }
		else
		{
			Voice->Collect([this](const TArray<uint8>& Packet)
			{
				Session->SendVoice(static_cast<uint8>(TalkingChannel), ofa::Bytes(Packet.GetData(), Packet.GetData() + Packet.Num()), static_cast<ofa::Loudness>(TalkingLoudness));
			});
		}
	}
	UpdatePresence();
	// what listens to an event may do anything, also close the game: Session is looked at again every time
	ofa::Event Event;
	while (Session && Session->PollEvent(Event)) { Handle(Event); }
	if (!Session) { return true; }

	if (bWasSearching && Quick->GetState() == ofa::QuickMatchState::Failed) { OnJoinFailed.Broadcast(ToError(Quick->GetError())); }
	if (!CodeWanted.IsEmpty())
	{
		if (!Directory->GetResults().empty())
		{
			const ofa::Address To = Directory->GetResults().front().address;
			const std::string Password = ToStd(CodePassword);
			CodeWanted.Reset();
			const ofa::Error Error = Session->Join(To, MakeMe(), Password);
			if (Error != ofa::Error::None) { OnJoinFailed.Broadcast(ToError(Error)); }
		}
		else if (FPlatformTime::Seconds() > CodeUntil)
		{
			CodeWanted.Reset();
			OnJoinFailed.Broadcast(EOFAError::NotFound);
		}
	}
	else if (!IsSearchingMatch() && static_cast<int32>(Directory->GetResults().size()) != ResultsShown)
	{
		ResultsShown = static_cast<int32>(Directory->GetResults().size());
		OnSearchUpdated.Broadcast();
	}
	TravelToMatch();
	return true;
}

void UOnlineForAllSubsystem::Handle(const ofa::Event& E)
{
	const int64 Player = ToId(E.player);
	const bool bTravel = GetDefault<UOnlineForAllSettings>()->bTravel;
	switch (E.type)
	{
	case ofa::EventType::Joined: OnJoined.Broadcast(); break;
	case ofa::EventType::JoinFailed: OnJoinFailed.Broadcast(ToError(E.error)); break;
	case ofa::EventType::Left:
		if (Voice) { Voice->Stop(); Voice->StopAll(); }
		TravelToLobby();
		OnLeft.Broadcast(ToError(E.error));
		break;
	case ofa::EventType::Reconnecting: OnReconnecting.Broadcast(); break;
	case ofa::EventType::Reconnected:
		if (bTravel && !Session->IsHost() && Session->GetLobby().phase == ofa::LobbyPhase::Match && GetWorld() && GetWorld()->GetNetMode() == NM_Standalone) { bGoToMatch = true; }
		OnReconnected.Broadcast();
		break;
	case ofa::EventType::HostChanged:
	case ofa::EventType::LobbyChanged: OnLobbyChanged.Broadcast(); break;
	case ofa::EventType::PlayerJoined:
	case ofa::EventType::PlayerChanged:
	{
		const ofa::Member* M = Session->FindMember(E.player);
		const bool bNeedsTicket = bTravel && Session->IsHost() && Session->GetLobby().phase == ofa::LobbyPhase::Match && M && !M->bot && !M->host && M->connected && !GetControllerOf(Player);
		if (bNeedsTicket) { SendTicket(Player); }
		OnPlayersChanged.Broadcast();
		break;
	}
	case ofa::EventType::PlayerLeft:
		MatchPlayers.Remove(Player);
		if (Voice) { Voice->Forget(Player); }
		OnPlayersChanged.Broadcast();
		break;
	case ofa::EventType::MatchStarted:
		if (bTravel && !Session->IsHost()) { bGoToMatch = true; NextTravel = 0; }
		OnMatchStarted.Broadcast();
		break;
	case ofa::EventType::MatchEnded:
		if (bTravel) { TravelToLobby(); }
		OnMatchEnded.Broadcast();
		break;
	case ofa::EventType::Chat:
	{
		FOFAChatMessage M;
		M.Channel = static_cast<EOFAChannel>(E.chat.channel);
		M.From = ToId(E.chat.from);
		M.FromName = ToFString(E.chat.fromName);
		M.To = ToId(E.chat.to);
		M.Text = ToFString(E.chat.text);
		M.QuickId = E.chat.kind == ofa::MessageKind::Quick ? E.chat.quickId : -1;
		M.QuickValue = static_cast<int32>(E.chat.quickValue);
		M.Volume = E.volume;
		OnChat.Broadcast(M);
		break;
	}
	case ofa::EventType::Voice:
	{
		if (!Voice) { break; }
		FVector At = FVector::ZeroVector;
		bool bPlaced = false;
		UWorld* World = GetWorld();
		if (World && E.channel == static_cast<uint8>(EOFAChannel::Nearby) && World->GetGameState())
		{
			// the body of who speaks is found by the name, that the server gave and that is unique in a lobby
			const ofa::Member* M = Session->FindMember(E.player);
			const FString Name = M ? ToFString(M->name) : FString();
			for (const APlayerState* State : World->GetGameState()->PlayerArray)
			{
				if (State && State->GetPawn() && State->GetPlayerName() == Name) { At = State->GetPawn()->GetPawnViewLocation(); bPlaced = true; }
			}
		}
		Voice->Play(World, Player, E.data.data(), static_cast<int32>(E.data.size()), E.volume * GetDefault<UOnlineForAllSettings>()->VoiceVolume, bPlaced ? &At : nullptr);
		break;
	}
	case ofa::EventType::GameMessage:
		if (E.channel == TicketChannel)
		{
			if (!Session->IsHost()) { MyTicket = ToFString(std::string(E.data.begin(), E.data.end())); }
		}
		else if (E.channel <= LastGameChannel) { OnGameMessage.Broadcast(Player, E.channel, TArray<uint8>(E.data.data(), static_cast<int32>(E.data.size()))); }
		break;
	case ofa::EventType::Refused: OnRefused.Broadcast(ToError(E.error)); break;
	case ofa::EventType::Reported: OnReported.Broadcast(Player, ToId(E.other), ToFString(E.text)); break;
	case ofa::EventType::Suspicious: OnSuspicious.Broadcast(Player); break;
	}
}
