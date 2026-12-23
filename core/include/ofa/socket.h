#pragma once

#include "ofa/types.h"

#include <memory>

namespace ofa
{
/**
 * Sends and receives small packets, without any promise: they may be lost, doubled or out of order.
 * This is the point where a platform network goes in (Steam sockets, EOS P2P, a console): implement this class, use
 * Address as the platform's identifier, and everything above works unchanged.
 */
class OFA_API IDatagramSocket
{
public:
	virtual ~IDatagramSocket() = default;
	virtual bool Send(const Address& to, const uint8_t* data, size_t size) = 0;
	/** False: nothing waiting. Never blocks. */
	virtual bool Receive(Address& from, Bytes& out) = 0;
	/** Sends to everybody nearby, on `count` ports from `firstPort`. Networks without broadcast return false. */
	virtual bool Broadcast(uint16_t firstPort, uint16_t count, const uint8_t* data, size_t size) = 0;
	virtual uint16_t GetPort() const = 0;
};

/** UDP over IPv4. Tries `count` ports from `firstPort`; 0 lets the system choose. Null if none is free. */
OFA_API std::unique_ptr<IDatagramSocket> OpenUdpSocket(uint16_t firstPort, uint16_t count = 1);

/** "192.168.1.20:47700" or "192.168.1.20" (defaultPort is used). Numbers only: it never waits for the network. */
OFA_API bool ParseAddress(const std::string& text, uint16_t defaultPort, Address& out);
/** As ParseAddress, but also accepts names. BLOCKS while it asks the DNS: call it from a worker thread. */
OFA_API bool ResolveAddress(const std::string& text, uint16_t defaultPort, Address& out);
OFA_API std::string FormatAddress(const Address& address);
OFA_API std::string FormatIp(const Address& address);

/** Milliseconds of a clock that never goes back. */
OFA_API uint64_t SteadyNowMs();
}
