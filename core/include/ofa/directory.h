#pragma once

#include "ofa/session.h"

namespace ofa
{
/** A lobby seen from outside. */
struct LobbyListing
{
	Address address;
	uint64_t id = 0;
	std::string name, mode, map;
	uint32_t players = 0, maxPlayers = 0;
	bool hasPassword = false;
	bool inMatch = false;
	bool joinDuringMatch = true;
	uint32_t gameVersion = 0;
	uint32_t pingMs = 0;
	Attributes attributes;
	bool IsJoinable() const { return players < maxPlayers && (!inMatch || joinDuringMatch); }
};

/**
 * Finds lobbies. This is the second point where a platform goes in: a directory over EOS, Steam or a web service of yours
 * gives Session::Join the address to use with the matching IDatagramSocket.
 */
class OFA_API IDirectory
{
public:
	virtual ~IDirectory() = default;
	/** Starts again from nothing. code "": the public ones. */
	virtual Error Search(const std::string& code = "") = 0;
	virtual void Update(uint64_t nowMs) = 0;
	/** What has been found so far; it grows for a second or two. */
	virtual const std::vector<LobbyListing>& GetResults() const = 0;
};

/** The ports on which lobbies are looked for. A session that must be found opens one of these. */
constexpr uint16_t DefaultPort = 47700;
constexpr uint16_t DefaultPortCount = 8;

/** Lobbies of the local network, this computer included. Needs no server. */
class OFA_API LanDirectory : public IDirectory
{
public:
	LanDirectory(std::unique_ptr<IDatagramSocket> socket, const std::string& gameId, uint16_t firstPort = DefaultPort, uint16_t portCount = DefaultPortCount);
	Error Search(const std::string& code = "") override;
	void Update(uint64_t nowMs) override;
	const std::vector<LobbyListing>& GetResults() const override { return Results; }

private:
	std::unique_ptr<IDatagramSocket> Socket;
	std::string GameId, Code;
	uint16_t FirstPort, PortCount;
	uint32_t Nonce = 0;
	int Asked = 0;
	uint64_t Now = 0, AskedAt = 0;
	std::vector<LobbyListing> Results;
};

struct QuickMatchRequest
{
	LocalPlayer me;
	/** Used if no lobby is found and one is opened. mode and map also say what is looked for (empty: any). */
	LobbySettings create;
	/** Must be the same in the lobby. */
	Attributes required;
	/** Better if the same; not considered any more after widenAfterMs. */
	Attributes preferred;
	uint32_t widenAfterMs = 3000;
	uint32_t createAfterMs = 6000;
	bool createIfNone = true;
};

enum class QuickMatchState : uint8_t { Idle, Searching, Joining, Done, Failed };

/** "Play": looks for a good lobby, tries the next one if it does not work, opens a new one if there is none. */
class OFA_API QuickMatch
{
public:
	QuickMatch(Session& session, IDirectory& directory) : S(session), D(directory) {}
	Error Start(const QuickMatchRequest& request);
	void Cancel();
	/** Every frame, after Session::Update. Updates the directory too. */
	void Update(uint64_t nowMs);
	QuickMatchState GetState() const { return State; }
	Error GetError() const { return Failure; }

private:
	void Finish(QuickMatchState state, Error error);
	void SearchAgain();
	Session& S;
	IDirectory& D;
	QuickMatchRequest Request;
	QuickMatchState State = QuickMatchState::Idle;
	Error Failure = Error::None;
	uint64_t Now = 0, StartedAt = 0, SearchedAt = 0;
	uint32_t Patience = 0;
	std::set<uint64_t> Tried;
};
}
