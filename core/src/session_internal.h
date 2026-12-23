#pragma once

#include "ofa/session.h"

namespace ofa
{
namespace internal
{
constexpr size_t MaxMembers = 64;
constexpr size_t MaxName = 32;
constexpr size_t MaxAttributes = 16;
constexpr size_t MaxKey = 32;
constexpr size_t MaxValue = 128;
constexpr size_t MaxTicket = 4096;
constexpr size_t MaxMatchData = 1024;

/** What who searches gets to know; it fits one packet. */
Bytes MakeListing(const LobbyInfo& lobby, const std::vector<Member>& members, uint32_t gameVersion);
}
}
