#include "hcu_chain_players.h"

#include <stdio.h>
#include <string.h>

#define CHECK(cond) do { if (!(cond)) { printf("FAIL line %d: %s\n", __LINE__, #cond); return 1; } } while (0)

static void make(hcu_chain_player_cfg *c, unsigned i)
{
	hcu_chain_player_cfg_default(c);
	c->color = (uint8_t)(i * 5 + 1);
	c->team = (uint8_t)(i & 1);
	c->button_preset = (uint8_t)(i % 5);
	c->joystick_preset = (uint8_t)(i % 4);
	c->look_sensitivity = (uint8_t)(10 - i);
	c->invert_look = (uint8_t)((i + 1) & 1);
	c->vibration_disabled = (uint8_t)(i & 1);
	c->invert_flight = (uint8_t)(i != 2);
	c->auto_center = (uint8_t)(i == 3);
}

int main(void)
{
	hcu_chain_player_cfg in[HCU_CHAIN_PLAYER_MAX], out[HCU_CHAIN_PLAYER_MAX], d;
	char text[HCU_CHAIN_PLAYER_TOKEN_MAX + 1];
	unsigned i, n;
	size_t len;

	hcu_chain_player_cfg_default(&d);
	CHECK(d.look_sensitivity == 3 && d.valid == 1 && d.color == 0 && d.team == 0);
	CHECK(d.button_preset == 0 && d.joystick_preset == 0 && !d.invert_look &&
		!d.vibration_disabled && !d.invert_flight && !d.auto_center);

	/* round trip for 1..4 players */
	for (i = 0; i < HCU_CHAIN_PLAYER_MAX; ++i)
		make(&in[i], i);
	for (n = 1; n <= HCU_CHAIN_PLAYER_MAX; ++n) {
		memset(out, 0, sizeof out);
		len = hcu_chain_players_format(in, n, text, sizeof text);
		CHECK(len == 1u + 8u * n && strlen(text) == len && text[0] == 'P');
		CHECK(hcu_chain_players_parse(text, out) == n);
		for (i = 0; i < n; ++i)
			CHECK(memcmp(&in[i], &out[i], sizeof in[i]) == 0);
	}

	/* 34-byte bound for four players, including the terminator */
	len = hcu_chain_players_format(in, 4, text, sizeof text);
	CHECK(len == 33 && sizeof(text) == 34);
	CHECK(HCU_CHAIN_PLAYER_TOKEN_MAX == 33);

	/* known byte layout for player 0 of a fixed config */
	hcu_chain_player_cfg_default(&d);
	d.color = 17; d.team = 1; d.invert_look = 1; d.vibration_disabled = 1;
	d.button_preset = 4; d.joystick_preset = 3; d.invert_flight = 1; d.auto_center = 1;
	d.look_sensitivity = 10;
	CHECK(hcu_chain_players_format(&d, 1, text, sizeof text) == 9);
	/* b0 = 17|32|64|128 = 0xf1, b1 = 4|24|32|64 = 0x7c, b2 = 0x0a, b3 = 0x80 */
	CHECK(strcmp(text, "Pf17c0a80") == 0);

	/* overflow */
	CHECK(hcu_chain_players_format(in, 4, text, 33) == 0);
	CHECK(hcu_chain_players_format(in, 1, text, 9) == 0);
	CHECK(hcu_chain_players_format(in, 1, text, 10) == 9);
	CHECK(hcu_chain_players_format(in, 0, text, sizeof text) == 0);
	CHECK(hcu_chain_players_format(in, 5, text, sizeof text) == 0);
	CHECK(hcu_chain_players_format(NULL, 1, text, sizeof text) == 0);

	/* malformed tokens */
	CHECK(hcu_chain_players_parse(NULL, out) == 0);
	CHECK(hcu_chain_players_parse("", out) == 0);
	CHECK(hcu_chain_players_parse("P", out) == 0);
	CHECK(hcu_chain_players_parse("V000000000", out) == 0);
	CHECK(hcu_chain_players_parse("P0000000", out) == 0);      /* short */
	CHECK(hcu_chain_players_parse("P000003080x", out) == 0);   /* bad length */
	CHECK(hcu_chain_players_parse("P00000308", out) == 0);     /* b3 != 0x80 */
	CHECK(hcu_chain_players_parse("P0000030g", out) == 0);     /* non hex */
	CHECK(hcu_chain_players_parse("P000003800000038000000380000003800000038", out) == 0); /* 5 players */

	/* a failed parse leaves the output untouched */
	memset(out, 0x5a, sizeof out);
	CHECK(hcu_chain_players_parse("P00000308", out) == 0);
	CHECK(out[0].color == 0x5a);

	/* clamping: colour 31 -> 0, sensitivity 0 and 200 -> 3, presets clamped */
	CHECK(hcu_chain_players_parse("P1f3f0080", out) == 1);
	CHECK(out[0].color == 0 && out[0].button_preset == 4 && out[0].joystick_preset == 3);
	CHECK(out[0].look_sensitivity == 3);
	CHECK(hcu_chain_players_parse("P1200c880", out) == 1);      /* colour 18, sensitivity 200 */
	CHECK(out[0].color == 0 && out[0].look_sensitivity == 3);
	CHECK(hcu_chain_players_parse("P1100c880", out) == 1);      /* colour 17 is valid */
	CHECK(out[0].color == 17);
	CHECK(hcu_chain_players_parse("P1100038080", out) == 0);    /* trailing bytes */
	CHECK(hcu_chain_players_parse("P11000B80", out) == 1 && out[0].look_sensitivity == 3); /* 11 > 10 */
	CHECK(hcu_chain_players_parse("P1100018080000000800000008000000080", out) == 0);

	printf("chain-players-ok\n");
	return 0;
}
