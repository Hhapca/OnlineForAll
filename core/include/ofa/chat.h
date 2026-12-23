#pragma once

#include "ofa/types.h"

#include <functional>
#include <map>
#include <set>

namespace ofa
{
/** Who a channel reaches, before the other rules. */
enum class ChatScope : uint8_t { Everyone, Team, Group, Nearby, Private };

struct ChatChannel
{
	uint8_t id = 0;
	std::string name;
	/** What the player types to choose it: "/t hello". */
	std::string alias;
	ChatScope scope = ChatScope::Everyone;
	bool text = true;
	bool voice = true;
};

/** The channels every session starts with. Replace or extend them in SessionConfig::channels. */
namespace channels
{
constexpr uint8_t All = 0, Team = 1, Group = 2, Nearby = 3, Private = 4;
}
OFA_API std::vector<ChatChannel> DefaultChannels();

/** What the players who are out may say and hear. */
enum class LifeRule : uint8_t
{
	Everyone,      /** no difference */
	Separated,     /** those in play talk among them, those who are out among them */
	OutMayListen,  /** as Separated, but those who are out also hear those in play */
};

enum class Loudness : uint8_t { Whisper, Normal, Shout };

struct ProximityRange
{
	double full = 300;  /** up to here at full volume */
	double max = 1500;  /** from here on, nothing */
};

/** Distances are in the unit of the game (centimetres in Unreal, metres in Unity). */
struct ProximityConfig
{
	ProximityRange whisper{ 100, 400 }, normal{ 300, 1500 }, shout{ 800, 4000 };
	/** 1: the volume falls in a straight line; more: it falls sooner. */
	double falloff = 1.5;
	bool hearOpponents = true;
	/** Who is already heard is lost only this much further away, so a voice on the edge does not come and go. */
	double hysteresis = 0.1;
	/** How often the distance is measured for a voice. */
	uint32_t refreshMs = 100;
};

/** What the game says about a player: where they are, whether they are in play. */
struct Presence
{
	Vec3 position;
	bool placed = false;
	bool alive = true;
	bool spectator = false;
	/** The ear is somewhere else: a radio, a camera, a drone. */
	Vec3 ear;
	bool earElsewhere = false;
};

struct ChatPerson
{
	PlayerId id = 0;
	int team = -1;
	uint64_t group = 0;
	Presence presence;
};

/**
 * Decides who hears whom, and how loud. It runs on the host: whoever may not hear a message never receives it.
 * It can also be used alone, in a game with its own network.
 */
class OFA_API ChatRules
{
public:
	std::vector<ChatChannel> channels = DefaultChannels();
	ProximityConfig proximity;
	LifeRule lifeRule = LifeRule::Everyone;
	/** Suspends lifeRule and hearOpponents, for instance between two rounds. */
	bool open = false;
	/** Sound that gets through between two points: 1 = nothing in the way, 0 = closed. Empty: walls do not count. */
	std::function<double(const Vec3& mouth, const Vec3& ear)> occlusion;
	/** The last word of the game: receives the volume decided so far, returns the one it wants (0: not heard). */
	std::function<double(const ChatPerson& from, const ChatPerson& to, const ChatChannel& channel, bool voice, double volume)> custom;

	const ChatChannel* Find(uint8_t id) const;
	/** 0: does not hear. `target` only for private messages. */
	double Volume(const ChatPerson& from, const ChatPerson& to, const ChatChannel& channel, Loudness loudness, bool voice, PlayerId target = 0) const;
	/** As Volume, for a voice: remembers the last answer for refreshMs and applies the hysteresis. */
	double VoiceVolume(uint64_t nowMs, const ChatPerson& from, const ChatPerson& to, const ChatChannel& channel, Loudness loudness);
	void Forget(PlayerId id);
	double DistanceVolume(double distance, Loudness loudness, double widen = 0) const;

private:
	double Compute(const ChatPerson& from, const ChatPerson& to, const ChatChannel& channel, Loudness loudness, bool voice, PlayerId target, double widen) const;
	struct Heard { uint64_t at; double volume; Loudness loudness; };
	std::map<std::pair<std::pair<PlayerId, PlayerId>, uint8_t>, Heard> Cache;
};

/**
 * Makes a text safe to show: valid UTF-8, no control characters, no marks that turn the writing direction, no spaces at the
 * ends, at most maxCharacters.
 */
OFA_API std::string CleanText(const std::string& text, size_t maxCharacters);

/** Replaces listed words with asterisks. Whole words, upper and lower case alike for the letters A-Z. */
class OFA_API WordFilter
{
public:
	void Add(const std::string& word);
	void Clear() { Words.clear(); }
	std::string Apply(const std::string& text) const;

private:
	std::set<std::string> Words;
};

/** "/name the rest" -> name, rest. False if it is not a command. "//text" is not: it means "/text". */
OFA_API bool ParseCommand(const std::string& text, std::string& name, std::string& rest);
}
