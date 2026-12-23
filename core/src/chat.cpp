#include "ofa/chat.h"

#include <algorithm>

namespace ofa
{
std::vector<ChatChannel> DefaultChannels()
{
	return {
		{ channels::All, "All", "a", ChatScope::Everyone, true, true },
		{ channels::Team, "Team", "t", ChatScope::Team, true, true },
		{ channels::Group, "Group", "g", ChatScope::Group, true, true },
		{ channels::Nearby, "Nearby", "n", ChatScope::Nearby, true, true },
		{ channels::Private, "Private", "w", ChatScope::Private, true, false },
	};
}

const ChatChannel* ChatRules::Find(uint8_t id) const
{
	for (const ChatChannel& c : channels) { if (c.id == id) { return &c; } }
	return nullptr;
}

double ChatRules::DistanceVolume(double distance, Loudness loudness, double widen) const
{
	const ProximityRange& range = loudness == Loudness::Whisper ? proximity.whisper : loudness == Loudness::Shout ? proximity.shout : proximity.normal;
	const double max = range.max * (1 + widen);
	if (!(distance < max)) { return 0; } // also for a distance that is not a number
	if (distance <= range.full) { return 1; }
	const double left = 1 - (distance - range.full) / (max - range.full);
	return std::pow(left, std::max(0.01, proximity.falloff));
}

double ChatRules::Compute(const ChatPerson& from, const ChatPerson& to, const ChatChannel& channel, Loudness loudness, bool voice, PlayerId target, double widen) const
{
	if (from.id == to.id || (voice ? !channel.voice : !channel.text)) { return 0; }
	double volume = 1;
	switch (channel.scope)
	{
	case ChatScope::Everyone: break;
	case ChatScope::Team: if (from.team < 0 || from.team != to.team) { return 0; } break;
	case ChatScope::Group: if (from.group == 0 || from.group != to.group) { return 0; } break;
	case ChatScope::Private: if (to.id != target) { return 0; } break;
	case ChatScope::Nearby:
	{
		if (!from.presence.placed || !(to.presence.placed || to.presence.earElsewhere)) { return 0; }
		if (!open && !proximity.hearOpponents && from.team != to.team) { return 0; }
		const Vec3 ear = to.presence.earElsewhere ? to.presence.ear : to.presence.position;
		volume = DistanceVolume((from.presence.position - ear).Length(), loudness, widen);
		if (volume > 0 && occlusion) { volume *= std::min(1.0, std::max(0.0, occlusion(from.presence.position, ear))); }
		break;
	}
	}
	if (volume > 0 && !open && lifeRule != LifeRule::Everyone)
	{
		const bool fromIn = from.presence.alive && !from.presence.spectator;
		const bool toIn = to.presence.alive && !to.presence.spectator;
		if (fromIn != toIn && !(lifeRule == LifeRule::OutMayListen && fromIn)) { return 0; }
	}
	if (volume > 0 && custom) { volume = custom(from, to, channel, voice, volume); }
	return volume > 0 ? std::min(1.0, volume) : 0;
}

double ChatRules::Volume(const ChatPerson& from, const ChatPerson& to, const ChatChannel& channel, Loudness loudness, bool voice, PlayerId target) const
{
	return Compute(from, to, channel, loudness, voice, target, 0);
}

double ChatRules::VoiceVolume(uint64_t nowMs, const ChatPerson& from, const ChatPerson& to, const ChatChannel& channel, Loudness loudness)
{
	if (channel.scope != ChatScope::Nearby) { return Compute(from, to, channel, loudness, true, 0, 0); }
	const auto key = std::make_pair(std::make_pair(from.id, to.id), channel.id);
	const auto it = Cache.find(key);
	if (it != Cache.end() && it->second.loudness == loudness && nowMs - it->second.at < proximity.refreshMs)
	{
		// the distance may wait, the other rules may not: who has just been taken out must fall silent now
		ChatChannel relaxed = channel;
		relaxed.scope = ChatScope::Everyone;
		const bool sideOk = open || proximity.hearOpponents || from.team == to.team;
		return it->second.volume > 0 && sideOk && Compute(from, to, relaxed, loudness, true, 0, 0) > 0 ? it->second.volume : 0;
	}
	const bool heard = it != Cache.end() && it->second.volume > 0;
	const double volume = Compute(from, to, channel, loudness, true, 0, heard ? proximity.hysteresis : 0);
	Cache[key] = { nowMs, volume, loudness };
	return volume;
}

void ChatRules::Forget(PlayerId id)
{
	for (auto it = Cache.begin(); it != Cache.end();)
	{
		if (it->first.first.first == id || it->first.first.second == id) { it = Cache.erase(it); }
		else { ++it; }
	}
}

std::string CleanText(const std::string& text, size_t maxCharacters)
{
	std::string out;
	size_t count = 0;
	bool pendingSpace = false;
	for (size_t i = 0; i < text.size() && count < maxCharacters;)
	{
		const auto at = [&](size_t k) { return static_cast<uint8_t>(text[k]); };
		const uint8_t b = at(i);
		size_t n = b < 0x80 ? 1 : (b >= 0xC2 && b < 0xE0) ? 2 : (b & 0xF0) == 0xE0 ? 3 : (b >= 0xF0 && b < 0xF5) ? 4 : 0;
		uint32_t code = n == 1 ? b : n == 2 ? b & 0x1Fu : n == 3 ? b & 0x0Fu : b & 0x07u;
		bool good = n > 0 && i + n <= text.size();
		for (size_t k = 1; good && k < n; ++k)
		{
			good = (at(i + k) & 0xC0) == 0x80;
			code = (code << 6) | (at(i + k) & 0x3Fu);
		}
		good = good && !(n == 3 && code < 0x800) && !(n == 4 && (code < 0x10000 || code > 0x10FFFF)) && !(code >= 0xD800 && code <= 0xDFFF);
		if (!good) { ++i; continue; }
		const bool space = code == ' ' || code == '\t' || code == '\n' || code == '\r' || code == 0xA0 || code == 0x2028 || code == 0x2029;
		const bool hidden = code < 0x20 || (code >= 0x7F && code < 0xA0) || (code >= 0x200E && code <= 0x200F) || (code >= 0x202A && code <= 0x202E)
			|| (code >= 0x2060 && code <= 0x206F) || code == 0x200B || code == 0xFEFF || (code >= 0xFFF9 && code <= 0xFFFB) || (code >= 0xE0000 && code <= 0xE007F);
		if (space) { pendingSpace = !out.empty(); }
		else if (!hidden)
		{
			if (pendingSpace)
			{
				if (count + 2 > maxCharacters) { break; }
				out += ' ';
				++count;
				pendingSpace = false;
			}
			out.append(text, i, n);
			++count;
		}
		i += n;
	}
	return out;
}

namespace
{
char Lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }
bool IsWord(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || (static_cast<uint8_t>(c) & 0x80); }
std::string LowerAll(std::string s) { for (char& c : s) { c = Lower(c); } return s; }
}

void WordFilter::Add(const std::string& word) { if (!word.empty()) { Words.insert(LowerAll(word)); } }

std::string WordFilter::Apply(const std::string& text) const
{
	std::string out;
	for (size_t i = 0; i < text.size();)
	{
		size_t end = i;
		while (end < text.size() && IsWord(text[end])) { ++end; }
		if (end == i) { out += text[i++]; continue; }
		const std::string word = text.substr(i, end - i);
		if (Words.count(LowerAll(word)))
		{
			for (const char c : word) { if ((static_cast<uint8_t>(c) & 0xC0) != 0x80) { out += '*'; } }
		}
		else { out += word; }
		i = end;
	}
	return out;
}

bool ParseCommand(const std::string& text, std::string& name, std::string& rest)
{
	if (text.size() < 2 || text[0] != '/' || text[1] == '/' || text[1] == ' ') { return false; }
	const size_t space = text.find(' ');
	name = LowerAll(text.substr(1, space == std::string::npos ? std::string::npos : space - 1));
	const size_t start = space == std::string::npos ? std::string::npos : text.find_first_not_of(' ', space);
	rest = start == std::string::npos ? std::string() : text.substr(start);
	return true;
}
}
