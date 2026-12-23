#pragma once

#include "ofa/types.h"

namespace ofa
{
struct TeamCandidate
{
	PlayerId id = 0;
	uint64_t group = 0; /** 0: alone. The others with the same number stay together if there is room. */
	double skill = 0;
};

/**
 * Teams of equal size (one of difference at most) with the skill spread as evenly as possible. A group is split only when
 * it cannot fit. Same input, same result.
 */
OFA_API std::map<PlayerId, int> BalanceTeams(const std::vector<TeamCandidate>& players, int teams);
}
