#include "ofa/crypto.h"

#include <cstdlib>
#include <cstring>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#pragma comment(lib, "bcrypt.lib")
#else
#include <cstdio>
#endif

namespace ofa
{
namespace
{
const uint32_t K[64] = {
	0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be,
	0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa,
	0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85,
	0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
	0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f,
	0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
};

uint32_t Rotr(uint32_t v, int n) { return (v >> n) | (v << (32 - n)); }

void Block(uint32_t* h, const uint8_t* p)
{
	uint32_t w[64];
	for (int i = 0; i < 16; ++i)
	{
		w[i] = (uint32_t(p[i * 4]) << 24) | (uint32_t(p[i * 4 + 1]) << 16) | (uint32_t(p[i * 4 + 2]) << 8) | uint32_t(p[i * 4 + 3]);
	}
	for (int i = 16; i < 64; ++i)
	{
		const uint32_t s0 = Rotr(w[i - 15], 7) ^ Rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
		const uint32_t s1 = Rotr(w[i - 2], 17) ^ Rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
		w[i] = w[i - 16] + s0 + w[i - 7] + s1;
	}
	uint32_t s[8];
	std::memcpy(s, h, sizeof(s));
	for (int i = 0; i < 64; ++i)
	{
		const uint32_t t1 = s[7] + (Rotr(s[4], 6) ^ Rotr(s[4], 11) ^ Rotr(s[4], 25)) + ((s[4] & s[5]) ^ (~s[4] & s[6])) + K[i] + w[i];
		const uint32_t t2 = (Rotr(s[0], 2) ^ Rotr(s[0], 13) ^ Rotr(s[0], 22)) + ((s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]));
		s[7] = s[6]; s[6] = s[5]; s[5] = s[4]; s[4] = s[3] + t1;
		s[3] = s[2]; s[2] = s[1]; s[1] = s[0]; s[0] = t1 + t2;
	}
	for (int i = 0; i < 8; ++i) { h[i] += s[i]; }
}
}

Digest Sha256(const uint8_t* data, size_t size)
{
	uint32_t h[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
	size_t at = 0;
	for (; at + 64 <= size; at += 64) { Block(h, data + at); }
	uint8_t tail[128] = {};
	const size_t rest = size - at;
	if (rest) { std::memcpy(tail, data + at, rest); }
	tail[rest] = 0x80;
	const size_t total = rest < 56 ? 64 : 128;
	const uint64_t bits = static_cast<uint64_t>(size) * 8;
	for (size_t i = 0; i < 8; ++i) { tail[total - 1 - i] = static_cast<uint8_t>(bits >> (8 * i)); }
	Block(h, tail);
	if (total == 128) { Block(h, tail + 64); }
	Digest out{};
	for (size_t i = 0; i < 32; ++i) { out[i] = static_cast<uint8_t>(h[i / 4] >> (24 - 8 * (i % 4))); }
	return out;
}

Digest HmacSha256(const Bytes& key, const Bytes& message)
{
	uint8_t pad[64] = {};
	if (key.size() > 64)
	{
		const Digest d = Sha256(key.data(), key.size());
		std::memcpy(pad, d.data(), d.size());
	}
	else if (!key.empty())
	{
		std::memcpy(pad, key.data(), key.size());
	}
	Bytes inner(64), outer(64);
	for (size_t i = 0; i < 64; ++i)
	{
		inner[i] = static_cast<uint8_t>(pad[i] ^ 0x36);
		outer[i] = static_cast<uint8_t>(pad[i] ^ 0x5c);
	}
	inner.insert(inner.end(), message.begin(), message.end());
	const Digest d = Sha256(inner.data(), inner.size());
	outer.insert(outer.end(), d.begin(), d.end());
	return Sha256(outer.data(), outer.size());
}

bool SameDigest(const Digest& a, const Digest& b)
{
	uint8_t diff = 0;
	for (size_t i = 0; i < a.size(); ++i) { diff = static_cast<uint8_t>(diff | (a[i] ^ b[i])); }
	return diff == 0;
}

void SecureRandom(uint8_t* out, size_t size)
{
	if (size == 0) { return; }
#if defined(_WIN32)
	const bool ok = BCryptGenRandom(nullptr, out, static_cast<ULONG>(size), BCRYPT_USE_SYSTEM_PREFERRED_RNG) >= 0;
#else
	bool ok = false;
	if (std::FILE* f = std::fopen("/dev/urandom", "rb"))
	{
		ok = std::fread(out, 1, size, f) == size;
		std::fclose(f);
	}
#endif
	if (!ok) { std::abort(); } // predictable secrets would be worse than stopping
}

uint64_t SecureRandom64()
{
	uint64_t v = 0;
	while (v == 0) { SecureRandom(reinterpret_cast<uint8_t*>(&v), sizeof(v)); }
	return v;
}
}
