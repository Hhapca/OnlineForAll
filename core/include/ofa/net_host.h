#pragma once

#include "ofa/crypto.h"
#include "ofa/socket.h"

#include <deque>
#include <functional>
#include <map>
#include <memory>

namespace ofa
{
using ConnectionId = uint32_t;

struct NetConfig
{
	/** Different games never hear each other. */
	std::string gameId = "game";
	/** Different versions refuse each other with Error::VersionMismatch. */
	uint32_t gameVersion = 1;
	uint32_t maxConnections = 64;
	uint32_t connectTimeoutMs = 5000;
	uint32_t timeoutMs = 10000;
	uint32_t keepAliveMs = 250;
	/** The biggest reliable message. */
	uint32_t maxMessageBytes = 64 * 1024;
	/** Reliable data waiting for one receiver; beyond this the connection is closed. */
	uint32_t maxQueuedBytes = 1024 * 1024;
	/** From one sender; the excess is dropped, and who insists is disconnected. */
	uint32_t maxPacketsPerSecond = 600;
};

enum class Delivery : uint8_t { Unreliable, Reliable };

struct NetEvent
{
	enum class Type : uint8_t { Connected, Disconnected, Message };
	Type type = Type::Message;
	ConnectionId connection = 0;
	Error reason = Error::None;
	Delivery delivery = Delivery::Reliable;
	Bytes data;
};

struct NetStats
{
	uint32_t rttMs = 0;
	double loss = 0; /** estimate of what does not arrive from the other side, 0..1 */
	uint64_t bytesSent = 0, bytesReceived = 0;
};

/**
 * Connections over a datagram socket: a handshake that forged addresses cannot pass, reliable messages in order and of any
 * size up to a limit, unreliable ones, timeouts, limits against floods. Can listen and connect at the same time.
 * One thread: call Update often (every frame), then Poll until it says false.
 */
class OFA_API NetHost
{
public:
	/** Unreliable messages must fit one packet. */
	static constexpr size_t MaxUnreliable = 1024;

	NetHost(IDatagramSocket& socket, const NetConfig& config);
	~NetHost();
	NetHost(const NetHost&) = delete;
	NetHost& operator=(const NetHost&) = delete;

	void SetListening(bool listening) { Listening = listening; }
	ConnectionId Connect(const Address& to);
	/** Tells the other side and forgets the connection at once; no Disconnected event here. */
	void Disconnect(ConnectionId id, Error reason);
	bool Send(ConnectionId id, const Bytes& message, Delivery delivery);
	void Update(uint64_t nowMs);
	/** Sends now what is waiting, without the next Update. */
	void Flush();
	bool Poll(NetEvent& out);

	NetStats GetStats(ConnectionId id) const;
	Address GetAddress(ConnectionId id) const;
	/** The clock of the other side now, as passed to its Update. 0 if not known yet. */
	uint64_t GetRemoteTime(ConnectionId id) const;

	/** Answers who looks for games: gets the code asked for ("" = any), fills the answer; false = stay silent. */
	std::function<bool(const std::string& code, Bytes& answer)> OnDiscover;

private:
	struct Connection;
	Connection* Find(ConnectionId id) const;
	void Receive(const Address& from, const Bytes& packet);
	void ReceiveData(Connection& c, const uint8_t* data, size_t size);
	bool TakeReliable(Connection& c, uint32_t seq, bool last, Bytes&& data);
	void SendPending(Connection& c);
	void Drop(ConnectionId id, Error reason, bool tellOther);
	void SendGoodbye(const Address& to, uint64_t token, Error reason);
	Digest Cookie(const Address& from, uint64_t salt, uint64_t bucket) const;
	void SendRaw(Connection* c, const Address& to, const Bytes& packet);

	IDatagramSocket& Socket;
	NetConfig Config;
	uint32_t Magic;
	Bytes Secret;
	bool Listening = false;
	uint64_t Now = 0;
	ConnectionId NextId = 1;
	std::map<ConnectionId, std::unique_ptr<Connection>> Connections;
	std::map<uint64_t, ConnectionId> ByToken;
	std::deque<NetEvent> Events;
};

/** The first bytes of every packet of a game. */
OFA_API uint32_t PacketMagic(const std::string& gameId);
/** A question for the games nearby, and the reading of the answer. */
OFA_API Bytes MakeDiscoverRequest(const std::string& gameId, uint32_t nonce, const std::string& code);
OFA_API bool ReadDiscoverAnswer(const std::string& gameId, uint32_t nonce, const Bytes& packet, Bytes& answer);
}
