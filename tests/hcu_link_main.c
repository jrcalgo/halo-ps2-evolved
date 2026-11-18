#include "stream/hcu_link.h"
#include "stream/hcu_online_predict.h"

#include <stdio.h>
#include <string.h>

static int fail(int code)
{
	printf("link-fail %d\n", code);
	return code;
}

static int test_games_kinds(void)
{
	uint8_t payload[96];
	hcu_link_game games[4];
	int at, n;
	memset(payload, 0, sizeof payload);
	payload[0] = 1;
	payload[1] = 0; payload[2] = 0; payload[3] = 0; payload[4] = 4;
	payload[5] = 3; payload[6] = 16;
	at = 7;
	at += hcu_link_put_string(payload + at, (int)sizeof payload - at, "LOCAL");
	at += hcu_link_put_string(payload + at, (int)sizeof payload - at, "bloodgulch");
	at += hcu_link_put_string(payload + at, (int)sizeof payload - at, "slayer");
	n = hcu_link_parse_games(payload, at, games, 4);
	if (n != 1 || games[0].id != 4 || games[0].kind != HCU_LINK_KIND_UNKNOWN) return 1;
	if (strcmp(games[0].map, "bloodgulch") != 0) return 2;
	payload[at++] = HCU_LINK_KIND_CHUPA;
	n = hcu_link_parse_games(payload, at, games, 4);
	if (n != 1 || games[0].kind != HCU_LINK_KIND_CHUPA) return 3;
	if (strcmp(hcu_link_kind_label(games[0].kind), "CHUPA") != 0) return 4;
	payload[at++] = 2; /* native Slayer engine */
	payload[at++] = 1; /* teams enabled */
	n = hcu_link_parse_games(payload, at, games, 4);
	if (n != 1 || games[0].engine != 2 || !games[0].teams) return 5;
	/* an older list carries no ping */
	if (games[0].ping != -1) return 6;
	payload[at++] = 0x01; /* ping high byte */
	payload[at++] = 0x2c; /* low byte: 300 ms */
	n = hcu_link_parse_games(payload, at, games, 4);
	if (n != 1 || games[0].ping != 300) return 7;
	payload[at - 2] = 0xFF; payload[at - 1] = 0xFF; /* not known */
	n = hcu_link_parse_games(payload, at, games, 4);
	if (n != 1 || games[0].ping != -1 || games[0].region[0]) return 8;
	/* a master-listed server's region follows as six arrays of characters */
	{
		const char *region = "NA-CA";
		int c;
		for (c = 0; c < 6; ++c) payload[at++] = (uint8_t)(c < 5 ? region[c] : 0);
	}
	n = hcu_link_parse_games(payload, at, games, 4);
	if (n != 1 || strcmp(games[0].region, "NA-CA") != 0) return 9;
	return 0;
}

static int test_version_and_usb(void)
{
	uint8_t h6[64], wrapped[96], pulled[64], stream[128];
	int n, type = 0, len = 0, pulled_n, stream_len;
	const uint8_t *payload = NULL;
	n = hcu_link_encode_hello(h6, (int)sizeof h6, "ps2", 0);
	if (n < 8 || h6[2] != HCU_LINK_VERSION) return 10;
	h6[2] = 1;
	if (hcu_link_decode(h6, n, &type, &payload, &len, NULL) != -2) return 11;
	h6[2] = HCU_LINK_VERSION;
	n = hcu_link_usb_wrap(wrapped, (int)sizeof wrapped, h6, n);
	if (n < 0) return 12;
	memcpy(stream, wrapped, (size_t)n);
	stream_len = n;
	pulled_n = hcu_link_usb_pull(stream, &stream_len, pulled, (int)sizeof pulled);
	if (pulled_n < 8 || stream_len != 0) return 13;
	if (hcu_link_decode(pulled, pulled_n, &type, &payload, &len, NULL) != 0 || type != HCU_LINK_HELLO)
		return 14;
	return 0;
}

static int test_control_and_frame(void)
{
	hcu_link_control control;
	hcu_link_self self;
	uint8_t packet[64];
	uint8_t frame[128];
	int n, type = 0, len = 0;
	const uint8_t *payload = NULL;
	float health = 0.f, shields = 0.f;
	memset(&control, 0, sizeof control);
	control.tick = 9;
	control.yaw = 1.f;
	control.weapon = -1;
	control.grenade = -1;
	control.zoom = -1;
	control.view_tick = 0x01020304u;
	n = hcu_link_encode_control(packet, (int)sizeof packet, &control, 3);
	if (hcu_link_decode(packet, n, &type, &payload, &len, NULL) != 0 || type != HCU_LINK_CONTROL || len != 36 ||
		payload[32] != 1 || payload[35] != 4)
		return 20;
	memset(frame, 0, sizeof frame);
	frame[4] = 1;
	frame[37] = 255;
	frame[52] = 1;
	if (hcu_link_parse_self(frame, 88, &self, &health, &shields) != 0)
		return 21;
	if (!self.alive || health < 0.99f) return 22;
	return 0;
}

static int test_correction(void)
{
	hcu_online_body body;
	hcu_link_self self;
	memset(&self, 0, sizeof self);
	hcu_online_body_reset(&body);
	body.x = 0.f;
	hcu_online_body_record(&body, 1);
	self.alive = 1;
	self.serial = 1;
	self.applied_tick = 1;
	self.x = 0.1f;
	if (hcu_online_body_correct(&body, &self) != 0) return 30;
	if (body.x < 0.03f || body.x > 0.04f) return 31;
	self.serial = 2;
	self.x = body.x + 10.f;
	self.applied_tick = 1;
	body.history_x[1] = body.x;
	body.history_tick[1] = 1;
	if (hcu_online_body_correct(&body, &self) != 1) return 32;
	if (body.x < self.x - 0.01f) return 33;
	if (hcu_online_remote_accepted(63) != 1 || hcu_online_remote_accepted(64) != 0) return 34;
	/* A repeated applied tick (the companion's dead-man) never blends... */
	{
		float before;
		hcu_online_body_reset(&body);
		hcu_online_body_record(&body, 5);
		self.serial = 10;
		self.applied_tick = 5;
		self.x = body.x + 0.1f;
		self.y = body.y;
		self.z = body.z;
		hcu_online_body_correct(&body, &self);
		before = body.x;
		self.serial = 11;
		self.x = before + 0.3f;
		if (hcu_online_body_correct(&body, &self) != 0 || body.x != before) return 35;
		/* ...but a snap-sized disagreement at that tick still lands. */
		self.serial = 12;
		self.x = before + 10.f;
		if (hcu_online_body_correct(&body, &self) != 1 || body.x < self.x - 0.01f) return 36;
	}
	/* Pose equal to the console's history at that tick: no correction at all, at 0-3 ticks of latency. */
	{
		unsigned tick, lag;
		for (lag = 0; lag <= 3; ++lag) {
			hcu_online_body_reset(&body);
			for (tick = 1; tick <= 40; ++tick) {
				body.x = 0.2f * (float)tick;
				hcu_online_body_record(&body, tick);
				if (tick > lag) {
					self.serial = 100u * lag + tick;
					self.applied_tick = tick - lag;
					self.x = 0.2f * (float)(tick - lag);
					self.y = body.y;
					self.z = body.z;
					hcu_online_body_correct(&body, &self);
					if (body.x != 0.2f * (float)tick) return 37;
				}
			}
		}
	}
	return 0;
}

static int test_scores_and_resume(void)
{
	uint8_t payload[128];
	uint8_t packet[160];
	int at, n, type = 0, len = 0, score = 0, local = 0;
	const uint8_t *body = NULL;
	char name[32];
	hcu_link_reset();
	hcu_link_set_resume("hcu1007");
	hcu_link_queue_hello("ps2");
	n = hcu_link_take_outbound(packet, (int)sizeof packet);
	if (n < 8 || hcu_link_decode(packet, n, &type, &body, &len, NULL) != 0 || type != HCU_LINK_HELLO)
		return 40;
	if (!body || len < 13 || memcmp(body + 1, "\x03" "ps2", 4) != 0)
		return 41;
	if (memcmp(body + 5, "\x07" "hcu1007", 8) != 0)
		return 42;
	payload[0] = 2;
	at = 1;
	at += hcu_link_put_string(payload + at, (int)sizeof payload - at, "ACE");
	payload[at++] = 0; payload[at++] = 0; payload[at++] = 0; payload[at++] = 0;
	payload[at++] = 0; payload[at++] = 0;
	memset(payload + at, 0, 12);
	at += 12;
	at += hcu_link_put_string(payload + at, (int)sizeof payload - at, "PS2");
	payload[at++] = 0; payload[at++] = 0; payload[at++] = 0; payload[at++] = 0;
	payload[at++] = 0; payload[at++] = 1;
	memset(payload + at, 0, 12);
	at += 12;
	if (hcu_link_ingest(HCU_LINK_WELCOME, (const uint8_t *)"\x02", 1)) return 43;
	if (hcu_link_ingest(HCU_LINK_SCORES, payload, at)) return 44;
	if (hcu_link_score_count() != 2 || (hcu_link_score_marks() & 1) == 0) return 45;
	if (!hcu_link_score_at(0, name, (int)sizeof name, &score, &local) ||
		strcmp(name, "ACE") != 0 || score != 0) return 46;
	if (!hcu_link_score_at(1, name, (int)sizeof name, &score, &local) ||
		strcmp(name, "PS2") != 0 || !local) return 47;
	return 0;
}

static int test_authoritative_player_snapshot(void)
{
	uint8_t payload[9 + 2 * 36] = {0};
	const hcu_link_player_state *players = NULL;
	uint32_t serial = 0;
	payload[3] = 1;
	payload[4] = 2;
	payload[8] = 90; /* the companion's game tick */
	payload[9] = 0x11;
	payload[13] = 3; /* alive and local */
	payload[44] = 1; /* stable player datum ID */
	payload[45] = 0x22;
	payload[49] = 1; /* alive remote unit */
	payload[80] = 2;
	payload[9 + 36 + 6] = 0xF8; payload[9 + 36 + 7] = 0x00; /* the remote player's armour: red */
	if (hcu_link_ingest(HCU_LINK_OBJECTS, payload, sizeof payload)) return 50;
	if (hcu_link_player_snapshot(&serial, &players) != 2 || serial != 1 ||
		players[0].unit_id != 0x11000000u || !players[0].local ||
		players[1].unit_id != 0x22000000u || players[1].local ||
		players[0].player_id != 1 || players[1].player_id != 2 || hcu_link_player_tick() != 90) return 51;
	if (players[0].armor_rgb565 != 0 || players[1].armor_rgb565 != 0xF800) return 58;
	if (hcu_link_ingest(HCU_LINK_OBJECTS, payload, sizeof payload - 1)) return 52;
	if (hcu_link_player_snapshot(&serial, &players) != 2 || serial != 1) return 53;
	payload[3] = 2;
	payload[45] = 0x11; /* duplicate live object ID */
	if (hcu_link_ingest(HCU_LINK_OBJECTS, payload, sizeof payload)) return 54;
	if (hcu_link_player_snapshot(&serial, &players) != 2 || serial != 1) return 55;
	payload[3] = 3;
	payload[45] = payload[46] = payload[47] = payload[48] = 0xff;
	payload[49] = 0; /* dead: player identity remains, unit is gone */
	hcu_link_ingest(HCU_LINK_OBJECTS, payload, sizeof payload);
	if (hcu_link_player_snapshot(&serial, &players) != 2 || serial != 3 ||
		players[1].alive || players[1].player_id != 2) return 57;
	payload[3] = 4;
	payload[45] = 0x33; payload[46] = payload[47] = payload[48] = 0;
	payload[49] = 1; /* respawned as a new unit */
	hcu_link_ingest(HCU_LINK_OBJECTS, payload, sizeof payload);
	if (hcu_link_player_snapshot(&serial, &players) != 2 || serial != 4 ||
		!players[1].alive || players[1].unit_id != 0x33000000u ||
		players[1].player_id != 2) return 58;
	hcu_link_reset();
	if (hcu_link_player_snapshot(&serial, &players) != 0) return 56;
	return 0;
}


static void put_be32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static void put_bef(uint8_t *p, float f) { uint32_t u; memcpy(&u, &f, 4); put_be32(p, u); }

/* The PLAYER_CONTROL packet: 24-byte rows keyed by unit id; a malformed packet changes nothing. */
static int test_player_controls(void)
{
	uint8_t payload[1 + 2 * 24];
	const hcu_link_player_control *rows = NULL;
	uint32_t serial = 99;
	hcu_link_reset();
	(void)hcu_link_ingest(HCU_LINK_WELCOME, NULL, 0);
	if (hcu_link_player_controls(&serial, &rows) != 0 || serial != 0) return 90;
	memset(payload, 0, sizeof payload);
	payload[0] = 2;
	put_be32(payload + 1, 0x00020005u); put_be32(payload + 5, 0xdeadbeefu);
	payload[9] = 0x08; payload[10] = 0x05;
	payload[11] = (uint8_t)(int8_t)127; payload[12] = (uint8_t)(int8_t)-64;
	payload[13] = 0x20; payload[14] = 0x00; /* yaw 0x2000 = 1 rad */
	payload[15] = 0xe0; payload[16] = 0x00; /* pitch -0x2000 = -1 rad */
	payload[17] = 255; payload[18] = 1; payload[19] = 2; payload[20] = 7; payload[21] = 5; payload[22] = 3; payload[23] = 3;
	put_be32(payload + 25, 0x00020006u);
	if (hcu_link_ingest(HCU_LINK_PLAYER_CONTROL, payload, sizeof payload)) return 91;
	if (hcu_link_player_controls(&serial, &rows) != 2 || serial != 1) return 92;
	if (rows[0].unit_id != 0x00020005u || rows[0].weapon_hash != 0xdeadbeefu || rows[0].control_flags != 0x0805u) return 93;
	if (rows[0].throttle_i != 127 || rows[0].throttle_j != -64 || rows[0].yaw != 1.f || rows[0].pitch != -1.f) return 94;
	if (rows[0].trigger != 255 || rows[0].weapon_slot != 1 || rows[0].grenade_slot != 2 || rows[0].anim_state != 7 || rows[0].aiming_speed != 5 ||
		rows[0].bits != 3 || rows[0].zoom != 3) return 95;
	if (rows[1].unit_id != 0x00020006u) return 96;
	(void)hcu_link_ingest(HCU_LINK_PLAYER_CONTROL, payload, sizeof payload - 1);
	if (hcu_link_player_controls(&serial, &rows) != 2 || serial != 1) return 97;
	return 0;
}

/* The AIM packet: one byte of autoaim level (255 = exactly 1, the red reticle) and a pad. */
static int test_aim(void)
{
	static const uint8_t full[2] = { 255, 0 }, half[2] = { 127, 0 }, none[2] = { 0, 0 };
	float level = -1.f;
	hcu_link_reset();
	(void)hcu_link_ingest(HCU_LINK_WELCOME, NULL, 0);
	if (hcu_link_aim(&level) != 0) return 80;
	if (hcu_link_ingest(HCU_LINK_AIM, full, 2) || hcu_link_aim(&level) != 1 || level != 1.f) return 81;
	if (hcu_link_ingest(HCU_LINK_AIM, half, 2) || hcu_link_aim(&level) != 2 || !(level > 0.49f && level < 0.51f)) return 82;
	if (hcu_link_ingest(HCU_LINK_AIM, none, 2) || hcu_link_aim(&level) != 3 || level != 0.f) return 83;
	(void)hcu_link_ingest(HCU_LINK_AIM, full, 1);
	if (hcu_link_aim(&level) != 3) return 84;
	return 0;
}

/* The SOUND packet: 32-byte rows of definition hash, kind, scale, flags, source, position, fade, tick. Rows queue in
 * order, a malformed packet queues none, and the queue drops its oldest rows past its size. */
static int test_sound_rows(void)
{
	uint8_t payload[1 + 48 * 32];
	hcu_link_sound out;
	int i;
	hcu_link_reset();
	(void)hcu_link_ingest(HCU_LINK_WELCOME, NULL, 0);
	memset(payload, 0, sizeof payload);
	payload[0] = 2;
	put_be32(payload + 1, 0x11223344u); payload[1 + 4] = HCU_LINK_SOUND_IMPULSE; payload[1 + 5] = 200;
	put_bef(payload + 1 + 12, 10.f); put_bef(payload + 1 + 16, -3.5f); put_bef(payload + 1 + 20, 2.f);
	put_be32(payload + 1 + 28, 77u);
	put_be32(payload + 33, 0xaabbccddu); payload[33 + 4] = HCU_LINK_SOUND_LOOP; payload[33 + 6] = 1;
	put_be32(payload + 33 + 8, 9u);
	if (hcu_link_ingest(HCU_LINK_SOUND, payload, 1 + 2 * 32)) return 70;
	if (!hcu_link_take_sound(&out) || out.definition != 0x11223344u || out.kind != HCU_LINK_SOUND_IMPULSE ||
		out.scale != 200 || out.x != 10.f || out.y != -3.5f || out.z != 2.f || out.tick != 77u) return 71;
	if (!hcu_link_take_sound(&out) || out.definition != 0xaabbccddu || out.kind != HCU_LINK_SOUND_LOOP ||
		!out.alternate || out.source != 9u) return 72;
	if (hcu_link_take_sound(&out)) return 73;
	/* wrong length, an unknown kind and a non-finite position queue nothing */
	(void)hcu_link_ingest(HCU_LINK_SOUND, payload, 1 + 2 * 32 - 1);
	payload[1 + 4] = 9;
	(void)hcu_link_ingest(HCU_LINK_SOUND, payload, 1 + 2 * 32);
	payload[1 + 4] = 0; put_be32(payload + 1 + 12, 0x7fc00000u);
	(void)hcu_link_ingest(HCU_LINK_SOUND, payload, 1 + 2 * 32);
	if (hcu_link_take_sound(&out)) return 74;
	/* 48 rows a packet, three packets: the queue (64) keeps the newest */
	memset(payload, 0, sizeof payload);
	payload[0] = 48;
	for (i = 0; i < 48; ++i) { put_be32(payload + 1 + i * 32, 1000u + (uint32_t)i); put_bef(payload + 1 + i * 32 + 12, 1.f); }
	for (i = 0; i < 3; ++i) {
		if (hcu_link_ingest(HCU_LINK_SOUND, payload, 1 + 48 * 32)) return 75;
	}
	for (i = 0; i < 64; ++i) {
		if (!hcu_link_take_sound(&out)) return 76;
	}
	if (hcu_link_take_sound(&out) || out.definition != 1000u + 47u) return 77;
	return 0;
}

int main(void)
{
	int code;
	if ((code = test_games_kinds())) return fail(code);
	if ((code = test_version_and_usb())) return fail(code);
	if ((code = test_control_and_frame())) return fail(code);
	if ((code = test_correction())) return fail(code);
	if ((code = test_scores_and_resume())) return fail(code);
	if ((code = test_authoritative_player_snapshot())) return fail(code);
	if ((code = test_sound_rows())) return fail(code);
	if ((code = test_aim())) return fail(code);
	if ((code = test_player_controls())) return fail(code);
	printf("link-ok\n");
	return 0;
}
