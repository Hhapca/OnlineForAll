#include "ofa/session.h"

#include "ofa/bytes.h"
#include "session_internal.h"

#include <algorithm>
#include <cstdlib>

namespace ofa
{
using namespace internal;

namespace
{
enum Message : uint8_t
{
	// to the host
	MsgJoin = 1, MsgReady, MsgTeam, MsgAttribute, MsgChat, MsgVoice, MsgMute, MsgVote, MsgGame, MsgReport,
	// from the host
	MsgHello = 64, MsgWelcome, MsgSnapshot, MsgChatOut, MsgVoiceOut, MsgRefused, MsgGameOut,
};
constexpr uint32_t JoinPatienceMs = 5000;
constexpr uint32_t PingEveryMs = 2000;
constexpr size_t HistorySize = 100;
constexpr size_t ReportLines = 20;
constexpr PlayerId BotBit = uint64_t(1) << 63;

Bytes Begin(Message type) { return Bytes{ static_cast<uint8_t>(type) }; }

Bytes PasswordProof(const std::string& password, const Bytes& nonce, PlayerId id)
{
	const std::string salted = "ofa-password/" + password;
	ByteWriter message;
	message.Raw(nonce.data(), nonce.size()).U64(id);
	const Digest d = HmacSha256(Bytes(salted.begin(), salted.end()), message.Data);
	return Bytes(d.begin(), d.end());
}
bool Same(const Bytes& a, const Bytes& b)
{
	if (a.size() != b.size()) { return false; }
	uint8_t diff = 0;
	for (size_t i = 0; i < a.size(); ++i) { diff = static_cast<uint8_t>(diff | (a[i] ^ b[i])); }
	return diff == 0;
}
Bytes HashToken(const Bytes& token) { const Digest d = Sha256(token.data(), token.size()); return Bytes(d.begin(), d.begin() + 16); }
Bytes NewToken() { Bytes t(16); SecureRandom(t.data(), t.size()); return t; }

std::string MakeCode()
{
	// no 0/O, 1/I/L: a code is read aloud
	static const char Letters[] = "ABCDEFGHJKMNPQRSTUVWXYZ23456789";
	std::string code;
	while (code.size() < 6)
	{
		uint8_t b;
		SecureRandom(&b, 1);
		if (b < 248) { code += Letters[b % 31]; }
	}
	return code;
}
bool GoodAttribute(const std::string& key, const std::string& value) { return !key.empty() && key.size() <= MaxKey && value.size() <= MaxValue; }
bool GoodAttributes(const Attributes& a)
{
	return a.size() <= MaxAttributes && std::all_of(a.begin(), a.end(), [](const auto& e) { return GoodAttribute(e.first, e.second); });
}
bool GoodSettings(const LobbySettings& s)
{
	return !CleanText(s.name, 48).empty() && s.mode.size() <= 64 && s.map.size() <= 128 && s.maxPlayers >= 2 && s.maxPlayers <= MaxMembers
		&& s.teams >= 0 && s.teams <= 16 && s.password.size() <= 128 && GoodAttributes(s.attributes)
		&& (s.visibility == Visibility::Public || s.visibility == Visibility::Private);
}
bool SameMember(const Member& a, const Member& b)
{
	return a.name == b.name && a.team == b.team && a.group == b.group && a.host == b.host && a.ready == b.ready && a.connected == b.connected
		&& a.pingMs == b.pingMs && a.attributes == b.attributes;
}
}

/** Host: a connection, from its first packet; id is 0 until it has joined. */
struct Session::Peer
{
	ConnectionId connection = 0;
	PlayerId id = 0;
	uint64_t since = 0;
	Bytes nonce;
	std::set<PlayerId> mutedVoice;
	TokenBucket control{ 20, 60 }, voice{ 60, 90 }, game{ 120, 240 };
	uint32_t refused = 0;
	uint64_t refusedSince = 0;
};
/** Host: what is needed to give a place back. */
struct Session::Reserve
{
	Bytes tokenHash;
	Address address;
	uint64_t lostAt = 0;
};

PlayerId MakePlayerId(const Bytes& secret)
{
	Bytes data = secret;
	const char* salt = "ofa-player";
	data.insert(data.end(), salt, salt + 10);
	const Digest d = Sha256(data.data(), data.size());
	uint64_t id = 0;
	for (int i = 0; i < 8; ++i) { id |= uint64_t(d[static_cast<size_t>(i)]) << (8 * i); }
	id &= ~BotBit;
	return id ? id : 1;
}
Bytes MakePlayerSecret() { return NewToken(); }

Session::Session(std::unique_ptr<IDatagramSocket> socket, SessionConfig config)
	: Socket(std::move(socket)), Config(std::move(config)), Net(*Socket, Config.net)
{
	Net.OnDiscover = [this](const std::string& code, Bytes& answer)
	{
		if (!Hosting || (code.empty() ? Lobby.visibility != Visibility::Public : code != Lobby.code)) { return false; }
		answer = MakeListing(Lobby, Members, Config.net.gameVersion);
		return true;
	};
}

Session::~Session() { Leave(); }

void Session::Emit(EventType type, PlayerId player, Error error, const std::string& text)
{
	Event e;
	e.type = type;
	e.player = player;
	e.error = error;
	e.text = text;
	Events.push_back(std::move(e));
}

bool Session::PollEvent(Event& out)
{
	if (Events.empty()) { return false; }
	out = std::move(Events.front());
	Events.pop_front();
	return true;
}

void Session::Reset(SessionState next)
{
	State = next;
	Hosting = false;
	Net.SetListening(false);
	Lobby = LobbyInfo();
	Members.clear();
	Peers.clear();
	Reserves.clear();
	Presences.clear();
	Votes.clear();
	Talk.clear();
	BannedIds.clear();
	BannedAddresses.clear();
	NextSlot = 1;
	Dirty = false;
	ToHost = 0;
	HostAddress = Address();
	Token.clear();
	LostAt = 0;
	Tries = 0;
	HostGone = false;
	Candidate = 0;
	History.clear();
}

void Session::EndWith(Error error)
{
	const bool joining = State == SessionState::Joining;
	LastError = error;
	Reset(SessionState::Idle);
	if (!joining) { Emit(EventType::Left, 0, error); }
	else if (!QuietJoin) { Emit(EventType::JoinFailed, 0, error); }
}

const Member* Session::FindMember(PlayerId id) const
{
	for (const Member& m : Members) { if (m.id == id) { return &m; } }
	return nullptr;
}
Member* Session::Edit(PlayerId id) { return const_cast<Member*>(FindMember(id)); }
Session::Peer* Session::PeerOf(PlayerId id)
{
	for (auto& p : Peers) { if (p.second->id == id && id) { return p.second.get(); } }
	return nullptr;
}

uint64_t Session::GetHostTime() const { return Hosting || !ToHost ? Now : Net.GetRemoteTime(ToHost); }
NetStats Session::GetStats() const { return Net.GetStats(ToHost); }

bool Session::NameIsFree(const std::string& name) const
{
	return std::none_of(Members.begin(), Members.end(), [&](const Member& m) { return m.name == name; });
}
std::string Session::FreeName(const std::string& wanted) const
{
	std::string name = CleanText(wanted, MaxName);
	if (name.empty()) { name = "Player"; }
	if (NameIsFree(name)) { return name; }
	// two people with the same name could pass for each other
	for (int i = 2;; ++i)
	{
		const std::string next = CleanText(name, MaxName - 5) + " (" + std::to_string(i) + ")";
		if (NameIsFree(next)) { return next; }
	}
}

int Session::SmallestTeam(uint64_t group) const
{
	if (Settings.teams <= 0) { return -1; }
	std::vector<uint32_t> count(static_cast<size_t>(Settings.teams), 0);
	for (const Member& m : Members) { if (m.team >= 0 && m.team < Settings.teams) { ++count[static_cast<size_t>(m.team)]; } }
	const uint32_t most = (Settings.maxPlayers + static_cast<uint32_t>(Settings.teams) - 1) / static_cast<uint32_t>(Settings.teams);
	if (group)
	{
		for (const Member& m : Members) { if (m.group == group && m.team >= 0 && count[static_cast<size_t>(m.team)] < most) { return m.team; } }
	}
	return static_cast<int>(std::min_element(count.begin(), count.end()) - count.begin());
}

void Session::CopySettings()
{
	Settings.name = CleanText(Settings.name, 48);
	Lobby.name = Settings.name;
	Lobby.mode = Settings.mode;
	Lobby.map = Settings.map;
	Lobby.maxPlayers = Settings.maxPlayers;
	Lobby.teams = Settings.teams;
	Lobby.visibility = Settings.visibility;
	Lobby.hasPassword = !Settings.password.empty();
	Lobby.joinDuringMatch = Settings.joinDuringMatch;
	Lobby.requireReady = Settings.requireReady;
	Lobby.chooseTeam = Settings.chooseTeam;
	Lobby.allowVoteKick = Settings.allowVoteKick;
	Lobby.attributes = Settings.attributes;
}

// ---- in and out ----------------------------------------------------------------------------------------------------

Error Session::Host(const LobbySettings& settings, const LocalPlayer& me)
{
	if (State != SessionState::Idle) { return Error::InvalidState; }
	if (!GoodSettings(settings) || me.id == 0 || (me.id & BotBit) || !GoodAttributes(me.attributes)) { return Error::InvalidArgument; }
	Reset(SessionState::Active);
	Hosting = true;
	Me = me;
	Settings = settings;
	CopySettings();
	Lobby.id = SecureRandom64();
	Lobby.code = MakeCode();
	Member m;
	m.id = me.id;
	m.name = FreeName(me.name);
	m.slot = NextSlot++;
	m.host = true;
	m.group = me.group;
	m.attributes = me.attributes;
	m.team = SmallestTeam(me.group);
	Members.push_back(std::move(m));
	Net.SetListening(true);
	Emit(EventType::Joined, me.id);
	return Error::None;
}

Error Session::Join(const Address& host, const LocalPlayer& me, const std::string& password)
{
	if (State != SessionState::Idle) { return Error::InvalidState; }
	if (!host.IsValid() || me.id == 0 || (me.id & BotBit) || !GoodAttributes(me.attributes) || me.ticket.size() > MaxTicket) { return Error::InvalidArgument; }
	Reset(SessionState::Joining);
	LastError = Error::None;
	Me = me;
	Password = password;
	HostAddress = host;
	JoinedAt = 0; // counted from the next Update: a program that was idle has an old clock
	ToHost = Net.Connect(host);
	return Error::None;
}

void Session::Leave()
{
	if (State == SessionState::Idle) { return; }
	if (Hosting) { for (auto& p : Peers) { Net.Disconnect(p.first, Error::HostLeft); } }
	else if (ToHost) { Net.Disconnect(ToHost, Error::Cancelled); }
	const bool joining = State == SessionState::Joining;
	Reset(SessionState::Idle);
	LastError = joining ? Error::Cancelled : Error::None;
	if (!joining) { Emit(EventType::Left); }
}

void Session::Update(uint64_t nowMs)
{
	Now = std::max(Now, nowMs);
	Net.Update(Now);
	NetEvent e;
	while (Net.Poll(e))
	{
		if (Hosting) { HostEvent(e); }
		else { ClientEvent(e); }
	}
	if (Hosting)
	{
		std::vector<ConnectionId> silent;
		for (auto& p : Peers) { if (p.second->id == 0 && Now - p.second->since > JoinPatienceMs) { silent.push_back(p.first); } }
		for (const ConnectionId id : silent) { Net.Disconnect(id, Error::Timeout); Peers.erase(id); }
		std::vector<PlayerId> expired;
		for (const Member& m : Members)
		{
			if (!m.connected && Now - Reserves[m.id].lostAt >= Config.keepPlaceMs) { expired.push_back(m.id); }
		}
		for (const PlayerId id : expired) { RemoveMember(id); }
		if (Now >= NextPing)
		{
			NextPing = Now + PingEveryMs;
			for (auto& p : Peers)
			{
				if (Member* m = Edit(p.second->id))
				{
					const uint32_t ping = Net.GetStats(p.first).rttMs;
					const uint32_t change = ping > m->pingMs ? ping - m->pingMs : m->pingMs - ping;
					if (change > 5) { m->pingMs = ping; Dirty = true; }
				}
			}
		}
		if (Dirty) { SendSnapshots(); }
	}
	else if (State == SessionState::Joining && JoinedAt == 0) { JoinedAt = Now; }
	else if (State == SessionState::Joining && Now - JoinedAt > uint64_t(Config.net.connectTimeoutMs) + JoinPatienceMs)
	{
		if (ToHost) { Net.Disconnect(ToHost, Error::Timeout); }
		EndWith(Error::Timeout);
	}
	else if (State == SessionState::Reconnecting && !ToHost && Now >= NextTry) { TryNext(); }
	Net.Flush();
}

// ---- host ----------------------------------------------------------------------------------------------------------

void Session::HostEvent(const NetEvent& e)
{
	if (e.type == NetEvent::Type::Connected)
	{
		auto peer = std::make_unique<Peer>();
		peer->connection = e.connection;
		peer->since = Now;
		peer->nonce = NewToken();
		peer->game = TokenBucket(Config.gameMessagesPerSecond, Config.gameMessagesPerSecond * 2);
		ByteWriter w;
		w.Data = Begin(MsgHello);
		w.Raw(peer->nonce.data(), peer->nonce.size());
		Peers[e.connection] = std::move(peer);
		Net.Send(e.connection, w.Data, Delivery::Reliable);
		return;
	}
	const auto it = Peers.find(e.connection);
	if (it == Peers.end()) { return; }
	if (e.type == NetEvent::Type::Message) { HostMessage(e.connection, e.data, e.delivery); return; }

	const PlayerId id = it->second->id;
	Peers.erase(it);
	Member* m = Edit(id);
	if (!m) { return; }
	// who says goodbye has left; who falls silent may come back
	if (e.reason == Error::Cancelled || Config.keepPlaceMs == 0) { RemoveMember(id); return; }
	m->connected = false;
	m->ready = false;
	Reserves[id].lostAt = Now;
	Dirty = true;
	Emit(EventType::PlayerChanged, id);
}

void Session::RemoveMember(PlayerId id)
{
	const auto it = std::find_if(Members.begin(), Members.end(), [&](const Member& m) { return m.id == id; });
	if (it == Members.end()) { return; }
	Members.erase(it);
	Reserves.erase(id);
	Presences.erase(id);
	Talk.erase(id);
	Votes.erase(id);
	for (auto& v : Votes) { v.second.erase(id); }
	Config.chat.Forget(id);
	Dirty = true;
	Emit(EventType::PlayerLeft, id);
}

void Session::Expel(PlayerId id, Error reason)
{
	if (Peer* peer = PeerOf(id))
	{
		const ConnectionId connection = peer->connection;
		Net.Disconnect(connection, reason);
		Peers.erase(connection);
	}
	RemoveMember(id);
}

void Session::HostJoin(ConnectionId connection, ByteReader& r)
{
	Peer& peer = *Peers[connection];
	LocalPlayer who;
	who.id = r.U64();
	who.name = r.Str(256);
	who.group = r.U64();
	who.attributes = r.Attrs(MaxAttributes, MaxKey, MaxValue);
	who.ticket = r.Blob(MaxTicket);
	const Bytes proof = r.Blob(32);
	const Bytes token = r.Blob(16);
	auto refuse = [&](Error why) { Net.Disconnect(connection, why); Peers.erase(connection); };
	if (!r.Done() || who.id == 0 || (who.id & BotBit) || !GoodAttributes(who.attributes)) { refuse(Error::Protocol); return; }
	const Address from = Net.GetAddress(connection);
	if (BannedIds.count(who.id) || BannedAddresses.count(from.a)) { refuse(Error::Banned); return; }
	if (Config.verifyIdentity && !Config.verifyIdentity(who, from)) { refuse(Error::AuthFailed); return; }

	Member* m = Edit(who.id);
	const auto reserve = Reserves.find(who.id);
	const bool back = m && reserve != Reserves.end() && !token.empty() && Same(HashToken(token), reserve->second.tokenHash);
	if (m && !back) { refuse(Error::AlreadyInLobby); return; }
	if (!back)
	{
		if (!Settings.password.empty() && !Same(proof, PasswordProof(Settings.password, peer.nonce, who.id))) { refuse(Error::WrongPassword); return; }
		if (Lobby.phase == LobbyPhase::Match && !Settings.joinDuringMatch) { refuse(Error::MatchInProgress); return; }
		if (Members.size() >= Settings.maxPlayers) { refuse(Error::LobbyFull); return; }
		Member fresh;
		fresh.id = who.id;
		fresh.name = FreeName(who.name);
		fresh.slot = NextSlot++;
		fresh.group = who.group;
		fresh.attributes = who.attributes;
		fresh.team = SmallestTeam(who.group);
		Members.push_back(std::move(fresh));
	}
	else
	{
		if (Peer* old = PeerOf(who.id))
		{
			// came back before we noticed that they were gone
			const ConnectionId dead = old->connection;
			Net.Disconnect(dead, Error::ConnectionLost);
			Peers.erase(dead);
		}
		m->connected = true;
	}
	peer.id = who.id;
	peer.nonce.clear();
	const Bytes fresh = NewToken();
	Reserve& r2 = Reserves[who.id];
	r2.tokenHash = HashToken(fresh);
	r2.address = from;
	ByteWriter w;
	w.Data = Begin(MsgWelcome);
	w.Blob(fresh);
	Net.Send(connection, w.Data, Delivery::Reliable);
	Dirty = true;
	Emit(back ? EventType::PlayerChanged : EventType::PlayerJoined, who.id);
}

void Session::HostMessage(ConnectionId connection, const Bytes& data, Delivery delivery)
{
	ByteReader r(data);
	const uint8_t type = r.U8();
	Peer& peer = *Peers[connection];
	if (peer.id == 0)
	{
		if (type == MsgJoin) { HostJoin(connection, r); }
		else { Net.Disconnect(connection, Error::Protocol); Peers.erase(connection); }
		return;
	}
	const PlayerId id = peer.id;
	bool allowed;
	if (type == MsgVoice) { allowed = peer.voice.Take(Now); }
	else if (type == MsgGame) { allowed = peer.game.Take(Now); }
	else { allowed = delivery == Delivery::Reliable && peer.control.Take(Now); }
	if (!allowed)
	{
		if (Now - peer.refusedSince > 10000) { peer.refusedSince = Now; peer.refused = 0; }
		++peer.refused;
		if (peer.refused == 100) { Emit(EventType::Suspicious, id, Error::Flood); }
		if (peer.refused >= 1000) { Expel(id, Error::Flood); }
		return;
	}
	if (type == MsgVoice)
	{
		const uint8_t channel = r.U8();
		const uint8_t loudness = r.U8();
		const Bytes packet = r.Blob(MaxVoiceBytes);
		if (r.Done() && loudness <= 2) { DoVoice(id, channel, packet, static_cast<Loudness>(loudness)); return; }
	}
	else if (type == MsgGame)
	{
		Event e;
		e.type = EventType::GameMessage;
		e.player = id;
		e.channel = r.U8();
		e.data = r.Blob(Config.net.maxMessageBytes);
		if (r.Done()) { Events.push_back(std::move(e)); return; }
	}
	else
	{
		HostControl(peer, type, r);
		if (r.Done()) { return; }
	}
	Expel(id, Error::Protocol);
}

void Session::HostControl(Peer& peer, uint8_t type, ByteReader& r)
{
	const PlayerId id = peer.id;
	const ConnectionId connection = peer.connection;
	Error result = Error::None;
	switch (type)
	{
	case MsgReady: { const bool ready = r.Bool(); if (r.Done()) { result = DoReady(id, ready); } break; }
	case MsgTeam: { const int team = static_cast<int>(r.U8()) - 1; if (r.Done()) { result = DoTeam(id, team, false); } break; }
	case MsgAttribute:
	{
		const std::string key = r.Str(MaxKey), value = r.Str(MaxValue);
		if (r.Done()) { result = DoAttribute(id, key, value); }
		break;
	}
	case MsgChat:
	{
		ChatMessage m;
		const uint8_t kind = r.U8();
		m.channel = r.U8();
		const uint8_t loudness = r.U8();
		m.to = r.U64();
		m.text = r.Str(4096);
		m.quickId = r.U16();
		m.quickValue = r.U32();
		if (kind > 1 || loudness > 2) { r.Fail(); }
		m.kind = static_cast<MessageKind>(kind);
		if (r.Done()) { result = DoChat(id, std::move(m), static_cast<Loudness>(loudness)); }
		break;
	}
	case MsgMute:
	{
		const PlayerId who = r.U64();
		const bool mute = r.Bool();
		if (!r.Done()) { break; }
		if (mute && peer.mutedVoice.size() < 256) { peer.mutedVoice.insert(who); }
		else if (!mute) { peer.mutedVoice.erase(who); }
		break;
	}
	case MsgVote: { const PlayerId target = r.U64(); if (r.Done()) { result = DoVote(id, target); } break; }
	case MsgReport:
	{
		Event e;
		e.type = EventType::Reported;
		e.player = r.U64();
		e.other = id;
		e.text = CleanText(r.Str(8192), 2000);
		if (r.Done() && FindMember(e.player)) { Events.push_back(std::move(e)); }
		break;
	}
	default: r.Fail(); break;
	}
	if (r.Done() && result != Error::None && Peers.count(connection))
	{
		ByteWriter w;
		w.Data = Begin(MsgRefused);
		w.U8(static_cast<uint8_t>(result));
		Net.Send(connection, w.Data, Delivery::Reliable);
	}
}

Error Session::DoReady(PlayerId id, bool ready)
{
	Member* m = Edit(id);
	if (Lobby.phase != LobbyPhase::Lobby) { return Error::MatchInProgress; }
	if (m->ready != ready) { m->ready = ready; Dirty = true; Emit(EventType::PlayerChanged, id); }
	return Error::None;
}

Error Session::DoTeam(PlayerId id, int team, bool byHost)
{
	Member* m = Edit(id);
	if (!m) { return Error::NotFound; }
	if (team < 0 || team >= Settings.teams) { return Error::InvalidArgument; }
	if (m->team == team) { return Error::None; }
	if (!byHost)
	{
		if (!Settings.chooseTeam || Lobby.phase != LobbyPhase::Lobby) { return Error::NotAllowed; }
		const uint32_t most = (Settings.maxPlayers + static_cast<uint32_t>(Settings.teams) - 1) / static_cast<uint32_t>(Settings.teams);
		const auto there = std::count_if(Members.begin(), Members.end(), [&](const Member& o) { return o.team == team; });
		if (static_cast<uint32_t>(there) >= most) { return Error::LobbyFull; }
	}
	m->team = team;
	m->ready = false;
	Dirty = true;
	Emit(EventType::PlayerChanged, id);
	return Error::None;
}

Error Session::DoAttribute(PlayerId id, const std::string& key, const std::string& value)
{
	if (!GoodAttribute(key, value)) { return Error::InvalidArgument; }
	Member* m = Edit(id);
	const auto it = m->attributes.find(key);
	if (value.empty())
	{
		if (it == m->attributes.end()) { return Error::None; }
		m->attributes.erase(it);
	}
	else
	{
		if (it == m->attributes.end() && m->attributes.size() >= MaxAttributes) { return Error::InvalidArgument; }
		if (it != m->attributes.end() && it->second == value) { return Error::None; }
		m->attributes[key] = value;
	}
	Dirty = true;
	Emit(EventType::PlayerChanged, id);
	return Error::None;
}

Error Session::DoVote(PlayerId by, PlayerId target)
{
	const Member* m = FindMember(target);
	if (!Settings.allowVoteKick) { return Error::NotAllowed; }
	if (!m || m->bot) { return Error::NotFound; }
	if (m->host || by == target) { return Error::NotAllowed; }
	auto& votes = Votes[target];
	votes.insert(by);
	size_t voters = 0;
	for (const Member& o : Members) { voters += !o.bot && o.connected && o.id != target; }
	if (voters >= 2 && votes.size() * 2 > voters) { Expel(target, Error::Kicked); }
	return Error::None;
}

ChatPerson Session::Person(const Member& m) const
{
	ChatPerson p;
	p.id = m.id;
	p.team = m.team;
	p.group = m.group;
	const auto it = Presences.find(m.id);
	if (it != Presences.end()) { p.presence = it->second; }
	return p;
}

bool Session::MayTalk(PlayerId id)
{
	return Talk.try_emplace(id, Config.chatPerSecond, Config.chatBurst).first->second.Take(Now);
}

Error Session::DoChat(PlayerId from, ChatMessage message, Loudness loudness)
{
	const Member* sender = FindMember(from);
	const ChatChannel* channel = Config.chat.Find(message.channel);
	if (!sender || !channel || !channel->text) { return Error::NotAllowed; }
	if (!MayTalk(from)) { return Error::RateLimited; }
	if (message.kind == MessageKind::Text)
	{
		message.text = CleanText(message.text, Config.maxChatCharacters);
		if (Config.textFilter && !message.text.empty())
		{
			if (!Config.textFilter(from, message.text)) { return Error::Rejected; }
			message.text = CleanText(message.text, Config.maxChatCharacters);
		}
		if (message.text.empty()) { return Error::InvalidArgument; }
	}
	else { message.text.clear(); }
	const bool isPrivate = channel->scope == ChatScope::Private;
	if (isPrivate && (message.to == from || !FindMember(message.to) || FindMember(message.to)->bot)) { return Error::NotFound; }
	if (!isPrivate) { message.to = 0; }
	message.from = from;
	message.fromName = sender->name;
	message.timeMs = Now;
	const ChatPerson speaker = Person(*sender);
	const std::vector<Member> everybody = Members; // sending may close a connection
	for (const Member& m : everybody)
	{
		if (m.bot || !m.connected) { continue; }
		// who wrote it sees their own line
		const double volume = m.id == from ? 1 : Config.chat.Volume(speaker, Person(m), *channel, loudness, false, message.to);
		if (!(volume > 0)) { continue; }
		message.volume = static_cast<float>(volume);
		if (m.id == Me.id) { Take(message); continue; }
		const Peer* peer = PeerOf(m.id);
		if (!peer) { continue; }
		ByteWriter w;
		w.Data = Begin(MsgChatOut);
		w.U8(static_cast<uint8_t>(message.kind)).U8(message.channel).U64(from).Str(message.fromName).U64(message.to).Str(message.text);
		w.U16(message.quickId).U32(message.quickValue).F32(message.volume).U64(message.timeMs);
		Net.Send(peer->connection, w.Data, Delivery::Reliable);
	}
	return Error::None;
}

Error Session::DoVoice(PlayerId from, uint8_t channelId, const Bytes& packet, Loudness loudness)
{
	const Member* sender = FindMember(from);
	const ChatChannel* channel = Config.chat.Find(channelId);
	if (!sender || !channel || !channel->voice || packet.empty()) { return Error::NotAllowed; }
	const ChatPerson speaker = Person(*sender);
	for (const Member& m : Members)
	{
		if (m.bot || !m.connected || m.id == from) { continue; }
		const Peer* peer = m.id == Me.id ? nullptr : PeerOf(m.id);
		if (m.id == Me.id ? MutedVoice.count(from) != 0 : (!peer || peer->mutedVoice.count(from))) { continue; }
		const double volume = Config.chat.VoiceVolume(Now, speaker, Person(m), *channel, loudness);
		if (!(volume > 0)) { continue; }
		if (!peer)
		{
			Event e;
			e.type = EventType::Voice;
			e.player = from;
			e.channel = channelId;
			e.volume = static_cast<float>(volume);
			e.data = packet;
			Events.push_back(std::move(e));
			continue;
		}
		ByteWriter w;
		w.Data = Begin(MsgVoiceOut);
		w.U64(from).U8(channelId).F32(static_cast<float>(volume)).Blob(packet);
		Net.Send(peer->connection, w.Data, Delivery::Unreliable);
	}
	return Error::None;
}

Bytes Session::MakeSnapshot() const
{
	ByteWriter w;
	w.Data = Begin(MsgSnapshot);
	w.U64(Lobby.id).Str(Lobby.code).Str(Lobby.name).Str(Lobby.mode).Str(Lobby.map).U8(static_cast<uint8_t>(Lobby.maxPlayers)).U8(static_cast<uint8_t>(Lobby.teams));
	w.U8(static_cast<uint8_t>(Lobby.visibility)).Bool(Lobby.hasPassword).Bool(Lobby.joinDuringMatch).Bool(Lobby.requireReady).Bool(Lobby.chooseTeam).Bool(Lobby.allowVoteKick);
	w.U8(static_cast<uint8_t>(Lobby.phase)).Str(Lobby.matchData).Attrs(Lobby.attributes);
	w.U8(static_cast<uint8_t>(Members.size()));
	for (const Member& m : Members)
	{
		w.U64(m.id).Str(m.name).U32(m.slot).U8(static_cast<uint8_t>(m.team + 1)).U64(m.group);
		w.U8(static_cast<uint8_t>((m.host ? 1 : 0) | (m.bot ? 2 : 0) | (m.ready ? 4 : 0) | (m.connected ? 8 : 0)));
		w.U16(static_cast<uint16_t>(std::min<uint32_t>(m.pingMs, 0xFFFF))).Attrs(m.attributes);
		const auto reserve = Reserves.find(m.id);
		const bool share = Config.hostMigration && reserve != Reserves.end();
		w.Bool(share);
		if (share) { w.U64(reserve->second.address.a).U64(reserve->second.address.b).Raw(reserve->second.tokenHash.data(), 16); }
	}
	return w.Data;
}

void Session::SendSnapshots()
{
	Dirty = false;
	const Bytes snapshot = MakeSnapshot();
	for (auto& p : Peers) { if (p.second->id) { Net.Send(p.first, snapshot, Delivery::Reliable); } }
}

// ---- what the player asks ------------------------------------------------------------------------------------------

Error Session::Ask(const Bytes& data, Delivery delivery)
{
	if (State != SessionState::Active) { return Error::InvalidState; }
	return Net.Send(ToHost, data, delivery) ? Error::None : Error::SendFailed;
}

Error Session::SetReady(bool ready)
{
	if (Hosting) { return DoReady(Me.id, ready); }
	ByteWriter w;
	w.Data = Begin(MsgReady);
	return Ask(w.Bool(ready).Data);
}
Error Session::SetTeam(int team)
{
	if (Hosting) { return DoTeam(Me.id, team, true); }
	if (team < 0 || team > 200) { return Error::InvalidArgument; }
	ByteWriter w;
	w.Data = Begin(MsgTeam);
	return Ask(w.U8(static_cast<uint8_t>(team + 1)).Data);
}
Error Session::SetAttribute(const std::string& key, const std::string& value)
{
	if (!GoodAttribute(key, value)) { return Error::InvalidArgument; }
	if (Hosting) { return DoAttribute(Me.id, key, value); }
	ByteWriter w;
	w.Data = Begin(MsgAttribute);
	return Ask(w.Str(key).Str(value).Data);
}
Error Session::VoteKick(PlayerId id)
{
	if (Hosting) { return DoVote(Me.id, id); }
	ByteWriter w;
	w.Data = Begin(MsgVote);
	return Ask(w.U64(id).Data);
}

Error Session::ChangeSettings(const LobbySettings& settings)
{
	if (!Hosting) { return Error::NotHost; }
	if (!GoodSettings(settings)) { return Error::InvalidArgument; }
	Settings = settings;
	CopySettings();
	for (Member& m : Members)
	{
		if (Settings.teams == 0) { m.team = -1; }
		else if (m.team < 0 || m.team >= Settings.teams) { m.team = -1; m.team = SmallestTeam(m.group); }
	}
	Dirty = true;
	Emit(EventType::LobbyChanged);
	return Error::None;
}
Error Session::MovePlayer(PlayerId id, int team) { return Hosting ? DoTeam(id, team, true) : Error::NotHost; }
Error Session::Balance(const std::string& skillAttribute)
{
	if (!Hosting) { return Error::NotHost; }
	if (Settings.teams < 1) { return Error::InvalidState; }
	std::vector<TeamCandidate> players;
	for (const Member& m : Members)
	{
		TeamCandidate c{ m.id, m.group, 0 };
		const auto it = m.attributes.find(skillAttribute);
		if (it != m.attributes.end())
		{
			const double skill = std::strtod(it->second.c_str(), nullptr);
			c.skill = std::isfinite(skill) ? skill : 0;
		}
		players.push_back(c);
	}
	for (const auto& t : BalanceTeams(players, Settings.teams))
	{
		Member* m = Edit(t.first);
		if (m->team != t.second) { m->team = t.second; Dirty = true; Emit(EventType::PlayerChanged, m->id); }
	}
	return Error::None;
}
Error Session::Kick(PlayerId id)
{
	if (!Hosting) { return Error::NotHost; }
	if (id == Me.id) { return Error::InvalidArgument; }
	if (!FindMember(id)) { return Error::NotFound; }
	Expel(id, Error::Kicked);
	return Error::None;
}
Error Session::Ban(PlayerId id)
{
	if (!Hosting) { return Error::NotHost; }
	const Member* m = FindMember(id);
	if (!m || m->bot) { return Error::NotFound; }
	if (id == Me.id) { return Error::InvalidArgument; }
	BannedIds.insert(id);
	// the id alone can be changed; but people of the same house share the address, so those already in are left alone
	const auto it = Reserves.find(id);
	if (it != Reserves.end()) { BannedAddresses.insert(it->second.address.a); }
	Expel(id, Error::Banned);
	return Error::None;
}
Error Session::AddBot(const std::string& name, int team, PlayerId* outId)
{
	if (!Hosting) { return Error::NotHost; }
	if (Members.size() >= Settings.maxPlayers) { return Error::LobbyFull; }
	if (team >= Settings.teams) { return Error::InvalidArgument; }
	Member m;
	do { m.id = SecureRandom64() | BotBit; } while (FindMember(m.id));
	m.name = FreeName(name);
	m.slot = NextSlot++;
	m.bot = true;
	m.ready = true;
	m.team = team >= 0 ? team : SmallestTeam(0);
	const PlayerId id = m.id;
	Members.push_back(std::move(m));
	Dirty = true;
	Emit(EventType::PlayerJoined, id);
	if (outId) { *outId = id; }
	return Error::None;
}
Error Session::RemoveBot(PlayerId id)
{
	if (!Hosting) { return Error::NotHost; }
	const Member* m = FindMember(id);
	if (!m || !m->bot) { return Error::NotFound; }
	RemoveMember(id);
	return Error::None;
}
Error Session::StartMatch(const std::string& matchData)
{
	if (!Hosting) { return Error::NotHost; }
	if (Lobby.phase == LobbyPhase::Match) { return Error::MatchInProgress; }
	if (matchData.size() > MaxMatchData) { return Error::InvalidArgument; }
	if (Settings.requireReady)
	{
		for (const Member& m : Members) { if (!m.host && !m.bot && !m.ready) { return Error::NotReady; } }
	}
	Lobby.phase = LobbyPhase::Match;
	Lobby.matchData = matchData;
	Dirty = true;
	Emit(EventType::MatchStarted, 0, Error::None, matchData);
	return Error::None;
}
Error Session::EndMatch()
{
	if (!Hosting) { return Error::NotHost; }
	if (Lobby.phase != LobbyPhase::Match) { return Error::InvalidState; }
	Lobby.phase = LobbyPhase::Lobby;
	Lobby.matchData.clear();
	Presences.clear();
	for (Member& m : Members) { if (!m.bot) { m.ready = false; } }
	Dirty = true;
	Emit(EventType::MatchEnded);
	return Error::None;
}

// ---- chat ----------------------------------------------------------------------------------------------------------

Error Session::SendChat(uint8_t channel, const std::string& text, PlayerId to, Loudness loudness)
{
	if (State != SessionState::Active) { return Error::InvalidState; }
	ChatMessage m;
	m.channel = channel;
	m.to = to;
	m.text = CleanText(text, Config.maxChatCharacters);
	if (m.text.empty()) { return Error::InvalidArgument; }
	if (Hosting) { return DoChat(Me.id, std::move(m), loudness); }
	ByteWriter w;
	w.Data = Begin(MsgChat);
	return Ask(w.U8(0).U8(channel).U8(static_cast<uint8_t>(loudness)).U64(to).Str(m.text).U16(0).U32(0).Data);
}

Error Session::SendQuick(uint8_t channel, uint16_t quickId, uint32_t value, PlayerId to, Loudness loudness)
{
	if (State != SessionState::Active) { return Error::InvalidState; }
	if (Hosting)
	{
		ChatMessage m;
		m.kind = MessageKind::Quick;
		m.channel = channel;
		m.to = to;
		m.quickId = quickId;
		m.quickValue = value;
		return DoChat(Me.id, std::move(m), loudness);
	}
	ByteWriter w;
	w.Data = Begin(MsgChat);
	return Ask(w.U8(1).U8(channel).U8(static_cast<uint8_t>(loudness)).U64(to).Str("").U16(quickId).U32(value).Data);
}

Error Session::SendChatLine(const std::string& line, uint8_t channel, Loudness loudness)
{
	std::string name, rest;
	if (!ParseCommand(line, name, rest))
	{
		return SendChat(channel, line.compare(0, 2, "//") == 0 ? line.substr(1) : line, 0, loudness);
	}
	for (const ChatChannel& c : Config.chat.channels)
	{
		if (c.alias != name) { continue; }
		if (c.scope != ChatScope::Private) { return SendChat(c.id, rest, 0, loudness); }
		// names may contain spaces: the longest one that fits
		const Member* to = nullptr;
		for (const Member& m : Members)
		{
			const bool fits = rest.size() > m.name.size() && rest.compare(0, m.name.size(), m.name) == 0 && rest[m.name.size()] == ' ';
			if (fits && (!to || m.name.size() > to->name.size())) { to = &m; }
		}
		return to ? SendChat(c.id, rest.substr(to->name.size() + 1), to->id, loudness) : Error::NotFound;
	}
	return OnCommand && OnCommand(name, rest) ? Error::None : Error::NotFound;
}

Error Session::SendVoice(uint8_t channel, const Bytes& packet, Loudness loudness)
{
	if (State != SessionState::Active) { return Error::InvalidState; }
	if (packet.empty() || packet.size() > MaxVoiceBytes) { return Error::InvalidArgument; }
	if (Hosting) { return DoVoice(Me.id, channel, packet, loudness); }
	ByteWriter w;
	w.Data = Begin(MsgVoice);
	return Ask(w.U8(channel).U8(static_cast<uint8_t>(loudness)).Blob(packet).Data, Delivery::Unreliable);
}

void Session::Mute(PlayerId id, bool text, bool voice)
{
	if (text) { MutedText.insert(id); }
	else { MutedText.erase(id); }
	const bool before = IsVoiceMuted(id);
	if (voice) { MutedVoice.insert(id); }
	else { MutedVoice.erase(id); }
	if (before != voice && !Hosting && State == SessionState::Active)
	{
		ByteWriter w;
		w.Data = Begin(MsgMute);
		Ask(w.U64(id).Bool(voice).Data);
	}
}

Error Session::Report(PlayerId id, const std::string& reason)
{
	if (State != SessionState::Active) { return Error::InvalidState; }
	if (id == Me.id || !FindMember(id)) { return Error::NotFound; }
	std::vector<std::string> lines;
	for (auto it = History.rbegin(); it != History.rend() && lines.size() < ReportLines; ++it)
	{
		if (it->from == id && it->kind == MessageKind::Text) { lines.push_back(it->text); }
	}
	std::string text = CleanText(reason, 200);
	for (auto it = lines.rbegin(); it != lines.rend(); ++it) { if (text.size() + it->size() < 7000) { text += " | " + *it; } }
	if (Hosting)
	{
		Event e;
		e.type = EventType::Reported;
		e.player = id;
		e.other = Me.id;
		e.text = CleanText(text, 2000);
		Events.push_back(std::move(e));
		return Error::None;
	}
	ByteWriter w;
	w.Data = Begin(MsgReport);
	return Ask(w.U64(id).Str(text).Data);
}

void Session::SetPresence(PlayerId id, const Presence& presence)
{
	if (Hosting && FindMember(id) && presence.position.IsFinite() && presence.ear.IsFinite()) { Presences[id] = presence; }
}

void Session::Take(ChatMessage message)
{
	if (MutedText.count(message.from)) { return; }
	History.push_back(message);
	if (History.size() > HistorySize) { History.pop_front(); }
	Event e;
	e.type = EventType::Chat;
	e.player = message.from;
	e.channel = message.channel;
	e.volume = message.volume;
	e.chat = std::move(message);
	Events.push_back(std::move(e));
}

// ---- messages of the game ------------------------------------------------------------------------------------------

Error Session::SendToHost(uint8_t channel, const Bytes& data, Delivery delivery)
{
	if (State != SessionState::Active) { return Error::InvalidState; }
	if (data.size() + 16 > (delivery == Delivery::Reliable ? size_t(Config.net.maxMessageBytes) : NetHost::MaxUnreliable)) { return Error::InvalidArgument; }
	if (Hosting)
	{
		Event e;
		e.type = EventType::GameMessage;
		e.player = Me.id;
		e.channel = channel;
		e.data = data;
		Events.push_back(std::move(e));
		return Error::None;
	}
	ByteWriter w;
	w.Data = Begin(MsgGame);
	return Ask(w.U8(channel).Blob(data).Data, delivery);
}

Error Session::SendTo(PlayerId id, uint8_t channel, const Bytes& data, Delivery delivery)
{
	if (!Hosting) { return Error::NotHost; }
	if (id == Me.id) { return SendToHost(channel, data, delivery); }
	if (data.size() + 16 > (delivery == Delivery::Reliable ? size_t(Config.net.maxMessageBytes) : NetHost::MaxUnreliable)) { return Error::InvalidArgument; }
	const Peer* peer = PeerOf(id);
	if (!peer) { return Error::NotFound; }
	ByteWriter w;
	w.Data = Begin(MsgGameOut);
	w.U8(channel).Blob(data);
	return Net.Send(peer->connection, w.Data, delivery) ? Error::None : Error::SendFailed;
}

Error Session::SendToAll(uint8_t channel, const Bytes& data, Delivery delivery)
{
	if (!Hosting) { return Error::NotHost; }
	std::vector<PlayerId> ids;
	for (const auto& p : Peers) { if (p.second->id) { ids.push_back(p.second->id); } }
	Error result = Error::None;
	for (const PlayerId id : ids)
	{
		const Error one = SendTo(id, channel, data, delivery);
		if (one != Error::None) { result = one; }
	}
	return result;
}

// ---- client --------------------------------------------------------------------------------------------------------

void Session::ClientEvent(const NetEvent& e)
{
	if (e.connection != ToHost || !ToHost) { return; }
	if (e.type == NetEvent::Type::Message) { ClientMessage(e.data); return; }
	if (e.type == NetEvent::Type::Disconnected) { ToHost = 0; LostHost(e.reason); }
}

void Session::ClientMessage(const Bytes& data)
{
	ByteReader r(data);
	const uint8_t type = r.U8();
	const bool in = State == SessionState::Active;
	bool good = false;
	switch (type)
	{
	case MsgHello:
	{
		Bytes nonce(16);
		r.Raw(nonce.data(), nonce.size());
		good = r.Done() && !in;
		if (!good) { break; }
		ByteWriter w;
		w.Data = Begin(MsgJoin);
		w.U64(Me.id).Str(CleanText(Me.name, MaxName)).U64(Me.group).Attrs(Me.attributes).Blob(Me.ticket).Blob(PasswordProof(Password, nonce, Me.id)).Blob(Token);
		Net.Send(ToHost, w.Data, Delivery::Reliable);
		break;
	}
	case MsgWelcome:
	{
		const Bytes token = r.Blob(16);
		good = r.Done() && token.size() == 16;
		if (good) { Token = token; }
		break;
	}
	case MsgSnapshot: good = !Token.empty() && ReadSnapshot(r); break;
	case MsgChatOut:
	{
		ChatMessage m;
		m.kind = r.U8() == 0 ? MessageKind::Text : MessageKind::Quick;
		m.channel = r.U8();
		m.from = r.U64();
		m.fromName = r.Str(256);
		m.to = r.U64();
		m.text = r.Str(4096);
		m.quickId = r.U16();
		m.quickValue = r.U32();
		m.volume = r.F32();
		m.timeMs = r.U64();
		good = r.Done();
		if (good && in)
		{
			// the host may be somebody's modified program: nothing it sends is shown as it is
			m.text = CleanText(m.text, 1000);
			m.fromName = CleanText(m.fromName, MaxName);
			Take(std::move(m));
		}
		break;
	}
	case MsgVoiceOut:
	{
		Event e;
		e.type = EventType::Voice;
		e.player = r.U64();
		e.channel = r.U8();
		e.volume = r.F32();
		e.data = r.Blob(MaxVoiceBytes);
		good = r.Done();
		if (good && in && !MutedVoice.count(e.player) && e.volume > 0 && e.volume <= 1) { Events.push_back(std::move(e)); }
		break;
	}
	case MsgRefused:
	{
		const Error error = static_cast<Error>(r.U8());
		good = r.Done();
		if (good && in) { Emit(EventType::Refused, 0, error); }
		break;
	}
	case MsgGameOut:
	{
		Event e;
		e.type = EventType::GameMessage;
		e.channel = r.U8();
		e.data = r.Blob(Config.net.maxMessageBytes);
		good = r.Done();
		if (good && in)
		{
			for (const Member& m : Members) { if (m.host) { e.player = m.id; } }
			Events.push_back(std::move(e));
		}
		break;
	}
	default: break;
	}
	if (!good && ToHost)
	{
		Net.Disconnect(ToHost, Error::Protocol);
		ToHost = 0;
		EndWith(Error::Protocol);
	}
}

bool Session::ReadSnapshot(ByteReader& r)
{
	LobbyInfo lobby;
	lobby.id = r.U64();
	lobby.code = r.Str(16);
	lobby.name = CleanText(r.Str(256), 48);
	lobby.mode = r.Str(64);
	lobby.map = r.Str(128);
	lobby.maxPlayers = r.U8();
	lobby.teams = r.U8();
	lobby.visibility = r.U8() == 0 ? Visibility::Public : Visibility::Private;
	lobby.hasPassword = r.Bool();
	lobby.joinDuringMatch = r.Bool();
	lobby.requireReady = r.Bool();
	lobby.chooseTeam = r.Bool();
	lobby.allowVoteKick = r.Bool();
	lobby.phase = r.U8() == 0 ? LobbyPhase::Lobby : LobbyPhase::Match;
	lobby.matchData = r.Str(MaxMatchData);
	lobby.attributes = r.Attrs(MaxAttributes, MaxKey, MaxValue);
	const size_t count = r.U8();
	if (count == 0 || count > MaxMembers) { r.Fail(); }
	std::vector<Member> members;
	std::map<PlayerId, Reserve> reserves;
	bool meIn = false;
	for (size_t i = 0; i < count && r.Ok(); ++i)
	{
		Member m;
		m.id = r.U64();
		m.name = CleanText(r.Str(256), MaxName);
		m.slot = r.U32();
		m.team = static_cast<int32_t>(r.U8()) - 1;
		m.group = r.U64();
		const uint8_t flags = r.U8();
		m.host = flags & 1;
		m.bot = flags & 2;
		m.ready = flags & 4;
		m.connected = flags & 8;
		m.pingMs = r.U16();
		m.attributes = r.Attrs(MaxAttributes, MaxKey, MaxValue);
		if (r.Bool())
		{
			Reserve reserve;
			reserve.address.a = r.U64();
			reserve.address.b = r.U64();
			reserve.tokenHash.resize(16);
			r.Raw(reserve.tokenHash.data(), 16);
			reserves[m.id] = reserve;
		}
		meIn |= m.id == Me.id;
		members.push_back(std::move(m));
	}
	if (!r.Done() || !meIn) { return false; }

	const std::vector<Member> before = std::move(Members);
	const LobbyInfo old = Lobby;
	Members = std::move(members);
	Lobby = std::move(lobby);
	Reserves = std::move(reserves);
	Tries = 0;
	LostAt = 0;
	HostGone = false;
	Candidate = 0;
	if (State != SessionState::Active)
	{
		const bool first = State == SessionState::Joining;
		State = SessionState::Active;
		Emit(first ? EventType::Joined : EventType::Reconnected, Me.id);
		for (const PlayerId id : MutedVoice)
		{
			ByteWriter w;
			w.Data = Begin(MsgMute);
			Ask(w.U64(id).Bool(true).Data);
		}
		if (first)
		{
			if (Lobby.phase == LobbyPhase::Match) { Emit(EventType::MatchStarted, 0, Error::None, Lobby.matchData); }
			return true;
		}
	}
	auto find = [](const std::vector<Member>& list, PlayerId id) -> const Member*
	{
		for (const Member& m : list) { if (m.id == id) { return &m; } }
		return nullptr;
	};
	for (const Member& m : before) { if (!find(Members, m.id)) { Emit(EventType::PlayerLeft, m.id); } }
	for (const Member& m : Members)
	{
		const Member* was = find(before, m.id);
		if (!was) { Emit(EventType::PlayerJoined, m.id); continue; }
		if (m.host && !was->host) { Emit(EventType::HostChanged, m.id); }
		if (!SameMember(*was, m)) { Emit(EventType::PlayerChanged, m.id); }
	}
	if (old.name != Lobby.name || old.mode != Lobby.mode || old.map != Lobby.map || old.maxPlayers != Lobby.maxPlayers || old.teams != Lobby.teams
		|| old.visibility != Lobby.visibility || old.hasPassword != Lobby.hasPassword || old.joinDuringMatch != Lobby.joinDuringMatch || old.requireReady != Lobby.requireReady
		|| old.chooseTeam != Lobby.chooseTeam || old.allowVoteKick != Lobby.allowVoteKick || old.attributes != Lobby.attributes)
	{
		Emit(EventType::LobbyChanged);
	}
	if (old.phase != Lobby.phase)
	{
		if (Lobby.phase == LobbyPhase::Match) { Emit(EventType::MatchStarted, 0, Error::None, Lobby.matchData); }
		else { Emit(EventType::MatchEnded); }
	}
	return true;
}

void Session::LostHost(Error reason)
{
	if (State == SessionState::Joining) { EndWith(reason); return; }
	const bool mayReturn = reason == Error::ConnectionLost || reason == Error::Timeout;
	const bool migrate = Config.hostMigration && (reason == Error::HostLeft || mayReturn || State == SessionState::Reconnecting);
	if (State == SessionState::Active)
	{
		if (!migrate && (!mayReturn || Config.keepPlaceMs == 0)) { EndWith(reason); return; }
		State = SessionState::Reconnecting;
		LostAt = Now;
		Tries = 0;
		HostGone = reason == Error::HostLeft;
		Candidate = 0;
		Emit(EventType::Reconnecting, 0, reason);
	}
	else if (!mayReturn && !migrate) { EndWith(reason); return; } // refused: the place is gone
	else if (HostGone && reason == Error::AlreadyInLobby) { EndWith(reason); return; }
	++Tries;
	NextTry = Now + std::min<uint64_t>(4000, 250u << std::min(Tries, 4u));
}

void Session::TryNext()
{
	const uint64_t limit = Config.hostMigration ? std::max<uint64_t>(Config.keepPlaceMs, 20000) : Config.keepPlaceMs;
	if (Now - LostAt >= limit) { EndWith(Error::ConnectionLost); return; }
	// the old host gets a few seconds before anybody takes its place
	if (Config.hostMigration && (HostGone || Now - LostAt > 6000))
	{
		HostGone = true;
		std::vector<const Member*> heirs;
		for (const Member& m : Members) { if (!m.host && !m.bot && m.connected && (m.id == Me.id || Reserves.count(m.id))) { heirs.push_back(&m); } }
		std::sort(heirs.begin(), heirs.end(), [](const Member* a, const Member* b) { return a->slot < b->slot; });
		if (heirs.empty()) { EndWith(Error::HostLeft); return; }
		// two tries for each, then the next one in line
		const Member* heir = heirs[(Candidate / 2) % heirs.size()];
		if (heir->id == Me.id) { BecomeHost(); return; }
		++Candidate;
		HostAddress = Reserves[heir->id].address;
	}
	ToHost = Net.Connect(HostAddress);
}

void Session::BecomeHost()
{
	PlayerId old = 0;
	for (Member& m : Members)
	{
		if (m.host) { old = m.id; }
		m.host = m.id == Me.id;
		if (m.id != Me.id && !m.bot && m.connected)
		{
			m.connected = false;
			Reserves[m.id].lostAt = Now;
		}
		NextSlot = std::max(NextSlot, m.slot + 1);
	}
	Hosting = true;
	State = SessionState::Active;
	HostAddress = Address();
	LostAt = 0;
	HostGone = false;
	Settings.name = Lobby.name;
	Settings.mode = Lobby.mode;
	Settings.map = Lobby.map;
	Settings.maxPlayers = Lobby.maxPlayers;
	Settings.teams = Lobby.teams;
	Settings.visibility = Lobby.visibility;
	Settings.password = Lobby.hasPassword ? Password : std::string();
	Settings.joinDuringMatch = Lobby.joinDuringMatch;
	Settings.requireReady = Lobby.requireReady;
	Settings.chooseTeam = Lobby.chooseTeam;
	Settings.allowVoteKick = Lobby.allowVoteKick;
	Settings.attributes = Lobby.attributes;
	Net.SetListening(true);
	Emit(EventType::HostChanged, Me.id);
	Emit(EventType::Reconnected, Me.id);
	RemoveMember(old);
	// the match lived on the old host
	if (Lobby.phase == LobbyPhase::Match) { EndMatch(); }
	Dirty = true;
}
}
