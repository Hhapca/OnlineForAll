#pragma once

#include "ofa/bytes.h"
#include "ofa/types.h"

#include <deque>
#include <functional>
#include <unordered_map>

/** Tools for the match itself. None of them needs a Session: they work with any network. */
namespace ofa
{
enum class HitShapeKind : uint8_t { Sphere, Capsule, Box };

/** A part of a body that can be hit. */
struct HitShape
{
	HitShapeKind kind = HitShapeKind::Sphere;
	Vec3 center;
	Quat rotation;
	/** Sphere: x = radius. Capsule: x = radius, z = half height, caps included, along the local z. Box: half sizes. */
	Vec3 size{ 1, 1, 1 };
	/** Free for the game: head, chest, leg. */
	uint32_t tag = 0;
};

struct RewindHit
{
	uint64_t entity = 0;
	uint32_t tag = 0;
	double distance = 0;
	Vec3 point;
};

/**
 * Lag compensation. The server records where everybody was; when a shot arrives it looks at the world as the shooter saw it.
 * A shooter with a slow connection can go back only maxRewindMs, so the others are not hit long after they took cover.
 */
class OFA_API LagCompensator
{
public:
	explicit LagCompensator(uint32_t maxRewindMs = 250) : MaxRewind(maxRewindMs) {}
	/** Server, at a steady pace (30-60 times a second), in order of time. The number and order of the shapes must not change. */
	void Record(uint64_t entity, uint64_t timeMs, const std::vector<HitShape>& shapes);
	/** Starts the story again: after a teleport or a respawn nobody may be hit half way. */
	void Reset(uint64_t entity) { Tracks.erase(entity); }
	void Clear() { Tracks.clear(); }
	/** The moment that will really be used for a request. */
	uint64_t ClampTime(uint64_t timeMs, uint64_t nowMs) const;
	bool GetShapes(uint64_t entity, uint64_t timeMs, std::vector<HitShape>& out) const;
	/** Entity 0 is nobody. Everybody the line meets, nearest first, each entity once with its nearest shape. The direction may have any length. */
	std::vector<RewindHit> Raycast(uint64_t timeMs, uint64_t nowMs, const Vec3& origin, const Vec3& direction, double maxDistance, uint64_t ignore = 0) const;

private:
	struct Frame { uint64_t time; std::vector<HitShape> shapes; };
	uint32_t MaxRewind;
	std::unordered_map<uint64_t, std::deque<Frame>> Tracks;
};

/** Where a line meets a shape (0 if it starts inside), below 0 if it does not. The direction must have length 1. */
OFA_API double RayShape(const Vec3& origin, const Vec3& direction, const HitShape& shape);

struct ActionRule
{
	/** The shortest time between two, for instance 60000 / rounds per minute. */
	double intervalMs = 0;
	/** Packets do not arrive at a steady pace: this many may arrive together, the average stays the same. */
	double burst = 3;
	/** Greatest distance between where the player is and where they say they are acting; 0: not checked. */
	double maxDistance = 0;
	/** How much a refusal weighs. */
	double weight = 1;
};

enum class Verdict : uint8_t { Allow, Deny, Disconnect };

/** Checks what the clients ask for. A refusal now and then is normal on a bad connection, many in a row are not. */
class OFA_API ActionGuard
{
public:
	/** Suspicion at which Disconnect is answered, and how much of it goes away each second. */
	double limit = 30, forgivenessPerSecond = 1;

	void SetRule(uint32_t action, const ActionRule& rule) { Rules[action] = rule; }
	/** An action without a rule is denied. */
	Verdict Check(PlayerId player, uint32_t action, uint64_t nowMs, double distance = 0);
	/** The game found something impossible by itself. */
	Verdict Suspect(PlayerId player, double weight, uint64_t nowMs);
	double GetSuspicion(PlayerId player, uint64_t nowMs) const;
	void Forget(PlayerId player);

private:
	struct Record { double score = 0; uint64_t at = 0; std::unordered_map<uint32_t, TokenBucket> buckets; };
	double Faded(const Record& r, uint64_t nowMs) const;
	std::unordered_map<uint32_t, ActionRule> Rules;
	std::unordered_map<PlayerId, Record> Records;
};

/** Which things are near enough to be worth sending. Flat: height does not count. */
class OFA_API InterestGrid
{
public:
	explicit InterestGrid(double cellSize) : Cell(cellSize > 0 ? cellSize : 1) {}
	void Set(uint64_t entity, const Vec3& position);
	void Remove(uint64_t entity);
	/** Entities within the radius, in order of number. */
	std::vector<uint64_t> Query(const Vec3& center, double radius) const;
	/**
	 * Updates what a viewer follows: in within `radius`, out only beyond `radius` x 1.15, so nothing flickers on the edge.
	 * `current` must be in order of number, as this function leaves it.
	 */
	void Update(const Vec3& viewer, double radius, std::vector<uint64_t>& current, std::vector<uint64_t>& entered, std::vector<uint64_t>& left) const;

private:
	int64_t Key(double x, double y) const;
	double Cell;
	std::unordered_map<uint64_t, Vec3> Positions;
	std::unordered_map<int64_t, std::vector<uint64_t>> Cells;
};

/**
 * A list that both sides keep the same by sending only the changes: holes in the walls, doors, things on the ground.
 * Who arrives late asks from revision 0 and gets everything. Send the changes with reliable messages.
 */
class OFA_API DeltaList
{
public:
	/** Server. */
	void Set(uint32_t id, const Bytes& value);
	void Remove(uint32_t id);
	void Clear();
	uint32_t GetRevision() const { return Revision; }
	/** What changed after a revision; empty if nothing did. */
	Bytes MakeDelta(uint32_t sinceRevision) const;

	/** Client. False: damaged, or made for a revision this list does not have; ask again from 0. */
	bool ApplyDelta(const Bytes& delta, std::vector<uint32_t>* changed = nullptr);

	const std::map<uint32_t, Bytes>& GetItems() const { return Items; }

private:
	std::map<uint32_t, Bytes> Items;
	std::map<uint32_t, uint32_t> Changed; /** id -> revision, removed ones too */
	uint32_t Revision = 0;
};
}
