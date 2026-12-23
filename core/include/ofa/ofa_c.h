/*
 * OnlineForAll for any language that can call C: C#, GDScript through GDExtension, Rust, Lua...
 *
 * Rules
 *  - Texts are UTF-8 and end with 0. A null text counts as an empty one.
 *  - Functions that may fail return an ofa_error (0 = fine), the same numbers as ofa::Error.
 *  - Pointers inside an event or a member are valid until the next call with the same session.
 *  - One thread for each session.
 */
#ifndef OFA_C_H
#define OFA_C_H

#include <stddef.h>
#include <stdint.h>

#ifndef OFA_C_API
#if defined(_WIN32) && defined(OFA_BUILD_SHARED)
#define OFA_C_API __declspec(dllexport)
#elif defined(__GNUC__) && defined(OFA_BUILD_SHARED)
#define OFA_C_API __attribute__((visibility("default")))
#else
#define OFA_C_API
#endif
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ofa_session ofa_session;
typedef int32_t ofa_error;

typedef enum ofa_event_type {
	OFA_JOINED = 0, OFA_JOIN_FAILED, OFA_LEFT, OFA_RECONNECTING, OFA_RECONNECTED, OFA_HOST_CHANGED, OFA_LOBBY_CHANGED,
	OFA_PLAYER_JOINED, OFA_PLAYER_LEFT, OFA_PLAYER_CHANGED, OFA_MATCH_STARTED, OFA_MATCH_ENDED, OFA_CHAT, OFA_VOICE,
	OFA_GAME_MESSAGE, OFA_REFUSED, OFA_REPORTED, OFA_SUSPICIOUS
} ofa_event_type;

typedef struct ofa_config {
	uint32_t struct_size;      /* sizeof(ofa_config): lets the library grow without breaking old programs */
	const char* game_id;
	uint32_t game_version;
	uint16_t first_port;       /* 0: 47700, the ports where lobbies are looked for */
	uint32_t keep_place_ms;    /* how long the place of who lost the connection is kept */
	int32_t host_migration;    /* 0 or 1 */
	int32_t life_rule;         /* 0 everyone, 1 separated, 2 out may listen */
	int32_t hear_opponents;    /* Nearby channel, 0 or 1 */
	double nearby_full, nearby_max; /* distances of the normal voice; 0: defaults. Whisper is a third, shout three times */
} ofa_config;

typedef struct ofa_lobby_settings {
	uint32_t struct_size;
	const char* name;
	const char* mode;
	const char* map;
	const char* password;
	uint32_t max_players;
	int32_t teams;
	int32_t is_private;
	int32_t join_during_match;
	int32_t require_ready;
} ofa_lobby_settings;

typedef struct ofa_member {
	uint64_t id;
	const char* name;
	int32_t team;
	int32_t is_host, is_bot, is_ready, is_connected;
	uint32_t ping_ms;
} ofa_member;

typedef struct ofa_event {
	int32_t type;              /* ofa_event_type */
	ofa_error error;
	uint64_t player, other;
	int32_t channel;
	float volume;              /* Nearby: 0..1 */
	const char* text;          /* chat text, match data, reason of a report */
	const char* player_name;
	const uint8_t* data;       /* voice and game messages */
	uint32_t data_size;
	int32_t quick_id;          /* chat: -1 for a text */
	uint32_t quick_value;
} ofa_event;

typedef struct ofa_listing {
	uint64_t id;
	const char* address;       /* for ofa_join */
	const char* name;
	const char* mode;
	const char* map;
	uint32_t players, max_players, ping_ms;
	int32_t has_password, in_match, is_joinable;
} ofa_listing;

OFA_C_API const char* ofa_version(void);
OFA_C_API const char* ofa_error_name(ofa_error error);
/* A secret of 16 bytes, to be kept on the player's computer, and the number that comes from it. */
OFA_C_API void ofa_make_secret(uint8_t out[16]);
OFA_C_API uint64_t ofa_player_id(const uint8_t secret[16]);
OFA_C_API uint64_t ofa_now_ms(void);

/* Null: no free port, or a wrong configuration. */
OFA_C_API ofa_session* ofa_create(const ofa_config* config);
OFA_C_API void ofa_destroy(ofa_session* s);
/* Every frame; then ofa_poll until it returns 0. */
OFA_C_API void ofa_update(ofa_session* s, uint64_t now_ms);
OFA_C_API int32_t ofa_poll(ofa_session* s, ofa_event* out);

OFA_C_API ofa_error ofa_host(ofa_session* s, const ofa_lobby_settings* settings, uint64_t my_id, const char* my_name);
OFA_C_API ofa_error ofa_join(ofa_session* s, const char* address, uint64_t my_id, const char* my_name, const char* password);
OFA_C_API void ofa_leave(ofa_session* s);

OFA_C_API ofa_error ofa_search(ofa_session* s, const char* code);
OFA_C_API uint32_t ofa_listing_count(ofa_session* s);
OFA_C_API int32_t ofa_get_listing(ofa_session* s, uint32_t index, ofa_listing* out);

OFA_C_API int32_t ofa_is_active(ofa_session* s);
OFA_C_API int32_t ofa_is_host(ofa_session* s);
OFA_C_API uint16_t ofa_port(ofa_session* s);
OFA_C_API const char* ofa_lobby_code(ofa_session* s);
OFA_C_API uint64_t ofa_host_time(ofa_session* s);
OFA_C_API uint32_t ofa_member_count(ofa_session* s);
OFA_C_API int32_t ofa_get_member(ofa_session* s, uint32_t index, ofa_member* out);

OFA_C_API ofa_error ofa_set_ready(ofa_session* s, int32_t ready);
OFA_C_API ofa_error ofa_set_team(ofa_session* s, int32_t team);
OFA_C_API ofa_error ofa_set_attribute(ofa_session* s, const char* key, const char* value);
OFA_C_API ofa_error ofa_vote_kick(ofa_session* s, uint64_t player);
/* Host only. */
OFA_C_API ofa_error ofa_move_player(ofa_session* s, uint64_t player, int32_t team);
OFA_C_API ofa_error ofa_balance(ofa_session* s);
OFA_C_API ofa_error ofa_kick(ofa_session* s, uint64_t player);
OFA_C_API ofa_error ofa_ban(ofa_session* s, uint64_t player);
OFA_C_API ofa_error ofa_add_bot(ofa_session* s, const char* name, int32_t team, uint64_t* out_id);
OFA_C_API ofa_error ofa_remove_bot(ofa_session* s, uint64_t bot);
OFA_C_API ofa_error ofa_start_match(ofa_session* s, const char* match_data);
OFA_C_API ofa_error ofa_end_match(ofa_session* s);

/* Channels: 0 all, 1 team, 2 group, 3 nearby, 4 private. Loudness: 0 whisper, 1 normal, 2 shout. */
OFA_C_API ofa_error ofa_chat(ofa_session* s, uint8_t channel, const char* text, uint64_t to, int32_t loudness);
OFA_C_API ofa_error ofa_quick(ofa_session* s, uint8_t channel, uint16_t quick_id, uint32_t value);
OFA_C_API ofa_error ofa_voice(ofa_session* s, uint8_t channel, const uint8_t* packet, uint32_t size, int32_t loudness);
OFA_C_API void ofa_mute(ofa_session* s, uint64_t player, int32_t text, int32_t voice);
OFA_C_API ofa_error ofa_report(ofa_session* s, uint64_t player, const char* reason);
/* Host: where a player is, for the nearby channel, and whether they are in play. */
OFA_C_API void ofa_set_presence(ofa_session* s, uint64_t player, double x, double y, double z, int32_t alive);

/* player 0: from the host to everybody. From who is not the host it always goes to the host. */
OFA_C_API ofa_error ofa_send(ofa_session* s, uint64_t player, uint8_t channel, const uint8_t* data, uint32_t size, int32_t reliable);

#ifdef __cplusplus
}
#endif
#endif
