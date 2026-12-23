#include "ofa/gameplay.h"

#include <algorithm>
#include <iterator>

namespace ofa
{
namespace
{
Vec3 Mix(const Vec3& a, const Vec3& b, double t) { return a + (b - a) * t; }
Quat Mix(const Quat& a, const Quat& b, double t)
{
	const double side = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w < 0 ? -1 : 1;
	Quat q{ a.x + (b.x * side - a.x) * t, a.y + (b.y * side - a.y) * t, a.z + (b.z * side - a.z) * t, a.w + (b.w * side - a.w) * t };
	const double n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
	if (n < 1e-9) { return a; }
	return { q.x / n, q.y / n, q.z / n, q.w / n };
}
double RaySphere(const Vec3& o, const Vec3& d, double r)
{
	const double b = o.Dot(d), c = o.Dot(o) - r * r;
	if (c <= 0) { return 0; }
	const double disc = b * b - c;
	if (b > 0 || disc < 0) { return -1; }
	return -b - std::sqrt(disc);
}
}

double RayShape(const Vec3& origin, const Vec3& direction, const HitShape& s)
{
	const Vec3 o = s.rotation.Unrotate(origin - s.center);
	const Vec3 d = s.rotation.Unrotate(direction);
	if (s.kind == HitShapeKind::Sphere) { return RaySphere(o, d, s.size.x); }
	if (s.kind == HitShapeKind::Box)
	{
		double in = 0, out = 1e300;
		const double os[3] = { o.x, o.y, o.z }, ds[3] = { d.x, d.y, d.z }, half[3] = { s.size.x, s.size.y, s.size.z };
		for (int i = 0; i < 3; ++i)
		{
			if (std::fabs(ds[i]) < 1e-12) { if (std::fabs(os[i]) > half[i]) { return -1; } continue; }
			double a = (-half[i] - os[i]) / ds[i], b = (half[i] - os[i]) / ds[i];
			if (a > b) { std::swap(a, b); }
			in = std::max(in, a);
			out = std::min(out, b);
			if (in > out) { return -1; }
		}
		return in;
	}
	const double r = s.size.x, half = std::max(0.0, s.size.z - r);
	const double sideC = o.x * o.x + o.y * o.y - r * r;
	if (sideC <= 0 && std::fabs(o.z) <= half) { return 0; }
	double best = -1;
	auto take = [&](double t) { if (t >= 0 && (best < 0 || t < best)) { best = t; } };
	const double a = d.x * d.x + d.y * d.y, b = o.x * d.x + o.y * d.y;
	if (a > 1e-12 && b * b - a * sideC >= 0)
	{
		const double t = (-b - std::sqrt(b * b - a * sideC)) / a;
		if (t >= 0 && std::fabs(o.z + d.z * t) <= half) { take(t); }
	}
	take(RaySphere({ o.x, o.y, o.z - half }, d, r));
	take(RaySphere({ o.x, o.y, o.z + half }, d, r));
	return best;
}

void LagCompensator::Record(uint64_t entity, uint64_t timeMs, const std::vector<HitShape>& shapes)
{
	auto& track = Tracks[entity];
	if (!track.empty() && (timeMs < track.back().time || shapes.size() != track.back().shapes.size())) { track.clear(); }
	if (!track.empty() && timeMs == track.back().time) { track.back().shapes = shapes; return; }
	track.push_back({ timeMs, shapes });
	// one frame older than the limit is kept: the limit itself falls between two frames
	while (track.size() > 2 && track[1].time + MaxRewind < timeMs) { track.pop_front(); }
}

uint64_t LagCompensator::ClampTime(uint64_t timeMs, uint64_t nowMs) const
{
	const uint64_t oldest = nowMs > MaxRewind ? nowMs - MaxRewind : 0;
	return std::min(nowMs, std::max(oldest, timeMs));
}

bool LagCompensator::GetShapes(uint64_t entity, uint64_t timeMs, std::vector<HitShape>& out) const
{
	const auto it = Tracks.find(entity);
	if (it == Tracks.end() || it->second.empty()) { return false; }
	const auto& track = it->second;
	if (timeMs < track.front().time) { return false; } // was not in the world yet
	const auto after = std::upper_bound(track.begin(), track.end(), timeMs, [](uint64_t t, const Frame& f) { return t < f.time; });
	const Frame& a = *(after - 1);
	out = a.shapes;
	if (after == track.end() || a.time == timeMs) { return true; }
	const double t = static_cast<double>(timeMs - a.time) / static_cast<double>(after->time - a.time);
	for (size_t i = 0; i < out.size(); ++i)
	{
		out[i].center = Mix(a.shapes[i].center, after->shapes[i].center, t);
		out[i].rotation = Mix(a.shapes[i].rotation, after->shapes[i].rotation, t);
		out[i].size = Mix(a.shapes[i].size, after->shapes[i].size, t);
	}
	return true;
}

std::vector<RewindHit> LagCompensator::Raycast(uint64_t timeMs, uint64_t nowMs, const Vec3& origin, const Vec3& direction, double maxDistance, uint64_t ignore) const
{
	std::vector<RewindHit> hits;
	const double length = direction.Length();
	if (!origin.IsFinite() || !direction.IsFinite() || !(length > 1e-9) || !std::isfinite(length) || !(maxDistance > 0)) { return hits; }
	const Vec3 d = direction * (1 / length);
	const uint64_t time = ClampTime(timeMs, nowMs);
	std::vector<HitShape> shapes;
	for (const auto& track : Tracks)
	{
		if (track.first == ignore || !GetShapes(track.first, time, shapes)) { continue; }
		RewindHit hit;
		hit.distance = -1;
		for (const HitShape& s : shapes)
		{
			const double t = RayShape(origin, d, s);
			if (t >= 0 && t <= maxDistance && (hit.distance < 0 || t < hit.distance)) { hit = { track.first, s.tag, t, origin + d * t }; }
		}
		if (hit.distance >= 0) { hits.push_back(hit); }
	}
	std::sort(hits.begin(), hits.end(), [](const RewindHit& a, const RewindHit& b) { return a.distance != b.distance ? a.distance < b.distance : a.entity < b.entity; });
	return hits;
}

double ActionGuard::Faded(const Record& r, uint64_t nowMs) const
{
	const double seconds = nowMs > r.at ? static_cast<double>(nowMs - r.at) / 1000.0 : 0;
	return std::max(0.0, r.score - seconds * forgivenessPerSecond);
}

Verdict ActionGuard::Suspect(PlayerId player, double weight, uint64_t nowMs)
{
	Record& r = Records[player];
	r.score = Faded(r, nowMs) + weight;
	r.at = std::max(r.at, nowMs);
	return r.score >= limit ? Verdict::Disconnect : Verdict::Deny;
}

Verdict ActionGuard::Check(PlayerId player, uint32_t action, uint64_t nowMs, double distance)
{
	const auto rule = Rules.find(action);
	if (rule == Rules.end()) { return Suspect(player, 1, nowMs); }
	const ActionRule& r = rule->second;
	bool good = !(r.maxDistance > 0) || distance <= r.maxDistance; // false for a distance that is not a number
	if (good && r.intervalMs > 0)
	{
		auto& buckets = Records[player].buckets;
		const auto bucket = buckets.try_emplace(action, 1000.0 / r.intervalMs, std::max(1.0, r.burst)).first;
		good = bucket->second.Take(nowMs);
	}
	return good ? Verdict::Allow : Suspect(player, r.weight, nowMs);
}

double ActionGuard::GetSuspicion(PlayerId player, uint64_t nowMs) const
{
	const auto it = Records.find(player);
	return it == Records.end() ? 0 : Faded(it->second, nowMs);
}

void ActionGuard::Forget(PlayerId player) { Records.erase(player); }

int64_t InterestGrid::Key(double x, double y) const
{
	const auto cell = [this](double v) { return static_cast<int32_t>(std::max(-2147483000.0, std::min(2147483000.0, std::floor(v / Cell)))); };
	return static_cast<int64_t>((static_cast<uint64_t>(static_cast<uint32_t>(cell(x))) << 32) | static_cast<uint32_t>(cell(y)));
}

void InterestGrid::Set(uint64_t entity, const Vec3& position)
{
	if (!position.IsFinite()) { return; }
	const auto it = Positions.find(entity);
	if (it != Positions.end())
	{
		if (Key(it->second.x, it->second.y) == Key(position.x, position.y)) { it->second = position; return; }
		Remove(entity);
	}
	Positions[entity] = position;
	Cells[Key(position.x, position.y)].push_back(entity);
}

void InterestGrid::Remove(uint64_t entity)
{
	const auto it = Positions.find(entity);
	if (it == Positions.end()) { return; }
	const auto cell = Cells.find(Key(it->second.x, it->second.y));
	auto& list = cell->second;
	list.erase(std::find(list.begin(), list.end(), entity));
	if (list.empty()) { Cells.erase(cell); }
	Positions.erase(it);
}

std::vector<uint64_t> InterestGrid::Query(const Vec3& center, double radius) const
{
	std::vector<uint64_t> out;
	if (!center.IsFinite() || !(radius >= 0)) { return out; }
	auto test = [&](uint64_t entity, const Vec3& p)
	{
		const double x = p.x - center.x, y = p.y - center.y;
		if (x * x + y * y <= radius * radius) { out.push_back(entity); }
	};
	const double across = 2 * radius / Cell + 2;
	if (across * across > static_cast<double>(Positions.size()) + 16)
	{
		for (const auto& p : Positions) { test(p.first, p.second); } // cheaper than visiting so many cells
	}
	else
	{
		for (double x = std::floor((center.x - radius) / Cell); x <= std::floor((center.x + radius) / Cell); ++x)
		{
			for (double y = std::floor((center.y - radius) / Cell); y <= std::floor((center.y + radius) / Cell); ++y)
			{
				const auto cell = Cells.find(Key((x + 0.5) * Cell, (y + 0.5) * Cell));
				if (cell == Cells.end()) { continue; }
				for (const uint64_t entity : cell->second) { test(entity, Positions.at(entity)); }
			}
		}
	}
	std::sort(out.begin(), out.end());
	return out;
}

void InterestGrid::Update(const Vec3& viewer, double radius, std::vector<uint64_t>& current, std::vector<uint64_t>& entered, std::vector<uint64_t>& left) const
{
	const std::vector<uint64_t> nearby = Query(viewer, radius);
	const std::vector<uint64_t> around = Query(viewer, radius * 1.15);
	std::vector<uint64_t> kept, next;
	entered.clear();
	left.clear();
	std::set_intersection(current.begin(), current.end(), around.begin(), around.end(), std::back_inserter(kept));
	std::set_difference(current.begin(), current.end(), kept.begin(), kept.end(), std::back_inserter(left));
	std::set_difference(nearby.begin(), nearby.end(), current.begin(), current.end(), std::back_inserter(entered));
	std::set_union(kept.begin(), kept.end(), nearby.begin(), nearby.end(), std::back_inserter(next));
	current = std::move(next);
}

void DeltaList::Set(uint32_t id, const Bytes& value)
{
	const auto it = Items.find(id);
	if (it != Items.end() && it->second == value) { return; }
	Items[id] = value;
	Changed[id] = ++Revision;
}

void DeltaList::Remove(uint32_t id) { if (Items.erase(id)) { Changed[id] = ++Revision; } }

void DeltaList::Clear()
{
	++Revision;
	for (const auto& item : Items) { Changed[item.first] = Revision; }
	Items.clear();
}

Bytes DeltaList::MakeDelta(uint32_t since) const
{
	if (since >= Revision) { return {}; }
	ByteWriter body;
	uint32_t count = 0;
	for (const auto& c : Changed)
	{
		if (c.second <= since) { continue; }
		const auto item = Items.find(c.first);
		if (item == Items.end() && since == 0) { continue; } // who starts from nothing need not hear of what is gone
		body.U32(c.first).Bool(item != Items.end());
		if (item != Items.end()) { body.Blob(item->second); }
		++count;
	}
	ByteWriter w;
	w.U32(since).U32(Revision).U32(count).Raw(body.Data.data(), body.Data.size());
	return w.Data;
}

bool DeltaList::ApplyDelta(const Bytes& delta, std::vector<uint32_t>* changed)
{
	if (delta.empty()) { return true; }
	ByteReader r(delta);
	const uint32_t since = r.U32(), revision = r.U32(), count = r.U32();
	if (!r.Ok() || revision < since || (since != 0 && since != Revision)) { return false; }
	// everything is read before anything changes: a damaged message leaves the list as it was
	std::map<uint32_t, Bytes> next = since == 0 ? std::map<uint32_t, Bytes>() : Items;
	std::vector<uint32_t> ids;
	for (uint32_t i = 0; i < count && r.Ok(); ++i)
	{
		const uint32_t id = r.U32();
		if (r.Bool()) { next[id] = r.Blob(r.Remaining()); }
		else { next.erase(id); }
		ids.push_back(id);
	}
	if (!r.Done()) { return false; }
	if (since == 0) { for (const auto& old : Items) { if (!next.count(old.first)) { ids.push_back(old.first); } } }
	Items = std::move(next);
	Changed.clear();
	for (const auto& item : Items) { Changed[item.first] = revision; }
	Revision = revision;
	if (changed) { *changed = std::move(ids); }
	return true;
}
}
