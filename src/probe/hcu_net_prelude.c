#include "hcu_net_prelude.h"

#include <stdio.h>
#include <loadfile.h>

extern unsigned char hcu_pre_iomanx_start[], hcu_pre_filexio_start[];
extern unsigned char hcu_pre_libsd_start[], hcu_pre_sdrdrv_start[];
extern unsigned char hcu_pre_sio2man_start[], hcu_pre_padman_start[], hcu_pre_mcman_start[];
extern unsigned int hcu_pre_iomanx_size, hcu_pre_filexio_size;
extern unsigned int hcu_pre_libsd_size, hcu_pre_sdrdrv_size;
extern unsigned int hcu_pre_sio2man_size, hcu_pre_padman_size, hcu_pre_mcman_size;

static int exec_mod(const char *name, void *data, unsigned size)
{
	int start = -999, id;
	id = SifExecModuleBuffer(data, size, 0, NULL, &start);
	printf("HCU_NET_PROBE load=%s id=%d start=%d bytes=%u\n", name, id, start, size);
	/* 0 stays resident. 2 is sdrdrv's success (removable). 1 did not stay. */
	return id > 0 && (start == 0 || start == 2) ? 0 : -1;
}

int hcu_net_prelude_load(int level)
{
	if (level <= 0) return 0;
	if (exec_mod("iomanX", hcu_pre_iomanx_start, hcu_pre_iomanx_size) ||
		exec_mod("fileXio", hcu_pre_filexio_start, hcu_pre_filexio_size))
		return -1;
	if (level < 2) return 0;
	if (exec_mod("libsd", hcu_pre_libsd_start, hcu_pre_libsd_size) ||
		exec_mod("sdrdrv", hcu_pre_sdrdrv_start, hcu_pre_sdrdrv_size))
		return -1;
	if (level < 3) return 0;
	if (exec_mod("sio2man", hcu_pre_sio2man_start, hcu_pre_sio2man_size) ||
		exec_mod("padman", hcu_pre_padman_start, hcu_pre_padman_size) ||
		exec_mod("mcman", hcu_pre_mcman_start, hcu_pre_mcman_size))
		return -1;
	return 0;
}
