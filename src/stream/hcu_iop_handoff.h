#pragma once

#include <iopcontrol.h>
#include <loadfile.h>
#include <sifrpc.h>
#include "stream/hcu_boot_diag.h"
#include "stream/hcu_file_bridge.h"

/* A failed SifIopReset has not queued a reset. Do not confuse the old IOP's
 * status with completion of the requested reboot, or launch into its services. */
static inline void hcu_iop_handoff_reset(void)
{
	hcu_boot_diag_stage(HCU_BOOT_HANDOFF, 0);
	hcu_boot_diag_note("chain settle", 0, 0, 0);
	(void)hcu_file_bridge_close_all();
	SifInitRpc(0);
	hcu_boot_diag_note("chain IOP reset", 0, 0, 0);
	while (!SifIopReset("", 0)) {}
	while (!SifIopSync()) {}
	hcu_boot_diag_note("chain RPC init", 0, 0, 0);
	SifInitRpc(0);
	hcu_boot_diag_note("chain loadfile", 0, 0, 0);
	SifLoadFileInit();
}
