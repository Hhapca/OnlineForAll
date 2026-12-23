#pragma once

#include "ofa/ofa.h"

#include <cstdio>
#include <functional>

/** A very small test frame: TEST(name) { CHECK(...); } */
struct TestCase { const char* name; void (*run)(); };
std::vector<TestCase>& AllTests();
extern int Failures;
struct Registrar { Registrar(const char* name, void (*run)()) { AllTests().push_back({ name, run }); } };

#define TEST(name) static void name(); static Registrar name##_registrar(#name, &name); static void name()
#define CHECK(what) do { if (!(what)) { ++Failures; std::printf("    %s:%d  %s\n", __FILE__, __LINE__, #what); } } while (0)

/** Several players on a simulated network. Every session is at 10.0.0.(1 + index). */
struct World
{
	explicit World(uint32_t seed = 1) : Net(seed) { Config.net.gameId = "test"; }
	ofa::SimNetwork Net;
	ofa::SessionConfig Config;
	std::vector<std::unique_ptr<ofa::Session>> S;
	std::vector<std::vector<ofa::Event>> Seen;

	static uint32_t Ip(size_t i) { return 0x0A000001u + static_cast<uint32_t>(i); }
	size_t Add()
	{
		S.push_back(std::make_unique<ofa::Session>(Net.Open(Ip(S.size()), ofa::DefaultPort), Config));
		Seen.emplace_back();
		return S.size() - 1;
	}
	static ofa::LocalPlayer Me(size_t i, uint64_t group = 0)
	{
		ofa::LocalPlayer p;
		p.id = 100 + i;
		p.name = "P" + std::to_string(i);
		p.group = group;
		return p;
	}
	ofa::Address At(size_t i) const { return { Ip(i), ofa::DefaultPort }; }
	void Run(uint64_t ms, uint64_t step = 16)
	{
		for (uint64_t t = 0; t < ms; t += step)
		{
			Net.Advance(step);
			for (size_t i = 0; i < S.size(); ++i)
			{
				if (!S[i]) { continue; }
				S[i]->Update(Net.GetNow());
				ofa::Event e;
				while (S[i]->PollEvent(e)) { Seen[i].push_back(e); }
			}
		}
	}
	bool Until(const std::function<bool()>& done, uint64_t ms = 15000)
	{
		for (uint64_t t = 0; t < ms; t += 16) { if (done()) { return true; } Run(16); }
		return done();
	}
	/** Player 0 hosts, the others join, and it is done when everybody sees everybody. */
	bool Fill(size_t count, ofa::LobbySettings settings = {})
	{
		while (S.size() < count) { Add(); }
		if (settings.maxPlayers < count) { settings.maxPlayers = static_cast<uint32_t>(count); }
		if (S[0]->Host(settings, Me(0)) != ofa::Error::None) { return false; }
		for (size_t i = 1; i < count; ++i) { S[i]->Join(At(0), Me(i), settings.password); Run(32); }
		return Until([&] { for (size_t i = 0; i < count; ++i) { if (!S[i]->IsActive() || S[i]->GetMembers().size() != count) { return false; } } return true; });
	}
	int Count(size_t i, ofa::EventType type) const
	{
		int n = 0;
		for (const auto& e : Seen[i]) { n += e.type == type; }
		return n;
	}
	const ofa::Event* Last(size_t i, ofa::EventType type) const
	{
		for (auto it = Seen[i].rbegin(); it != Seen[i].rend(); ++it) { if (it->type == type) { return &*it; } }
		return nullptr;
	}
	void Forget() { for (auto& s : Seen) { s.clear(); } }
};
