#pragma once

#include "ofa/chat.h"
#include "ofa/net_host.h"
#include "ofa/teams.h"

#include <deque>
#include <functional>
#include <memory>
#include <set>

namespace ofa
{
class ByteReader;

enum class Visibility : uint8_t
{
	Public,  /** found by everybody */
	Private, /** found only by who knows the code */
};

enum class LobbyPhase : uint8_t { Lobby, Match };

struct LobbySettings
{
	std::string name = "Lobby";
	std::string mode;
	std::string map;
	uint32_t maxPlayers = 10; /** 2..64, host and bots included */
	int32_t teams = 2;        /** 0: no teams */
	Visibility visibility = Visibility::Public;
	/** Empty: none. It never travels: the client proves that it knows it. */
	std::string password;
	bool joinDuringMatch = true;
	/** StartMatch answers NotReady until everybody is. */
	bool requireReady = false;
	/** The players may choose their team; otherwise only the host moves them. */
	bool chooseTeam = true;
	bool allowVoteKick = true;
	/** Free for the game. Those of a public lobby are visible to who searches, and can be filtered. */
	Attributes attributes;
};

struct LocalPlayer
{
	/** The same person has the same number every time; see MakePlayerId. */
	PlayerId id = 0;
	std::string name;
	/** People with the same number (not 0) are a group: same team when possible, and the Group channel. */
	uint64_t group = 0;
	Attributes attributes;
	/** Proof of identity from a platform (Steam, EOS...), checked by the host with SessionConfig::verifyIdentity. */
	Bytes ticket;
};

/** A number for a person from a secret the game keeps on their computer (at least 16 random bytes). */
OFA_API PlayerId MakePlayerId(const Bytes& secret);
OFA_API Bytes MakePlayerSecret();

struct Member
{
	PlayerId id = 0;
	std::string name;
	uint32_t slot = 0; /** order of arrival, never used twice in a lobby */
	int32_t team = -1;
	uint64_t group = 0;
	bool host = false;
	bool bot = false;
	bool ready = false;
	/** False: the connection fell, the place is kept for a while. */
	bool connected = true;
	uint32_t pingMs = 0;
	Attributes attributes;
};

struct LobbyInfo
{
	uint64_t id = 0;
	std::string code; /** six letters and numbers, to be read aloud */
	std::string name, mode, map;
	uint32_t maxPlayers = 0;
	int32_t teams = 0;
	Visibility visibility = Visibility::Public;
	bool hasPassword = false;
	bool joinDuringMatch = true, requireReady = false, chooseTeam = true, allowVoteKick = true;
	LobbyPhase phase = LobbyPhase::Lobby;
	/** What StartMatch was given: how to reach the match. */
	std::string matchData;
	Attributes attributes;
};

enum class MessageKind : uint8_t { Text, Quick };

struct ChatMessage
{
	MessageKind kind = MessageKind::Text;
	uint8_t channel = 0;
	PlayerId from = 0;
	std::string fromName;
	/** Private messages: the receiver. */
	PlayerId to = 0;
	/** Already cleaned: safe to show, but not to be read as formatting code. */
	std::string text;
	/** Quick messages: which one, and one free number (an item, a place). Each player reads it in their language. */
	uint16_t quickId = 0;
	uint32_t quickValue = 0;
	/** Nearby: 0..1, by the distance. */
	float volume = 1;
	uint64_t timeMs = 0;
};

enum class EventType : uint8_t
{
	Joined,             /** we are in; the members are known */
	JoinFailed,         /** error says why */
	Left,               /** we are out; error says why, None if we chose it */
	Reconnecting,       /** the connection fell, trying again */
	Reconnected,
	HostChanged,        /** player: the new host */
	LobbyChanged,
	PlayerJoined,
	PlayerLeft,
	PlayerChanged,      /** team, ready, attributes, connected... */
	MatchStarted,       /** text: LobbyInfo::matchData */
	MatchEnded,
	Chat,               /** chat */
	Voice,              /** player, channel, volume, data: a sound packet as SendVoice was given it */
	GameMessage,        /** player: who sent it, channel, data */
	Refused,            /** something we asked was not done: error */
	Reported,           /** host: player reported, reporter, text: reason, data: nothing */
	Suspicious,         /** host: player keeps sending what no honest client sends */
};

struct Event
{
	EventType type = EventType::Refused;
	Error error = Error::None;
	PlayerId player = 0;
	PlayerId other = 0;
	uint8_t channel = 0;
	float volume = 1;
	std::string text;
	Bytes data;
	ChatMessage chat;
};

enum class SessionState : uint8_t { Idle, Joining, Active, Reconnecting };

struct SessionConfig
{
	NetConfig net;
	ChatRules chat;
	/** Characters in a chat message. */
	size_t maxChatCharacters = 200;
	/** Messages a second and how many together, for each player. */
	double chatPerSecond = 1, chatBurst = 5;
	double gameMessagesPerSecond = 120;
	/** How long the place of who lost the connection is kept. 0: not at all. */
	uint32_t keepPlaceMs = 60000;
	/**
	 * When the host leaves, the lobby goes on with the member who has been there longest. The members then know each
	 * other's network address: leave it off among strangers over the internet.
	 */
	bool hostMigration = false;
	/** Host: false refuses the player. Empty: nobody is checked, and the ids are only as good as the players' honesty. */
	std::function<bool(const LocalPlayer& who, const Address& from)> verifyIdentity;
	/** Host: may change a text, or refuse it with false. After the cleaning. */
	std::function<bool(PlayerId from, std::string& text)> textFilter;
};

/**
 * A group of people connected to one of them, the host: lobby, teams, chat, voice, messages of the game, before, during and
 * after the match. The host decides everything; the others ask.
 *
 * One thread. Call Update every frame, then PollEvent until it says false.
 */
class OFA_API Session
{
public:
	/** The biggest sound packet. */
	static constexpr size_t MaxVoiceBytes = 900;

	Session(std::unique_ptr<IDatagramSocket> socket, SessionConfig config);
	~Session();
	Session(const Session&) = delete;
	Session& operator=(const Session&) = delete;

	void Update(uint64_t nowMs);
	bool PollEvent(Event& out);

	// ---- in and out ----
	Error Host(const LobbySettings& settings, const LocalPlayer& me);
	/** The answer arrives as Joined or JoinFailed. */
	Error Join(const Address& host, const LocalPlayer& me, const std::string& password = "");
	/** Goes out, or gives up joining. */
	void Leave();

	// ---- what is known ----
	SessionState GetState() const { return State; }
	bool IsHost() const { return Hosting; }
	bool IsActive() const { return State == SessionState::Active; }
	const LobbyInfo& GetLobby() const { return Lobby; }
	/** In order of slot. */
	const std::vector<Member>& GetMembers() const { return Members; }
	const Member* FindMember(PlayerId id) const;
	PlayerId GetMyId() const { return Me.id; }
	/** The clock of the host: the same for everybody within a few milliseconds. */
	uint64_t GetHostTime() const;
	uint16_t GetPort() const { return Socket->GetPort(); }
	NetStats GetStats() const;
	/** Address of the host as seen from here; not valid on the host itself. */
	Address GetHostAddress() const { return HostAddress; }
	Error GetLastError() const { return LastError; }

	// ---- everybody ----
	Error SetReady(bool ready);
	Error SetTeam(int team);
	/** An empty value removes it. */
	Error SetAttribute(const std::string& key, const std::string& value);
	/** More than half of the others must agree. */
	Error VoteKick(PlayerId id);

	// ---- host ----
	/** Name, mode, map, limits... Players already in stay in. */
	Error ChangeSettings(const LobbySettings& settings);
	const LobbySettings& GetSettings() const { return Settings; }
	Error MovePlayer(PlayerId id, int team);
	/** Equal teams, groups together. `skill` is the attribute that holds a number; empty: not considered. */
	Error Balance(const std::string& skillAttribute = "");
	Error Kick(PlayerId id);
	/** Kicks and does not let them in again while this lobby exists. */
	Error Ban(PlayerId id);
	Error AddBot(const std::string& name, int team = -1, PlayerId* outId = nullptr);
	Error RemoveBot(PlayerId id);
	/** `matchData` reaches everybody, also who comes later: an address, a map, a seed. */
	Error StartMatch(const std::string& matchData);
	Error EndMatch();

	// ---- chat ----
	/** Goes through the rules of the host. `to` for the Private channel. */
	Error SendChat(uint8_t channel, const std::string& text, PlayerId to = 0, Loudness loudness = Loudness::Normal);
	/** What the player typed: "/t hello" to the team, "/w Name hello" in private, otherwise to `channel`. */
	Error SendChatLine(const std::string& line, uint8_t channel, Loudness loudness = Loudness::Normal);
	/** Called for the commands that are not channels. True: understood. */
	std::function<bool(const std::string& name, const std::string& rest)> OnCommand;
	Error SendQuick(uint8_t channel, uint16_t quickId, uint32_t value = 0, PlayerId to = 0, Loudness loudness = Loudness::Normal);
	/** An encoded sound packet, usually 20 ms. Unreliable; reaches only who may hear it. */
	Error SendVoice(uint8_t channel, const Bytes& packet, Loudness loudness = Loudness::Normal);
	/** Not heard or read any more, here only; for voices the host stops sending them. */
	void Mute(PlayerId id, bool text, bool voice);
	bool IsTextMuted(PlayerId id) const { return MutedText.count(id) != 0; }
	bool IsVoiceMuted(PlayerId id) const { return MutedVoice.count(id) != 0; }
	const std::deque<ChatMessage>& GetHistory() const { return History; }
	/** Tells the host; what the player wrote lately, as this computer received it, goes with it. */
	Error Report(PlayerId id, const std::string& reason);
	/** Host: where a player is and whether they are in play. The Nearby channel and LifeRule need it. */
	void SetPresence(PlayerId id, const Presence& presence);
	/** Host: the rules may change during the match. */
	ChatRules& GetChatRules() { return Config.chat; }

	// ---- messages of the game ----
	Error SendToHost(uint8_t channel, const Bytes& data, Delivery delivery = Delivery::Reliable);
	/** Host. */
	Error SendTo(PlayerId id, uint8_t channel, const Bytes& data, Delivery delivery = Delivery::Reliable);
	Error SendToAll(uint8_t channel, const Bytes& data, Delivery delivery = Delivery::Reliable);

	/** While true a failed Join sets GetLastError but makes no event: for who tries several lobbies one after the other. */
	void SetQuietJoin(bool quiet) { QuietJoin = quiet; }

private:
	struct Peer;
	struct Reserve;

	void Emit(EventType type, PlayerId player = 0, Error error = Error::None, const std::string& text = "");
	void Reset(SessionState next);
	void EndWith(Error error);
	Member* Edit(PlayerId id);
	Peer* PeerOf(PlayerId id);
	ChatPerson Person(const Member& m) const;
	bool NameIsFree(const std::string& name) const;
	std::string FreeName(const std::string& wanted) const;
	int SmallestTeam(uint64_t group) const;
	void CopySettings();

	// host
	void HostEvent(const NetEvent& e);
	void HostMessage(ConnectionId id, const Bytes& data, Delivery delivery);
	void HostJoin(ConnectionId id, ByteReader& r);
	void HostControl(Peer& peer, uint8_t type, ByteReader& r);
	void RemoveMember(PlayerId id);
	void Expel(PlayerId id, Error reason);
	void SendSnapshots();
	Bytes MakeSnapshot() const;
	Error DoReady(PlayerId id, bool ready);
	Error DoTeam(PlayerId id, int team, bool byHost);
	Error DoAttribute(PlayerId id, const std::string& key, const std::string& value);
	Error DoVote(PlayerId by, PlayerId target);
	Error DoChat(PlayerId from, ChatMessage message, Loudness loudness);
	Error DoVoice(PlayerId from, uint8_t channel, const Bytes& packet, Loudness loudness);
	bool MayTalk(PlayerId id);

	// client
	void ClientEvent(const NetEvent& e);
	void ClientMessage(const Bytes& data);
	bool ReadSnapshot(ByteReader& r);
	void LostHost(Error reason);
	void TryNext();
	void BecomeHost();
	void Take(ChatMessage message);
	Error Ask(const Bytes& data, Delivery delivery = Delivery::Reliable);

	std::unique_ptr<IDatagramSocket> Socket;
	SessionConfig Config;
	NetHost Net;
	uint64_t Now = 0;
	SessionState State = SessionState::Idle;
	bool Hosting = false;
	bool QuietJoin = false;
	Error LastError = Error::None;
	LocalPlayer Me;
	LobbyInfo Lobby;
	LobbySettings Settings;
	std::vector<Member> Members;
	std::deque<Event> Events;

	std::map<ConnectionId, std::unique_ptr<Peer>> Peers;
	std::map<PlayerId, Reserve> Reserves;
	std::map<PlayerId, Presence> Presences;
	std::map<PlayerId, std::set<PlayerId>> Votes;
	std::map<PlayerId, TokenBucket> Talk;
	std::set<PlayerId> BannedIds;
	std::set<uint64_t> BannedAddresses;
	uint32_t NextSlot = 1;
	bool Dirty = false;
	uint64_t NextPing = 0;

	ConnectionId ToHost = 0;
	Address HostAddress;
	std::string Password;
	Bytes Token;
	uint64_t JoinedAt = 0;
	uint64_t LostAt = 0, NextTry = 0;
	uint32_t Tries = 0;
	bool HostGone = false;
	size_t Candidate = 0;

	std::set<PlayerId> MutedText, MutedVoice;
	std::deque<ChatMessage> History;
};
}
