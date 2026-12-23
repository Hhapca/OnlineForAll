#pragma once

#include "ofa/types.h"

#include <cstring>

namespace ofa
{
/** Appends little-endian values to a buffer. */
class ByteWriter
{
public:
	Bytes Data;
	ByteWriter& U8(uint8_t v) { Data.push_back(v); return *this; }
	ByteWriter& Bool(bool v) { return U8(v ? 1 : 0); }
	ByteWriter& U16(uint16_t v) { return Int(v, 2); }
	ByteWriter& U32(uint32_t v) { return Int(v, 4); }
	ByteWriter& U64(uint64_t v) { return Int(v, 8); }
	ByteWriter& F32(float v) { uint32_t u; std::memcpy(&u, &v, 4); return U32(u); }
	ByteWriter& F64(double v) { uint64_t u; std::memcpy(&u, &v, 8); return U64(u); }
	ByteWriter& Raw(const uint8_t* p, size_t n) { if (n) { Data.insert(Data.end(), p, p + n); } return *this; }
	ByteWriter& Str(const std::string& s)
	{
		const size_t n = s.size() > 0xFFFF ? 0xFFFF : s.size();
		U16(static_cast<uint16_t>(n));
		return Raw(reinterpret_cast<const uint8_t*>(s.data()), n);
	}
	ByteWriter& Blob(const Bytes& b) { U32(static_cast<uint32_t>(b.size())); return Raw(b.data(), b.size()); }
	ByteWriter& Attrs(const Attributes& a)
	{
		U8(static_cast<uint8_t>(a.size() > 255 ? 255 : a.size()));
		size_t written = 0;
		for (const auto& [key, value] : a)
		{
			if (written++ == 255) { break; }
			Str(key).Str(value);
		}
		return *this;
	}

private:
	ByteWriter& Int(uint64_t v, int n) { for (int i = 0; i < n; ++i) { Data.push_back(static_cast<uint8_t>(v >> (8 * i))); } return *this; }
};

/**
 * Reads what ByteWriter wrote, from data that may be hostile: it never reads past the end. After the first failure every
 * read gives zero and Ok() is false, so a message is read whole and checked once.
 */
class ByteReader
{
public:
	ByteReader(const uint8_t* data, size_t size) : P(data), Left(size) {}
	explicit ByteReader(const Bytes& b) : P(b.data()), Left(b.size()) {}
	bool Ok() const { return Good; }
	/** Everything was read, and nothing is left over. */
	bool Done() const { return Good && Left == 0; }
	size_t Remaining() const { return Left; }
	uint8_t U8() { return static_cast<uint8_t>(Int(1)); }
	/** Only 0 and 1 are valid. */
	bool Bool() { const uint8_t v = U8(); if (v > 1) { Fail(); } return v == 1; }
	uint16_t U16() { return static_cast<uint16_t>(Int(2)); }
	uint32_t U32() { return static_cast<uint32_t>(Int(4)); }
	uint64_t U64() { return Int(8); }
	float F32() { const uint32_t u = U32(); float v; std::memcpy(&v, &u, 4); return v; }
	double F64() { const uint64_t u = U64(); double v; std::memcpy(&v, &u, 8); return v; }
	bool Raw(uint8_t* out, size_t n)
	{
		if (!Need(n)) { std::memset(out, 0, n); return false; }
		std::memcpy(out, P, n);
		Skip(n);
		return true;
	}
	std::string Str(size_t max)
	{
		const size_t n = U16();
		if (n > max || !Need(n)) { Fail(); return {}; }
		std::string s(reinterpret_cast<const char*>(P), n);
		Skip(n);
		return s;
	}
	Bytes Blob(size_t max)
	{
		const size_t n = U32();
		if (n > max || !Need(n)) { Fail(); return {}; }
		Bytes b(P, P + n);
		Skip(n);
		return b;
	}
	Attributes Attrs(size_t maxCount, size_t maxKey, size_t maxValue)
	{
		Attributes a;
		const size_t n = U8();
		if (n > maxCount) { Fail(); }
		for (size_t i = 0; i < n && Good; ++i)
		{
			std::string key = Str(maxKey);
			std::string value = Str(maxValue);
			if (Good) { a[std::move(key)] = std::move(value); }
		}
		return a;
	}
	void Fail() { Good = false; Left = 0; }

private:
	bool Need(size_t n) { if (!Good || Left < n) { Fail(); return false; } return true; }
	void Skip(size_t n) { P += n; Left -= n; }
	uint64_t Int(int n)
	{
		if (!Need(static_cast<size_t>(n))) { return 0; }
		uint64_t v = 0;
		for (int i = 0; i < n; ++i) { v |= static_cast<uint64_t>(P[i]) << (8 * i); }
		Skip(static_cast<size_t>(n));
		return v;
	}
	const uint8_t* P;
	size_t Left;
	bool Good = true;
};
}
