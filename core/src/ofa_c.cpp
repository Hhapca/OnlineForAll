#include "ofa/ofa_c.h"

#include "ofa/directory.h"

#include <cstring>

using namespace ofa;

struct ofa_session
{
	std::unique_ptr<Session> session;
	std::unique_ptr<LanDirectory> directory;
	std::string name, address;
	Event event;
	uint64_t now = 0;
};

namespace
{
std::string Text(const char* s) { return s ? std::string(s) : std::string(); }
ofa_error Code(Error e) { return static_cast<ofa_error>(e); }
constexpr ofa_error Bad = static_cast<ofa_error>(Error::InvalidArgument);
bool GoodLoudness(int32_t v) { return v >= 0 && v <= 2; }
}

extern "C" {

const char* ofa_version(void) { return OFA_VERSION_STRING; }
const char* ofa_error_name(ofa_error error) { return error < 0 || error > 255 ? "Unknown" : ToString(static_cast<Error>(error)); }
void ofa_make_secret(uint8_t out[16]) { if (out) { SecureRandom(out, 16); } }
uint64_t ofa_player_id(const uint8_t secret[16]) { return secret ? MakePlayerId(Bytes(secret, secret + 16)) : 0; }
uint64_t ofa_now_ms(void) { return SteadyNowMs(); }

ofa_session* ofa_create(const ofa_config* c)
{
	if (!c || c->struct_size < sizeof(ofa_config) || !c->game_id || !*c->game_id || c->life_rule < 0 || c->life_rule > 2) { return nullptr; }
	SessionConfig config;
	config.net.gameId = c->game_id;
	config.net.gameVersion = c->game_version;
	config.keepPlaceMs = c->keep_place_ms;
	config.hostMigration = c->host_migration != 0;
	config.chat.lifeRule = static_cast<LifeRule>(c->life_rule);
	config.chat.proximity.hearOpponents = c->hear_opponents != 0;
	if (c->nearby_max > 0)
	{
		const double full = c->nearby_full > 0 && c->nearby_full < c->nearby_max ? c->nearby_full : 0;
		config.chat.proximity.normal = { full, c->nearby_max };
		config.chat.proximity.whisper = { full / 3, c->nearby_max / 3 };
		config.chat.proximity.shout = { full * 3, c->nearby_max * 3 };
	}
	const uint16_t port = c->first_port ? c->first_port : DefaultPort;
	auto socket = OpenUdpSocket(port, DefaultPortCount);
	auto finder = OpenUdpSocket(0);
	if (!socket || !finder) { return nullptr; }
	auto s = std::make_unique<ofa_session>();
	s->session = std::make_unique<Session>(std::move(socket), config);
	s->directory = std::make_unique<LanDirectory>(std::move(finder), config.net.gameId, port, DefaultPortCount);
	return s.release();
}
void ofa_destroy(ofa_session* s) { delete s; }

void ofa_update(ofa_session* s, uint64_t now)
{
	if (!s) { return; }
	s->session->Update(now);
	s->directory->Update(now);
}

int32_t ofa_poll(ofa_session* s, ofa_event* out)
{
	if (!s || !out || !s->session->PollEvent(s->event)) { return 0; }
	const Event& e = s->event;
	std::memset(out, 0, sizeof(*out));
	out->type = static_cast<int32_t>(e.type);
	out->error = Code(e.error);
	out->player = e.player;
	out->other = e.other;
	out->channel = e.channel;
	out->volume = e.volume;
	const bool chat = e.type == EventType::Chat;
	const Member* m = s->session->FindMember(e.player);
	s->name = chat ? e.chat.fromName : m ? m->name : std::string();
	out->player_name = s->name.c_str();
	out->text = chat ? e.chat.text.c_str() : e.text.c_str();
	out->data = e.data.empty() ? nullptr : e.data.data();
	out->data_size = static_cast<uint32_t>(e.data.size());
	out->quick_id = chat && e.chat.kind == MessageKind::Quick ? e.chat.quickId : -1;
	out->quick_value = e.chat.quickValue;
	return 1;
}

ofa_error ofa_host(ofa_session* s, const ofa_lobby_settings* l, uint64_t id, const char* name)
{
	if (!s || !l || l->struct_size < sizeof(ofa_lobby_settings)) { return Bad; }
	LobbySettings settings;
	settings.name = Text(l->name);
	settings.mode = Text(l->mode);
	settings.map = Text(l->map);
	settings.password = Text(l->password);
	settings.maxPlayers = l->max_players;
	settings.teams = l->teams;
	settings.visibility = l->is_private ? Visibility::Private : Visibility::Public;
	settings.joinDuringMatch = l->join_during_match != 0;
	settings.requireReady = l->require_ready != 0;
	LocalPlayer me;
	me.id = id;
	me.name = Text(name);
	return Code(s->session->Host(settings, me));
}
ofa_error ofa_join(ofa_session* s, const char* address, uint64_t id, const char* name, const char* password)
{
	Address to;
	if (!s || !ParseAddress(Text(address), DefaultPort, to)) { return Bad; }
	LocalPlayer me;
	me.id = id;
	me.name = Text(name);
	return Code(s->session->Join(to, me, Text(password)));
}
void ofa_leave(ofa_session* s) { if (s) { s->session->Leave(); } }

ofa_error ofa_search(ofa_session* s, const char* code) { return s ? Code(s->directory->Search(Text(code))) : Bad; }
uint32_t ofa_listing_count(ofa_session* s) { return s ? static_cast<uint32_t>(s->directory->GetResults().size()) : 0; }
int32_t ofa_get_listing(ofa_session* s, uint32_t index, ofa_listing* out)
{
	if (!s || !out || index >= s->directory->GetResults().size()) { return 0; }
	const LobbyListing& l = s->directory->GetResults()[index];
	s->address = FormatAddress(l.address);
	std::memset(out, 0, sizeof(*out));
	out->id = l.id;
	out->address = s->address.c_str();
	out->name = l.name.c_str();
	out->mode = l.mode.c_str();
	out->map = l.map.c_str();
	out->players = l.players;
	out->max_players = l.maxPlayers;
	out->ping_ms = l.pingMs;
	out->has_password = l.hasPassword;
	out->in_match = l.inMatch;
	out->is_joinable = l.IsJoinable();
	return 1;
}

int32_t ofa_is_active(ofa_session* s) { return s && s->session->IsActive(); }
int32_t ofa_is_host(ofa_session* s) { return s && s->session->IsHost(); }
uint16_t ofa_port(ofa_session* s) { return s ? s->session->GetPort() : static_cast<uint16_t>(0); }
const char* ofa_lobby_code(ofa_session* s) { return s ? s->session->GetLobby().code.c_str() : ""; }
uint64_t ofa_host_time(ofa_session* s) { return s ? s->session->GetHostTime() : 0; }
uint32_t ofa_member_count(ofa_session* s) { return s ? static_cast<uint32_t>(s->session->GetMembers().size()) : 0; }
int32_t ofa_get_member(ofa_session* s, uint32_t index, ofa_member* out)
{
	if (!s || !out || index >= s->session->GetMembers().size()) { return 0; }
	const Member& m = s->session->GetMembers()[index];
	std::memset(out, 0, sizeof(*out));
	out->id = m.id;
	out->name = m.name.c_str();
	out->team = m.team;
	out->is_host = m.host;
	out->is_bot = m.bot;
	out->is_ready = m.ready;
	out->is_connected = m.connected;
	out->ping_ms = m.pingMs;
	return 1;
}

ofa_error ofa_set_ready(ofa_session* s, int32_t ready) { return s ? Code(s->session->SetReady(ready != 0)) : Bad; }
ofa_error ofa_set_team(ofa_session* s, int32_t team) { return s ? Code(s->session->SetTeam(team)) : Bad; }
ofa_error ofa_set_attribute(ofa_session* s, const char* key, const char* value) { return s ? Code(s->session->SetAttribute(Text(key), Text(value))) : Bad; }
ofa_error ofa_vote_kick(ofa_session* s, uint64_t player) { return s ? Code(s->session->VoteKick(player)) : Bad; }
ofa_error ofa_move_player(ofa_session* s, uint64_t player, int32_t team) { return s ? Code(s->session->MovePlayer(player, team)) : Bad; }
ofa_error ofa_balance(ofa_session* s) { return s ? Code(s->session->Balance()) : Bad; }
ofa_error ofa_kick(ofa_session* s, uint64_t player) { return s ? Code(s->session->Kick(player)) : Bad; }
ofa_error ofa_ban(ofa_session* s, uint64_t player) { return s ? Code(s->session->Ban(player)) : Bad; }
ofa_error ofa_add_bot(ofa_session* s, const char* name, int32_t team, uint64_t* out) { return s ? Code(s->session->AddBot(Text(name), team, out)) : Bad; }
ofa_error ofa_remove_bot(ofa_session* s, uint64_t bot) { return s ? Code(s->session->RemoveBot(bot)) : Bad; }
ofa_error ofa_start_match(ofa_session* s, const char* data) { return s ? Code(s->session->StartMatch(Text(data))) : Bad; }
ofa_error ofa_end_match(ofa_session* s) { return s ? Code(s->session->EndMatch()) : Bad; }

ofa_error ofa_chat(ofa_session* s, uint8_t channel, const char* text, uint64_t to, int32_t loudness)
{
	return s && GoodLoudness(loudness) ? Code(s->session->SendChat(channel, Text(text), to, static_cast<Loudness>(loudness))) : Bad;
}
ofa_error ofa_quick(ofa_session* s, uint8_t channel, uint16_t id, uint32_t value) { return s ? Code(s->session->SendQuick(channel, id, value)) : Bad; }
ofa_error ofa_voice(ofa_session* s, uint8_t channel, const uint8_t* packet, uint32_t size, int32_t loudness)
{
	if (!s || !packet || size > Session::MaxVoiceBytes || !GoodLoudness(loudness)) { return Bad; }
	return Code(s->session->SendVoice(channel, Bytes(packet, packet + size), static_cast<Loudness>(loudness)));
}
void ofa_mute(ofa_session* s, uint64_t player, int32_t text, int32_t voice) { if (s) { s->session->Mute(player, text != 0, voice != 0); } }
ofa_error ofa_report(ofa_session* s, uint64_t player, const char* reason) { return s ? Code(s->session->Report(player, Text(reason))) : Bad; }
void ofa_set_presence(ofa_session* s, uint64_t player, double x, double y, double z, int32_t alive)
{
	if (!s) { return; }
	Presence p;
	p.position = { x, y, z };
	p.placed = true;
	p.alive = alive != 0;
	s->session->SetPresence(player, p);
}
ofa_error ofa_send(ofa_session* s, uint64_t player, uint8_t channel, const uint8_t* data, uint32_t size, int32_t reliable)
{
	if (!s || (!data && size)) { return Bad; }
	const Bytes bytes = size ? Bytes(data, data + size) : Bytes();
	const Delivery delivery = reliable ? Delivery::Reliable : Delivery::Unreliable;
	if (!s->session->IsHost()) { return Code(s->session->SendToHost(channel, bytes, delivery)); }
	return Code(player ? s->session->SendTo(player, channel, bytes, delivery) : s->session->SendToAll(channel, bytes, delivery));
}
}
