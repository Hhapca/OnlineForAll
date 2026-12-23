#include "ofa/net_host.h"

#include "ofa/bytes.h"

#include <algorithm>

namespace ofa
{
namespace
{
constexpr uint8_t ProtocolVersion = 1;
enum PacketType : uint8_t { DiscoverRequest = 1, DiscoverAnswer, ConnectRequest, Challenge, Confirm, Accept, Refuse, Goodbye, Data };
constexpr size_t MaxPacket = 1200;
constexpr size_t FragmentSize = 1024;
constexpr size_t DiscoverSize = 512; // an answer is never bigger than its question: useless for amplified attacks
constexpr size_t RequestSize = 64;
constexpr uint32_t Window = 64;
constexpr uint16_t NoEcho = 0xFFFF;
constexpr uint64_t CookieBucketMs = 10000;
constexpr size_t MaxPacketsPerUpdate = 8192;

ByteWriter Begin(uint32_t magic, PacketType type)
{
	ByteWriter w;
	w.U32(magic).U8(type);
	return w;
}
void Pad(Bytes& packet, size_t size) { if (packet.size() < size) { packet.resize(size, 0); } }
}

uint32_t PacketMagic(const std::string& gameId)
{
	const std::string text = "OnlineForAll/" + std::to_string(ProtocolVersion) + "/" + gameId;
	const Digest d = Sha256(reinterpret_cast<const uint8_t*>(text.data()), text.size());
	return uint32_t(d[0]) | uint32_t(d[1]) << 8 | uint32_t(d[2]) << 16 | uint32_t(d[3]) << 24;
}

Bytes MakeDiscoverRequest(const std::string& gameId, uint32_t nonce, const std::string& code)
{
	ByteWriter w = Begin(PacketMagic(gameId), DiscoverRequest);
	w.U32(nonce).Str(code.substr(0, 32));
	Pad(w.Data, DiscoverSize);
	return w.Data;
}

bool ReadDiscoverAnswer(const std::string& gameId, uint32_t nonce, const Bytes& packet, Bytes& answer)
{
	ByteReader r(packet);
	if (r.U32() != PacketMagic(gameId) || r.U8() != DiscoverAnswer || r.U32() != nonce) { return false; }
	answer = r.Blob(DiscoverSize);
	return r.Done();
}

struct NetHost::Connection
{
	struct Fragment { uint32_t seq; bool last; bool acked; int sends; uint64_t sentAt; Bytes data; };
	struct Incoming { bool last; Bytes data; };

	ConnectionId id = 0;
	Address address;
	bool connecting = false;
	uint64_t salt = 0, token = 0;
	Digest cookie{};
	bool hasCookie = false;
	uint64_t startedAt = 0, lastTry = 0, lastHeard = 0, lastSent = 0;
	bool everSent = false;

	uint32_t nextPacket = 1;
	uint32_t highestPacket = 0;
	uint64_t packetBits = 0;
	uint64_t packetsHeard = 0;

	std::deque<Fragment> out;
	size_t outBytes = 0;
	uint32_t nextOut = 1;
	uint32_t expected = 1;
	std::map<uint32_t, Incoming> early;
	Bytes assembly;
	std::vector<Bytes> unreliable;
	bool ackDue = false;

	uint32_t echo = 0;
	uint64_t echoAt = 0;
	bool hasEcho = false;
	double rtt = 100, rttVar = 50;
	bool hasRtt = false;

	uint64_t remoteBase = 0, remoteAt = 0;
	uint32_t remoteRtt = 0xFFFFFFFF;
	bool hasRemote = false;

	TokenBucket packets{ 600, 1200 };
	uint32_t excess = 0;
	uint64_t excessSince = 0;
	NetStats stats;
};

NetHost::NetHost(IDatagramSocket& socket, const NetConfig& config)
	: Socket(socket), Config(config), Magic(PacketMagic(config.gameId)), Secret(32)
{
	SecureRandom(Secret.data(), Secret.size());
}

NetHost::~NetHost() = default;

NetHost::Connection* NetHost::Find(ConnectionId id) const
{
	const auto it = Connections.find(id);
	return it == Connections.end() ? nullptr : it->second.get();
}

void NetHost::SendRaw(Connection* c, const Address& to, const Bytes& packet)
{
	Socket.Send(to, packet.data(), packet.size());
	if (c) { c->stats.bytesSent += packet.size(); }
}

ConnectionId NetHost::Connect(const Address& to)
{
	auto c = std::make_unique<Connection>();
	c->id = NextId++;
	c->address = to;
	c->connecting = true;
	c->salt = SecureRandom64();
	c->startedAt = 0; // counted from the next Update
	c->packets = TokenBucket(Config.maxPacketsPerSecond, Config.maxPacketsPerSecond * 2.0);
	const ConnectionId id = c->id;
	Connections[id] = std::move(c);
	return id;
}

void NetHost::Disconnect(ConnectionId id, Error reason)
{
	Connection* c = Find(id);
	if (!c) { return; }
	SendPending(*c);
	if (!c->connecting)
	{
		for (int i = 0; i < 3; ++i) { SendGoodbye(c->address, c->token, reason); }
		ByToken.erase(c->token);
	}
	Connections.erase(id);
}

void NetHost::Drop(ConnectionId id, Error reason, bool tellOther)
{
	Connection* c = Find(id);
	if (!c) { return; }
	if (!c->connecting)
	{
		if (tellOther) { SendGoodbye(c->address, c->token, reason); }
		ByToken.erase(c->token);
	}
	Connections.erase(id);
	NetEvent e;
	e.type = NetEvent::Type::Disconnected;
	e.connection = id;
	e.reason = reason;
	Events.push_back(std::move(e));
}

void NetHost::SendGoodbye(const Address& to, uint64_t token, Error reason)
{
	ByteWriter w = Begin(Magic, Goodbye);
	w.U64(token).U8(static_cast<uint8_t>(reason));
	SendRaw(nullptr, to, w.Data);
}

Digest NetHost::Cookie(const Address& from, uint64_t salt, uint64_t bucket) const
{
	ByteWriter w;
	w.U64(from.a).U64(from.b).U64(salt).U64(bucket);
	return HmacSha256(Secret, w.Data);
}

bool NetHost::Send(ConnectionId id, const Bytes& message, Delivery delivery)
{
	Connection* c = Find(id);
	if (!c || c->connecting) { return false; }
	if (delivery == Delivery::Unreliable)
	{
		if (message.size() > MaxUnreliable || c->unreliable.size() >= 256) { return false; }
		c->unreliable.push_back(message);
		return true;
	}
	if (message.size() > Config.maxMessageBytes) { return false; }
	if (c->outBytes + message.size() > Config.maxQueuedBytes)
	{
		Drop(id, Error::SendFailed, true);
		return false;
	}
	size_t at = 0;
	do
	{
		const size_t n = std::min(FragmentSize, message.size() - at);
		Connection::Fragment f{ c->nextOut++, at + n == message.size(), false, 0, 0, Bytes(message.begin() + static_cast<std::ptrdiff_t>(at), message.begin() + static_cast<std::ptrdiff_t>(at + n)) };
		c->outBytes += n;
		c->out.push_back(std::move(f));
		at += n;
	} while (at < message.size());
	return true;
}

void NetHost::Update(uint64_t nowMs)
{
	Now = std::max(Now, nowMs);
	Address from;
	Bytes packet;
	for (size_t i = 0; i < MaxPacketsPerUpdate && Socket.Receive(from, packet); ++i) { Receive(from, packet); }

	std::vector<std::pair<ConnectionId, Error>> gone;
	for (auto& [id, owned] : Connections)
	{
		Connection& c = *owned;
		if (c.connecting)
		{
			// the time before this Update does not count: the program may have been doing something else
			if (c.startedAt == 0) { c.startedAt = Now; }
			if (Now - c.startedAt >= Config.connectTimeoutMs)
			{
				gone.emplace_back(id, Error::Timeout);
			}
			else if (c.lastTry == 0 || Now - c.lastTry >= 250)
			{
				c.lastTry = Now;
				ByteWriter w = Begin(Magic, c.hasCookie ? Confirm : ConnectRequest);
				w.U64(c.salt).U32(Config.gameVersion);
				if (c.hasCookie) { w.Raw(c.cookie.data(), c.cookie.size()); }
				Pad(w.Data, RequestSize);
				SendRaw(&c, c.address, w.Data);
			}
		}
		else if (Now - c.lastHeard >= Config.timeoutMs)
		{
			gone.emplace_back(id, Error::ConnectionLost);
		}
	}
	for (const auto& g : gone) { Drop(g.first, g.second, true); }
	Flush();
}

void NetHost::Flush()
{
	for (auto& entry : Connections)
	{
		if (!entry.second->connecting) { SendPending(*entry.second); }
	}
}

void NetHost::Receive(const Address& from, const Bytes& packet)
{
	ByteReader r(packet);
	if (r.U32() != Magic) { return; }
	const uint8_t type = r.U8();
	if (!r.Ok()) { return; }

	auto byRequest = [&](uint64_t salt) -> Connection*
	{
		for (auto& entry : Connections)
		{
			if (entry.second->connecting && entry.second->salt == salt && entry.second->address == from) { return entry.second.get(); }
		}
		return nullptr;
	};

	switch (type)
	{
	case DiscoverRequest:
	{
		if (!Listening || !OnDiscover || packet.size() < DiscoverSize) { return; }
		const uint32_t nonce = r.U32();
		const std::string code = r.Str(32);
		Bytes answer;
		if (!r.Ok() || !OnDiscover(code, answer)) { return; }
		ByteWriter w = Begin(Magic, DiscoverAnswer);
		w.U32(nonce).Blob(answer);
		if (w.Data.size() <= DiscoverSize) { SendRaw(nullptr, from, w.Data); }
		return;
	}
	case ConnectRequest:
	{
		if (!Listening || packet.size() < RequestSize) { return; }
		const uint64_t salt = r.U64();
		const uint32_t version = r.U32();
		if (!r.Ok()) { return; }
		if (version != Config.gameVersion)
		{
			ByteWriter w = Begin(Magic, Refuse);
			w.U64(salt).U8(static_cast<uint8_t>(Error::VersionMismatch));
			SendRaw(nullptr, from, w.Data);
			return;
		}
		const Digest cookie = Cookie(from, salt, Now / CookieBucketMs);
		ByteWriter w = Begin(Magic, Challenge);
		w.U64(salt).Raw(cookie.data(), cookie.size());
		SendRaw(nullptr, from, w.Data); // nothing is remembered until the sender proves it owns its address
		return;
	}
	case Challenge:
	{
		Connection* c = byRequest(r.U64());
		Digest cookie{};
		r.Raw(cookie.data(), cookie.size());
		if (!c || !r.Done()) { return; }
		c->cookie = cookie;
		c->hasCookie = true;
		c->lastTry = 0;
		return;
	}
	case Confirm:
	{
		if (!Listening) { return; }
		const uint64_t salt = r.U64();
		const uint32_t version = r.U32();
		Digest cookie{};
		r.Raw(cookie.data(), cookie.size());
		if (!r.Ok() || version != Config.gameVersion) { return; }
		const uint64_t bucket = Now / CookieBucketMs;
		if (!SameDigest(cookie, Cookie(from, salt, bucket)) && (bucket == 0 || !SameDigest(cookie, Cookie(from, salt, bucket - 1)))) { return; }
		Connection* known = nullptr;
		size_t clients = 0;
		for (auto& entry : Connections)
		{
			Connection& c = *entry.second;
			if (c.connecting) { continue; }
			++clients;
			if (c.address == from) { known = &c; }
		}
		if (known && known->salt != salt)
		{
			// the program on the other side was started again: the old connection is dead
			Drop(known->id, Error::ConnectionLost, false);
			known = nullptr;
			--clients;
		}
		if (!known && clients >= Config.maxConnections)
		{
			ByteWriter w = Begin(Magic, Refuse);
			w.U64(salt).U8(static_cast<uint8_t>(Error::LobbyFull));
			SendRaw(nullptr, from, w.Data);
			return;
		}
		if (!known)
		{
			auto c = std::make_unique<Connection>();
			c->id = NextId++;
			c->address = from;
			c->salt = salt;
			do { c->token = SecureRandom64(); } while (ByToken.count(c->token));
			c->startedAt = c->lastHeard = Now;
			c->packets = TokenBucket(Config.maxPacketsPerSecond, Config.maxPacketsPerSecond * 2.0);
			known = c.get();
			ByToken[c->token] = c->id;
			NetEvent e;
			e.type = NetEvent::Type::Connected;
			e.connection = c->id;
			Events.push_back(std::move(e));
			Connections[known->id] = std::move(c);
		}
		ByteWriter w = Begin(Magic, Accept);
		w.U64(salt).U64(known->token).U64(Now);
		SendRaw(known, from, w.Data);
		return;
	}
	case Accept:
	{
		Connection* c = byRequest(r.U64());
		const uint64_t token = r.U64();
		const uint64_t remote = r.U64();
		if (!c || !r.Done() || token == 0 || ByToken.count(token)) { return; }
		c->connecting = false;
		c->token = token;
		c->lastHeard = Now;
		c->remoteBase = remote;
		c->remoteAt = Now;
		c->hasRemote = true;
		c->ackDue = true;
		ByToken[token] = c->id;
		NetEvent e;
		e.type = NetEvent::Type::Connected;
		e.connection = c->id;
		Events.push_back(std::move(e));
		return;
	}
	case Refuse:
	{
		Connection* c = byRequest(r.U64());
		const Error reason = static_cast<Error>(r.U8());
		if (c && r.Done()) { Drop(c->id, reason, false); }
		return;
	}
	case Goodbye:
	{
		const auto it = ByToken.find(r.U64());
		const Error reason = static_cast<Error>(r.U8());
		if (!r.Done() || it == ByToken.end()) { return; }
		const ConnectionId id = it->second;
		if (Find(id)->address == from) { Drop(id, reason == Error::None ? Error::ConnectionLost : reason, false); }
		return;
	}
	case Data:
	{
		const uint64_t token = r.U64();
		if (!r.Ok()) { return; }
		const auto it = ByToken.find(token);
		if (it == ByToken.end())
		{
			// the first data may overtake the Accept, or the Accept be lost: it will be asked for again
			for (const auto& entry : Connections) { if (entry.second->connecting && entry.second->address == from) { return; } }
			SendGoodbye(from, token, Error::ConnectionLost); // smaller than what came in
			return;
		}
		Connection& c = *Find(it->second);
		if (c.address != from) { return; }
		if (!c.packets.Take(Now))
		{
			if (Now - c.excessSince > 5000) { c.excessSince = Now; c.excess = 0; }
			if (++c.excess > Config.maxPacketsPerSecond) { Drop(c.id, Error::Flood, true); }
			return;
		}
		c.stats.bytesReceived += packet.size();
		ReceiveData(c, packet.data() + (packet.size() - r.Remaining()), r.Remaining());
		return;
	}
	default:
		return;
	}
}

void NetHost::ReceiveData(Connection& c, const uint8_t* data, size_t size)
{
	ByteReader r(data, size);
	const uint32_t seq = r.U32();
	const uint32_t stamp = r.U32();
	const uint32_t echo = r.U32();
	const uint16_t held = r.U16();
	const uint32_t ack = r.U32();
	const uint64_t bits = r.U64();
	if (!r.Ok() || seq == 0) { return; }

	if (seq > c.highestPacket)
	{
		const uint32_t step = seq - c.highestPacket;
		c.packetBits = step >= 64 ? 0 : c.packetBits << step;
		c.packetBits |= 1;
		c.highestPacket = seq;
	}
	else
	{
		const uint32_t back = c.highestPacket - seq;
		if (back >= 64 || (c.packetBits >> back) & 1) { return; } // already seen, or too old to know
		c.packetBits |= uint64_t(1) << back;
	}
	++c.packetsHeard;
	c.lastHeard = Now;
	c.echo = stamp;
	c.echoAt = Now;
	c.hasEcho = true;

	if (held != NoEcho)
	{
		const uint32_t sample = static_cast<uint32_t>(Now) - echo - held;
		if (sample < 60000)
		{
			if (!c.hasRtt) { c.rtt = sample; c.rttVar = sample / 2.0; c.hasRtt = true; }
			else
			{
				c.rttVar += (std::fabs(sample - c.rtt) - c.rttVar) / 4;
				c.rtt += (sample - c.rtt) / 8;
			}
			if (c.hasRemote)
			{
				// the quickest trip gives the best clock; its advantage fades, so the clocks may drift
				if (c.remoteRtt < 0xFFFFFF00) { ++c.remoteRtt; }
				const uint64_t guess = c.remoteBase + (Now - c.remoteAt);
				if (sample <= c.remoteRtt)
				{
					const int32_t diff = static_cast<int32_t>(stamp + sample / 2 - static_cast<uint32_t>(guess));
					c.remoteBase = static_cast<uint64_t>(static_cast<int64_t>(guess) + diff);
					c.remoteAt = Now;
					c.remoteRtt = sample;
				}
			}
		}
	}

	if (ack > c.nextOut) { Drop(c.id, Error::Protocol, true); return; } // confirms what was never sent
	for (auto& f : c.out)
	{
		if (f.seq >= ack + 1 + 64) { break; }
		if (!f.acked && (f.seq < ack || (f.seq > ack && (bits >> (f.seq - ack - 1)) & 1)))
		{
			f.acked = true;
			c.outBytes -= f.data.size();
			f.data = Bytes();
		}
	}
	while (!c.out.empty() && c.out.front().acked) { c.out.pop_front(); }

	const ConnectionId id = c.id;
	while (r.Ok() && r.Remaining() > 0)
	{
		const uint8_t kind = r.U8();
		if (kind == 0)
		{
			NetEvent e;
			e.connection = id;
			e.delivery = Delivery::Unreliable;
			e.data.resize(r.U16());
			if (e.data.size() > MaxUnreliable || !r.Raw(e.data.data(), e.data.size())) { r.Fail(); break; }
			Events.push_back(std::move(e));
		}
		else if (kind == 1 || kind == 2)
		{
			const uint32_t fragment = r.U32();
			Bytes part(r.U16());
			if (part.size() > FragmentSize || !r.Raw(part.data(), part.size())) { r.Fail(); break; }
			c.ackDue = true;
			if (!TakeReliable(c, fragment, kind == 2, std::move(part))) { Drop(id, Error::Protocol, true); return; }
		}
		else { r.Fail(); }
	}
	if (!r.Ok()) { Drop(id, Error::Protocol, true); }
}

bool NetHost::TakeReliable(Connection& c, uint32_t seq, bool last, Bytes&& data)
{
	if (seq < c.expected) { return true; }
	if (seq > c.expected + Window) { return false; }
	if (seq != c.expected)
	{
		c.early.emplace(seq, Connection::Incoming{ last, std::move(data) });
		return true;
	}
	Connection::Incoming now{ last, std::move(data) };
	for (;;)
	{
		++c.expected;
		if (c.assembly.size() + now.data.size() > Config.maxMessageBytes) { return false; }
		c.assembly.insert(c.assembly.end(), now.data.begin(), now.data.end());
		if (now.last)
		{
			NetEvent e;
			e.connection = c.id;
			e.data = std::move(c.assembly);
			c.assembly = Bytes();
			Events.push_back(std::move(e));
		}
		const auto next = c.early.find(c.expected);
		if (next == c.early.end()) { return true; }
		now = std::move(next->second);
		c.early.erase(next);
	}
}

void NetHost::SendPending(Connection& c)
{
	if (c.connecting) { return; }
	const double rto = std::min(1000.0, std::max(50.0, c.hasRtt ? c.rtt + 4 * c.rttVar : 250.0));
	auto fragment = c.out.begin();
	size_t unreliable = 0;
	for (int packets = 0; packets < 64; ++packets)
	{
		ByteWriter body;
		const size_t room = MaxPacket - 48;
		for (; unreliable < c.unreliable.size(); ++unreliable)
		{
			const Bytes& m = c.unreliable[unreliable];
			if (body.Data.size() + 3 + m.size() > room) { break; }
			body.U8(0).U16(static_cast<uint16_t>(m.size())).Raw(m.data(), m.size());
		}
		for (; fragment != c.out.end() && fragment->seq < c.out.front().seq + Window; ++fragment)
		{
			if (fragment->acked) { continue; }
			const double wait = std::min(2000.0, rto * (1 << std::min(fragment->sends > 0 ? fragment->sends - 1 : 0, 4)));
			if (fragment->sends > 0 && static_cast<double>(Now - fragment->sentAt) < wait) { continue; }
			if (body.Data.size() + 7 + fragment->data.size() > room) { break; }
			body.U8(fragment->last ? 2 : 1).U32(fragment->seq).U16(static_cast<uint16_t>(fragment->data.size())).Raw(fragment->data.data(), fragment->data.size());
			fragment->sentAt = Now;
			++fragment->sends;
		}
		if (body.Data.empty() && !c.ackDue && c.everSent && Now - c.lastSent < Config.keepAliveMs) { break; }
		const bool only = body.Data.empty();
		ByteWriter w = Begin(Magic, Data);
		w.U64(c.token).U32(c.nextPacket++).U32(static_cast<uint32_t>(Now)).U32(c.echo);
		w.U16(c.hasEcho ? static_cast<uint16_t>(std::min<uint64_t>(Now - c.echoAt, NoEcho - 1)) : NoEcho);
		uint64_t bits = 0;
		for (const auto& e : c.early) { bits |= uint64_t(1) << (e.first - c.expected - 1); }
		w.U32(c.expected).U64(bits).Raw(body.Data.data(), body.Data.size());
		SendRaw(&c, c.address, w.Data);
		c.lastSent = Now;
		c.everSent = true;
		c.ackDue = false;
		if (only) { break; }
	}
	c.unreliable.erase(c.unreliable.begin(), c.unreliable.begin() + static_cast<std::ptrdiff_t>(unreliable));
}

bool NetHost::Poll(NetEvent& out)
{
	if (Events.empty()) { return false; }
	out = std::move(Events.front());
	Events.pop_front();
	return true;
}

NetStats NetHost::GetStats(ConnectionId id) const
{
	const Connection* c = Find(id);
	if (!c) { return {}; }
	NetStats s = c->stats;
	s.rttMs = c->hasRtt ? static_cast<uint32_t>(c->rtt) : 0;
	s.loss = c->highestPacket ? std::max(0.0, 1.0 - static_cast<double>(c->packetsHeard) / c->highestPacket) : 0;
	return s;
}

Address NetHost::GetAddress(ConnectionId id) const
{
	const Connection* c = Find(id);
	return c ? c->address : Address{};
}

uint64_t NetHost::GetRemoteTime(ConnectionId id) const
{
	const Connection* c = Find(id);
	return c && c->hasRemote ? c->remoteBase + (Now - c->remoteAt) : 0;
}
}
