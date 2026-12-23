#pragma once

#include "ofa/config.h"

#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace ofa
{
/** Identifies a person or a bot. 0 is never valid. */
using PlayerId = uint64_t;
using Bytes = std::vector<uint8_t>;
using Attributes = std::map<std::string, std::string>;

/** Stable numbers: they travel on the network and may be stored. Only append. */
enum class Error : uint8_t
{
	None = 0,
	InvalidArgument = 1,
	InvalidState = 2,
	NotHost = 3,
	NetworkUnavailable = 4,
	Timeout = 5,
	VersionMismatch = 6,
	LobbyFull = 7,
	WrongPassword = 8,
	Banned = 9,
	Kicked = 10,
	AlreadyInLobby = 11,
	NotFound = 12,
	MatchInProgress = 13,
	RateLimited = 14,
	Rejected = 15,
	HostLeft = 16,
	Flood = 17,
	Protocol = 18,
	NotAllowed = 19,
	SendFailed = 20,
	Cancelled = 21,
	AuthFailed = 22,
	NotReady = 23,
	ConnectionLost = 24,
};

/** Stable identifier of an error, good for logs and as a key for translated texts. */
OFA_API const char* ToString(Error error);

/** An opaque network address. For UDP: a = IPv4 in host order, b = port. Other sockets use it as they like. */
struct Address
{
	uint64_t a = 0;
	uint64_t b = 0;
	bool IsValid() const { return a != 0 || b != 0; }
	bool operator==(const Address& o) const { return a == o.a && b == o.b; }
	bool operator!=(const Address& o) const { return !(*this == o); }
	bool operator<(const Address& o) const { return a != o.a ? a < o.a : b < o.b; }
};

struct Vec3
{
	double x = 0, y = 0, z = 0;
	Vec3 operator+(const Vec3& o) const { return { x + o.x, y + o.y, z + o.z }; }
	Vec3 operator-(const Vec3& o) const { return { x - o.x, y - o.y, z - o.z }; }
	Vec3 operator*(double s) const { return { x * s, y * s, z * s }; }
	double Dot(const Vec3& o) const { return x * o.x + y * o.y + z * o.z; }
	double Length() const { return std::sqrt(Dot(*this)); }
	bool IsFinite() const { return std::isfinite(x) && std::isfinite(y) && std::isfinite(z); }
};

struct Quat
{
	double x = 0, y = 0, z = 0, w = 1;
	Vec3 Rotate(const Vec3& v) const
	{
		const Vec3 q{ x, y, z };
		const Vec3 t{ 2 * (q.y * v.z - q.z * v.y), 2 * (q.z * v.x - q.x * v.z), 2 * (q.x * v.y - q.y * v.x) };
		return { v.x + w * t.x + (q.y * t.z - q.z * t.y), v.y + w * t.y + (q.z * t.x - q.x * t.z), v.z + w * t.z + (q.x * t.y - q.y * t.x) };
	}
	Vec3 Unrotate(const Vec3& v) const { return Quat{ -x, -y, -z, w }.Rotate(v); }
};

/** Allows `rate` operations a second, with bursts up to `burst`. */
class TokenBucket
{
public:
	TokenBucket(double rate = 10, double burst = 10) : Rate(rate), Burst(burst), Tokens(burst) {}
	bool Take(uint64_t nowMs, double cost = 1)
	{
		if (Started && nowMs > Last)
		{
			Tokens += static_cast<double>(nowMs - Last) * Rate / 1000.0;
			Tokens = Tokens > Burst ? Burst : Tokens;
		}
		if (!Started || nowMs > Last)
		{
			Last = nowMs;
		}
		Started = true;
		if (Tokens < cost)
		{
			return false;
		}
		Tokens -= cost;
		return true;
	}

private:
	double Rate, Burst, Tokens;
	uint64_t Last = 0;
	bool Started = false;
};
}
