#include "stream/hcu_link.h"
#include "stream/hcu_boot_diag.h"

#include <string.h>

#if defined(__mips__)

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <kernel.h>
#include <loadfile.h>
#include <netman.h>
#include <ps2ip.h>
#include <sbv_patches.h>
#include <slib.h>
#include <smod.h>
#include <stdio.h>
#include <tcpip.h>

/* Embedded by tools/ee-world.mk from the same SDK images as the passing probe.
 * host: paths are not used; a release boot has no host filesystem. */
extern unsigned char hcu_net_dev9_start[];
extern unsigned int hcu_net_dev9_size;
extern unsigned char hcu_net_netman_start[];
extern unsigned int hcu_net_netman_size;
extern unsigned char hcu_net_smap_start[];
extern unsigned int hcu_net_smap_size;

enum {
	PHASE_IDLE = 0,
	PHASE_MODULES,
	PHASE_LWIP,
	PHASE_LINK,
	PHASE_ADDRESS,
	PHASE_READY,      /* address up, no directory requested (telemetry-only bring-up) */
	PHASE_CONNECT,
	PHASE_CONNECTING,
	PHASE_UP,
	PHASE_FAILED
};

static int s_phase;
static int s_fd = -1;
static int s_lwip_ready;
static int s_loader_ready;
static int s_wait;
static int s_want_connect;
static void (*s_on_stop)(void);
static char s_host[16];
static unsigned s_port;
static uint8_t s_rx[8192];
static int s_rx_len;
static uint8_t s_tx[HCU_LINK_PACKET_MAX + 16];
static int s_tx_len;
static int s_tx_off;

static void link_version_mismatch(void)
{
	printf("HALO_PS2_LOCAL link-net version-mismatch\n");
	hcu_link_reset();
}

static void fail(const char *status)
{
	if (s_fd >= 0) {
		lwip_close(s_fd);
		s_fd = -1;
	}
	s_tx_len = 0;
	s_tx_off = 0;
	s_rx_len = 0;
	printf("HALO_PS2_LOCAL link-net failed status=%s phase=%d wait=%d\n", status ? status : "",
		s_phase, s_wait);
	s_phase = PHASE_FAILED;
	hcu_link_set_status(status);
}

static int resident(const char *name)
{
	smod_mod_info_t info;
	int id = smod_get_mod_by_name(name, &info);
	if (id <= 0 || id > 0xFFFF) return 0;
	/* IRX_ID major is the high byte. A different major is not reloaded:
	 * DEV9 also serves the disk. */
	if ((info.version >> 8) != 2) {
		printf("HALO_PS2_LOCAL link-net module-incompatible name=%s id=%d version=%04x\n",
			name, id, info.version);
		return -1;
	}
	printf("HALO_PS2_LOCAL link-net module-reused name=%s id=%d version=%04x\n",
		name, id, info.version);
	return 1;
}

static int exec_module(const char *name, void *image, unsigned size)
{
	int start = -1;
	int id;
	if (!image || size < 16u) return -1;
	id = SifExecModuleBuffer(image, size, 0, NULL, &start);
	printf("HALO_PS2_LOCAL link-net module-loaded name=%s id=%d start=%d bytes=%u\n",
		name, id, start, size);
	return id > 0 && start == 0 ? 0 : -1;
}

static int ensure(const char *name, void *image, unsigned size)
{
	int have = resident(name);
	if (have < 0) return -1;
	if (have > 0) return 0;
	return exec_module(name, image, size);
}

/* OPL's HDD mode (and its SMB and BDM-ATA modes) puts its own DEV9 driver in its disc driver and registers it as
 * the IOP library "dev9" (1.9, the same table and version ps2sdk's dev9 exports; SMAP imports only functions OPL
 * implements). There the game's disc is on DEV9: ps2sdk's dev9 would turn off every DEV9 device interrupt and take
 * over the dispatcher (dev9_init), cutting the disc off (physical console, 2026-11-18: the menu hung after the
 * loading screen, STAGE 8 "sdr entry not recorded"). OPL fakes a game's own DEV9.IRX load, but by the module name
 * at a Sony-toolchain offset that a ps2sdk image does not match. So when the library is there, NETMAN and SMAP use
 * it and ps2sdk's dev9 is never loaded. On a real disc there is no such library and ps2sdk's dev9 loads. */
static int dev9_library_present(void)
{
	static unsigned char storage[sizeof(slib_exp_lib_t) + 64 * sizeof(void *)] __attribute__((aligned(16)));
	slib_exp_lib_t *library = (slib_exp_lib_t *)storage;
	if (slib_get_exp_lib("dev9", library) <= 0) return 0;
	printf("HALO_PS2_LOCAL link-net dev9-shared version=%04x\n", (unsigned)library->version);
	return 1;
}

static int prepare_loader(void)
{
	int lmb;
	if (s_loader_ready) return 0;
	/* Storage boot may already have applied these. A positive LMB result
	 * means the ROM pattern is already gone, which is not a failure. */
	lmb = sbv_patch_enable_lmb();
	if (lmb < 0 || sbv_patch_disable_prefix_check() != 0) return -1;
	s_loader_ready = 1;
	return 0;
}

static int socket_ready(int writing);

static int bring_lwip(void)
{
	struct ip4_addr ip, mask, gateway;
	t_ip_info info;
	int result;
	if (s_lwip_ready) return 0;
	result = NetManInit();
	printf("HALO_PS2_LOCAL link-net netman result=%d\n", result);
	if (result != 0) return -1;
	memset(&ip, 0, sizeof ip);
	memset(&mask, 0, sizeof mask);
	memset(&gateway, 0, sizeof gateway);
#if defined(HCU_NET_STATIC_IP)
	/* Static address for a PS2 cabled straight to a PC with no DHCP server
	 * (telemetry builds; tools/ee-world.mk WORLD_HCU_TELEMETRY). inet_addr
	 * returns 0 until ps2ipInit has installed lwIP's socket operations into
	 * libcglue, so the stack starts with zero addresses and the static ones
	 * are applied afterwards, the same way DHCP is switched on. */
	result = ps2ipInit(&ip, &mask, &gateway);
	printf("HALO_PS2_LOCAL link-net lwip result=%d\n", result);
	if (result != 0) return -1;
	if (ps2ip_getconfig("sm0", &info) != 1) return -1;
	info.ipaddr.s_addr = inet_addr(HCU_NET_STATIC_IP);
	info.netmask.s_addr = inet_addr(HCU_NET_STATIC_NETMASK);
	info.gw.s_addr = inet_addr(HCU_NET_STATIC_GATEWAY);
	info.dhcp_enabled = 0;
	result = ps2ip_setconfig(&info);
	printf("HALO_PS2_LOCAL link-net static result=%d address=%s\n", result, inet_ntoa(info.ipaddr));
	if (result != 1 || !info.ipaddr.s_addr) return -1;
#else
	/* Zero addresses, then DHCP. PCSX2 Sockets answers DHCP with
	 * 192.0.2.100; that subnet is not applied unless the server offers it.
	 * A real PS2 keeps the router’s address. */
	result = ps2ipInit(&ip, &mask, &gateway);
	printf("HALO_PS2_LOCAL link-net lwip result=%d\n", result);
	if (result != 0) return -1;
	if (ps2ip_getconfig("sm0", &info) != 1) return -1;
	info.dhcp_enabled = 1;
	result = ps2ip_setconfig(&info);
	printf("HALO_PS2_LOCAL link-net dhcp result=%d\n", result);
	if (result != 1) return -1;
#endif
	s_lwip_ready = 1;
	return 0;
}

/* An address the stack can send from: the static one, or a bound DHCP lease. */
static int address_ready(t_ip_info *info)
{
	if (ps2ip_getconfig("sm0", info) != 1 || !info->ipaddr.s_addr) return 0;
#if defined(HCU_NET_STATIC_IP)
	return 1;
#else
	return info->dhcp_status == DHCP_STATE_BOUND;
#endif
}

static int socket_ready(int writing)
{
	fd_set fds;
	struct timeval tv;
	if (s_fd < 0) return 0;
	memset(&tv, 0, sizeof tv);
	FD_ZERO(&fds);
	FD_SET(s_fd, &fds);
	return lwip_select(s_fd + 1, writing ? NULL : &fds, writing ? &fds : NULL, NULL, &tv);
}

static void service_io(void)
{
	int n, reads;
	if (s_fd < 0) return;
	/* Send before any receive. MSG_DONTWAIT keeps a short write from
	 * sitting in lwIP; a zero SO_RCVTIMEO is an infinite wait. */
	for (reads = 0; reads < 8; ++reads) {
		if (s_tx_off >= s_tx_len) {
			uint8_t packet[HCU_LINK_PACKET_MAX];
			int got = hcu_link_take_outbound(packet, (int)sizeof packet);
			if (got <= 0) break;
			s_tx_len = hcu_link_usb_wrap(s_tx, (int)sizeof s_tx, packet, got);
			s_tx_off = 0;
			if (s_tx_len <= 0) break;
		}
		n = lwip_send(s_fd, s_tx + s_tx_off, (size_t)(s_tx_len - s_tx_off), MSG_DONTWAIT);
		if (n > 0) {
			s_tx_off += n;
			continue;
		}
		if (n < 0 && (errno == EWOULDBLOCK || errno == EAGAIN)) {
			hcu_link_stats_note_send_blocked();
			break;
		}
		fail("THE DIRECTORY CLOSED THE LINK");
		return;
	}
	if (s_fd < 0) return;
	if (socket_ready(0) > 0 && s_rx_len < (int)sizeof s_rx) {
		n = lwip_recv(s_fd, s_rx + s_rx_len, sizeof s_rx - (size_t)s_rx_len, MSG_DONTWAIT);
		if (n > 0) {
			s_rx_len += n;
			hcu_link_stats_note_rx((uint32_t)n);
		} else if (n == 0 || (errno != EWOULDBLOCK && errno != EAGAIN)) {
			fail("THE DIRECTORY CLOSED THE LINK");
			return;
		}
	}
	if (s_fd < 0) return;
	for (reads = 0; reads < 8; ++reads) {
		uint8_t packet[HCU_LINK_PACKET_MAX];
		int type = 0, len = 0;
		uint16_t sequence = 0;
		const uint8_t *payload = NULL;
		n = hcu_link_usb_pull(s_rx, &s_rx_len, packet, (int)sizeof packet);
		if (n == 0) break;
		if (n < 0) continue;
		n = hcu_link_decode(packet, n, &type, &payload, &len, &sequence);
		if (n == -2) link_version_mismatch();
		else if (n == 0) {
			hcu_link_stats_note_sequence(sequence);
			hcu_link_ingest(type, payload, len);
		}
	}
}

static int begin_connect(void)
{
	struct sockaddr_in addr;
	const char *host = s_host[0] ? s_host : "192.168.1.224";
	int result;
	if (s_fd >= 0) return 0;
	s_fd = lwip_socket(AF_INET, SOCK_STREAM, 0);
	if (s_fd < 0) return -1;
	if (fcntl(s_fd, F_SETFL, O_NONBLOCK) != 0) return -1;
	{
		struct timeval tv;
		tv.tv_sec = 0;
		tv.tv_usec = 1000;
		(void)lwip_setsockopt(s_fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
		(void)lwip_setsockopt(s_fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
	}
	{
		/* Controls are small and go every frame: Nagle would hold one until the last is acknowledged. */
		int one = 1;
		(void)lwip_setsockopt(s_fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
	}
	memset(&addr, 0, sizeof addr);
	addr.sin_family = AF_INET;
	addr.sin_port = htons((unsigned short)(s_port ? s_port : HCU_LINK_PORT_DEFAULT));
	addr.sin_addr.s_addr = inet_addr(host);
	if (addr.sin_addr.s_addr == 0 || addr.sin_addr.s_addr == 0xffffffffu) return -1;
	result = lwip_connect(s_fd, (struct sockaddr *)&addr, sizeof addr);
	if (result == 0) {
		s_phase = PHASE_UP;
		printf("HALO_PS2_LOCAL link-net connected host=%s port=%u\n", host, s_port);
		service_io();
		return 0;
	}
	if (errno == EINPROGRESS || errno == EWOULDBLOCK) {
		s_phase = PHASE_CONNECTING;
		s_wait = 0;
		return 0;
	}
	return -1;
}

static int poll_connect(void)
{
	int error = 0;
	socklen_t len = sizeof error;
	if (socket_ready(1) == 0) {
		if (++s_wait > 1000) return -1;
		return 0;
	}
	if (lwip_getsockopt(s_fd, SOL_SOCKET, SO_ERROR, &error, &len) != 0 || error)
		return -1;
	s_phase = PHASE_UP;
	s_wait = 0;
	printf("HALO_PS2_LOCAL link-net connected host=%s port=%u\n", s_host, s_port);
	service_io();
	return 0;
}

int hcu_link_net_prepare(void)
{
	/* Load the drivers before the menu's audio client is running. Doing this
	 * later, from the menu thread, has been leaving SMAP inside its link
	 * setup and the screen stops redrawing. */
	int result;
	if (s_lwip_ready) return 0;
	/* boot diagnostics: a hang here names its step on the failure screen */
	hcu_boot_diag_note("net dev9", 0, 0, 0);
	if (prepare_loader() ||
		(!dev9_library_present() && ensure("dev9", hcu_net_dev9_start, hcu_net_dev9_size)))
		return -1;
	hcu_boot_diag_note("net netman", 0, 0, 0);
	if (ensure("Network_Manager", hcu_net_netman_start, hcu_net_netman_size)) return -1;
	hcu_boot_diag_note("net smap", 0, 0, 0);
	if (ensure("SMAP_driver", hcu_net_smap_start, hcu_net_smap_size)) return -1;
	hcu_boot_diag_note("net lwip", 0, 0, 0);
	result = bring_lwip();
	hcu_boot_diag_note("net ready", (unsigned)result, 0, 0);
	return result ? -1 : 0;
}

int hcu_link_net_start(const char *host, unsigned port)
{
	t_ip_info info;
	memset(s_host, 0, sizeof s_host);
	if (host && host[0])
		strncpy(s_host, host, sizeof s_host - 1);
	else
		memcpy(s_host, "192.168.1.224", 14);
	s_port = port ? port : HCU_LINK_PORT_DEFAULT;
	/* A socket that is already up still needs HELLO. Re-entering Online
	 * clears the list, and LIST alone is not a new session. */
	hcu_link_queue_hello("ps2");
	s_want_connect = 1;
	if (s_phase == PHASE_UP && s_fd >= 0) return 0;
	if (s_phase == PHASE_READY) {
		s_phase = PHASE_CONNECT;
		return 0;
	}
	if (s_phase == PHASE_IDLE || s_phase == PHASE_FAILED || s_phase == PHASE_UP) {
		s_wait = 0;
		if (!s_lwip_ready)
			s_phase = PHASE_MODULES;
		else if (address_ready(&info))
			s_phase = PHASE_CONNECT;
		else
			s_phase = PHASE_LINK;
	}
	return 0;
}

void hcu_link_net_disconnect(void)
{
	if (s_fd >= 0) {
		lwip_close(s_fd);
		s_fd = -1;
	}
	s_tx_len = 0;
	s_tx_off = 0;
	s_rx_len = 0;
	s_want_connect = 0;
	if (s_phase == PHASE_UP || s_phase == PHASE_CONNECT || s_phase == PHASE_CONNECTING)
		s_phase = PHASE_IDLE;
}

void hcu_link_net_stop(void)
{
	/* Full shutdown for the LoadExec handoff. The caller then resets the
	 * IOP. Ordinary reconnect uses disconnect and leaves the stack up. */
	hcu_link_net_disconnect();
	if (s_on_stop) s_on_stop();
	if (s_lwip_ready) {
		ps2ipDeinit();
		s_lwip_ready = 0;
	}
	s_loader_ready = 0;
	s_phase = PHASE_IDLE;
}

int hcu_link_net_failed(void)
{
	return s_phase == PHASE_FAILED;
}

void hcu_link_net_pump(void)
{
	int link;
	t_ip_info info;
	if (s_phase == PHASE_IDLE || s_phase == PHASE_FAILED) return;
	if (s_phase == PHASE_UP) {
		service_io();
		return;
	}
	switch (s_phase) {
	case PHASE_MODULES:
		if (prepare_loader() ||
			(!dev9_library_present() && ensure("dev9", hcu_net_dev9_start, hcu_net_dev9_size)) ||
			ensure("Network_Manager", hcu_net_netman_start, hcu_net_netman_size) ||
			ensure("SMAP_driver", hcu_net_smap_start, hcu_net_smap_size)) {
			fail("THE NETWORK DID NOT START");
			return;
		}
		s_phase = PHASE_LWIP;
		return;
	case PHASE_LWIP:
		if (bring_lwip()) {
			fail("THE NETWORK DID NOT START");
			return;
		}
		s_wait = 0;
		s_phase = PHASE_LINK;
		return;
	case PHASE_LINK:
		link = NetManIoctl(NETMAN_NETIF_IOCTL_GET_LINK_STATUS, NULL, 0, NULL, 0);
		if (link == NETMAN_NETIF_ETH_LINK_STATE_UP) {
			s_wait = 0;
			s_phase = PHASE_ADDRESS;
			return;
		}
		if (++s_wait > 1000) fail("THE NETWORK DID NOT START");
		return;
	case PHASE_ADDRESS:
		if (address_ready(&info)) {
			printf("HALO_PS2_LOCAL link-net address=%s dhcp=%d state=%d\n",
				inet_ntoa(info.ipaddr), info.dhcp_enabled, info.dhcp_status);
			s_wait = 0;
			s_phase = s_want_connect ? PHASE_CONNECT : PHASE_READY;
			return;
		}
		if (++s_wait > 1000) fail("THE NETWORK DID NOT START");
		return;
	case PHASE_CONNECT:
		if (begin_connect()) fail("THE DIRECTORY DID NOT ANSWER");
		return;
	case PHASE_CONNECTING:
		if (poll_connect()) fail("THE DIRECTORY DID NOT ANSWER");
		return;
	default:
		return;
	}
}

int hcu_link_net_up(void)
{
	t_ip_info info;
	return s_lwip_ready && s_phase != PHASE_FAILED && s_phase != PHASE_MODULES &&
		s_phase != PHASE_LWIP && s_phase != PHASE_LINK && s_phase != PHASE_ADDRESS &&
		address_ready(&info);
}

void hcu_link_net_pump_until_address(void)
{
	t_ip_info info;
	if (s_phase == PHASE_IDLE) {
		s_wait = 0;
		if (!s_lwip_ready) s_phase = PHASE_MODULES;
		else if (address_ready(&info)) s_phase = PHASE_READY;
		else s_phase = PHASE_LINK;
	}
	/* Only the bring-up phases: never opens the directory connection. */
	if (s_phase >= PHASE_MODULES && s_phase <= PHASE_ADDRESS) hcu_link_net_pump();
}

void hcu_link_net_on_stop(void (*fn)(void))
{
	s_on_stop = fn;
}

#else

int hcu_link_net_prepare(void)
{
	return 0;
}

int hcu_link_net_start(const char *host, unsigned port)
{
	(void)host;
	(void)port;
	if (hcu_link_state() == HCU_LINK_IDLE)
		hcu_link_queue_hello("ps2");
	return 0;
}

void hcu_link_net_disconnect(void) {}

void hcu_link_net_stop(void) {}

int hcu_link_net_failed(void) { return 0; }

int hcu_link_net_up(void) { return 0; }

void hcu_link_net_pump_until_address(void) {}

void hcu_link_net_on_stop(void (*fn)(void)) { (void)fn; }

void hcu_link_net_pump(void)
{
	uint8_t packet[HCU_LINK_PACKET_MAX];
	while (hcu_link_take_outbound(packet, (int)sizeof packet) > 0) {}
}

#endif
