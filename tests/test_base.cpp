#include "test.h"

using namespace ofa;

static std::string Hex(const Digest& d) { std::string s; char b[3]; for (uint8_t x : d) { std::snprintf(b, 3, "%02x", x); s += b; } return s; }
static Bytes B(const std::string& s) { return Bytes(s.begin(), s.end()); }

TEST(Crypto_KnownAnswers)
{
	// FIPS 180-2 and RFC 4231
	CHECK(Hex(Sha256(nullptr, 0)) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
	const Bytes abc = B("abc"), two = B("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"), million(1000000, 'a');
	CHECK(Hex(Sha256(abc.data(), abc.size())) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
	CHECK(Hex(Sha256(two.data(), two.size())) == "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
	CHECK(Hex(Sha256(million.data(), million.size())) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
	CHECK(Hex(HmacSha256(Bytes(20, 0x0b), B("Hi There"))) == "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7");
	CHECK(Hex(HmacSha256(Bytes(131, 0xaa), B("Test Using Larger Than Block-Size Key - Hash Key First"))) == "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54");
	CHECK(SecureRandom64() != SecureRandom64());
}

TEST(Bytes_RoundTripAndDamage)
{
	ByteWriter w;
	w.U8(7).U16(65535).U32(0xDEADBEEF).U64(0x0123456789ABCDEFull).F32(1.5f).F64(-2.25).Str("h\xC3\xA9llo").Blob({ 1, 2, 3 }).Attrs({ { "a", "b" } }).Bool(true);
	for (size_t cut = 0; cut <= w.Data.size(); ++cut)
	{
		ByteReader r(w.Data.data(), cut);
		const bool same = r.U8() == 7 && r.U16() == 65535 && r.U32() == 0xDEADBEEF && r.U64() == 0x0123456789ABCDEFull && r.F32() == 1.5f && r.F64() == -2.25
			&& r.Str(10) == "h\xC3\xA9llo" && r.Blob(3) == Bytes({ 1, 2, 3 }) && r.Attrs(4, 8, 8)["a"] == "b" && r.Bool();
		if (cut == w.Data.size()) { CHECK(same && r.Done()); break; }
		CHECK(!r.Done());
		if (cut < w.Data.size() - 6) { continue; }
	}
	ByteWriter lie;
	lie.U32(0xFFFFFFFF);
	ByteReader r(lie.Data);
	CHECK(r.Blob(0xFFFFFFFF).empty() && !r.Ok());
}

TEST(Address_Parse)
{
	Address a;
	CHECK(ParseAddress("192.168.1.20:5000", 1, a) && FormatAddress(a) == "192.168.1.20:5000");
	CHECK(ParseAddress("10.0.0.1", 47700, a) && a.b == 47700);
	for (const char* bad : { "", "1.2.3", "1.2.3.4.5", "256.1.1.1", "1.2.3.4:", "1.2.3.4:0", "1.2.3.4:70000", "a.b.c.d", "1.2.3.4:5x", "0.0.0.0:5" }) { CHECK(!ParseAddress(bad, 1, a)); }
}

TEST(Text_Clean)
{
	CHECK(CleanText("  hello \n\t world  ", 50) == "hello world");
	CHECK(CleanText("a\x01\x1b[31mb", 50) == "a[31mb");
	CHECK(CleanText("a\xE2\x80\xAE" "b", 50) == "ab");           // turns the direction of the writing
	CHECK(CleanText("\xC3\xA8\xF0\x9F\x98\x80z", 2) == "\xC3\xA8\xF0\x9F\x98\x80"); // counts characters, not bytes
	CHECK(CleanText("a\xFF\xC3", 50) == "a");
	CHECK(CleanText("\xC0\xAF\xED\xA0\x80", 50).empty());      // overlong, surrogate
	CHECK(CleanText("ab cd", 3) == "ab");
	std::string name, rest;
	CHECK(ParseCommand("/T  hello everybody", name, rest) && name == "t" && rest == "hello everybody");
	CHECK(ParseCommand("/help", name, rest) && rest.empty());
	CHECK(!ParseCommand("//x", name, rest) && !ParseCommand("/", name, rest) && !ParseCommand("x/", name, rest));
	WordFilter f;
	f.Add("Bad");
	CHECK(f.Apply("bad, BAD! badge") == "***, ***! badge");
}

TEST(Teams_Balance)
{
	const auto count = [](const std::map<PlayerId, int>& t, int team) { int n = 0; for (auto& e : t) { n += e.second == team; } return n; };
	std::vector<TeamCandidate> p;
	for (uint64_t i = 1; i <= 10; ++i) { p.push_back({ i, i <= 4 ? 7u : i <= 6 ? 8u : 0u, double(i) }); }
	auto t = BalanceTeams(p, 2);
	CHECK(count(t, 0) == 5 && count(t, 1) == 5);
	CHECK(t[1] == t[2] && t[2] == t[3] && t[3] == t[4] && t[5] == t[6]);
	// always equal, whatever the groups
	std::mt19937 random(5);
	for (int round = 0; round < 3000; ++round)
	{
		p.clear();
		const uint64_t n = random() % 20;
		const int teams = 1 + static_cast<int>(random() % 5);
		for (uint64_t i = 1; i <= n; ++i) { p.push_back({ i, random() % 5, double(random() % 100) }); }
		t = BalanceTeams(p, teams);
		CHECK(t.size() == n);
		int least = 99, most = 0;
		for (int k = 0; k < teams; ++k) { least = std::min(least, count(t, k)); most = std::max(most, count(t, k)); }
		CHECK(most - least <= 1);
	}
	CHECK(BalanceTeams(p, 0).empty());
}

TEST(Net_ReliableOnBadNetworks)
{
	for (const SimConditions& c : { SimConditions{ 15, 0, 0, 0 }, SimConditions{ 75, 20, 0.03, 0.01 }, SimConditions{ 125, 60, 0.08, 0.05 }, SimConditions{ 100, 100, 0.3, 0.2 } })
	{
		SimNetwork net(42);
		net.Conditions = c;
		auto sa = net.Open(1, 10), sb = net.Open(2, 10);
		NetConfig config;
		NetHost a(*sa, config), b(*sb, config);
		b.SetListening(true);
		const ConnectionId toB = a.Connect({ 2, 10 });
		ConnectionId toA = 0;
		uint32_t got = 0, sent = 0;
		bool inOrder = true;
		for (int i = 0; i < 6000 && got < 300; ++i)
		{
			net.Advance(10);
			a.Update(net.GetNow());
			b.Update(net.GetNow());
			NetEvent e;
			while (a.Poll(e)) { CHECK(e.type == NetEvent::Type::Connected); toA = 1; }
			if (toA && sent < 300)
			{
				ByteWriter w;
				w.U32(sent);
				w.Data.resize(4 + (sent * 37) % 5000, uint8_t(sent));
				if (a.Send(toB, w.Data, Delivery::Reliable)) { ++sent; }
			}
			while (b.Poll(e))
			{
				if (e.type != NetEvent::Type::Message) { continue; }
				ByteReader r(e.data);
				inOrder &= r.U32() == got && e.data.size() == 4 + (got * 37) % 5000 && (e.data.size() == 4 || e.data.back() == uint8_t(got));
				++got;
			}
		}
		CHECK(got == 300);
		CHECK(inOrder);
		const int64_t clock = int64_t(a.GetRemoteTime(toB)) - int64_t(net.GetNow());
		CHECK(std::llabs(clock) <= int64_t(c.jitterMs / 2 + 12));
	}
}

TEST(Net_TimeoutVersionAndLimit)
{
	SimNetwork net;
	auto s1 = net.Open(1, 1), s2 = net.Open(2, 1), s3 = net.Open(3, 1);
	NetConfig config;
	config.maxConnections = 1;
	NetHost host(*s1, config);
	host.SetListening(true);
	NetConfig other = config;
	other.gameVersion = 2;
	NetHost old(*s2, other), nobody(*s3, config);
	old.Connect({ 1, 1 });
	nobody.Connect({ 9, 9 });
	auto run = [&](std::vector<NetHost*> hosts, uint64_t ms) { for (uint64_t t = 0; t < ms; t += 10) { net.Advance(10); for (NetHost* h : hosts) { h->Update(net.GetNow()); } } };
	run({ &host, &old, &nobody }, 6000);
	NetEvent e;
	CHECK(old.Poll(e) && e.type == NetEvent::Type::Disconnected && e.reason == Error::VersionMismatch);
	CHECK(nobody.Poll(e) && e.reason == Error::Timeout);
	CHECK(!host.Poll(e));
	auto s4 = net.Open(4, 1), s5 = net.Open(5, 1);
	NetHost first(*s4, config), second(*s5, config);
	first.Connect({ 1, 1 });
	run({ &host, &first }, 500);
	second.Connect({ 1, 1 });
	run({ &host, &first, &second }, 500);
	CHECK(first.Poll(e) && e.type == NetEvent::Type::Connected);
	CHECK(second.Poll(e) && e.reason == Error::LobbyFull);
	net.SetOffline(4, true);
	run({ &host, &first }, 11000);
	bool lost = false;
	while (host.Poll(e)) { lost |= e.type == NetEvent::Type::Disconnected && e.reason == Error::ConnectionLost; }
	CHECK(lost && first.Poll(e) && e.reason == Error::ConnectionLost);
}

TEST(Net_GarbageDoesNoHarm)
{
	SimNetwork net(3);
	auto s1 = net.Open(1, 1), s2 = net.Open(2, 1), s3 = net.Open(3, 1);
	NetConfig config;
	NetHost host(*s1, config), good(*s2, config);
	host.SetListening(true);
	host.OnDiscover = [](const std::string&, Bytes& a) { a.assign(100, 1); return true; };
	const ConnectionId c = good.Connect({ 1, 1 });
	std::mt19937 random(9);
	const uint32_t magic = PacketMagic(config.gameId);
	uint32_t got = 0;
	Bytes captured;
	for (int i = 0; i < 20000; ++i)
	{
		Bytes junk(random() % 1300);
		for (uint8_t& b : junk) { b = uint8_t(random()); }
		if (junk.size() > 5 && i % 4) { for (int k = 0; k < 4; ++k) { junk[size_t(k)] = uint8_t(magic >> (8 * k)); } junk[4] = uint8_t(random() % 11); }
		s3->Send({ 1, 1 }, junk.data(), junk.size());
		if (i % 20) { continue; }
		net.Advance(10);
		good.Send(c, { 1, 2, 3 }, Delivery::Reliable);
		good.Update(net.GetNow());
		host.Update(net.GetNow());
		NetEvent e;
		while (good.Poll(e)) { CHECK(e.type == NetEvent::Type::Connected); }
		while (host.Poll(e)) { got += e.type == NetEvent::Type::Message && e.data == Bytes({ 1, 2, 3 }); CHECK(e.type != NetEvent::Type::Disconnected); }
	}
	CHECK(got > 900);
}

TEST(Net_FloodIsCutOff)
{
	SimNetwork net;
	auto s1 = net.Open(1, 1), s2 = net.Open(2, 1);
	NetConfig config;
	NetHost host(*s1, config), bad(*s2, config);
	host.SetListening(true);
	const ConnectionId c = bad.Connect({ 1, 1 });
	bool cut = false;
	NetEvent e;
	for (int i = 0; i < 2000 && !cut; ++i)
	{
		net.Advance(5);
		for (int k = 0; k < 20; ++k) { bad.Send(c, Bytes(900, 1), Delivery::Unreliable); }
		bad.Update(net.GetNow());
		host.Update(net.GetNow());
		while (host.Poll(e)) { cut |= e.type == NetEvent::Type::Disconnected && e.reason == Error::Flood; }
	}
	CHECK(cut);
}

TEST(Udp_RealSockets)
{
	auto s1 = OpenUdpSocket(0), s2 = OpenUdpSocket(0);
	CHECK(s1 && s2);
	if (!s1 || !s2) { return; }
	CHECK(!OpenUdpSocket(s1->GetPort())); // taken
	NetConfig config;
	NetHost host(*s1, config), client(*s2, config);
	host.SetListening(true);
	const ConnectionId c = client.Connect({ 0x7F000001, s1->GetPort() });
	const Bytes big(50000, 42);
	bool sent = false, got = false;
	const uint64_t start = SteadyNowMs();
	while (!got && SteadyNowMs() - start < 5000)
	{
		client.Update(SteadyNowMs());
		host.Update(SteadyNowMs());
		NetEvent e;
		while (client.Poll(e)) { sent |= client.Send(c, big, Delivery::Reliable); }
		while (host.Poll(e)) { got |= e.type == NetEvent::Type::Message && e.data == big; }
	}
	CHECK(sent && got);
}
