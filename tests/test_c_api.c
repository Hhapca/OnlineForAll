/* Compiled as C: it proves that the interface is really C, over real sockets. */
#include "ofa/ofa_c.h"

#include <stdio.h>
#include <string.h>

static ofa_session* Make(void)
{
	ofa_config c;
	memset(&c, 0, sizeof(c));
	c.struct_size = sizeof(c);
	c.game_id = "ofa-c-test";
	c.game_version = 1;
	c.first_port = 47800;
	c.keep_place_ms = 1000;
	c.hear_opponents = 1;
	c.nearby_full = 3;
	c.nearby_max = 15;
	return ofa_create(&c);
}

int RunCApiTest(void)
{
	int step = 0, result = 1;
	ofa_session* host = Make();
	ofa_session* client = Make();
	ofa_lobby_settings l;
	ofa_event e;
	ofa_listing found;
	uint64_t start = ofa_now_ms(), client_id = 0;
	uint8_t secret[16];
	memset(&l, 0, sizeof(l));
	l.struct_size = sizeof(l);
	l.name = "C lobby";
	l.max_players = 4;
	l.teams = 2;
	ofa_make_secret(secret);
	client_id = ofa_player_id(secret);
	if (!host || !client) { printf("    no free ports\n"); goto end; }
	if (ofa_host(host, &l, 1, "Host") != 0 || ofa_search(client, "") != 0) { goto end; }
	while (step < 3 && ofa_now_ms() - start < 8000)
	{
		ofa_update(host, ofa_now_ms());
		ofa_update(client, ofa_now_ms());
		if (step == 0 && ofa_get_listing(client, 0, &found) && strcmp(found.name, "C lobby") == 0)
		{
			if (ofa_join(client, found.address, client_id, "Client", "") != 0) { goto end; }
			step = 1;
		}
		while (ofa_poll(client, &e))
		{
			if (e.type == OFA_JOINED && step == 1)
			{
				ofa_set_presence(host, 1, 0, 0, 0, 1);
				ofa_set_presence(host, client_id, 5, 0, 0, 1);
				ofa_chat(client, 3, "hello", 0, 1);
				step = 2;
			}
		}
		while (ofa_poll(host, &e))
		{
			if (e.type == OFA_CHAT && strcmp(e.text, "hello") == 0 && strcmp(e.player_name, "Client") == 0 && e.volume > 0 && e.volume < 1) { step = 3; }
		}
	}
	result = step == 3 && ofa_member_count(host) == 2 ? 0 : 1;
	if (ofa_kick(client, 1) != 3 || strcmp(ofa_error_name(3), "NotHost") != 0 || ofa_chat(NULL, 0, "x", 0, 0) != 1) { result = 1; }
end:
	if (result) { printf("    stopped at step %d\n", step); }
	ofa_destroy(client);
	ofa_destroy(host);
	return result;
}
