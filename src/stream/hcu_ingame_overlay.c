/* In-game pause input.
 * Start opens the retail pause screen (ui\shell\multiplayer_game\pause_game\{1,2,4}p_pause_game: RESUME GAME / LEAVE
 * GAME and the A/B key), drawn by port/ps2/src/ps2_pause_menu.c from the layout tools/hcu_pause_menu.py reads out of
 * the retail map at build time. This only holds the state: which player paused, which item is focused, and what A and
 * B do. The simulation stays stopped while it is open.
 *
 * Select holds the retail scoreboard. While a companion session is up, this
 * draws that session's names and scores on top of it. */
#include "stream/hcu_ingame_overlay.h"
#include "stream/hcu_iop_handoff.h"
#include "stream/hcu_link.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* cseries and the game headers declare strnlen and random with the Xbox
 * signatures. newlib already declared them above; hide the Xbox names. */
#define strnlen halo_overlay_hide_strnlen
#define random halo_overlay_hide_random
#include "cseries.h"
#include "game/game.h"
#include "game/game_engine.h"
#include "game/players.h"
#include "input/input.h"
#include "memory/data.h"
#undef strnlen
#undef random
#include <kernel.h>
#include <iopcontrol.h>
#include <loadfile.h>
#include <sifrpc.h>

/* CE: port/ps2/src/ps2_pause_menu.c */
void halo_ps2_pause_menu_set(short local_player_index, short item);

#define NO_OWNER (-1)

static int s_primed;
static int s_owner = NO_OWNER;   /* the pad that opened the pause screen */
static int s_row;
static int s_held_pause;
static int s_prev_start[MAXIMUM_GAMEPADS];
static int s_prev_a, s_prev_b, s_prev_up, s_prev_down;
static unsigned s_frame = 0xffffffffu;

static void leave_game(void)
{
	static char elf[] = "cdrom0:\\HPS2_000.01;1";
	char *argv[1];
	argv[0] = elf;
	printf("HALO_PS2_LOCAL pause-leave %s\n", elf);
	fflush(stdout);
	hcu_iop_handoff_reset();
	LoadExecPS2(elf, 1, argv);
	printf("HALO_PS2_FAIL pause-leave returned\n");
}

static int edge(int down, int *prev)
{
	int pressed = down && !*prev;
	*prev = down;
	return pressed;
}

static void read_pad(int pad_index, int *start, int *accept, int *cancel, int *up, int *down)
{
	const struct gamepad_state *pad = input_get_gamepad_state((short)pad_index);
	*start = *accept = *cancel = *up = *down = 0;
	if (!pad) return;
	if (pad->buttons[_gamepad_binary_button_start]) *start = 1;
	if (pad->buttons[_gamepad_analog_button_a]) *accept = 1;
	if (pad->buttons[_gamepad_analog_button_b]) *cancel = 1;
	if (pad->buttons[_gamepad_binary_button_dpad_up] || pad->sticks[_gamepad_stick_left].y > 16000)
		*up = 1;
	if (pad->buttons[_gamepad_binary_button_dpad_down] || pad->sticks[_gamepad_stick_left].y < -16000)
		*down = 1;
}

static void poll_overlay(void)
{
	int pad_index, start, accept, cancel, up, down;
	if (!game_engine || !player_data || !player_data->valid || !player_data->data)
		return;
	/* the match is over and its carnage report has been shown: back to the start game menu */
	if (game_engine_postgame_done())
		leave_game();
	if (!s_primed) {
		s_primed = 1;
		for (pad_index = 0; pad_index < MAXIMUM_GAMEPADS; pad_index++) {
			read_pad(pad_index, &start, &accept, &cancel, &up, &down);
			s_prev_start[pad_index] = start;
		}
		return;
	}
	if (s_owner == NO_OWNER) {
		/* the first pad whose Start goes down opens its own player's pause screen */
		for (pad_index = 0; pad_index < MAXIMUM_GAMEPADS; pad_index++) {
			read_pad(pad_index, &start, &accept, &cancel, &up, &down);
			if (edge(start, &s_prev_start[pad_index]) && s_owner == NO_OWNER) {
				s_owner = pad_index;
				s_row = 0;
				s_prev_a = accept;
				s_prev_b = cancel;
				s_prev_up = up;
				s_prev_down = down;
			}
		}
	} else {
		for (pad_index = 0; pad_index < MAXIMUM_GAMEPADS; pad_index++) {
			if (pad_index == s_owner) continue;
			read_pad(pad_index, &start, &accept, &cancel, &up, &down);
			s_prev_start[pad_index] = start;
		}
		read_pad(s_owner, &start, &accept, &cancel, &up, &down);
		if (edge(start, &s_prev_start[s_owner])) s_owner = NO_OWNER;
		else if (edge(up, &s_prev_up)) s_row = 0;
		if (s_owner != NO_OWNER) {
			if (edge(down, &s_prev_down)) s_row = 1;
			if (edge(cancel, &s_prev_b)) s_owner = NO_OWNER;
			else if (edge(accept, &s_prev_a)) {
				if (s_row == 0) s_owner = NO_OWNER;
				else leave_game();
			}
		}
	}
	if (game_time_initialized()) {
		if (s_owner != NO_OWNER) {
			game_time_set_paused(TRUE);
			hcu_online_set_paused(1);
			s_held_pause = 1;
		} else if (s_held_pause) {
			game_time_set_paused(FALSE);
			hcu_online_set_paused(0);
			s_held_pause = 0;
		}
	}
}

static void draw_session_scoreboard(text_batch_t *tb, int view_w, int view_h)
{
	int listed, i, x, y;
	if (!tb || !hcu_chain_online) return;
	listed = hcu_link_score_count();
	if (listed <= 0) return;
	x = 512 / 2 - view_w / 2 + 24;
	y = 448 / 2 - view_h / 2 + 36;
	text_batch_print(tb, x, y, 0x00f0f0f0u, "SCORE");
	for (i = 0; i < listed && i < 16; ++i) {
		char name[32], line[64];
		int score = 0, local = 0;
		if (!hcu_link_score_at(i, name, (int)sizeof name, &score, &local)) break;
		snprintf(line, sizeof line, "%s  %d", name, score);
		text_batch_print(tb, x, y + 14 + i * 12, local ? 0x00fff0a0u : 0x00f0f0f0u, line);
	}
}

/* The respawn countdown, while the player is dead online: the engine's own state message ("Rejoin in N") is not drawn on
 * the PS2, so the overlay draws it. The console's unit waits for the host, so it holds at 1 until the host has the player
 * alive again. */
static void draw_respawn_timer(text_batch_t *tb, int view_w, int view_h)
{
	struct player_datum *player;
	char line[32];
	long seconds;
	if (!tb || !hcu_chain_online) return;
	player = player_try_and_get(local_player_get_player_index(0));
	if (!player || player->unit_index != NONE || player->statistics.deaths <= 0 || player->respawn_timer <= 0) return;
	seconds = (player->respawn_timer + 29) / 30;
	snprintf(line, sizeof line, "RESPAWN IN %ld", seconds);
	text_batch_print(tb, 512 / 2 - (int)strlen(line) * 4, 448 / 2 - view_h / 2 + view_h / 5, 0x00ffffffu, line);
	(void)view_w;
}

void hcu_ingame_overlay_draw(text_batch_t *tb, int view_w, int view_h,
	unsigned view_index, unsigned frame)
{
	short player;
	if (!game_engine || !player_data || !player_data->valid) return;
	if (view_index == 0)
		draw_session_scoreboard(tb, view_w, view_h);
	if (view_index == 0)
		draw_respawn_timer(tb, view_w, view_h);
	if (frame == s_frame) return;
	s_frame = frame;
	poll_overlay();
	for (player = 0; player < MAXIMUM_LOCAL_PLAYERS; player++)
		halo_ps2_pause_menu_set(player, (short)(player == s_owner ? s_row : -1));
}
