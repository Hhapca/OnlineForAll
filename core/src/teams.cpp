#include "ofa/teams.h"

#include <algorithm>

namespace ofa
{
std::map<PlayerId, int> BalanceTeams(const std::vector<TeamCandidate>& players, int teams)
{
	std::map<PlayerId, int> out;
	if (teams < 1) { return out; }
	std::map<uint64_t, std::vector<TeamCandidate>> groups;
	std::vector<std::vector<TeamCandidate>> units;
	for (const TeamCandidate& p : players)
	{
		if (p.group) { groups[p.group].push_back(p); }
		else { units.push_back({ p }); }
	}
	for (auto& g : groups) { units.push_back(std::move(g.second)); }
	auto total = [](const std::vector<TeamCandidate>& u) { double s = 0; for (const auto& p : u) { s += p.skill; } return s; };
	std::stable_sort(units.begin(), units.end(), [&](const auto& a, const auto& b)
	{
		if (a.size() != b.size()) { return a.size() > b.size(); }
		const double sa = total(a), sb = total(b);
		return sa != sb ? sa > sb : a.front().id < b.front().id;
	});
	const size_t count = static_cast<size_t>(teams);
	const size_t base = players.size() / count;
	size_t bigTeams = players.size() % count; // this many teams get one more
	std::vector<size_t> size(count, 0);
	std::vector<double> skill(count, 0);
	auto room = [&](size_t t, size_t n) { return size[t] + n <= base || (size[t] + n == base + 1 && bigTeams > 0); };
	auto put = [&](size_t t, const TeamCandidate& p)
	{
		out[p.id] = static_cast<int>(t);
		skill[t] += p.skill;
		if (++size[t] == base + 1) { --bigTeams; }
	};
	auto best = [&](size_t n)
	{
		size_t found = count;
		for (size_t t = 0; t < count; ++t)
		{
			if (!room(t, n)) { continue; }
			if (found == count || skill[t] < skill[found] || (skill[t] == skill[found] && size[t] < size[found])) { found = t; }
		}
		return found;
	};
	for (const auto& unit : units)
	{
		const size_t t = best(unit.size());
		if (t < count) { for (const auto& p : unit) { put(t, p); } continue; }
		// no team has room for the whole group: as many as possible in the emptiest one, and so on
		for (const auto& p : unit)
		{
			size_t to = count;
			for (size_t k = 0; k < count; ++k)
			{
				if (!room(k, 1)) { continue; }
				const auto here = [&](size_t team) { size_t n = 0; for (const auto& q : unit) { const auto it = out.find(q.id); n += it != out.end() && it->second == static_cast<int>(team); } return n; };
				if (to == count || here(k) > here(to) || (here(k) == here(to) && size[k] < size[to])) { to = k; }
			}
			put(to, p);
		}
	}
	return out;
}
}
