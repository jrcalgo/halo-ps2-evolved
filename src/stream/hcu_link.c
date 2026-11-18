#include "stream/hcu_link.h"

#include <stdio.h>
#include <string.h>
#include <math.h>

#define HCU_LINK_SCORE_MAX 16

typedef struct hcu_link_score {
	char name[32];
	int32_t score;
	uint8_t team;
	uint8_t local;
	float x, y, z;
} hcu_link_score;

int hcu_chain_online;
char hcu_chain_link_host[16];
unsigned hcu_chain_link_port = HCU_LINK_PORT_DEFAULT;

static enum hcu_link_state s_state = HCU_LINK_IDLE;
static char s_status[96];
static hcu_link_game s_games[HCU_LINK_GAMES_MAX];
static int s_game_count;
static hcu_link_player_state s_players[HCU_LINK_PLAYERS_MAX];
static int s_player_count;
static uint32_t s_player_serial;
static uint32_t s_player_tick;
static hcu_link_world_object s_world_objects[HCU_LINK_WORLD_OBJECTS_MAX];
static int s_world_object_count;
static hcu_link_damage s_damage;
#define HCU_LINK_SOUND_QUEUE 64
static hcu_link_sound s_sound_queue[HCU_LINK_SOUND_QUEUE];
static unsigned s_sound_head, s_sound_count;
static hcu_link_player_control s_controls[HCU_LINK_CONTROLS_MAX];
static int s_control_count;
static uint32_t s_control_serial;
static float s_aim_level;
static uint32_t s_aim_count;
static hcu_link_loadout s_loadout;
static uint32_t s_world_object_serial;
static int s_load_pending;
static char s_load_map[32];
static char s_load_mode[24];
static unsigned s_load_engine;
static char s_load_token[40];
static char s_resume[40];
static int s_load_teams, s_load_team;
static hcu_link_score s_scores[HCU_LINK_SCORE_MAX];
static int s_score_count;
static int s_scores_valid;
static int s_score_marks;
static hcu_link_self s_self;
static int s_self_valid;
static int s_lobby;
static uint16_t s_tx_seq;
static uint8_t s_out[8][HCU_LINK_PACKET_MAX];
static int s_out_len[8];
static int s_out_head, s_out_tail, s_out_count;
static hcu_link_stats s_stats;
static uint16_t s_rx_seq;
static int s_rx_seq_valid;

void hcu_link_stats_get(hcu_link_stats *out, int reset_max)
{
	if (out) *out = s_stats;
	if (reset_max) {
		s_stats.tx_depth_max = 0;
		s_stats.correction_mm_max = 0;
		s_stats.row_write_mm_max = 0;
		s_stats.remote_jerk_mm_max = 0;
		s_stats.remote_raw_jerk_mm_max = 0;
	}
}

void hcu_link_stats_note_rx(uint32_t bytes) { s_stats.rx_bytes += bytes; }
void hcu_link_stats_note_send_blocked(void) { s_stats.send_blocked++; }
void hcu_link_stats_note_apply(uint32_t cycles) { s_stats.apply_cycles += cycles; }

void hcu_link_stats_note_sequence(uint16_t sequence)
{
	uint16_t ahead;
	if (!s_rx_seq_valid) {
		s_rx_seq = sequence;
		s_rx_seq_valid = 1;
		return;
	}
	ahead = (uint16_t)(sequence - s_rx_seq);
	if (ahead == 0u || ahead >= 0x8000u) {
		s_stats.seq_reorders++;      /* a repeat or an older packet */
		return;
	}
	if (ahead < 0x1000u) s_stats.seq_skips += ahead - 1u; /* a larger jump is the companion restarting */
	s_rx_seq = sequence;
}

static uint32_t to_mm(float distance)
{
	float mm = distance * 1000.f;
	return !(mm > 0.f) ? 0u : mm > 4.0e9f ? 4000000000u : (uint32_t)mm;
}

void hcu_link_stats_note_correction(float distance, int snapped)
{
	uint32_t mm = to_mm(distance);
	s_stats.corrections++;
	s_stats.correction_mm_sum += mm;
	if (mm > s_stats.correction_mm_max) s_stats.correction_mm_max = mm;
	if (snapped) s_stats.snaps++;
}

void hcu_link_stats_note_row_write(float distance)
{
	uint32_t mm = to_mm(distance);
	s_stats.row_writes++;
	if (mm > s_stats.row_write_mm_max) s_stats.row_write_mm_max = mm;
}

void hcu_link_stats_note_remote(int mode, float jerk, float raw_jerk)
{
	uint32_t mm = to_mm(jerk), raw = to_mm(raw_jerk);
	if (mode == 2) s_stats.remote_ahead++;
	else if (mode == 3) s_stats.remote_held++;
	if (mm > s_stats.remote_jerk_mm_max) s_stats.remote_jerk_mm_max = mm;
	if (raw > s_stats.remote_raw_jerk_mm_max) s_stats.remote_raw_jerk_mm_max = raw;
}

static uint16_t rd_u16(const uint8_t *p)
{
	return (uint16_t)((p[0] << 8) | p[1]);
}

static uint32_t rd_u32(const uint8_t *p)
{
	return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
		((uint32_t)p[2] << 8) | p[3];
}

static void wr_u16(uint8_t *p, unsigned v)
{
	p[0] = (uint8_t)(v >> 8);
	p[1] = (uint8_t)v;
}

static void wr_u32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v >> 24);
	p[1] = (uint8_t)(v >> 16);
	p[2] = (uint8_t)(v >> 8);
	p[3] = (uint8_t)v;
}

static float rd_f32(const uint8_t *p)
{
	uint32_t u = rd_u32(p);
	float v;
	memcpy(&v, &u, 4);
	return v;
}

static void wr_f32(uint8_t *p, float v)
{
	uint32_t u;
	memcpy(&u, &v, 4);
	wr_u32(p, u);
}

static int rd_str(const uint8_t *p, int len, int *used, char *dst, int dst_cap, int lower)
{
	int n, i, keep;
	if (len < 1) return -1;
	n = p[0];
	if (n > len - 1) return -1;
	keep = n;
	if (keep >= dst_cap) keep = dst_cap - 1;
	for (i = 0; i < keep; ++i) {
		unsigned char c = p[1 + i];
		if (c >= 'A' && c <= 'Z' && lower) c = (unsigned char)(c - 'A' + 'a');
		else if (c >= 'a' && c <= 'z' && !lower) c = (unsigned char)(c - 'a' + 'A');
		if (c < 0x20 || c > 0x7e) c = '?';
		dst[i] = (char)c;
	}
	dst[keep] = '\0';
	*used = 1 + n;
	return 0;
}

int hcu_link_put_string(uint8_t *dst, int cap, const char *text)
{
	int n = 0;
	if (!dst || cap < 1) return -1;
	if (text) {
		while (text[n] && n < 255) ++n;
	}
	if (cap < 1 + n) return -1;
	dst[0] = (uint8_t)n;
	if (n) memcpy(dst + 1, text, (size_t)n);
	return 1 + n;
}

int hcu_link_encode(uint8_t *dst, int cap, int type, const uint8_t *payload,
	int payload_len, uint16_t sequence)
{
	if (!dst || payload_len < 0 || payload_len > HCU_LINK_PAYLOAD_MAX ||
		cap < HCU_LINK_HEADER_SIZE + payload_len)
		return -1;
	dst[0] = 'H';
	dst[1] = '6';
	dst[2] = HCU_LINK_VERSION;
	dst[3] = (uint8_t)type;
	wr_u16(dst + 4, (unsigned)payload_len);
	wr_u16(dst + 6, sequence);
	if (payload_len) memcpy(dst + HCU_LINK_HEADER_SIZE, payload, (size_t)payload_len);
	return HCU_LINK_HEADER_SIZE + payload_len;
}

int hcu_link_decode(const uint8_t *packet, int size, int *type,
	const uint8_t **payload, int *payload_len, uint16_t *sequence)
{
	int len;
	if (!packet || size < HCU_LINK_HEADER_SIZE || packet[0] != 'H' || packet[1] != '6')
		return -1;
	len = rd_u16(packet + 4);
	if (len > HCU_LINK_PAYLOAD_MAX || size < HCU_LINK_HEADER_SIZE + len) return -1;
	if (type) *type = packet[3];
	if (payload) *payload = packet + HCU_LINK_HEADER_SIZE;
	if (payload_len) *payload_len = len;
	if (sequence) *sequence = rd_u16(packet + 6);
	if (packet[2] != HCU_LINK_VERSION) return -2;
	return 0;
}

int hcu_link_usb_wrap(uint8_t *dst, int cap, const uint8_t *h6, int h6_len)
{
	int total;
	if (!dst || !h6 || h6_len < HCU_LINK_HEADER_SIZE || h6_len > HCU_LINK_PACKET_MAX)
		return -1;
	/* Cart form: CMPH immediately after the data, pad after CMPH when odd. */
	total = 8 + h6_len + 4 + (h6_len & 1);
	if (cap < total) return -1;
	memcpy(dst, "DMA@", 4);
	wr_u32(dst + 4, (HCU_LINK_DATATYPE << 24) | (uint32_t)h6_len);
	memcpy(dst + 8, h6, (size_t)h6_len);
	memcpy(dst + 8 + h6_len, "CMPH", 4);
	if (h6_len & 1) dst[8 + h6_len + 4] = 0;
	return total;
}

int hcu_link_usb_pull(uint8_t *buf, int *len, uint8_t *h6, int h6_cap)
{
	int i, size, end;
	if (!buf || !len || *len < 0) return -1;
	for (i = 0; i + 4 <= *len; ++i) {
		if (memcmp(buf + i, "DMA@", 4) == 0) break;
	}
	if (i > 0) {
		memmove(buf, buf + i, (size_t)(*len - i));
		*len -= i;
	}
	if (*len < 8) return 0;
	size = (int)(rd_u32(buf + 4) & 0xffffffu);
	if ((rd_u32(buf + 4) >> 24) != HCU_LINK_DATATYPE || size < 8 || size > HCU_LINK_PACKET_MAX) {
		memmove(buf, buf + 4, (size_t)(*len - 4));
		*len -= 4;
		return -1;
	}
	if (*len < 8 + size + 4) return 0;
	if (memcmp(buf + 8 + size, "CMPH", 4) == 0) {
		end = 8 + size + 4;
		/* libdragon writes the odd-length pad after CMPH. */
		if ((size & 1) && end < *len && buf[end] == 0) end++;
	} else if ((size & 1) && *len >= 8 + size + 1 + 4 &&
		memcmp(buf + 8 + size + 1, "CMPH", 4) == 0)
		end = 8 + size + 5; /* computer form: pad byte before CMPH */
	else {
		memmove(buf, buf + 4, (size_t)(*len - 4));
		*len -= 4;
		return -1;
	}
	if (h6 && h6_cap >= size) memcpy(h6, buf + 8, (size_t)size);
	memmove(buf, buf + end, (size_t)(*len - end));
	*len -= end;
	return size;
}

static int queue_packet(const uint8_t *packet, int len)
{
	if (s_out_count >= 8 || len <= 0 || len > HCU_LINK_PACKET_MAX) {
		if (s_out_count >= 8) s_stats.tx_dropped++;
		return -1;
	}
	memcpy(s_out[s_out_tail], packet, (size_t)len);
	s_out_len[s_out_tail] = len;
	s_out_tail = (s_out_tail + 1) & 7;
	s_out_count++;
	if ((uint32_t)s_out_count > s_stats.tx_depth_max) s_stats.tx_depth_max = (uint32_t)s_out_count;
	s_tx_seq++;
	return 0;
}

static int queue_encoded(int type, const uint8_t *payload, int payload_len)
{
	uint8_t packet[HCU_LINK_PACKET_MAX];
	int n = hcu_link_encode(packet, (int)sizeof packet, type, payload, payload_len, s_tx_seq);
	if (n < 0) return -1;
	return queue_packet(packet, n);
}

int hcu_link_encode_hello(uint8_t *dst, int cap, const char *build, uint16_t seq)
{
	uint8_t payload[64];
	int n;
	payload[0] = HCU_LINK_VERSION;
	n = hcu_link_put_string(payload + 1, (int)sizeof payload - 1, build ? build : "ps2");
	if (n < 0) return -1;
	return hcu_link_encode(dst, cap, HCU_LINK_HELLO, payload, 1 + n, seq);
}

int hcu_link_encode_input(uint8_t *dst, int cap, uint32_t frame, uint16_t seq)
{
	uint8_t payload[5];
	wr_u32(payload, frame);
	payload[4] = 0;
	return hcu_link_encode(dst, cap, HCU_LINK_INPUT, payload, 5, seq);
}

int hcu_link_encode_list(uint8_t *dst, int cap, uint16_t seq)
{
	return hcu_link_encode(dst, cap, HCU_LINK_LIST, NULL, 0, seq);
}

int hcu_link_encode_join(uint8_t *dst, int cap, uint32_t id, uint16_t seq)
{
	uint8_t payload[4];
	wr_u32(payload, id);
	return hcu_link_encode(dst, cap, HCU_LINK_JOIN, payload, 4, seq);
}

int hcu_link_encode_leave(uint8_t *dst, int cap, uint16_t seq)
{
	return hcu_link_encode(dst, cap, HCU_LINK_LEAVE, NULL, 0, seq);
}

int hcu_link_encode_name(uint8_t *dst, int cap, const char *name, uint16_t seq)
{
	uint8_t payload[16];
	int n = hcu_link_put_string(payload, (int)sizeof payload, name ? name : "");
	if (n < 0) return -1;
	return hcu_link_encode(dst, cap, HCU_LINK_NAME, payload, n, seq);
}

int hcu_link_encode_control(uint8_t *dst, int cap, const hcu_link_control *c, uint16_t seq)
{
	uint8_t payload[36];
	if (!c) return -1;
	memset(payload, 0, sizeof payload);
	wr_u32(payload, c->tick);
	payload[4] = c->local_player;
	wr_u32(payload + 5, c->flags);
	wr_f32(payload + 9, c->yaw);
	wr_f32(payload + 13, c->pitch);
	wr_f32(payload + 17, c->throttle_i);
	wr_f32(payload + 21, c->throttle_j);
	wr_f32(payload + 25, c->trigger);
	payload[29] = (uint8_t)c->weapon;
	payload[30] = (uint8_t)c->grenade;
	payload[31] = (uint8_t)c->zoom;
	wr_u32(payload + 32, c->view_tick);
	return hcu_link_encode(dst, cap, HCU_LINK_CONTROL, payload, 36, seq);
}

const char *hcu_link_kind_label(int kind)
{
	switch (kind) {
	case HCU_LINK_KIND_LAN: return "LAN";
	case HCU_LINK_KIND_CHUPA: return "CHUPA";
	case HCU_LINK_KIND_OPENCE: return "OPENCE";
	case HCU_LINK_KIND_EITHER: return "CH-OCE";
	default: return "";
	}
}

int hcu_link_parse_games(const uint8_t *payload, int len, hcu_link_game *out, int cap)
{
	int count, i, at, used;
	if (!payload || len < 1 || !out || cap < 1) return -1;
	count = payload[0];
	if (count > cap) count = cap;
	at = 1;
	for (i = 0; i < count; ++i) {
		if (at + 6 > len) return i;
		memset(&out[i], 0, sizeof out[i]);
		out[i].id = rd_u32(payload + at);
		out[i].players = payload[at + 4];
		out[i].most = payload[at + 5];
		out[i].kind = HCU_LINK_KIND_UNKNOWN;
		out[i].ping = -1;
		at += 6;
		if (rd_str(payload + at, len - at, &used, out[i].name, (int)sizeof out[i].name, 0))
			return i;
		at += used;
		if (rd_str(payload + at, len - at, &used, out[i].map, (int)sizeof out[i].map, 1))
			return i;
		at += used;
		if (rd_str(payload + at, len - at, &used, out[i].game_type, (int)sizeof out[i].game_type, 0))
			return i;
		at += used;
	}
	/* v0.6.8 appends one kind byte per game. A v0.6.6 list simply ends. */
	for (i = 0; i < count && at < len; ++i, ++at) {
		uint8_t kind = payload[at];
		out[i].kind = kind <= HCU_LINK_KIND_EITHER ? kind : HCU_LINK_KIND_UNKNOWN;
	}
	for (i = 0; i < count && at < len; ++i, ++at)
		out[i].engine = payload[at];
	for (i = 0; i < count && at < len; ++i, ++at)
		out[i].teams = payload[at] ? 1u : 0u;
	/* The ping follows as two arrays (high bytes, then low bytes); 0xFFFF is not known. */
	if (at + 2 * count <= len) {
		for (i = 0; i < count; ++i) {
			unsigned ms = (unsigned)payload[at + i] << 8 | payload[at + count + i];
			out[i].ping = ms == 0xFFFFu ? (int16_t)-1 : (int16_t)(ms > 9999u ? 9999u : ms);
		}
		at += 2 * count;
		/* then the region, six arrays of one character per game */
		if (at + 6 * count <= len) {
			int c;
			for (c = 0; c < 6; ++c)
				for (i = 0; i < count; ++i)
					out[i].region[c] = (char)payload[at + c * count + i];
			for (i = 0; i < count; ++i)
				out[i].region[6] = '\0';
		}
	}
	return count;
}

int hcu_link_parse_load(const uint8_t *payload, int len, char *map, int map_cap,
	int *teams, int *team, char *token, int token_cap)
{
	int used, at = 0;
	if (rd_str(payload, len, &used, map, map_cap, 1)) return -1;
	at = used;
	if (rd_str(payload + at, len - at, &used, s_load_mode, (int)sizeof s_load_mode, 0)) return -1;
	at += used;
	if (at + 2 > len) return -1;
	if (teams) *teams = payload[at] ? 1 : 0;
	if (team) *team = payload[at + 1];
	at += 2;
	if (token && token_cap > 0) token[0] = '\0';
	s_load_engine = 0;
	if (at < len) {
		char tok[40];
		if (rd_str(payload + at, len - at, &used, tok, (int)sizeof tok, 1)) return -1;
		at += used;
		if (token && token_cap > 0) {
			strncpy(token, tok, (size_t)token_cap - 1);
			token[token_cap - 1] = '\0';
		}
	}
	if (at < len) s_load_engine = payload[at];
	return 0;
}

static void note_score_marks(const hcu_link_score *rows, int count)
{
	int i, ace = 0, ps2 = 0, ace_score = 0;
	for (i = 0; i < count; ++i) {
		if (strcmp(rows[i].name, "ACE") == 0) {
			ace = 1;
			ace_score = (int)rows[i].score;
		}
		if (strcmp(rows[i].name, "PS2") == 0) ps2 = 1;
	}
	if (ace && ps2 && ace_score == 0) s_score_marks |= 1;
	if (ace && ace_score >= 2) s_score_marks |= 2;
	if (!ace && ps2 && count >= 1) s_score_marks |= 4;
}

static int parse_scores(const uint8_t *payload, int len)
{
	int count, i, at, used;
	hcu_link_score rows[HCU_LINK_SCORE_MAX];
	if (!payload || len < 1) return -1;
	count = payload[0];
	if (count > HCU_LINK_SCORE_MAX) return -1;
	at = 1;
	memset(rows, 0, sizeof rows);
	for (i = 0; i < count; ++i) {
		if (rd_str(payload + at, len - at, &used, rows[i].name, (int)sizeof rows[i].name, 0))
			return -1;
		at += used;
		if (at + 4 + 1 + 1 + 12 > len) return -1;
		rows[i].score = (int32_t)rd_u32(payload + at);
		at += 4;
		rows[i].team = payload[at++];
		rows[i].local = payload[at++] & 1u;
		rows[i].x = rd_f32(payload + at);
		rows[i].y = rd_f32(payload + at + 4);
		rows[i].z = rd_f32(payload + at + 8);
		at += 12;
	}
	memcpy(s_scores, rows, sizeof rows);
	s_score_count = count;
	s_scores_valid = 1;
	note_score_marks(rows, count);
	printf("HALO_PS2_LOCAL scoreboard count=%d\n", count);
	for (i = 0; i < count; ++i)
		printf("HALO_PS2_LOCAL scoreboard name=%s score=%d local=%d\n",
			rows[i].name, (int)rows[i].score, (int)rows[i].local);
	fflush(stdout);
	return 0;
}

static int skip_view_prefix(const uint8_t *p, int len, int *at, float *health, float *shields)
{
	int used, clusters, words;
	char ignored[8];
	if (*at + 1 + 12 + 6 + 6 + 4 + 2 > len) return -1;
	*at += 1 + 12 + 6 + 6 + 4;
	clusters = rd_u16(p + *at);
	*at += 2;
	words = (clusters + 31) / 32;
	if (clusters > 1024) words = (clusters + 31) / 32;
	if (*at + words * 4 > len) return -1;
	*at += words * 4;
	if (*at + 1 + 1 + 2 > len) return -1;
	*at += 1;
	if (health) *health = p[*at] / 255.f;
	*at += 1;
	if (shields) *shields = rd_u16(p + *at) / 1000.f;
	*at += 2;
	if (rd_str(p + *at, len - *at, &used, ignored, (int)sizeof ignored, 0)) return -1;
	*at += used;
	if (*at + 2 + 2 + 1 + 1 + 1 > len) return -1;
	*at += 2 + 2 + 1 + 1 + 1;
	return 0;
}

int hcu_link_parse_self(const uint8_t *payload, int len, hcu_link_self *self,
	float *health, float *shields)
{
	int views, at = 4;
	if (!payload || len < 5 || !self) return -1;
	memset(self, 0, sizeof *self);
	self->applied_tick = 0xffffffffu;
	views = payload[4];
	if (views < 1) return -1;
	at = 5;
	if (skip_view_prefix(payload, len, &at, health, shields)) return -1;
	if (at + 4 + 1 + 12 + 12 + 4 + 4 > len) return -1;
	self->applied_tick = rd_u32(payload + at);
	self->alive = payload[at + 4] & 1;
	self->in_vehicle = (payload[at + 4] & 2) != 0;
	self->x = rd_f32(payload + at + 5);
	self->y = rd_f32(payload + at + 9);
	self->z = rd_f32(payload + at + 13);
	self->vx = rd_f32(payload + at + 17);
	self->vy = rd_f32(payload + at + 21);
	self->vz = rd_f32(payload + at + 25);
	self->yaw = rd_f32(payload + at + 29);
	self->pitch = rd_f32(payload + at + 33);
	return 0;
}

/* Fixed-size state of the companion's admitted OpenCE player. */
static int parse_companion_self(const uint8_t *payload, int len, hcu_link_self *self)
{
	float values[10];
	int i;
	if (!payload || len != 45 || !self || (payload[4] & ~3u)) return -1;
	for (i = 0; i < 10; ++i) {
		values[i] = rd_f32(payload + 5 + i * 4);
		if (!isfinite(values[i])) return -1;
	}
	if (values[8] < 0.f || values[9] < 0.f) return -1;
	memset(self, 0, sizeof *self);
	self->applied_tick = rd_u32(payload);
	self->alive = (payload[4] & 1) != 0;
	self->in_vehicle = (payload[4] & 2) != 0;
	self->x = values[0]; self->y = values[1]; self->z = values[2];
	self->vx = values[3]; self->vy = values[4]; self->vz = values[5];
	self->yaw = values[6]; self->pitch = values[7];
	self->health = values[8]; self->shields = values[9];
	return 0;
}

void hcu_link_reset(void)
{
	char resume[sizeof s_resume];
	memcpy(resume, s_resume, sizeof resume);
	s_rx_seq_valid = 0; /* a new connection numbers its packets afresh; the counters stay cumulative */
	s_state = HCU_LINK_IDLE;
	s_status[0] = '\0';
	s_game_count = 0;
	s_player_count = 0;
	s_player_serial = 0;
	s_world_object_count = 0;
	s_world_object_serial = 0;
	memset(&s_damage, 0, sizeof s_damage);
	s_sound_head = s_sound_count = 0;
	s_aim_level = 0.f;
	s_control_count = 0;
	s_control_serial = 0;
	s_aim_count = 0;
	memset(&s_loadout, 0, sizeof s_loadout);
	s_load_pending = 0;
	s_load_mode[0] = '\0';
	s_load_engine = 0;
	s_load_token[0] = '\0';
	s_score_count = 0;
	s_scores_valid = 0;
	s_score_marks = 0;
	s_self_valid = 0;
	s_lobby = 0;
	s_tx_seq = 0;
	s_out_head = s_out_tail = s_out_count = 0;
	memset(&s_self, 0, sizeof s_self);
	memset(s_scores, 0, sizeof s_scores);
	memset(s_players, 0, sizeof s_players);
	memset(s_world_objects, 0, sizeof s_world_objects);
	memcpy(s_resume, resume, sizeof s_resume);
}

void hcu_link_set_resume(const char *token)
{
	if (!token || !token[0]) {
		s_resume[0] = '\0';
		return;
	}
	strncpy(s_resume, token, sizeof s_resume - 1);
	s_resume[sizeof s_resume - 1] = '\0';
}

const char *hcu_link_resume(void) { return s_resume; }

void hcu_link_set_status(const char *text)
{
	if (!text) {
		s_status[0] = '\0';
		return;
	}
	strncpy(s_status, text, sizeof s_status - 1);
	s_status[sizeof s_status - 1] = '\0';
}

enum hcu_link_state hcu_link_state(void) { return s_state; }
const char *hcu_link_status(void) { return s_status; }

int hcu_link_games(const hcu_link_game **games)
{
	if (games) *games = s_games;
	return s_state == HCU_LINK_CONNECTED ? s_game_count : 0;
}

int hcu_link_take_load(char *map, int map_cap, int *teams, int *team)
{
	if (!s_load_pending) return 0;
	s_load_pending = 0;
	if (map && map_cap > 0) {
		strncpy(map, s_load_map, (size_t)map_cap - 1);
		map[map_cap - 1] = '\0';
	}
	if (teams) *teams = s_load_teams;
	if (team) *team = s_load_team;
	return 1;
}

const char *hcu_link_load_mode(void) { return s_load_mode; }

const char *hcu_link_load_token(void) { return s_load_token; }
unsigned hcu_link_load_engine(void) { return s_load_engine; }

int hcu_link_score_count(void)
{
	return s_scores_valid ? s_score_count : 0;
}

int hcu_link_score_marks(void) { return s_score_marks; }

int hcu_link_score_at(int index, char *name, int cap, int *score, int *local_player)
{
	if (!s_scores_valid || index < 0 || index >= s_score_count) return 0;
	if (name && cap > 0) {
		strncpy(name, s_scores[index].name, (size_t)cap - 1);
		name[cap - 1] = '\0';
	}
	if (score) *score = (int)s_scores[index].score;
	if (local_player) *local_player = s_scores[index].local ? 1 : 0;
	return 1;
}

int hcu_link_score_pose(int index, float *x, float *y, float *z)
{
	if (!s_scores_valid || index < 0 || index >= s_score_count) return 0;
	if (x) *x = s_scores[index].x;
	if (y) *y = s_scores[index].y;
	if (z) *z = s_scores[index].z;
	return 1;
}

int hcu_link_latest_self(hcu_link_self *self)
{
	if (!s_self_valid || !self) return 0;
	*self = s_self;
	return 1;
}

int hcu_link_in_lobby(void) { return s_lobby; }

uint32_t hcu_link_player_tick(void)
{
	return s_player_tick;
}

int hcu_link_player_snapshot(uint32_t *serial, const hcu_link_player_state **players)
{
	if (serial) *serial = s_player_serial;
	if (players) *players = s_players;
	return s_player_count;
}

int hcu_link_world_snapshot(uint32_t *serial, const hcu_link_world_object **objects)
{
	if (serial) *serial = s_world_object_serial;
	if (objects) *objects = s_world_objects;
	return s_world_object_count;
}

static int ingest_world_objects(const uint8_t *payload, int len)
{
	hcu_link_world_object next[HCU_LINK_WORLD_OBJECTS_MAX];
	uint32_t serial;
	int count, i, at = 5;
	if (!payload || len < 5) return -1;
	serial = rd_u32(payload);
	count = payload[4];
	/* Record: identity, definition, type/flags and seven finite floats. */
	if (count > HCU_LINK_WORLD_OBJECTS_MAX || len != 5 + count * 44 ||
		(s_world_object_serial && (int32_t)(serial - s_world_object_serial) <= 0)) return -1;
	memset(next, 0, sizeof next);
	for (i = 0; i < count; ++i, at += 44) {
		int j;
		next[i].id = rd_u32(payload + at);
		next[i].generation = rd_u32(payload + at + 4);
		next[i].definition = rd_u32(payload + at + 8);
		next[i].type = rd_u16(payload + at + 12);
		next[i].flags = rd_u16(payload + at + 14);
		next[i].x = rd_f32(payload + at + 16);
		next[i].y = rd_f32(payload + at + 20);
		next[i].z = rd_f32(payload + at + 24);
		next[i].yaw = rd_f32(payload + at + 28);
		next[i].scale = rd_f32(payload + at + 32);
		next[i].health = rd_f32(payload + at + 36);
		next[i].shields = rd_f32(payload + at + 40);
		if (next[i].id == 0xffffffffu || next[i].definition == 0xffffffffu ||
			!isfinite(next[i].x) || !isfinite(next[i].y) || !isfinite(next[i].z) ||
			!isfinite(next[i].yaw) || !isfinite(next[i].scale) || next[i].scale <= 0.f ||
			!isfinite(next[i].health) || !isfinite(next[i].shields)) return -1;
		for (j = 0; j < i; ++j)
			if (next[i].id == next[j].id && next[i].generation == next[j].generation) return -1;
	}
	memcpy(s_world_objects, next, (size_t)count * sizeof next[0]);
	s_world_object_count = count;
	s_world_object_serial = serial;
	return 0;
}

int hcu_link_parse_loadout(const uint8_t *payload, int len, hcu_link_loadout *out)
{
	hcu_link_loadout l;
	int i;
	if (!payload || !out || len != 55) return -1;
	memset(&l, 0, sizeof l);
	l.serial = rd_u32(payload);
	l.current = (int8_t)payload[4];
	l.grenades[0] = payload[5];
	l.grenades[1] = payload[6];
	if (!l.serial || l.current < -1 || l.current > 3) return -1;
	for (i = 0; i < 4; ++i) {
		const uint8_t *row = payload + 7 + i * 12;
		l.slot[i].definition = rd_u32(row);
		l.slot[i].loaded = (int16_t)rd_u16(row + 4);
		l.slot[i].total = (int16_t)rd_u16(row + 6);
		l.slot[i].heat = rd_f32(row + 8);
		if (!isfinite(l.slot[i].heat) || l.slot[i].loaded < 0 || l.slot[i].total < 0) return -1;
	}
	*out = l;
	return 0;
}

int hcu_link_take_loadout(uint32_t *seen, hcu_link_loadout *out)
{
	if (!seen || !out || !s_loadout.serial || s_loadout.serial == *seen) return 0;
	*seen = s_loadout.serial;
	*out = s_loadout;
	return 1;
}

int hcu_link_parse_damage(const uint8_t *payload, int len, hcu_link_damage *out)
{
	hcu_link_damage d;
	if (!payload || !out || len != 29) return -1;
	d.serial = rd_u32(payload);
	d.definition = rd_u32(payload + 4);
	d.scale = rd_f32(payload + 8);
	d.total_damage = rd_f32(payload + 12);
	d.dx = rd_f32(payload + 16);
	d.dy = rd_f32(payload + 20);
	d.dz = rd_f32(payload + 24);
	d.indicators = (uint8_t)(payload[28] & 15u);
	if (!d.serial || d.definition == 0xffffffffu || !isfinite(d.scale) || !isfinite(d.total_damage) ||
		!isfinite(d.dx) || !isfinite(d.dy) || !isfinite(d.dz)) return -1;
	*out = d;
	return 0;
}

int hcu_link_parse_controls(const uint8_t *payload, int len, hcu_link_player_control *out, int max)
{
	int count, i;
	if (!payload || !out || len < 1) return -1;
	count = payload[0];
	if (count > max || len != 1 + count * 24) return -1;
	for (i = 0; i < count; ++i) {
		const uint8_t *row = payload + 1 + i * 24;
		hcu_link_player_control c;
		c.unit_id = rd_u32(row);
		c.weapon_hash = rd_u32(row + 4);
		c.control_flags = (uint16_t)((row[8] << 8) | row[9]);
		c.throttle_i = (int8_t)row[10];
		c.throttle_j = (int8_t)row[11];
		c.yaw = (float)(int16_t)((row[12] << 8) | row[13]) / 8192.f;
		c.pitch = (float)(int16_t)((row[14] << 8) | row[15]) / 8192.f;
		c.trigger = row[16];
		c.weapon_slot = (int8_t)row[17];
		c.grenade_slot = (int8_t)row[18];
		c.anim_state = (int8_t)row[19];
		c.aiming_speed = (int8_t)row[20];
		c.bits = row[21];
		c.zoom = row[22];
		if (c.unit_id == 0xffffffffu) return -1;
		out[i] = c;
	}
	return count;
}

int hcu_link_player_controls(uint32_t *serial, const hcu_link_player_control **rows)
{
	if (serial) *serial = s_control_serial;
	if (rows) *rows = s_controls;
	return s_control_count;
}

int hcu_link_parse_aim(const uint8_t *payload, int len, float *level)
{
	if (!payload || !level || len != 2) return -1;
	*level = payload[0] >= 255 ? 1.f : (float)payload[0] / 254.f;
	if (*level > 0.999f && payload[0] != 255) *level = 0.999f;
	return 0;
}

uint32_t hcu_link_aim(float *level)
{
	if (level) *level = s_aim_level;
	return s_aim_count;
}

int hcu_link_parse_sound(const uint8_t *payload, int len, hcu_link_sound *out, int max)
{
	int count, i;
	if (!payload || !out || len < 1) return -1;
	count = payload[0];
	if (count > max || len != 1 + count * 32) return -1;
	for (i = 0; i < count; ++i) {
		const uint8_t *row = payload + 1 + i * 32;
		hcu_link_sound s;
		s.definition = rd_u32(row);
		s.kind = row[4]; s.scale = row[5]; s.alternate = (uint8_t)(row[6] & 1u);
		s.source = rd_u32(row + 8);
		s.x = rd_f32(row + 12); s.y = rd_f32(row + 16); s.z = rd_f32(row + 20);
		s.fade = rd_f32(row + 24);
		s.tick = rd_u32(row + 28);
		if (s.kind > HCU_LINK_SOUND_STOP || !s.definition || s.definition == 0xffffffffu ||
			!isfinite(s.x) || !isfinite(s.y) || !isfinite(s.z) || !isfinite(s.fade) || s.fade < 0.f || s.fade > 60.f)
			return -1;
		out[i] = s;
	}
	return count;
}

int hcu_link_take_sound(hcu_link_sound *out)
{
	if (!out || !s_sound_count) return 0;
	*out = s_sound_queue[s_sound_head];
	s_sound_head = (s_sound_head + 1u) % HCU_LINK_SOUND_QUEUE;
	--s_sound_count;
	return 1;
}

int hcu_link_take_damage(uint32_t *seen, hcu_link_damage *out)
{
	if (!seen || !out || !s_damage.serial || s_damage.serial == *seen) return 0;
	*seen = s_damage.serial;
	*out = s_damage;
	return 1;
}

static int ingest_players(const uint8_t *payload, int len)
{
	hcu_link_player_state next[HCU_LINK_PLAYERS_MAX];
	uint32_t serial, tick;
	int n, i, at = 9;
	if (!payload || len < 9) return -1;
	serial = rd_u32(payload);
	n = payload[4];
	tick = rd_u32(payload + 5);
	if (n > HCU_LINK_PLAYERS_MAX || len != 9 + n * 36 ||
		(s_player_serial && (int32_t)(serial - s_player_serial) <= 0)) return -1;
	memset(next, 0, sizeof next);
	for (i = 0; i < n; ++i, at += 36) {
		int j;
		next[i].player_id = rd_u32(payload + at + 32);
		next[i].unit_id = rd_u32(payload + at);
		next[i].alive = payload[at + 4] & 1u;
		next[i].local = (payload[at + 4] >> 1) & 1u;
		next[i].team = payload[at + 5];
		next[i].armor_rgb565 = (uint16_t)((unsigned)payload[at + 6] << 8 | payload[at + 7]);
		next[i].x = rd_f32(payload + at + 8);
		next[i].y = rd_f32(payload + at + 12);
		next[i].z = rd_f32(payload + at + 16);
		next[i].yaw = rd_f32(payload + at + 20);
		next[i].health = rd_f32(payload + at + 24);
		next[i].shields = rd_f32(payload + at + 28);
		if (!isfinite(next[i].x) || !isfinite(next[i].y) || !isfinite(next[i].z) ||
			!isfinite(next[i].yaw) || !isfinite(next[i].health) || !isfinite(next[i].shields)) return -1;
		for (j = 0; j < i; ++j)
			if ((next[i].player_id && next[i].player_id == next[j].player_id) ||
				(next[i].unit_id == next[j].unit_id && next[i].alive)) return -1;
	}
	memcpy(s_players, next, (size_t)n * sizeof next[0]);
	s_player_count = n;
	s_player_serial = serial;
	s_player_tick = tick;
	return 0;
}

int hcu_link_ingest(int type, const uint8_t *payload, int len)
{
	s_stats.packets++;
	if (s_state == HCU_LINK_IDLE) s_state = HCU_LINK_WAITING;
	if (type == HCU_LINK_WELCOME) {
		s_state = HCU_LINK_CONNECTED;
		s_status[0] = '\0';
		return 0;
	}
	if (s_state != HCU_LINK_CONNECTED) return 0;
	if (type == HCU_LINK_STATUS) {
		int used;
		if (rd_str(payload, len, &used, s_status, (int)sizeof s_status, 0))
			s_status[0] = '\0';
		else if (s_status[0])
			printf("HALO_PS2_LOCAL link-status %s\n", s_status);
	} else if (type == HCU_LINK_GAMES) {
		int n = hcu_link_parse_games(payload, len, s_games, HCU_LINK_GAMES_MAX);
		int i;
		s_game_count = n < 0 ? 0 : n;
		printf("HALO_PS2_LOCAL link-games count=%d\n", s_game_count);
		for (i = 0; i < s_game_count; i++)
			printf("HALO_PS2_LOCAL link-game id=%u name=%s map=%s mode=%s players=%u/%u\n",
				s_games[i].id, s_games[i].name, s_games[i].map, s_games[i].game_type,
				s_games[i].players, s_games[i].most);
	} else if (type == HCU_LINK_LOAD) {
		s_load_pending = 0;
		s_load_token[0] = '\0';
		s_load_mode[0] = '\0';
		s_load_engine = 0;
		if (hcu_link_parse_load(payload, len, s_load_map, (int)sizeof s_load_map,
			&s_load_teams, &s_load_team, s_load_token, (int)sizeof s_load_token) == 0)
			s_load_pending = 1;
	} else if (type == HCU_LINK_FRAME) {
		float health = 0.f, shields = 0.f;
		hcu_link_self self;
		if (hcu_link_parse_self(payload, len, &self, &health, &shields) == 0) {
			self.health = health;
			self.shields = shields;
			if (!s_self_valid || self.serial != 0xffffffffu)
				self.serial = s_self.serial + 1u;
			s_self = self;
			s_self_valid = 1;
			s_stats.self_packets++;
		}
	} else if (type == HCU_LINK_SELF) {
		hcu_link_self self;
		if (parse_companion_self(payload, len, &self) == 0) {
			self.serial = s_self.serial + 1u;
			s_self = self;
			s_self_valid = 1;
			s_stats.self_packets++;
		}
	} else if (type == HCU_LINK_ENDED) {
		s_load_pending = 0;
		s_lobby = 0;
		strncpy(s_status, "THE GAME IS OVER", sizeof s_status);
		s_status[sizeof s_status - 1] = '\0';
	} else if (type == HCU_LINK_SCORES && payload && len >= 1) {
		if (parse_scores(payload, len) != 0 && len == 1)
			s_lobby = (payload[0] & 4) != 0 && (payload[0] & 2) == 0;
	} else if (type == HCU_LINK_OBJECTS) {
		if (ingest_players(payload, len) == 0) s_stats.player_tables++;
		else s_stats.rejected++;
	} else if (type == HCU_LINK_WORLD_OBJECTS) {
		if (ingest_world_objects(payload, len) == 0) s_stats.world_tables++;
		else s_stats.rejected++;
	} else if (type == HCU_LINK_LOADOUT) {
		hcu_link_loadout l;
		if (hcu_link_parse_loadout(payload, len, &l) == 0 &&
			(!s_loadout.serial || (int32_t)(l.serial - s_loadout.serial) > 0)) s_loadout = l;
	} else if (type == HCU_LINK_PLAYER_CONTROL) {
		hcu_link_player_control rows[HCU_LINK_CONTROLS_MAX];
		int n = hcu_link_parse_controls(payload, len, rows, HCU_LINK_CONTROLS_MAX);
		if (n >= 0) {
			memcpy(s_controls, rows, (size_t)n * sizeof rows[0]);
			s_control_count = n;
			++s_control_serial;
			s_stats.control_tables++;
		}
	} else if (type == HCU_LINK_AIM) {
		float level;
		if (!hcu_link_parse_aim(payload, len, &level)) { s_aim_level = level; ++s_aim_count; }
	} else if (type == HCU_LINK_SOUND) {
		hcu_link_sound rows[48];
		int n = hcu_link_parse_sound(payload, len, rows, 48), i;
		s_stats.sound_packets++;
		for (i = 0; i < n; ++i) {
			if (s_sound_count == HCU_LINK_SOUND_QUEUE) {
				s_sound_head = (s_sound_head + 1u) % HCU_LINK_SOUND_QUEUE;
				--s_sound_count;
			}
			s_sound_queue[(s_sound_head + s_sound_count++) % HCU_LINK_SOUND_QUEUE] = rows[i];
		}
	} else if (type == HCU_LINK_DAMAGE) {
		hcu_link_damage d;
		if (hcu_link_parse_damage(payload, len, &d) == 0 &&
			(!s_damage.serial || (int32_t)(d.serial - s_damage.serial) > 0)) s_damage = d;
	}
	return 0;
}

void hcu_link_queue_hello(const char *build)
{
	uint8_t payload[96];
	int n, extra = 0;
	payload[0] = HCU_LINK_VERSION;
	n = hcu_link_put_string(payload + 1, (int)sizeof payload - 1, build ? build : "ps2");
	if (n > 0 && s_resume[0]) {
		extra = hcu_link_put_string(payload + 1 + n, (int)sizeof payload - 1 - n, s_resume);
		if (extra < 0) extra = 0;
	}
	if (n > 0) queue_encoded(HCU_LINK_HELLO, payload, 1 + n + extra);
	if (s_state == HCU_LINK_IDLE) s_state = HCU_LINK_WAITING;
}

void hcu_link_queue_list(void) { queue_encoded(HCU_LINK_LIST, NULL, 0); }
void hcu_link_queue_join(uint32_t id)
{
	uint8_t payload[4];
	wr_u32(payload, id);
	queue_encoded(HCU_LINK_JOIN, payload, 4);
}
void hcu_link_queue_leave(void) { queue_encoded(HCU_LINK_LEAVE, NULL, 0); }
void hcu_link_queue_name(const char *name)
{
	uint8_t payload[16];
	int n = hcu_link_put_string(payload, (int)sizeof payload, name ? name : "");
	if (n > 0) queue_encoded(HCU_LINK_NAME, payload, n);
}
void hcu_link_queue_input(uint32_t frame)
{
	uint8_t payload[5];
	wr_u32(payload, frame);
	payload[4] = 0;
	queue_encoded(HCU_LINK_INPUT, payload, 5);
}
void hcu_link_queue_control(const hcu_link_control *c)
{
	uint8_t payload[36];
	int tail, n;
	if (!c) return;
	memset(payload, 0, sizeof payload);
	wr_u32(payload, c->tick);
	payload[4] = c->local_player;
	wr_u32(payload + 5, c->flags);
	wr_f32(payload + 9, c->yaw);
	wr_f32(payload + 13, c->pitch);
	wr_f32(payload + 17, c->throttle_i);
	wr_f32(payload + 21, c->throttle_j);
	wr_f32(payload + 25, c->trigger);
	payload[29] = (uint8_t)c->weapon;
	payload[30] = (uint8_t)c->grenade;
	payload[31] = (uint8_t)c->zoom;
	wr_u32(payload + 32, c->view_tick);
	/* Only the latest unsent pad state matters. Keep the reliable HELLO,
	 * LIST, JOIN and LEAVE packets ahead of it when the socket backs up. */
	if (s_out_count > 0) {
		tail = (s_out_tail + 7) & 7;
		if (s_out[tail][3] == HCU_LINK_CONTROL) {
			uint16_t seq = rd_u16(s_out[tail] + 6);
			/* The replaced control never left: keep its button flags, so a press that began and ended between two
			 * sends (a jump, a melee, a grenade) still reaches the companion once. Held buttons repeat for one
			 * packet at most. */
			wr_u32(payload + 5, rd_u32(s_out[tail] + HCU_LINK_HEADER_SIZE + 5) | c->flags);
			n = hcu_link_encode(s_out[tail], HCU_LINK_PACKET_MAX,
				HCU_LINK_CONTROL, payload, (int)sizeof payload, seq);
			if (n > 0) s_out_len[tail] = n;
			s_stats.tx_replaced++;
			return;
		}
	}
	queue_encoded(HCU_LINK_CONTROL, payload, (int)sizeof payload);
}

int hcu_link_take_outbound(uint8_t *dst, int cap)
{
	int n;
	if (!dst || s_out_count <= 0) return 0;
	n = s_out_len[s_out_head];
	if (n > cap) return -1;
	memcpy(dst, s_out[s_out_head], (size_t)n);
	s_out_head = (s_out_head + 1) & 7;
	s_out_count--;
	return n;
}
