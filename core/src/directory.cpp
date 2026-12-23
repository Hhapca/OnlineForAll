#include "ofa/directory.h"

#include "ofa/bytes.h"
#include "session_internal.h"

#include <algorithm>

namespace ofa
{
namespace internal
{
Bytes MakeListing(const LobbyInfo& lobby, const std::vector<Member>& members, uint32_t gameVersion)
{
	constexpr size_t Room = 480;
	ByteWriter w;
	w.U64(lobby.id).U32(gameVersion).U8(static_cast<uint8_t>(members.size())).U8(static_cast<uint8_t>(lobby.maxPlayers));
	w.Bool(lobby.hasPassword).Bool(lobby.phase == LobbyPhase::Match).Bool(lobby.joinDuringMatch);
	w.Str(CleanText(lobby.name, 24)).Str(lobby.mode).Str(lobby.map);
	Attributes fit;
	size_t size = w.Data.size() + 1;
	for (const auto& a : lobby.attributes)
	{
		size += 4 + a.first.size() + a.second.size();
		if (size > Room) { break; }
		fit.insert(a);
	}
	w.Attrs(fit);
	return w.Data;
}
}

LanDirectory::LanDirectory(std::unique_ptr<IDatagramSocket> socket, const std::string& gameId, uint16_t firstPort, uint16_t portCount)
	: Socket(std::move(socket)), GameId(gameId), FirstPort(firstPort), PortCount(portCount)
{
}

Error LanDirectory::Search(const std::string& code)
{
	if (!Socket) { return Error::NetworkUnavailable; }
	Results.clear();
	Code.clear();
	for (const char c : code) { if (c != ' ' && c != '-') { Code += c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c; } }
	Nonce = static_cast<uint32_t>(SecureRandom64());
	Asked = 0;
	return Error::None;
}

void LanDirectory::Update(uint64_t nowMs)
{
	Now = std::max(Now, nowMs);
	if (!Socket) { return; }
	Address from;
	Bytes packet, answer;
	for (int i = 0; i < 1024 && Socket->Receive(from, packet); ++i)
	{
		if (Asked == 0 || !ReadDiscoverAnswer(GameId, Nonce, packet, answer) || Results.size() >= 256) { continue; }
		ByteReader r(answer);
		LobbyListing l;
		l.address = from;
		l.id = r.U64();
		l.gameVersion = r.U32();
		l.players = r.U8();
		l.maxPlayers = r.U8();
		l.hasPassword = r.Bool();
		l.inMatch = r.Bool();
		l.joinDuringMatch = r.Bool();
		l.name = CleanText(r.Str(256), 48);
		l.mode = r.Str(64);
		l.map = r.Str(128);
		l.attributes = r.Attrs(internal::MaxAttributes, internal::MaxKey, internal::MaxValue);
		l.pingMs = static_cast<uint32_t>(Now - AskedAt);
		if (!r.Done()) { continue; }
		// the same lobby answers by more than one road (this computer, the network), and to every question
		const auto same = std::find_if(Results.begin(), Results.end(), [&](const LobbyListing& o) { return o.id == l.id; });
		if (same == Results.end()) { Results.push_back(std::move(l)); }
	}
	if (Nonce != 0 && Asked < 4 && (Asked == 0 || Now - AskedAt >= 400))
	{
		const Bytes question = MakeDiscoverRequest(GameId, Nonce, Code);
		Socket->Broadcast(FirstPort, PortCount, question.data(), question.size());
		++Asked;
		AskedAt = Now;
	}
}

Error QuickMatch::Start(const QuickMatchRequest& request)
{
	if (State == QuickMatchState::Searching || State == QuickMatchState::Joining || S.GetState() != SessionState::Idle) { return Error::InvalidState; }
	Request = request;
	Tried.clear();
	Failure = Error::None;
	StartedAt = 0;
	// two people who press "play" together must not both open a lobby and wait for each other
	Patience = static_cast<uint32_t>(SecureRandom64() % 2000);
	const Error error = D.Search();
	if (error != Error::None) { return error; }
	SearchedAt = 0;
	State = QuickMatchState::Searching;
	S.SetQuietJoin(true);
	return Error::None;
}

void QuickMatch::Finish(QuickMatchState state, Error error)
{
	State = state;
	Failure = error;
	S.SetQuietJoin(false);
}

void QuickMatch::Cancel()
{
	if (State != QuickMatchState::Searching && State != QuickMatchState::Joining) { return; }
	if (State == QuickMatchState::Joining) { S.Leave(); }
	Finish(QuickMatchState::Failed, Error::Cancelled);
}

void QuickMatch::SearchAgain()
{
	SearchedAt = Now;
	D.Search();
}

void QuickMatch::Update(uint64_t nowMs)
{
	Now = std::max(Now, nowMs);
	D.Update(Now);
	if (State == QuickMatchState::Joining)
	{
		if (S.IsActive()) { Finish(QuickMatchState::Done, Error::None); }
		else if (S.GetState() == SessionState::Idle) { State = QuickMatchState::Searching; SearchAgain(); }
		return;
	}
	if (State != QuickMatchState::Searching) { return; }
	if (StartedAt == 0) { StartedAt = SearchedAt = Now; }
	if (S.GetState() != SessionState::Idle) { Finish(QuickMatchState::Failed, Error::InvalidState); return; }
	const uint64_t waited = Now - StartedAt;
	if (Now - SearchedAt >= 500)
	{
		const bool wide = waited >= Request.widenAfterMs;
		auto has = [](const LobbyListing& l, const Attributes& wanted)
		{
			return std::all_of(wanted.begin(), wanted.end(), [&](const auto& a) { const auto it = l.attributes.find(a.first); return it != l.attributes.end() && it->second == a.second; });
		};
		const LobbyListing* best = nullptr;
		for (const LobbyListing& l : D.GetResults())
		{
			if (Tried.count(l.id) || !l.IsJoinable() || l.hasPassword) { continue; }
			if ((!Request.create.mode.empty() && l.mode != Request.create.mode) || (!Request.create.map.empty() && l.map != Request.create.map)) { continue; }
			if (!has(l, Request.required) || (!wide && !has(l, Request.preferred))) { continue; }
			// the fullest one starts first; then the nearest
			if (!best || l.players > best->players || (l.players == best->players && l.pingMs < best->pingMs)) { best = &l; }
		}
		if (best)
		{
			Tried.insert(best->id);
			const Error error = S.Join(best->address, Request.me);
			if (error != Error::None) { Finish(QuickMatchState::Failed, error); return; }
			State = QuickMatchState::Joining;
			return;
		}
	}
	if (waited >= uint64_t(Request.createAfterMs) + Patience)
	{
		if (!Request.createIfNone) { Finish(QuickMatchState::Failed, Error::NotFound); return; }
		const Error error = S.Host(Request.create, Request.me);
		Finish(error == Error::None ? QuickMatchState::Done : QuickMatchState::Failed, error);
		return;
	}
	if (Now - SearchedAt >= 2000) { SearchAgain(); }
}
}
