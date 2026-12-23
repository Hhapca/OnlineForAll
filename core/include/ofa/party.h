#pragma once

#include "ofa/session.h"

namespace ofa
{
/**
 * Friends who stay together from one lobby to the next. It is a private Session of its own, next to the one of the lobby:
 * the leader enters a lobby and calls Bring, the others receive where to go and follow.
 */
class OFA_API Party
{
public:
	struct Invitation
	{
		Address lobby;
		std::string password;
	};

	Party(std::unique_ptr<IDatagramSocket> socket, SessionConfig config);
	/** The leader. Friends join with GetSession().GetLobby().code (local network) or with the address. */
	Error Create(const LocalPlayer& me, uint32_t maxPlayers = 5);
	Error Join(const Address& leader, const LocalPlayer& me) { return Lobby.Join(leader, me); }
	void Leave() { Lobby.Leave(); }
	/**
	 * Leader: everybody to this lobby. An address on this computer (127.x) or not valid means "where I am": the friends use
	 * the address by which they see the leader, with the port given here. The password is readable on the network.
	 */
	Error Bring(const Address& lobby, const std::string& password = "");
	void Update(uint64_t nowMs);
	/** Not the leader: true once for every Bring. */
	bool TakeInvitation(Invitation& out);
	bool PollEvent(Event& out);
	/** To be put in LocalPlayer::group when entering a lobby: same team, and the Group channel. */
	uint64_t GetGroup() const { return Lobby.GetLobby().id; }
	Session& GetSession() { return Lobby; }

private:
	Session Lobby;
	std::deque<Event> Events;
	std::deque<Invitation> Invitations;
};
}
