/* Optional parent machine entry for the CE gameplay closure.
 * The ordinary halo-ps2 viewer remains the default build target. */
#include "core/mem.h"
#include "platform/pad.h"
#include "platform/video.h"
#include "stream/hcu_memory_bind.h"
#include "stream/hcu_memory_profile.h"
#include "stream/hcu_owner_telemetry.h"
#include "stream/hcu_map_service.h"
#include "stream/hcu_file_bridge.h"
#include "stream/file.h"
#include "stream/hp2.h"
#include "stream/hcu_render_snapshot.h"
/* C3:snapshot begin */
#if defined(HCU_C3_FRAME_SNAPSHOT)
#include "stream/hcu_snapshot_bank.h"
#endif
/* C3:snapshot end */
#include "stream/hcu_storage_boot.h"
#include "stream/hcu_boot_diag.h"
#if defined(HALO_PS2_OPL_DIAG_TELEMETRY) && HALO_PS2_OPL_DIAG_TELEMETRY
#include "stream/hcu_opl_diag_telemetry.h"
#endif
#include "stream/hcu_telemetry.h"
#include "stream/hcu_telemetry_wire.h"
#include "halo_ps2_cache.h"
#include "halo_ps2_bitmap_frame.h"
#include "ps2_step8_memory_owners.h"
#include "stream/hcu_bitmap_renderer.h"
#include "stream/hcu_bitmap_screen_effect.h"
#include "stream/hcu_bitmap_owner_layout.h"
#include "stream/hcu_batch_profile.h"
#include "stream/hcu_main_menu.h"
#include "stream/hcu_online_menu.h"
#include "stream/hcu_link.h"
#include "stream/hcu_iop_handoff.h"
#include "stream/hcu_map_table.h"
#include "game/hcu_chain_variant.h"
#include "game/hcu_chain_players.h"
#include "stream/hcu_loading_screen.h"
#include "stream/hcu_load_trace.h"
#include "stream/hcu_spu_playback.h"

#include "stream/hcu_bitmap_defer_probe.h"
#include "stream/hcu_batch_profile.h"
#include "stream/hcu_c3_phase_probe.h"
#if defined(HALO_PS2_C3_SESSION_TRACE) && HALO_PS2_C3_SESSION_TRACE
#include "stream/hcu_session_trace.h"
extern short player_control_get_zoom_level(short local_player_index);
volatile hcu_session_trace g_hcu_c3_session_trace;
#endif
#include <kernel.h>
#include <dma.h>
#include <draw.h>
#include <graph.h>
#include <gs_psm.h>
#include <packet2.h>
#include "platform/timer.h"
#include "render/bsp_render.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include "stream/hcu_render_objects.h"
#include "stream/hcu_fx_bitmap.h"
#include "stream/hcu_ingame_overlay.h"

#if HCU_C3_OBJECT_PREPARE_CACHE
static uint8_t *s_c3_prepare_guard;
#define HCU_C3_PREPARE_SCRATCH_WORST (15u + HCU_OBJECT_PREPARE_STORAGE_BYTES + MEM_LAYOUT_V2_GUARD_BYTES)
#else
#define HCU_C3_PREPARE_SCRATCH_WORST 0u
#endif
#if defined(HCU_C3_OBJECTS)
static uint8_t *s_c3_fx_descriptor_guard;
static int hcu_guard_intact(const uint8_t *guard, uint8_t pattern);
#define HCU_C3_FX_CACHE_SCRATCH_WORST (15u + sizeof(hcu_fx_descriptor_cache) + MEM_LAYOUT_V2_GUARD_BYTES)
#else
#define HCU_C3_FX_CACHE_SCRATCH_WORST 0u
#endif

#if defined(HCU_BITMAP_FRAME_EE_TIMER)
uint32_t hcu_bitmap_frame_ee_timer_read(void) { return timer_cycles(); }
#endif

/* Verbose C3 counters are opt-in: serial printf output stalls the guest and
 * materially distorts frame time. Keep failure and lifecycle messages live. */
#if defined(HALO_PS2_C3_TELEMETRY) && HALO_PS2_C3_TELEMETRY
#define HCU_C3_TELEM_PRINTF(...) printf(__VA_ARGS__)
#define HCU_C3_TELEMETRY_ENABLED 1
#else
#define HCU_C3_TELEM_PRINTF(...) ((void)0)
#define HCU_C3_TELEMETRY_ENABLED 0
#endif

/* Timing is independently opt-in so sparse frame measurements do not need
 * verbose diagnostics. Full telemetry also enables timing. */
#if (defined(HALO_PS2_C3_TIMING) && HALO_PS2_C3_TIMING) || \
	(defined(HALO_PS2_C3_PHASE_PROBE) && HALO_PS2_C3_PHASE_PROBE) || HCU_C3_TELEMETRY_ENABLED || \
	(defined(HALO_PS2_C3_LAG_TRACE) && HALO_PS2_C3_LAG_TRACE)
#define HCU_C3_TIMING_ENABLED 1
#else
#define HCU_C3_TIMING_ENABLED 0
#endif
/* The phase probe publishes through PINE and needs no serial output: only TIMING/TELEMETRY print. */
#if (defined(HALO_PS2_C3_TIMING) && HALO_PS2_C3_TIMING) || HCU_C3_TELEMETRY_ENABLED
#define HCU_C3_TIMING_LOG_ENABLED 1
#else
#define HCU_C3_TIMING_LOG_ENABLED 0
#endif

/* Make the C3 renderer guard visible to the runtime initializer above the
 * map callbacks. This generated header exists only for the explicit --render
 * build; other guests retain their no-bitmap/headless contract. */
#if defined(HCU_C3) && defined(HALO_HCU_HEADLESS_RUNTIME_GUEST) && defined(__has_include)
#if __has_include(<hcu_c3_render.h>)
#include <hcu_c3_render.h>
#define HCU_C3_RENDER_BUILT 1
#endif
#endif
#include "stream/hcu_bitmap_runtime.h"
#include "stream/hcu_profile_metadata.h"

#ifdef HALO_PS2_M2_ANIMATION_TRACE
#include "ps2_animation_trace.h"
#endif

/* C2.4 production image: tools/c2_profile_image_header.py pins one partition
 * row's package, metadata, source maps and datum table. The EE build names the
 * generated header with HALO_HCU_PROFILE_IMAGE_HEADER. */
#ifdef HALO_HCU_PROFILE_IMAGE_HEADER
#include HALO_HCU_PROFILE_IMAGE_HEADER
/* Decode scratch for one 64 KiB segment, carved from the section scratch arena. */
#define HCU_C2_STREAM_SCRATCH_BYTES 65536u

#ifdef HALO_HCU_HEADLESS_RUNTIME_GUEST
/* The headless runtime guest (CE main.c, HALO_PS2_C2_PRODUCTION_RUNTIME_GUEST)
 * loads whichever map and scenario the generated row header pins. CE's main.c
 * defines these buffers (so the rooted CE image has no unresolved symbol and
 * one rooted object serves every row); this entry fills them before the shell. */
extern char hcu_c2_runtime_map_name[64];
extern char hcu_c2_runtime_scenario_path[256];
extern int hcu_chain_launch_present;
extern unsigned hcu_chain_game_type;
extern unsigned hcu_chain_score;
extern short hcu_chain_players;
/* Weak so a closure built before these buffers still links. A newer closure
 * defines them strongly and that copy is the one CE reads. */
hcu_chain_player_cfg hcu_chain_players_cfg[HCU_CHAIN_PLAYER_MAX] __attribute__((weak));
unsigned hcu_chain_players_count __attribute__((weak));
static char s_chain_scenario[256];
#endif
/* Opt-in C2.8 successor guest: tools/c2_profile_boot_matrix.py --successor puts
 * hcu_c2_successor.h (mode) and hcu_c2_succ_image.h (the successor row's image,
 * HCU_C2_SUCC_* names) on the include path. Without both, none of the successor
 * code below is compiled and the image is the plain single-row guest. */
#if defined(HALO_HCU_HEADLESS_RUNTIME_GUEST) && defined(__has_include)
#if __has_include(<hcu_c2_successor.h>) && __has_include(<hcu_c2_succ_image.h>)
#include <hcu_c2_successor.h>
#include <hcu_c2_succ_image.h>
#define HCU_C2_SUCCESSOR_BUILT 1
extern char hcu_c2_successor_map_name[64];
extern char hcu_c2_successor_scenario_path[256];
extern volatile int hcu_c2_successor_fault_armed;
extern unsigned hcu_c2_successor_fault_count;
#endif
#endif
#endif

#ifndef HALO_HCU_TAG_CACHE_BYTES
#define HALO_HCU_TAG_CACHE_BYTES 2097152u
#endif
#ifndef HALO_HCU_ASSET_ROOT
#define HALO_HCU_ASSET_ROOT "host:/"
#endif

/* config/memory-budget.json. Physical EE layout, derived from named
 * constants: 1 MiB low kernel, then elf_static holding the
 * file-backed ELF sections, then the single boot backing (MEM_LAYOUT_V2_BYTES),
 * then the uncommitted reserve up to the 0x01f80000 high kernel reservation.
 * ELF NOBITS is charged to resident_gameplay, not to elf_static. */
#define HCU_LOW_KERNEL_BYTES 0x00100000u
#include "stream/hcu_memory_budget_generated.h"
/* The phase-probe ELF carries about 5 KB of measurement code the shipping ELF does not, and the shipping layout has a
 * few hundred bytes of slack. The probe's file-backed span, and the boot backing after it, may start this much
 * higher, taken from the uncommitted reserve; shipping builds may not. */
#if defined(HALO_PS2_C3_PHASE_PROBE) && HALO_PS2_C3_PHASE_PROBE
#define HCU_BOOT_CHECK_PROBE_SLACK 4096u
#else
#define HCU_BOOT_CHECK_PROBE_SLACK 0u
#endif
#define HCU_FILE_BACKED_END (HCU_LOW_KERNEL_BYTES + HCU_ELF_STATIC_BYTES + HCU_BOOT_CHECK_PROBE_SLACK)
#define HCU_RESERVE_START (HCU_FILE_BACKED_END + (unsigned)MEM_LAYOUT_V2_BYTES)
#define HCU_RESERVE_END 0x01f80000u
#define HCU_RESERVE_BYTES (HCU_RESERVE_END - HCU_RESERVE_START)
/* Partition row bound before CE allocation. The default "bootstrap" keeps the
 * unqualified 2 MiB tag span and is logged as such; any other name must be a
 * row of hcu_memory_partition_select_v2() or boot fails closed. */
#ifndef HALO_HCU_PARTITION_PROFILE
#define HALO_HCU_PARTITION_PROFILE "bootstrap"
#endif
#include "stream/hcu_render_telemetry.h"
#include "halo_ps2_owner_counters.h"
/* C3:world begin */
#if defined(HCU_C3)
#include "stream/hcu_render_world.h"
#endif
/* C3:world end */

static hcu_map_service s_map_service;
static int s_menu_launch_requested;
/* r219: a 16:9 display stretches this 4:3 frame. The camera keeps the pane's
 * pixel aspect. ps2_render_fov_adjust makes that stretched picture 90 degrees. */
static int s_hcu_widescreen = 1;

static float hcu_output_view_aspect(int view_w, int view_h)
{
	(void)s_hcu_widescreen;
	if (view_w <= 0 || view_h <= 0)
		return (float)VIDEO_WIDTH / (float)VIDEO_HEIGHT;
	return (float)view_w / (float)view_h;
}

/* CE's local connection asks for the menu choice before loading a map. */
int hcu_ps2_menu_launch(char *scenario, unsigned capacity,
	unsigned *game_type, unsigned *score, short *players)
{
	static const int ctf_scores[5] = {1, 3, 5, 10, 15};
	static const int general_scores[5] = {1, 2, 5, 10, 15};
	static const int slayer_scores[5] = {5, 10, 15, 25, 50};
	static const int race_scores[6] = {1, 3, 5, 10, 15, 25};
	const hcu_main_menu_session *session;
	const hcu_main_menu_variant *rules;
	const hcu_mp_map *chosen;
	unsigned played;
	if (!s_menu_launch_requested || !scenario || !game_type || !score || !players || !capacity)
		return 0;
	session = hcu_main_menu_selected_session();
	if (session->map >= HCU_MAIN_MENU_MAP_COUNT || session->map >= HCU_MP_MAP_COUNT ||
		session->variant.game_type >= HCU_MAIN_MENU_GAME_TYPE_COUNT) return 0;
	rules = &session->variant;
	chosen = &hcu_mp_maps[session->map];
	if (strlen(chosen->scenario) >= capacity) return 0;
	memcpy(scenario, chosen->scenario, strlen(chosen->scenario) + 1u);
	played = rules->game_type;
	if (!hcu_mp_map_supports(session->map, played))
		played = HCU_GAME_SLAYER;
	*players = session->player_count ? session->player_count : 1;
	*game_type = played;
	*score = played == HCU_GAME_CTF ?
		ctf_scores[rules->score_index % 5u] : played == HCU_GAME_RACE ?
		race_scores[rules->score_index % 6u] :
		(played == HCU_GAME_SLAYER || played == HCU_GAME_TEAM_SLAYER) ?
		slayer_scores[rules->score_index % 5u] : general_scores[rules->score_index % 5u];
	printf("HALO_PS2_LOCAL menu-launch map=%s game=%u score=%u\n", chosen->name,
		played, *score);
	return 1;
}

#if defined(HALO_PS2_MAIN_MENU) && !defined(HALO_HCU_HEADLESS_RUNTIME_GUEST)
#include <fcntl.h>
#include <iopcontrol.h>
#include <loadfile.h>
#include <sifrpc.h>
#include <unistd.h>

/* The menu image carries no gameplay renderer. START GAME hands the chosen map
 * and rules to the C3 realtime-render image on the same disc. It never returns
 * on success; any failure leaves the IOP untouched so the menu image continues. */
static void hcu_chain_rules_from_menu(const hcu_main_menu_variant *v, unsigned char *rules)
{
	int i;
	for (i = 0; i < HCU_CHAIN_RULE_BYTES; ++i)
		rules[i] = 0;
	if (!v)
		return;
	rules[HCU_RULE_GAME] = v->game_type;
	rules[HCU_RULE_TEAMS] = v->teams;
	rules[HCU_RULE_TIME] = v->time_limit;
	rules[HCU_RULE_HEALTH] = v->maximum_health;
	rules[HCU_RULE_SHIELDS] = v->shields;
	rules[HCU_RULE_LIVES] = v->lives;
	rules[HCU_RULE_RESPAWN] = v->respawn_time;
	rules[HCU_RULE_RESPAWN_GROWTH] = v->respawn_growth;
	rules[HCU_RULE_ODD_MAN] = v->odd_man_out;
	rules[HCU_RULE_INVISIBLE] = v->invisible_players;
	rules[HCU_RULE_SUICIDE] = v->suicide_penalty;
	rules[HCU_RULE_GRENADES] = v->infinite_grenades;
	rules[HCU_RULE_VEHICLES] = v->vehicle_set;
	rules[HCU_RULE_WEAPONS] = v->weapon_set;
	rules[HCU_RULE_STARTING] = v->starting_equipment;
	rules[HCU_RULE_RADAR] = v->radar_display;
	rules[HCU_RULE_RADAR_PLAYERS] = v->other_players_radar;
	rules[HCU_RULE_FRIENDS] = v->friends_on_screen;
	rules[HCU_RULE_CTF_ASSAULT] = v->ctf_assault;
	rules[HCU_RULE_CTF_SINGLE] = v->ctf_single_flag;
	rules[HCU_RULE_CTF_RESET] = v->ctf_flag_must_reset;
	rules[HCU_RULE_CTF_HOME] = v->ctf_flag_at_home;
	rules[HCU_RULE_KING_MOVING] = v->king_moving_hill;
	rules[HCU_RULE_SLAYER_DEATH] = v->slayer_death_bonus;
	rules[HCU_RULE_SLAYER_ORDER] = v->slayer_kill_in_order;
	rules[HCU_RULE_SLAYER_PENALTY] = v->slayer_kill_penalty;
	rules[HCU_RULE_BALL_WITH] = v->oddball_trait_with_ball;
	rules[HCU_RULE_BALL_WITHOUT] = v->oddball_trait_without_ball;
	rules[HCU_RULE_BALL_SPEED] = v->oddball_speed_with_ball;
	rules[HCU_RULE_BALL_TYPE] = v->oddball_ball_type;
	rules[HCU_RULE_BALL_RANDOM] = v->oddball_random_start;
	rules[HCU_RULE_BALL_COUNT] = v->oddball_ball_count;
	rules[HCU_RULE_RACE_SCORING] = v->race_team_scoring;
	rules[HCU_RULE_RACE_TYPE] = v->race_type;
}

/* The disc ELF is the packaged one. A newer host: copy in the boot
 * directory is used when HostFs can see it, so a relink is playable
 * before the ISO is packed again. */
static const char *hcu_chain_elf(const hcu_mp_map *chosen, char *host_path, size_t cap)
{
	const char *leaf = strrchr(chosen->elf, '\\');
	const char *semi;
	int fd;
	leaf = leaf ? leaf + 1 : chosen->elf;
	semi = strchr(leaf, ';');
	if (!semi || (size_t)(semi - leaf) + 6 >= cap)
		return chosen->elf;
	memcpy(host_path, "host:", 5);
	memcpy(host_path + 5, leaf, (size_t)(semi - leaf));
	host_path[5 + (semi - leaf)] = '\0';
	fd = open(host_path, O_RDONLY);
	if (fd < 0)
		return chosen->elf;
	close(fd);
	return host_path;
}

/* Weak default so the menu image links before the menu supplies per-player
 * settings (hcu_main_menu.c defines the strong symbol): the session player
 * count with default settings. */
__attribute__((weak)) void hcu_main_menu_selected_players(
	hcu_chain_player_cfg out[HCU_CHAIN_PLAYER_MAX], unsigned *count)
{
	const hcu_main_menu_session *session = hcu_main_menu_selected_session();
	unsigned n = session && session->player_count ? session->player_count : 1u;
	unsigned i;
	if (n > HCU_CHAIN_PLAYER_MAX) n = HCU_CHAIN_PLAYER_MAX;
	for (i = 0; i < HCU_CHAIN_PLAYER_MAX; ++i)
		hcu_chain_player_cfg_default(&out[i]);
	if (count) *count = n;
}

static void hcu_chain_to_gameplay(void)
{
	char scenario[96], game[16], score[16], players[16], widescreen[8], rules_text[80], render_profile[8], fov_text[8];
	char online_flag[4], link_host[16], link_port[8], host_elf[48], players_text[HCU_CHAIN_PLAYER_TOKEN_MAX + 1];
	char resume_text[48];
	hcu_chain_player_cfg player_cfg[HCU_CHAIN_PLAYER_MAX];
	unsigned cfg_count = 0;
	unsigned char rules[HCU_CHAIN_RULE_BYTES];
	const hcu_main_menu_session *session = hcu_main_menu_selected_session();
	const hcu_mp_map *chosen;
	const char *elf;
	const char *token = NULL;
	unsigned game_type = 0, game_score = 0;
	short player_count = 1;
	char *argv[14];
	int exec_argc = 13;
	int probe;
	if (!hcu_ps2_menu_launch(scenario, sizeof scenario, &game_type, &game_score, &player_count))
		return;
	if (session->map >= HCU_MP_MAP_COUNT)
		return;
	chosen = &hcu_mp_maps[session->map];
	if (hcu_online_launch_pending()) {
		int requested = hcu_online_map_index(hcu_online_launch_map());
		if (requested < 0 || !hcu_online_map_installed((unsigned)requested)) {
			printf("HALO_PS2_FAIL online map unavailable map=%s\n", hcu_online_launch_map());
			return;
		}
		chosen = &hcu_mp_maps[requested];
		game_type = hcu_online_launch_game_type();
		if (session->map != (unsigned)requested)
			printf("HALO_PS2_LOCAL online map handoff corrected requested=%s selected=%s\n",
				chosen->name, hcu_mp_maps[session->map].name);
		if (!hcu_mp_map_supports((unsigned)requested, game_type)) {
			printf("HALO_PS2_FAIL online mode unavailable map=%s mode=%u\n", chosen->name, game_type);
			return;
		}
		strncpy(scenario, chosen->scenario, sizeof scenario - 1);
		scenario[sizeof scenario - 1] = '\0';
	}
	elf = hcu_chain_elf(chosen, host_elf, sizeof host_elf);
	probe = open(elf, O_RDONLY);
	if (probe < 0) {
		printf("HALO_PS2_LOCAL chain-miss %s rc=%d\n", elf, probe);
		return;
	}
	(void)close(probe);
	snprintf(game, sizeof game, "%u", game_type);
	snprintf(score, sizeof score, "%u", game_score);
	snprintf(players, sizeof players, "%d", (int)player_count);
	snprintf(widescreen, sizeof widescreen, "%u", session->widescreen != 0);
	snprintf(render_profile, sizeof render_profile, "%u", hcu_main_menu_selected_render_profile());
	snprintf(fov_text, sizeof fov_text, "%u", hcu_main_menu_selected_fov());
	hcu_chain_rules_from_menu(&session->variant, rules);
	if (hcu_online_launch_pending())
		rules[HCU_RULE_GAME] = (unsigned char)game_type;
	if (rules[HCU_RULE_GAME] != (unsigned char)game_type)
		rules[HCU_RULE_GAME] = (unsigned char)game_type;
	if (!hcu_chain_rules_format(rules, rules_text, (int)sizeof rules_text))
		rules_text[0] = '\0';
	argv[0] = (char *)elf;
	argv[1] = scenario; argv[2] = game; argv[3] = score; argv[4] = players;
	argv[5] = widescreen; argv[6] = rules_text; argv[7] = render_profile; argv[8] = fov_text;
	snprintf(online_flag, sizeof online_flag, "%d", hcu_online_launch_pending() ? 1 : 0);
	snprintf(link_host, sizeof link_host, "%s",
		hcu_online_launch_host()[0] ? hcu_online_launch_host() : "192.168.1.224");
	snprintf(link_port, sizeof link_port, "%u",
		hcu_online_launch_port() ? hcu_online_launch_port() : HCU_LINK_PORT_DEFAULT);
	argv[9] = online_flag; argv[10] = link_host; argv[11] = link_port;
	resume_text[0] = '\0';
	if (hcu_online_launch_pending()) {
		token = hcu_online_launch_token();
		if (token && token[0])
			snprintf(resume_text, sizeof resume_text, "T%s", token);
	}
	/* Players are compacted to local index 0..n-1; the token carries player_count entries. */
	hcu_main_menu_selected_players(player_cfg, &cfg_count);
	if (cfg_count != (unsigned)player_count)
		cfg_count = player_count > 0 && player_count <= (short)HCU_CHAIN_PLAYER_MAX ? (unsigned)player_count : 1u;
	if (!hcu_chain_players_format(player_cfg, cfg_count, players_text, sizeof players_text))
		players_text[0] = '\0';
	argv[12] = players_text;
	if (resume_text[0]) {
		argv[13] = resume_text;
		exec_argc = 14;
	}
	printf("HALO_PS2_LOCAL chain-load %s map=%s game=%s score=%s players=%s widescreen=%s render-profile=%s fov=%s rules=%s online=%s link=%s:%s player-cfg=%s token=%s\n",
		elf, scenario, game, score, players, widescreen, render_profile, fov_text, rules_text,
		online_flag, link_host, link_port, players_text, resume_text[0] ? resume_text + 1 : "");
	fflush(stdout);
	hcu_boot_diag_stage(HCU_BOOT_HANDOFF, 0);
	hcu_telemetry_flush();
	hcu_link_net_stop();
	hcu_iop_handoff_reset();
	hcu_boot_diag_note("chain ELF exec", 0, 0, 0);
	LoadExecPS2(elf, exec_argc, argv);
	printf("HALO_PS2_FAIL chain-load returned\n");
	hcu_boot_diag_fail(-10);
}
#endif

/* Batch profile input from CE's realtime loop. IDs: input, player, input-end,
 * game-time, publication, parent callback, snapshot, idle sleep. They are
 * disjoint; each is accumulated across catch-up steps before sparse output. */
#if HCU_C3_TIMING_ENABLED
void hcu_c3_batch_profile(unsigned steps, const unsigned long long *phase_ticks,
	unsigned long long interval_ticks, unsigned long long frequency, unsigned dropped)
{
	static hcu_batch_profile_accumulator accumulator;
	hcu_batch_profile_summary summary;
	unsigned i;
	int ready = hcu_batch_profile_add(&accumulator, steps, phase_ticks,
		interval_ticks, frequency, &summary);
	if (ready <= 0) return;
	printf("HALO_PS2_LOCAL c3-batch n=%u steps-mean=%.2f interval-ms=%.3f..%.3f bins<10,<20,<30,<40,<60,<100,<200,>=200=%u,%u,%u,%u,%u,%u,%u,%u input=%.3f player=%.3f input-end=%.3f game-time=%.3f publish=%.3f parent=%.3f snapshot=%.3f idle=%.3f dropped=%u\n",
		summary.count, (double)summary.step_total / summary.count,
		(double)summary.min_interval * 1000.0 / frequency, (double)summary.max_interval * 1000.0 / frequency,
		summary.interval_bins[0], summary.interval_bins[1], summary.interval_bins[2], summary.interval_bins[3], summary.interval_bins[4], summary.interval_bins[5], summary.interval_bins[6], summary.interval_bins[7],
		(double)summary.phase_sums[0] * 1000.0 / (frequency * summary.count), (double)summary.phase_sums[1] * 1000.0 / (frequency * summary.count),
		(double)summary.phase_sums[2] * 1000.0 / (frequency * summary.count), (double)summary.phase_sums[3] * 1000.0 / (frequency * summary.count),
		(double)summary.phase_sums[4] * 1000.0 / (frequency * summary.count), (double)summary.phase_sums[5] * 1000.0 / (frequency * summary.count),
		(double)summary.phase_sums[6] * 1000.0 / (frequency * summary.count), (double)summary.phase_sums[7] * 1000.0 / (frequency * summary.count), dropped);
}
#endif

#ifdef HCU_C3_RENDER_BUILT
#define HCU_C3_BITMAP_OWNER_BYTES (400u * 1024u)
#define HCU_C3_BITMAP_GUARD_BYTES 16u
#define HCU_C3_BITMAP_OWNER_CAP_BYTES (HCU_C3_BITMAP_OWNER_BYTES - HCU_C3_BITMAP_GUARD_BYTES)
#ifndef HCU_C3_BITMAP_UPLOAD_POOL_BYTES
#define HCU_C3_BITMAP_UPLOAD_POOL_BYTES (224u * 1024u)
#endif
#if HCU_C3_BITMAP_UPLOAD_POOL_BYTES > (256u * 1024u)
#error HCU_C3_BITMAP_UPLOAD_POOL_BYTES may reduce but never widen the measured bitmap pool
#endif
#define HCU_C3_BITMAP_SLOT_COUNT HALO_PS2_BITMAP_REQUEST_CAPACITY
#ifndef HCU_C3_BITMAP_RESIDENT
#define HCU_C3_BITMAP_RESIDENT 1
#endif
#define HCU_C3_BITMAP_DESCRIPTOR_CAPACITY 64u
#if defined(HCU_C3_OBJECTS)
#define HCU_C3_BITMAP_OBJECT_KEY_CAPACITY (80u * 32u)
#else
#define HCU_C3_BITMAP_OBJECT_KEY_CAPACITY 0u
#endif
hcu_bitmap_frame_owner hcu_c3_bitmap_frame_owner;
/* C3:bitmap begin */
static uint32_t s_c3b_last[6];
/* C3:bitmap end */
static halo_ps2_bitmap_request_queue *s_c3_bitmap_queue;
static hcu_bitmap_dispatch_context s_c3_bitmap_dispatch;
static hcu_bitmap_renderer s_c3_bitmap_renderer;
static arena_t s_c3_bitmap_owner_arena;
static hcu_profile_metadata_view s_c3_bitmap_metadata;
static uint32_t s_c3_bitmap_key_base;
static uint8_t *s_c3_bitmap_guard;
static int s_c3_bitmap_guard_failed;
static int s_c3_bitmap_bound;
#endif

/* C2.6 owner telemetry: one registry for every named owner. Arena-backed owners
 * are read live through their arena counters; cache owners through the CE cache
 * telemetry. Nested owners are never summed into their parent. */
typedef struct {
	const arena_t *arena;
	size_t capacity;
} hcu_owner_arena_ctx;

static hcu_owner_telemetry_t s_owner_telemetry;
static hcu_owner_arena_ctx s_owner_ctx[HCU_OWNER_COUNT];
static int s_partition_selected;
static hcu_memory_partition_t s_partition;
/* Residency table for the selected row's map service arena: one entry per
 * 64 KiB slot. Lives in ELF static storage, not in CE, so it is not charged to the row. */
#define HCU_PARTITION_RESIDENCY_SLOTS 16u
#define HCU_PARTITION_RESIDENCY_SLOT_BYTES HCU_MEMORY_PROFILE_RESIDENCY_SLOT_BYTES
static hcu_asset_residency_entry s_residency_entries[HCU_PARTITION_RESIDENCY_SLOTS];
static const char *s_partition_name = "bootstrap";

static int hcu_sample_arena(void *ctx, hcu_owner_sample_t *out)
{
	const hcu_owner_arena_ctx *c = (const hcu_owner_arena_ctx *)ctx;
	if (!c || !c->arena || !c->arena->base)
		return 0;
	out->capacity = c->arena->cap;
	out->used = c->arena->used;
	out->high = c->arena->high;
	out->failures = c->arena->failed_allocations;
	out->resets = c->arena->reset_count;
	return 1;
}

static int hcu_sample_dynamic_simulation(void *ctx, hcu_owner_sample_t *out)
{
	struct ps2_step8_dynamic_sim_diagnostics usage;
	(void)ctx;
	if (!out || !ps2_step8_dynamic_sim_diagnostics(&usage))
		return 0;
	out->capacity = (size_t)usage.capacity_bytes;
	out->used = (size_t)usage.used_bytes;
	out->high = (size_t)usage.high_water_bytes;
	out->failures = (uint32_t)usage.failed_allocations;
	out->resets = (uint32_t)usage.resets;
	return 1;
}

/* HCP decoded residency is sourced only from the live verified-segment table.
 * It is nested in render_chunks and never enters the backing-memory sum. */
static int hcu_sample_decoded_asset_residency(void *ctx, hcu_owner_sample_t *out)
{
	hcu_map_residency_report report;
	uint64_t failures;
	(void)ctx;
	if (!out || !hcu_map_service_residency_snapshot(&s_map_service, &report) ||
		!report.valid || !report.map.bound || !report.map.capacity_bytes)
		return 0;
	failures = (uint64_t)report.map.refused_pins + report.map.verify_failures;
	out->capacity = report.map.capacity_bytes;
	out->used = report.map.current_bytes;
	out->high = report.map.high_water_bytes;
	out->failures = failures > UINT32_MAX ? UINT32_MAX : (uint32_t)failures;
	out->resets = report.map.resets;
	return 1;
}

/* CE-owned pools report through the always-on port counters; ctx is the
 * HALO_PS2_OWNER_* index, not a pointer. */
static int hcu_sample_ce_owner(void *ctx, hcu_owner_sample_t *out)
{
	halo_ps2_owner_counters c;
	if (halo_ps2_owner_counters_get((int)(intptr_t)ctx, &c) != 0 || !c.capacity)
		return 0;
	out->capacity = c.capacity;
	out->used = c.used;
	out->high = c.high_water;
	out->failures = c.failures;
	out->resets = c.resets;
	return 1;
}

static int hcu_sample_tags(void *ctx, hcu_owner_sample_t *out)
{
	halo_ps2_cache_owner_telemetry usage;
	const hcu_owner_arena_ctx *c = (const hcu_owner_arena_ctx *)ctx;
	if (!c || c->capacity == 0)
		return 0;
	ps2_cache_get_owner_telemetry(&usage);
	out->capacity = c->capacity;
	out->used = usage.tag_current_bytes;
	out->high = usage.tag_peak_bytes;
	out->failures = usage.tag_failures;
	out->resets = usage.tag_resets;
	return 1;
}

static int hcu_sample_bsp(void *ctx, hcu_owner_sample_t *out)
{
	halo_ps2_cache_owner_telemetry usage;
	const hcu_owner_arena_ctx *c = (const hcu_owner_arena_ctx *)ctx;
	if (!c || c->capacity == 0)
		return 0;
	ps2_cache_get_owner_telemetry(&usage);
	out->capacity = c->capacity;
	out->used = usage.bsp_current_bytes;
	out->high = usage.bsp_peak_bytes;
	out->failures = usage.bsp_failures;
	out->resets = usage.bsp_resets;
	return 1;
}

/* The renderer's fence: 1 once the latest kick is retired, or when no kick has
 * been issued yet. Used as the legacy map gate and by the snapshot printer. */
static int hcu_renderer_drained(void *ctx)
{
	uint32_t kick;
	(void)ctx;
	kick = bsp_render_kick_seq();
	if (kick == 0)
		return 1;
	return bsp_render_fence_observed(kick) == 1;
}

/* The map service calls this only after successor validation has completed and
 * before CE disposes the old scenario. Defined alongside the opt-in C3 loop. */
static int hcu_renderer_quiesce(void *ctx);

/* The explicit headless runtime guest exits before CE's renderer loop. A
 * missing frame owner is safe there only while no bitmap frame or BSP kick
 * has ever started; all other builds keep requiring the real frame owner. */
#ifdef HALO_HCU_HEADLESS_RUNTIME_GUEST
/* C3:render begin */
#if defined(HCU_C3)
/* Set once the C3 render loop has drained GS/DMA, stopped reading the world and released its world
 * reader and media (hcu_c3_render_map_release); cleared when it loads a map. A started renderer in this
 * state has no reference to any map byte, so the headless release may proceed. */
static int s_c3_render_quiescent;
#endif
/* C3:render end */
static int hcu_renderer_never_started(void *ctx)
{
	(void)ctx;
	/* C3:render begin */
#if defined(HCU_C3)
	if (s_c3_render_quiescent && halo_ps2_bitmap_frame_is_active() == 0 &&
		hcu_bitmap_renderer_attachment_count() == 0 && hcu_renderer_drained(NULL))
		return 1;
#endif
	/* C3:render end */
	return bsp_render_kick_seq() == 0 &&
		halo_ps2_bitmap_frame_is_active() == 0 &&
		hcu_bitmap_renderer_attachment_count() == 0;
}
#endif

static void hcu_report_owner_telemetry(const char *phase)
{
	hcu_owner_report_t rep;
	int i;
	if (!hcu_owner_telemetry_snapshot(&s_owner_telemetry, &rep))
		return;
	hcu_telemetry_owner(&rep);
	printf("HALO_PS2_LOCAL owner-telemetry phase=%s partition=%s backing_cap=%u "
		"backing_used=%u backing_high=%u backing_failures=%u backing_resets=%u "
		"gs_cap=%u gs_used=%u gs_high=%u gs_failures=%u gs_resets=%u "
		"nested_within_parent=%d renderer_drained=%d\n",
		phase, s_partition_name,
		(unsigned)rep.backing_capacity, (unsigned)rep.backing_used,
		(unsigned)rep.backing_high, (unsigned)rep.backing_failures,
		(unsigned)rep.backing_resets,
		(unsigned)rep.gs_capacity, (unsigned)rep.gs_used, (unsigned)rep.gs_high,
		(unsigned)rep.gs_failures, (unsigned)rep.gs_resets, rep.nested_within_parent,
		hcu_renderer_drained(NULL));
	for (i = 0; i < (int)HCU_OWNER_COUNT; ++i) {
		const hcu_owner_row_t *row = &rep.rows[i];
		printf("HALO_PS2_LOCAL owner-telemetry phase=%s name=%s kind=%s parent=%s "
			"bound=%d cap=%u used=%u high=%u failures=%u resets=%u domain=%s\n",
			phase, row->name,
			row->kind == HCU_OWNER_KIND_NESTED ? "nested" : "backing",
			row->parent >= 0 ? rep.rows[row->parent].name : "-",
			row->bound,
			(unsigned)row->sample.capacity, (unsigned)row->sample.used,
			(unsigned)row->sample.high, (unsigned)row->sample.failures,
			(unsigned)row->sample.resets,
			row->domain == HCU_OWNER_DOMAIN_GS ? "gs" : "ee");
	}
}

/* Selects the partition row before any CE allocation or binding, logs it, and
 * binds it through the guarded v2 profile path. Returns 0 on success. */
static int hcu_select_and_bind_partition(mem_layout_v2_t *layout)
{
	const hcu_memory_profile_t *profile;
	if (strcmp(HALO_HCU_PARTITION_PROFILE, "bootstrap") == 0) {
		s_partition_name = "bootstrap";
		s_partition_selected = 0;
		printf("HALO_PS2_LOCAL partition-selected name=bootstrap qualified=0 tag=%u\n",
			(unsigned)HALO_HCU_TAG_CACHE_BYTES);
		return hcu_memory_bind_parent_v2(layout,
			(size_t)HALO_HCU_TAG_CACHE_BYTES);
	}
	profile = hcu_memory_partition_select_v2(HALO_HCU_PARTITION_PROFILE);
	if (!profile) {
		printf("[err] partition profile %s is not in the versioned table\n",
			HALO_HCU_PARTITION_PROFILE);
		return -1;
	}
	s_partition_name = HALO_HCU_PARTITION_PROFILE;
	printf("HALO_PS2_LOCAL partition-selected name=%s version=%u tag=%u bsp=%u texture=%u residency=%u qualified=1\n",
		s_partition_name, (unsigned)profile->version,
		(unsigned)profile->tag_cache_bytes,
		(unsigned)profile->structure_bsp_bytes,
		(unsigned)profile->render_texture_bytes,
		(unsigned)profile->residency_bytes);
	if (hcu_memory_bind_profile_v1(layout, profile, &s_partition) != 0)
		return -1;
	s_partition_selected = 1;
	return 0;
}

#ifdef HALO_HCU_PROFILE_IMAGE_HEADER
/* Read-only file slots for the generated image. A token of -1 is closed. */
typedef struct {
	int token;
	unsigned long size;
} hcu_c2_file;

static hcu_c2_file s_c2_package = { -1, 0 };
static hcu_c2_file s_c2_sources[HCU_C2_IMAGE_SOURCE_COUNT];
/* Only successfully opened entries own bridge tokens. BSS zero is a valid
 * token, commonly owned by the streaming sound bank before profile startup. */
static uint32_t s_c2_source_open_count;
static int s_c2_image_open_error = -203;
static int s_c2_open_size_mismatch;

static void hcu_c2_close_image_files(void)
{
	uint32_t i;
	if (s_c2_package.token >= 0) hcu_file_bridge_close(s_c2_package.token);
	s_c2_package.token = -1;
	s_c2_package.size = 0;
	for (i = 0; i < s_c2_source_open_count; ++i) {
		if (s_c2_sources[i].token >= 0) hcu_file_bridge_close(s_c2_sources[i].token);
		s_c2_sources[i].token = -1;
		s_c2_sources[i].size = 0;
	}
	s_c2_source_open_count = 0;
}

/* Opens one generated path and refuses it unless its size is the pinned size. */
static int hcu_c2_open_file(hcu_c2_file *file, const char *path,
	unsigned long expected_bytes)
{
	unsigned long size = 0;
	s_c2_open_size_mismatch = 0;
	file->token = hcu_file_bridge_open(path, &size);
	file->size = 0;
	if (file->token < 0) {
		hcu_boot_diag_note("pin open", (unsigned)file->token, (unsigned)expected_bytes, 0);
		return 0;
	}
	if (size != expected_bytes) {
		s_c2_open_size_mismatch = 1;
		hcu_boot_diag_note("pin size", (unsigned)size, (unsigned)expected_bytes, (unsigned)file->token);
		hcu_file_bridge_close(file->token);
		file->token = -1;
		return 0;
	}
	file->size = size;
	return 1;
}

static int hcu_c2_open_image_files(void)
{
	uint32_t i;
	int ok;
	hcu_c2_close_image_files();
	ok = hcu_c2_open_file(&s_c2_package, HCU_C2_IMAGE_PACKAGE_PATH,
		HCU_C2_IMAGE_PACKAGE_BYTES);
	if (!ok) {
		s_c2_image_open_error = -300 - 100 * s_c2_open_size_mismatch;
		hcu_boot_diag_note("pin pkg", HCU_C2_IMAGE_PACKAGE_BYTES, 0, 0);
		printf("[err] cannot open pinned package %s at %u bytes\n",
			HCU_C2_IMAGE_PACKAGE_PATH, (unsigned)HCU_C2_IMAGE_PACKAGE_BYTES);
		return 0;
	}
	for (i = 0; i < HCU_C2_IMAGE_SOURCE_COUNT; ++i) {
		ok = hcu_c2_open_file(&s_c2_sources[i], HCU_C2_IMAGE_SOURCES[i].path,
			HCU_C2_IMAGE_SOURCES[i].bytes);
		if (!ok) {
			s_c2_image_open_error = -310 - (int)i - 100 * s_c2_open_size_mismatch;
			hcu_boot_diag_note(HCU_C2_IMAGE_SOURCES[i].key, i, HCU_C2_IMAGE_SOURCES[i].bytes, 0);
			printf("[err] cannot open pinned source map %s at %u bytes\n",
				HCU_C2_IMAGE_SOURCES[i].path,
				(unsigned)HCU_C2_IMAGE_SOURCES[i].bytes);
			hcu_c2_close_image_files();
			return 0;
		}
		++s_c2_source_open_count;
	}
	return 1;
}

/* Bounded read of an open slot at an absolute offset. Short reads fail. */
static int hcu_c2_read_at(const hcu_c2_file *file, uint32_t offset,
	void *destination, uint32_t size)
{
	unsigned long got = 0;
#if defined(HALO_PS2_TELEMETRY) && HALO_PS2_TELEMETRY
	const uint32_t telemetry_t0 = timer_cycles();
#endif
	if (file->token < 0 || (unsigned long)offset > file->size ||
		(unsigned long)size > file->size - offset) return 0;
	if (hcu_file_bridge_seek(file->token, (long)offset, 0) != (long)offset)
		return 0;
	if (!hcu_file_bridge_read(file->token, destination, size, &got)) return 0;
#if defined(HALO_PS2_TELEMETRY) && HALO_PS2_TELEMETRY
	hcu_telemetry_disc((uint32_t)got, timer_cycles() - telemetry_t0);
#endif
	return got == size;
}

#if defined(HALO_PS2_C3_LAG_TRACE) && HALO_PS2_C3_LAG_TRACE
static int hcu_c2_read_traced(const hcu_c2_file *file, uint32_t offset,
	void *destination, uint32_t size, const char *kind)
{
	u32 t0 = timer_cycles();
	int ok = hcu_c2_read_at(file, offset, destination, size);
	if (ok) hcu_map_service_trace_read(kind, offset, size, timer_cycles() - t0);
	return ok;
}
#define hcu_c2_read_at_k(file, off, dst, n, kind) hcu_c2_read_traced(file, off, dst, n, kind)
#else
#define hcu_c2_read_at_k(file, off, dst, n, kind) hcu_c2_read_at(file, off, dst, n)
#endif

#if defined(HALO_PS2_C3_LAG_TRACE) && HALO_PS2_C3_LAG_TRACE
static struct { uint32_t calls; uint32_t bytes; } s_prd_size[8];
static struct { uint32_t ra; uint32_t calls; uint32_t bytes; } s_prd_ra[24];
static uint32_t s_prd_total;
#endif
static int hcu_c2_package_read_at(void *context, uint32_t offset,
	void *destination, uint32_t size)
{
#if defined(HALO_PS2_C3_LAG_TRACE) && HALO_PS2_C3_LAG_TRACE
	{
		uint32_t ra = (uint32_t)(uintptr_t)__builtin_return_address(0), k = 0, c;
		uint32_t b = size <= 64u ? 0u : size <= 128u ? 1u : size <= 256u ? 2u : size <= 512u ? 3u :
			size <= 4096u ? 4u : size <= 16384u ? 5u : size <= 65536u ? 6u : 7u;
		s_prd_size[b].calls++; s_prd_size[b].bytes += size;
		for (c = 0; c < 24u && s_prd_ra[c].ra && s_prd_ra[c].ra != ra; c++) {}
		if (c < 24u) { s_prd_ra[c].ra = ra; s_prd_ra[c].calls++; s_prd_ra[c].bytes += size; }
		(void)k;
		if (++s_prd_total % 50000u == 0u) {
			unsigned i;
			printf("HALO_PS2_LOCAL pkg-read-hist total=%u", (unsigned)s_prd_total);
			for (i = 0; i < 8u; i++) printf(" b%u=%u/%u", i, (unsigned)s_prd_size[i].calls, (unsigned)s_prd_size[i].bytes);
			printf("\n");
			for (i = 0; i < 24u && s_prd_ra[i].ra; i++)
				printf("HALO_PS2_LOCAL pkg-read-ra ra=0x%x calls=%u bytes=%u\n", (unsigned)s_prd_ra[i].ra,
					(unsigned)s_prd_ra[i].calls, (unsigned)s_prd_ra[i].bytes);
		}
	}
#endif
	(void)context;
	return hcu_c2_read_at_k(&s_c2_package, offset, destination, size, "pkg") ?
		HCU_ASSET_PROFILE_OK : HCU_ASSET_PROFILE_E_STATE;
}

/* Non-blocking read-ahead for object loads: the package file asked for a range. */
static int hcu_c2_package_prefetch(uint32_t offset, uint32_t size)
{
	return hcu_file_bridge_prefetch(s_c2_package.token, offset, size);
}

/* The datum table names the one source map each output datum comes from. A
 * datum outside the table has no source and is refused. */
static int hcu_c2_source_read(void *context, int32_t output_datum,
	uint32_t file_offset, uint32_t size, void *buffer, int blocking)
{
	uint32_t i;
	(void)context;
	(void)blocking;
	for (i = 0; i < HCU_C2_IMAGE_DATUM_COUNT; ++i)
		if (HCU_C2_IMAGE_DATUMS[i].output_datum == (uint32_t)output_datum) break;
	if (i == HCU_C2_IMAGE_DATUM_COUNT) return 0;
	return hcu_c2_read_at_k(&s_c2_sources[HCU_C2_IMAGE_DATUMS[i].source],
		file_offset, buffer, size, "map");
}

static int hcu_c2_compatible(void *context, const hcu_map_catalog_entry *entry,
	const hcu_asset_profile_view *profile)
{
	(void)context;
	return entry && profile &&
		strcmp(entry->identity.map_name, HCU_C2_IMAGE_MAP) == 0 &&
		profile->profile_id == HCU_C2_IMAGE_PROFILE_ID;
}

#ifdef HCU_C2_SUCCESSOR_BUILT
/* The successor row's package and source maps, opened beside the selected row's
 * (the bridge has 16 slots). Tokens start closed; the selected row's slots are
 * never touched here. */
static hcu_c2_file s_c2s_package = { -1, 0 };
static hcu_c2_file s_c2s_sources[HCU_C2_SUCC_SOURCE_COUNT];
static hcu_asset_residency_entry s_c2s_residency_entries[HCU_PARTITION_RESIDENCY_SLOTS / 2u];
static const arena_t *s_c2s_owner_arena;
static uint32_t s_c2s_fault_bytes;

static void hcu_c2s_close_files(void)
{
	uint32_t i;
	if (s_c2s_package.token >= 0) hcu_file_bridge_close(s_c2s_package.token);
	s_c2s_package.token = -1;
	s_c2s_package.size = 0;
	for (i = 0; i < HCU_C2_SUCC_SOURCE_COUNT; ++i) {
		if (s_c2s_sources[i].token >= 0) hcu_file_bridge_close(s_c2s_sources[i].token);
		s_c2s_sources[i].token = -1;
		s_c2s_sources[i].size = 0;
	}
}

static int hcu_c2s_open_files(void)
{
	uint32_t i;
	s_c2s_package.token = -1;
	s_c2s_package.size = 0;
	for (i = 0; i < HCU_C2_SUCC_SOURCE_COUNT; ++i) {
		s_c2s_sources[i].token = -1;
		s_c2s_sources[i].size = 0;
	}
	if (!hcu_c2_open_file(&s_c2s_package, HCU_C2_SUCC_PACKAGE_PATH,
			HCU_C2_SUCC_PACKAGE_BYTES)) {
		printf("[err] cannot open pinned successor package %s at %u bytes\n",
			HCU_C2_SUCC_PACKAGE_PATH, (unsigned)HCU_C2_SUCC_PACKAGE_BYTES);
		return 0;
	}
	for (i = 0; i < HCU_C2_SUCC_SOURCE_COUNT; ++i) {
		if (!hcu_c2_open_file(&s_c2s_sources[i], HCU_C2_SUCC_SOURCES[i].path,
				HCU_C2_SUCC_SOURCES[i].bytes)) {
			printf("[err] cannot open pinned successor source map %s at %u bytes\n",
				HCU_C2_SUCC_SOURCES[i].path, (unsigned)HCU_C2_SUCC_SOURCES[i].bytes);
			hcu_c2s_close_files();
			return 0;
		}
	}
	return 1;
}

/* Mode 2 injects a preflight package-read fault. Mode 3 faults the actual
 * registered HCP CTAG visitor from CE's cache load (see the mount hook). */
static int hcu_c2s_package_read_at(void *context, uint32_t offset,
	void *destination, uint32_t size)
{
	int ok;
	(void)context;
#if HALO_PS2_C2_SUCCESSOR_MODE == 2
	if (hcu_c2_successor_fault_armed) {
		if (hcu_c2_successor_fault_count++ == 0)
			printf("HALO_PS2_LOCAL successor-fault injected kind=package-read offset=%u size=%u\n",
				(unsigned)offset, (unsigned)size);
		return HCU_ASSET_PROFILE_E_STATE;
	}
#elif HALO_PS2_C2_SUCCESSOR_MODE == 3
	/* Fail only inside the real CTAG visitor, after at least one 64 KiB
	 * segment has reached CE's sink. Candidate preflight has callbacks_active
	 * zero and is never faulted. */
	if (hcu_c2_successor_fault_armed &&
		s_map_service.profile_mount.active &&
		s_map_service.profile_mount.callbacks_active &&
		s_c2s_fault_bytes >= 65536u) {
		if (hcu_c2_successor_fault_count++ == 0)
			printf("HALO_PS2_LOCAL successor-fault injected kind=hcp-ctag-chunk-read callbacks=%u prior-bytes=%u offset=%u size=%u\n",
				(unsigned)s_map_service.profile_mount.callbacks_active,
				(unsigned)s_c2s_fault_bytes, (unsigned)offset, (unsigned)size);
		return HCU_ASSET_PROFILE_E_STATE;
	}
#endif
	ok = hcu_c2_read_at_k(&s_c2s_package, offset, destination, size, "spkg");
#if HALO_PS2_C2_SUCCESSOR_MODE == 3
	if (ok && hcu_c2_successor_fault_armed &&
		s_map_service.profile_mount.active &&
		s_map_service.profile_mount.callbacks_active)
		s_c2s_fault_bytes += size;
#endif
	return ok ?
		HCU_ASSET_PROFILE_OK : HCU_ASSET_PROFILE_E_STATE;
}

/* Non-blocking read-ahead for object loads: the package reader's file token, asked for a range. */
static int hcu_c2s_package_prefetch(uint32_t offset, uint32_t size)
{
	return hcu_file_bridge_prefetch(s_c2s_package.token, offset, size);
}

static int hcu_c2s_source_read(void *context, int32_t output_datum,
	uint32_t file_offset, uint32_t size, void *buffer, int blocking)
{
	uint32_t i;
	(void)context;
	(void)blocking;
	for (i = 0; i < HCU_C2_SUCC_DATUM_COUNT; ++i)
		if (HCU_C2_SUCC_DATUMS[i].output_datum == (uint32_t)output_datum) break;
	if (i == HCU_C2_SUCC_DATUM_COUNT) return 0;
	return hcu_c2_read_at_k(&s_c2s_sources[HCU_C2_SUCC_DATUMS[i].source],
		file_offset, buffer, size, "smap");
}

static int hcu_c2s_compatible(void *context, const hcu_map_catalog_entry *entry,
	const hcu_asset_profile_view *profile)
{
	(void)context;
	return entry && profile &&
		strcmp(entry->identity.map_name, HCU_C2_SUCC_MAP) == 0 &&
		profile->profile_id == HCU_C2_SUCC_PROFILE_ID;
}
#endif
#endif

/* Registers the selected row's profile runtime with the map service. A
 * bootstrap boot has no runtime and keeps the legacy path. A qualified row
 * fails closed unless the generated image header is built in and every input
 * opens at its pinned size. Metadata and relocation storage come from the
 * streaming map owner; the stream scratch comes from the section scratch.
 * Failure codes: -201 residency, -202 image row, -203 file open/size,
 * -204 owner allocation, -205 metadata decode, -206 successor split,
 * -207 runtime validation, -208 missing generated header. */
static int hcu_register_selected_runtime(hcu_map_service *service,
	arena_t *owner, arena_t *scratch)
{
	uint32_t residency_slots;
	if (!s_partition_selected) return 1;
	if (!service || !s_partition.residency_base ||
		hcu_memory_profile_residency_slot_count(s_partition.residency_bytes,
			HCU_PARTITION_RESIDENCY_SLOTS, &residency_slots) != 0) {
		printf("[err] partition %s has no residency span for the map service\n",
			s_partition_name);
		return -201;
	}
	memset(s_residency_entries, 0, sizeof(s_residency_entries));
#ifdef HALO_HCU_PROFILE_IMAGE_HEADER
	{
		hcu_map_profile_runtime runtime;
		void *metadata_storage;
		void *relocation_storage;
		void *stream_scratch;
		if (strcmp(s_partition_name, HCU_C2_IMAGE_ROW) != 0) {
			printf("[err] partition %s does not match the generated image row %s\n",
				s_partition_name, HCU_C2_IMAGE_ROW);
			return -202;
		}
		if (!hcu_c2_open_image_files()) {
			printf("[err] partition %s: package or source maps are not under the asset root\n",
				s_partition_name);
			return s_c2_image_open_error;
		}
		metadata_storage = arena_alloc(owner, HCU_C2_IMAGE_METADATA_STORAGE_BYTES, 16);
		relocation_storage = arena_alloc(owner, HCU_C2_IMAGE_RELOCATION_BYTES, 16);
		stream_scratch = arena_alloc(scratch, HCU_C2_STREAM_SCRATCH_BYTES, 16);
		if (!metadata_storage || !relocation_storage || !stream_scratch) {
			printf("[err] partition %s: owner storage cannot hold metadata %u, relocations %u and stream scratch %u\n",
				s_partition_name, (unsigned)HCU_C2_IMAGE_METADATA_STORAGE_BYTES,
				(unsigned)HCU_C2_IMAGE_RELOCATION_BYTES,
				(unsigned)HCU_C2_STREAM_SCRATCH_BYTES);
			hcu_c2_close_image_files();
			return -204;
		}
		memset(&runtime, 0, sizeof(runtime));
		runtime.package_read_at = hcu_c2_package_read_at;
		hcu_asset_profile_set_prefetch(hcu_c2_package_read_at, hcu_c2_package_prefetch);
		runtime.package_size = HCU_C2_IMAGE_PACKAGE_BYTES;
		runtime.profile_id = HCU_C2_IMAGE_PROFILE_ID;
		memcpy(runtime.package_sha256, HCU_C2_IMAGE_PACKAGE_SHA256, 32);
#ifdef HCU_C2_IMAGE_PACKAGE_DIR_CRC32
		hcu_asset_profile_register_directory_crc32(HCU_C2_IMAGE_PROFILE_ID, HCU_C2_IMAGE_PACKAGE_BYTES, HCU_C2_IMAGE_PACKAGE_DIR_CRC32);
#endif
		runtime.compatibility = hcu_c2_compatible;
#ifdef HCU_C2_IMAGE_METADATA_LZ4
		if (lz4_decode(HCU_C2_IMAGE_METADATA_PACKED, sizeof(HCU_C2_IMAGE_METADATA_PACKED),
			HCU_C2_IMAGE_METADATA, sizeof(HCU_C2_IMAGE_METADATA)) != HCU_C2_IMAGE_METADATA_BYTES) {
			hcu_c2_close_image_files();
			return -205;
		}
#endif
		runtime.metadata_bytes = HCU_C2_IMAGE_METADATA;
		runtime.metadata_size = HCU_C2_IMAGE_METADATA_BYTES;
		memcpy(runtime.metadata_sha256, HCU_C2_IMAGE_METADATA_SHA256, 32);
		runtime.metadata_storage = metadata_storage;
		runtime.metadata_storage_bytes = HCU_C2_IMAGE_METADATA_STORAGE_BYTES;
		runtime.source_read = hcu_c2_source_read;
		runtime.relocation_storage = relocation_storage;
		runtime.relocation_storage_bytes = HCU_C2_IMAGE_RELOCATION_BYTES;
		runtime.stream_scratch = stream_scratch;
		runtime.stream_scratch_bytes = HCU_C2_STREAM_SCRATCH_BYTES;
		runtime.maximum_tag_image_bytes = (uint32_t)s_partition.tag_cache_bytes;
		runtime.renderer_drained = hcu_renderer_drained;
		runtime.renderer_quiesce = hcu_renderer_quiesce;
		runtime.renderer_quiesce_context = NULL;
		runtime.partition_row = HCU_C2_IMAGE_ROW;
#ifdef HCU_C3_RENDER_BUILT
		runtime.frame_owner = &hcu_c3_bitmap_frame_owner;
#endif
#ifdef HALO_HCU_HEADLESS_RUNTIME_GUEST
		runtime.headless_no_bitmap_consumers = 1;
		runtime.renderer_never_started = hcu_renderer_never_started;
		runtime.headless_candidate_admission = 1;
		runtime.partition_row = HCU_C2_IMAGE_ROW;
#endif
		runtime.residency_entries = s_residency_entries;
#ifdef HCU_C2_SUCCESSOR_BUILT
		/* The successor stages beside the live map, so the two runtimes split
		 * the row's residency span: the selected row keeps the first half. */
		if (residency_slots < 2u || (residency_slots & 1u) != 0u) {
			printf("[err] partition %s residency slots cannot be split across selected and successor maps\n",
				s_partition_name);
			hcu_c2_close_image_files();
			return -206;
		}
		runtime.residency_entry_capacity = residency_slots / 2u;
		runtime.residency_arena = s_partition.residency_base;
		runtime.residency_arena_bytes = s_partition.residency_bytes / 2u;
#else
		runtime.residency_entry_capacity = residency_slots;
		runtime.residency_arena = s_partition.residency_base;
		runtime.residency_arena_bytes = s_partition.residency_bytes;
#endif
		if (!hcu_map_service_register_runtime(service, HCU_C2_IMAGE_MAP, &runtime)) {
			printf("[err] partition %s: map service refused the profile runtime (digest, compatibility or span check)\n",
				s_partition_name);
			hcu_c2_close_image_files();
			return -207;
		}
		printf("HALO_PS2_LOCAL profile-runtime row=%s map=%s profile=%u package-bytes=%u metadata-bytes=%u metadata-storage=%u relocation-bytes=%u stream-scratch=%u residency-bytes=%u\n",
			s_partition_name, HCU_C2_IMAGE_MAP, (unsigned)HCU_C2_IMAGE_PROFILE_ID,
			(unsigned)HCU_C2_IMAGE_PACKAGE_BYTES,
			(unsigned)HCU_C2_IMAGE_METADATA_BYTES,
			(unsigned)HCU_C2_IMAGE_METADATA_STORAGE_BYTES,
			(unsigned)HCU_C2_IMAGE_RELOCATION_BYTES,
			(unsigned)HCU_C2_STREAM_SCRATCH_BYTES,
			(unsigned)s_partition.residency_bytes);
		return 1;
	}
#else
	(void)owner;
	(void)scratch;
	printf("[err] partition %s cannot register its profile runtime: no generated image header is built into this image (define HALO_HCU_PROFILE_IMAGE_HEADER)\n",
		s_partition_name);
	return -208;
#endif
}

#ifdef HCU_C2_SUCCESSOR_BUILT
/* Registers the successor row's runtime beside the selected row's. It carries
 * its own metadata, relocation, scratch and residency spans (the second half of
 * the row's residency span), all disjoint from the selected runtime's, and the
 * selected row's partition caps: the successor's tag image and BSP must fit the
 * selected row's guarded owners. */
static int hcu_register_successor_runtime(hcu_map_service *service,
	arena_t *owner, arena_t *scratch)
{
	hcu_map_profile_runtime runtime;
	void *metadata_storage;
	void *relocation_storage;
	void *stream_scratch;
	uint32_t successor_slots;
	if (!s_partition_selected) return 1;
	if (!s_partition.residency_base ||
		hcu_memory_profile_residency_slot_count(s_partition.residency_bytes / 2u,
			HCU_PARTITION_RESIDENCY_SLOTS / 2u, &successor_slots) != 0) {
		printf("[err] partition %s residency span cannot be split for successor runtime\n",
			s_partition_name);
		return 0;
	}
	if (!hcu_c2s_open_files()) {
		printf("[err] partition %s: successor package or source maps are not under the asset root\n",
			s_partition_name);
		return 0;
	}
	memset(s_c2s_residency_entries, 0, sizeof(s_c2s_residency_entries));
	metadata_storage = arena_alloc(owner, HCU_C2_SUCC_METADATA_STORAGE_BYTES, 16);
	relocation_storage = arena_alloc(owner, HCU_C2_SUCC_RELOCATION_BYTES, 16);
	stream_scratch = arena_alloc(scratch, HCU_C2_STREAM_SCRATCH_BYTES, 16);
	if (!metadata_storage || !relocation_storage || !stream_scratch) {
		printf("[err] partition %s: owner storage cannot hold successor metadata %u, relocations %u and stream scratch %u\n",
			s_partition_name, (unsigned)HCU_C2_SUCC_METADATA_STORAGE_BYTES,
			(unsigned)HCU_C2_SUCC_RELOCATION_BYTES,
			(unsigned)HCU_C2_STREAM_SCRATCH_BYTES);
		hcu_c2s_close_files();
		return 0;
	}
	memset(&runtime, 0, sizeof(runtime));
	runtime.package_read_at = hcu_c2s_package_read_at;
	hcu_asset_profile_set_prefetch(hcu_c2s_package_read_at, hcu_c2s_package_prefetch);
	runtime.package_size = HCU_C2_SUCC_PACKAGE_BYTES;
	runtime.profile_id = HCU_C2_SUCC_PROFILE_ID;
	memcpy(runtime.package_sha256, HCU_C2_SUCC_PACKAGE_SHA256, 32);
#ifdef HCU_C2_SUCC_PACKAGE_DIR_CRC32
	hcu_asset_profile_register_directory_crc32(HCU_C2_SUCC_PROFILE_ID, HCU_C2_SUCC_PACKAGE_BYTES, HCU_C2_SUCC_PACKAGE_DIR_CRC32);
#endif
	runtime.compatibility = hcu_c2s_compatible;
	runtime.metadata_bytes = HCU_C2_SUCC_METADATA;
	runtime.metadata_size = HCU_C2_SUCC_METADATA_BYTES;
	memcpy(runtime.metadata_sha256, HCU_C2_SUCC_METADATA_SHA256, 32);
	runtime.metadata_storage = metadata_storage;
	runtime.metadata_storage_bytes = HCU_C2_SUCC_METADATA_STORAGE_BYTES;
	runtime.source_read = hcu_c2s_source_read;
	runtime.relocation_storage = relocation_storage;
	runtime.relocation_storage_bytes = HCU_C2_SUCC_RELOCATION_BYTES;
	runtime.stream_scratch = stream_scratch;
	runtime.stream_scratch_bytes = HCU_C2_STREAM_SCRATCH_BYTES;
	runtime.maximum_tag_image_bytes = (uint32_t)s_partition.tag_cache_bytes;
	runtime.renderer_drained = hcu_renderer_drained;
	runtime.renderer_quiesce = hcu_renderer_quiesce;
	runtime.renderer_quiesce_context = NULL;
#ifdef HCU_C3_RENDER_BUILT
	runtime.frame_owner = &hcu_c3_bitmap_frame_owner;
#endif
	runtime.headless_no_bitmap_consumers = 1;
	runtime.renderer_never_started = hcu_renderer_never_started;
	runtime.headless_candidate_admission = 1;
	runtime.partition_row = HCU_C2_IMAGE_ROW;
	runtime.residency_entries = s_c2s_residency_entries;
	runtime.residency_entry_capacity = successor_slots;
	runtime.residency_arena = (uint8_t *)s_partition.residency_base +
		s_partition.residency_bytes / 2u;
	runtime.residency_arena_bytes = s_partition.residency_bytes / 2u;
	if (!hcu_map_service_register_successor_runtime(service, HCU_C2_SUCC_MAP, &runtime)) {
		printf("[err] partition %s: map service refused the successor runtime for %s (digest, compatibility or disjointness)\n",
			s_partition_name, HCU_C2_SUCC_MAP);
		hcu_c2s_close_files();
		return 0;
	}
	printf("HALO_PS2_LOCAL successor-runtime row=%s successor-row=%s map=%s profile=%u package-bytes=%u metadata-bytes=%u metadata-storage=%u relocation-bytes=%u stream-scratch=%u residency-bytes=%u residency-entries=%u\n",
		s_partition_name, HCU_C2_SUCC_ROW, HCU_C2_SUCC_MAP,
		(unsigned)HCU_C2_SUCC_PROFILE_ID, (unsigned)HCU_C2_SUCC_PACKAGE_BYTES,
		(unsigned)HCU_C2_SUCC_METADATA_BYTES,
		(unsigned)HCU_C2_SUCC_METADATA_STORAGE_BYTES,
		(unsigned)HCU_C2_SUCC_RELOCATION_BYTES,
		(unsigned)HCU_C2_STREAM_SCRATCH_BYTES,
		(unsigned)runtime.residency_arena_bytes,
		(unsigned)runtime.residency_entry_capacity);
	return 1;
}
#endif

/* Registers every named owner with capacities from the bound layout. Called
 * after CE binding and before the first map service request. */
static void hcu_bind_owner_telemetry(mem_layout_v2_t *layout,
	const arena_t *frame_scratch, const arena_t *dma_commands,
	const arena_t *streaming)
{
	const arena_t *bsp = mem_layout_v2_get(layout, MEM_LAYOUT_V2_CURRENT_BSP);
	const arena_t *texture = mem_layout_v2_get(layout, MEM_LAYOUT_V2_TEXTURE_CACHE);
	const arena_t *audio = mem_layout_v2_get(layout, MEM_LAYOUT_V2_AUDIO);
	size_t tag_bytes = s_partition_selected ? s_partition.tag_cache_bytes
		: (size_t)HALO_HCU_TAG_CACHE_BYTES;
	size_t bsp_bytes = s_partition_selected ? s_partition.structure_bsp_bytes
		: (bsp ? bsp->cap - (size_t)HALO_HCU_TAG_CACHE_BYTES : 0);

	hcu_owner_telemetry_init(&s_owner_telemetry);
	memset(s_owner_ctx, 0, sizeof s_owner_ctx);

	/* Game state and its nested object/actor pools are charged by CE's own
	 * cursors and read through the always-on port counters. */
	hcu_owner_telemetry_bind_sampler(&s_owner_telemetry, HCU_OWNER_GAME_STATE,
		hcu_sample_ce_owner, (void *)(intptr_t)HALO_PS2_OWNER_GAME_STATE);
	hcu_owner_telemetry_bind_sampler(&s_owner_telemetry, HCU_OWNER_OBJECT_POOL,
		hcu_sample_ce_owner, (void *)(intptr_t)HALO_PS2_OWNER_OBJECT_POOL);
	hcu_owner_telemetry_bind_sampler(&s_owner_telemetry, HCU_OWNER_ACTOR_POOL,
		hcu_sample_ce_owner, (void *)(intptr_t)HALO_PS2_OWNER_ACTOR_POOL);
	/* The current UI adapter initializes CE widgets but does not allocate a
	 * separate widget stack pool; leave that nested row unbound. */

	hcu_owner_telemetry_bind_sampler(&s_owner_telemetry, HCU_OWNER_DYNAMIC_SIM,
		hcu_sample_dynamic_simulation, NULL);
	hcu_owner_telemetry_bind_sampler(&s_owner_telemetry,
		HCU_OWNER_DECODED_ASSET_RESIDENCY,
		hcu_sample_decoded_asset_residency, NULL);

	s_owner_ctx[HCU_OWNER_TAGS].capacity = tag_bytes;
	hcu_owner_telemetry_bind_sampler(&s_owner_telemetry, HCU_OWNER_TAGS,
		hcu_sample_tags, &s_owner_ctx[HCU_OWNER_TAGS]);

	s_owner_ctx[HCU_OWNER_BSP].capacity = bsp_bytes;
	hcu_owner_telemetry_bind_sampler(&s_owner_telemetry, HCU_OWNER_BSP,
		hcu_sample_bsp, &s_owner_ctx[HCU_OWNER_BSP]);

	s_owner_ctx[HCU_OWNER_STREAMING].arena = streaming;
	hcu_owner_telemetry_bind_sampler(&s_owner_telemetry, HCU_OWNER_STREAMING,
		hcu_sample_arena, &s_owner_ctx[HCU_OWNER_STREAMING]);

	s_owner_ctx[HCU_OWNER_SCRATCH].arena = frame_scratch;
	hcu_owner_telemetry_bind_sampler(&s_owner_telemetry, HCU_OWNER_SCRATCH,
		hcu_sample_arena, &s_owner_ctx[HCU_OWNER_SCRATCH]);

	s_owner_ctx[HCU_OWNER_DMA].arena = dma_commands;

	/* No separate request queue exists yet; the audio region is the closest
	 * owned store and is reported under its own name, not as a queue. */
	s_owner_ctx[HCU_OWNER_AUDIO_REQUESTS].arena = audio;
	hcu_owner_telemetry_bind_sampler(&s_owner_telemetry, HCU_OWNER_AUDIO_REQUESTS,
		hcu_sample_arena, &s_owner_ctx[HCU_OWNER_AUDIO_REQUESTS]);

	if (!hcu_render_telemetry_bind(&s_owner_telemetry, texture))
		printf("[err] could not bind renderer owners to EE and GS telemetry domains\n");
}

static void hcu_report_cache_owners(const char *phase)
{
	halo_ps2_cache_owner_telemetry usage;
	ps2_cache_get_owner_telemetry(&usage);
	printf("HALO_PS2_LOCAL cache-owner phase=%s name=tags current=%u peak=%u "
		"publications=%u failures=%u unmounts=%u resets=%u\n", phase,
		(unsigned)usage.tag_current_bytes, (unsigned)usage.tag_peak_bytes,
		(unsigned)usage.tag_publications, (unsigned)usage.tag_failures,
		(unsigned)usage.tag_unmounts, (unsigned)usage.tag_resets);
	printf("HALO_PS2_LOCAL cache-owner phase=%s name=bsp current=%u peak=%u "
		"publications=%u failures=%u unmounts=%u resets=%u lease_failures=%u "
		"readers_drained=%d mount_rejections=%u\n", phase,
		(unsigned)usage.bsp_current_bytes, (unsigned)usage.bsp_peak_bytes,
		(unsigned)usage.bsp_publications, (unsigned)usage.bsp_failures,
		(unsigned)usage.bsp_unmounts, (unsigned)usage.bsp_resets,
		(unsigned)usage.bsp_lease_failures, ps2_cache_bsp_readers_drained(),
		(unsigned)usage.mount_rejections);
}

/* C3:replace begin */
#if defined(HCU_C3_FRAME_SNAPSHOT)
#include "stream/hcu_sound_requests.h"
#include "stream/hcu_spu_playback.h"
#include "ps2_sound_playback.h"
/* Defined by the CE port (ps2_sound_cache.c). This seam reports permutation
 * cache requests only; playback event context is unavailable here. */
void halo_ps2_sound_request_bind_sink(
	void (*sink)(void *context, const void *sound, int block, int load,
		int reference, int accepted),
	void *context);
static hcu_sound_request_queue s_c3_sound_queue;
static void hcu_c3_sound_request_sink(void *context, const void *sound,
	int block, int load, int reference, int accepted)
{
	hcu_sound_request request;
	(void)context;
	memset(&request, 0, sizeof(request));
	request.event = HCU_SOUND_EVENT_PERMUTATION_REQUEST;
	request.permutation = (uint32_t)(uintptr_t)sound;
	request.owner_datum = UINT32_MAX;
	request.sound_index = UINT32_MAX;
	request.flags = (uint8_t)((block ? 1u : 0u) | (load ? 2u : 0u) |
		(reference ? 4u : 0u));
	request.priority = UINT8_MAX;
	request.accepted = accepted ? 1u : 0u;
	/* Owner, position, priority, gain, pitch and game time are not arguments
	 * to _sound_cache_sound_request. Leave them explicitly unknown. */
	request.gain = 0.0f;
	request.pitch = 0.0f;
	request.metadata_known = 0;
	(void)hcu_sound_requests_submit(&s_c3_sound_queue, &request);
}
/* C3:sound begin */
#if defined(HCU_C3_FRAME_SNAPSHOT)
/* Drains the request ring once per CE tick, so gameplay never fills it. The
 * drainer only counts records until SPU2 playback is qualified. */
#ifndef HCU_SPU_BANK_PATH
#define HCU_SPU_BANK_PATH "packages/pkg/bloodgulch_mounted_gunner_4p4bot/bloodgulch.hsb"
#endif
static uint32_t s_spu_cycles, s_spu_max_cycles;
/* CE time (milliseconds) of the latest drained record plus the EE time elapsed since: the clock for voice
 * lifetimes and looping voices. */
static uint32_t s_spu_now_ms, s_spu_last_cycles, s_spu_cycle_rem;
/* Hands one drained record to the SPU2 player; the sound definition is named by its tag path. */
static void hcu_c3_spu_feed(void *context, const hcu_sound_request *request)
{
	extern char *tag_get_name(long tag_index);
	uint32_t t0, hash;
	(void)context;
	if (!hcu_spu_ready()) return;
	if (request->event != HCU_SOUND_EVENT_IMPULSE && request->event != HCU_SOUND_EVENT_STOP &&
		request->event != HCU_SOUND_EVENT_LOOPING_START && request->event != HCU_SOUND_EVENT_LOOPING_STOP &&
		request->event != HCU_SOUND_EVENT_FADE) return;
	s_spu_now_ms = request->game_time;
	s_spu_last_cycles = timer_cycles();
	s_spu_cycle_rem = 0;
	t0 = timer_cycles();
	hash = hcu_spu_name_hash(request->sound_index == UINT32_MAX ? NULL : tag_get_name((long)request->sound_index));
	hcu_spu_request(request, hash);
	t0 = timer_cycles() - t0;
#if defined(HALO_PS2_C3_LAG_TRACE) && HALO_PS2_C3_LAG_TRACE
	if (t0 > 294912u * 3u) {
		const char *name = request->sound_index == UINT32_MAX ? "?" : tag_get_name((long)request->sound_index);
		hcu_spu_stats spu_now;
		hcu_spu_get_stats(&spu_now);
		printf("HALO_PS2_LOCAL lag-sound ms=%.2f event=%u page-ins=%u name=%s\n",
			timer_ms(0, t0), (unsigned)request->event, (unsigned)spu_now.page_ins,
			name ? name : "?");
	}
#endif
	s_spu_cycles += t0;
	if (t0 > s_spu_max_cycles) s_spu_max_cycles = t0;
	hcu_telemetry_spu(t0);
#if defined(HALO_PS2_OPL_DIAG_TELEMETRY) && HALO_PS2_OPL_DIAG_TELEMETRY
	hcu_opl_diag_telemetry_tick(s_spu_now_ms);
#endif
}
static void hcu_c3_sound_tick(void)
{
	static unsigned ticks;
	(void)hcu_sound_requests_drain_each(&s_c3_sound_queue, hcu_c3_spu_feed, NULL,
		HCU_SOUND_REQUEST_CAPACITY);
	{
		uint32_t cycles = timer_cycles(), rem = s_spu_cycle_rem + (cycles - s_spu_last_cycles);
		s_spu_last_cycles = cycles;
		s_spu_now_ms += rem / 294912u; /* EE cycles per millisecond */
		s_spu_cycle_rem = rem % 294912u;
	}
	hcu_spu_tick(s_spu_now_ms);
	if (ticks % 90u == 89u)
		s_spu_cycles = s_spu_max_cycles = 0;
	/* Counters only, once per 30 ticks to match the periodic c3-frame cadence. */
	if (++ticks % 30u == 0u) {
#if HCU_C3_TELEMETRY_ENABLED
		hcu_sound_requests_print(&s_c3_sound_queue, "periodic");
#endif
	}
}
#endif
/* C3:sound end */
static void hcu_c3_sound_playback_sink(void *context, const void *sound,
	unsigned event, unsigned sound_definition, int owner_kind, unsigned owner_datum, int has_position,
	float x, float y, float z, int priority, float gain, float pitch,
	unsigned game_time, unsigned metadata_known)
{
	hcu_sound_request request;
	float position[3];
	uint16_t captured_owner_kind;
	uint32_t captured_owner_datum;
	uint8_t captured_metadata_known;
	uint8_t permutation_hint = 0;
	(void)context;
	/* the sound manager packs the playing recording (flat permutation index + 1) above the 24-bit definition index */
	if (sound_definition != UINT32_MAX) {
		permutation_hint = (uint8_t)(sound_definition >> 24);
		sound_definition &= 0xFFFFFFu;
	}
	captured_owner_kind = owner_kind >= HCU_SOUND_OWNER_NONE &&
		owner_kind <= HCU_SOUND_OWNER_CE_SOURCE ? (uint16_t)owner_kind :
		HCU_SOUND_OWNER_NONE;
	captured_owner_datum = owner_kind >= 0 ? (uint32_t)owner_datum : UINT32_MAX;
	captured_metadata_known = (uint8_t)metadata_known;
	if (priority < 0 || priority >= 255)
		captured_metadata_known &= (uint8_t)~0x04u;
	position[0] = x; position[1] = y; position[2] = z;
	/* Always submit: an invalid capture is refused and counted by the queue. */
	(void)hcu_sound_request_capture_playback(&request, (uint16_t)event,
		(uint32_t)(uintptr_t)sound, sound_definition, captured_owner_kind,
		captured_owner_datum, has_position, position,
		priority >= 0 && priority < 255 ? (uint8_t)priority : UINT8_MAX,
		gain, pitch, game_time, captured_metadata_known);
	request.permutation_hint = permutation_hint;
	(void)hcu_sound_requests_submit(&s_c3_sound_queue, &request);
}
#endif
/* C3:replace end */

/* Map boundary telemetry: the owner counters and the cache owners at each
 * map load, release and empty state of the lifecycle. */
static void hcu_map_boundary_report(void *context, const char *phase,
	unsigned int cycle)
{
	hcu_map_residency_report residency;
	(void)context;
	/* The runtime owner points into profile metadata. Unbind only after the
	 * map service has completed CE teardown and released that backing. */
#ifdef HCU_C3_RENDER_BUILT
	if (phase && strcmp(phase, "map-released") == 0 &&
		!hcu_c3_bitmap_map_released())
		printf("HALO_PS2_FAIL c3-bitmap map-released owner-unbind-failed cycle=%u\n", cycle);
#endif
	printf("HALO_PS2_LOCAL m2-cycle-boundary phase=%s cycle=%u\n", phase, cycle);
	hcu_telemetry_phase(phase, cycle);
	hcu_report_owner_telemetry(phase);
	/* C3:replace begin */
#if defined(HCU_C3_FRAME_SNAPSHOT)
	/* Drain once per boundary. The audio side is not qualified, so drained
	 * records are only counted, never played. */
	(void)hcu_sound_requests_drain_each(&s_c3_sound_queue, NULL, NULL,
		HCU_SOUND_REQUEST_CAPACITY);
#if HCU_C3_TELEMETRY_ENABLED
	hcu_sound_requests_print(&s_c3_sound_queue, phase);
	HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL renderer-readers phase=%s outstanding=%u refused=%u\n",
		phase, (unsigned)hcu_map_service_reader_count(&s_map_service),
		(unsigned)s_map_service.reader_refused);
#endif
#endif
	/* C3:replace end */
	if (hcu_map_service_residency_snapshot(&s_map_service, &residency) &&
		residency.valid && residency.map.bound) {
		printf("HALO_PS2_LOCAL decoded-residency phase=%s scope=map map=%s cycle=%u "
			"active=%d bound=%d cap=%u current=%u high=%u evictions=%u "
			"refused_evictions=%u refused_pins=%u verify_failures=%u resets=%u "
			"lifetime_high=%u lifetime_evictions=%u lifetime_refused_evictions=%u "
			"lifetime_refused_pins=%u lifetime_verify_failures=%u lifetime_resets=%u\n",
			phase, residency.map_name, residency.cycle, residency.active,
			residency.map.bound, (unsigned)residency.map.capacity_bytes,
			(unsigned)residency.map.current_bytes,
			(unsigned)residency.map.high_water_bytes,
			(unsigned)residency.map.evictions,
			(unsigned)residency.map.refused_evictions,
			(unsigned)residency.map.refused_pins,
			(unsigned)residency.map.verify_failures,
			(unsigned)residency.map.resets,
			(unsigned)residency.lifetime.high_water_bytes,
			(unsigned)residency.lifetime.evictions,
			(unsigned)residency.lifetime.refused_evictions,
			(unsigned)residency.lifetime.refused_pins,
			(unsigned)residency.lifetime.verify_failures,
			(unsigned)residency.lifetime.resets);
	}
	hcu_report_cache_owners(phase);
#ifdef HCU_C2_SUCCESSOR_BUILT
	if (s_c2s_owner_arena)
		printf("HALO_PS2_LOCAL arena phase=%s name=%s cap=%u used=%u high=%u "
			"alloc_failures=%u resets=%u releases=%u invalid_releases=%u\n",
			phase, s_c2s_owner_arena->name, (unsigned)s_c2s_owner_arena->cap,
			(unsigned)s_c2s_owner_arena->used, (unsigned)s_c2s_owner_arena->high,
			(unsigned)s_c2s_owner_arena->failed_allocations,
			(unsigned)s_c2s_owner_arena->reset_count,
			(unsigned)s_c2s_owner_arena->release_count,
			(unsigned)s_c2s_owner_arena->invalid_releases);
#endif
}
#ifdef HALO_PS2_STEP8_MP_CAPACITY_DIAGNOSTIC
static mem_layout_v2_t *s_step8_candidate_layout;
#endif

/* The host link/guest placement gate budgets this exact worst-case padding. */
_Static_assert(MEM_LAYOUT_V2_GUARDED_SLACK == 341u,
	"update the M1 physical placement probe when guard layout changes");

static const char *const s_region_names[MEM_LAYOUT_V2_REGION_COUNT] = {
	"resident_gameplay", "current_bsp", "texture_cache",
	"dynamic_simulation", "dma_commands", "streaming", "checkpoint",
	"audio", "frame_scratch", "online_link"
};

/* The machine owns the target mode; CE's CPU camera uses these dimensions
 * without taking ownership of GS setup or drawing. */
long halo_screen_width(void) { return VIDEO_WIDTH; }
long halo_ps2_display_height(void) { return VIDEO_HEIGHT; }

/* Menu and game rendering share one GS allocation. graph_vram_allocate is a
 * monotonic allocator, so initializing a second video_t after leaving the
 * title would overlap or exhaust eDRAM. */
static video_t s_hcu_video;
static int s_hcu_video_ready;
static unsigned s_hcu_render_profile = VIDEO_PROFILE_HIGH_DETAIL;

static void hcu_video_ensure(void)
{
	if (s_hcu_video_ready) return;
	dma_channel_initialize(DMA_CHANNEL_GIF, NULL, 0);
	dma_channel_fast_waits(DMA_CHANNEL_GIF);
	video_set_widescreen(s_hcu_widescreen);
	video_init(&s_hcu_video);
	video_set_render_profile(&s_hcu_video, s_hcu_render_profile);
	s_hcu_video_ready = 1;
}

int ps2_abi_check(void);
void physical_memory_allocate(void);
int physical_memory_ready(void);
void physical_memory_free(void);
int halo_shell_main(void);
void *__real_malloc(unsigned long size);
void __real_free(void *ptr);
extern char _fbss;
extern char _end;
extern char _ftext;

#ifdef HALO_PS2_M3_RENDER_CLEAR_TEST
/*
 * Diagnostic-only GS bring-up before bsp_render_init(). Borrow a small packet
 * from geometry chain 0 while all four bound chains are still idle.
 */
static int hcu_m3_render_clear_test(void *dma_storage, size_t dma_bytes)
{
	video_t video;
	packet2_t packet;
	uintptr_t packet_address;
	uintptr_t storage_start = (uintptr_t)dma_storage;
	const size_t packet_bytes = 64u * sizeof(qword_t);
	const uint32_t fb_words = (VIDEO_WIDTH * VIDEO_HEIGHT) / 2u;
	const uint32_t z_words = VIDEO_WIDTH * VIDEO_HEIGHT;
	const uint32_t tex_words = 2048u;
	uint32_t fb0, fb1, zbuf, texture;

	if (!dma_storage || dma_bytes < packet_bytes + 63u)
		return -1;
	packet_address = (storage_start + 63u) & ~(uintptr_t)63u;
	if (packet_address < storage_start ||
		packet_address > storage_start + dma_bytes ||
		packet_bytes > storage_start + dma_bytes - packet_address)
		return -1;
	/* packet2_create_from() allocates its descriptor and packet2_free() frees
	 * the borrowed base. Initialize the public descriptor over arena storage
	 * directly to preserve the no-post-boot-allocation contract. */
	memset(&packet, 0, sizeof packet);
	packet.max_qwords_count = 64;
	packet.type = P2_TYPE_NORMAL;
	packet.mode = P2_MODE_NORMAL;
	packet.base = packet.next = (qword_t *)packet_address;
	memset(packet.base, 0, packet_bytes);

	dma_channel_initialize(DMA_CHANNEL_GIF, NULL, 0);
	dma_channel_fast_waits(DMA_CHANNEL_GIF);
	video_init(&video);
	fb0 = video.fb[0].address;
	fb1 = video.fb[1].address;
	zbuf = video.z.address;
	texture = video.tex_base;
	if (fb0 == UINT32_MAX || fb1 == UINT32_MAX || zbuf == UINT32_MAX ||
		texture == UINT32_MAX || fb0 > VIDEO_VRAM_WORDS ||
		fb_words > VIDEO_VRAM_WORDS - fb0 || fb1 > VIDEO_VRAM_WORDS ||
		fb_words > VIDEO_VRAM_WORDS - fb1 || zbuf > VIDEO_VRAM_WORDS ||
		z_words > VIDEO_VRAM_WORDS - zbuf || texture > VIDEO_VRAM_WORDS ||
		tex_words > VIDEO_VRAM_WORDS - texture ||
		(fb0 < fb1 + fb_words && fb1 < fb0 + fb_words) ||
		(fb0 < zbuf + z_words && zbuf < fb0 + fb_words) ||
		(fb1 < zbuf + z_words && zbuf < fb1 + fb_words) ||
		(texture < fb0 + fb_words && fb0 < texture + tex_words) ||
		(texture < fb1 + fb_words && fb1 < texture + tex_words) ||
		(texture < zbuf + z_words && zbuf < texture + tex_words)) {
		printf("HALO_PS2_FAIL m3 GS eDRAM ranges invalid or overlapping\n");
		return -1;
	}
	video_add_setup_env(&video, &packet);
	video_add_clear(&video, &packet, 24, 72, 120);
	packet2_update(&packet, draw_finish(packet.next));
	if ((uintptr_t)packet.next < packet_address ||
		((uintptr_t)packet.next - packet_address) % sizeof(qword_t) != 0u ||
		((uintptr_t)packet.next - packet_address) / sizeof(qword_t) == 0u ||
		((uintptr_t)packet.next - packet_address) / sizeof(qword_t) >
			packet.max_qwords_count) {
		printf("HALO_PS2_FAIL m3 GIF clear packet exceeded its arena slice\n");
		return -1;
	}
	dma_channel_send_packet2(&packet, DMA_CHANNEL_GIF, 1);
	dma_wait_fast();
	draw_wait_finish();
	video_present(&video);
	printf("HALO_PS2_LOCAL m3-render-clear-presented color=24,72,120 frames=%u\n",
		(unsigned)video.frames);
	return 0;
}
#endif

static uintptr_t ee_physical_address(const void *pointer)
{
	uintptr_t address = (uintptr_t)pointer;
	if (address >= 0x80000000u && address < 0xc0000000u)
		return address & 0x1fffffffu;
	return address;
}

/* C3:render begin */
/* C3.4/C3.5/C3.6/C3.10 render loop for the headless runtime guest. Compiled only with HCU_C3 and
 * only when <hcu_c3_render.h> (written by tools/c2_profile_boot_matrix.py --c3 --render-views N)
 * is on the include path; it defines HCU_C3_RENDER_VIEWS (1..4) and HCU_C3_RENDER_FRAMES. The CE
 * guest calls the three hooks below (halo-ce-universal source/main/main.c, C3:render blocks):
 * after the map loads, once per in-map tick, and before the map is released. */
#ifdef HCU_C3_RENDER_BUILT
#include "stream/hcu_render_media.h"
#include "stream/hcu_render_frame.h"
#include "render/camera.h"
/* C3:texfence begin */
/* C3.7 texture fence counters. They are recorded inside the texture cache at the real event points
 * (tc_publish_claim, the upload chain release and the eviction path); this block only prints them.
 * HCU_C3_TEXFENCE_CAP_PAGES (debug, 0 = off) caps the renderer's texture cache pages so that slot reuse
 * happens under pressure; it is set by --texfence-cap-pages in the boot matrix.
 * HALO_PS2_C3_FENCE_LAG_KICKS (stress only, 0 = off, set from HCU_C3_FENCE_LAG_KICKS by tools/ee-world.mk) makes the
 * texture cache see the fence lag that many kicks, so in-flight reuse is blocked under pressure. Only the texture
 * cache lags; the DMA chains and HUD owners keep the real fence. */
#ifndef HCU_C3_TEXFENCE_CAP_PAGES
#define HCU_C3_TEXFENCE_CAP_PAGES 0
#endif
#ifndef HALO_PS2_C3_FENCE_LAG_KICKS
#define HALO_PS2_C3_FENCE_LAG_KICKS 0
#endif

static void hcu_c3_print_texfence(const char *kind, uint32_t frame)
{
#if HCU_C3_TELEMETRY_ENABLED
	const tc_fence_t *t = bsp_render_texfence_counters();
	HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-texfence kind=%s frame=%u kick-seq=%u fence-seq=%u claims-published=%u "
		"claims-published-before-queue=%u source-released=%u source-released-before-fence=%u "
		"reuse-blocked-by-fence=%u reuse-after-fence=%u reuse-unfenced=%u evictions=%u cap-pages=%u fence-lag=%u\n",
		kind, (unsigned)frame, (unsigned)bsp_render_kick_seq(), (unsigned)bsp_render_completed_kick_seq(),
		(unsigned)t->claims_published, (unsigned)t->claims_published_before_queue,
		(unsigned)t->sources_released, (unsigned)t->source_released_before_fence,
		(unsigned)t->reuse_blocked_by_fence, (unsigned)t->reuse_after_fence, (unsigned)t->reuse_unfenced,
		(unsigned)t->evictions, (unsigned)HCU_C3_TEXFENCE_CAP_PAGES, (unsigned)HALO_PS2_C3_FENCE_LAG_KICKS);
#else
	(void)kind;
	(void)frame;
#endif
}
/* C3:texfence end */
#ifndef HCU_C3_RENDER_VIEWS
#define HCU_C3_RENDER_VIEWS 1
#endif
/* The header is the maximum. The live match uses how many local players joined. */
extern short local_player_count(void);
static uint32_t hcu_c3_view_count(void)
{
	int n = (int)local_player_count();
	if (n < 1) n = 1;
	if (n > HCU_C3_RENDER_VIEWS) n = HCU_C3_RENDER_VIEWS;
	return (uint32_t)n;
}
#ifndef HCU_C3_RENDER_FRAMES
#define HCU_C3_RENDER_FRAMES 300
#endif
#ifndef HCU_C3_CAMERA_MODE
#define HCU_C3_CAMERA_MODE 0
#endif
#ifndef HCU_C3_RENDER_HOLD_VSYNCS
#define HCU_C3_RENDER_HOLD_VSYNCS 240
#endif
#define HCU_C3_DEG 0.017453292519943295f
#ifndef HCU_C3_BINDING_SEAL
#define HCU_C3_BINDING_SEAL 0
#endif
#if HCU_C3_BINDING_SEAL
#define HCU_C3_BITMAP_OWNER_BIND hcu_bitmap_frame_owner_bind_immutable
#else
#define HCU_C3_BITMAP_OWNER_BIND hcu_bitmap_frame_owner_bind
#endif

#if HCU_C3_TIMING_ENABLED
static uint32_t s_c3_publication_start, s_c3_publication_cycles;
static uint64_t s_c3_binding_cycles_start, s_c3_binding_cycles;
static uint64_t s_c3_binding_bytes_start, s_c3_binding_bytes;
static uint32_t s_c3_binding_calls_start, s_c3_binding_calls;
#endif

/* Observation only: CE owns the capture and all gameplay decisions. */
void hcu_c3_publication_timing(unsigned end)
{
#if HCU_C3_TIMING_ENABLED
 if (!end) {
  s_c3_publication_start = timer_cycles();
  s_c3_binding_cycles_start = hcu_c3_bitmap_frame_owner.stat_binding_hash_cycles;
  s_c3_binding_bytes_start = hcu_c3_bitmap_frame_owner.stat_binding_hash_bytes;
  s_c3_binding_calls_start = hcu_c3_bitmap_frame_owner.stat_binding_hash_calls;
 } else {
  s_c3_publication_cycles = timer_cycles() - s_c3_publication_start;
  s_c3_binding_cycles = hcu_c3_bitmap_frame_owner.stat_binding_hash_cycles - s_c3_binding_cycles_start;
  s_c3_binding_bytes = hcu_c3_bitmap_frame_owner.stat_binding_hash_bytes - s_c3_binding_bytes_start;
  s_c3_binding_calls = hcu_c3_bitmap_frame_owner.stat_binding_hash_calls - s_c3_binding_calls_start;
 }
#else
 (void)end;
#endif
}

typedef struct {
	int active, gs_ready;
	uint32_t frames;
	hcu_render_media media;
	hcu_render_world world;
	arena_t level;
	hcu_render_frame_state state;
	uint32_t bank_views;
	uint32_t draw_batches_last, draw_tris_last, uploads_last, textured_miss_last;
} hcu_c3_render_state;

static hcu_c3_render_state s_c3r;
/* rendered-frame counter read by the fire-test markers (players.c, weak reference); written every frame so the
 * section survives --gc-sections. 4 bytes + one store per frame. */
volatile unsigned hcu_debug_frames;
/* fire-test marker counters: microseconds of CPU draw work and of vsync wait, summed over rendered frames */
volatile unsigned long long hcu_debug_draw_cycles, hcu_debug_present_cycles;
static uint32_t hcu_debug_render_t0;
#if defined(HALO_PS2_C3_PHASE_PROBE) && HALO_PS2_C3_PHASE_PROBE
volatile hcu_c3_phase_probe g_hcu_c3_phase_probe;
volatile hcu_c3_frame_probe_ring g_hcu_c3_frame_probe_ring;

static void hcu_c3_frame_probe_publish(const hcu_c3_frame_probe *frame)
{
	volatile hcu_c3_frame_probe_ring *ring = &g_hcu_c3_frame_probe_ring;
	uint32_t sequence = ring->write_sequence + 1u;
	uint32_t i;
	volatile hcu_c3_frame_probe *slot;
	ring->seq++;
	ring->magic = HCU_C3_FRAME_RING_MAGIC;
	ring->version = HCU_C3_FRAME_RING_VERSION;
	ring->capacity = HCU_C3_FRAME_RING_CAPACITY;
	slot = &ring->frames[(sequence - 1u) % HCU_C3_FRAME_RING_CAPACITY];
	slot->sequence = sequence;
	slot->frame = frame->frame;
	slot->tick = frame->tick;
	slot->view_count = frame->view_count;
	for (i = 0; i < 4u; ++i) slot->view_cycles[i] = frame->view_cycles[i];
	slot->build_cycles = frame->build_cycles;
	slot->gs_wait_cycles = frame->gs_wait_cycles;
	slot->video_wait_cycles = frame->video_wait_cycles;
	slot->present_cycles = frame->present_cycles;
	slot->submit_cycles = frame->submit_cycles;
	slot->total_cycles = frame->total_cycles;
	slot->frame_interval_cycles = frame->frame_interval_cycles;
	slot->publication_cycles = frame->publication_cycles;
	slot->cache_evictions = frame->cache_evictions;
	slot->cache_pool_refusals = frame->cache_pool_refusals;
	slot->cache_pool_used = frame->cache_pool_used;
	slot->cache_pool_capacity = frame->cache_pool_capacity;
	slot->cache_pool_high_water = frame->cache_pool_high_water;
	slot->bitmap_read_calls = frame->bitmap_read_calls;
	slot->bitmap_read_bytes = frame->bitmap_read_bytes;
	slot->bitmap_source_reads = frame->bitmap_source_reads;
	slot->bitmap_source_read_bytes = frame->bitmap_source_read_bytes;
	slot->bitmap_deferred = frame->bitmap_deferred;
	slot->bitmap_source_cycles = frame->bitmap_source_cycles;
	slot->bitmap_cache_hits = frame->bitmap_cache_hits;
	slot->bitmap_cache_misses = frame->bitmap_cache_misses;
	slot->bitmap_source_read_cycles = frame->bitmap_source_read_cycles;
	slot->view_visibility_cycles = frame->view_visibility_cycles;
	slot->view_clip_gather_cycles = frame->view_clip_gather_cycles;
	slot->view_material_sort_cycles = frame->view_material_sort_cycles;
	slot->view_world_emit_cycles = frame->view_world_emit_cycles;
	slot->view_object_hook_cycles = frame->view_object_hook_cycles;
	slot->view_hud_cycles = frame->view_hud_cycles;
	slot->view_overlay_cycles = frame->view_overlay_cycles;
	slot->view_other_cycles = frame->view_other_cycles;
	slot->gif_wait_cycles = frame->gif_wait_cycles;
	slot->vif_submit_cycles = frame->vif_submit_cycles;
	slot->upload_submit_cycles = frame->upload_submit_cycles;
	slot->cache_loads = frame->cache_loads;
	slot->cache_pool_misses = frame->cache_pool_misses;
	slot->cache_loads_refused = frame->cache_loads_refused;
	slot->last_pool_event = frame->last_pool_event;
	slot->last_pool_event_resource = frame->last_pool_event_resource;
	slot->last_pool_event_need = frame->last_pool_event_need;
	slot->last_pool_event_reclaim = frame->last_pool_event_reclaim;
	slot->fx_publish_cycles = frame->fx_publish_cycles;
	slot->fx_source_calls = frame->fx_source_calls;
	slot->fx_source_bytes = frame->fx_source_bytes;
	slot->decal_lock_count = frame->decal_lock_count;
	slot->fx_stream_drops = frame->fx_stream_drops;
	slot->tc_defer_count = frame->tc_defer_count;
	slot->first_person_model_misses = frame->first_person_model_misses;
	slot->view_skipped = frame->view_skipped;
	slot->chain_overflow = frame->chain_overflow;
	slot->emit_failures = frame->emit_failures;
	slot->scheduler_steps = frame->scheduler_steps;
	slot->dropped_delta = frame->dropped_delta;
	slot->flash_type = frame->flash_type;
	slot->flash_argb = frame->flash_argb;
	slot->snapshot_commit_rejects = frame->snapshot_commit_rejects;
	slot->spu_page_ins = frame->spu_page_ins;
	slot->spu_uploaded_bytes = frame->spu_uploaded_bytes;
	slot->gov_level = frame->gov_level;
	slot->gov_pressure = frame->gov_pressure;
	slot->obj_load_bytes = frame->obj_load_bytes;
	slot->obj_load_cycles = frame->obj_load_cycles;
	ring->overwrites += sequence > HCU_C3_FRAME_RING_CAPACITY;
	ring->write_sequence = sequence;
	ring->seq++;
}

static void hcu_c3_phase_probe_publish(const bsp_render_phase_timing *timing)
{
	volatile hcu_c3_phase_probe *probe = &g_hcu_c3_phase_probe;
	uint32_t seq = probe->seq;
	probe->seq = seq + 1u;
	probe->magic = HCU_C3_PHASE_PROBE_MAGIC;
	probe->version = HCU_C3_PHASE_PROBE_VERSION;
	probe->frame = s_c3r.frames;
	probe->hud_emit_cycles = timing->hud_emit_cycles;
	probe->close_frame_cycles = timing->close_frame_cycles;
	probe->setup_packet_cycles = timing->setup_packet_cycles;
	probe->setup_gif_wait_cycles = timing->setup_gif_wait_cycles;
	probe->upload_submit_cycles = timing->upload_submit_cycles;
	probe->upload_gif_wait_cycles = timing->upload_gif_wait_cycles;
	probe->vif_submit_cycles = timing->vif_submit_cycles;
	probe->submit_hook_cycles = timing->submit_hook_cycles;
	probe->upload_qw = timing->upload_qw;
	probe->view_camera_setup_cycles = timing->view_camera_setup_cycles;
	probe->view_visibility_cycles = timing->view_visibility_cycles;
	probe->view_clip_gather_group_cycles = timing->view_clip_gather_group_cycles;
	probe->view_clip_gather_cycles = timing->view_clip_gather_cycles;
	probe->view_clip_group_cycles = timing->view_clip_group_cycles;
	probe->clip_batches_in = timing->clip_batches_in;
	probe->clip_polys_out = timing->clip_polys_out;
	probe->clip_vertices_out = timing->clip_vertices_out;
	probe->view_material_group_sort_cycles = timing->view_material_group_sort_cycles;
	probe->view_sky_cycles = timing->view_sky_cycles;
	probe->view_world_emit_cycles = timing->view_world_emit_cycles;
	probe->view_object_hook_cycles = timing->view_object_hook_cycles;
	probe->view_inline_hud_cycles = timing->view_inline_hud_cycles;
	probe->view_overlay_cycles = timing->view_overlay_cycles;
	probe->view_other_cycles = timing->view_other_cycles;
	probe->view_total_cycles = timing->view_total_cycles;
	probe->view_count = timing->view_count;
	probe->clear_view_count = timing->clear_view_count;
	probe->seq = seq + 2u;
}
#endif
#if defined(HCU_C3_OBJECTS)
static void hcu_c3_objects_map_selected(const char *map_name);
static void hcu_c3_objects_apply_profile_fog(void);
#else
#define hcu_c3_objects_map_selected(map_name) ((void)(map_name))
#define hcu_c3_objects_apply_profile_fog() ((void)0)
#endif
static qword_t s_c3_prime_packet[8] __attribute__((aligned(64)));
static int s_c3_bitmap_detach_ok = 1;
static int s_c3_render_producer_paused;

static void hcu_c3_flush(void *base, size_t bytes)
{
	SyncDCache(base, (uint8_t *)base + bytes);
}

/* Fixed spawn cameras (x y z yaw pitch, degrees); view 0 is the independently checked Blood Gulch
 * reference valley view, the rest are other fixed Blood Gulch vantage points. They do not come from
 * the CE snapshot bank: the headless guest never runs CE render_frame, so no snapshot is published. */
static const float s_c3_cameras[4][5] = {
	/* Camera mode 0 reproduces the valley view used to expose the distant-world stalls.
	 * Mode 1 points the same spawn camera sharply down to minimize visible world geometry. */
	{ 65.0f, -95.0f, 9.0f, -70.0f, HCU_C3_CAMERA_MODE == 1 ? -82.0f : -5.0f },
	{ 98.49f, -157.64f, 3.10f, 76.1f, 0.0f },
	{ 65.0f, -145.0f, 32.0f, 84.0f, -5.0f },
	{ 118.0f, -105.0f, 32.0f, -167.0f, -5.0f }
};

static void hcu_c3_make_camera(camera_t *c, unsigned view)
{
	camera_init(c);
	c->far_z = 4000.0f;
	c->pos[0] = s_c3_cameras[view][0];
	c->pos[1] = s_c3_cameras[view][1];
	c->pos[2] = s_c3_cameras[view][2];
	c->yaw = s_c3_cameras[view][3] * HCU_C3_DEG;
	c->pitch = s_c3_cameras[view][4] * HCU_C3_DEG;
}

/* Queue one GS FINISH (no allocation: a static packet). The renderer's present and clear_world both
 * wait for a pending FINISH, and graph_wait_vsync() consumes it. */
static void hcu_c3_prime_finish(void)
{
	packet2_t p;
	memset(&p, 0, sizeof p);
	p.max_qwords_count = 8;
	p.type = P2_TYPE_NORMAL;
	p.mode = P2_MODE_NORMAL;
	p.base = p.next = s_c3_prime_packet;
	packet2_update(&p, draw_finish(p.next));
	dma_channel_send_packet2(&p, DMA_CHANNEL_GIF, 1);
	dma_wait_fast();
}

/* Pre-init marker: BSP uses a non-NULL screen_effect hook to reserve the
 * dedicated 64-page full-resolution source texture slice. */
static int32_t hcu_c3_screen_effect_reservation_hook(void *user, u32 frame,
	const video_t *video, chain_t *geometry, chain_t *upload, tc_t *cache)
{
	(void)user; (void)frame; (void)video; (void)geometry; (void)upload; (void)cache;
	return 0;
}

static void hcu_c3_gs_init(void)
{
	if (s_c3r.gs_ready) return;
	hcu_video_ensure();
	/* Reserve the full-resolution capture slice before BSP texture-cache init.
	 * The real HCU callback is installed after the CE bitmap queue is bound. */
	{
		static bsp_render_frame_hooks reserve_hooks;
		memset(&reserve_hooks, 0, sizeof(reserve_hooks));
		reserve_hooks.screen_effect = hcu_c3_screen_effect_reservation_hook;
		bsp_render_set_frame_hooks(&reserve_hooks);
	}
	/* C3: reserve bounded CT32/Z and CLUT scratch before cache partitioning. */
	if (bsp_render_reserve_decal_compose(1)) {
		printf("HALO_PS2_FAIL c3-render decal-compose-reserve\n");
		return;
	}
	if (bsp_render_init(&s_hcu_video)) {
		printf("HALO_PS2_FAIL c3-render bsp_render_init\n");
		return;
	}
	hcu_c3_prime_finish();
	s_c3r.gs_ready = 1;
}

/* Decode the already integrity-checked HCM again into the same runtime arena
 * used by profile preflight. Its arrays have the identical fixed layout, so
 * the mounted CBSP/range pointers remain at the same addresses and contents. */
int hcu_c3_bitmap_profile_prepare(void)
{
	const hcu_map_profile_runtime *rt = &s_map_service.runtime;
	uint32_t i, first_free_key = 0, max_chunk = 0;
	if (!s_map_service.runtime_registered || s_c3_bitmap_bound ||
		hcu_c3_bitmap_frame_owner.bound || !rt->metadata_storage ||
		!rt->metadata_storage_bytes || !rt->metadata_bytes || !rt->metadata_size ||
		hcu_profile_metadata_decode(rt->metadata_bytes, rt->metadata_size,
			rt->metadata_sha256, rt->profile_id, rt->metadata_storage,
			rt->metadata_storage_bytes, &s_c3_bitmap_metadata) != HCU_PROFILE_METADATA_OK ||
		s_c3_bitmap_metadata.profile_id != s_map_service.profile_view.profile_id ||
		!s_c3_bitmap_metadata.bitmap_count || !s_c3_bitmap_metadata.bitmap_bindings ||
		s_c3_bitmap_metadata.bitmap_count > 4096u) {
		printf("HALO_PS2_FAIL c3-bitmap metadata-bindings-unavailable\n");
		return 0;
	}
	for (i = 0; i < s_c3_bitmap_metadata.bitmap_count; ++i) {
		const hcu_bitmap_binding *binding = &s_c3_bitmap_metadata.bitmap_bindings[i];
		hcu_asset_chunk_view chunk;
		uint32_t j;
		if (binding->expected_profile_id != rt->profile_id || binding->cache_key >= TC_MAX_KEYS ||
			binding->image_index != 0u ||
			hcu_asset_profile_lookup(&s_map_service.profile_view, HCU_ASSET_CHUNK_MEDIA,
				binding->chunk_id, &chunk) != HCU_ASSET_PROFILE_OK ||
			memcmp(chunk.sha256, binding->expected_chunk_sha256, 32) != 0) {
			printf("HALO_PS2_FAIL c3-bitmap metadata-binding-invalid index=%u\n", (unsigned)i);
			return 0;
		}
		if (chunk.size > max_chunk) max_chunk = chunk.size;
		if ((uint32_t)binding->cache_key + 1u > first_free_key)
			first_free_key = (uint32_t)binding->cache_key + 1u;
		/* A cache key can only alias an identical media identity. */
		for (j = 0; j < i; ++j) {
			const hcu_bitmap_binding *prior = &s_c3_bitmap_metadata.bitmap_bindings[j];
			if (prior->cache_key == binding->cache_key &&
				(prior->chunk_id != binding->chunk_id || prior->image_index != binding->image_index ||
				prior->expected_source_datum != binding->expected_source_datum ||
				memcmp(prior->expected_chunk_sha256, binding->expected_chunk_sha256, 32) != 0)) {
				printf("HALO_PS2_FAIL c3-bitmap metadata-cache-key-collision key=%u\n",
					(unsigned)binding->cache_key);
				return 0;
			}
		}
	}
	if (!max_chunk || max_chunk > UINT32_MAX - 15u ||
		first_free_key + HCU_C3_BITMAP_OBJECT_KEY_CAPACITY > TC_MAX_KEYS ||
		bsp_render_reserve_texture_key_base(first_free_key,
			HCU_C3_BITMAP_OBJECT_KEY_CAPACITY) != 0) {
		printf("HALO_PS2_FAIL c3-bitmap key-or-chunk-capacity bitmap-key-end=%u object-key-cap=%u max-chunk=%u\n",
			(unsigned)first_free_key, (unsigned)HCU_C3_BITMAP_OBJECT_KEY_CAPACITY,
			(unsigned)max_chunk);
		return 0;
	}
	s_c3_bitmap_key_base = first_free_key;
	HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-bitmap-metadata profile=%u bindings=%u cache-key-range=0..%u object-key-reserve=%u max-media-chunk=%u\n",
		(unsigned)s_c3_bitmap_metadata.profile_id, (unsigned)s_c3_bitmap_metadata.bitmap_count,
		(unsigned)(first_free_key - 1u), (unsigned)HCU_C3_BITMAP_OBJECT_KEY_CAPACITY,
		(unsigned)max_chunk);
	return 1;
}

int hcu_c3_bitmap_map_bind(void)
{
	const halo_ps2_bitmap_real_producer_descriptor *producer =
		&halo_ps2_real_producer_descriptor_instance;
	const uint32_t generation = s_c3r.world.generation;
	uint32_t max_chunk = 0, staging_bytes, i;
	void *journal, *readers, *source_storage, *staging, *slots, *leases, *queue, *owner_base;
	hcu_bitmap_resident_descriptor *descriptors = NULL;
	const size_t descriptor_bytes = HCU_C3_BITMAP_RESIDENT ?
		HCU_C3_BITMAP_DESCRIPTOR_CAPACITY * sizeof(hcu_bitmap_resident_descriptor) : 0u;
	tc_t *unused_cache = NULL;
	size_t required;
	if (!s_c3r.world.bound || !generation || !s_c3_bitmap_metadata.bitmap_count ||
		!producer || producer->magic != HALO_PS2_BITMAP_REAL_PRODUCER_MAGIC ||
		producer->version != HALO_PS2_BITMAP_REAL_PRODUCER_VERSION ||
		!(producer->capabilities & HALO_PS2_BITMAP_FRAME_PRODUCER_INTERFACE) ||
		(producer->capabilities & ~HALO_PS2_BITMAP_FRAME_REQUIRED_PRODUCERS) != 0) {
		printf("HALO_PS2_FAIL c3-bitmap producer-or-world-not-ready\n");
		return 0;
	}
	for (i = 0; i < s_c3_bitmap_metadata.bitmap_count; ++i) {
		hcu_asset_chunk_view chunk;
		const hcu_bitmap_binding *binding = &s_c3_bitmap_metadata.bitmap_bindings[i];
		if (hcu_asset_profile_lookup(&s_map_service.profile_view, HCU_ASSET_CHUNK_MEDIA,
			binding->chunk_id, &chunk) != HCU_ASSET_PROFILE_OK) return 0;
		if (chunk.size > max_chunk) max_chunk = chunk.size;
	}
	staging_bytes = (max_chunk + 15u) & ~15u;
	if (!staging_bytes || staging_bytes > HCU_C3_BITMAP_OWNER_CAP_BYTES ||
		s_c3r.level.cap < HCU_C3_BITMAP_OWNER_BYTES ||
		s_c3r.level.used > s_c3r.level.cap - HCU_C3_BITMAP_OWNER_BYTES) {
		printf("HALO_PS2_FAIL c3-bitmap owner-tail-unavailable cap=%u used=%u staging=%u reserve=%u\n",
			(unsigned)s_c3r.level.cap, (unsigned)s_c3r.level.used, (unsigned)staging_bytes,
			(unsigned)HCU_C3_BITMAP_OWNER_BYTES);
		return 0;
	}
	/* Keep the measured C3.6 object residency peak available in the capped
	 * object sub-arena. If it cannot fit, refuse bitmap publication. */
#if defined(HCU_C3_OBJECTS)
	if (s_c3r.level.cap - HCU_C3_BITMAP_OWNER_BYTES - s_c3r.level.used < 1400000u) {
		printf("HALO_PS2_FAIL c3-bitmap object-pool-reserve-under-1.4m available=%u\n",
			(unsigned)(s_c3r.level.cap - HCU_C3_BITMAP_OWNER_BYTES - s_c3r.level.used));
		return 0;
	}
#endif
	/* Prove the exact owner allocation fits before touching it. arena_alloc is
	 * 16-byte aligned; charge the worst possible per-allocation padding. */
	required = hcu_bitmap_owner_required(sizeof(tc_journal_t), (size_t)TC_MAX_KEYS * sizeof(uint16_t),
		(size_t)HCU_C3_BITMAP_SLOT_COUNT * sizeof(hcu_bitmap_source_slot),
		(size_t)HCU_C3_BITMAP_SLOT_COUNT * sizeof(hcu_bitmap_lease),
		sizeof(halo_ps2_bitmap_request_queue), HCU_C3_BITMAP_UPLOAD_POOL_BYTES,
		staging_bytes, descriptor_bytes);
	if (required > HCU_C3_BITMAP_OWNER_CAP_BYTES) {
		printf("HALO_PS2_FAIL c3-bitmap owner-budget required=%u cap=%u staging=%u\n",
			(unsigned)required, (unsigned)HCU_C3_BITMAP_OWNER_CAP_BYTES, (unsigned)staging_bytes);
		return 0;
	}
	owner_base = s_c3r.level.base + s_c3r.level.cap - HCU_C3_BITMAP_OWNER_BYTES;
	s_c3_bitmap_guard = (uint8_t *)owner_base;
	memset(s_c3_bitmap_guard, 0xa5, HCU_C3_BITMAP_GUARD_BYTES);
	s_c3_bitmap_guard_failed = 0;
	owner_base = (uint8_t *)owner_base + HCU_C3_BITMAP_GUARD_BYTES;
	arena_init(&s_c3_bitmap_owner_arena, "c3_bitmap_owner", owner_base,
		HCU_C3_BITMAP_OWNER_CAP_BYTES);
	journal = arena_alloc(&s_c3_bitmap_owner_arena, sizeof(tc_journal_t), 16);
	readers = arena_alloc(&s_c3_bitmap_owner_arena,
		(size_t)TC_MAX_KEYS * sizeof(uint16_t), 16);
	source_storage = arena_alloc(&s_c3_bitmap_owner_arena,
		HCU_C3_BITMAP_UPLOAD_POOL_BYTES, 16);
	staging = arena_alloc(&s_c3_bitmap_owner_arena, staging_bytes, 16);
	slots = arena_alloc(&s_c3_bitmap_owner_arena,
		(size_t)HCU_C3_BITMAP_SLOT_COUNT * sizeof(hcu_bitmap_source_slot), 16);
	leases = arena_alloc(&s_c3_bitmap_owner_arena,
		(size_t)HCU_C3_BITMAP_SLOT_COUNT * sizeof(hcu_bitmap_lease), 16);
	queue = arena_alloc(&s_c3_bitmap_owner_arena, sizeof(halo_ps2_bitmap_request_queue), 16);
	if (descriptor_bytes) descriptors = arena_alloc(&s_c3_bitmap_owner_arena, descriptor_bytes, 16);
	if (!journal || !readers || !source_storage || !staging || !slots || !leases || !queue ||
		(descriptor_bytes && !descriptors)) {
		printf("HALO_PS2_FAIL c3-bitmap owner-arena-allocation used=%u cap=%u\n",
			(unsigned)s_c3_bitmap_owner_arena.used, (unsigned)s_c3_bitmap_owner_arena.cap);
		return 0;
	}
	memset(journal, 0, sizeof(tc_journal_t));
	memset(readers, 0, (size_t)TC_MAX_KEYS * sizeof(uint16_t));
	memset(source_storage, 0, HCU_C3_BITMAP_UPLOAD_POOL_BYTES);
	memset(staging, 0, staging_bytes);
	memset(slots, 0, (size_t)HCU_C3_BITMAP_SLOT_COUNT * sizeof(hcu_bitmap_source_slot));
	memset(leases, 0, (size_t)HCU_C3_BITMAP_SLOT_COUNT * sizeof(hcu_bitmap_lease));
	s_c3_bitmap_queue = (halo_ps2_bitmap_request_queue *)queue;
	halo_ps2_bitmap_requests_init(s_c3_bitmap_queue);
	memset(&s_c3_bitmap_dispatch, 0, sizeof(s_c3_bitmap_dispatch));
	s_c3_bitmap_dispatch.bindings = s_c3_bitmap_metadata.bitmap_bindings;
	s_c3_bitmap_dispatch.binding_count = s_c3_bitmap_metadata.bitmap_count;
	s_c3_bitmap_dispatch.profile = &s_map_service.profile_view;
	s_c3_bitmap_dispatch.expected_generation = generation;
	s_c3_bitmap_dispatch.cache = unused_cache;
	s_c3_bitmap_dispatch.journal = (tc_journal_t *)journal;
	s_c3_bitmap_dispatch.cache_readers = (uint16_t *)readers;
	s_c3_bitmap_dispatch.cache_reader_count = TC_MAX_KEYS;
	s_c3_bitmap_dispatch.slots = (hcu_bitmap_source_slot *)slots;
	s_c3_bitmap_dispatch.slot_count = HCU_C3_BITMAP_SLOT_COUNT;
	s_c3_bitmap_dispatch.source_storage = source_storage;
	s_c3_bitmap_dispatch.source_storage_bytes = HCU_C3_BITMAP_UPLOAD_POOL_BYTES;
	s_c3_bitmap_dispatch.slot_stride = staging_bytes;
	s_c3_bitmap_dispatch.staging_buffer = staging;
	s_c3_bitmap_dispatch.staging_buffer_bytes = staging_bytes;
	/* C3:fx begin */
#if defined(HCU_C3_OBJECTS)
	void hcu_render_objects_set_fx_bindings(const hcu_bitmap_binding *bindings, uint32_t count,
		const hcu_asset_profile_view *profile, void *staging, uint32_t staging_bytes);
	hcu_render_objects_set_fx_bindings(s_c3_bitmap_metadata.bitmap_bindings, s_c3_bitmap_metadata.bitmap_count,
		&s_map_service.profile_view, staging, staging_bytes);
	/* Verified FX source chunks live in the top of the uncommitted EE reserve (the static budget has no room): the
	 * boot checks keep the boot backing below HCU_RESERVE_START and the stack above HCU_RESERVE_END. The pool is
	 * at most 1.5 MiB and never starts below the reserve: with the online link region the reserve is only about
	 * 440 KiB, and a fixed 1.5 MiB pool from the top ran over the audio, frame scratch and online link arenas,
	 * whose memory the first FX cache fills past the reserve overwrote (netman's frame ring, stopping the console
	 * in NETMAN_TxThread). */
	{
		void hcu_render_objects_set_fx_source_pool(void *base, uint32_t bytes);
		uint32_t pool_start = (HCU_RESERVE_START + 63u) & ~63u;
		uint32_t pool_bytes = HCU_RESERVE_END > pool_start ? HCU_RESERVE_END - pool_start : 0u;
		if (pool_bytes > 0x180000u) pool_bytes = 0x180000u;
		pool_bytes &= ~63u;
		if (pool_bytes < 65536u) {
			hcu_render_objects_set_fx_source_pool(NULL, 0u);
		} else {
			hcu_render_objects_set_fx_source_pool((void *)(uintptr_t)(HCU_RESERVE_END - pool_bytes), pool_bytes);
		}
	}
#endif
	/* C3:fx end */
	s_c3_bitmap_dispatch.leases = (hcu_bitmap_lease *)leases;
	s_c3_bitmap_dispatch.lease_capacity = HCU_C3_BITMAP_SLOT_COUNT;
	if (hcu_bitmap_dispatch_resident_bind(&s_c3_bitmap_dispatch, descriptors,
		descriptors ? HCU_C3_BITMAP_DESCRIPTOR_CAPACITY : 0u) != HCU_BITMAP_DISPATCH_OK) {
		printf("HALO_PS2_FAIL c3-bitmap resident-bind\n");
		return 0;
	}
#if HCU_C3_TIMING_ENABLED
	printf("HALO_PS2_LOCAL c3-hud-resident enabled=%u capacity=%u descriptor-bytes=%u owner-used=%u owner-cap=%u\n",
		(unsigned)(descriptors != NULL), descriptors ? HCU_C3_BITMAP_DESCRIPTOR_CAPACITY : 0u,
		(unsigned)descriptor_bytes, (unsigned)s_c3_bitmap_owner_arena.used,
		(unsigned)s_c3_bitmap_owner_arena.cap);
#endif
	{
		u32 texture_base, clut_base;
		if (bsp_render_bitmap_texture_bases(&texture_base, &clut_base) != 0 ||
			hcu_bitmap_renderer_init(&s_c3_bitmap_renderer, &s_c3_bitmap_dispatch,
				NULL, (uint16_t *)readers, TC_MAX_KEYS,
				source_storage, HCU_C3_BITMAP_UPLOAD_POOL_BYTES, staging_bytes,
				staging, staging_bytes, (hcu_bitmap_source_slot *)slots,
				HCU_C3_BITMAP_SLOT_COUNT, (hcu_bitmap_lease *)leases,
				HCU_C3_BITMAP_SLOT_COUNT, texture_base, clut_base,
				VIDEO_WIDTH, VIDEO_HEIGHT) != HCU_BITMAP_FRAME_OK ||
			hcu_bitmap_frame_owner_init(&hcu_c3_bitmap_frame_owner) != HCU_BITMAP_FRAME_OK) {
			printf("HALO_PS2_FAIL c3-bitmap frame-owner-bind\n");
			return 0;
		}
		/* No native screen-effect backend is installed: it needs a framebuffer copy (BSP_SCREEN_EFFECT_SOURCE_PAGES is 0)
		 * and so never drew. The zoom masks are drawn by the dispatcher as a black quad with alpha Y. */
		/* Set backend state while the renderer is still detached; attach marks
		 * it busy until the next drained map boundary. */
		if (HCU_C3_BITMAP_OWNER_BIND(&hcu_c3_bitmap_frame_owner, s_c3_bitmap_queue,
			&s_c3_bitmap_dispatch, hcu_bitmap_renderer_owner_fence_query,
			&s_c3_bitmap_renderer,
			producer->capabilities & HALO_PS2_BITMAP_FRAME_REQUIRED_PRODUCERS,
			&s_map_service.profile_view, s_c3_bitmap_metadata.bitmap_bindings,
			s_c3_bitmap_metadata.bitmap_count, generation) != HCU_BITMAP_FRAME_OK ||
			hcu_bitmap_renderer_attach_frame(&s_c3_bitmap_renderer,
				&hcu_c3_bitmap_frame_owner) != HCU_BITMAP_FRAME_OK) {
			if (hcu_c3_bitmap_frame_owner.bound)
				(void)hcu_bitmap_frame_owner_unbind(&hcu_c3_bitmap_frame_owner);
			printf("HALO_PS2_FAIL c3-bitmap frame-owner-bind\n");
			return 0;
		}
	}
	/* Keep object residency's original measured high-water span available. The
	 * object loader sees the prefix arena; bitmap resources occupy only the tail. */
#if defined(HCU_C3_OBJECTS)
	s_c3r.level.cap -= HCU_C3_BITMAP_OWNER_BYTES;
#endif
	s_c3_bitmap_bound = 1;
	HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-bitmap-bound generation=%u bindings=%u producer=0x%x key-base=%u "
		"guard-base=0x%x guard-bytes=%u guard-pattern=0xa5 tail-base=0x%x tail-end=0x%x parent-end=0x%x "
		"owner-used=%u owner-cap=%u static-bytes=%u "
		"source-pool=%u staging=%u slots=%u queue-bytes=%u cache-backup=%u cache-reader-cap=%u object-pool-available=%u\n",
		(unsigned)generation, (unsigned)s_c3_bitmap_metadata.bitmap_count,
		(unsigned)(producer->capabilities & HALO_PS2_BITMAP_FRAME_REQUIRED_PRODUCERS),
		(unsigned)s_c3_bitmap_key_base,
		(unsigned)ee_physical_address(s_c3_bitmap_guard),
		(unsigned)HCU_C3_BITMAP_GUARD_BYTES,
		(unsigned)ee_physical_address(owner_base),
		(unsigned)ee_physical_address((uint8_t *)owner_base + HCU_C3_BITMAP_OWNER_CAP_BYTES),
		(unsigned)ee_physical_address((uint8_t *)s_partition.render_texture_base +
			s_partition.render_texture_bytes),
		(unsigned)s_c3_bitmap_owner_arena.used, (unsigned)s_c3_bitmap_owner_arena.cap,
		(unsigned)(sizeof(hcu_c3_bitmap_frame_owner) + sizeof(s_c3_bitmap_queue) +
			sizeof(s_c3_bitmap_dispatch) + sizeof(s_c3_bitmap_renderer) +
			sizeof(s_c3_bitmap_owner_arena) + sizeof(s_c3_bitmap_metadata) +
			sizeof(s_c3_bitmap_key_base) + sizeof(s_c3_bitmap_guard) +
			sizeof(s_c3_bitmap_guard_failed) + sizeof(s_c3_bitmap_bound)),
		(unsigned)HCU_C3_BITMAP_UPLOAD_POOL_BYTES, (unsigned)staging_bytes,
		(unsigned)HCU_C3_BITMAP_SLOT_COUNT, (unsigned)sizeof(halo_ps2_bitmap_request_queue),
		(unsigned)sizeof(tc_t), (unsigned)TC_MAX_KEYS,
		(unsigned)(s_c3r.level.cap - s_c3r.level.used));
	return 1;
}

int hcu_c3_bitmap_frame_detach(void)
{
	if (!s_c3_bitmap_renderer.bound) return 1;
	/* Map teardown only: the last CE frame's sealed batch has no emit window left to dispatch it, so the
	 * owner discards it here once the renderer fence has observed the last kick. */
	if (hcu_c3_bitmap_frame_owner.bound && hcu_c3_bitmap_frame_owner.drain_pending &&
		hcu_bitmap_frame_owner_discard_pending(&hcu_c3_bitmap_frame_owner) != HCU_BITMAP_FRAME_OK)
		return 0;
	if (hcu_c3_bitmap_frame_owner.bound &&
		(hcu_c3_bitmap_frame_owner.in_frame || hcu_c3_bitmap_frame_owner.drain_pending ||
		!hcu_c3_bitmap_frame_owner.queue || hcu_c3_bitmap_frame_owner.queue->open ||
		hcu_c3_bitmap_frame_owner.queue->readers || !hcu_c3_bitmap_frame_owner.dispatch ||
		(!hcu_c3_bitmap_frame_owner.gpu_pending &&
			hcu_c3_bitmap_frame_owner.dispatch->lease_count != 0u)))
		return 0;
	if (hcu_c3_bitmap_frame_owner.bound &&
		hcu_c3_bitmap_frame_owner.gpu_pending &&
		hcu_bitmap_frame_owner_gpu_fence_complete(&hcu_c3_bitmap_frame_owner,
			hcu_c3_bitmap_frame_owner.frame_index) != HCU_BITMAP_FRAME_OK)
		return 0;
	if (s_c3_bitmap_renderer.owner &&
		hcu_bitmap_renderer_detach_frame(&s_c3_bitmap_renderer) != HCU_BITMAP_FRAME_OK)
		return 0;
	if (s_c3_bitmap_guard) {
		unsigned i;
		for (i = 0; i < HCU_C3_BITMAP_GUARD_BYTES; ++i) {
			if (s_c3_bitmap_guard[i] != 0xa5u) {
				if (!s_c3_bitmap_guard_failed)
					printf("HALO_PS2_FAIL c3-bitmap guard-corrupt offset=%u value=0x%x\n",
						(unsigned)i, (unsigned)s_c3_bitmap_guard[i]);
				s_c3_bitmap_guard_failed = 1;
				return 0;
			}
		}
	}
	return 1;
}

static int hcu_c3_bitmap_guard_check(void)
{
	unsigned i;
	if (!s_c3_bitmap_bound || !s_c3_bitmap_guard || s_c3_bitmap_guard_failed)
		return !s_c3_bitmap_guard_failed;
	for (i = 0; i < HCU_C3_BITMAP_GUARD_BYTES; ++i) {
		if (s_c3_bitmap_guard[i] != 0xa5u) {
			if (!s_c3_bitmap_guard_failed)
				printf("HALO_PS2_FAIL c3-bitmap guard-corrupt offset=%u value=0x%x\n",
					(unsigned)i, (unsigned)s_c3_bitmap_guard[i]);
			s_c3_bitmap_guard_failed = 1;
			return 0;
		}
	}
	return 1;
}

int hcu_c3_bitmap_map_released(void)
{
	/* C3:bitmap begin */
	uint32_t released_leases;
	uint32_t released_readers;
	uint32_t released_in_frame;
	uint32_t released_discarded, released_discarded_leases;
	uint32_t requests_total = hcu_c3_bitmap_frame_owner.stat_requests;
	uint32_t begins_total = hcu_c3_bitmap_frame_owner.stat_begins;
	uint32_t queue_end_total = hcu_c3_bitmap_frame_owner.stat_queue_ends;
	/* C3:bitmap end */
	if (!s_c3_bitmap_bound && !hcu_c3_bitmap_frame_owner.bound &&
		!s_c3_bitmap_renderer.bound) return 1;
	if (!hcu_c3_bitmap_frame_detach()) return 0;
	/* Detach verifies the completed drain and zero readers/leases. Observe those
	 * live values before unbind clears the owner structure. */
	released_leases = s_c3_bitmap_dispatch.lease_count;
	released_readers = s_c3_bitmap_queue ? s_c3_bitmap_queue->readers : 0u;
	released_in_frame = (uint32_t)hcu_c3_bitmap_frame_owner.in_frame;
	released_discarded = hcu_c3_bitmap_frame_owner.stat_discarded_batches;
	released_discarded_leases = hcu_c3_bitmap_frame_owner.stat_discarded_leases;
	if (hcu_c3_bitmap_frame_owner.bound &&
		hcu_bitmap_frame_owner_unbind(&hcu_c3_bitmap_frame_owner) != HCU_BITMAP_FRAME_OK)
		return 0;
	/* The frame owner above proved no live leases before descriptors or their
	 * map identity can be discarded and the fixed owner reused. */
	hcu_bitmap_dispatch_resident_reset(&s_c3_bitmap_dispatch);
	/* C3:bitmap begin */
	HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-bitmap map-released leases=%u readers=%u requests-total=%u begins-total=%u "
		"queue-end-total=%u in-frame=%u discarded-batches=%u discarded-leases=%u\n", (unsigned)released_leases,
		(unsigned)released_readers, (unsigned)requests_total, (unsigned)begins_total, (unsigned)queue_end_total,
		(unsigned)released_in_frame, (unsigned)released_discarded, (unsigned)released_discarded_leases);
#if HCU_C3_TELEMETRY_ENABLED
	memset(s_c3b_last, 0, sizeof(s_c3b_last));
#endif
	/* C3:bitmap end */
	memset(&s_c3_bitmap_renderer, 0, sizeof(s_c3_bitmap_renderer));
	memset(&s_c3_bitmap_dispatch, 0, sizeof(s_c3_bitmap_dispatch));
	memset(&s_c3_bitmap_metadata, 0, sizeof(s_c3_bitmap_metadata));
	s_c3_bitmap_queue = NULL;
	s_c3_bitmap_key_base = 0;
	s_c3_bitmap_guard = NULL;
	s_c3_bitmap_bound = 0;
	return 1;
}

/* CE calls main_game_render after this hook. Keep the producer running only
 * while this capture will consume its published batch in a real BSP frame. */
int hcu_c3_render_can_publish(void)
{
	return s_c3r.active && !s_c3_render_producer_paused &&
		s_c3r.frames < (uint32_t)HCU_C3_RENDER_FRAMES;
}

void hcu_c3_render_map_loaded(const char *map_name)
{
	uint8_t *base;
	size_t bytes;
	/* C3:pack begin */
	size_t bsps_need = 0, tex_need = 0;
	hcu_render_media_pack pack = {0};
	int measure_rc = HCU_RENDER_MEDIA_OK;
	/* C3:pack end */
	hcu_render_media_span bsps, tex;
	hcu_render_world_span owner;
	int rc, world_touched = 0;
	memset(&s_c3r.media, 0, sizeof s_c3r.media);
	/* C3.11: the objects table is per map; frame 0 of this map loads it. */
	hcu_c3_objects_map_selected(map_name);
	s_c3_bitmap_detach_ok = 1;
	s_c3_render_quiescent = 0;
	s_c3r.active = 0;
	s_c3r.frames = 0;
	s_c3_render_producer_paused = 0;
	hcu_render_frame_reset(&s_c3r.state);
	if (!s_partition_selected || !s_partition.render_texture_base ||
		s_partition.render_texture_bytes < 4096u) {
		printf("HALO_PS2_FAIL c3-render partition render_texture owner unavailable\n");
		goto loading_complete;
	}
	/* C3:pack begin */
	/* render_texture: BSPS at base, TEXS+LMn packed at align64(BSPS end), the level arena at
	 * align64(TEXS+LMn end) with the rest of the owner. Sizes come from the chunk directory
	 * before any read. The owner is 16-byte aligned; the spans need 64. */
	base = (uint8_t *)(((uintptr_t)s_partition.render_texture_base + 63u) & ~(uintptr_t)63u);
	bytes = s_partition.render_texture_bytes - (size_t)(base - (uint8_t *)s_partition.render_texture_base);
	measure_rc = hcu_render_media_measure(&s_map_service.profile_view, 0, &bsps_need, &tex_need);
	if (measure_rc != HCU_RENDER_MEDIA_OK) {
		printf("HALO_PS2_FAIL c3-render media-absent rc=%d\n", measure_rc);
		goto loading_complete;
	}
	if (hcu_render_media_pack_plan(bytes, bsps_need, tex_need, &pack) != HCU_RENDER_MEDIA_OK ||
		pack.arena_bytes == 0) {
		printf("HALO_PS2_FAIL c3-render pack-overflow bsps=%u tex=%u owner=%u\n",
			(unsigned)bsps_need, (unsigned)tex_need, (unsigned)bytes);
		goto loading_complete;
	}
	bsps.base = base + pack.bsps_off;  bsps.bytes = pack.bsps_bytes;
	tex.base = base + pack.tex_off;    tex.bytes = pack.tex_bytes;
	HCU_LOAD_TRACE_BEGIN("media-load");
	rc = hcu_render_media_load(&s_c3r.media, &s_map_service.profile_view, 0, bsps, tex, hcu_c3_flush);
	HCU_LOAD_TRACE_END("media-load");
	if (rc != HCU_RENDER_MEDIA_OK) {
		printf("HALO_PS2_FAIL c3-render media-load rc=%d map=%s\n", rc, map_name);
		goto loading_complete;
	}
	arena_init(&s_c3r.level, "c3_render_level", base + pack.arena_off, pack.arena_bytes);
	/* C3:pack end */
	hcu_c3_gs_init();
	if (!s_c3r.gs_ready) goto fail;
	hcu_c3_objects_apply_profile_fog();
	/* Validate exact HCM keys and reserve the cache namespace before publishing
	 * this world to the map service or installing BSP material bindings. */
	HCU_LOAD_TRACE_BEGIN("bitmap-resident-prep");
	if (!hcu_c3_bitmap_profile_prepare()) {
		HCU_LOAD_TRACE_END("bitmap-resident-prep");
		goto fail;
	}
	HCU_LOAD_TRACE_END("bitmap-resident-prep");
	owner.base = base;
	owner.bytes = bytes;
	HCU_LOAD_TRACE_BEGIN("world-bind");
	rc = hcu_render_world_bind(&s_c3r.world, &s_map_service, owner, s_c3r.media.bsps,
		s_c3r.media.bsps_bytes, &s_c3r.media.source);
	HCU_LOAD_TRACE_END("world-bind");
	if (rc != HCU_RENDER_WORLD_OK) {
		printf("HALO_PS2_FAIL c3-render world-bind rc=%d\n", rc);
		bsp_render_clear_world();
		hcu_render_media_clear(&s_c3r.media);
		goto loading_complete;
	}
	world_touched = 1;
	/* C3:content begin */
	{
		hcu_render_world_parity wp;
		if (hcu_render_world_parity_summary(&s_c3r.world.bsp, &wp) == HCU_RENDER_WORLD_OK)
			HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-parity kind=world map=%s materials=%u lightmapped=%u hash=%08x\n",
				map_name, (unsigned)wp.materials, (unsigned)wp.lightmapped, (unsigned)wp.hash);
	}
	/* C3:content end */
	HCU_LOAD_TRACE_BEGIN("render-bind");
	if (bsp_render_set_world(&s_c3r.level, &s_c3r.world.bsp, &s_c3r.media.source)) {
		HCU_LOAD_TRACE_END("render-bind");
		printf("HALO_PS2_FAIL c3-render set_world\n");
		goto fail;
	}
	HCU_LOAD_TRACE_END("render-bind");
	HCU_LOAD_TRACE_BEGIN("bitmap-resident-prep");
	if (!hcu_c3_bitmap_map_bind()) {
		HCU_LOAD_TRACE_END("bitmap-resident-prep");
		(void)hcu_c3_bitmap_map_released();
		bsp_render_clear_world();
		world_touched = 0;
		goto fail;
	}
	HCU_LOAD_TRACE_END("bitmap-resident-prep");
	/* The map generation is advanced before this hook. Do not report/consume a
	 * stale last-published bank from the preceding map as this map's views. */
	s_c3r.bank_views = 0;
	/* Views draw from the snapshot bank in a C3 snapshot build; a view that was never active keeps a fixed
	 * pre-spawn camera (hcu_c3_views_camera). An active view without a usable camera reuses its last good
	 * snapshot camera, or is skipped when none is stored. */
#if defined(HCU_C3_FRAME_SNAPSHOT)
#define HCU_C3_CAMERA_SOURCE_NAME "snapshot"
#else
#define HCU_C3_CAMERA_SOURCE_NAME "fixed"
#endif
	/* C3:texfence begin */
	if (HCU_C3_TEXFENCE_CAP_PAGES) bsp_render_cache_limit(HCU_C3_TEXFENCE_CAP_PAGES);
	if (HALO_PS2_C3_FENCE_LAG_KICKS) bsp_render_cache_fence_lag(HALO_PS2_C3_FENCE_LAG_KICKS);
	/* C3:texfence end */
	s_c3r.active = 1;
	HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-render-ready map=%s views=%u frames=%u bsps=%u texs=%u lm=%u texture-count=%u "
		"render-texture-base=0x%x render-texture-bytes=%u media-bsps-used=%u media-tex-used=%u level-arena-used=%u level-arena-cap=%u "
		"pack-bsps-off=%u pack-tex-off=%u pack-arena-off=%u "
		"camera-source=%s bank-views=%u world-reader-count=%u\n",
		map_name, (unsigned)HCU_C3_RENDER_VIEWS, (unsigned)HCU_C3_RENDER_FRAMES,
		(unsigned)s_c3r.media.bsps_bytes, (unsigned)s_c3r.media.texs_bytes, (unsigned)s_c3r.media.lm_bytes,
		(unsigned)s_c3r.media.source.texture_count, (unsigned)ee_physical_address(base), (unsigned)bytes,
		(unsigned)s_c3r.media.bsps_span_used, (unsigned)s_c3r.media.tex_span_used,
		(unsigned)s_c3r.level.used, (unsigned)s_c3r.level.cap,
		(unsigned)pack.bsps_off, (unsigned)pack.tex_off, (unsigned)pack.arena_off,
		HCU_C3_CAMERA_SOURCE_NAME, (unsigned)s_c3r.bank_views,
		(unsigned)hcu_map_service_reader_count(&s_map_service));
	goto loading_complete;
fail:
	if (world_touched) bsp_render_clear_world();
	(void)hcu_render_world_unbind(&s_c3r.world, &s_map_service);
	hcu_render_media_clear(&s_c3r.media);
loading_complete:
	/* Chained gameplay images hold the boot loading screen while CE mounts the
	 * selected map. Release it after C3 setup so the first map frame is visible. */
	hcu_loading_screen_release();
}

static void hcu_c3_print_frame(const char *kind)
{
#if HCU_C3_TELEMETRY_ENABLED
	bsp_render_frame_counters fc;
	const render_stats_t *rs = bsp_render_stats();
	u32 seq = bsp_render_kick_seq();
	bsp_render_frame_counters_get(&fc);
	HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-frame kind=%s frame=%u views=%u chain-bytes=%u upload-bytes=%u uploads=%u overflow=%u "
		"frames=%u kick-seq=%u fence=%d prev-fence=%d idle-redirects=%u idle-violations=%u emit-failures=%u "
		"batches=%u triangles=%u tex-hits=%u tex-misses=%u tex-failed=%u tex-deferred=%u untextured=%u "
		"clusters-visible=%u/%u pages-free=%u "
		"state-begun=%u state-submitted=%u state-age-adv=%u state-budget-resets=%u state-views=%u\n",
		kind, (unsigned)s_c3r.frames, (unsigned)fc.views_last, (unsigned)fc.chain_bytes_last,
		(unsigned)fc.upload_bytes_last, (unsigned)rs->uploads, (unsigned)fc.overflow_total,
		(unsigned)fc.frames_total, (unsigned)seq, (int)bsp_render_fence_observed(seq),
		seq > 1u ? (int)bsp_render_fence_observed(seq - 1u) : 1,
		(unsigned)bsp_render_idle_redirects(), (unsigned)bsp_render_idle_violations(),
		(unsigned)bsp_render_emit_failures(), (unsigned)rs->batches, (unsigned)rs->triangles,
		(unsigned)rs->tex_hits, (unsigned)rs->tex_misses, (unsigned)rs->tex_failed,
		(unsigned)rs->tex_deferred, (unsigned)rs->untextured_batches,
		(unsigned)rs->clusters_visible, (unsigned)rs->clusters_total, (unsigned)rs->pages_free,
		(unsigned)s_c3r.state.frames_begun, (unsigned)s_c3r.state.frames_submitted,
		(unsigned)fc.cache_age_advances, (unsigned)fc.upload_budget_resets,   /* C3:chain: renderer's real frame-start counts */
		(unsigned)s_c3r.state.views_rendered);
	/* C3:content begin */
	/* materials-drawn: passes of the BSP material loop this frame, all views (open_frame resets it per frame). */
	HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-world kind=%s frame=%u materials-drawn=%u materials-hash=%08x\n", kind, (unsigned)s_c3r.frames,
		(unsigned)rs->materials_drawn, (unsigned)rs->materials_hash);
	/* C3:content end */
#else
	(void)kind;
#endif
}

/* C3:views begin */
/* C3.5 per-view camera, HUD and first-person state. One pinned snapshot-bank slot serves the whole frame
 * (begin before the views, end after them). A view takes its camera from the snapshot when that view is
 * active, its camera is valid and the map generation matches; otherwise it keeps the fixed camera and
 * reports camera=fixed. HUD: a crosshair always, health/shield/ammo when the snapshot says HUD_VISIBLE,
 * drawn with the overlay text batch inside the view's viewport. First person: the snapshot's node count is
 * reported; the object path (hcu_render_objects.h) is not present, so no first-person geometry is drawn.
 * HCU_C3_VIEWS_FP_PLACEHOLDER=1 adds an "FP n" marker only (not counted as drawn). */
#include "stream/hcu_render_views.h"
#if defined(HCU_C3_FRAME_SNAPSHOT)
#include "stream/hcu_snapshot_bank.h"
#endif
#ifndef HCU_C3_VIEWS_FP_PLACEHOLDER
#define HCU_C3_VIEWS_FP_PLACEHOLDER 0
#endif
#define HCU_C3_VIEWS_PRINT_PERIOD 30u
#define HCU_C3_VIEWS_RGB_HUD 0xE0E0E0u
#define HCU_C3_VIEWS_RGB_CROSS 0x80FF80u
#define HCU_C3_VIEWS_RGB_FP 0xFFC040u

typedef struct {
	int pinned;
	hcu_snapshot_reader reader;
	const halo_ps2_frame_snapshot *snap;
	hcu_views_stats stats;
	hcu_view_camera_source source[HCU_RENDER_VIEWS_MAX];
	uint32_t hud_lines[HCU_RENDER_VIEWS_MAX];
	uint32_t fp_nodes[HCU_RENDER_VIEWS_MAX];
	uint32_t fp_draws[HCU_RENDER_VIEWS_MAX];
	int fp_placeholder[HCU_RENDER_VIEWS_MAX];
	float fov_h_deg[HCU_RENDER_VIEWS_MAX];
	float pitch_deg[HCU_RENDER_VIEWS_MAX];
	uint32_t active[HCU_RENDER_VIEWS_MAX];
	uint8_t prespawn_hold[HCU_RENDER_VIEWS_MAX];  /* this frame the view is held black before the first spawn */
	int ever_active[HCU_RENDER_VIEWS_MAX];  /* set once a view was active on this map; never fixed again */
	float pos[HCU_RENDER_VIEWS_MAX][3];
	bsp_viewport vp[HCU_RENDER_VIEWS_MAX];
	text_batch_t text[HCU_RENDER_VIEWS_MAX];
} hcu_c3_views_state;

/* Rendered frames a view may stay without a unit at the start of a map before the stand-in camera is drawn (about 6 s). */
#define HCU_C3_PRESPAWN_HOLD_FRAMES 180u
static hcu_c3_views_state s_c3v;
static camera_t s_c3_last_good_cam[HCU_RENDER_VIEWS_MAX];
static uint8_t s_c3_last_good_valid[HCU_RENDER_VIEWS_MAX];

static int hcu_c3_views_hund(float v)
{
	return (int)(v >= 0.0f ? v * 100.0f + 0.5f : v * 100.0f - 0.5f);
}

static void hcu_c3_views_begin(const halo_ps2_frame_snapshot *borrowed_snapshot)
{
	if (s_c3r.frames == 0u) {
		/* The map generation lock is set by hcu_c3_snapshot_map_loaded before this map's first frame. Clearing
		 * it here let the previous map's bank define the generation, so its views were accepted. */
		uint32_t have_generation = s_c3v.stats.have_generation;
		uint32_t generation = s_c3v.stats.generation;
		memset(&s_c3v.stats, 0, sizeof s_c3v.stats);
		s_c3v.stats.have_generation = have_generation;
		s_c3v.stats.generation = generation;
		memset(s_c3v.ever_active, 0, sizeof s_c3v.ever_active);
		memset(s_c3_last_good_valid, 0, sizeof s_c3_last_good_valid);
	}
	s_c3v.stats.frames++;
	s_c3v.snap = borrowed_snapshot;
#if defined(HCU_C3_FRAME_SNAPSHOT)
	if (borrowed_snapshot && borrowed_snapshot->view_count > 0u)
		hcu_spu_set_listener(borrowed_snapshot->views[0].camera.position,
			borrowed_snapshot->views[0].camera.forward, borrowed_snapshot->views[0].camera.up);
#endif
	s_c3v.pinned = 0;
#if defined(HCU_C3_FRAME_SNAPSHOT)
	/* When object residency owns the immutable frame pin, share that exact bank.
	 * Taking a second reader before residency admission would make safe eviction
	 * impossible every frame; taking it after admission could observe a newer bank. */
	if (!s_c3v.snap) {
		s_c3v.snap = hcu_snapshot_bank_begin_read(&s_c3v.reader);
		s_c3v.pinned = s_c3v.snap != NULL;
	}
#endif
}

/* text_batch_emit places a glyph at (VIDEO_WIDTH/2 - screen_w/2 + x) and the view's XYOFFSET
 * (2048 - vp.x - vp.w/2) is subtracted, so a glyph at x would land at x + vp.x + vp.w/2 - VIDEO_WIDTH/2.
 * Pre-compensating by VIDEO_WIDTH/2 - vp.w/2 puts local (xl, yl) at buffer pixel (vp.x + xl, vp.y + yl). */
static void hcu_c3_views_text(text_batch_t *tb, const bsp_viewport *vp, int xl, int yl, uint32_t rgb,
	const char *str)
{
	text_batch_print(tb, xl + VIDEO_WIDTH / 2 - vp->w / 2, yl + VIDEO_HEIGHT / 2 - vp->h / 2, rgb, str);
}

/* Sets up view v: its camera (snapshot or fixed), its overlay batch and its bookkeeping. Returns the overlay
 * for bsp_render_view. */
/* On-screen frame-rate counter. PCSX2's own FPS reads the nominal 29.97 whatever the game renders (it counts
 * display fields), so a slow scene never shows there. This counts the renders this view actually completes per
 * second of EE time and the longest gap between two of them in that second. */
#ifndef HCU_C3_FPS_COUNTER
#define HCU_C3_FPS_COUNTER 0
#endif
/* The real CE HUD (shield, ammo, radar, reticle) is drawn per view; the r219
 * test text overlay (HP/SH/AMMO) would sit on top of it. */
#ifndef HCU_C3_VIEWS_DEBUG_TEXT
#define HCU_C3_VIEWS_DEBUG_TEXT 0
#endif
#if HCU_C3_FPS_COUNTER
static void hcu_c3_fps_counter_text(text_batch_t *tb, const bsp_viewport *vp)
{
	static uint32_t s_window_start, s_last_frame, s_frames, s_worst;
	static char s_line[40];
	uint32_t now = timer_cycles(), gap;
	if (s_last_frame) {
		gap = now - s_last_frame;
		if (gap > s_worst) s_worst = gap;
	}
	s_last_frame = now;
	++s_frames;
	if (!s_window_start) s_window_start = now;
	if (now - s_window_start >= 294912u * 1000u) {
		uint32_t span_ms = (now - s_window_start) / 294912u;
		uint32_t fps_x10 = span_ms ? s_frames * 10000u / span_ms : 0;
		snprintf(s_line, sizeof(s_line), "FPS %u.%u  WORST %ums", (unsigned)(fps_x10 / 10u), (unsigned)(fps_x10 % 10u),
			(unsigned)(s_worst / 294912u));
		s_window_start = now;
		s_frames = 0;
		s_worst = 0;
	}
	if (s_line[0])
		hcu_c3_views_text(tb, vp, 4, vp->h - 12, HCU_C3_VIEWS_RGB_FP, s_line);
}
#endif

static const text_batch_t *hcu_c3_views_camera(unsigned v, camera_t *cam, const bsp_viewport *vp)
{
	hcu_view_camera hc;
	const halo_ps2_frame_view *view = NULL;
	text_batch_t *tb = &s_c3v.text[v];
	int from_snapshot = 0;
	char lines[HCU_RENDER_VIEWS_HUD_LINES][HCU_RENDER_VIEWS_HUD_CHARS];
	unsigned i, n = 0;
	uint32_t first_person_palettes = 0;
	float projection_aspect = hcu_output_view_aspect(vp->w, vp->h);

	s_c3v.vp[v] = *vp;
	s_c3v.prespawn_hold[v] = 0u;
	s_c3v.hud_lines[v] = 0;
	s_c3v.fp_nodes[v] = 0;
	s_c3v.fp_draws[v] = 0;
	s_c3v.fp_placeholder[v] = 0;
#if defined(HCU_C3_FRAME_SNAPSHOT)
	if (s_c3v.snap && v < s_c3v.snap->view_count) {
		view = &s_c3v.snap->views[v];
		if (!(view->flags & HALO_PS2_FRAME_VIEW_ACTIVE)) {
			s_c3v.stats.refused_views++;
			view = NULL;
		} else {
			if (!s_c3v.ever_active[v])
				printf("HALO_PS2_LOCAL c3-first-view-active frame=%u view=%u unit=%u sequence=%u\n",
					(unsigned)s_c3r.frames, v, (unsigned)view->unit_object, (unsigned)s_c3v.snap->sequence);
			s_c3v.ever_active[v] = 1;
			if (hcu_views_accept_generation(&s_c3v.stats, s_c3v.snap->map_generation) &&
				hcu_views_camera_from_snapshot(view->camera.position, view->camera.forward, view->camera.up,
					hcu_views_vertical_fov(view->camera.vertical_field_of_view), hcu_views_fov_aspect(projection_aspect),
					view->camera.z_near, view->camera.z_far, &hc)) {
				from_snapshot = 1;
			} else {
				s_c3v.stats.refused_views++;
			}
		}
	}
#endif
#if defined(HCU_C3_FRAME_SNAPSHOT)
	/* Unit position beside the camera position, for the spawn-cam versus conversion question. */
	if ((s_c3r.frames == 0u || (s_c3r.frames % 30u) == 0u) && s_c3v.snap && view &&
		view->unit_object < s_c3v.snap->object_count) {
		const halo_ps2_snapshot_matrix4x3 *uw = &s_c3v.snap->objects[view->unit_object].world;
		HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-view-camera frame=%u view=%u source=%s unit-object=%u "
			"unit-pos=%.2f,%.2f,%.2f camera-pos=%.2f,%.2f,%.2f camera-fwd=%.3f,%.3f,%.3f pitch-x100=%d\n",
			(unsigned)s_c3r.frames, v, from_snapshot ? "snapshot" : "fixed", (unsigned)view->unit_object,
			uw->position[0], uw->position[1], uw->position[2],
			view->camera.position[0], view->camera.position[1], view->camera.position[2],
			view->camera.forward[0], view->camera.forward[1], view->camera.forward[2],
			(int)((from_snapshot ? hc.pitch : 0.0f) * 100.0f));
	}
#endif
#if HCU_C3_TELEMETRY_ENABLED
	/* Runtime evidence for the desktop camera/control check. Resolve
	 * vehicle parenting from the published snapshot without querying CE. */
	if ((s_c3r.frames == 30u || (s_c3r.frames > 30u && s_c3r.frames % 30u == 0u)) &&
		s_c3v.snap && view && view->unit_object < s_c3v.snap->object_count) {
		int parent = -1, parent_type = -1;
		unsigned ai;
		for (ai = 0; ai < s_c3v.snap->attachment_count; ++ai) {
			const halo_ps2_frame_attachment *a = &s_c3v.snap->attachments[ai];
			if (a->child_object == view->unit_object && a->parent_object < s_c3v.snap->object_count) {
				parent = (int)a->parent_object;
				parent_type = (int)s_c3v.snap->objects[a->parent_object].type;
				break;
			}
		}
		printf("HALO_PS2_LOCAL c3-view-state frame=%u view=%u unit=%u parent=%d parent-type=%d "
			"first-person=%u pos=%.3f,%.3f,%.3f forward=%.3f,%.3f,%.3f ammo=%.0f\n",
			(unsigned)s_c3r.frames, v, (unsigned)view->unit_object, parent, parent_type,
			(unsigned)((view->flags & HALO_PS2_FRAME_VIEW_FIRST_PERSON) != 0u),
			view->camera.position[0], view->camera.position[1], view->camera.position[2],
			view->camera.forward[0], view->camera.forward[1], view->camera.forward[2], view->hud_values[2]);
	}
#endif
	camera_init(cam);
	cam->aspect = hcu_views_camera_aspect(projection_aspect);
	if (from_snapshot) {
		/* Controlled renderer diagnostic: preserve the live snapshot position and
		 * yaw while forcing a steep down-look pitch for the low-world-load case. */
		#if HCU_C3_CAMERA_MODE == 1
		hc.pitch = -82.0f * HCU_C3_DEG;
		#endif
		cam->pos[0] = hc.pos[0]; cam->pos[1] = hc.pos[1]; cam->pos[2] = hc.pos[2];
		cam->yaw = hc.yaw; cam->pitch = hc.pitch; cam->hfov = hc.hfov;
		cam->near_z = hc.near_z; cam->far_z = hc.far_z;
		s_c3v.source[v] = HCU_VIEW_CAMERA_SNAPSHOT;
		s_c3v.stats.snapshot_views++;
		if (v < HCU_RENDER_VIEWS_MAX) {
			s_c3_last_good_cam[v] = *cam;
			s_c3_last_good_valid[v] = 1u;
		}
	} else if (hcu_views_must_skip(s_c3v.ever_active[v])) {
		if (v < HCU_RENDER_VIEWS_MAX && s_c3_last_good_valid[v]) {
			float aspect = cam->aspect;
			*cam = s_c3_last_good_cam[v];
			cam->aspect = aspect;
			s_c3v.source[v] = HCU_VIEW_CAMERA_SNAPSHOT;
			s_c3v.stats.snapshot_views++;
		} else {
			/* Active without a usable snapshot camera and no stored one: not drawn. */
			s_c3v.source[v] = HCU_VIEW_CAMERA_SKIPPED;
			s_c3v.stats.skipped_views++;
		}
#if defined(HCU_C3_FRAME_SNAPSHOT)
	} else if (s_c3v.snap && s_c3r.frames < HCU_C3_PRESPAWN_HOLD_FRAMES) {
		/* Retail shows nothing before the first spawn (the loading UI stays up until the game has ticked, main.c:6681) and
		 * never a camera of its own: the fixed valley camera and "RESPAWNING" were a PS2-only stand-in. Draw nothing
		 * until the view has a unit; if it never does, the stand-in returns after the hold so a stuck start stays visible. */
		s_c3v.source[v] = HCU_VIEW_CAMERA_SKIPPED;
		s_c3v.stats.skipped_views++;
		s_c3v.prespawn_hold[v] = 1u;
#endif
	} else {
		hcu_c3_make_camera(cam, v);
		s_c3v.source[v] = HCU_VIEW_CAMERA_FIXED;
		s_c3v.stats.fixed_views++;
	}
	s_c3v.pos[v][0] = cam->pos[0]; s_c3v.pos[v][1] = cam->pos[1]; s_c3v.pos[v][2] = cam->pos[2];
	s_c3v.fov_h_deg[v] = cam->hfov / HCU_C3_DEG;
	s_c3v.pitch_deg[v] = cam->pitch / HCU_C3_DEG;
	s_c3v.active[v] = view ? 1u : 0u;
	if (s_c3v.source[v] == HCU_VIEW_CAMERA_SKIPPED) {
		/* Not drawn: the caller skips bsp_render_view and the objects pass for this view. */
		text_batch_clear(tb);
		s_c3v.hud_lines[v] = 0;
		s_c3v.fp_nodes[v] = 0;
		return NULL;
	}

	/* HUD: viewport-local pixels (bsp_render_view sets the view's XYOFFSET to its origin, so absolute
	 * positions would be shifted by the origin a second time). Kept inside the rectangle. */
	text_batch_clear(tb);
	if (view) {
		n = hcu_views_hud_lines(view->hud_values, view->hud_flags, lines);
		/* The view's XYOFFSET is its own origin, so overlay text is in viewport-local pixels. */
#if HCU_C3_VIEWS_DEBUG_TEXT
		for (i = 0; i < n; ++i)
			hcu_c3_views_text(tb, vp, 4, 4 + (int)i * 10, HCU_C3_VIEWS_RGB_HUD, lines[i]);
#else
		(void)i;
#endif
		s_c3v.stats.hud_lines += n;
		s_c3v.hud_lines[v] = n;
		first_person_palettes = (uint32_t)view->first_person_weapon_palette_count +
			(uint32_t)view->first_person_hands_palette_count;
		s_c3v.fp_nodes[v] = first_person_palettes;
		s_c3v.stats.fp_nodes_seen += first_person_palettes;
	}
#if HCU_C3_FPS_COUNTER
	if (v == 0) hcu_c3_fps_counter_text(tb, vp);
#endif
	/* No placeholder crosshair: the per-weapon bitmap reticles are the only reticle. */
	if (!view && s_c3v.snap && v < s_c3v.snap->view_count)
		hcu_c3_views_text(tb, vp, 4, 4, HCU_C3_VIEWS_RGB_FP, "RESPAWNING");
#if HCU_C3_VIEWS_FP_PLACEHOLDER
	if (view && (view->flags & HALO_PS2_FRAME_VIEW_FIRST_PERSON) && first_person_palettes) {
		char fp[HCU_RENDER_VIEWS_HUD_CHARS];
		hcu_views_fp_placeholder_text(first_person_palettes, fp);
		hcu_c3_views_text(tb, vp, 4, vp->h - 12, HCU_C3_VIEWS_RGB_FP, fp);
		s_c3v.fp_placeholder[v] = 1;
	}
#endif
	hcu_ingame_overlay_draw(tb, vp->w, vp->h, v, s_c3r.frames);
	return tb;
}

static void hcu_c3_views_end(unsigned view_count)
{
	unsigned v;
	int print = s_c3r.frames == 0u || (s_c3r.frames % HCU_C3_VIEWS_PRINT_PERIOD) == 0u;
	hcu_snapshot_bank_stats bs;
	uint32_t seq = s_c3v.snap ? s_c3v.snap->sequence : 0u;

	if (s_c3v.pinned) {
#if defined(HCU_C3_FRAME_SNAPSHOT)
		hcu_snapshot_bank_end_read(&s_c3v.reader);
#endif
		s_c3v.pinned = 0;
	}
	if (!HCU_C3_TELEMETRY_ENABLED) return;
	if (!print || view_count == 0u) return;
	hcu_snapshot_bank_get_stats(&bs);
	for (v = 0; v < view_count && v < HCU_RENDER_VIEWS_MAX; ++v) {
		HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-views frame=%u view=%u camera=%s pos_x100=%d,%d,%d fov_h_x100=%d "
			"pitch_x100=%d active=%u skipped=%u viewport=%d,%d,%d,%d hud=%u fp-nodes=%u fp-drawn=%u fp-placeholder=%d "
			"bank-views=%u bank-seq=%u pins=%u\n",
			(unsigned)s_c3r.frames, v,
			s_c3v.source[v] == HCU_VIEW_CAMERA_SNAPSHOT ? "snapshot" :
			s_c3v.source[v] == HCU_VIEW_CAMERA_SKIPPED ? "skipped" : "fixed",
			hcu_c3_views_hund(s_c3v.pos[v][0]), hcu_c3_views_hund(s_c3v.pos[v][1]),
			hcu_c3_views_hund(s_c3v.pos[v][2]), hcu_c3_views_hund(s_c3v.fov_h_deg[v]), hcu_c3_views_hund(s_c3v.pitch_deg[v]), (unsigned)s_c3v.active[v],
			(unsigned)(s_c3v.source[v] == HCU_VIEW_CAMERA_SKIPPED), s_c3v.vp[v].x, s_c3v.vp[v].y, s_c3v.vp[v].w, s_c3v.vp[v].h,
			(unsigned)s_c3v.hud_lines[v], (unsigned)s_c3v.fp_nodes[v], (unsigned)s_c3v.fp_draws[v], s_c3v.fp_placeholder[v],
			(unsigned)(seq ? s_c3v.snap->view_count : 0u), (unsigned)seq, (unsigned)bs.read_pins_active);
	}
}
/* C3:views end */

#if defined(HALO_PS2_C3_LAG_TRACE) && HALO_PS2_C3_LAG_TRACE
static uint32_t s_lag_fp_weapon[4], s_lag_fp_hands[4];
#endif
/* C3:objects begin */
/* C3.objects: draws the published object snapshot (players, bots, vehicles, weapons, one effect) through the
 * halo-ps2 object pass. The pass is installed inside bsp_render_view, so the objects draw after the BSP pass
 * of the same view. Views call begin before and end after their bsp_render_view; frame begin/end pin the
 * snapshot bank slot until the frame's kick has completed. Without HCU_C3_OBJECTS every hook is a no-op. */
#if defined(HCU_C3_OBJECTS)
#include "stream/hcu_render_objects.h"
#include "stream/hcu_fx_bitmap.h"
#include <hcu_c3_objects_table.h>
/* C3.11: the successor's table, written beside the selected row's (write_successor_includes). */
#if defined(__has_include) && __has_include(<hcu_c3_objects_succ_table.h>)
#include <hcu_c3_objects_succ_table.h>
#define HCU_C3_OBJECTS_SUCC_BUILT 1
#endif
#if defined(HCU_C3_OBJECTS_SYNTHETIC)
#define HCU_C3_OBJECTS_SOURCE "synthetic"
#else
#define HCU_C3_OBJECTS_SOURCE "bank"
#endif
static int s_c3o_loaded, s_c3o_installed, s_c3o_released;
static hcu_render_objects_load_info s_c3o_info;

/* C3.6(c) evidence: per-kind fx request tally, bound (bitmap resolves) vs unbound (drawn flat). */
static uint16_t s_c3_fxk_kind[HALO_PS2_FRAME_MAX_FX_REQUESTS];
static uint32_t s_c3_fxk_tag[HALO_PS2_FRAME_MAX_FX_REQUESTS];
static uint32_t s_c3_fxk_element[HALO_PS2_FRAME_MAX_FX_REQUESTS];

void halo_ps2_c3_fx_stream_drops(uint32_t out[6]); /* CE ps2_render.c */
#if HCU_C3_TELEMETRY_ENABLED
static void hcu_c3_fx_kind_telemetry(const halo_ps2_frame_snapshot *snap, uint32_t frame)
{
	static const char *const kind_names[HCU_FX_KIND_COUNT] = { "effect", "particle-system", "contrail", "decal", "particle" };
	uint32_t counts[HCU_FX_KIND_COUNT][3];
	uint32_t i, k, n;

	if (!snap || (frame != 0u && (frame % 30u) != 0u)) return;
	n = snap->fx_request_count;
	if (n > HALO_PS2_FRAME_MAX_FX_REQUESTS) n = HALO_PS2_FRAME_MAX_FX_REQUESTS;
	for (i = 0; i < n; i++) {
		s_c3_fxk_kind[i] = snap->fx_requests[i].kind;
		s_c3_fxk_tag[i] = (uint32_t)snap->fx_requests[i].resource_id;
		s_c3_fxk_element[i] = (uint32_t)snap->fx_requests[i].permutation;
	}
	hcu_fx_kind_tally(s_c3_fxk_kind, s_c3_fxk_tag, s_c3_fxk_element, n,
		s_c3_bitmap_metadata.bitmap_bindings, s_c3_bitmap_metadata.bitmap_count, counts);
	for (k = 0; k < HCU_FX_KIND_COUNT; k++)
		HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-fx-kind frame=%u kind=%s requests=%u bound=%u unbound=%u dropped=%u\n",
			(unsigned)frame, kind_names[k], (unsigned)counts[k][0], (unsigned)counts[k][1],
			(unsigned)counts[k][2], (unsigned)snap->fx_dropped);
	{
		uint32_t drops[6];
		halo_ps2_c3_fx_stream_drops(drops);
		HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-fx-deferred frame=%u psystem=%u particle=%u contrail=%u effect=%u decal=%u final-expired=%u total=%u\n",
			(unsigned)frame, (unsigned)drops[0], (unsigned)drops[1], (unsigned)drops[2],
			(unsigned)drops[3], (unsigned)drops[4], (unsigned)drops[5], (unsigned)snap->fx_dropped);
	}
}
#endif

/* The table and sky index of the map being loaded. Each package's chunk ids and hashes differ, so the
 * successor (beavercreek) draws from its own table; the selected row's table is the default. */
static const hcu_render_objects_table_entry *s_c3o_table = hcu_c3_objects_table;
static uint32_t s_c3o_count = HCU_C3_OBJECTS_TABLE_COUNT;
#if defined(HCU_C3_OBJECTS_SKY_FOG_RGB)
static const uint8_t s_c3o_default_sky_fog[3] = HCU_C3_OBJECTS_SKY_FOG_RGB;
#define HCU_C3_DEFAULT_SKY_FOG_VALID 1
#else
static const uint8_t s_c3o_default_sky_fog[3] = { 0u, 0u, 0u };
#define HCU_C3_DEFAULT_SKY_FOG_VALID 0
#endif
#if defined(HCU_C3_OBJECTS_SUCC_BUILT) && defined(HCU_C3_SUCC_OBJECTS_SKY_FOG_RGB)
static const uint8_t s_c3o_successor_sky_fog[3] = HCU_C3_SUCC_OBJECTS_SKY_FOG_RGB;
#define HCU_C3_SUCCESSOR_SKY_FOG_VALID 1
#else
static const uint8_t s_c3o_successor_sky_fog[3] = { 0u, 0u, 0u };
#define HCU_C3_SUCCESSOR_SKY_FOG_VALID 0
#endif
static const uint8_t *s_c3o_sky_fog = HCU_C3_DEFAULT_SKY_FOG_VALID ? s_c3o_default_sky_fog : NULL;
#if defined(HCU_C3_OBJECTS_SKY_INDEX)
static uint32_t s_c3o_sky = HCU_C3_OBJECTS_SKY_INDEX;
#else
static uint32_t s_c3o_sky = HCU_RENDER_OBJECTS_SKY_NONE;
#endif

static void hcu_c3_objects_map_selected(const char *map_name)
{
	s_c3o_table = hcu_c3_objects_table;
	s_c3o_count = HCU_C3_OBJECTS_TABLE_COUNT;
	s_c3o_sky_fog = HCU_C3_DEFAULT_SKY_FOG_VALID ? s_c3o_default_sky_fog : NULL;
#if defined(HCU_C3_OBJECTS_SKY_INDEX)
	s_c3o_sky = HCU_C3_OBJECTS_SKY_INDEX;
#else
	s_c3o_sky = HCU_RENDER_OBJECTS_SKY_NONE;
#endif
#if defined(HCU_C3_OBJECTS_SUCC_BUILT)
	if (map_name && strcmp(map_name, HCU_C3_SUCC_OBJECTS_MAP) == 0) {
		s_c3o_table = hcu_c3_succ_objects_table;
		s_c3o_count = HCU_C3_SUCC_OBJECTS_TABLE_COUNT;
		s_c3o_sky_fog = HCU_C3_SUCCESSOR_SKY_FOG_VALID ? s_c3o_successor_sky_fog : NULL;
#if defined(HCU_C3_SUCC_OBJECTS_SKY_INDEX)
		s_c3o_sky = HCU_C3_SUCC_OBJECTS_SKY_INDEX;
#else
		s_c3o_sky = HCU_RENDER_OBJECTS_SKY_NONE;
#endif
	}
#endif
}

static void hcu_c3_objects_apply_profile_fog(void)
{
	render_options_t options;
	bsp_render_options(&options);
	if (s_c3o_sky_fog) {
		memcpy(options.fog_rgb, s_c3o_sky_fog, sizeof(options.fog_rgb));
		options.profile_fog_rgb_valid = 1;
	}
	bsp_render_set_options(&options);
}

static const halo_ps2_frame_snapshot *hcu_c3_objects_frame_begin(void)
{
	halo_ps2_snapshot_camera cams[HALO_PS2_FRAME_MAX_VIEWS];
	const halo_ps2_frame_snapshot *frame_snapshot;
	uint32_t views = 0;
#if defined(HCU_C3_OBJECTS_SYNTHETIC)
	uint32_t v;
#endif
	if (s_c3r.frames == 0u) {
		s_c3o_loaded = 0;
		s_c3o_installed = 0;
		s_c3o_released = 0;
		if (hcu_render_objects_load(&s_map_service.profile_view, &s_c3r.level, s_c3o_table,
			s_c3o_count, &s_c3o_info) == 0 && s_c3o_info.entries)
			s_c3o_loaded = 1;
		HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-objects-load entries=%u refused=%u pool-bytes=%u arena-before=%u arena-after=%u\n",
			(unsigned)s_c3o_info.entries, (unsigned)s_c3o_info.models_refused, (unsigned)s_c3o_info.pool_bytes,
			(unsigned)s_c3o_info.arena_before, (unsigned)s_c3o_info.arena_after);
	}
#if defined(HCU_C3_OBJECTS_SYNTHETIC)
	if (s_c3o_loaded) {
		views = (uint32_t)HCU_C3_RENDER_VIEWS;
		for (v = 0; v < views; ++v) {
			camera_t c;
			float right[3], up[3], fwd[3];
			hcu_c3_make_camera(&c, v);
			camera_basis(&c, right, up, fwd);
			memcpy(cams[v].position, c.pos, sizeof cams[v].position);
			memcpy(cams[v].forward, fwd, sizeof cams[v].forward);
			memcpy(cams[v].up, up, sizeof cams[v].up);
			cams[v].vertical_field_of_view = c.hfov;
			cams[v].z_near = c.near_z;
			cams[v].z_far = c.far_z;
		}
	}
#endif
	/* C3:objects-sky begin */
	/* Always set: a map without a sky must not keep the previous map's index into this table. */
	if (s_c3r.frames == 0u) hcu_render_objects_set_sky_entry(s_c3o_sky);
	/* C3:objects-sky end */
	{
		const halo_ps2_frame_snapshot *fx_snap =
			hcu_render_objects_frame_begin(s_c3r.frames, views, cams,
				hcu_c3_view_count(), VIDEO_WIDTH, VIDEO_HEIGHT,
				hcu_output_view_aspect(VIDEO_WIDTH, VIDEO_HEIGHT));
		frame_snapshot = fx_snap;
#if HCU_C3_TELEMETRY_ENABLED
		hcu_c3_fx_kind_telemetry(fx_snap, s_c3r.frames);
#else
		(void)fx_snap;
#endif
	}
	if (s_c3o_loaded && !s_c3o_installed) {
		hcu_render_objects_install();
		/* C3.7: the object install lifts the texture cache cap (bsp_render_cache_limit(0)); re-apply the debug cap. */
		if (HCU_C3_TEXFENCE_CAP_PAGES) bsp_render_cache_limit(HCU_C3_TEXFENCE_CAP_PAGES);
		if (HALO_PS2_C3_FENCE_LAG_KICKS) bsp_render_cache_fence_lag(HALO_PS2_C3_FENCE_LAG_KICKS);
		s_c3o_installed = 1;
	}
	return frame_snapshot;
}

static void hcu_c3_objects_view_begin(uint32_t view, int32_t view_w, int32_t view_h)
{
	unsigned profile = video_render_profile(&s_hcu_video);
	int32_t render_w = video_render_profile_dimension(profile, view_w);
	int32_t render_h = video_render_profile_dimension(profile, view_h);
	hcu_render_objects_set_particle_density_percent((uint8_t)video_render_profile_particle_density_percent(profile));
	hcu_render_objects_set_view_distance_scale((float)video_render_profile_scale_permille(profile) / 1000.0f);
	hcu_render_objects_view_begin_rect(view, render_w, render_h, VIDEO_WIDTH, VIDEO_HEIGHT,
		hcu_output_view_aspect(view_w, view_h));
}

static void hcu_c3_objects_view_end(uint32_t view)
{
	hcu_render_objects_view_stats st;
	hcu_render_objects_view_end(view, &st);
#if defined(HALO_PS2_C3_BITMAP_DEFER_PROBE) && HALO_PS2_C3_BITMAP_DEFER_PROBE
	hcu_bitmap_defer_probe_add_fx_draws(HCU_BITMAP_DEFER_PROBE_PTR, st.fx_textured);
#endif
	if (view < HCU_RENDER_VIEWS_MAX)
		s_c3v.fp_draws[view] = st.first_person_draws;
#if defined(HALO_PS2_C3_LAG_TRACE) && HALO_PS2_C3_LAG_TRACE
	if (view < 4u && (s_lag_fp_weapon[view] != st.first_person_weapon_resource_id ||
		s_lag_fp_hands[view] != st.first_person_hands_resource_id)) {
		s_lag_fp_weapon[view] = st.first_person_weapon_resource_id;
		s_lag_fp_hands[view] = st.first_person_hands_resource_id;
		printf("HALO_PS2_LOCAL lag-fp frame=%u view=%u weapon=%u hands=%u misses=%u drawn=%u tris=%u fx-bytes=%u\n",
			(unsigned)s_c3r.frames, (unsigned)view,
			(unsigned)st.first_person_weapon_resource_id, (unsigned)st.first_person_hands_resource_id,
			(unsigned)st.first_person_model_misses, (unsigned)st.drawn, (unsigned)st.triangles,
			(unsigned)st.fx_source_read_bytes);
	}
#endif
	if (s_c3r.frames == 0u || (s_c3r.frames % 30u) == 0u)
		HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-objects frame=%u view=%u source=%s drawn=%u triangles=%u skinned-nodes=%u "
			"model-hits=%u model-misses=%u tex-hits=%u tex-misses=%u failures=%u parity=%u "
			"fp-drawn=%u fp-hits=%u fp-misses=%u fp-generation=%u fp-weapon=%u fp-hands=%u "
			"fp-weapon-slot=%u fp-hands-slot=%u\n",
			(unsigned)s_c3r.frames, (unsigned)view, HCU_C3_OBJECTS_SOURCE, (unsigned)st.drawn,
			(unsigned)st.triangles, (unsigned)st.skinned_nodes, (unsigned)st.model_hits,
			(unsigned)st.model_misses, (unsigned)st.texture_hits, (unsigned)st.texture_misses,
			(unsigned)st.failures, (unsigned)st.parity_records,
			(unsigned)st.first_person_draws, (unsigned)st.first_person_model_hits,
			(unsigned)st.first_person_model_misses, (unsigned)st.first_person_map_generation,
			(unsigned)st.first_person_weapon_resource_id, (unsigned)st.first_person_hands_resource_id,
			(unsigned)st.first_person_weapon_resource_slot, (unsigned)st.first_person_hands_resource_slot);
	/* C3:content begin */
	if (s_c3r.frames == 0u || (s_c3r.frames % 30u) == 0u)
		HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-fp frame=%u view=%u fp-weapon-draws=%u fp-hands-draws=%u fp-drawn=%u "
			"parts=%u effects-selected=%u effects-refused=%u fp-lod=%u\n",
			(unsigned)s_c3r.frames, (unsigned)view, (unsigned)st.first_person_weapon_draws,
			(unsigned)st.first_person_hands_draws, (unsigned)st.first_person_draws,
			(unsigned)st.parts_logged, (unsigned)st.effects_selected, (unsigned)st.effects_refused,
			(unsigned)st.first_person_lod);
	if (s_c3r.frames == 0u || (s_c3r.frames % 30u) == 0u)
		HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-fx frame=%u view=%u fx-drawn=%u fx-skipped-space=%u fx-textured=%u fx-flat=%u "
			"fx-no-binding=%u fx-budget-deferred=%u fx-cache-full=%u fx-blend-unsupported=%u effects-selected=%u effects-refused=%u "
			"source-calls=%u source-read-bytes=%u resident-hits=%u resident-misses=%u\n",
			(unsigned)s_c3r.frames, (unsigned)view, (unsigned)st.fx_drawn, (unsigned)st.fx_skipped_space,
			(unsigned)st.fx_textured, (unsigned)st.fx_flat, (unsigned)st.fx_no_binding,
			(unsigned)st.fx_budget_deferred, (unsigned)st.fx_cache_full,
			(unsigned)st.fx_blend_unsupported,
			(unsigned)st.effects_selected, (unsigned)st.effects_refused,
			(unsigned)st.fx_source_calls, (unsigned)st.fx_source_read_bytes,
			(unsigned)st.fx_resident_hits, (unsigned)st.fx_resident_misses);
	if (s_c3r.frames == 0u || (s_c3r.frames % 30u) == 0u)
		HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-sky frame=%u view=%u sky-drawn=%u sky-misses=%u\n",
			(unsigned)s_c3r.frames, (unsigned)view, (unsigned)st.sky_drawn, (unsigned)st.sky_misses);
	/* C3:content end */
}

static void hcu_c3_objects_frame_end(void)
{
	hcu_render_objects_frame_end();
	/* C3:content begin */
	if (s_c3r.frames == 0u) {
		hcu_render_parity_summary ps;
		if (hcu_render_objects_parity_summary(&ps) == 0)
			HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-parity kind=object frame=0 records=%u dropped=%u object=%u vehicle=%u weapon=%u "
				"effect=%u materials-known=%u hash=%08x\n", (unsigned)ps.records, (unsigned)ps.dropped,
				(unsigned)ps.per_kind[HCU_RENDER_PARITY_OBJECT], (unsigned)ps.per_kind[HCU_RENDER_PARITY_VEHICLE],
				(unsigned)ps.per_kind[HCU_RENDER_PARITY_WEAPON], (unsigned)ps.per_kind[HCU_RENDER_PARITY_EFFECT],
				(unsigned)ps.materials_known, (unsigned)ps.hash);
	}
	if (s_c3r.frames == 0u || (s_c3r.frames % 30u) == 0u) {
		hcu_render_parity_frame pf;
		if (hcu_render_objects_frame_parity(&pf) == 0)
			HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-parity kind=frame frame=%u records=%u object=%u vehicle=%u weapon=%u sky=%u "
				"hash=%08x\n", (unsigned)s_c3r.frames, (unsigned)pf.records,
				(unsigned)pf.per_kind[HCU_RENDER_PARITY_OBJECT], (unsigned)pf.per_kind[HCU_RENDER_PARITY_VEHICLE],
				(unsigned)pf.per_kind[HCU_RENDER_PARITY_WEAPON], (unsigned)pf.per_kind[HCU_RENDER_PARITY_SKY],
				(unsigned)pf.hash);
	}
	if (s_c3r.frames == 0u || (s_c3r.frames % 30u) == 0u) {
		hcu_render_objects_counters t;
		hcu_render_objects_totals(&t);
		HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-pose frame=%u pose-changes=%u pose-static=%u fp-weapon-draws=%u "
			"fp-hands-draws=%u effects-selected=%u\n", (unsigned)s_c3r.frames, (unsigned)t.pose_changes,
			(unsigned)t.pose_static, (unsigned)t.first_person_weapon_draws,
			(unsigned)t.first_person_hands_draws, (unsigned)t.effects_selected);
	}
	/* C3:content end */
	if (s_c3r.frames == 0u || (s_c3r.frames % 30u) == 0u) {
		hcu_render_objects_residency rs;
		hcu_render_objects_residency_stats(&rs);
		HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-objects-residency frame=%u resident=%u loads=%u hits=%u misses=%u evictions=%u "
			"pool-refusals=%u fence-blocked=%u entry-refusals=%u keys-refused=%u pool-bytes=%u pool-used=%u pool-peak=%u "
			"evict-refused-pinned=%u\n",
			(unsigned)s_c3r.frames, (unsigned)rs.resident, (unsigned)rs.loads, (unsigned)rs.hits, (unsigned)rs.misses,
			(unsigned)rs.evictions, (unsigned)rs.pool_refusals, (unsigned)rs.fence_blocked, (unsigned)rs.entry_refusals,
			(unsigned)rs.keys_refused, (unsigned)rs.pool_bytes, (unsigned)rs.pool_used, (unsigned)rs.pool_used_peak,
			(unsigned)rs.evict_refused_pinned);
	}
}

static int hcu_c3_objects_final(void)
{
	hcu_render_objects_counters t;
	if (s_c3o_released) return 1;
	if (!hcu_render_objects_release()) {
		HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-objects-final result=blocked kick-seq=%u fence=%d\n",
			(unsigned)bsp_render_kick_seq(),
			(int)bsp_render_fence_observed(bsp_render_kick_seq()));
		return 0;
	}
	s_c3o_released = 1;
	hcu_render_objects_totals(&t);
	HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-objects-final frames=%u drawn=%u triangles=%u skinned-nodes=%u model-hits=%u "
		"model-misses=%u tex-hits=%u tex-misses=%u failures=%u deduped=%u pins=%u unpins=%u pin-refusals=%u "
		"parity-dropped=%u model-bytes=%u texture-bytes=%u fp-drawn=%u fp-hits=%u fp-misses=%u "
		"attempted-bipeds=%u attempted-vehicles=%u attempted-weapons=%u refused-bipeds=%u refused-vehicles=%u "
		"refused-weapons=%u submitted-bipeds=%u submitted-vehicles=%u submitted-weapons=%u unique-bipeds=%u "
		"unique-vehicles=%u unique-weapons=%u drawn-identity-overflow=%u\n", (unsigned)s_c3r.frames, (unsigned)t.objects_drawn,
		(unsigned)t.triangles, (unsigned)t.skinned_nodes, (unsigned)t.model_hits, (unsigned)t.model_misses,
		(unsigned)t.texture_hits, (unsigned)t.texture_misses, (unsigned)t.failures, (unsigned)t.deduped,
		(unsigned)t.pins, (unsigned)t.unpins, (unsigned)t.pin_refusals, (unsigned)t.parity_dropped,
		(unsigned)s_c3o_info.model_bytes, (unsigned)s_c3o_info.texture_bytes,
		(unsigned)t.first_person_draws, (unsigned)t.first_person_model_hits,
		(unsigned)t.first_person_model_misses, (unsigned)t.attempted_bipeds,
		(unsigned)t.attempted_vehicles, (unsigned)t.attempted_weapons,
		(unsigned)t.refused_bipeds, (unsigned)t.refused_vehicles,
		(unsigned)t.refused_weapons, (unsigned)t.submitted_bipeds,
		(unsigned)t.submitted_vehicles, (unsigned)t.submitted_weapons,
		(unsigned)t.unique_bipeds, (unsigned)t.unique_vehicles, (unsigned)t.unique_weapons,
		(unsigned)t.drawn_identity_overflow);
	return 1;
}
#else
#define hcu_c3_objects_frame_begin() ((const halo_ps2_frame_snapshot *)0)
#define hcu_c3_objects_view_begin(v, w, h) ((void)(v), (void)(w), (void)(h))
#define hcu_c3_objects_view_end(v) ((void)(v))
#define hcu_c3_objects_frame_end() ((void)0)
#define hcu_c3_objects_final() (1)
#endif
/* C3:objects end */

#ifndef HCU_C3_PREPARE_SCRATCH_WORST
#define HCU_C3_PREPARE_SCRATCH_WORST 0u
#endif

/* C3:bitmap begin */
/* C3.9: per-tick deltas of the CE bitmap frame callbacks (begin, set_view, queue end). Counters only
 * advance inside CE render_frame, so a tick line reports every CE frame that ran since the previous tick. */
#if HCU_C3_TELEMETRY_ENABLED
static void hcu_c3_bitmap_print_tick(int tick)
{
	hcu_bitmap_frame_owner *o = &hcu_c3_bitmap_frame_owner;
	halo_ps2_bitmap_request_queue *q = o->queue;
	uint32_t cur[6];
	uint32_t failed_delta;
	union { float f; uint32_t u; } map_i, map_j, tex_i, tex_j;
	map_i.f = map_j.f = tex_i.f = tex_j.f = 0.0f;
	if (q) {
		map_i.f = q->first_map_scale[0]; map_j.f = q->first_map_scale[1];
		tex_i.f = q->first_texture_scale[0]; tex_j.f = q->first_texture_scale[1];
	}
	if (!o->bound) return;
	cur[0] = o->stat_begin_calls; cur[1] = o->stat_begins; cur[2] = o->stat_set_views;
	cur[3] = o->stat_queue_ends; cur[4] = o->stat_ends; cur[5] = o->stat_requests;
	failed_delta = o->stat_end_failures;
	HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-bitmap tick=%d ce-frame=%u windows=%u begin-calls=%u begin=%u set-view=%u requests=%u queue-end=%u end=%u "
		"end-failed-total=%u in-frame=%u drain-pending=%u gpu-pending=%u leases=%u last-status=%d "
		"bitmap-frames-dropped=%u drop-cause=0x%x ce-status=%d ce-failures=%u "
		"unsupported-reasons=0x%x unsupported-counts=%u,%u,%u,%u,%u,%u,%u first-unsupported=%u/%u flags=0x%x "
		"first-map-scale=0x%08x,0x%08x first-texture-scale=0x%08x,0x%08x meter-quads=%u deferred=%u\n",
		tick, (unsigned)o->frame_index, (unsigned)o->active_window_count,
		(unsigned)(cur[0] - s_c3b_last[0]), (unsigned)(cur[1] - s_c3b_last[1]),
		(unsigned)(cur[2] - s_c3b_last[2]), (unsigned)(cur[5] - s_c3b_last[5]),
		(unsigned)(cur[3] - s_c3b_last[3]), (unsigned)(cur[4] - s_c3b_last[4]),
		(unsigned)failed_delta, (unsigned)o->in_frame, (unsigned)o->drain_pending,
		(unsigned)o->gpu_pending, (unsigned)(o->dispatch ? o->dispatch->lease_count : 0u),
		(int)o->last_status, (unsigned)o->stat_drops, (unsigned)o->last_drop_cause,
		(int)halo_ps2_bitmap_frame_last_status(), (unsigned)halo_ps2_bitmap_frame_failure_count(),
		(unsigned)(q ? q->unsupported_reason_mask : 0u),
		(unsigned)(q ? q->unsupported_reason_counts[0] : 0u),
		(unsigned)(q ? q->unsupported_reason_counts[1] : 0u),
		(unsigned)(q ? q->unsupported_reason_counts[2] : 0u),
		(unsigned)(q ? q->unsupported_reason_counts[3] : 0u),
		(unsigned)(q ? q->unsupported_reason_counts[4] : 0u),
		(unsigned)(q ? q->unsupported_reason_counts[5] : 0u),
		(unsigned)(q ? q->unsupported_reason_counts[6] : 0u),
		(unsigned)(q ? q->first_unsupported_valid : 0u),
		(unsigned)(q ? q->first_unsupported_reason : 0u),
		(unsigned)(q ? q->first_unsupported_flags : 0u),
		(unsigned)map_i.u, (unsigned)map_j.u, (unsigned)tex_i.u, (unsigned)tex_j.u,
		(unsigned)(o->dispatch ? o->dispatch->meter_quads : 0u),
		(unsigned)(o->dispatch ? o->dispatch->counters.deferred : 0u));
	memcpy(s_c3b_last, cur, sizeof(s_c3b_last));
}
#else
#define hcu_c3_bitmap_print_tick(tick) ((void)(tick))
#endif
/* C3:bitmap end */

/* C3:dma begin */
#if defined(HCU_C3_OBJECTS)
#include "render/obj_render.h"
#endif
/* C3.10 DMA proof: the owner and chain layout at bind, then one c3-dma line per frame. The release events
 * (chain reuse, objects pin, bitmap lease) are counted by the renderer and the objects module at the release point;
 * this block only reads them. */
#if defined(HCU_C3) && HCU_C3_TELEMETRY_ENABLED
static uint32_t s_c3d_owner_phys, s_c3d_owner_cap, s_c3d_storage_phys;
static void hcu_c3_dma_note_owner(void *storage, const arena_t *owner)
{
	bsp_render_chain_probe p;
	s_c3d_owner_phys = (uint32_t)((uintptr_t)owner->base & 0x0FFFFFFFu);
	s_c3d_owner_cap = (uint32_t)owner->cap;
	s_c3d_storage_phys = (uint32_t)((uintptr_t)storage & 0x0FFFFFFFu);
	bsp_render_chain_probe_get(&p);
	HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-dma-owner owner-base=0x%x owner-cap=%u owner-used=%u storage-base=0x%x storage-bytes=%u "
		"chains=4 geom0=0x%x/%u geom1=0x%x/%u up0=0x%x/%u up1=0x%x/%u sum=%u\n",
		(unsigned)s_c3d_owner_phys, (unsigned)s_c3d_owner_cap, (unsigned)owner->used,
		(unsigned)s_c3d_storage_phys, (unsigned)bsp_render_dma_storage_required(),
		(unsigned)p.base[0], (unsigned)p.bytes[0], (unsigned)p.base[1], (unsigned)p.bytes[1],
		(unsigned)p.base[2], (unsigned)p.bytes[2], (unsigned)p.base[3], (unsigned)p.bytes[3],
		(unsigned)(p.bytes[0] + p.bytes[1] + p.bytes[2] + p.bytes[3]));
}
static void hcu_c3_dma_frame(uint32_t frame)
{
	bsp_render_chain_probe p;
	bsp_render_source_counters src;
	uint32_t codes[17], rel_total = 0, before_total = 0, refusals = 0;
	int i;
	int32_t fence[2], upload_fence[2];
#if defined(HCU_C3_OBJECTS)
	hcu_render_objects_counters t;
	hcu_render_objects_totals(&t);
	refusals = obj_render_space_refusals();
#endif
	bsp_render_chain_probe_get(&p);
	bsp_render_emit_code_counts(codes);
	bsp_render_source_get(&src);
	for (i = 0; i < BSP_SRC_KINDS; i++) {
		rel_total += src.releases[i];
		before_total += src.before_fence[i];
	}
	for (i = 0; i < 2; i++) {
		fence[i] = bsp_render_fence_observed(p.kick[i]);
		upload_fence[i] = p.upload_kick[i] ? bsp_render_fence_observed(p.upload_kick[i]) : -1;
	}
	HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-dma frame=%u kick-seq=%u completed=%u inflight=%u "
		"c0-kick=%u c0-fence=%d c0-kicks=%u c0-emits=%u c0-busy-emits=%u c0-used-qw=%u "
		"c1-kick=%u c1-fence=%d c1-kicks=%u c1-emits=%u c1-busy-emits=%u c1-used-qw=%u "
		"up0-kick=%u up0-fence=%d up0-kicks=%u up0-used-qw=%u up0-resets=%u up0-releases=%u up0-before=%u "
		"up1-kick=%u up1-fence=%d up1-kicks=%u up1-used-qw=%u up1-resets=%u up1-releases=%u up1-before=%u "
		"geom-rel0=%u/%u geom-rel1=%u/%u reset-refusals=%u "
		"src-gen=%u src-released=%u released-before-fence=%u "
		"src-rel-chain=%u/%u src-rel-pin=%u/%u src-rel-bitmap=%u/%u "
		"overflow-refusals=%u emit-status=%d emit-codes-neg=%u,%u,%u,%u,%u,%u,%u,%u emit-codes-pos=%u,%u,%u,%u,%u,%u,%u,%u,%u "
		"chain-overflow=%u,%u,%u,%u chain-refused=%u,%u,%u,%u\n",
		(unsigned)frame, (unsigned)p.kick_seq, (unsigned)p.completed_seq, (unsigned)p.inflight,
		(unsigned)p.kick[0], (int)fence[0], (unsigned)p.kicks[0], (unsigned)p.emits[0],
		(unsigned)p.busy_emits[0], (unsigned)p.used_qw[0],
		(unsigned)p.kick[1], (int)fence[1], (unsigned)p.kicks[1], (unsigned)p.emits[1],
		(unsigned)p.busy_emits[1], (unsigned)p.used_qw[1],
		(unsigned)p.upload_kick[0], (int)upload_fence[0], (unsigned)p.upload_kicks[0], (unsigned)p.upload_used_qw[0],
		(unsigned)p.upload_resets[0], (unsigned)p.upload_releases[0], (unsigned)p.upload_before_fence[0],
		(unsigned)p.upload_kick[1], (int)upload_fence[1], (unsigned)p.upload_kicks[1], (unsigned)p.upload_used_qw[1],
		(unsigned)p.upload_resets[1], (unsigned)p.upload_releases[1], (unsigned)p.upload_before_fence[1],
		(unsigned)p.geom_releases[0], (unsigned)p.geom_before_fence[0],
		(unsigned)p.geom_releases[1], (unsigned)p.geom_before_fence[1], (unsigned)p.reset_refusals,
		(unsigned)p.kick_seq, (unsigned)rel_total, (unsigned)before_total,
		(unsigned)src.releases[BSP_SRC_CHAIN], (unsigned)src.before_fence[BSP_SRC_CHAIN],
		(unsigned)src.releases[BSP_SRC_OBJECT_PIN], (unsigned)src.before_fence[BSP_SRC_OBJECT_PIN],
		(unsigned)src.releases[BSP_SRC_BITMAP_LEASE], (unsigned)src.before_fence[BSP_SRC_BITMAP_LEASE],
		(unsigned)refusals, (int)bsp_render_emit_status(),
		(unsigned)codes[0], (unsigned)codes[1], (unsigned)codes[2], (unsigned)codes[3],
		(unsigned)codes[4], (unsigned)codes[5], (unsigned)codes[6], (unsigned)codes[7],
		(unsigned)codes[9], (unsigned)codes[10], (unsigned)codes[11], (unsigned)codes[12],
		(unsigned)codes[13], (unsigned)codes[14], (unsigned)codes[15], (unsigned)codes[16], (unsigned)codes[8],
		(unsigned)p.overflow[0], (unsigned)p.overflow[1], (unsigned)p.overflow[2], (unsigned)p.overflow[3],
		(unsigned)p.refused[0], (unsigned)p.refused[1], (unsigned)p.refused[2], (unsigned)p.refused[3]);
}
#else
#define hcu_c3_dma_note_owner(s, o) ((void)(s), (void)(o))
#define hcu_c3_dma_frame(f) ((void)(f))
#endif
/* C3:dma end */

static void hcu_c3_replacement_boundary(const char *phase)
{
#if HCU_C3_TELEMETRY_ENABLED
	bsp_render_chain_probe probe;
	uint32_t kick = bsp_render_kick_seq();
	int fence = kick ? bsp_render_fence_observed(kick) : 1;
	int geom0_fence, geom1_fence, upload0_fence, upload1_fence;
	uint32_t pins = 0, unpins = 0;
	bsp_render_chain_probe_get(&probe);
	geom0_fence = probe.kick[0] ? bsp_render_fence_observed(probe.kick[0]) : -1;
	geom1_fence = probe.kick[1] ? bsp_render_fence_observed(probe.kick[1]) : -1;
	upload0_fence = probe.upload_kick[0] ? bsp_render_fence_observed(probe.upload_kick[0]) : -1;
	upload1_fence = probe.upload_kick[1] ? bsp_render_fence_observed(probe.upload_kick[1]) : -1;
#if defined(HCU_C3_OBJECTS)
	hcu_render_objects_counters objects;
	hcu_render_objects_totals(&objects);
	pins = objects.pins;
	unpins = objects.unpins;
#endif
	HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-replacement-boundary phase=%s frame=%u map-generation=%u kick-seq=%u "
		"fence=%d inflight=%u geom0=%u/%d/%u geom1=%u/%d/%u upload0=%u/%d/%u upload1=%u/%d/%u "
		"service-readers=%u world-bound=%d media-loaded=%d bitmap-frame=%d bitmap-gpu-pending=%d "
		"bitmap-drain-pending=%d bitmap-leases=%u object-pins=%u object-unpins=%u object-pin-live=%d\n",
		phase, (unsigned)s_c3r.frames,
#if defined(HCU_C3_FRAME_SNAPSHOT)
		(unsigned)s_c3v.stats.generation,
#else
		0u,
#endif
		(unsigned)kick, fence, (unsigned)probe.inflight,
		(unsigned)probe.kick[0], geom0_fence, (unsigned)probe.used_qw[0],
		(unsigned)probe.kick[1], geom1_fence, (unsigned)probe.used_qw[1],
		(unsigned)probe.upload_kick[0], upload0_fence, (unsigned)probe.upload_used_qw[0],
		(unsigned)probe.upload_kick[1], upload1_fence, (unsigned)probe.upload_used_qw[1],
		(unsigned)hcu_map_service_reader_count(&s_map_service),
		s_c3r.world.bound, s_c3r.media.loaded, hcu_c3_bitmap_frame_owner.in_frame,
		hcu_c3_bitmap_frame_owner.gpu_pending, hcu_c3_bitmap_frame_owner.drain_pending,
		(unsigned)s_c3_bitmap_dispatch.lease_count, (unsigned)pins, (unsigned)unpins,
		pins > unpins);
#else
	(void)phase;
#endif
}

#if defined(HCU_C2_SUCCESSOR_BUILT)
static int s_c3_successor_preflight_attempted;

static void hcu_c3_successor_preflight_at_final_submission(void)
{
	int result;
	int expected = HALO_PS2_C2_SUCCESSOR_MODE != 2;
#if HALO_PS2_C2_SUCCESSOR_MODE == 2
	uint32_t trigger_frame = (uint32_t)HCU_C3_RENDER_FRAMES / 2u;
	if (trigger_frame == 0u) trigger_frame = 1u;
#else
	uint32_t trigger_frame = (uint32_t)HCU_C3_RENDER_FRAMES;
#endif
	if (s_c3_successor_preflight_attempted || s_c3r.frames != trigger_frame) return;
	s_c3_successor_preflight_attempted = 1;
	hcu_c3_replacement_boundary("before-preflight");
#if HALO_PS2_C2_SUCCESSOR_MODE == 2
	hcu_c2_successor_fault_armed = 1;
#endif
	result = hcu_map_service_preflight(hcu_c2_successor_scenario_path);
#if HALO_PS2_C2_SUCCESSOR_MODE == 2
	hcu_c2_successor_fault_armed = 0;
	if (!result && hcu_c2_successor_fault_count &&
		!hcu_map_service_latch_successor_preflight_failure(&s_map_service,
			hcu_c2_successor_map_name))
		printf("HALO_PS2_FAIL c3-successor-preflight failure-result-not-latched map=%s\n",
			hcu_c2_successor_map_name);
#endif
	hcu_c3_replacement_boundary(result ? "after-preflight-accepted" : "after-preflight-rejected");
	HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-successor-preflight result=%d expected=%d mode=%d map=%s fault-count=%u\n",
		result, expected, (int)HALO_PS2_C2_SUCCESSOR_MODE,
		hcu_c2_successor_map_name, hcu_c2_successor_fault_count);
	if (result != expected)
		printf("HALO_PS2_FAIL c3-successor-preflight result=%d expected=%d\n", result, expected);
}
#else
#define hcu_c3_successor_preflight_at_final_submission() ((void)0)
#endif

/* Waits for the previous kick's FINISH only while that kick is unobserved. graph_wait_vsync() (the hold,
 * the presents and the teardown) clears GS FINISH, so after a map replacement the flag of an already
 * observed kick never returns and an unconditional draw_wait_finish spins forever. */
static void hcu_c3_wait_previous_kick(void)
{
	uint32_t kick = bsp_render_kick_seq();
	if (kick != 0u && bsp_render_fence_observed(kick) != 1) video_wait_gpu();
}

static uint32_t s_c3_scheduler_steps;
static uint32_t s_c3_scheduler_dropped;

static int hcu_c3_fail_print_due(unsigned site)
{
	static uint32_t last_frame[3];
	static uint8_t have_last[3];
	uint32_t frame;

	if (site >= 3u) return 1;
	frame = s_c3r.frames;
	if (have_last[site] && frame - last_frame[site] < 60u) return 0;
	have_last[site] = 1u;
	last_frame[site] = frame;
	return 1;
}

static uint32_t s_gov_present_cycles;   /* cycles the last video_present slept (vsync wait) */
#if defined(HALO_PS2_TELEMETRY) && HALO_PS2_TELEMETRY
/* Per-frame telemetry details (src/stream/hcu_telemetry.c): work counts and what the player was doing. */
uint32_t hcu_telemetry_ce_flags(void);
unsigned hcu_input_bridge_telemetry_latch(void);
static uint32_t s_telemetry_snapshot[6], s_telemetry_vitals, s_telemetry_views;
static uint32_t s_telemetry_camera[4];   /* view 0: yaw, pitch (millidegrees, signed), x, y (cm, signed) */
float atan2f(float, float);
float asinf(float);
static uint32_t s_telemetry_service_cycles;

/* The frame's online link deltas (LINK record), sent only while an online match runs. */
static void hcu_telemetry_link_details(void)
{
	static hcu_link_stats before;
	hcu_link_stats now;
	uint32_t link[HCU_TW_LINK_FIELDS];
	if (!hcu_chain_online) return;
	hcu_link_stats_get(&now, 1);
	memset(link, 0, sizeof link);
	link[HCU_TW_LINK_RX_BYTES] = now.rx_bytes - before.rx_bytes;
	link[HCU_TW_LINK_PACKETS] = now.packets - before.packets;
	link[HCU_TW_LINK_PLAYER_TABLES] = now.player_tables - before.player_tables;
	link[HCU_TW_LINK_SELF_PACKETS] = now.self_packets - before.self_packets;
	link[HCU_TW_LINK_WORLD_TABLES] = now.world_tables - before.world_tables;
	link[HCU_TW_LINK_SOUND_PACKETS] = now.sound_packets - before.sound_packets;
	link[HCU_TW_LINK_CONTROL_TABLES] = now.control_tables - before.control_tables;
	link[HCU_TW_LINK_REJECTED] = now.rejected - before.rejected;
	link[HCU_TW_LINK_SEQ_SKIPS] = now.seq_skips - before.seq_skips;
	link[HCU_TW_LINK_SEQ_REORDERS] = now.seq_reorders - before.seq_reorders;
	link[HCU_TW_LINK_SEND_BLOCKED] = now.send_blocked - before.send_blocked;
	link[HCU_TW_LINK_TX_DROPPED] = now.tx_dropped - before.tx_dropped;
	link[HCU_TW_LINK_TX_REPLACED] = now.tx_replaced - before.tx_replaced;
	link[HCU_TW_LINK_TX_DEPTH_MAX] = now.tx_depth_max;
	link[HCU_TW_LINK_SERVICE_CYCLES] = s_telemetry_service_cycles;
	link[HCU_TW_LINK_APPLY_CYCLES] = now.apply_cycles - before.apply_cycles;
	link[HCU_TW_LINK_CORRECTIONS] = now.corrections - before.corrections;
	link[HCU_TW_LINK_CORRECTION_MM_SUM] = now.correction_mm_sum - before.correction_mm_sum;
	link[HCU_TW_LINK_CORRECTION_MM_MAX] = now.correction_mm_max;
	link[HCU_TW_LINK_SNAPS] = now.snaps - before.snaps;
	link[HCU_TW_LINK_ROW_WRITES] = now.row_writes - before.row_writes;
	link[HCU_TW_LINK_ROW_WRITE_MM_MAX] = now.row_write_mm_max;
	link[HCU_TW_LINK_REMOTE_AHEAD] = now.remote_ahead - before.remote_ahead;
	link[HCU_TW_LINK_REMOTE_HELD] = now.remote_held - before.remote_held;
	link[HCU_TW_LINK_REMOTE_JERK_MM_MAX] = now.remote_jerk_mm_max;
	link[HCU_TW_LINK_REMOTE_RAW_JERK_MM_MAX] = now.remote_raw_jerk_mm_max;
	before = now;
	hcu_telemetry_link(link, HCU_TW_LINK_FIELDS);
}

static void hcu_telemetry_note_snapshot(const halo_ps2_frame_snapshot *snapshot)
{
	memset(s_telemetry_snapshot, 0, sizeof s_telemetry_snapshot);
	s_telemetry_vitals = 0;
	s_telemetry_views = 0;
	memset(s_telemetry_camera, 0, sizeof s_telemetry_camera);
	if (!snapshot) return;
	s_telemetry_snapshot[0] = snapshot->object_count;
	s_telemetry_snapshot[1] = snapshot->effect_count;
	s_telemetry_snapshot[2] = snapshot->decal_count;
	s_telemetry_snapshot[3] = snapshot->fx_request_count;
	s_telemetry_snapshot[4] = snapshot->fx_particle_system_roots;
	s_telemetry_snapshot[5] = snapshot->fx_dropped;
	s_telemetry_views = snapshot->view_count;
	if (snapshot->view_count) {
		const float *hud = snapshot->views[0].hud_values;
		uint32_t i, bytes[4];
		for (i = 0; i < 4u; ++i) {
			float v = i < 2u ? hud[i] * 255.0f : hud[i];
			bytes[i] = v <= 0.0f ? 0u : v >= 255.0f ? 255u : (uint32_t)v;
		}
		s_telemetry_vitals = bytes[0] | bytes[1] << 8 | bytes[2] << 16 | bytes[3] << 24;
		{
			const float *f = snapshot->views[0].camera.forward, *at = snapshot->views[0].camera.position;
			float pitch = f[2] < -1.0f ? -1.0f : f[2] > 1.0f ? 1.0f : f[2];
			s_telemetry_camera[0] = (uint32_t)(int32_t)(atan2f(f[1], f[0]) * 57295.78f);
			s_telemetry_camera[1] = (uint32_t)(int32_t)(asinf(pitch) * 57295.78f);
			s_telemetry_camera[2] = (uint32_t)(int32_t)(at[0] * 100.0f);
			s_telemetry_camera[3] = (uint32_t)(int32_t)(at[1] * 100.0f);
		}
	}
}

/* Every frame: how many HUD requests were drawn and deferred, why, and which HUD textures missed the GS texture
 * cache or the RAM chunk cache (src/stream/hcu_bitmap_dispatch.c). */
static void hcu_telemetry_hud_details(void)
{
	static hcu_bitmap_hud_stats before;
	hcu_bitmap_hud_stats now;
	uint32_t record[HCU_TW_HUD_FIELDS];
	unsigned i;
	hcu_bitmap_dispatch_hud_stats(&now);
	_Static_assert(HCU_HUD_DEFER_REASONS == HCU_TW_HUD_LAST_DEFERRED_KEY - HCU_TW_HUD_REASON_FIRST, "HUD reasons");
	record[HCU_TW_HUD_FRAME] = (uint32_t)s_c3r.frames;
	record[HCU_TW_HUD_DRAWN] = now.drawn - before.drawn;
	record[HCU_TW_HUD_DEFERRED] = now.deferred - before.deferred;
	for (i = 0; i < HCU_HUD_DEFER_REASONS; ++i)
		record[HCU_TW_HUD_REASON_FIRST + i] = now.by_reason[i] - before.by_reason[i];
	record[HCU_TW_HUD_LAST_DEFERRED_KEY] = now.last_deferred_key;
	record[HCU_TW_HUD_GS_MISS_CHUNK] = now.gs_miss_chunk;
	record[HCU_TW_HUD_DISC_MISS_CHUNK] = now.disc_miss_chunk;
	record[HCU_TW_HUD_DISC_MISS_BYTES] = now.disc_miss_bytes;
	before = now;
	hcu_telemetry_record(HCU_TW_HUD, record, HCU_TW_HUD_FIELDS);
}

/* Every frame: this frame's EE cycles in each part of the object pass (hcu_render_objects_pass_stats). */
static void hcu_telemetry_objpass_details(void)
{
#if defined(HCU_C3_OBJECTS)
	static hcu_render_objects_pass_stats before;
	hcu_render_objects_pass_stats now;
	uint32_t record[HCU_TW_OBJPASS_FIELDS];
	hcu_render_objects_pass_totals(&now);
	record[HCU_TW_OBJPASS_FRAME] = (uint32_t)s_c3r.frames;
	record[HCU_TW_OBJPASS_WARM] = now.warm_cycles - before.warm_cycles;
	record[HCU_TW_OBJPASS_WORLD] = now.world_cycles - before.world_cycles;
	record[HCU_TW_OBJPASS_WORLD_DRAW] = now.world_draw_cycles - before.world_draw_cycles;
	record[HCU_TW_OBJPASS_CAMO_DRAW] = now.camo_draw_cycles - before.camo_draw_cycles;
	record[HCU_TW_OBJPASS_CAMO_COPY] = now.camo_copy_cycles - before.camo_copy_cycles;
	record[HCU_TW_OBJPASS_FLASHLIGHT] = now.flashlight_cycles - before.flashlight_cycles;
	record[HCU_TW_OBJPASS_FX_WORLD] = now.fx_world_cycles - before.fx_world_cycles;
	record[HCU_TW_OBJPASS_DECAL] = now.decal_cycles - before.decal_cycles;
	record[HCU_TW_OBJPASS_FP] = now.fp_cycles - before.fp_cycles;
	record[HCU_TW_OBJPASS_FP_DRAW] = now.fp_draw_cycles - before.fp_draw_cycles;
	record[HCU_TW_OBJPASS_EE_CLIP] = now.ee_clip_cycles - before.ee_clip_cycles;
	record[HCU_TW_OBJPASS_FX_FP] = now.fx_fp_cycles - before.fx_fp_cycles;
	record[HCU_TW_OBJPASS_WORLD_TRIS] = now.world_tris - before.world_tris;
	record[HCU_TW_OBJPASS_FP_TRIS] = now.fp_tris - before.fp_tris;
	record[HCU_TW_OBJPASS_EE_CLIP_TRIS] = now.ee_clip_tris - before.ee_clip_tris;
	record[HCU_TW_OBJPASS_CAMO_TRIS] = now.camo_tris;
	before = now;
	hcu_telemetry_record(HCU_TW_OBJPASS, record, HCU_TW_OBJPASS_FIELDS);
#endif
}

/* A running total's increase since the last frame; a total that went down was reset (a map change), so all of it
 * is new. */
static uint32_t hcu_telemetry_rise(uint32_t now, uint32_t *before)
{
	const uint32_t rise = now >= *before ? now - *before : now;
	*before = now;
	return rise;
}

/* Every frame: how full each cache and pool is, and what it missed, evicted or refused this frame. */
static void hcu_telemetry_memory_pressure(void)
{
	static uint32_t tex_misses, tex_evictions, tex_deferred, tex_failed, chain_failures, geom_high;
	static uint32_t hudc_stores, fx_stores, snap_rejects, snap_overflows, spu_page_ins, spu_evictions, spu_page_fails;
	uint32_t record[HCU_TW_MEMPRESS_FIELDS];
	memset(record, 0, sizeof record);
	record[HCU_TW_MEMPRESS_FRAME] = (uint32_t)s_c3r.frames;
	{
		const render_stats_t *rs = bsp_render_stats();
		bsp_render_owner_counters tex, geom, upload;
		bsp_render_frame_counters fc;
		if (bsp_render_texcache_counters(&tex) == 0) {
			record[HCU_TW_MEMPRESS_TEX_USED] = tex.used;
			record[HCU_TW_MEMPRESS_TEX_CAP] = tex.capacity;
		}
		if (rs) {
			record[HCU_TW_MEMPRESS_TEX_MISSES] = hcu_telemetry_rise(rs->tex_misses, &tex_misses);
			record[HCU_TW_MEMPRESS_TEX_EVICTIONS] = hcu_telemetry_rise(rs->tex_evictions, &tex_evictions);
			record[HCU_TW_MEMPRESS_TEX_DEFERRED] = hcu_telemetry_rise(rs->tex_deferred, &tex_deferred);
			record[HCU_TW_MEMPRESS_TEX_FAILED] = hcu_telemetry_rise(rs->tex_failed, &tex_failed);
			record[HCU_TW_MEMPRESS_TEX_UPLOAD_BYTES] = rs->upload_bytes;
		}
		bsp_render_frame_counters_get(&fc);
		record[HCU_TW_MEMPRESS_GEOM_USED] = fc.chain_bytes_last - fc.upload_bytes_last;
		record[HCU_TW_MEMPRESS_UPLOAD_USED] = fc.upload_bytes_last;
		if (record[HCU_TW_MEMPRESS_GEOM_USED] > geom_high) geom_high = record[HCU_TW_MEMPRESS_GEOM_USED];
		record[HCU_TW_MEMPRESS_GEOM_HIGH] = geom_high;
		if (bsp_render_dma_counters(&geom, &upload) == 0) {
			record[HCU_TW_MEMPRESS_GEOM_CAP] = geom.capacity / 2u;   /* the counters cover both chains of each pair */
			record[HCU_TW_MEMPRESS_UPLOAD_CAP] = upload.capacity / 2u;
			record[HCU_TW_MEMPRESS_CHAIN_FAILURES] = hcu_telemetry_rise(geom.failures + upload.failures, &chain_failures);
		}
	}
#if defined(HCU_C3_OBJECTS)
	{
		static hcu_render_objects_residency before;
		hcu_render_objects_residency now;
		uint32_t head = 0, cap = 0, stores = 0;
		hcu_render_objects_residency_stats(&now);
		record[HCU_TW_MEMPRESS_POOL_USED] = now.pool_used;
		record[HCU_TW_MEMPRESS_POOL_CAP] = now.pool_bytes;
		record[HCU_TW_MEMPRESS_POOL_LOADS] = now.loads - before.loads;
		record[HCU_TW_MEMPRESS_POOL_EVICTIONS] = now.evictions - before.evictions;
		record[HCU_TW_MEMPRESS_POOL_MISSES] = now.misses - before.misses;
		record[HCU_TW_MEMPRESS_POOL_REFUSALS] = (now.pool_refusals + now.entry_refusals + now.fence_blocked +
			now.evict_refused_pinned) - (before.pool_refusals + before.entry_refusals + before.fence_blocked +
			before.evict_refused_pinned);
		record[HCU_TW_MEMPRESS_POOL_KEYS_REFUSED] = now.keys_refused - before.keys_refused;
		before = now;
		hcu_render_objects_fx_source_pool_stats(&head, &cap, &stores);
		record[HCU_TW_MEMPRESS_FXSRC_HEAD] = head;
		record[HCU_TW_MEMPRESS_FXSRC_CAP] = cap;
		record[HCU_TW_MEMPRESS_FXSRC_STORES] = hcu_telemetry_rise(stores, &fx_stores);
	}
#endif
	{
		uint32_t used = 0, cap = 0, stores = 0;
		hcu_bitmap_dispatch_chunk_cache_stats(&used, &cap, &stores);
		record[HCU_TW_MEMPRESS_HUDC_USED] = used;
		record[HCU_TW_MEMPRESS_HUDC_CAP] = cap;
		record[HCU_TW_MEMPRESS_HUDC_STORES] = hcu_telemetry_rise(stores, &hudc_stores);
	}
	{
		hcu_snapshot_bank_stats sb;
		hcu_snapshot_bank_get_stats(&sb);
		record[HCU_TW_MEMPRESS_SNAP_REJECTS] = hcu_telemetry_rise(sb.commit_rejects + sb.write_refusals, &snap_rejects);
		record[HCU_TW_MEMPRESS_SNAP_OVERFLOWS] =
			hcu_telemetry_rise(sb.object_overflows + sb.particle_lifetime_rejects, &snap_overflows);
	}
	if (hcu_spu_ready()) {
		hcu_spu_stats spu;
		hcu_spu_get_stats(&spu);
		record[HCU_TW_MEMPRESS_SPU_PAGE_INS] = hcu_telemetry_rise(spu.page_ins, &spu_page_ins);
		record[HCU_TW_MEMPRESS_SPU_EVICTIONS] = hcu_telemetry_rise(spu.evictions, &spu_evictions);
		record[HCU_TW_MEMPRESS_SPU_PAGE_FAILS] = hcu_telemetry_rise(spu.page_fails, &spu_page_fails);
	}
	hcu_telemetry_record(HCU_TW_MEMPRESS, record, HCU_TW_MEMPRESS_FIELDS);
}

#include <malloc.h>
/* game_state.c (engine, telemetry builds) */
long game_state_telemetry_rows(unsigned long *out, long maximum_rows);
/* The engine's simulation section timers (hcu_simprof.h, telemetry builds): running 32-bit cycle totals, sent as this
 * frame's differences. */
extern unsigned hcu_sp_cyc32[HCU_TW_SIM_SECTIONS];
static void hcu_telemetry_sim_details(void)
{
	static uint32_t before[HCU_TW_SIM_SECTIONS];
	uint32_t record[HCU_TW_SIM_FIELDS];
	unsigned i;
	record[HCU_TW_SIM_FRAME] = (uint32_t)s_c3r.frames;
	for (i = 0; i < HCU_TW_SIM_SECTIONS; ++i) {
		record[HCU_TW_SIM_TICK + i] = (uint32_t)hcu_sp_cyc32[i] - before[i];
		before[i] = (uint32_t)hcu_sp_cyc32[i];
	}
	hcu_telemetry_record(HCU_TW_SIM, record, HCU_TW_SIM_FIELDS);
}

/* About once a second: every game-state data array and pool (live count against its maximum) and the EE heap. */
static void hcu_telemetry_memory_details(void)
{
	static unsigned long rows[3u * 256u];
	static uint32_t frames;
	uint32_t record[HCU_TW_MEMORY_HEADER + 3u * HCU_TW_MEMORY_ROWS_PER_RECORD];
	struct mallinfo heap;
	long total, first;
	if (++frames < 30u) return;
	frames = 0;
	total = game_state_telemetry_rows(rows, 256);
	heap = mallinfo();
	first = 0;
	do {
		long count = total - first, i;
		if (count > (long)HCU_TW_MEMORY_ROWS_PER_RECORD) count = (long)HCU_TW_MEMORY_ROWS_PER_RECORD;
		record[HCU_TW_MEMORY_FRAME] = (uint32_t)s_c3r.frames;
		record[HCU_TW_MEMORY_FIRST_ROW] = (uint32_t)first;
		record[HCU_TW_MEMORY_TOTAL_ROWS] = (uint32_t)total;
		record[HCU_TW_MEMORY_HEAP_USED] = (uint32_t)heap.uordblks;
		record[HCU_TW_MEMORY_HEAP_FREE] = (uint32_t)heap.fordblks;
		record[HCU_TW_MEMORY_HEAP_ARENA] = (uint32_t)heap.arena;
		for (i = 0; i < 3 * count; ++i) record[HCU_TW_MEMORY_HEADER + i] = (uint32_t)rows[3 * first + i];
		hcu_telemetry_record(HCU_TW_MEMORY, record, HCU_TW_MEMORY_HEADER + 3u * (uint32_t)count);
		first += count;
	} while (first < total);
}

static void hcu_telemetry_frame_details(void)
{
	static uint32_t refused_before, map_hash;
	static const char *map_name;
	uint32_t counters[HCU_TW_COUNTER_FIELDS], context[HCU_TW_CONTEXT_FIELDS];
	memset(counters, 0, sizeof counters);
	memset(context, 0, sizeof context);
#if defined(HCU_C3_OBJECTS)
	{
		static hcu_render_objects_counters before;
		hcu_render_objects_counters now;
		hcu_render_objects_totals(&now);
		counters[HCU_TW_COUNTER_OBJECTS_DRAWN] = now.objects_drawn - before.objects_drawn;
		counters[HCU_TW_COUNTER_TRIANGLES] = now.triangles - before.triangles;
		counters[HCU_TW_COUNTER_FX_DRAWN] = now.fx_drawn - before.fx_drawn;
		counters[HCU_TW_COUNTER_EFFECTS_SELECTED] = now.effects_selected - before.effects_selected;
		counters[HCU_TW_COUNTER_MODEL_MISSES] = now.model_misses - before.model_misses;
		counters[HCU_TW_COUNTER_TEXTURE_MISSES] = now.texture_misses - before.texture_misses;
		counters[HCU_TW_COUNTER_FAR_STANDINS] = now.far_standins - before.far_standins;
		counters[HCU_TW_COUNTER_WORLD_LOD_LEVEL] = hcu_render_objects_frame_governor_level();
		before = now;
	}
#endif
	if (hcu_spu_ready()) {
		hcu_spu_stats spu;
		uint32_t refused;
		hcu_spu_get_stats(&spu);
		refused = spu.stolen + spu.dropped_busy;
		counters[HCU_TW_COUNTER_VOICES_ACTIVE] = spu.voices_active;
		counters[HCU_TW_COUNTER_VOICES_REFUSED] = refused - refused_before;
		refused_before = refused;
	}
	counters[HCU_TW_COUNTER_SNAP_OBJECTS] = s_telemetry_snapshot[0];
	counters[HCU_TW_COUNTER_SNAP_EFFECTS] = s_telemetry_snapshot[1];
	counters[HCU_TW_COUNTER_SNAP_DECALS] = s_telemetry_snapshot[2];
	counters[HCU_TW_COUNTER_SNAP_FX_REQUESTS] = s_telemetry_snapshot[3];
	counters[HCU_TW_COUNTER_SNAP_PARTICLE_ROOTS] = s_telemetry_snapshot[4];
	counters[HCU_TW_COUNTER_SNAP_FX_DROPPED] = s_telemetry_snapshot[5];
	hcu_telemetry_counters(counters, HCU_TW_COUNTER_FIELDS);
	if (map_name != s_partition_name) {
		const char *name = s_partition_name;
		map_name = s_partition_name;
		map_hash = 2166136261u;
		while (name && *name) map_hash = (map_hash ^ (uint8_t)*name++) * 16777619u;
	}
	{
		const unsigned pad = hcu_input_bridge_telemetry_latch();
		context[HCU_TW_CONTEXT_FLAGS] = hcu_telemetry_ce_flags() | ((s_telemetry_views & 0xFu) << 8) |
			((pad & 1u) ? 1u : 0u) | ((pad & 2u) ? 1u << 7 : 0u) | ((pad & 4u) ? 1u << 12 : 0u);
	}
	context[HCU_TW_CONTEXT_VITALS] = s_telemetry_vitals;
	context[HCU_TW_CONTEXT_MAP] = map_hash;
	context[HCU_TW_CONTEXT_YAW_MDEG] = s_telemetry_camera[0];
	context[HCU_TW_CONTEXT_PITCH_MDEG] = s_telemetry_camera[1];
	context[HCU_TW_CONTEXT_X_CM] = s_telemetry_camera[2];
	context[HCU_TW_CONTEXT_Y_CM] = s_telemetry_camera[3];
	hcu_telemetry_context(context, HCU_TW_CONTEXT_FIELDS);
	hcu_telemetry_hud_details();
	hcu_telemetry_objpass_details();
	hcu_telemetry_memory_pressure();
	hcu_telemetry_link_details();
	hcu_telemetry_sim_details();
	hcu_telemetry_memory_details();
}
#else
#define hcu_telemetry_note_snapshot(snapshot) ((void)0)
#define hcu_telemetry_frame_details() ((void)0)
#endif
void hcu_c3_render_tick(int tick)
{
#if defined(HALO_PS2_TELEMETRY) && HALO_PS2_TELEMETRY
	{
		const uint32_t service_t0 = timer_cycles();
		hcu_online_service_frame();
		s_telemetry_service_cycles = timer_cycles() - service_t0;
	}
#else
	hcu_online_service_frame();
#endif
	hcu_telemetry_service();
	hcu_debug_render_t0 = timer_cycles();
	hcu_telemetry_frame_begin();
	hcu_render_layout layout;
	bsp_viewport vp;
	camera_t cam;
	const halo_ps2_frame_snapshot *frame_snapshot;
	const text_batch_t *overlay;
	unsigned v;
	#if defined(HALO_PS2_C3_PHASE_PROBE) && HALO_PS2_C3_PHASE_PROBE
	hcu_c3_frame_probe frame_probe = {0};
	uint32_t view_probe_start = 0;
	static uint32_t previous_probe_start;
	uint32_t current_probe_start = timer_cycles();
	uint32_t views_skipped = 0;
	frame_probe.frame_interval_cycles = previous_probe_start ? current_probe_start - previous_probe_start : 0u;
	previous_probe_start = current_probe_start;
	#endif
	/* C3 timing is compile-time gated. COP0 Count
	 * runs at EE_CLOCK_HZ (294.912 MHz), so each cycle is ~3.39 ns; timer_ms()
	 * converts deltas and the unsigned subtraction handles counter wrap. */
#if HCU_C3_TIMING_ENABLED
	u32 c3_tick_t0 = timer_cycles();
	u32 c3_view_t0, c3_view_t1, c3_wait_t0, c3_wait_t1;
	u32 c3_video_wait_t0, c3_video_wait_t1, c3_present_t0, c3_present_t1;
	u32 c3_submit_t0, c3_submit_t1;
#endif
#if HCU_C3_TIMING_LOG_ENABLED || (defined(HALO_PS2_C3_PHASE_PROBE) && HALO_PS2_C3_PHASE_PROBE) || \
	(defined(HALO_PS2_C3_LAG_TRACE) && HALO_PS2_C3_LAG_TRACE)
	hcu_bitmap_dispatch_counters c3_hud_before = s_c3_bitmap_dispatch.counters;
#endif
#if defined(HALO_PS2_C3_PHASE_PROBE) && HALO_PS2_C3_PHASE_PROBE
	hcu_spu_stats c3_spu_before;
	uint32_t c3_load_bytes_before = 0, c3_load_cycles_before = 0;
	memset(&c3_spu_before, 0, sizeof c3_spu_before);
	if (hcu_spu_ready()) hcu_spu_get_stats(&c3_spu_before);
	#if defined(HCU_C3_OBJECTS)
	hcu_render_objects_load_probe(&c3_load_bytes_before, &c3_load_cycles_before);
	#endif
#endif
#if defined(HALO_PS2_C3_PHASE_PROBE) && HALO_PS2_C3_PHASE_PROBE && defined(HCU_C3_OBJECTS)
	hcu_render_objects_residency c3_residency_before = {0};
	hcu_render_objects_counters c3_fx_before = {0};
	hcu_render_objects_residency_stats(&c3_residency_before);
	hcu_render_objects_totals(&c3_fx_before);
#endif
	(void)tick;
#if defined(HALO_PS2_C3_LAG_TRACE) && HALO_PS2_C3_LAG_TRACE
	hcu_map_service_trace_arm();
#endif
#if defined(HCU_C3_OBJECTS) && HCU_C3_OBJECT_PREPARE_CACHE
	if (s_c3_prepare_guard && !hcu_guard_intact(s_c3_prepare_guard, 0xC7u)) {
		printf("HALO_PS2_FAIL prepared-object cache canary corrupted\n");
		s_c3r.active = 0;
		return;
	}
#endif
	/* C3:sound begin */
#if defined(HCU_C3_FRAME_SNAPSHOT)
	hcu_c3_sound_tick();
#endif
	/* C3:sound end */
	if (!s_c3r.active || s_c3r.frames >= (uint32_t)HCU_C3_RENDER_FRAMES) {
		/* No parent frame means no newly consumed batch; preserve a zero-delta
		 * tick record for the capture/pause boundary. */
		hcu_c3_bitmap_print_tick(tick);
		return;
	}
	hcu_views_set_window_count(hcu_c3_view_count());
	if (hcu_render_layout_compute(hcu_c3_view_count(), VIDEO_WIDTH, VIDEO_HEIGHT, &layout) != 0 ||
		hcu_render_frame_begin(&s_c3r.state, hcu_c3_view_count()) != 0 ||
		bsp_render_frame_begin(s_c3r.frames) != 0) {
		if (hcu_c3_fail_print_due(0))
			printf("HALO_PS2_FAIL c3-render frame-begin frame=%u\n", (unsigned)s_c3r.frames);
		s_c3r.active = 0;
		return;
	}
	bsp_render_frame_views(layout.view_count + (layout.clear.w > 0 ? 1u : 0u));
#if defined(HALO_PS2_C3_BITMAP_DEFER_PROBE) && HALO_PS2_C3_BITMAP_DEFER_PROBE
	hcu_bitmap_defer_probe_begin_frame(HCU_BITMAP_DEFER_PROBE_PTR, s_c3r.frames, (uint32_t)tick);
#endif
#if HCU_C3_TIMING_ENABLED
	c3_view_t0 = timer_cycles();
#endif
	/* C3:objects begin */
	frame_snapshot = hcu_c3_objects_frame_begin();
	hcu_telemetry_note_snapshot(frame_snapshot);
	/* C3:objects end */
	/* C3:views begin */
	/* Reuse the snapshot held by the object frame pin. This admits changed
	 * resources before any bank reader is acquired. */
	hcu_c3_views_begin(frame_snapshot);
	/* C3:views end */
	if (layout.clear.w > 0) {
		/* Split screen: black first, so the bar between the windows stays black (CE's thin window border). */
		memset(&vp, 0, sizeof vp);
		vp.x = layout.clear.x; vp.y = layout.clear.y; vp.w = layout.clear.w; vp.h = layout.clear.h;
		vp.clear = 1;
		(void)bsp_render_view(NULL, NULL, &vp);
	}
	for (v = 0; v < layout.view_count; ++v) {
		#if defined(HALO_PS2_C3_PHASE_PROBE) && HALO_PS2_C3_PHASE_PROBE
		view_probe_start = timer_cycles();
		#endif
		memset(&vp, 0, sizeof vp);
		vp.x = layout.views[v].x; vp.y = layout.views[v].y;
		vp.w = layout.views[v].w; vp.h = layout.views[v].h;
		vp.camera_aspect = hcu_output_view_aspect(vp.w, vp.h);
		/* C3:views begin */
		overlay = hcu_c3_views_camera(v, &cam, &vp);
#if defined(HALO_PS2_C3_PHASE_PROBE) && HALO_PS2_C3_PHASE_PROBE
		if (!overlay) views_skipped++;
#endif
		if (!overlay) {
			/* skipped: no last-good camera for an active view (counted, not drawn); before the first spawn the pane is
			 * cleared to black instead, so the frame still has a draw and shows nothing, as retail does */
			if (s_c3v.prespawn_hold[v]) {
				vp.clear = 1;
				(void)bsp_render_view(NULL, NULL, &vp);
			}
			continue;
		}
#if defined(HALO_PS2_C3_MOVEMENT_TRACE) && HALO_PS2_C3_MOVEMENT_TRACE
		/* The parent consumes this camera directly. CE observer/render globals
		 * can be unused in the headless publisher, so trace the actual draw view. */
		if (v == 0u) {
			printf("HALO_PS2_LOCAL c3-render-camera tick=%d frame=%u seq=%u map=%u source=%u "
				"pos=%.5f,%.5f,%.5f facing=%.6f,%.6f hfov=%.6f aspect=%.5f\n",
				tick, (unsigned)s_c3r.frames,
				(unsigned)(s_c3v.snap ? s_c3v.snap->sequence : 0u),
				(unsigned)(s_c3v.snap ? s_c3v.snap->map_generation : 0u),
				(unsigned)s_c3v.source[v], cam.pos[0], cam.pos[1], cam.pos[2],
				cam.yaw, cam.pitch, cam.hfov, cam.aspect);
		}
#endif
		/* C3:views end */
		/* C3:objects begin */
		hcu_c3_objects_view_begin(v, vp.w, vp.h);
		/* C3:objects end */
		/* C3:views begin */
		if (bsp_render_view(&cam, overlay, &vp) != 0) {
			hcu_c3_views_end(0u);
		/* C3:views end */
			if (hcu_c3_fail_print_due(1))
				printf("HALO_PS2_FAIL c3-render view=%u frame=%u\n", v, (unsigned)s_c3r.frames);
			s_c3r.active = 0;
			return;
		}
		/* C3:objects begin */
		hcu_c3_objects_view_end(v);
		#if defined(HALO_PS2_C3_PHASE_PROBE) && HALO_PS2_C3_PHASE_PROBE
		if (v < 4u) frame_probe.view_cycles[v] = timer_cycles() - view_probe_start;
		#endif
		/* C3:objects end */
	}
	/* C3:views begin */
	hcu_c3_views_end(layout.view_count);
	/* C3:views end */
	#if HCU_C3_TIMING_ENABLED
	c3_view_t1 = timer_cycles();
	c3_wait_t0 = timer_cycles();
	#endif
	/* Same order as the viewer's frame: build, wait for the previous kick's GS FINISH, present, kick. */
	bsp_render_wait_gpu();
	#if HCU_C3_TIMING_ENABLED
	c3_wait_t1 = timer_cycles();
	c3_video_wait_t0 = timer_cycles();
	#endif
	hcu_c3_wait_previous_kick();
	#if HCU_C3_TIMING_ENABLED
	c3_video_wait_t1 = timer_cycles();
	c3_present_t0 = timer_cycles();
	#endif
	{
		/* video_present sleeps until the vertical sync: that is idle time, not work. */
		const uint32_t present_begin = timer_cycles();
		hcu_debug_draw_cycles += present_begin - hcu_debug_render_t0;
		video_present(&s_hcu_video);
		s_gov_present_cycles = timer_cycles() - present_begin;
		hcu_debug_present_cycles += s_gov_present_cycles;
		hcu_telemetry_frame(s_c3r.frames, hcu_debug_render_t0, present_begin, s_gov_present_cycles);
	}
	#if HCU_C3_TIMING_ENABLED
	c3_present_t1 = timer_cycles();
	c3_submit_t0 = timer_cycles();
	#endif
	if (bsp_render_frame_end(&s_hcu_video) != 0 || hcu_render_frame_end(&s_c3r.state) != 0) {
		if (hcu_c3_fail_print_due(2))
			printf("HALO_PS2_FAIL c3-render frame-end frame=%u\n", (unsigned)s_c3r.frames);
		s_c3r.active = 0;
		return;
	}
#if defined(HCU_C3_OBJECTS)
	{
		/* The frame-time governor is fed the time the CPU spent on the frame, not the flip interval: at a 30 Hz lock
		 * the interval is 33.3 ms whether the frame took 12 ms or 33, so it could not tell a frame with headroom from
		 * one at its limit. Work is the interval minus the sleep in video_present. */
		static uint32_t lod_prev;
		uint32_t lod_now = timer_cycles();
		float lod_ms = lod_prev ? timer_ms(lod_prev, lod_now) - timer_ms(0, s_gov_present_cycles) : 16.0f;
		lod_prev = lod_now;
		if (lod_ms < 1.0f) lod_ms = 1.0f;
		hcu_render_objects_lod_tick(lod_ms);
	}
#endif
	#if defined(HALO_PS2_C3_PHASE_PROBE) && HALO_PS2_C3_PHASE_PROBE
	{
		bsp_render_phase_timing phase_probe;
		#if defined(HCU_C3_OBJECTS)
		hcu_render_objects_residency residency = {0};
		#endif
		uint32_t probe_end_cycles = timer_cycles();
		bsp_render_phase_timing_get(&phase_probe);
		hcu_c3_phase_probe_publish(&phase_probe);
		#if defined(HCU_C3_OBJECTS)
		hcu_render_objects_residency_stats(&residency);
		#endif
		frame_probe.frame = s_c3r.frames;
		frame_probe.tick = (uint32_t)tick;
		frame_probe.view_count = layout.view_count;
		frame_probe.build_cycles = c3_view_t1 - c3_view_t0;
		frame_probe.gs_wait_cycles = c3_wait_t1 - c3_wait_t0;
		frame_probe.video_wait_cycles = c3_video_wait_t1 - c3_video_wait_t0;
		frame_probe.present_cycles = c3_present_t1 - c3_present_t0;
		frame_probe.submit_cycles = probe_end_cycles - c3_submit_t0;
		frame_probe.total_cycles = probe_end_cycles - c3_tick_t0;
		frame_probe.publication_cycles = s_c3_publication_cycles;
		#if defined(HCU_C3_OBJECTS)
		{
			frame_probe.cache_evictions = residency.evictions - c3_residency_before.evictions;
			frame_probe.cache_pool_refusals = residency.pool_refusals - c3_residency_before.pool_refusals;
			frame_probe.cache_pool_used = residency.pool_used;
			frame_probe.cache_pool_capacity = residency.pool_bytes;
			frame_probe.cache_pool_high_water = residency.pool_used_peak;
		}
		#endif
		frame_probe.bitmap_read_calls = s_c3_bitmap_dispatch.counters.read_calls - c3_hud_before.read_calls;
		frame_probe.bitmap_read_bytes = s_c3_bitmap_dispatch.counters.read_bytes - c3_hud_before.read_bytes;
		frame_probe.bitmap_source_reads = s_c3_bitmap_dispatch.counters.source_reads - c3_hud_before.source_reads;
		frame_probe.bitmap_source_read_bytes = s_c3_bitmap_dispatch.counters.source_bytes - c3_hud_before.source_bytes;
		frame_probe.bitmap_deferred = s_c3_bitmap_dispatch.counters.deferred - c3_hud_before.deferred;
		frame_probe.bitmap_source_cycles = s_c3_bitmap_dispatch.counters.source_cycles - c3_hud_before.source_cycles;
		frame_probe.bitmap_source_read_cycles = s_c3_bitmap_dispatch.counters.read_cycles - c3_hud_before.read_cycles;
		frame_probe.bitmap_cache_hits = s_c3_bitmap_dispatch.counters.hits - c3_hud_before.hits;
		frame_probe.bitmap_cache_misses = s_c3_bitmap_dispatch.counters.misses - c3_hud_before.misses;
		frame_probe.view_visibility_cycles = phase_probe.view_visibility_cycles;
		frame_probe.view_clip_gather_cycles = phase_probe.view_clip_gather_cycles;
		frame_probe.view_material_sort_cycles = phase_probe.view_material_group_sort_cycles;
		frame_probe.view_world_emit_cycles = phase_probe.view_world_emit_cycles;
		frame_probe.view_object_hook_cycles = phase_probe.view_object_hook_cycles;
		frame_probe.view_hud_cycles = phase_probe.hud_emit_cycles + phase_probe.view_inline_hud_cycles;
		frame_probe.view_overlay_cycles = phase_probe.view_overlay_cycles;
		frame_probe.view_other_cycles = phase_probe.view_other_cycles;
		frame_probe.gif_wait_cycles = phase_probe.setup_gif_wait_cycles + phase_probe.upload_gif_wait_cycles;
		frame_probe.vif_submit_cycles = phase_probe.vif_submit_cycles;
		frame_probe.upload_submit_cycles = phase_probe.upload_submit_cycles;
		#if defined(HCU_C3_OBJECTS)
		frame_probe.cache_loads = residency.loads - c3_residency_before.loads;
		frame_probe.cache_pool_misses = residency.pool_refusals - c3_residency_before.pool_refusals;
		frame_probe.cache_loads_refused = (residency.entry_refusals - c3_residency_before.entry_refusals) +
			(residency.pool_refusals - c3_residency_before.pool_refusals) +
			(residency.fence_blocked - c3_residency_before.fence_blocked);
		{
			hcu_render_objects_pool_event event;
			hcu_render_objects_last_pool_event(&event);
			frame_probe.last_pool_event = event.event;
			frame_probe.last_pool_event_resource = event.resource_id;
			frame_probe.last_pool_event_need = event.need_bytes;
			frame_probe.last_pool_event_reclaim = event.reclaimable_bytes;
		}
		#endif
		frame_probe.view_skipped = views_skipped;
		frame_probe.emit_failures = bsp_render_emit_failures();
		frame_probe.scheduler_steps = s_c3_scheduler_steps;
		frame_probe.dropped_delta = s_c3_scheduler_dropped;
		frame_probe.fx_publish_cycles = 0;
		frame_probe.fx_source_calls = 0;
		frame_probe.fx_source_bytes = 0;
		frame_probe.decal_lock_count = 0;
		{
			static uint32_t defer_before;
			uint32_t defer_now = bsp_render_texcache_defer_count();
			frame_probe.tc_defer_count = defer_now - defer_before;
			defer_before = defer_now;
		}
		frame_probe.first_person_model_misses = 0;
		frame_probe.flash_type = 0;
		frame_probe.flash_argb = 0;
		frame_probe.fx_stream_drops = 0;
		frame_probe.chain_overflow = 0;
		{
			hcu_snapshot_bank_stats bank_now;
			hcu_spu_stats spu_now;
			static uint32_t rejects_prev;
			hcu_snapshot_bank_get_stats(&bank_now);
			memset(&spu_now, 0, sizeof spu_now);
			if (hcu_spu_ready()) hcu_spu_get_stats(&spu_now);
			/* Commits happen in publication, outside this tick: delta since the previous ring frame. */
			frame_probe.snapshot_commit_rejects = bank_now.commit_rejects - rejects_prev;
			rejects_prev = bank_now.commit_rejects;
			frame_probe.spu_page_ins = spu_now.page_ins - c3_spu_before.page_ins;
			frame_probe.spu_uploaded_bytes = spu_now.uploaded_bytes - c3_spu_before.uploaded_bytes;
		}
		frame_probe.gov_level = 0;
		frame_probe.gov_pressure = 0;
		frame_probe.obj_load_bytes = 0;
		frame_probe.obj_load_cycles = 0;
#if defined(HCU_C3_OBJECTS)
		{
			uint32_t load_bytes, load_cycles;
			hcu_render_objects_governor(&frame_probe.gov_level, &frame_probe.gov_pressure);
			hcu_render_objects_load_probe(&load_bytes, &load_cycles);
			frame_probe.obj_load_bytes = load_bytes - c3_load_bytes_before;
			frame_probe.obj_load_cycles = load_cycles - c3_load_cycles_before;
		}
#endif
#if defined(HALO_PS2_C3_FRAME_SNAPSHOT)
		{
			extern void halo_ps2_c3_fx_stream_drops(uint32_t out[6]);
			uint32_t drops[6];
			unsigned di;
			memset(drops, 0, sizeof drops);
			halo_ps2_c3_fx_stream_drops(drops);
			for (di = 0; di < 6u; ++di) frame_probe.fx_stream_drops += drops[di];
		}
#endif
		{
			bsp_render_chain_probe chains;
			unsigned ci;
			bsp_render_chain_probe_get(&chains);
			for (ci = 0; ci < 4u; ++ci) frame_probe.chain_overflow += chains.overflow[ci];
		}
#if defined(HCU_C3_OBJECTS)
		{
			hcu_render_objects_counters fx_now;
			hcu_render_objects_totals(&fx_now);
			frame_probe.fx_source_calls = fx_now.fx_source_calls - c3_fx_before.fx_source_calls;
			frame_probe.fx_source_bytes = fx_now.fx_source_read_bytes - c3_fx_before.fx_source_read_bytes;
		}
#endif
		hcu_c3_frame_probe_publish(&frame_probe);
		hcu_telemetry_probe(&frame_probe, (uint32_t)sizeof frame_probe);
	}
	#endif
	hcu_telemetry_frame_details();
	#if HCU_C3_TIMING_ENABLED
	c3_submit_t1 = timer_cycles();
#if defined(HALO_PS2_C3_LAG_TRACE) && HALO_PS2_C3_LAG_TRACE
	{
		static uint32_t win_worst, win_worst_frame;
		uint32_t total_c = c3_submit_t1 - c3_tick_t0;
		float total_ms = timer_ms(c3_tick_t0, c3_submit_t1);
		if (total_c > win_worst) { win_worst = total_c; win_worst_frame = s_c3r.frames; }
		if (total_ms >= 38.0f) {
			bsp_render_phase_timing spike_phases;
			hcu_render_objects_residency spike_res;
			hcu_spu_stats spike_spu;
			const hcu_bitmap_dispatch_counters *hc = &s_c3_bitmap_dispatch.counters;
			bsp_render_phase_timing_get(&spike_phases);
			memset(&spike_res, 0, sizeof spike_res);
			memset(&spike_spu, 0, sizeof spike_spu);
#if defined(HCU_C3_OBJECTS)
			hcu_render_objects_residency_stats(&spike_res);
#endif
			if (hcu_spu_ready()) hcu_spu_get_stats(&spike_spu);
			printf("HALO_PS2_LOCAL pickup-spike frame=%u total-ms=%.2f view-ms=%.2f wait-ms=%.2f present-ms=%.2f kick-ms=%.2f obj-ms=%.2f hud-ms=%.2f upload-ms=%.2f upload-qw=%u hud-reads=%u hud-bytes=%u loads=%u pool=%u/%u page-ins=%u fp0=%u fp1=%u objects=%u\n",
				(unsigned)s_c3r.frames, total_ms,
				timer_ms(c3_view_t0, c3_view_t1), timer_ms(c3_wait_t0, c3_wait_t1),
				timer_ms(c3_present_t0, c3_present_t1), timer_ms(c3_submit_t0, c3_submit_t1),
				timer_ms(0, spike_phases.view_object_hook_cycles),
				timer_ms(0, spike_phases.hud_emit_cycles),
				timer_ms(0, spike_phases.upload_submit_cycles),
				(unsigned)spike_phases.upload_qw,
				(unsigned)(hc->read_calls - c3_hud_before.read_calls),
				(unsigned)(hc->read_bytes - c3_hud_before.read_bytes),
				(unsigned)spike_res.loads, (unsigned)spike_res.pool_used, (unsigned)spike_res.pool_bytes,
				(unsigned)spike_spu.page_ins, (unsigned)s_lag_fp_weapon[0], (unsigned)s_lag_fp_weapon[1],
				(unsigned)(s_c3v.snap ? s_c3v.snap->object_count : 0u));
			printf("HALO_PS2_LOCAL pickup-spike-phases frame=%u vis-ms=%.2f clipgrp-ms=%.2f mat-ms=%.2f sky-ms=%.2f world-ms=%.2f hud-inline-ms=%.2f overlay-ms=%.2f other-ms=%.2f close-ms=%.2f submit-hook-ms=%.2f\n",
				(unsigned)s_c3r.frames, timer_ms(0, spike_phases.view_visibility_cycles),
				timer_ms(0, spike_phases.view_clip_group_cycles), timer_ms(0, spike_phases.view_material_group_sort_cycles),
				timer_ms(0, spike_phases.view_sky_cycles), timer_ms(0, spike_phases.view_world_emit_cycles),
				timer_ms(0, spike_phases.view_inline_hud_cycles), timer_ms(0, spike_phases.view_overlay_cycles),
				timer_ms(0, spike_phases.view_other_cycles), timer_ms(0, spike_phases.close_frame_cycles),
				timer_ms(0, spike_phases.submit_hook_cycles));
		}
		if ((s_c3r.frames % 30u) == 0u) {
			printf("HALO_PS2_LOCAL pickup-window frame=%u worst-ms=%.2f worst-frame=%u fp0=%u\n",
				(unsigned)s_c3r.frames, timer_ms(0, win_worst), (unsigned)win_worst_frame,
				(unsigned)s_lag_fp_weapon[0]);
			win_worst = 0;
		}
	}
#endif
	#endif
	if (!hcu_c3_bitmap_guard_check()) {
		s_c3r.active = 0;
		printf("HALO_PS2_FAIL c3-bitmap frame-guard frame=%u\n", (unsigned)s_c3r.frames);
		return;
	}
	/* C3:objects begin */
	hcu_c3_objects_frame_end();
	/* C3:objects end */
	/* C3:bitmap begin */
	/* Report after BSP emission has consumed the previously sealed CE batch. */
	hcu_c3_bitmap_print_tick(tick);
	/* C3:bitmap end */
	s_c3r.frames++;
	hcu_debug_frames = (unsigned)s_c3r.frames;
	if (s_c3r.frames == 1) hcu_boot_diag_stage(HCU_BOOT_FRAME, 0);
	#if HCU_C3_TIMING_LOG_ENABLED
	if (s_c3r.frames == 1u || (s_c3r.frames % 30u) == 0u) {
		bsp_render_phase_timing phases;
		video_present_timing present_phases;
		const hcu_bitmap_dispatch_counters *hc = &s_c3_bitmap_dispatch.counters;
		bsp_render_phase_timing_get(&phases);
		video_present_timing_get(&present_phases);
		if (s_c3_bitmap_queue && (s_c3r.frames % 90u) == 0u) { /* DIAG reticle */
			const halo_ps2_bitmap_request_queue *dq = s_c3_bitmap_queue;
			uint32_t di;
			printf("HALO_PS2_LOCAL dq frame=%u count=%u unsup=%u mask=%x missing=%u badid=%u full=%u cfail=%u\n",
				(unsigned)s_c3r.frames, (unsigned)dq->count, (unsigned)dq->unsupported_count,
				(unsigned)dq->unsupported_reason_mask, (unsigned)dq->missing_texture_count,
				(unsigned)dq->invalid_identity_count, (unsigned)dq->full_count, (unsigned)dq->consumer_failure_count);
			printf("HALO_PS2_LOCAL dq-disp deferred=%u leases=%u hits=%u masks-deferred=%u first-error=%d mask-reqs=%u\n",
				(unsigned)s_c3_bitmap_dispatch.counters.deferred, (unsigned)s_c3_bitmap_dispatch.lease_count,
				(unsigned)s_c3_bitmap_dispatch.counters.hits, (unsigned)s_c3_bitmap_dispatch.screen_effect_masks_deferred,
				(int)s_c3_bitmap_dispatch.first_error, (unsigned)s_c3_bitmap_dispatch.screen_effect_prepared_count);
			if (dq->count) {
				const halo_ps2_bitmap_request *r0 = &dq->requests[0];
				printf("HALO_PS2_LOCAL dq-v0 %.2f,%.2f,%.4f,%.4f | %.2f,%.2f,%.4f,%.4f | %.2f,%.2f,%.4f,%.4f | %.2f,%.2f,%.4f,%.4f col=%08x\n",
					r0->vertices[0].x, r0->vertices[0].y, r0->vertices[0].u, r0->vertices[0].v,
					r0->vertices[1].x, r0->vertices[1].y, r0->vertices[1].u, r0->vertices[1].v,
					r0->vertices[2].x, r0->vertices[2].y, r0->vertices[2].u, r0->vertices[2].v,
					r0->vertices[3].x, r0->vertices[3].y, r0->vertices[3].u, r0->vertices[3].v,
					(unsigned)r0->vertices[0].color);
			}
			for (di = 0; di < dq->count && di < 40u; ++di)
				printf("HALO_PS2_LOCAL dq-req i=%u tag=%d bm=%u v=%d x=%.1f y=%.1f x2=%.1f y2=%.1f blend=%d\n",
					(unsigned)di, (int)dq->requests[di].bitmap_tag_index, (unsigned)dq->requests[di].bitmap_index,
					(int)dq->requests[di].view_index,
					dq->requests[di].vertices[0].x, dq->requests[di].vertices[0].y,
					dq->requests[di].vertices[2].x, dq->requests[di].vertices[2].y,
					(int)dq->requests[di].framebuffer_blend_function);
		}
		printf("HALO_PS2_LOCAL c3-timing frame=%u render-callback-ms=%.3f view-build-ms=%.3f "
			"bsp-wait-ms=%.3f video-wait-ms=%.3f present-ms=%.3f frame-end-kick-ms=%.3f\n",
			(unsigned)s_c3r.frames, timer_ms(c3_tick_t0, c3_submit_t1),
			timer_ms(c3_view_t0, c3_view_t1), timer_ms(c3_wait_t0, c3_wait_t1),
			timer_ms(c3_video_wait_t0, c3_video_wait_t1), timer_ms(c3_present_t0, c3_present_t1),
			timer_ms(c3_submit_t0, c3_submit_t1));
		printf("HALO_PS2_LOCAL c3-hud-perf frame=%u hits=%u misses=%u source-loads=%u read-calls=%u read-bytes=%u "
			"hash-checks=%u parses=%u read-ms=%.3f hash-ms=%.3f parse-ms=%.3f source-ms=%.3f "
			"source-loads-total=%u read-calls-total=%u first-error=%d\n",
			(unsigned)s_c3r.frames, (unsigned)(hc->hits - c3_hud_before.hits),
			(unsigned)(hc->misses - c3_hud_before.misses),
			(unsigned)(hc->source_reads - c3_hud_before.source_reads),
			(unsigned)(hc->read_calls - c3_hud_before.read_calls),
			(unsigned)(hc->read_bytes - c3_hud_before.read_bytes),
			(unsigned)(hc->hash_checks - c3_hud_before.hash_checks),
			(unsigned)(hc->parses - c3_hud_before.parses),
			timer_ms(0, hc->read_cycles - c3_hud_before.read_cycles),
			timer_ms(0, hc->hash_cycles - c3_hud_before.hash_cycles),
			timer_ms(0, hc->parse_cycles - c3_hud_before.parse_cycles),
			timer_ms(0, hc->source_cycles - c3_hud_before.source_cycles),
			(unsigned)hc->source_reads, (unsigned)hc->read_calls, (int)s_c3_bitmap_dispatch.first_error);
		printf("HALO_PS2_LOCAL c3-submit-perf frame=%u hud-emit-ms=%.3f close-other-ms=%.3f "
			"setup-cpu-ms=%.3f setup-dma-wait-ms=%.3f upload-submit-ms=%.3f upload-dma-wait-ms=%.3f "
			"vif-submit-ms=%.3f submit-hook-ms=%.3f upload-qw=%u\n",
			(unsigned)s_c3r.frames, timer_ms(0, phases.hud_emit_cycles),
			timer_ms(0, phases.close_frame_cycles),
			timer_ms(0, phases.setup_packet_cycles), timer_ms(0, phases.setup_gif_wait_cycles),
			timer_ms(0, phases.upload_submit_cycles), timer_ms(0, phases.upload_gif_wait_cycles),
			timer_ms(0, phases.vif_submit_cycles),
			timer_ms(0, phases.submit_hook_cycles), (unsigned)phases.upload_qw);
		printf("HALO_PS2_LOCAL c3-view-perf frame=%u total-ms=%.3f camera-ms=%.3f visibility-ms=%.3f clip-ms=%.3f "
			"sort-ms=%.3f sky-ms=%.3f world-ms=%.3f objects-fx-ms=%.3f inline-hud-ms=%.3f overlay-ms=%.3f other-ms=%.3f views=%u\n",
			(unsigned)s_c3r.frames, timer_ms(0, phases.view_total_cycles),
			timer_ms(0, phases.view_camera_setup_cycles), timer_ms(0, phases.view_visibility_cycles),
			timer_ms(0, phases.view_clip_gather_group_cycles), timer_ms(0, phases.view_material_group_sort_cycles),
			timer_ms(0, phases.view_sky_cycles), timer_ms(0, phases.view_world_emit_cycles),
			timer_ms(0, phases.view_object_hook_cycles), timer_ms(0, phases.view_inline_hud_cycles),
			timer_ms(0, phases.view_overlay_cycles), timer_ms(0, phases.view_other_cycles), (unsigned)phases.view_count);
		printf("HALO_PS2_LOCAL c3-clip-perf frame=%u gather-ms=%.3f group-ms=%.3f batches-in=%u polys-out=%u vertices-out=%u\n",
			(unsigned)s_c3r.frames, timer_ms(0, phases.view_clip_gather_cycles),
			timer_ms(0, phases.view_clip_group_cycles), (unsigned)phases.clip_batches_in,
			(unsigned)phases.clip_polys_out, (unsigned)phases.clip_vertices_out);
		printf("HALO_PS2_LOCAL c3-present-perf frame=%u vsync-wait-ms=%.3f framebuffer-select-ms=%.3f\n",
			(unsigned)s_c3r.frames, timer_ms(0, present_phases.wait_cycles),
			timer_ms(0, present_phases.select_cycles));
		printf("HALO_PS2_LOCAL c3-publication-perf frame=%u total-ms=%.3f binding-hash-ms=%.3f binding-bytes=%u binding-calls=%u\n",
			(unsigned)s_c3r.frames, timer_ms(0, s_c3_publication_cycles),
			timer_ms(0, (uint32_t)s_c3_binding_cycles), (unsigned)s_c3_binding_bytes, (unsigned)s_c3_binding_calls);
#if defined(HCU_C3_OBJECTS)
		{
			hcu_object_prepare_stats prepared;
			hcu_render_objects_prepare_cache_stats(&prepared);
			printf("HALO_PS2_LOCAL c3-object-prepare frame=%u enabled=%u prepared-total=%u reused-total=%u slots-total=%u fallbacks-total=%u guard=%s\n",
				(unsigned)s_c3r.frames, (unsigned)HCU_C3_OBJECT_PREPARE_CACHE,
				(unsigned)prepared.prepared_objects, (unsigned)prepared.reused_objects,
				(unsigned)prepared.prepared_slots, (unsigned)prepared.cache_fallbacks,
#if HCU_C3_OBJECT_PREPARE_CACHE
				hcu_guard_intact(s_c3_prepare_guard, 0xC7u) ? "ok" : "corrupt"
#else
				"unused"
#endif
				);
		}
#endif
	}
	#endif
	/* C3.11 opt-in preflight immediately follows the selected real kick so the
	 * candidate is examined while its source leases are still held. Mode 2 uses
	 * the midpoint to leave render frames after its rejected preflight. */
	hcu_c3_successor_preflight_at_final_submission();
	/* C3:dma begin */
	hcu_c3_dma_frame(s_c3r.frames);
	/* C3:dma end */
	if (s_c3r.frames == 1u || (s_c3r.frames % 30u) == 0u) {
		hcu_c3_print_frame("periodic");
		/* C3:texfence begin */
		hcu_c3_print_texfence("periodic", s_c3r.frames);
		/* C3:texfence end */
	}
	if (s_c3r.frames == (uint32_t)HCU_C3_RENDER_FRAMES) {
		unsigned i;
		bsp_render_wait_gpu();
		video_wait_gpu();
		/* C3:objects begin */
		if (!hcu_c3_objects_final()) {
			s_c3_render_quiescent = 0;
			printf("HALO_PS2_FAIL c3-render final-object-release frame=%u\n", (unsigned)s_c3r.frames);
		}
		/* C3:objects end */
		hcu_c3_print_frame("final");
		/* C3:texfence begin */
		hcu_c3_print_texfence("final", s_c3r.frames);
		/* C3:texfence end */
		/* Hold the last presented frame on screen so the host can capture it. */
		video_present(&s_hcu_video);
		s_c3_render_producer_paused = 1;
		HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-render-held views=%u frames=%u\n", (unsigned)HCU_C3_RENDER_VIEWS,
			(unsigned)s_c3r.frames);
		for (i = 0; i < (unsigned)HCU_C3_RENDER_HOLD_VSYNCS; ++i) graph_wait_vsync();
	}
}

#if defined(HCU_C3_PERF_CAPTURE_TICK) && HCU_C3_PERF_CAPTURE_TICK > 0
#include <fcntl.h>
#include <unistd.h>
#include "halo_ps2_bitmap_requests.h"
#if defined(HCU_C3_PERF_REPLAY) && HCU_C3_PERF_REPLAY
#define HCU_C3_PERF_REPLAY_ENABLED 1
#else
#define HCU_C3_PERF_REPLAY_ENABLED 0
#endif

static int hcu_c3_perf_write_all(int fd, const void *bytes, size_t length)
{
	const uint8_t *p = (const uint8_t *)bytes;
	size_t at = 0;
	while (at < length) {
		ssize_t wrote = write(fd, p + at, length - at);
		if (wrote <= 0) return 0;
		at += (size_t)wrote;
	}
	return 1;
}

static uint32_t hcu_c3_perf_fnv_bytes(uint32_t hash, const void *bytes, size_t length)
{
	const uint8_t *p = (const uint8_t *)bytes;
	size_t i;
	for (i = 0; i < length; ++i) {
		hash ^= p[i];
		hash *= 16777619u;
	}
	return hash;
}

typedef struct hcu_c3_perf_bitmap_dump_header {
	uint32_t magic, version, frame_index, generation;
	uint16_t count;
	int16_t view_index, player_index;
	uint32_t unsupported_count, missing_texture_count, invalid_identity_count, full_count;
	uint32_t unsupported_reason_mask, consumer_failure_count;
	int32_t queue_status, owner_status;
	uint32_t request_size;
} hcu_c3_perf_bitmap_dump_header;

static int hcu_c3_perf_dump_bitmap_queue(unsigned completed_ticks,
	uint32_t *out_count, uint32_t *out_bytes, uint32_t *out_hash)
{
	halo_ps2_bitmap_request_queue *queue = s_c3_bitmap_queue;
	hcu_c3_perf_bitmap_dump_header header;
	uint32_t i, hash = 2166136261u;
	int fd;
	int ok = 1;
	if (!queue || !hcu_c3_bitmap_frame_owner.bound ||
		!hcu_c3_bitmap_frame_owner.drain_pending ||
		hcu_c3_bitmap_frame_owner.in_frame ||
		queue->generation != hcu_c3_bitmap_frame_owner.generation ||
		queue->frame_index != hcu_c3_bitmap_frame_owner.frame_index ||
		hcu_c3_bitmap_frame_owner.frame_dropped ||
		hcu_c3_bitmap_frame_owner.last_status != HCU_BITMAP_FRAME_OK ||
		queue->open || !queue->closed || queue->readers != 0u ||
		queue->last_consumer_status != 0 || queue->consumer_failure_count != 0u ||
		queue->unsupported_count != 0u || queue->unsupported_reason_mask != 0u ||
		queue->missing_texture_count != 0u || queue->invalid_identity_count != 0u ||
		queue->full_count != 0u || queue->count > HALO_PS2_BITMAP_REQUEST_CAPACITY)
		return 0;
	memset(&header, 0, sizeof header);
	header.magic = 0x48514251u; /* HBQ1 */
	/* The request record is versioned separately because the CE HUD/FX request
	 * ABI can grow while this capture's queue metadata remains stable. */
	header.version = 2u;
	/* Normalize the dynamic frame number in the queue file; the original is
	 * still logged in the phase marker and every live request is checked against it. */
	header.frame_index = 0u;
	header.generation = queue->generation;
	header.count = queue->count;
	header.view_index = queue->view_index;
	header.player_index = queue->player_index;
	header.unsupported_count = queue->unsupported_count;
	header.missing_texture_count = queue->missing_texture_count;
	header.invalid_identity_count = queue->invalid_identity_count;
	header.full_count = queue->full_count;
	header.unsupported_reason_mask = queue->unsupported_reason_mask;
	header.consumer_failure_count = queue->consumer_failure_count;
	header.queue_status = queue->last_consumer_status;
	header.owner_status = hcu_c3_bitmap_frame_owner.last_status;
	header.request_size = (uint32_t)sizeof(halo_ps2_bitmap_request);
	fd = open("host:c3-perf-bitmaps.bin", O_WRONLY | O_CREAT | O_TRUNC, 0600);
	if (fd < 0) return 0;
	ok = hcu_c3_perf_write_all(fd, &header, sizeof header);
	for (i = 0; ok && i < queue->count; ++i) {
		halo_ps2_bitmap_request request = queue->requests[i];
		if (request.frame_index != queue->frame_index ||
			request.generation != queue->generation ||
			request.view_index < 0 || request.view_index >= HALO_PS2_FRAME_MAX_VIEWS ||
			request.player_index < 0) {
			ok = 0;
			break;
		}
		/* Per-render frame numbers are dynamic; zero that field only, keeping
		 * the complete semantic request payload identical in the dump/hash. */
		request.frame_index = 0u;
		hash = hcu_c3_perf_fnv_bytes(hash, &request, sizeof request);
		ok = hcu_c3_perf_write_all(fd, &request, sizeof request);
	}
	if (close(fd) != 0) ok = 0;
	if (!ok) return 0;
	*out_count = queue->count;
	*out_bytes = (uint32_t)queue->count * (uint32_t)sizeof(halo_ps2_bitmap_request);
	*out_hash = hash;
	(void)completed_ticks;
	return 1;
}

#if HCU_C3_PERF_REPLAY_ENABLED
static int hcu_c3_perf_replay_snapshot(unsigned completed_ticks,
	uint32_t *out_map_generation, uint32_t *out_sequence,
	uint32_t *out_frame_index, uint32_t *out_bytes)
{
	hcu_snapshot_reader live_reader = {0};
	const halo_ps2_frame_snapshot *live;
	halo_ps2_frame_snapshot *replay = NULL;
	uint32_t live_frame, live_generation;
	unsigned i;
	int fd = -1, ok = 0;
	uint8_t extra;
	size_t at = 0;
	ssize_t got;
	if (!out_map_generation || !out_sequence || !out_frame_index || !out_bytes)
		return 0;
	live = hcu_snapshot_bank_begin_read(&live_reader);
	if (!live) goto done;
	live_frame = live->frame_index;
	live_generation = live->map_generation;
	replay = hcu_snapshot_bank_begin_write();
	if (!replay) goto done;
	fd = open("host:c3-perf-reference.bin", O_RDONLY);
	if (fd < 0) goto done;
	while (at < sizeof *replay) {
		got = read(fd, (uint8_t *)replay + at, sizeof *replay - at);
		if (got <= 0) goto done;
		at += (size_t)got;
	}
	got = read(fd, &extra, 1u);
	if (got != 0) goto done;
	if (close(fd) != 0) {
		fd = -1;
		goto done;
	}
	fd = -1;
	/* Validate against the live same-frame publication before commit can stamp
	 * its top-level generation. Resource identities may never be relabeled. */
	if (replay->version != HALO_PS2_FRAME_SNAPSHOT_VERSION ||
		replay->map_generation != live_generation ||
		replay->resource_count > HALO_PS2_FRAME_MAX_RESOURCES ||
		replay->resource_count != live->resource_count)
		goto done;
	for (i = 0; i < replay->resource_count; ++i)
		if (replay->resources[i].id != live->resources[i].id ||
			replay->resources[i].generation != live->resources[i].generation ||
			replay->resources[i].generation != live_generation)
			goto done;
	replay->frame_index = live_frame;
	if (hcu_snapshot_bank_commit(replay) != 0) {
		replay = NULL; /* commit releases the failed writer */
		goto done;
	}
	replay = NULL;
	{
		const halo_ps2_frame_snapshot *published = hcu_snapshot_bank_latest();
		if (!published || published->map_generation != live_generation ||
			published->frame_index != live_frame)
			goto done;
		*out_map_generation = published->map_generation;
		*out_sequence = published->sequence;
		*out_frame_index = published->frame_index;
		*out_bytes = (uint32_t)at;
	}
	ok = 1;
done:
	if (fd >= 0) close(fd);
	if (replay) hcu_snapshot_bank_abandon(replay);
	hcu_snapshot_bank_end_read(&live_reader);
	(void)completed_ticks;
	return ok;
}
#endif /* HCU_C3_PERF_REPLAY_ENABLED */

/* A/B-only hold at one logical tick. Direct descriptor I/O avoids stdio heap
 * buffers; the immutable pointer-free bank remains pinned through the dump. */
void hcu_c3_perf_capture(unsigned completed_ticks, unsigned before_render)
{
	hcu_snapshot_reader reader = {0};
	const halo_ps2_frame_snapshot *snapshot;
	bsp_render_chain_probe chains;
	bsp_render_source_counters sources;
	hcu_snapshot_bank_stats banks;
	unsigned overflow = 0, early = 0, i;
	int fd;
	size_t at = 0;
	uint32_t queue_count = 0, queue_bytes = 0, queue_hash = 0;
	uint32_t map_generation = 0, sequence = 0, frame_index = 0, replay_bytes = 0;
	if (before_render) {
		if (completed_ticks != HCU_C3_PERF_CAPTURE_TICK) return;
		if (!hcu_c3_perf_dump_bitmap_queue(completed_ticks,
			&queue_count, &queue_bytes, &queue_hash)) {
			printf("HALO_PS2_FAIL c3-ab-replay bitmap-queue-invalid tick=%u\n", completed_ticks);
			return;
		}
#if HCU_C3_PERF_REPLAY_ENABLED
		if (!hcu_c3_perf_replay_snapshot(completed_ticks,
			&map_generation, &sequence, &frame_index, &replay_bytes)) {
			printf("HALO_PS2_FAIL c3-ab-replay snapshot-load-or-commit tick=%u\n", completed_ticks);
			return;
		}
#else
		{
			const halo_ps2_frame_snapshot *latest = hcu_snapshot_bank_latest();
			if (!latest) {
				printf("HALO_PS2_FAIL c3-ab-replay baseline-no-snapshot tick=%u\n", completed_ticks);
				return;
			}
			map_generation = latest->map_generation;
			sequence = latest->sequence;
			frame_index = latest->frame_index;
		}
#endif
		printf("HALO_PS2_LOCAL c3-ab-replay phase=prepare mode=%s tick=%u bytes=%u map-gen=%u seq=%u frame=%u "
   "bitmap-count=%u bitmap-generation=%u bitmap-frame=%u bitmap-bytes=%u bitmap-hash=%08x "
   "bitmap-status=%d owner-status=%d frame-dropped=%u last-drop-cause=%u drain-pending=%u\n",
#if HCU_C3_PERF_REPLAY_ENABLED
   "replay",
#else
   "baseline",
#endif
		completed_ticks,
#if HCU_C3_PERF_REPLAY_ENABLED
		replay_bytes,
#else
		0u,
#endif
		map_generation, sequence, frame_index,
		queue_count, (unsigned)s_c3_bitmap_queue->generation,
		(unsigned)s_c3_bitmap_queue->frame_index, queue_bytes, queue_hash,
		(int)s_c3_bitmap_queue->last_consumer_status,
   (int)hcu_c3_bitmap_frame_owner.last_status,
   (unsigned)hcu_c3_bitmap_frame_owner.frame_dropped,
   (unsigned)(hcu_c3_bitmap_frame_owner.frame_dropped ?
    hcu_c3_bitmap_frame_owner.last_drop_cause : 0u),
   (unsigned)hcu_c3_bitmap_frame_owner.drain_pending);
		return;
	}
	if (before_render || completed_ticks != HCU_C3_PERF_CAPTURE_TICK) return;
	bsp_render_wait_gpu();
	video_wait_gpu();
	video_present(&s_hcu_video);
 snapshot = hcu_snapshot_bank_begin_read(&reader);
 if (!snapshot) { printf("HALO_PS2_FAIL c3-ab no-snapshot\n"); return; }
 fd = open("host:c3-perf-snapshot.bin", O_WRONLY | O_CREAT | O_TRUNC, 0600);
 if (fd >= 0) {
  while (at < sizeof(*snapshot)) {
   ssize_t wrote = write(fd, (const uint8_t *)snapshot + at, sizeof(*snapshot) - at);
   if (wrote <= 0) break;
   at += (size_t)wrote;
  }
  close(fd);
 }
 bsp_render_chain_probe_get(&chains);
 bsp_render_source_get(&sources);
 hcu_snapshot_bank_get_stats(&banks);
 for (i = 0; i < 4; ++i) overflow += chains.overflow[i];
 for (i = 0; i < BSP_SRC_KINDS; ++i) early += sources.before_fence[i];
 printf("HALO_PS2_LOCAL c3-ab-held tick=%u renders=%u objects=%u refs=%u palettes=%u snapshot-bytes=%u "
  "overflow=%u idle-violations=%u emit-failures=%u early-releases=%u commit-rejects=%u write-refusals=%u\n",
  completed_ticks, (unsigned)s_c3r.frames, (unsigned)snapshot->object_count,
  (unsigned)snapshot->view_ref_count, (unsigned)snapshot->palette_count, (unsigned)at,
  overflow, (unsigned)bsp_render_idle_violations(), (unsigned)bsp_render_emit_failures(), early,
  (unsigned)banks.commit_rejects, (unsigned)banks.write_refusals);
 hcu_snapshot_bank_end_read(&reader);
 if (at != sizeof(*snapshot)) { printf("HALO_PS2_FAIL c3-ab snapshot-dump\n"); return; }
 for (i = 0; i < 6000; ++i) graph_wait_vsync();
}
#endif

/* The fixed-tick scheduler calls this after every simulation step. Its
 * counters are cumulative; timing output stays out of the CE update path. */
#if defined(HCU_C3_RENDER_BUILT)
void hcu_c3_scheduler_progress(unsigned completed_ticks, unsigned game_ticks,
	unsigned dropped_ticks)
{
	s_c3_scheduler_steps = completed_ticks;
	s_c3_scheduler_dropped = dropped_ticks;
#if HCU_C3_TIMING_ENABLED
	static unsigned last_completed_ticks;
	static unsigned last_game_ticks;
	static unsigned last_dropped_ticks;
	static unsigned interval_completed_ticks;
	static unsigned interval_game_ticks;
	static unsigned interval_dropped_ticks;
	static unsigned last_render_frames;
	static unsigned interval_render_frames;
	static float interval_wall_ms;
	static u32 last_cycles;
	static int initialized;
	u32 now = timer_cycles();

	if (!initialized || completed_ticks <= last_completed_ticks ||
		game_ticks < last_game_ticks || dropped_ticks < last_dropped_ticks) {
		last_cycles = now;
		last_completed_ticks = completed_ticks;
		last_game_ticks = game_ticks;
		last_dropped_ticks = dropped_ticks;
		last_render_frames = s_c3r.frames;
		interval_completed_ticks = 0;
		interval_game_ticks = 0;
		interval_dropped_ticks = 0;
		interval_render_frames = 0;
		interval_wall_ms = 0.0f;
		initialized = 1;
		return;
	}
	if (s_c3r.frames < last_render_frames) {
		/* A new render generation can restart its frame index independently
		 * from the scheduler totals. Rebaseline so the delta stays meaningful. */
		last_cycles = now;
		last_completed_ticks = completed_ticks;
		last_game_ticks = game_ticks;
		last_dropped_ticks = dropped_ticks;
		last_render_frames = s_c3r.frames;
		interval_completed_ticks = 0;
		interval_game_ticks = 0;
		interval_dropped_ticks = 0;
		interval_render_frames = 0;
		interval_wall_ms = 0.0f;
		return;
	}
	/* Unsigned subtraction handles the COP0 counter wrap; sampling every sim
	 * step keeps each delta far below its ~14.5 second wrap period. */
#if defined(HALO_PS2_C3_LAG_TRACE) && HALO_PS2_C3_LAG_TRACE
	{
		float step_ms = timer_ms(last_cycles, now);
		if (step_ms >= 38.0f)
			printf("HALO_PS2_LOCAL lag-tick ms=%.2f completed=%u game=%u renders=%u\n",
				step_ms, completed_ticks, game_ticks, (unsigned)s_c3r.frames);
	}
#endif
	interval_wall_ms += timer_ms(last_cycles, now);
	last_cycles = now;
	interval_completed_ticks += completed_ticks - last_completed_ticks;
	interval_game_ticks += game_ticks - last_game_ticks;
	interval_dropped_ticks += dropped_ticks - last_dropped_ticks;
	interval_render_frames += s_c3r.frames - last_render_frames;
	last_completed_ticks = completed_ticks;
	last_game_ticks = game_ticks;
	last_dropped_ticks = dropped_ticks;
	last_render_frames = s_c3r.frames;
	if (interval_completed_ticks >= 30u) {
		extern long effects_cosmetic_level(void); /* port: cosmetic governor, effects.c */
		float wall_ms = interval_wall_ms;
		float sim_hz = wall_ms > 0.0f ? (float)interval_completed_ticks * 1000.0f / wall_ms : 0.0f;
		float game_hz = wall_ms > 0.0f ? (float)interval_game_ticks * 1000.0f / wall_ms : 0.0f;
		printf("HALO_PS2_LOCAL c3-scheduler-progress completed=%u game-total=%u sim-ticks=%u game-ticks=%u renders=%u renders-total=%u dropped-ticks=%u dropped-total=%u ee-ms=%.1f sim-hz=%.2f game-hz=%.2f gov=%ld\n",
			completed_ticks, game_ticks, interval_completed_ticks, interval_game_ticks, interval_render_frames,
			(unsigned)s_c3r.frames, interval_dropped_ticks, dropped_ticks,
			wall_ms, sim_hz, game_hz, effects_cosmetic_level());
		interval_completed_ticks = 0;
		interval_game_ticks = 0;
		interval_dropped_ticks = 0;
		interval_render_frames = 0;
		interval_wall_ms = 0.0f;
	}
#else
	(void)completed_ticks;
	(void)game_ticks;
	(void)dropped_ticks;
#endif
}
#endif /* HCU_C3_RENDER_BUILT */

/* Order: drain GS/DMA, stop the renderer reading the world, unbind the world reader, clear the media. The
 * CE dispose and owner release that follow wait on the reader table. */
void hcu_c3_render_map_release(void)
{
	bsp_render_frame_counters fc;
	int world_rc = -99;
	uint32_t readers_before, readers_after;
	if (!s_c3r.media.loaded && !s_c3r.world.bound) {
		/* No BSP media is installed, but bitmap work can still have used the
		 * parent frame hooks. Retire the DMA/fence boundary before detaching them. */
		bsp_render_wait_gpu();
		dma_wait_fast();
		if (!hcu_renderer_drained(NULL)) {
			s_c3_bitmap_detach_ok = 0;
			s_c3_render_quiescent = 0;
			HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-render-teardown order=already-empty result=blocked readers=%u\n",
				(unsigned)hcu_map_service_reader_count(&s_map_service));
			return;
		}
		if (!hcu_c3_objects_final()) {
			s_c3_bitmap_detach_ok = 0;
			s_c3_render_quiescent = 0;
			HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-render-teardown order=already-empty object-release=blocked\n");
			return;
		}
		if (!hcu_c3_bitmap_frame_detach()) {
			s_c3_bitmap_detach_ok = 0;
			s_c3_render_quiescent = 0;
			HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-render-teardown order=already-empty frame-detach=blocked\n");
			return;
		}
		s_c3_bitmap_detach_ok = 1;
		s_c3r.active = 0;
		s_c3_render_quiescent = hcu_map_service_reader_count(&s_map_service) == 0;
		HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-render-teardown order=already-empty dma-wait=1 readers=%u quiescent=%d\n",
			(unsigned)hcu_map_service_reader_count(&s_map_service), s_c3_render_quiescent);
		return;
	}
	/* No video_wait_gpu() here: graph_wait_vsync() (the hold and presents) clears the GS FINISH flag, so
	 * waiting for it would spin forever. bsp_render_wait_gpu() is bounded and its observations stick. */
	bsp_render_wait_gpu();
	dma_wait_fast();
	if (!hcu_renderer_drained(NULL)) {
		s_c3_bitmap_detach_ok = 0;
		s_c3_render_quiescent = 0;
		HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-render-teardown order=drain result=blocked readers=%u kick-seq=%u fence=%d\n",
			(unsigned)hcu_map_service_reader_count(&s_map_service),
			(unsigned)bsp_render_kick_seq(),
			(int)bsp_render_fence_observed(bsp_render_kick_seq()));
		return;
	}
	hcu_c3_prime_finish();   /* the hold's vsyncs consumed the last FINISH; clear_world waits for one */
	/* Drop the snapshot/model source only after the combined VIF/GS drain and
	 * before detaching bitmap ownership; a refused pin release leaves the old
	 * renderer's frame hooks intact. */
	if (!hcu_c3_objects_final()) {
		s_c3_bitmap_detach_ok = 0;
		s_c3_render_quiescent = 0;
		HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-render-teardown order=object-release result=blocked readers=%u\n",
			(unsigned)hcu_map_service_reader_count(&s_map_service));
		return;
	}
	if (!hcu_c3_bitmap_frame_detach()) {
		s_c3_bitmap_detach_ok = 0;
		s_c3_render_quiescent = 0;
		HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-render-teardown order=frame-detach result=blocked readers=%u\n",
			(unsigned)hcu_map_service_reader_count(&s_map_service));
		return;
	}
	s_c3_bitmap_detach_ok = 1;
	bsp_render_clear_world();
	readers_before = hcu_map_service_reader_count(&s_map_service);
	if (s_c3r.world.bound)
		world_rc = hcu_render_world_unbind(&s_c3r.world, &s_map_service);
	readers_after = hcu_map_service_reader_count(&s_map_service);
	hcu_render_media_clear(&s_c3r.media);
	s_c3r.active = 0;
	s_c3_render_quiescent = (world_rc == 0 || world_rc == -99) && readers_after == 0;
	bsp_render_frame_counters_get(&fc);
	HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-render-teardown order=drain,frame-detach,clear-world,unbind-reader,media-clear world-unbind=%d "
		"readers-before=%u readers-after=%u frames=%u overflow=%u media-loaded=%d\n",
		world_rc, (unsigned)readers_before, (unsigned)readers_after, (unsigned)fc.frames_total,
		(unsigned)fc.overflow_total, s_c3r.media.loaded);
}
#endif
/* C3:render end */

/* The map service calls this after the candidate is fully validated and before
 * CE disposes its live scenario. A false result vetoes CE teardown. */
static int hcu_renderer_quiesce(void *ctx)
{
	int ok;
	(void)ctx;
#ifdef HCU_C3_RENDER_BUILT
	hcu_c3_replacement_boundary("before-drain");
	hcu_c3_render_map_release();
	ok = s_c3_render_quiescent &&
		s_c3_bitmap_detach_ok &&
		hcu_map_service_reader_count(&s_map_service) == 0 &&
		hcu_renderer_drained(NULL) && !halo_ps2_bitmap_frame_is_active() &&
		hcu_bitmap_renderer_attachment_count() == 0;
	hcu_c3_replacement_boundary(ok ? "after-drain" : "after-drain-blocked");
#elif defined(HALO_HCU_HEADLESS_RUNTIME_GUEST)
	ok = hcu_renderer_never_started(NULL) &&
		hcu_map_service_reader_count(&s_map_service) == 0;
#else
	ok = hcu_renderer_drained(NULL) &&
		hcu_map_service_reader_count(&s_map_service) == 0;
#endif
#ifdef HCU_C3_RENDER_BUILT
	{
		uint32_t kick = bsp_render_kick_seq();
		int fence = kick == 0u ? 1 : bsp_render_fence_observed(kick);
		HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-render-quiesce result=%d readers=%u kick-seq=%u fence=%d "
			"frame-active=%d bitmap-attachments=%u\n", ok,
			(unsigned)hcu_map_service_reader_count(&s_map_service), (unsigned)kick,
			fence, (int)halo_ps2_bitmap_frame_is_active(),
			(unsigned)hcu_bitmap_renderer_attachment_count());
	}
#endif
	return ok;
}

/* C3:snapshot begin */
#if defined(HCU_C3_FRAME_SNAPSHOT)
/* Per-tick report of the CE frame snapshot the guest publishes through
 * main_game_render -> render_frame (submodules/halo-ce-universal port/ps2
 * ps2_c3_publish_frame_snapshot). Each map load starts a new map generation. */
static uint32_t s_c3s_map_generation;
#if HCU_C3_TELEMETRY_ENABLED
static uint32_t s_c3s_ticks;
#endif

void hcu_c3_snapshot_map_loaded(const char *map_name)
{
	(void)map_name;
	s_c3s_map_generation++;
#if HCU_C3_TELEMETRY_ENABLED
	s_c3s_ticks = 0;
#endif
	hcu_snapshot_bank_set_map_generation(s_c3s_map_generation);
#ifdef HCU_C3_RENDER_BUILT
	/* Lock view acceptance to the new generation before any frame can run. The
	 * previous map's latest bank remains readable as bytes, but is refused until
	 * CE publishes the first snapshot for this map. */
	memset(&s_c3v.stats, 0, sizeof(s_c3v.stats));
	s_c3v.stats.have_generation = 1;
	s_c3v.stats.generation = s_c3s_map_generation;
#endif
}

void hcu_c3_snapshot_tick(int tick)
{
#if HCU_C3_TELEMETRY_ENABLED
	hcu_snapshot_reader reader;
	const halo_ps2_frame_snapshot *s;
	hcu_snapshot_bank_stats st;
	unsigned biped = 0, weapon = 0, vehicle = 0, other = 0, active = 0, i;
	unsigned palette = 0, attachments = 0, resources = 0, views = 0, object_count = 0;
	unsigned sequence = 0, view_refs = 0;
	unsigned effects = 0, decals = 0, fx_dropped = 0;
	int slot;

	(void)tick;
	s_c3s_ticks++;
	if (s_c3s_ticks % 30u)
		return;
	reader.slot = -1;
	reader.snapshot = NULL;
	s = hcu_snapshot_bank_begin_read(&reader);
	if (!s) {
		hcu_snapshot_bank_get_stats(&st);
		HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-snapshot frame=%u map-gen=%u views=0 objects=0 published=0 "
			"effects=0 decals=0 fx-dropped=0 "
			"refused-writes=%u commit-rejects=%u particle-lifetime-rejects=%u\n", (unsigned)s_c3s_ticks,
			(unsigned)s_c3s_map_generation, (unsigned)st.write_refusals, (unsigned)st.commit_rejects,
			(unsigned)st.particle_lifetime_rejects);
		return;
	}
	for (i = 0; i < s->object_count; ++i) {
		switch (s->objects[i].type) {
		case 0: biped++; break;      /* _object_type_biped */
		case 1: vehicle++; break;    /* _object_type_vehicle */
		case 2: weapon++; break;     /* _object_type_weapon */
		default: other++; break;
		}
	}
	for (i = 0; i < s->view_count; ++i)
		if (s->views[i].flags & HALO_PS2_FRAME_VIEW_ACTIVE)
			active++;
	views = s->view_count;
	object_count = s->object_count;
	palette = s->palette_count;
	attachments = s->attachment_count;
	resources = s->resource_count;
	view_refs = s->view_ref_count;
	effects = s->effect_count;
	decals = s->decal_count;
	fx_dropped = s->fx_dropped;
	sequence = s->sequence;
	slot = hcu_snapshot_bank_published_slot();
	hcu_snapshot_bank_get_stats(&st);   /* pins are read while this reader holds one */
	hcu_snapshot_bank_end_read(&reader);
	HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-snapshot frame=%u map-gen=%u seq=%u views=%u active-views=%u "
		"objects=%u biped=%u weapon=%u vehicle=%u other=%u palette=%u attachments=%u "
		"effects=%u decals=%u fx-dropped=%u "
		"resources=%u view-refs=%u dedupe-hits=%u bank-slot=%d reader-pins=%u pins-taken=%u "
		"refused-writes=%u commit-rejects=%u particle-lifetime-rejects=%u commits=%u\n",
		(unsigned)s_c3s_ticks, (unsigned)s->map_generation, sequence, views, active,
		object_count, biped, weapon, vehicle, other, palette, attachments,
		effects, decals, fx_dropped, resources, view_refs,
		(unsigned)st.object_dedupe_hits, slot, (unsigned)st.read_pins_active,
		(unsigned)st.read_pins_taken, (unsigned)st.write_refusals, (unsigned)st.commit_rejects,
		(unsigned)st.particle_lifetime_rejects, (unsigned)st.commits);
#else
	(void)tick;
#endif
}
#endif
/* C3:snapshot end */

static int hcu_guard_intact(const uint8_t *guard, uint8_t pattern)
{
	size_t i;
	if (!guard) return 0;
	for (i = 0; i < MEM_LAYOUT_V2_GUARD_BYTES; ++i)
		if (guard[i] != pattern) return 0;
	return 1;
}

static int report_and_validate_regions(const mem_layout_v2_t *layout,
	uintptr_t boot_start, size_t boot_bytes)
{
	uintptr_t starts[MEM_LAYOUT_V2_REGION_COUNT];
	uintptr_t ends[MEM_LAYOUT_V2_REGION_COUNT];
	uintptr_t boot_end;
	int i, j;

	if (boot_bytes > UINTPTR_MAX - boot_start)
		return -1;
	boot_end = boot_start + boot_bytes;
	for (i = 0; i < MEM_LAYOUT_V2_REGION_COUNT; i++) {
		const arena_t *region = &layout->regions[i];
		uintptr_t base = ee_physical_address(region->base);

		if (!region->base || region->cap == 0 || region->used > region->cap ||
			region->high > region->cap || region->cap > UINTPTR_MAX - base)
			return -1;
		starts[i] = base;
		ends[i] = base + region->cap;
		if (starts[i] < boot_start || ends[i] > boot_end ||
			ends[i] > HCU_RESERVE_START)
			return -1;
		for (j = 0; j < i; j++) {
			if (starts[i] < ends[j] && starts[j] < ends[i])
				return -1;
		}
		printf("HALO_PS2_LOCAL arena name=%s base=0x%x cap=%u used=%u high=%u "
			"alloc_failures=%u resets=%u releases=%u invalid_releases=%u\n",
			s_region_names[i], (unsigned)starts[i], (unsigned)region->cap,
			(unsigned)region->used, (unsigned)region->high,
			(unsigned)region->failed_allocations,
			(unsigned)region->reset_count,
			(unsigned)region->release_count,
			(unsigned)region->invalid_releases);
	}
	return 0;
}

#ifdef HALO_PS2_STEP8_MP_CAPACITY_DIAGNOSTIC
/* Stock MP corpus candidate: the max aligned CTAG and Sidewinder BSP spans
 * need 6,470,832 bytes. Borrow 179,376 bytes from texture_cache; total owner
 * storage is unchanged and the end canary remains in the original regions. */
static int hcu_step8_mp_candidate_recarve(mem_layout_v2_t *layout)
{
	arena_t *bsp = mem_layout_v2_get(layout, MEM_LAYOUT_V2_CURRENT_BSP);
	arena_t *texture = mem_layout_v2_get(layout, MEM_LAYOUT_V2_TEXTURE_CACHE);
	const size_t map_bytes = 6470832u;
	/* Budget v15 texture_cache is 8380416; the candidate still borrows 179376 from it. */
	const size_t texture_bytes = 8201040u;
	uint8_t *combined_end;
	if (!bsp || !texture || !bsp->base || !texture->base ||
		bsp->cap != 6291456u || texture->cap != 8380416u ||
		((uintptr_t)bsp->base & 15u) ||
		texture->base != layout->guards[2] + MEM_LAYOUT_V2_GUARD_BYTES ||
		map_bytes + texture_bytes != 14671872u)
		return -1;
	combined_end = bsp->base + map_bytes + texture_bytes;
	if (combined_end > texture->base + texture->cap - MEM_LAYOUT_V2_GUARD_BYTES ||
		((uintptr_t)(bsp->base + map_bytes) & 15u))
		return -1;
	bsp->cap = map_bytes;
	texture->base = bsp->base + map_bytes;
	texture->cap = texture_bytes;
	/* The original post-BSP canary sat inside the candidate BSP span. Move it
	 * to the candidate combined owner's end and retain the old pointers for
	 * other guarded regions. Duplicate pointer checks are intentional. */
	layout->guards[2] = combined_end;
	layout->guards[3] = combined_end;
	memset(combined_end, layout->guard_pattern, MEM_LAYOUT_V2_GUARD_BYTES);
	printf("HALO_PS2_LOCAL step8-mp-candidate-layout tag=4477120 bsp=1993712 map=6470832 texture=4014928 total=10485760 base=0x%x texture-base=0x%x end=0x%x\n",
		(unsigned)ee_physical_address(bsp->base),
		(unsigned)ee_physical_address(texture->base),
		(unsigned)ee_physical_address(combined_end));
	return 0;
}

int halo_ps2_step8_mp_candidate_guards_intact(void)
{
	return s_step8_candidate_layout &&
		mem_layout_v2_guards_intact(s_step8_candidate_layout);
}
#endif

static int report_kernel_stack(void)
{
	ee_thread_status_t status;
	int thread_id = GetThreadId();
	uintptr_t stack_start, stack_end;
	if (thread_id < 0 || ReferThreadStatus(thread_id, &status) <= 0 ||
		!status.stack || status.stack_size <= 0)
		return -1;
	stack_start = ee_physical_address(status.stack);
	if ((uintptr_t)status.stack_size > UINTPTR_MAX - stack_start)
		return -1;
	stack_end = stack_start + (uintptr_t)status.stack_size;
	/* The reserve is [HCU_RESERVE_START, 0x01f80000); the top 512 KiB
	 * plus low 1 MiB are the 1.5 MiB kernel/system reservation. */
	if (stack_start < HCU_RESERVE_END || stack_end > 0x02000000u)
		return -1;
	printf("HALO_PS2_LOCAL kernel-stack base=0x%x size=%u end=0x%x\n",
		(unsigned)stack_start, (unsigned)status.stack_size,
		(unsigned)stack_end);
	printf("HALO_PS2_LOCAL kernel-reservation low=0x0 low_bytes=1048576 "
		"high=0x1f80000 high_bytes=524288 reserve=0x%x "
		"reserve_bytes=%u\n", (unsigned)HCU_RESERVE_START,
		(unsigned)HCU_RESERVE_BYTES);
	return 0;
}

#if defined(HALO_HCU_HEADLESS_RUNTIME_GUEST)
/* port: LoadExecPS2 argv is [elf, scenario, gametype, score, players,
 * widescreen, V-rules, render-profile, fov]. Older launches omit render-profile and fov. */
extern void halo_ps2_render_set_fov_degrees(float degrees);
static unsigned s_hcu_fov_degrees = 90u;

static void hcu_chain_capture_args(int argc, char **argv)
{
	int i, j;
	char *end;
	unsigned long game, score, render_profile = VIDEO_PROFILE_HIGH_DETAIL;
	long players, widescreen = 1;

	hcu_chain_launch_present = 0;
	hcu_chain_rules_present = 0;
	hcu_chain_players_count = 0;
	s_chain_scenario[0] = '\0';
	if (argc < 5 || !argv)
		return;
	for (i = 1; i + 3 < argc; ++i) {
		if (!argv[i] || !argv[i + 1] || !argv[i + 2] || !argv[i + 3] ||
			strncmp(argv[i], "levels", 6) != 0)
			continue;
		game = strtoul(argv[i + 1], &end, 10);
		if (end == argv[i + 1] || *end != '\0')
			continue;
		score = strtoul(argv[i + 2], &end, 10);
		if (end == argv[i + 2] || *end != '\0')
			continue;
		players = strtol(argv[i + 3], &end, 10);
		if (end == argv[i + 3] || *end != '\0')
			continue;
		if (i + 4 < argc && argv[i + 4]) {
			unsigned long parsed = strtoul(argv[i + 4], &end, 10);
			if (end != argv[i + 4] && *end == '\0') widescreen = parsed != 0;
		}
		for (j = i + 4; j < argc; ++j) {
			if (!argv[j]) continue;
			if (j == i + 6) {
				unsigned long parsed_profile = strtoul(argv[j], &end, 10);
				if (end != argv[j] && *end == '\0' && parsed_profile < VIDEO_PROFILE_COUNT)
					render_profile = parsed_profile;
			}
			if (j == i + 7) {
				unsigned long parsed_fov = strtoul(argv[j], &end, 10);
				if (end != argv[j] && *end == '\0' && parsed_fov >= 60ul && parsed_fov <= 120ul)
					s_hcu_fov_degrees = (unsigned)parsed_fov;
			}
			if (j == i + 8) {
				unsigned long parsed_online = strtoul(argv[j], &end, 10);
				if (end != argv[j] && *end == '\0')
					hcu_chain_online = parsed_online != 0;
			}
			if (j == i + 9 && argv[j][0]) {
				strncpy(hcu_chain_link_host, argv[j], sizeof hcu_chain_link_host - 1);
				hcu_chain_link_host[sizeof hcu_chain_link_host - 1] = '\0';
			}
			if (j == i + 10) {
				unsigned long parsed_port = strtoul(argv[j], &end, 10);
				if (end != argv[j] && *end == '\0' && parsed_port <= 65535ul)
					hcu_chain_link_port = (unsigned)parsed_port;
			}
			if (argv[j][0] == 'T' && argv[j][1]) {
				hcu_link_set_resume(argv[j] + 1);
				continue;
			}
			if (hcu_chain_rules_parse(argv[j], hcu_chain_rules)) {
				hcu_chain_rules_present = 1;
				continue;
			}
			if (argv[j][0] == 'P') {
				unsigned parsed_players = hcu_chain_players_parse(argv[j], hcu_chain_players_cfg);
				if (parsed_players)
					hcu_chain_players_count = parsed_players;
				continue;
			}
		}
		strncpy(s_chain_scenario, argv[i], sizeof(s_chain_scenario) - 1);
		s_chain_scenario[sizeof(s_chain_scenario) - 1] = '\0';
		hcu_chain_game_type = (unsigned)game;
		hcu_chain_score = (unsigned)score;
		hcu_chain_players = (short)players;
		s_hcu_widescreen = widescreen != 0;
		s_hcu_render_profile = (unsigned)render_profile;
		halo_ps2_render_set_fov_degrees((float)s_hcu_fov_degrees);
		if (s_hcu_video_ready)
			video_set_render_profile(&s_hcu_video, s_hcu_render_profile);
		hcu_chain_launch_present = 1;
		printf("HALO_PS2_LOCAL chain-args map=%s game=%u score=%u players=%ld widescreen=%u render-profile=%lu rules=%d online=%d link=%s:%u players-cfg=%u token=%s\n",
			s_chain_scenario, (unsigned)game, (unsigned)score, players,
			(unsigned)s_hcu_widescreen, render_profile, hcu_chain_rules_present,
			hcu_chain_online, hcu_chain_link_host, hcu_chain_link_port, hcu_chain_players_count,
			hcu_link_resume());
		return;
	}
}
#endif

int main(int argc, char **argv)
{
	void *backing;
	arena_t boot;
	arena_t render_section_scratch;
	arena_t map_owner_storage;
	arena_t *frame_scratch;
	arena_t *dma_commands;
	arena_t *streaming;
	void *snapshot_storage = NULL;
	uint8_t *snapshot_guard = NULL;
	void *renderer_dma_storage = NULL;
	void *renderer_workspace = NULL;
	uint8_t *renderer_workspace_guard = NULL;
#if defined(HCU_C3_OBJECTS)
	void *fx_descriptor_storage = NULL;
#endif
	mem_layout_v2_t layout;
	size_t resident_static_bytes, backing_bytes, snapshot_bytes;
	size_t renderer_workspace_bytes;
	int snapshot_bound = 0;
	int result;
#ifdef HALO_PS2_M2_ANIMATION_TRACE
	arena_t *resident_gameplay;
	struct ps2_animation_trace_event *animation_trace_storage;
	struct ps2_animation_trace_context *animation_context_storage;
#endif
	hcu_boot_diag_begin();
#if defined(HALO_HCU_HEADLESS_RUNTIME_GUEST)
	hcu_boot_diag_stage(HCU_BOOT_GAMEPLAY, 0);
	hcu_chain_capture_args(argc, argv);
	if (s_hcu_widescreen)
		printf("HALO_PS2_LOCAL fov-default degrees=%u widescreen=anamorphic\n", s_hcu_fov_degrees);
#endif

	setbuf(stdout, NULL);
	printf("HALO_PS2_LOCAL machine entry\n");
	if (!ps2_abi_check()) {
		printf("HALO_PS2_FAIL CE ABI runtime smoke failed\n");
		hcu_boot_diag_fail_reason(-1, "could not bind renderer owners to EE and GS telemetry domains");
		return 1;
	}
	/* CRT clears this NOBITS span before main. Charge it to resident_gameplay
	 * so the one boot allocation covers only the rest of the v2 layout. */
	if ((uintptr_t)&_end < (uintptr_t)&_fbss) {
		printf("[err] invalid ELF NOBITS bounds\n");
		hcu_boot_diag_fail_reason(-1, "invalid ELF NOBITS bounds");
		return 1;
	}
	resident_static_bytes = (size_t)((uintptr_t)&_end - (uintptr_t)&_fbss);
	if (resident_static_bytes > 7471104u) {
		printf("[err] ELF NOBITS exceeds resident_gameplay\n");
		hcu_boot_diag_fail_reason(-1, "ELF NOBITS exceeds resident_gameplay");
		return 1;
	}
	backing_bytes = MEM_LAYOUT_V2_BYTES - resident_static_bytes;
	/* Alignment slack is required because arena_init receives an
	 * allocator-owned address. The link/runtime ledger includes this slack. */
	/* Bypass HCU's post-boot malloc arena wrapper for the single machine-owned
	 * backing allocation. The linked HCU profile supplies --wrap=malloc/free. */
	hcu_boot_diag_stage(HCU_BOOT_MEMORY, 0);
	backing = __real_malloc((unsigned long)(backing_bytes + MEM_LAYOUT_V2_GUARDED_SLACK));
	if (!backing)
	{
		printf("[err] cannot allocate budget-v2 backing\n");
		hcu_boot_diag_fail_reason(-1, "cannot allocate budget-v2 backing");
		return 1;
	}
	/* EE RAM below 1 MiB and above 31.5 MiB belongs to system/kernel;
	 * [HCU_RESERVE_START, 0x01f80000) is the untouched reserve. The full boot allocation,
	 * including allocator metadata between _end and the returned pointer,
	 * must finish before that reserve. */
	if (ee_physical_address(&_ftext) < HCU_LOW_KERNEL_BYTES ||
		ee_physical_address(&_fbss) > HCU_FILE_BACKED_END ||
		ee_physical_address(backing) < ee_physical_address(&_end) ||
		ee_physical_address(backing) > HCU_RESERVE_START ||
		backing_bytes + MEM_LAYOUT_V2_GUARDED_SLACK >
			HCU_RESERVE_START - ee_physical_address(backing))
	{
		printf("[err] ELF/boot backing exceeds EE fixed budget\n");
		__real_free(backing);
		hcu_boot_diag_fail_reason(-1, "ELF/boot backing exceeds EE fixed budget");
		return 1;
	}
	if (report_kernel_stack() != 0) {
		printf("[err] cannot prove kernel stack is inside system_kernel reservation\n");
		__real_free(backing);
		hcu_boot_diag_fail_reason(-1, "cannot prove kernel stack is inside system_kernel reservation");
		return 1;
	}
	arena_init(&boot, "boot", backing,
		backing_bytes + MEM_LAYOUT_V2_GUARDED_SLACK);
	if (mem_layout_v2_init_charged_guarded(&layout, &boot,
		resident_static_bytes, 0xA5u) != 0
#ifdef HALO_PS2_STEP8_MP_CAPACITY_DIAGNOSTIC
		|| hcu_step8_mp_candidate_recarve(&layout) != 0
#endif
		)
	{
		printf("[err] cannot initialize budget-v2 layout\n");
		__real_free(backing);
		hcu_boot_diag_fail_reason(-1, "cannot initialize budget-v2 layout");
		return 1;
	}
	/* Partition selection happens here, before physical_memory_allocate(); a
	 * row that is not in the versioned table never reaches CE. */
	if (hcu_select_and_bind_partition(&layout) != 0)
	{
		printf("[err] cannot bind CE fixed memory regions\n");
		physical_memory_free();
		__real_free(backing);
		hcu_boot_diag_fail_reason(-1, "cannot bind CE fixed memory regions");
		return 1;
	}
#ifdef HALO_PS2_M2_ANIMATION_TRACE
	/* Opt-in diagnostic storage is charged to resident_gameplay only after CE's
	 * game-state and claims allocations. Never borrow frame scratch, streaming,
	 * dynamic simulation, or the uncommitted reserve. */
	resident_gameplay = mem_layout_v2_get(&layout,
		MEM_LAYOUT_V2_RESIDENT_GAMEPLAY);
	animation_trace_storage = resident_gameplay ? arena_alloc(
		resident_gameplay,
		PS2_ANIMATION_TRACE_CAPACITY * sizeof(*animation_trace_storage), 16) : NULL;
	animation_context_storage = resident_gameplay ? arena_alloc(
		resident_gameplay,
		PS2_ANIMATION_TRACE_CAPACITY * sizeof(*animation_context_storage), 16) : NULL;
	if (!animation_trace_storage || !animation_context_storage ||
		!ps2_animation_trace_bind(animation_trace_storage,
			PS2_ANIMATION_TRACE_CAPACITY) ||
		!ps2_animation_trace_bind_contexts(animation_context_storage,
			PS2_ANIMATION_TRACE_CAPACITY)) {
		printf("[err] cannot bind budgeted M2 animation trace buffer\n");
		physical_memory_free();
		__real_free(backing);
		hcu_boot_diag_fail_reason(-1, "cannot bind budgeted M2 animation trace buffer");
		return 1;
	}
	printf("HALO_PS2_LOCAL animation-trace-bound events=0x%x contexts=0x%x count=%u event-bytes=%u context-bytes=%u resident-used=%u\n",
		(unsigned)ee_physical_address(animation_trace_storage),
		(unsigned)ee_physical_address(animation_context_storage),
		(unsigned)PS2_ANIMATION_TRACE_CAPACITY,
		(unsigned)(PS2_ANIMATION_TRACE_CAPACITY * sizeof(*animation_trace_storage)),
		(unsigned)(PS2_ANIMATION_TRACE_CAPACITY * sizeof(*animation_context_storage)),
		(unsigned)resident_gameplay->used);
#endif
	if (report_and_validate_regions(&layout,
		ee_physical_address(backing),
		backing_bytes + MEM_LAYOUT_V2_GUARDED_SLACK) != 0 ||
		!mem_layout_v2_guards_intact(&layout)) {
		printf("[err] budget-v2 intervals or boundary canaries invalid\n");
		physical_memory_free();
		__real_free(backing);
		hcu_boot_diag_fail_reason(-1, "budget-v2 intervals or boundary canaries invalid");
		return 1;
	}
	printf("HALO_PS2_LOCAL memory-layout bss=%u backing=%u guard_slack=%u\n",
		(unsigned)resident_static_bytes, (unsigned)backing_bytes,
		(unsigned)MEM_LAYOUT_V2_GUARDED_SLACK);
	printf("HALO_PS2_LOCAL memory-physical elf_end=0x%x boot=0x%x boot_end=0x%x reserve=0x%x allocator_gap=%u\n",
		(unsigned)ee_physical_address(&_end),
		(unsigned)ee_physical_address(backing),
		(unsigned)(ee_physical_address(backing) + backing_bytes +
			MEM_LAYOUT_V2_GUARDED_SLACK),
		(unsigned)HCU_RESERVE_START,
		(unsigned)(ee_physical_address(backing) -
			ee_physical_address(&_end)));
	hcu_boot_diag_note("EElo/base/R", (unsigned)ee_physical_address(&_end),
		(unsigned)ee_physical_address(backing), HCU_RESERVE_START);
	hcu_boot_diag_note("EElen/BSS", backing_bytes, resident_static_bytes,
		MEM_LAYOUT_V2_GUARDED_SLACK);
	physical_memory_allocate();
	if (!physical_memory_ready())
	{
		printf("[err] required CE fixed memory regions are unavailable\n");
		physical_memory_free();
		__real_free(backing);
		hcu_boot_diag_fail_reason(-1, "required CE fixed memory regions are unavailable");
		return 1;
	}
	if (!mem_layout_v2_guards_intact(&layout) ||
		(s_partition_selected &&
			!hcu_memory_partition_guards_intact(&layout, &s_partition))) {
		printf("[err] budget-v2 boundary canary corrupted during CE bind\n");
		physical_memory_free();
		__real_free(backing);
		hcu_boot_diag_fail_reason(-1, "budget-v2 boundary canary corrupted during CE bind");
		return 1;
	}
	printf("HALO_PS2_LOCAL memory-ready canaries=%u\n",
		(unsigned)(MEM_LAYOUT_V2_REGION_COUNT + 1));
	hcu_boot_diag_stage(HCU_BOOT_PAD, 0);
	if (!pad_init())
	{
		printf("[err] PS2 pad service initialization failed\n");
		hcu_boot_diag_fail(-6);
		physical_memory_free();
		__real_free(backing);
		hcu_boot_diag_fail(-1);
		return 1;
	}
	printf("HALO_PS2_LOCAL pad-ready\n");
	/* pad_init starts SIF RPC. Reuse OPL's IOP modules when present; never
	 * reset the IOP because that can destroy the launcher's storage driver. */
	printf("HALO_PS2_LOCAL storage-boot-begin\n");
	hcu_boot_diag_stage(HCU_BOOT_FILEXIO, 0);
	if (hcu_storage_boot_init() != 0)
	{
		hcu_boot_diag_fail(-7);
		physical_memory_free();
		__real_free(backing);
		hcu_boot_diag_fail(-1);
		return 1;
	}
	printf("HALO_PS2_LOCAL storage-boot-ready\n");
	/* Before the menu audio client starts. Cross on LINK only connects. Under OPL's HDD mode the drivers use
	 * OPL's own DEV9 (hcu_link_net.c, dev9_library_present): ps2sdk's dev9 cut the disc off there. */
	if (hcu_link_net_prepare() != 0)
		printf("HALO_PS2_LOCAL link-net prepare-failed\n");
	if (hcu_chain_online)
		(void)hcu_link_net_start(hcu_chain_link_host, hcu_chain_link_port);
#if defined(HALO_PS2_OPL_DIAG_TELEMETRY) && HALO_PS2_OPL_DIAG_TELEMETRY
	hcu_opl_diag_telemetry_init();
#endif
	hcu_telemetry_init();
	if (!file_set_default_root(HALO_HCU_ASSET_ROOT)) {
		printf("[err] invalid asset root %s\n", HALO_HCU_ASSET_ROOT);
		physical_memory_free();
		__real_free(backing);
		hcu_boot_diag_fail_reason(-1, "invalid asset root");
		return 1;
	}
	hcu_boot_diag_stage(HCU_BOOT_DISC, 0);
#if !defined(HALO_PS2_MAIN_MENU) || defined(HALO_HCU_HEADLESS_RUNTIME_GUEST)
	if (hcu_spu_init() == 0)
#if defined(HALO_HCU_HEADLESS_RUNTIME_GUEST)
		/* The chained gameplay image plays the map's bank, not the menu's. */
		{
			char bank[80];
#if defined(HALO_HCU_PROFILE_IMAGE_HEADER)
			snprintf(bank, sizeof bank, "D:\\packages\\%s.hsb", HCU_C2_IMAGE_MAP);
#else
			snprintf(bank, sizeof bank, "D:\\packages\\bloodgulch.hsb");
#endif
			(void)hcu_spu_load_bank(bank);
		}
#else
		(void)hcu_spu_load_bank("D:\\packages\\menu_audio.hsb");
#endif
#endif
	frame_scratch = mem_layout_v2_get(&layout, MEM_LAYOUT_V2_FRAME_SCRATCH);
	dma_commands = mem_layout_v2_get(&layout, MEM_LAYOUT_V2_DMA_COMMANDS);
	streaming = mem_layout_v2_get(&layout, MEM_LAYOUT_V2_STREAMING);
	/* C3:snapshot begin */
#if defined(HCU_C3_FRAME_SNAPSHOT)
	/* Opt-in v2 bank replaces the v1 double bank in frame_scratch; the two
	 * do not fit together in the 393,216-byte owner. */
	snapshot_bytes = hcu_snapshot_bank_storage_required();
#else
	snapshot_bytes = hcu_render_snapshot_storage_required();
#endif
	/* C3:snapshot end */
	renderer_workspace_bytes = bsp_render_workspace_required();
	if (!frame_scratch || !dma_commands || !streaming ||
		dma_commands->cap != bsp_render_dma_storage_required() ||
		streaming->cap < 1572864u)
	{
		printf("[err] cannot bind bounded CE snapshot/renderer storage\n");
		physical_memory_free();
		__real_free(backing);
		hcu_boot_diag_fail_reason(-1, "cannot bind bounded CE snapshot/renderer storage");
		return 1;
	}
	hcu_boot_diag_note("frame CUN", frame_scratch->cap, frame_scratch->used, snapshot_bytes);
	hcu_boot_diag_note("DMA CUN", dma_commands->cap, dma_commands->used,
		bsp_render_dma_storage_required());
	hcu_boot_diag_note("work/strm", renderer_workspace_bytes, streaming->cap, 0);
	snapshot_storage = arena_alloc(frame_scratch, snapshot_bytes, 16);
	snapshot_guard = arena_alloc(frame_scratch,
		MEM_LAYOUT_V2_GUARD_BYTES, 1);
	renderer_workspace = arena_alloc(frame_scratch,
		renderer_workspace_bytes, 64);
	renderer_workspace_guard = arena_alloc(frame_scratch,
		MEM_LAYOUT_V2_GUARD_BYTES, 1);
	renderer_dma_storage = arena_alloc(dma_commands,
		bsp_render_dma_storage_required(), 64);
	hcu_boot_diag_note("snap/g/w", (unsigned)(uintptr_t)snapshot_storage,
		(unsigned)(uintptr_t)snapshot_guard, (unsigned)(uintptr_t)renderer_workspace);
	hcu_boot_diag_note("wG/DMA/use", (unsigned)(uintptr_t)renderer_workspace_guard,
		(unsigned)(uintptr_t)renderer_dma_storage, frame_scratch->used);
	if (!snapshot_storage || !snapshot_guard || !renderer_workspace ||
		!renderer_workspace_guard || !renderer_dma_storage)
	{
		printf("[err] cannot reserve exact snapshot, renderer workspace, and DMA spans\n");
		physical_memory_free();
		__real_free(backing);
		hcu_boot_diag_fail_reason(-1, "cannot reserve exact snapshot, renderer workspace, and DMA spans");
		return 1;
	}
#if defined(HALO_PS2_MAIN_MENU) && \
	(!defined(HALO_HCU_HEADLESS_RUNTIME_GUEST) || defined(HCU_C3)) && \
	!defined(HALO_PS2_M3_RENDER_CLEAR_TEST)
	/* Start the boot presentation as soon as video and its bounded DMA owner
	 * exist. Keep it up through service setup and menu texture preparation.
	 * The chained C3 gameplay image shows it for the whole map load. */
	/* The menu has no chain args; it ships widescreen, matching the guest default. */
	s_hcu_widescreen = 1;
	hcu_video_ensure();
	hcu_loading_screen_bind(&s_hcu_video, renderer_dma_storage,
		bsp_render_dma_storage_required());
	hcu_loading_screen_begin();
#if defined(HALO_HCU_HEADLESS_RUNTIME_GUEST)
	hcu_loading_screen_hold();
#endif
#endif
	memset(snapshot_guard, 0xC7, MEM_LAYOUT_V2_GUARD_BYTES);
	memset(renderer_workspace_guard, 0xC7, MEM_LAYOUT_V2_GUARD_BYTES);
#if defined(HCU_C3_OBJECTS) && HCU_C3_OBJECT_PREPARE_CACHE
	{
		size_t prepare_bytes = hcu_render_objects_prepare_cache_bytes();
		void *prepare_storage = arena_alloc(frame_scratch, prepare_bytes, 16);
		s_c3_prepare_guard = arena_alloc(frame_scratch, MEM_LAYOUT_V2_GUARD_BYTES, 1);
		if (prepare_bytes != HCU_OBJECT_PREPARE_STORAGE_BYTES || !prepare_storage ||
			!s_c3_prepare_guard ||
			hcu_render_objects_prepare_cache_bind(prepare_storage, prepare_bytes) != 0) {
			printf("[err] cannot bind bounded prepared-object cache\n");
			physical_memory_free();
			__real_free(backing);
			hcu_boot_diag_fail_reason(-1, "cannot bind bounded prepared-object cache");
		return 1;
		}
		memset(s_c3_prepare_guard, 0xC7, MEM_LAYOUT_V2_GUARD_BYTES);
		printf("HALO_PS2_LOCAL object-prepare-storage cap=%u guard-bytes=%u frame-used=%u frame-cap=%u\n",
			(unsigned)prepare_bytes, (unsigned)MEM_LAYOUT_V2_GUARD_BYTES,
			(unsigned)frame_scratch->used, (unsigned)frame_scratch->cap);
	}
#endif
#if defined(HCU_C3_OBJECTS)
	{
		size_t fx_descriptor_bytes = sizeof(hcu_fx_descriptor_cache);
		fx_descriptor_storage = arena_alloc(frame_scratch, fx_descriptor_bytes, 16);
		s_c3_fx_descriptor_guard = arena_alloc(frame_scratch, MEM_LAYOUT_V2_GUARD_BYTES, 1);
		if (fx_descriptor_bytes > 4096u || !fx_descriptor_storage || !s_c3_fx_descriptor_guard ||
			hcu_render_objects_bind_fx_descriptor_cache(fx_descriptor_storage,
				(uint32_t)fx_descriptor_bytes) != 0) {
			printf("[err] cannot reserve bounded FX resident descriptor cache\n");
			physical_memory_free();
			__real_free(backing);
			hcu_boot_diag_fail_reason(-1, "cannot reserve bounded FX resident descriptor cache");
		return 1;
		}
		memset(s_c3_fx_descriptor_guard, 0xC7, MEM_LAYOUT_V2_GUARD_BYTES);
		printf("HALO_PS2_LOCAL fx-descriptor-storage cap=%u guard-bytes=%u frame-used=%u frame-cap=%u\n",
			(unsigned)fx_descriptor_bytes, (unsigned)MEM_LAYOUT_V2_GUARD_BYTES,
			(unsigned)frame_scratch->used, (unsigned)frame_scratch->cap);
	}
#endif
	/* C3:snapshot begin */
#if defined(HCU_C3_FRAME_SNAPSHOT)
	if (hcu_snapshot_bank_bind(snapshot_storage, snapshot_bytes) != 0)
#else
	if (hcu_render_snapshot_bind(snapshot_storage, snapshot_bytes) != 0)
#endif
	/* C3:snapshot end */
	{
		printf("[err] cannot bind bounded CE render snapshot storage\n");
		physical_memory_free();
		__real_free(backing);
		hcu_boot_diag_fail_reason(-1, "cannot bind bounded CE render snapshot storage");
		return 1;
	}
	snapshot_bound = 1;
	if (bsp_render_bind_storage(renderer_dma_storage,
		bsp_render_dma_storage_required(), renderer_workspace,
		renderer_workspace_bytes) != 0)
	{
		printf("[err] cannot bind bounded bsp_render DMA chains/workspace\n");
		hcu_render_snapshot_unbind();
		physical_memory_free();
		__real_free(backing);
		hcu_boot_diag_fail_reason(-1, "cannot bind bounded bsp_render DMA chains/workspace");
		return 1;
	}
	/* C3:dma begin */
#ifdef HCU_C3_RENDER_BUILT
	hcu_c3_dma_note_owner(renderer_dma_storage, dma_commands);
#endif
	/* C3:dma end */
	/* Keep simulation snapshot storage in frame_scratch. Map owners and decode
	 * scratch receive disjoint bounded slices of streaming so section loads do
	 * not consume render-time frame scratch. */
	arena_init(&map_owner_storage, "streaming_map_owner",
		streaming->base, 1048576u);
	arena_init(&render_section_scratch, "streaming_section_scratch",
		streaming->base + 1048576u, 524288u);
	printf("HALO_PS2_LOCAL render-storage-bound snapshot-cap=%u renderer-workspace-cap=%u renderer-dma-cap=%u geometry-chain-qw=%u upload-chain-qw=%u frame-parent-used=%u frame-parent-high=%u streaming-map-cap=%u section-scratch-base=0x%x section-scratch-cap=%u\n",
		(unsigned)snapshot_bytes,
		(unsigned)renderer_workspace_bytes,
		(unsigned)bsp_render_dma_storage_required(),
		(unsigned)BSP_RENDER_GEOMETRY_CHAIN_QW,
		(unsigned)BSP_RENDER_UPLOAD_CHAIN_QW,
		(unsigned)frame_scratch->used,
		(unsigned)frame_scratch->high,
		(unsigned)map_owner_storage.cap,
		(unsigned)ee_physical_address(render_section_scratch.base),
		(unsigned)render_section_scratch.cap);
	/* C3:snapshot begin */
#if defined(HCU_C3_FRAME_SNAPSHOT)
	/* C3.3 layout: the three banks, the renderer workspace and both guards all live in frame_scratch.
	 * The pose tracker is static BSS (hcu_render_objects.c s_poses) and is not part of this owner. */
	_Static_assert(HCU_SNAPSHOT_BANK_STORAGE_BYTES + MEM_LAYOUT_V2_GUARD_BYTES + 63u + BSP_RENDER_WORKSPACE_BYTES +
		MEM_LAYOUT_V2_GUARD_BYTES + HCU_C3_PREPARE_SCRATCH_WORST + HCU_C3_FX_CACHE_SCRATCH_WORST
		<= HCU_C3_FRAME_SCRATCH_BYTES,
		"C3.3: snapshot banks, renderer workspace and FX descriptors exceed frame_scratch");
	_Static_assert(HCU_C3_FRAME_SCRATCH_BYTES == 393216u, "C3.3: frame_scratch owner size changed");
	HCU_C3_TELEM_PRINTF("HALO_PS2_LOCAL c3-scratch-layout cap=%u used=%u high=%u banks=%u bank-stride=%u bank-bytes=%u "
		"workspace=%u guards=%u worst-case=%u free-worst=%u snapshot-size=%u prepare-worst=%u fx-cache-worst=%u\n",
		(unsigned)frame_scratch->cap, (unsigned)frame_scratch->used, (unsigned)frame_scratch->high,
		(unsigned)HCU_SNAPSHOT_BANK_SLOTS, (unsigned)HCU_SNAPSHOT_BANK_STRIDE,
		(unsigned)HCU_SNAPSHOT_BANK_STORAGE_BYTES, (unsigned)BSP_RENDER_WORKSPACE_BYTES,
		(unsigned)(2u * MEM_LAYOUT_V2_GUARD_BYTES +
			(HCU_C3_PREPARE_SCRATCH_WORST ? MEM_LAYOUT_V2_GUARD_BYTES : 0u) +
			(HCU_C3_FX_CACHE_SCRATCH_WORST ? MEM_LAYOUT_V2_GUARD_BYTES : 0u)),
		(unsigned)(HCU_SNAPSHOT_BANK_STORAGE_BYTES + MEM_LAYOUT_V2_GUARD_BYTES + 63u + BSP_RENDER_WORKSPACE_BYTES +
			MEM_LAYOUT_V2_GUARD_BYTES + HCU_C3_PREPARE_SCRATCH_WORST + HCU_C3_FX_CACHE_SCRATCH_WORST),
		(unsigned)(HCU_C3_FRAME_SCRATCH_BYTES - (HCU_SNAPSHOT_BANK_STORAGE_BYTES + MEM_LAYOUT_V2_GUARD_BYTES + 63u +
			BSP_RENDER_WORKSPACE_BYTES + MEM_LAYOUT_V2_GUARD_BYTES + HCU_C3_PREPARE_SCRATCH_WORST +
			HCU_C3_FX_CACHE_SCRATCH_WORST)),
		(unsigned)sizeof(halo_ps2_frame_snapshot), (unsigned)HCU_C3_PREPARE_SCRATCH_WORST,
		(unsigned)HCU_C3_FX_CACHE_SCRATCH_WORST);
#endif
	/* C3:snapshot end */
	/* Telemetry is registered before the first map service request, so the first
	 * map load and every later one see the same owner registry. */
	hcu_bind_owner_telemetry(&layout, frame_scratch, dma_commands, streaming);
	hcu_report_owner_telemetry("bound");
	if (hcu_map_service_init_with_arenas(&s_map_service, &layout,
		HALO_HCU_ASSET_ROOT, &map_owner_storage, &render_section_scratch) != 0)
	{
		printf("[err] cannot initialize HCU map service at %s\n",
			HALO_HCU_ASSET_ROOT);
		hcu_render_snapshot_unbind();
		physical_memory_free();
		__real_free(backing);
		hcu_boot_diag_fail_reason(-1, "cannot initialize HCU map service");
		return 1;
	}
	/* A qualified row must register its runtime or boot stops here. */
	{
		int registration = hcu_register_selected_runtime(&s_map_service,
			&map_owner_storage, &render_section_scratch);
		if (registration != 1) {
			hcu_render_snapshot_unbind();
			physical_memory_free();
			__real_free(backing);
			hcu_boot_diag_fail(registration);
			return 1;
		}
	}
#ifdef HCU_C2_SUCCESSOR_BUILT
	s_c2s_owner_arena = &map_owner_storage;
	if (hcu_register_successor_runtime(&s_map_service, &map_owner_storage,
		&render_section_scratch) != 1) {
		hcu_render_snapshot_unbind();
		physical_memory_free();
		__real_free(backing);
		hcu_boot_diag_fail(-1);
		return 1;
	}
#endif
	/* What the map-owner arena has left after the runtime registered holds the HUD chunk cache (production gameplay
	 * allocates nothing further from it), so a weapon pickup finds its HUD bitmaps in RAM instead of on the disc. */
	{
		size_t room = arena_free(&map_owner_storage);
		room = room > 16384u ? (room - 16384u) & ~(size_t)15u : 0u;
		if (room > 917504u) room = 917504u;
		hcu_bitmap_chunk_cache_bind(room ? arena_alloc(&map_owner_storage, room, 16u) : NULL, (uint32_t)room);
		printf("HALO_PS2_LOCAL hud-chunk-cache bound bytes=%u\n", (unsigned)room);
	}
	/* Per-cycle telemetry at each map boundary. NULL hook costs nothing. */
	(void)hcu_map_service_set_boundary_hook(&s_map_service,
		hcu_map_boundary_report, NULL);
	/* C3:world begin */
#if defined(HCU_C3)
	{
		/* No profile package carries a BSPS section, so no world can be bound yet.
		 * The renderer keeps its flat/empty state until the producer exists. */
		const uint8_t *c3_bsps = NULL;
		size_t c3_bsps_bytes = 0;
		if (hcu_render_world_profile_bsps(&s_map_service, &c3_bsps, &c3_bsps_bytes) != 0)
			printf("[c3] world source: no BSPS section in the profile package\n");
	}
#endif
	/* C3:world end */
	/* C3:replace begin */
#if defined(HCU_C3_FRAME_SNAPSHOT)
	hcu_sound_requests_init(&s_c3_sound_queue);
	halo_ps2_sound_request_bind_sink(hcu_c3_sound_request_sink, NULL);
	halo_ps2_sound_playback_bind_sink(hcu_c3_sound_playback_sink, NULL);
#endif
	/* C3:replace end */
	/* Legacy bootstrap map storage is released only after the renderer fence
	 * has retired. Without this gate the unload path would free live GS/DMA
	 * readers. */
	if (!s_partition_selected &&
		!hcu_map_service_set_legacy_renderer_drained(&s_map_service,
			hcu_renderer_drained, NULL)) {
		printf("[err] cannot bind renderer drain gate to HCU map service\n");
		hcu_render_snapshot_unbind();
		physical_memory_free();
		__real_free(backing);
		hcu_boot_diag_fail_reason(-1, "cannot bind renderer drain gate to HCU map service");
		return 1;
	}
	{
		unsigned long asset_bytes = 0;
		const char *failed_stage = NULL;
		if (!hcu_file_bridge_probe_asset("D:\\maps\\ui.map", &asset_bytes,
			&failed_stage)) {
			hcu_boot_diag_note("UI probe bytes", (unsigned)asset_bytes, 0, 0);
			hcu_boot_diag_note(failed_stage ? failed_stage : "UI probe unknown", 0, 0, 0);
			printf("[err] asset root %s failed read-only maps/ui.map probe at %s\n",
				HALO_HCU_ASSET_ROOT,
				failed_stage ? failed_stage : "unknown");
			if (!hcu_map_service_shutdown(&s_map_service)) return 1;
			hcu_render_snapshot_unbind();
			physical_memory_free();
			__real_free(backing);
			hcu_boot_diag_fail_reason(-1, "maps/ui.map read-only file probe failed");
		return 1;
		}
		printf("HALO_PS2_LOCAL asset-probe-ready root=%s bytes=%u\n",
			HALO_HCU_ASSET_ROOT, (unsigned)asset_bytes);
	}
	printf("HALO_PS2_LOCAL memory-and-input-ready (cache=%u bytes; bootstrap only)\n",
		(unsigned)HALO_HCU_TAG_CACHE_BYTES);
#ifdef HALO_PS2_M3_RENDER_CLEAR_TEST
	{
		const arena_t *dma_commands = mem_layout_v2_get(&layout,
			MEM_LAYOUT_V2_DMA_COMMANDS);
		if (!dma_commands || hcu_m3_render_clear_test(renderer_dma_storage,
			BSP_RENDER_GEOMETRY_CHAIN_QW * 16u) != 0) {
			printf("HALO_PS2_FAIL m3 renderer clear diagnostic could not initialize/present\n");
			if (!hcu_map_service_shutdown(&s_map_service)) return 1;
			if (snapshot_bound)
				hcu_render_snapshot_unbind();
			physical_memory_free();
			__real_free(backing);
			hcu_boot_diag_fail(-1);
		return 1;
		}
	}
#endif
#if defined(HALO_PS2_MAIN_MENU) && !defined(HALO_HCU_HEADLESS_RUNTIME_GUEST) && \
	!defined(HALO_PS2_M3_RENDER_CLEAR_TEST)
	/* The loading screen was started after video/DMA setup and is completed by
	 * menu_run as soon as the title assets are uploaded, before its first frame. */
	s_menu_launch_requested = hcu_main_menu_run(&s_hcu_video, renderer_dma_storage,
		bsp_render_dma_storage_required(), &render_section_scratch) ==
		HCU_MAIN_MENU_ACTION_MULTIPLAYER;
	if (s_menu_launch_requested)
		hcu_chain_to_gameplay();
#endif
#ifdef HALO_PS2_STEP8_MP_CAPACITY_DIAGNOSTIC
	s_step8_candidate_layout = &layout;
#endif
	hcu_report_cache_owners("before-shell");
	hcu_report_owner_telemetry("before-shell");
#if defined(HALO_HCU_HEADLESS_RUNTIME_GUEST) && defined(HALO_HCU_PROFILE_IMAGE_HEADER)
	strncpy(hcu_c2_runtime_map_name, HCU_C2_IMAGE_MAP, sizeof(hcu_c2_runtime_map_name) - 1);
	strncpy(hcu_c2_runtime_scenario_path,
		hcu_chain_launch_present && s_chain_scenario[0] ? s_chain_scenario : HCU_C2_IMAGE_SCENARIO,
		sizeof(hcu_c2_runtime_scenario_path) - 1);
	hcu_c2_runtime_scenario_path[sizeof(hcu_c2_runtime_scenario_path) - 1] = '\0';
#ifdef HCU_C2_SUCCESSOR_BUILT
	strncpy(hcu_c2_successor_map_name, HCU_C2_SUCC_MAP,
		sizeof(hcu_c2_successor_map_name) - 1);
	strncpy(hcu_c2_successor_scenario_path, HCU_C2_SUCC_SCENARIO,
		sizeof(hcu_c2_successor_scenario_path) - 1);
#endif
#endif
	result = halo_shell_main();
	hcu_report_cache_owners("after-shell");
	hcu_report_owner_telemetry("after-shell");
	if (!hcu_guard_intact(snapshot_guard, 0xC7u) ||
		!hcu_guard_intact(renderer_workspace_guard, 0xC7u)
#if defined(HCU_C3_OBJECTS)
		|| !hcu_guard_intact(s_c3_fx_descriptor_guard, 0xC7u)
#endif
#if defined(HCU_C3_OBJECTS) && HCU_C3_OBJECT_PREPARE_CACHE
		|| !hcu_guard_intact(s_c3_prepare_guard, 0xC7u)
#endif
		) {
		printf("HALO_PS2_FAIL renderer owner canary corrupted\n");
		result = 1;
	}
	printf("HALO_PS2_LOCAL render-owner name=snapshot cap=%u guard=%s\n",
		(unsigned)snapshot_bytes,
		hcu_guard_intact(snapshot_guard, 0xC7u) ? "ok" : "corrupt");
	printf("HALO_PS2_LOCAL render-owner name=renderer_workspace cap=%u guard=%s\n",
		(unsigned)renderer_workspace_bytes,
		hcu_guard_intact(renderer_workspace_guard, 0xC7u) ? "ok" : "corrupt");
#if defined(HCU_C3_OBJECTS)
	printf("HALO_PS2_LOCAL render-owner name=fx_descriptor_cache cap=%u guard=%s\n",
		(unsigned)sizeof(hcu_fx_descriptor_cache),
		hcu_guard_intact(s_c3_fx_descriptor_guard, 0xC7u) ? "ok" : "corrupt");
#endif
	printf("HALO_PS2_LOCAL frame-parent name=frame_scratch used=%u high=%u cap=%u nested-counted-once=1\n",
		(unsigned)frame_scratch->used, (unsigned)frame_scratch->high,
		(unsigned)frame_scratch->cap);
	if (report_and_validate_regions(&layout,
		ee_physical_address(backing),
		backing_bytes + MEM_LAYOUT_V2_GUARDED_SLACK) != 0 ||
		!mem_layout_v2_guards_intact(&layout)) {
		printf("HALO_PS2_FAIL budget-v2 boundary canary corrupted\n");
		result = 1;
	}
	printf("HALO_PS2_LOCAL arena name=%s cap=%u used=%u high=%u "
		"alloc_failures=%u resets=%u releases=%u invalid_releases=%u\n",
		map_owner_storage.name, (unsigned)map_owner_storage.cap,
		(unsigned)map_owner_storage.used, (unsigned)map_owner_storage.high,
		(unsigned)map_owner_storage.failed_allocations,
		(unsigned)map_owner_storage.reset_count,
		(unsigned)map_owner_storage.release_count,
		(unsigned)map_owner_storage.invalid_releases);
	printf("HALO_PS2_LOCAL arena name=%s cap=%u used=%u high=%u "
		"alloc_failures=%u resets=%u releases=%u invalid_releases=%u\n",
		render_section_scratch.name, (unsigned)render_section_scratch.cap,
		(unsigned)render_section_scratch.used,
		(unsigned)render_section_scratch.high,
		(unsigned)render_section_scratch.failed_allocations,
		(unsigned)render_section_scratch.reset_count,
		(unsigned)render_section_scratch.release_count,
		(unsigned)render_section_scratch.invalid_releases);
	if (!hcu_map_service_shutdown(&s_map_service)) {
		printf("HALO_PS2_FAIL shutdown readers remain live; backing retained\n");
		hcu_boot_diag_fail(-1);
		return 1;
	}
	hcu_report_owner_telemetry("shutdown");
	if (snapshot_bound)
		hcu_render_snapshot_unbind();
	physical_memory_free();
	__real_free(backing);
	return result;
}
