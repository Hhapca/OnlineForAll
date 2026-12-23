#include "ofa/party.h"

#include "ofa/bytes.h"

namespace ofa
{
namespace
{
constexpr uint8_t BringChannel = 255;
SessionConfig ForParty(SessionConfig config)
{
	config.net.gameId += "/party"; // never mixed up with the lobbies of the game
	return config;
}
}

Party::Party(std::unique_ptr<IDatagramSocket> socket, SessionConfig config) : Lobby(std::move(socket), ForParty(std::move(config))) {}

Error Party::Create(const LocalPlayer& me, uint32_t maxPlayers)
{
	LobbySettings settings;
	settings.name = "Party";
	settings.maxPlayers = maxPlayers;
	settings.teams = 0;
	settings.visibility = Visibility::Private;
	return Lobby.Host(settings, me);
}

Error Party::Bring(const Address& lobby, const std::string& password)
{
	if (!Lobby.IsHost()) { return Error::NotHost; }
	ByteWriter w;
	w.U64((lobby.a >> 24) == 127 ? 0 : lobby.a).U64(lobby.b).Str(password);
	return Lobby.SendToAll(BringChannel, w.Data);
}

void Party::Update(uint64_t nowMs)
{
	Lobby.Update(nowMs);
	Event e;
	while (Lobby.PollEvent(e))
	{
		if (e.type != EventType::GameMessage || e.channel != BringChannel) { Events.push_back(std::move(e)); continue; }
		if (Lobby.IsHost()) { continue; }
		ByteReader r(e.data);
		Invitation i;
		i.lobby.a = r.U64();
		i.lobby.b = r.U64();
		i.password = r.Str(128);
		if (!r.Done()) { continue; }
		if (i.lobby.a == 0) { i.lobby.a = Lobby.GetHostAddress().a; }
		Invitations.push_back(std::move(i));
	}
}

bool Party::TakeInvitation(Invitation& out)
{
	if (Invitations.empty()) { return false; }
	out = std::move(Invitations.front());
	Invitations.pop_front();
	return true;
}

bool Party::PollEvent(Event& out)
{
	if (Events.empty()) { return false; }
	out = std::move(Events.front());
	Events.pop_front();
	return true;
}
}
