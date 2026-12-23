#include "ofa/socket.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
#ifndef SIO_UDP_CONNRESET
#define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR, 12)
#endif
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace ofa
{
namespace
{
#if defined(_WIN32)
using Handle = SOCKET;
const Handle NoSocket = INVALID_SOCKET;
void CloseHandleOf(Handle s) { closesocket(s); }
struct NetworkStart
{
	bool Good;
	NetworkStart() { WSADATA data; Good = WSAStartup(MAKEWORD(2, 2), &data) == 0; }
	~NetworkStart() { if (Good) { WSACleanup(); } }
};
bool StartNetwork() { static NetworkStart start; return start.Good; }
#else
using Handle = int;
const Handle NoSocket = -1;
void CloseHandleOf(Handle s) { close(s); }
bool StartNetwork() { return true; }
#endif

sockaddr_in ToSystem(const Address& address)
{
	sockaddr_in out;
	std::memset(&out, 0, sizeof(out));
	out.sin_family = AF_INET;
	out.sin_addr.s_addr = htonl(static_cast<uint32_t>(address.a));
	out.sin_port = htons(static_cast<uint16_t>(address.b));
	return out;
}

class UdpSocket final : public IDatagramSocket
{
public:
	UdpSocket(Handle handle, uint16_t port) : S(handle), Port(port) {}
	~UdpSocket() override { CloseHandleOf(S); }
	UdpSocket(const UdpSocket&) = delete;
	UdpSocket& operator=(const UdpSocket&) = delete;

	bool Send(const Address& to, const uint8_t* data, size_t size) override
	{
		const sockaddr_in target = ToSystem(to);
		return sendto(S, reinterpret_cast<const char*>(data), static_cast<int>(size), 0, reinterpret_cast<const sockaddr*>(&target), sizeof(target)) == static_cast<int>(size);
	}

	bool Receive(Address& from, Bytes& out) override
	{
		uint8_t buffer[2048];
		// a packet too big for us, or an echo of an unreachable address, is skipped: the next one may be good
		for (int tries = 0; tries < 64; ++tries)
		{
			sockaddr_in source;
			std::memset(&source, 0, sizeof(source));
			socklen_t length = sizeof(source);
			const auto got = recvfrom(S, reinterpret_cast<char*>(buffer), static_cast<int>(sizeof(buffer)), 0, reinterpret_cast<sockaddr*>(&source), &length);
			if (got < 0)
			{
#if defined(_WIN32)
				const int error = WSAGetLastError();
				if (error == WSAECONNRESET || error == WSAEMSGSIZE || error == WSAENETRESET) { continue; }
#else
				if (errno == EINTR || errno == ECONNREFUSED) { continue; }
#endif
				return false;
			}
			from.a = ntohl(source.sin_addr.s_addr);
			from.b = ntohs(source.sin_port);
			out.assign(buffer, buffer + got);
			return true;
		}
		return false;
	}

	bool Broadcast(uint16_t firstPort, uint16_t count, const uint8_t* data, size_t size) override
	{
		bool sent = false;
		for (uint32_t i = 0; i < count && firstPort + i <= 65535; ++i)
		{
			// this computer too: some systems do not hear their own broadcast
			sent |= Send({ 0x7F000001u, firstPort + i }, data, size);
			sent |= Send({ 0xFFFFFFFFu, firstPort + i }, data, size);
		}
		return sent;
	}

	uint16_t GetPort() const override { return Port; }

private:
	Handle S;
	uint16_t Port;
};
}

std::unique_ptr<IDatagramSocket> OpenUdpSocket(uint16_t firstPort, uint16_t count)
{
	if (!StartNetwork()) { return nullptr; }
	for (uint32_t i = 0; i < (count ? count : 1u); ++i)
	{
		if (firstPort + i > 65535) { break; }
		const Handle s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
		if (s == NoSocket) { return nullptr; }
		int yes = 1;
		setsockopt(s, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&yes), sizeof(yes));
		int room = 512 * 1024;
		setsockopt(s, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&room), sizeof(room));
#if defined(_WIN32)
		// nobody else may take our port
		setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&yes), sizeof(yes));
		u_long nonBlocking = 1;
		bool good = ioctlsocket(s, FIONBIO, &nonBlocking) == 0;
		BOOL report = FALSE;
		DWORD ignored = 0;
		WSAIoctl(s, SIO_UDP_CONNRESET, &report, sizeof(report), nullptr, 0, &ignored, nullptr, nullptr);
#else
		bool good = fcntl(s, F_SETFL, O_NONBLOCK) == 0;
#endif
		sockaddr_in local = ToSystem({ 0, firstPort ? firstPort + i : 0 });
		good = good && bind(s, reinterpret_cast<const sockaddr*>(&local), sizeof(local)) == 0;
		socklen_t length = sizeof(local);
		good = good && getsockname(s, reinterpret_cast<sockaddr*>(&local), &length) == 0;
		if (good) { return std::make_unique<UdpSocket>(s, static_cast<uint16_t>(ntohs(local.sin_port))); }
		CloseHandleOf(s);
	}
	return nullptr;
}

bool ParseAddress(const std::string& text, uint16_t defaultPort, Address& out)
{
	uint32_t ip = 0;
	size_t at = 0;
	auto number = [&](uint32_t max, uint32_t& value)
	{
		const size_t start = at;
		value = 0;
		while (at < text.size() && text[at] >= '0' && text[at] <= '9' && at - start < 5)
		{
			value = value * 10 + static_cast<uint32_t>(text[at++] - '0');
		}
		return at > start && value <= max;
	};
	for (int i = 0; i < 4; ++i)
	{
		uint32_t part;
		if (!number(255, part)) { return false; }
		ip = (ip << 8) | part;
		if (i < 3 && (at >= text.size() || text[at++] != '.')) { return false; }
	}
	uint32_t port = defaultPort;
	if (at < text.size())
	{
		if (text[at++] != ':' || !number(65535, port)) { return false; }
	}
	if (at != text.size() || port == 0 || ip == 0) { return false; }
	out = { ip, port };
	return true;
}

bool ResolveAddress(const std::string& text, uint16_t defaultPort, Address& out)
{
	if (ParseAddress(text, defaultPort, out)) { return true; }
	std::string name = text;
	uint16_t port = defaultPort;
	const size_t colon = text.rfind(':');
	if (colon != std::string::npos)
	{
		const long given = std::strtol(text.c_str() + colon + 1, nullptr, 10);
		if (given < 1 || given > 65535) { return false; }
		port = static_cast<uint16_t>(given);
		name = text.substr(0, colon);
	}
	if (name.empty() || port == 0 || !StartNetwork()) { return false; }
	addrinfo hints;
	std::memset(&hints, 0, sizeof(hints));
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_DGRAM;
	addrinfo* found = nullptr;
	if (getaddrinfo(name.c_str(), nullptr, &hints, &found) != 0 || !found) { return false; }
	out = { ntohl(reinterpret_cast<const sockaddr_in*>(found->ai_addr)->sin_addr.s_addr), port };
	freeaddrinfo(found);
	return true;
}

std::string FormatIp(const Address& address)
{
	char text[32];
	const unsigned ip = static_cast<unsigned>(address.a);
	std::snprintf(text, sizeof(text), "%u.%u.%u.%u", (ip >> 24) & 255u, (ip >> 16) & 255u, (ip >> 8) & 255u, ip & 255u);
	return text;
}

std::string FormatAddress(const Address& address)
{
	return FormatIp(address) + ":" + std::to_string(address.b);
}

uint64_t SteadyNowMs()
{
	return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}
}
