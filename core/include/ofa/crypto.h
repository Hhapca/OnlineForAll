#pragma once

#include "ofa/types.h"

#include <array>

namespace ofa
{
using Digest = std::array<uint8_t, 32>;

/** Used for password proofs, connection cookies and reconnection tokens. This is not encryption. */
OFA_API Digest Sha256(const uint8_t* data, size_t size);
OFA_API Digest HmacSha256(const Bytes& key, const Bytes& message);
/** Takes the same time whatever the contents. */
OFA_API bool SameDigest(const Digest& a, const Digest& b);
/** Random bytes from the operating system, good for secrets. */
OFA_API void SecureRandom(uint8_t* out, size_t size);
OFA_API uint64_t SecureRandom64();
}
