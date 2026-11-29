#pragma once
#include <stdint.h>

/* Fixed-slot, read-only bridge from HCU's Win32 cache API to the parent
 * machine's bounded PS2 file reader. Tokens are valid until close. */
int hcu_file_bridge_open(const char *path, unsigned long *size_out);
int hcu_file_bridge_close(int token);
/* Settle pending reads and close every owned descriptor before an ELF handoff. */
unsigned hcu_file_bridge_close_all(void);
int hcu_file_bridge_read(int token, void *buffer, unsigned long count,
	unsigned long *read_out);
int hcu_file_bridge_size(int token, unsigned long *size_out);
/* Background read-ahead of [offset, offset + size): 1 when resident (or unsupported), 0 while pending. */
int hcu_file_bridge_prefetch(int token, uint32_t offset, uint32_t size);
long hcu_file_bridge_seek(int token, long distance, unsigned long origin);
int hcu_file_bridge_stat(const char *path, unsigned long *size_out,
	int *directory_out);
/* Exercise the selected read-only root without allocating or retaining a
 * handle. failed_stage receives a stable diagnostic token on failure. */
int hcu_file_bridge_probe(const char *path, unsigned long *size_out,
	const char **failed_stage);

/* Startup check for a known packaged asset: descriptor open/size/read/seek/EOF
 * are authoritative. Stat remains advisory because OPL optical mode is unset.
 * This does not provide generic directory classification. */
int hcu_file_bridge_probe_asset(const char *path, unsigned long *size_out,
 const char **failed_stage);
