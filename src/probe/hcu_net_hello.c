/* Development-only EE-lwIP probe based on the pinned SDK tcpip_dhcp sample.
 * No release diagnostics or host: module dependencies. */
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <malloc.h>
#include <kernel.h>
#include <iopcontrol.h>
#include <iopheap.h>
#include <loadfile.h>
#include <sifrpc.h>
#include <sbv_patches.h>
#include <smod.h>
#include <smem.h>
#include <delaythread.h>
#include <netman.h>
#include <ps2ip.h>
#include <sys/ioctl.h>

#ifdef HCU_NET_PROBE_USE_CONFIG
#include "hcu_net_probe_config.h"
#else
#define HCU_PROBE_HOST "192.168.1.224"
#define HCU_PROBE_PORT 16467
#define HCU_PROBE_CYCLES 1
#define HCU_PROBE_DHCP 1
#define HCU_PROBE_IP "0.0.0.0"
#define HCU_PROBE_MASK "0.0.0.0"
#define HCU_PROBE_GATEWAY "0.0.0.0"
#define HCU_PROBE_PRELUDE 0
#define HCU_PROBE_RESET 1
#endif
#if HCU_PROBE_PRELUDE
#include "hcu_net_prelude.h"
#endif

extern unsigned char hcu_net_dev9_start[], hcu_net_netman_start[], hcu_net_smap_start[];
extern unsigned int hcu_net_dev9_size, hcu_net_netman_size, hcu_net_smap_size;

static void stage(const char *name, int result)
{
    struct mallinfo m = mallinfo();
    printf("HCU_NET_PROBE stage=%s result=%d thread=%d ee_heap_used=%u ee_heap_free=%u\n",
        name, result, GetThreadId(), (unsigned)m.uordblks, (unsigned)m.fordblks);
}

static void modules(void)
{
    smod_mod_info_t info;
    char name[65];
    int id = smod_get_next_mod(NULL, &info), count = 0;
    while (id && count++ < 128) {
        memset(name, 0, sizeof name);
        smem_read(info.name, name, 64);
        printf("HCU_NET_PROBE module=%s id=%u version=%04x flags=%04x entry=%08x text=%08x size=%08x gp=%08x\n",
            name, info.id, info.version, info.newflags, (unsigned)info.entry,
            (unsigned)info.text_start, (unsigned)(info.text_size + info.data_size + info.bss_size),
            (unsigned)info.gp);
        id = smod_get_next_mod(&info, &info);
    }
}

static int module(const char *name, void *data, unsigned size)
{
    int start = -999, id;
    stage(name, -999);
    id = SifExecModuleBuffer(data, size, 0, NULL, &start);
    printf("HCU_NET_PROBE load=%s id=%d start=%d bytes=%u\n", name, id, start, size);
    return id >= 0 && start == 0 ? 0 : -1;
}

static int ready(int fd, int writing)
{
    fd_set fds;
    struct timeval tv = {0, 0};
    FD_ZERO(&fds);
    FD_SET(fd, &fds);
    return lwip_select(fd + 1, writing ? NULL : &fds, writing ? &fds : NULL, NULL, &tv);
}

static int exchange(int cycle)
{
    static const char hello[] = "PS2-PROBE HELLO\n";
    static const char welcome[] = "PS2-PROBE WELCOME\n";
    struct sockaddr_in addr;
    char rx[sizeof welcome - 1];
    int fd, result, error = 0, offset, tries;
    socklen_t len = sizeof error;
    fd = lwip_socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    if (fcntl(fd, F_SETFL, O_NONBLOCK) != 0) goto fail;
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_port = htons(HCU_PROBE_PORT);
    addr.sin_addr.s_addr = inet_addr(HCU_PROBE_HOST);
    result = lwip_connect(fd, (struct sockaddr *)&addr, sizeof addr);
    if (result < 0 && errno != EINPROGRESS && errno != EWOULDBLOCK) goto fail;
    for (tries = 0; tries < 1000 && ready(fd, 1) == 0; ++tries) DelayThread(10000);
    if (tries == 1000 || lwip_getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &len) || error) goto fail;
    stage("tcp-connected", cycle);
    /* Send before receiving; SO_RCVTIMEO=0 is an infinite wait in lwIP. */
    offset = 0;
    for (tries = 0; offset < (int)sizeof hello - 1 && tries < 1000; ++tries) {
        result = lwip_send(fd, hello + offset, sizeof hello - 1 - offset, 0);
        if (result > 0) offset += result;
        else if (result == 0 || (errno != EWOULDBLOCK && errno != EAGAIN)) goto fail;
        if (offset < (int)sizeof hello - 1) DelayThread(10000);
    }
    if (offset != sizeof hello - 1) goto fail;
    stage("hello-sent", cycle);
    offset = 0;
    for (tries = 0; offset < (int)sizeof rx && tries < 1000; ++tries) {
        result = lwip_recv(fd, rx + offset, sizeof rx - offset, 0);
        if (result > 0) offset += result;
        else if (result == 0 || (errno != EWOULDBLOCK && errno != EAGAIN)) goto fail;
        if (offset < (int)sizeof rx) DelayThread(10000);
    }
    if (offset != sizeof rx || memcmp(rx, welcome, sizeof rx)) goto fail;
    stage("welcome-received", cycle);
    lwip_close(fd);
    stage("disconnected", cycle);
    return 0;
fail:
    printf("HCU_NET_PROBE socket-failure errno=%d socket_error=%d cycle=%d\n", errno, error, cycle);
    lwip_close(fd);
    return -1;
}

int main(void)
{
    struct ip4_addr ip, mask, gateway;
    t_ip_info info;
    int result, i;
    SifInitRpc(0);
    stage("boot", 0);
    /* Only the standalone probe resets the IOP. Retries do not. */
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
    if (module("dev9", hcu_net_dev9_start, hcu_net_dev9_size) ||
        module("netman", hcu_net_netman_start, hcu_net_netman_size) ||
        module("smap", hcu_net_smap_start, hcu_net_smap_size)) goto fail;
    modules();
    stage("netman-start", 0);
    result = NetManInit();
    stage("netman-initialized", result);
    if (result != 0) goto fail;
    ip.addr = inet_addr(HCU_PROBE_IP);
    mask.addr = inet_addr(HCU_PROBE_MASK);
    gateway.addr = inet_addr(HCU_PROBE_GATEWAY);
    stage("lwip-start", 0);
    result = ps2ipInit(&ip, &mask, &gateway);
    stage("lwip-initialized", result);
    if (result != 0) goto fail;
    if (HCU_PROBE_DHCP) {
        if (ps2ip_getconfig("sm0", &info) != 1) goto fail;
        info.dhcp_enabled = 1;
        result = ps2ip_setconfig(&info);
        stage("dhcp-start", result);
        if (result != 1) goto fail;
    }
    for (i = 0; i < 300; ++i) {
        result = NetManIoctl(NETMAN_NETIF_IOCTL_GET_LINK_STATUS, NULL, 0, NULL, 0);
        if (result == NETMAN_NETIF_ETH_LINK_STATE_UP) break;
        DelayThread(100000);
    }
    stage("link", result);
    if (i == 300) goto fail;
    for (i = 0; i < 300; ++i) {
        result = ps2ip_getconfig("sm0", &info);
        if (result == 1 && info.ipaddr.s_addr &&
            (!HCU_PROBE_DHCP || info.dhcp_status == DHCP_STATE_BOUND)) break;
        DelayThread(100000);
    }
    stage("address", i < 300 ? 0 : -1);
    if (i == 300) goto fail;
    printf("HCU_NET_PROBE address=%s dhcp=%d state=%d peer=%s:%d\n",
        inet_ntoa(info.ipaddr), info.dhcp_enabled, info.dhcp_status, HCU_PROBE_HOST, HCU_PROBE_PORT);
    for (i = 0; i < HCU_PROBE_CYCLES; ++i) {
        if (exchange(i + 1) != 0) goto fail;
        DelayThread(100000);
    }
    stage("PASS", HCU_PROBE_CYCLES);
    SleepThread();
    return 0;
fail:
    stage("FAIL", -1);
    SleepThread();
    return 1;
}
