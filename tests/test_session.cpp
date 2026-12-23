#include "test.h"

using namespace ofa;

TEST(Lobby_JoinSeeLeave)
{
	World w;
	CHECK(w.Fill(4));
	for (auto& s : w.S)
	{
		CHECK(s->GetLobby().code == w.S[0]->GetLobby().code && s->GetLobby().code.size() == 6);
		int perTeam[2] = { 0, 0 };
		for (const Member& m : s->GetMembers()) { ++perTeam[m.team]; }
		CHECK(perTeam[0] == 2 && perTeam[1] == 2);
	}
	CHECK(w.Count(3, EventType::Joined) == 1 && w.Count(0, EventType::PlayerJoined) == 3);
	w.S[2]->Leave();
	CHECK(w.Until([&] { return w.S[1]->GetMembers().size() == 3; }));
	CHECK(w.Count(1, EventType::PlayerLeft) == 1 && w.Count(2, EventType::Left) == 1);
	w.S[0]->Leave();
	w.Run(500);
	CHECK(w.S[1]->GetState() == SessionState::Idle && w.Last(1, EventType::Left)->error == Error::HostLeft);
	// the same objects can be used again
	w.Forget();
	CHECK(w.S[1]->Host({}, World::Me(1)) == Error::None && w.S[0]->Join(w.At(1), World::Me(0)) == Error::None);
	CHECK(w.Until([&] { return w.S[0]->IsActive(); }));
}

TEST(Lobby_Refusals)
{
	World w;
	for (int i = 0; i < 4; ++i) { w.Add(); }
	LobbySettings l;
	l.password = "segreto";
	l.maxPlayers = 2;
	l.joinDuringMatch = false;
	CHECK(w.S[0]->Host(l, World::Me(0)) == Error::None);
	auto attempt = [&](size_t i, const LocalPlayer& me, const std::string& password)
	{
		w.Forget();
		CHECK(w.S[i]->Join(w.At(0), me, password) == Error::None);
		w.Until([&] { return w.S[i]->GetState() != SessionState::Joining; });
		w.Run(100);
		return w.S[i]->IsActive() ? Error::None : w.Last(i, EventType::JoinFailed)->error;
	};
	CHECK(attempt(1, World::Me(1), "") == Error::WrongPassword);
	CHECK(attempt(1, World::Me(1), "Segreto") == Error::WrongPassword);
	CHECK(attempt(1, World::Me(0), "segreto") == Error::AlreadyInLobby);
	CHECK(attempt(1, World::Me(1), "segreto") == Error::None);
	CHECK(attempt(2, World::Me(2), "segreto") == Error::LobbyFull);
	CHECK(w.S[0]->Ban(101) == Error::None);
	w.Run(200);
	CHECK(w.S[1]->GetState() == SessionState::Idle && w.S[1]->GetLastError() == Error::Banned);
	CHECK(attempt(1, World::Me(1), "segreto") == Error::Banned);
	CHECK(attempt(1, World::Me(9), "segreto") == Error::Banned); // another name from the same place
	CHECK(w.S[0]->StartMatch("x") == Error::None);
	CHECK(attempt(2, World::Me(2), "segreto") == Error::MatchInProgress);
	CHECK(w.S[3]->Join({ 77, 77 }, World::Me(3)) == Error::None);
	CHECK(w.Until([&] { return w.Count(3, EventType::JoinFailed) == 1; }));
	CHECK(w.S[3]->GetLastError() == Error::Timeout);
	CHECK(w.S[3]->Host({}, LocalPlayer{}) == Error::InvalidArgument && w.S[3]->SetReady(true) == Error::InvalidState && w.S[3]->Kick(1) == Error::NotHost);
}

TEST(Lobby_ReadyTeamsAttributes)
{
	World w;
	LobbySettings l;
	l.requireReady = true;
	l.maxPlayers = 4;
	CHECK(w.Fill(3, l));
	CHECK(w.S[0]->StartMatch("a") == Error::NotReady);
	w.S[1]->SetReady(true);
	w.S[2]->SetReady(true);
	w.S[2]->SetAttribute("skin", "red");
	w.Run(300);
	CHECK(w.S[1]->FindMember(102)->attributes.at("skin") == "red");
	CHECK(w.S[0]->StartMatch("map=1") == Error::None);
	w.Run(300);
	CHECK(w.Last(2, EventType::MatchStarted) && w.Last(2, EventType::MatchStarted)->text == "map=1");
	const int team = w.S[2]->FindMember(102)->team;
	w.S[2]->SetTeam(1 - team);
	w.Run(300);
	CHECK(w.S[0]->FindMember(102)->team == team && w.Last(2, EventType::Refused)->error == Error::NotAllowed);
	CHECK(w.S[0]->EndMatch() == Error::None);
	w.Run(300);
	CHECK(w.Count(1, EventType::MatchEnded) == 1 && !w.S[1]->FindMember(101)->ready);
	PlayerId bot = 0;
	CHECK(w.S[0]->AddBot("Bot", -1, &bot) == Error::None && w.S[0]->AddBot("Bot") == Error::LobbyFull);
	w.Run(300);
	CHECK(w.S[2]->FindMember(bot) && w.S[2]->FindMember(bot)->bot);
	CHECK(w.S[0]->Balance() == Error::None && w.S[0]->RemoveBot(bot) == Error::None);
}

TEST(Lobby_VoteKick)
{
	World w;
	CHECK(w.Fill(4));
	w.S[1]->VoteKick(103);
	w.S[1]->VoteKick(103);
	w.Run(300);
	CHECK(w.S[3]->IsActive()); // one person voting twice counts once
	w.S[2]->VoteKick(103);
	w.Run(300);
	CHECK(!w.S[3]->IsActive() && w.S[3]->GetLastError() == Error::Kicked);
	w.S[1]->VoteKick(100);
	w.Run(300);
	CHECK(w.Last(1, EventType::Refused)->error == Error::NotAllowed);
}

TEST(Reconnect_KeepsThePlace)
{
	World w;
	CHECK(w.Fill(3));
	w.S[0]->StartMatch("go");
	w.Run(200);
	const int team = w.S[0]->FindMember(101)->team;
	w.Net.SetOffline(World::Ip(1), true);
	CHECK(w.Until([&] { return w.S[1]->GetState() == SessionState::Reconnecting && !w.S[0]->FindMember(101)->connected; }));
	w.Run(5000);
	CHECK(w.S[0]->FindMember(101));
	// a stranger with the same number does not get the place
	const size_t thief = w.Add();
	w.S[thief]->Join(w.At(0), World::Me(1));
	w.Run(2000);
	CHECK(w.S[thief]->GetLastError() == Error::AlreadyInLobby);
	w.Net.SetOffline(World::Ip(1), false);
	CHECK(w.Until([&] { return w.S[1]->IsActive(); }));
	CHECK(w.Count(1, EventType::Reconnected) == 1 && w.S[1]->FindMember(101)->team == team && w.S[1]->GetLobby().phase == LobbyPhase::Match);
	// gone for too long: the place is given up, on both sides
	w.Net.SetOffline(World::Ip(1), true);
	CHECK(w.Until([&] { return w.S[0]->FindMember(101) == nullptr && w.S[1]->GetState() == SessionState::Idle; }, 120000));
	CHECK(w.S[1]->GetLastError() == Error::ConnectionLost);
}

TEST(HostMigration_LobbyGoesOn)
{
	for (const bool crash : { false, true })
	{
		World w;
		w.Config.hostMigration = true;
		LobbySettings l;
		l.password = "x";
		CHECK(w.Fill(4, l));
		w.S[0]->StartMatch("go");
		w.Run(500);
		w.Forget();
		if (crash) { w.Net.SetOffline(World::Ip(0), true); }
		else { w.S[0]->Leave(); }
		CHECK(w.Until([&] { return w.S[1]->IsHost() && w.S[2]->IsActive() && w.S[3]->IsActive() && w.S[3]->GetMembers().size() == 3 && w.S[2]->FindMember(103) && w.S[2]->FindMember(103)->connected; }, 60000));
		CHECK(w.S[3]->GetLobby().phase == LobbyPhase::Lobby && w.S[3]->FindMember(101)->host);
		CHECK(w.Count(3, EventType::HostChanged) == 1);
		// the lobby is a real one: chat works and new people come in with the old password
		const size_t late = w.Add();
		CHECK(w.S[late]->Join(w.At(1), World::Me(8), "x") == Error::None);
		CHECK(w.Until([&] { return w.S[late]->IsActive(); }));
	}
}

TEST(Search_CodesAndQuickMatch)
{
	World w;
	for (int i = 0; i < 4; ++i) { w.Add(); }
	LobbySettings open, secret;
	open.name = "Aperta";
	open.mode = "duel";
	open.attributes["region"] = "eu";
	secret.visibility = Visibility::Private;
	w.S[0]->Host(open, World::Me(0));
	w.S[1]->Host(secret, World::Me(1));
	LanDirectory d(w.Net.Open(World::Ip(50), 0), "test");
	auto look = [&](const std::string& code) { d.Search(code); for (int i = 0; i < 60; ++i) { w.Run(16); d.Update(w.Net.GetNow()); } return d.GetResults(); };
	auto found = look("");
	CHECK(found.size() == 1 && found[0].name == "Aperta" && found[0].attributes.at("region") == "eu");
	std::string code = w.S[1]->GetLobby().code;
	for (char& c : code) { if (c >= 'A' && c <= 'Z') { c = char(c + 32); } }
	found = look(code);
	CHECK(found.size() == 1 && found[0].address == w.At(1));
	CHECK(look("ZZZZZZ").empty());

	auto play = [&](size_t i, const std::string& mode, const std::string& region)
	{
		LanDirectory finder(w.Net.Open(World::Ip(60 + i), 0), "test");
		QuickMatch q(*w.S[i], finder);
		QuickMatchRequest r;
		r.me = World::Me(i);
		r.create.mode = mode;
		r.required["region"] = region;
		r.create.attributes["region"] = region;
		CHECK(q.Start(r) == Error::None && q.Start(r) == Error::InvalidState);
		for (int k = 0; k < 1500 && q.GetState() != QuickMatchState::Done && q.GetState() != QuickMatchState::Failed; ++k) { w.Run(16); q.Update(w.Net.GetNow()); }
		return q.GetState();
	};
	CHECK(play(2, "duel", "eu") == QuickMatchState::Done && !w.S[2]->IsHost() && w.S[2]->GetLobby().name == "Aperta");
	CHECK(play(3, "duel", "us") == QuickMatchState::Done && w.S[3]->IsHost());
	CHECK(w.Count(2, EventType::JoinFailed) == 0);
}

TEST(Party_FollowsTheLeader)
{
	SimNetwork net;
	SessionConfig config;
	config.net.gameId = "test";
	Party leader(net.Open(1, 48000), config), friendly(net.Open(2, 48000), config);
	Session a(net.Open(1, DefaultPort), config), b(net.Open(2, DefaultPort), config), c(net.Open(3, DefaultPort), config);
	auto run = [&](int n) { for (int i = 0; i < n; ++i) { net.Advance(16); leader.Update(net.GetNow()); friendly.Update(net.GetNow()); a.Update(net.GetNow()); b.Update(net.GetNow()); c.Update(net.GetNow()); } };
	CHECK(leader.Create(World::Me(1)) == Error::None && friendly.Join({ 1, 48000 }, World::Me(2)) == Error::None);
	run(60);
	CHECK(friendly.GetGroup() != 0 && friendly.GetGroup() == leader.GetGroup());
	c.Host({}, World::Me(3));
	a.Join({ 3, DefaultPort }, World::Me(1, leader.GetGroup()));
	run(60);
	CHECK(leader.Bring({ 3, DefaultPort }) == Error::None && friendly.Bring({ 3, 1 }) == Error::NotHost);
	run(30);
	Party::Invitation i;
	CHECK(friendly.TakeInvitation(i) && i.lobby == Address({ 3, DefaultPort }) && !friendly.TakeInvitation(i));
	b.Join(i.lobby, World::Me(2, friendly.GetGroup()));
	run(60);
	CHECK(c.GetMembers().size() == 3 && c.FindMember(101)->team == c.FindMember(102)->team);
}

TEST(Chat_ChannelsAndLimits)
{
	World w;
	w.Config.textFilter = [](PlayerId, std::string& text) { WordFilter f; f.Add("brutto"); text = f.Apply(text); return text.find("http") == std::string::npos; };
	CHECK(w.Fill(4)); // teams: 0,2 against 1,3
	w.Run(100);
	w.Forget();
	w.S[1]->SendChat(channels::All, "ciao  brutto\n");
	w.S[2]->SendChatLine("/t solo noi", channels::All);
	w.S[3]->SendChatLine("/w P1 psst", channels::All);
	w.Run(300);
	CHECK(w.Count(0, EventType::Chat) == 2 && w.Count(1, EventType::Chat) == 2 && w.Count(2, EventType::Chat) == 2 && w.Count(3, EventType::Chat) == 2);
	CHECK(w.S[0]->GetHistory()[0].text == "ciao ******" && w.S[0]->GetHistory()[1].text == "solo noi");
	CHECK(w.S[1]->GetHistory()[1].text == "psst" && w.S[1]->GetHistory()[1].channel == channels::Private);
	w.Run(3000);
	w.Forget();
	w.S[1]->SendChat(channels::All, "http://x");
	w.Run(200);
	CHECK(w.Last(1, EventType::Refused)->error == Error::Rejected && w.Count(0, EventType::Chat) == 0);
	w.Run(6000);
	for (int i = 0; i < 20; ++i) { w.S[1]->SendChat(channels::All, "spam"); }
	w.Run(300);
	CHECK(w.Count(0, EventType::Chat) == 5 && w.Last(1, EventType::Refused)->error == Error::RateLimited);
	w.Forget();
	w.S[0]->Mute(103, true, false);
	w.S[3]->SendQuick(channels::All, 12, 34);
	w.Run(300);
	CHECK(w.Count(0, EventType::Chat) == 0 && w.Last(2, EventType::Chat)->chat.quickId == 12 && w.Last(2, EventType::Chat)->chat.quickValue == 34);
	w.S[2]->Report(101, "insulti");
	w.Run(300);
	const Event* report = w.Last(0, EventType::Reported);
	CHECK(report && report->player == 101 && report->other == 102 && report->text.find("spam") != std::string::npos);
	bool called = false;
	w.S[1]->OnCommand = [&](const std::string& name, const std::string& rest) { called = name == "dado" && rest == "20"; return called; };
	CHECK(w.S[1]->SendChatLine("/dado 20", 0) == Error::None && called && w.S[1]->SendChatLine("/boh", 0) == Error::NotFound);
}

TEST(Chat_Nearby)
{
	World w;
	CHECK(w.Fill(4));
	auto place = [&](PlayerId id, double x, bool alive = true) { Presence p; p.position = { x, 0, 0 }; p.placed = true; p.alive = alive; w.S[0]->SetPresence(id, p); };
	place(100, 0);
	place(101, 200);
	place(102, 1000);
	place(103, 3000);
	w.Forget();
	w.S[1]->SendChat(channels::Nearby, "normale");
	w.Run(200);
	CHECK(w.Last(0, EventType::Chat)->volume == 1.f && w.Last(2, EventType::Chat)->volume > 0.1f && w.Last(2, EventType::Chat)->volume < 0.6f && w.Count(3, EventType::Chat) == 0);
	w.Forget();
	w.S[1]->SendChat(channels::Nearby, "piano", 0, Loudness::Whisper);
	w.Run(200);
	CHECK(w.Count(0, EventType::Chat) == 1 && w.Count(2, EventType::Chat) == 0);
	w.S[1]->SendChat(channels::Nearby, "forte", 0, Loudness::Shout);
	w.Run(200);
	CHECK(w.Count(3, EventType::Chat) == 1);

	ChatRules& rules = w.S[0]->GetChatRules();
	auto heard = [&](size_t who) { w.Run(1500); w.Forget(); w.S[1]->SendVoice(channels::Nearby, Bytes(60, 7)); w.Run(200); return w.Count(who, EventType::Voice) == 1; };
	CHECK(heard(0) && heard(2) && !heard(3));
	rules.proximity.hearOpponents = false;
	CHECK(!heard(0) && !heard(2));
	rules.open = true;
	CHECK(heard(0));
	rules.open = false;
	rules.proximity.hearOpponents = true;
	rules.occlusion = [](const Vec3&, const Vec3& ear) { return ear.x == 0 ? 0.0 : 0.5; };
	CHECK(!heard(0) && heard(2));
	rules.occlusion = nullptr;
	rules.lifeRule = LifeRule::Separated;
	place(100, 0, false);
	CHECK(!heard(0) && heard(2));
	rules.lifeRule = LifeRule::OutMayListen;
	CHECK(heard(0));
	place(101, 200, false);
	CHECK(heard(0) && !heard(2)); // who is out does not talk to who is in play
	place(100, 0);
	CHECK(!heard(0));
	place(101, 200);
	w.S[2]->Mute(101, false, true);
	CHECK(heard(0) && !heard(2));
}

TEST(Chat_VoiceEdgeAndDeath)
{
	ChatRules r;
	r.proximity.refreshMs = 100;
	ChatPerson a, b;
	a.id = 1;
	b.id = 2;
	a.presence.placed = b.presence.placed = true;
	const ChatChannel& nearby = *r.Find(channels::Nearby);
	b.presence.position.x = 1550;
	CHECK(r.VoiceVolume(0, a, b, nearby, Loudness::Normal) == 0);
	b.presence.position.x = 1450;
	CHECK(r.VoiceVolume(50, a, b, nearby, Loudness::Normal) == 0);  // not measured again yet
	CHECK(r.VoiceVolume(100, a, b, nearby, Loudness::Normal) > 0);
	b.presence.position.x = 1550;
	CHECK(r.VoiceVolume(200, a, b, nearby, Loudness::Normal) > 0);  // on the edge it stays
	b.presence.position.x = 1700;
	CHECK(r.VoiceVolume(300, a, b, nearby, Loudness::Normal) == 0);
	b.presence.position.x = 100;
	r.lifeRule = LifeRule::Separated;
	CHECK(r.VoiceVolume(400, a, b, nearby, Loudness::Normal) == 1);
	a.presence.alive = false;
	CHECK(r.VoiceVolume(401, a, b, nearby, Loudness::Normal) == 0); // at once, in the middle of a word
	b.presence.earElsewhere = true;
	b.presence.ear.x = 99999;
	r.lifeRule = LifeRule::Everyone;
	CHECK(r.VoiceVolume(600, a, b, nearby, Loudness::Normal) == 0); // listens from somewhere else
}

TEST(Game_Messages)
{
	World w;
	w.Net.Conditions = { 40, 20, 0.05, 0.02 };
	CHECK(w.Fill(3));
	w.Forget();
	const Bytes big(30000, 9);
	CHECK(w.S[1]->SendToHost(3, big) == Error::None && w.S[0]->SendToAll(4, { 1 }) == Error::None && w.S[0]->SendTo(102, 5, { 2 }) == Error::None);
	CHECK(w.S[1]->SendToAll(4, { 1 }) == Error::NotHost && w.S[1]->SendToHost(1, Bytes(2000, 1), Delivery::Unreliable) == Error::InvalidArgument);
	w.Run(4000);
	for (size_t i = 0; i < 3; ++i) { if (!w.Last(i, EventType::GameMessage)) { std::printf("    nothing for %d, state %d, error %s\n", int(i), int(w.S[i]->GetState()), ToString(w.S[i]->GetLastError())); CHECK(false); return; } }
	CHECK(w.Last(0, EventType::GameMessage)->data == big && w.Last(0, EventType::GameMessage)->player == 101);
	CHECK(w.Count(1, EventType::GameMessage) == 1 && w.Count(2, EventType::GameMessage) == 2);
	CHECK(std::llabs(int64_t(w.S[2]->GetHostTime()) - int64_t(w.Net.GetNow())) < 25);
}

TEST(Attack_BrokenMessagesFromAMember)
{
	// a client that completes the handshake and then sends rubbish is thrown out, the others notice nothing
	World w(7);
	CHECK(w.Fill(3));
	std::mt19937 random(1);
	for (int round = 0; round < 300; ++round)
	{
		auto socket = w.Net.Open(0x0B000001, 5000);
		NetConfig config = w.Config.net;
		NetHost bad(*socket, config);
		const ConnectionId c = bad.Connect(w.At(0));
		for (int i = 0; i < 12; ++i)
		{
			w.Run(16);
			bad.Update(w.Net.GetNow());
			NetEvent e;
			while (bad.Poll(e))
			{
				if (e.type != NetEvent::Type::Message || e.data.size() != 17) { continue; }
				Bytes junk(random() % 200);
				for (uint8_t& b : junk) { b = uint8_t(random()); }
				if (!junk.empty()) { junk[0] = uint8_t(1 + random() % 11); }
				bad.Send(c, junk, random() % 2 ? Delivery::Reliable : Delivery::Unreliable);
			}
		}
	}
	w.Run(500);
	CHECK(w.S[0]->GetMembers().size() == 3 && w.S[1]->IsActive() && w.S[2]->IsActive());
}

TEST(Attack_MemberSendsRubbishAfterJoining)
{
	World w(8);
	CHECK(w.Fill(2));
	std::mt19937 random(2);
	int thrown = 0;
	for (int round = 0; round < 400; ++round)
	{
		auto socket = w.Net.Open(0x0B000001, 5000);
		NetHost bad(*socket, w.Config.net);
		const ConnectionId c = bad.Connect(w.At(0));
		bool in = false, out = false;
		for (int i = 0; i < 40 && !out; ++i)
		{
			w.Run(16);
			bad.Update(w.Net.GetNow());
			NetEvent e;
			while (bad.Poll(e))
			{
				if (e.type == NetEvent::Type::Disconnected) { out = true; continue; }
				if (e.type != NetEvent::Type::Message || e.data.empty()) { continue; }
				if (e.data[0] == 64)
				{
					ByteWriter j;
					j.U8(1).U64(900 + uint64_t(round)).Str("x").U64(0).U8(0).U32(0).U32(0).U32(0);
					bad.Send(c, j.Data, Delivery::Reliable);
				}
				in |= e.data[0] == 65;
			}
			if (in && !out)
			{
				Bytes junk(random() % 60);
				for (uint8_t& b : junk) { b = uint8_t(random() % 5 ? 0 : random()); }
				if (!junk.empty()) { junk[0] = uint8_t(random() % 12); }
				bad.Send(c, junk, Delivery::Reliable);
			}
		}
		CHECK(in);
		thrown += out;
		if (!out) { bad.Disconnect(c, Error::Cancelled); }
		w.Run(32);
	}
	CHECK(thrown > 300);
	w.Run(500);
	CHECK(w.S[0]->GetMembers().size() == 2 && w.S[1]->IsActive());
}

TEST(Attack_HostileHost)
{
	// the host is somebody's computer: what it sends must not break who joins
	std::mt19937 random(4);
	for (int round = 0; round < 1500; ++round)
	{
		SimNetwork net(static_cast<uint32_t>(round));
		auto socket = net.Open(1, 1);
		SessionConfig config;
		NetHost bad(*socket, config.net);
		bad.SetListening(true);
		Session victim(net.Open(2, 1), config);
		victim.Join({ 1, 1 }, World::Me(1));
		for (int i = 0; i < 20; ++i)
		{
			net.Advance(16);
			victim.Update(net.GetNow());
			bad.Update(net.GetNow());
			NetEvent e;
			while (bad.Poll(e))
			{
				if (e.type == NetEvent::Type::Connected) { Bytes hello(17, 1); hello[0] = 64; bad.Send(e.connection, hello, Delivery::Reliable); continue; }
				if (e.type != NetEvent::Type::Message) { continue; }
				ByteWriter welcome;
				welcome.U8(65).Blob(Bytes(16, 1));
				bad.Send(e.connection, welcome.Data, Delivery::Reliable);
				Bytes junk(1 + random() % 300);
				for (uint8_t& b : junk) { b = uint8_t(random() % 3 ? 0 : random()); }
				junk[0] = uint8_t(64 + random() % 8);
				bad.Send(e.connection, junk, Delivery::Reliable);
			}
		}
		CHECK(!victim.IsActive());
	}
}

TEST(Soak_FullLobbyOnABadNetwork)
{
	World w(11);
	w.Net.Conditions = { 75, 30, 0.03, 0.01 };
	LobbySettings l;
	l.maxPlayers = 16;
	CHECK(w.Fill(16, l));
	std::mt19937 random(6);
	for (int i = 0; i < 1500; ++i)
	{
		const size_t who = 1 + random() % 15;
		Session& s = *w.S[who];
		switch (random() % 7)
		{
		case 0: s.SetReady(random() % 2 == 0); break;
		case 1: s.SetTeam(static_cast<int>(random() % 2)); break;
		case 2: s.SetAttribute("k" + std::to_string(random() % 3), std::to_string(random() % 5)); break;
		case 3: s.SendChat(uint8_t(random() % 4), "messaggio"); break;
		case 4: s.SendVoice(channels::All, Bytes(80, 1)); break;
		case 5: w.Net.SetOffline(World::Ip(who), random() % 2 == 0); break;
		case 6: if (w.S[0]->GetLobby().phase == LobbyPhase::Lobby) { w.S[0]->StartMatch("m"); } else { w.S[0]->EndMatch(); } break;
		}
		w.Run(48);
	}
	for (size_t i = 0; i < 16; ++i) { w.Net.SetOffline(World::Ip(i), false); }
	w.Run(30000);
	for (size_t i = 1; i < 16; ++i)
	{
		if (!w.S[i]->IsActive()) { continue; } // away for more than a minute
		CHECK(w.S[i]->GetMembers().size() == w.S[0]->GetMembers().size());
		for (const Member& m : w.S[0]->GetMembers())
		{
			const Member* seen = w.S[i]->FindMember(m.id);
			CHECK(seen && seen->team == m.team && seen->ready == m.ready && seen->attributes == m.attributes && seen->connected == m.connected);
		}
	}
}

TEST(Join_ManySeedsOnBadNetworks)
{
	int failed = 0;
	for (uint32_t seed = 1; seed <= 300; ++seed)
	{
		World w(seed);
		w.Net.Conditions = seed % 2 ? SimConditions{ 75, 30, 0.03, 0.01 } : SimConditions{ 125, 80, 0.08, 0.05 };
		failed += !w.Fill(3);
	}
	CHECK(failed == 0);
}
