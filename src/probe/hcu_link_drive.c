/* Drives the game's hcu_link_net startup. Not a release image. */
#include <stdio.h>
#include <string.h>
#include <kernel.h>
#include <delaythread.h>
#include <iopcontrol.h>
#include <iopheap.h>
#include <loadfile.h>
#include <sifrpc.h>
#include <sbv_patches.h>
#include "stream/hcu_link.h"

#ifdef HCU_NET_PROBE_USE_CONFIG
#include "hcu_net_probe_config.h"
#else
#define HCU_PROBE_HOST "192.168.1.224"
#define HCU_PROBE_PORT 16467
#define HCU_PROBE_CYCLES 1
#define HCU_PROBE_PRELUDE 0
#define HCU_PROBE_RESET 1
#define HCU_PROBE_BROWSER 0
#define HCU_PROBE_SESSION 0
#define HCU_PROBE_MAP "bloodgulch"
#endif
#ifndef HCU_PROBE_BROWSER
#define HCU_PROBE_BROWSER 0
#define HCU_PROBE_MAP "bloodgulch"
#endif
#ifndef HCU_PROBE_SESSION
#define HCU_PROBE_SESSION 0
#endif
#if HCU_PROBE_PRELUDE
#include "hcu_net_prelude.h"
#endif

static void stage(const char *name, int result)
{
	printf("HCU_NET_PROBE stage=%s result=%d\n", name, result);
	fflush(stdout);
}

#if HCU_PROBE_SESSION
static int session(void)
{
	int i, asked_decoy = 0, asked = 0, sent_input = 0;
	char map[32], token[40];
	int teams = 0, team = 0;
	for (i = 0; i < 20000; ++i) {
		const hcu_link_game *games = NULL;
		int n, g;
		hcu_link_net_pump();
		if (hcu_link_net_failed()) return -1;
		n = hcu_link_games(&games);
		if (!asked_decoy && n > 0) {
			stage("games", n);
			for (g = 0; g < n; ++g) {
				if (games[g].id != 1001u) continue;
				stage("refuse", 1001);
				hcu_link_queue_join(1001u);
				asked_decoy = 1;
				break;
			}
		}
		if (asked_decoy && !asked) {
			if (hcu_link_take_load(map, (int)sizeof map, &teams, &team))
				return -1;
			if (strstr(hcu_link_status(), "INVITE")) {
				stage("refused", 1001);
				for (g = 0; g < n; ++g) {
					if (strcmp(games[g].map, HCU_PROBE_MAP) != 0 || games[g].id == 1001u)
						continue;
					stage("join", (int)games[g].id);
					hcu_link_queue_join(games[g].id);
					asked = 1;
					break;
				}
			}
		}
		if (asked == 1 && hcu_link_take_load(map, (int)sizeof map, &teams, &team)) {
			const char *got = hcu_link_load_token();
			hcu_link_control control;
			printf("HCU_NET_PROBE stage=load map=%s teams=%d token=%s\n",
				map, teams, got ? got : "");
			if (strcmp(map, HCU_PROBE_MAP) != 0 || teams != 0 || !got || strcmp(got, "hcu1007") != 0)
				return -1;
			strncpy(token, got, sizeof token - 1);
			token[sizeof token - 1] = '\0';
			hcu_link_net_disconnect();
			hcu_link_reset();
			hcu_link_set_resume(token);
			if (hcu_link_net_start(HCU_PROBE_HOST, HCU_PROBE_PORT) != 0)
				return -1;
			memset(&control, 0, sizeof control);
			control.tick = 1;
			hcu_link_queue_control(&control);
			sent_input = 1;
			stage("resumed", 0);
			asked = 2;
		}
		if (asked == 2) {
			const hcu_link_game *again = NULL;
			if (hcu_link_games(&again) > 0) return -1;
			(void)sent_input;
			if (hcu_link_score_marks() == 7) {
				stage("PASS", 1007);
				return 0;
			}
		}
		DelayThread(10000);
	}
	return -1;
}
#endif

#if HCU_PROBE_BROWSER
static int browser(void)
{
	int i, listed = 0, asked = 0, joined_id = 0;
	char map[32];
	int teams = 0, team = 0;
	for (i = 0; i < 20000; ++i) {
		const hcu_link_game *games = NULL;
		int n, g;
		hcu_link_net_pump();
		if (hcu_link_net_failed()) return -1;
		n = hcu_link_games(&games);
		if (n > 0 && !listed) {
			stage("games", n);
			listed = 1;
		}
		if (!asked) {
			for (g = 0; g < n; ++g) {
				if (strcmp(games[g].map, HCU_PROBE_MAP) != 0) continue;
				joined_id = (int)games[g].id;
				stage("join", joined_id);
				hcu_link_queue_join(games[g].id);
				asked = 1;
				break;
			}
		}
		if (hcu_link_take_load(map, (int)sizeof map, &teams, &team)) {
			printf("HCU_NET_PROBE stage=load map=%s teams=%d\n", map, teams);
			if (strcmp(map, HCU_PROBE_MAP) == 0 && teams == 0) {
				stage("PASS", joined_id);
				return 0;
			}
			return -1;
		}
		DelayThread(10000);
	}
	return -1;
}
#endif

int main(void)
{
	int i, cycle = 0;
	SifInitRpc(0);
	stage("boot", 0);
	if (HCU_PROBE_RESET) {
		while (!SifIopReset("", 0)) {}
		while (!SifIopSync()) {}
		SifInitRpc(0);
	}
	SifLoadFileInit();
	SifInitIopHeap();
	sbv_patch_enable_lmb();
	stage("rpc", HCU_PROBE_PRELUDE);
#if HCU_PROBE_PRELUDE
	if (hcu_net_prelude_load(HCU_PROBE_PRELUDE) != 0) goto fail;
#endif
	stage("prelude", HCU_PROBE_PRELUDE);
	if (hcu_link_net_start(HCU_PROBE_HOST, HCU_PROBE_PORT) != 0) goto fail;
#if HCU_PROBE_SESSION
	if (session() != 0) goto fail;
	SleepThread();
	return 0;
#elif HCU_PROBE_BROWSER
	if (browser() != 0) goto fail;
	SleepThread();
	return 0;
#else
	for (i = 0; i < 20000 && cycle < HCU_PROBE_CYCLES; ++i) {
		hcu_link_net_pump();
		if (hcu_link_net_failed()) goto fail;
		if (hcu_link_state() == HCU_LINK_CONNECTED) {
			++cycle;
			stage("welcome-received", cycle);
			if (cycle >= HCU_PROBE_CYCLES) break;
			hcu_link_net_disconnect();
			hcu_link_reset();
			if (hcu_link_net_start(HCU_PROBE_HOST, HCU_PROBE_PORT) != 0) goto fail;
		}
		DelayThread(10000);
	}
	if (cycle < HCU_PROBE_CYCLES) goto fail;
	stage("PASS", cycle);
#endif
	SleepThread();
	return 0;
fail:
	stage("FAIL", cycle);
	SleepThread();
	return 1;
}
