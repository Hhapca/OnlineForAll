#pragma once

#include "ofa/socket.h"

#include <map>
#include <memory>
#include <random>
#include <set>

namespace ofa
{
struct SimConditions
{
	uint32_t latencyMs = 0;  /** one way */
	uint32_t jitterMs = 0;   /** up to this much more, at random: it also changes the order */
	double loss = 0;         /** 0..1 */
	double duplicate = 0;    /** 0..1 */
};

/**
 * A network inside the memory, with its own clock: the same seed gives the same story every time. For tests and for trying
 * a game with a bad connection. It must live longer than its sockets.
 */
class OFA_API SimNetwork
{
public:
	explicit SimNetwork(uint32_t seed = 1) : Random(seed) {}
	SimConditions Conditions;
	std::unique_ptr<IDatagramSocket> Open(uint32_t ip, uint16_t firstPort, uint16_t count = 1);
	void Advance(uint64_t ms) { Now += ms; }
	uint64_t GetNow() const { return Now; }
	/** Cuts a computer off, both ways. */
	void SetOffline(uint32_t ip, bool offline) { if (offline) { Offline.insert(ip); } else { Offline.erase(ip); } }
	uint64_t GetPacketsSent() const { return Sent; }
	uint64_t GetBytesSent() const { return SentBytes; }

private:
	friend class SimSocket;
	struct Packet { Address from; Bytes data; };
	bool Deliver(const Address& from, const Address& to, const uint8_t* data, size_t size);
	double Dice() { return std::uniform_real_distribution<double>(0, 1)(Random); }
	std::mt19937 Random;
	uint64_t Now = 1000;
	uint64_t Sent = 0, SentBytes = 0;
	std::set<uint64_t> Offline;
	/** For every open address, what is on its way, in order of arrival. */
	std::map<Address, std::multimap<uint64_t, Packet>> Boxes;
};
}
