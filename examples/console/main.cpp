// A lobby with chat in a terminal. Start it twice, also on two computers of the same network:
//   ofa_console host Anna
//   ofa_console join Bruno              finds the lobby by itself
//   ofa_console join Bruno 192.168.1.20:47700
//   ofa_console play Carla              quick match: finds one or opens one
// Then write to talk. /t team, /n nearby, /w Name private, /ready, /start, /end, /who, /quit
#include "ofa/ofa.h"

#include <cstdio>
#include <deque>
#include <iostream>
#include <mutex>
#include <thread>

int main(int argc, char** argv)
{
	if (argc < 3) { std::printf("ofa_console host|join|play NAME [address]\n"); return 1; }
	const std::string what = argv[1];
	ofa::SessionConfig config;
	config.net.gameId = "ofa-console";
	auto socket = ofa::OpenUdpSocket(ofa::DefaultPort, ofa::DefaultPortCount);
	auto finder = ofa::OpenUdpSocket(0);
	if (!socket || !finder) { std::printf("No free port.\n"); return 1; }
	ofa::Session session(std::move(socket), config);
	ofa::LanDirectory directory(std::move(finder), config.net.gameId);
	ofa::QuickMatch quick(session, directory);
	ofa::LocalPlayer me;
	me.id = ofa::MakePlayerId(ofa::MakePlayerSecret()); // a real game keeps the secret in a file
	me.name = argv[2];
	ofa::LobbySettings lobby;
	lobby.name = me.name + "'s lobby";

	ofa::Address address;
	bool searching = false;
	ofa::Error error = ofa::Error::None;
	if (what == "host") { error = session.Host(lobby, me); }
	else if (what == "play") { ofa::QuickMatchRequest r; r.me = me; r.create = lobby; error = quick.Start(r); }
	else if (argc > 3) { error = ofa::ResolveAddress(argv[3], ofa::DefaultPort, address) ? session.Join(address, me) : ofa::Error::InvalidArgument; }
	else { searching = directory.Search() == ofa::Error::None; }
	if (error != ofa::Error::None) { std::printf("Error: %s\n", ofa::ToString(error)); return 1; }

	bool quit = false;
	session.OnCommand = [&](const std::string& name, const std::string&)
	{
		ofa::Error e = ofa::Error::None;
		if (name == "quit") { quit = true; }
		else if (name == "ready") { e = session.SetReady(true); }
		else if (name == "start") { e = session.StartMatch("demo"); }
		else if (name == "end") { e = session.EndMatch(); }
		else if (name == "who") { for (const ofa::Member& m : session.GetMembers()) { std::printf("  %s  team %d  %u ms%s%s\n", m.name.c_str(), m.team, m.pingMs, m.host ? "  host" : "", m.ready ? "  ready" : ""); } }
		else { return false; }
		if (e != ofa::Error::None) { std::printf("  %s\n", ofa::ToString(e)); }
		return true;
	};

	// the keyboard waits on its own thread; the session stays on this one
	std::mutex lock;
	std::deque<std::string> typed;
	std::thread([&] { std::string line; while (std::getline(std::cin, line)) { const std::lock_guard<std::mutex> l(lock); typed.push_back(line); } }).detach();

	while (!quit)
	{
		const uint64_t now = ofa::SteadyNowMs();
		session.Update(now);
		quick.Update(now); // updates the directory too
		if (searching && !directory.GetResults().empty()) { searching = false; session.Join(directory.GetResults()[0].address, me); }
		ofa::Event e;
		while (session.PollEvent(e))
		{
			const ofa::Member* who = session.FindMember(e.player);
			const char* name = who ? who->name.c_str() : "somebody";
			switch (e.type)
			{
			case ofa::EventType::Joined: std::printf("* in \"%s\", code %s\n", session.GetLobby().name.c_str(), session.GetLobby().code.c_str()); break;
			case ofa::EventType::PlayerJoined: std::printf("* %s is here\n", name); break;
			case ofa::EventType::PlayerLeft: std::printf("* somebody left\n"); break;
			case ofa::EventType::Chat: std::printf("[%s] %s: %s\n", config.chat.Find(e.channel)->name.c_str(), e.chat.fromName.c_str(), e.chat.text.c_str()); break;
			case ofa::EventType::MatchStarted: std::printf("* match started\n"); break;
			case ofa::EventType::MatchEnded: std::printf("* match ended\n"); break;
			case ofa::EventType::Reconnecting: std::printf("* connection lost, trying again\n"); break;
			case ofa::EventType::Reconnected: std::printf("* back\n"); break;
			case ofa::EventType::Refused: std::printf("* no: %s\n", ofa::ToString(e.error)); break;
			case ofa::EventType::JoinFailed:
			case ofa::EventType::Left: std::printf("* out: %s\n", ofa::ToString(e.error)); quit = true; break;
			default: break;
			}
		}
		std::deque<std::string> lines;
		{ const std::lock_guard<std::mutex> l(lock); lines.swap(typed); }
		for (const std::string& line : lines)
		{
			if (line.empty()) { continue; }
			const ofa::Error result = session.SendChatLine(line, ofa::channels::All);
			if (result != ofa::Error::None) { std::printf("  %s\n", ofa::ToString(result)); }
		}
		std::fflush(stdout);
		std::this_thread::sleep_for(std::chrono::milliseconds(15));
	}
	session.Leave();
	std::fflush(stdout);
	std::_Exit(0); // the keyboard thread may still be waiting
}
