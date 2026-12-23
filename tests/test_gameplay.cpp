#include "test.h"

#include <chrono>

using namespace ofa;

TEST(Gameplay_Shapes)
{
	const Vec3 x{ 1, 0, 0 };
	auto hit = [&](HitShape s, Vec3 from) { return RayShape(from, x, s); };
	HitShape sphere{ HitShapeKind::Sphere, { 10, 0, 0 }, {}, { 2, 0, 0 }, 0 };
	CHECK(std::fabs(hit(sphere, {}) - 8) < 1e-9 && hit(sphere, { 0, 2.1, 0 }) < 0 && hit(sphere, { 20, 0, 0 }) < 0 && hit(sphere, { 10, 0, 0 }) == 0);
	HitShape box{ HitShapeKind::Box, { 10, 0, 0 }, {}, { 1, 2, 3 }, 0 };
	CHECK(std::fabs(hit(box, {}) - 9) < 1e-9 && hit(box, { 0, 2.1, 0 }) < 0 && hit(box, { 12, 0, 0 }) < 0);
	box.rotation = { 0, 0, std::sin(0.785398163397), std::cos(0.785398163397) }; // a quarter turn
	CHECK(std::fabs(hit(box, {}) - 8) < 1e-6);
	HitShape capsule{ HitShapeKind::Capsule, { 10, 0, 0 }, {}, { 1, 0, 4 }, 0 };
	CHECK(std::fabs(hit(capsule, {}) - 9) < 1e-9 && std::fabs(hit(capsule, { 0, 0, 3.5 }) - (10 - std::sqrt(0.75))) < 1e-9 && hit(capsule, { 0, 0, 4.1 }) < 0);
	capsule.rotation = { 0, std::sin(0.785398163397), 0, std::cos(0.785398163397) }; // lying along x
	CHECK(std::fabs(hit(capsule, {}) - 6) < 1e-6);
}

TEST(Gameplay_LagCompensation)
{
	LagCompensator lag(250);
	// somebody runs sideways at 5 m a second; units are centimetres
	auto at = [](uint64_t t) { return HitShape{ HitShapeKind::Sphere, { 1000, 0.5 * double(t), 0 }, {}, { 30, 0, 0 }, 1 }; };
	for (uint64_t t = 0; t <= 2000; t += 33) { lag.Record(7, t, { at(t) }); }
	const uint64_t now = 1980;
	for (const uint64_t late : { 0u, 40u, 150u, 250u })
	{
		const uint64_t seen = now - late;
		const Vec3 aim = at(seen).center;
		const auto hits = lag.Raycast(seen, now, {}, aim, 5000);
		CHECK(hits.size() == 1 && hits[0].entity == 7 && hits[0].tag == 1);
	}
	CHECK(lag.Raycast(now - 150, now, {}, at(now).center, 5000).empty());          // where they are now is not where they were
	CHECK(lag.Raycast(now - 1000, now, {}, at(now - 1000).center, 5000).empty());  // too long ago
	CHECK(lag.Raycast(now, now, {}, at(now).center, 5000, 7).empty() && lag.Raycast(now, now, {}, at(now).center, 500).empty());
	CHECK(lag.Raycast(now, now, {}, {}, 5000).empty() && lag.Raycast(now, now, {}, { NAN, 0, 0 }, 5000).empty());
	lag.Reset(7);
	lag.Record(7, 1990, { at(0) });
	std::vector<HitShape> none;
	CHECK(!lag.GetShapes(7, 1980, none)); // was not there before the respawn
}

TEST(Gameplay_LagCompensationSpeed)
{
	LagCompensator lag(1000);
	std::vector<HitShape> body(16);
	for (uint64_t t = 0; t <= 1000; t += 33) { for (uint64_t e = 1; e <= 10; ++e) { for (auto& s : body) { s.center = { double(e * 100), double(t), 0 }; } lag.Record(e, t, body); } }
	const auto start = std::chrono::steady_clock::now();
	size_t hits = 0;
	for (int i = 0; i < 1000; ++i) { hits += lag.Raycast(500, 1000, { -100, 500, 0 }, { 1, 0, 0 }, 5000).size(); }
	const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count() / 1000;
	std::printf("    a shot among 10 players with 16 shapes each: %.1f microseconds\n", us);
	CHECK(hits == 10000 && us < 500);
}

TEST(Gameplay_ActionGuard)
{
	ActionGuard g;
	g.SetRule(1, { 75, 3, 200, 1 });
	int allowed = 0;
	uint64_t now = 1000;
	for (int i = 0; i < 100; ++i, now += 75) { allowed += g.Check(5, 1, now + (i % 3) * 20, 50) == Verdict::Allow; }
	CHECK(allowed == 100); // an honest player on an uneven connection is never refused
	allowed = 0;
	Verdict last = Verdict::Allow;
	for (int i = 0; i < 200 && last != Verdict::Disconnect; ++i, now += 20) { last = g.Check(5, 1, now, 50); allowed += last == Verdict::Allow; }
	CHECK(last == Verdict::Disconnect && allowed < 25);
	CHECK(g.Check(6, 1, now, 201) == Verdict::Deny && g.Check(6, 1, now, NAN) == Verdict::Deny && g.Check(6, 99, now) == Verdict::Deny);
	CHECK(g.GetSuspicion(6, now) == 3 && g.GetSuspicion(6, now + 5000) == 0);
}

TEST(Gameplay_Interest)
{
	InterestGrid g(1000);
	std::mt19937 random(3);
	std::map<uint64_t, Vec3> all;
	auto where = [&] { return Vec3{ double(random() % 20000) - 10000, double(random() % 20000) - 10000, 0 }; };
	for (uint64_t i = 0; i < 2000; ++i) { all[i] = where(); g.Set(i, all[i]); }
	for (int round = 0; round < 200; ++round)
	{
		const uint64_t moved = random() % 2000;
		if (round % 5 == 0) { all.erase(moved); g.Remove(moved); }
		else { all[moved] = where(); g.Set(moved, all[moved]); }
		const Vec3 c = where();
		const double radius = 200 + random() % 6000;
		std::vector<uint64_t> right;
		for (auto& e : all) { if (std::hypot(e.second.x - c.x, e.second.y - c.y) <= radius) { right.push_back(e.first); } }
		CHECK(g.Query(c, radius) == right);
	}
	InterestGrid h(100);
	std::vector<uint64_t> follows, in, out;
	h.Set(1, { 100, 0, 0 });
	h.Update({}, 100, follows, in, out);
	CHECK(in.size() == 1);
	h.Set(1, { 110, 0, 0 });
	h.Update({}, 100, follows, in, out);
	CHECK(follows.size() == 1 && in.empty() && out.empty());
	h.Set(1, { 120, 0, 0 });
	h.Update({}, 100, follows, in, out);
	CHECK(follows.empty() && out.size() == 1);
}

TEST(Gameplay_DeltaList)
{
	DeltaList server, early;
	std::mt19937 random(8);
	for (int i = 0; i < 2000; ++i)
	{
		const uint32_t id = random() % 50;
		if (random() % 4 == 0) { server.Remove(id); }
		else { server.Set(id, Bytes(random() % 10, uint8_t(random()))); }
		if (i == 1000) { server.Clear(); }
		if (random() % 7 == 0) { CHECK(early.ApplyDelta(server.MakeDelta(early.GetRevision()))); CHECK(early.GetItems() == server.GetItems()); }
	}
	early.ApplyDelta(server.MakeDelta(early.GetRevision()));
	DeltaList late;
	CHECK(late.ApplyDelta(server.MakeDelta(0)) && late.GetItems() == server.GetItems() && late.GetRevision() == server.GetRevision());
	const uint32_t before = late.GetRevision();
	server.Set(1, { 1, 2, 3 });
	server.Set(2, { 9 });
	Bytes delta = server.MakeDelta(before);
	for (size_t cut = 1; cut < delta.size(); ++cut) { DeltaList copy = late; CHECK(!copy.ApplyDelta(Bytes(delta.begin(), delta.begin() + std::ptrdiff_t(cut))) && copy.GetItems() == late.GetItems()); }
	CHECK(late.ApplyDelta(delta) && !late.ApplyDelta(delta));
}
