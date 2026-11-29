#include "stream/hcu_boot_diag.h"
#include "stream/hcu_file_bridge.h"
#include "stream/hcu_loading_screen.h"

#include "stream/file.h"

#include <errno.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* CE fopen("d:\\...") reaches newlib _open and the IOP rejects device d.
 * Fail those on the EE. --wrap,_open supplies __real__open. */
int __real__open(const char *path, int flags, ...);

int __wrap__open(const char *path, int flags, ...)
{
	int mode;
	va_list args;
	static int open_skip_prints;
	va_start(args, flags);
	mode = va_arg(args, int);
	va_end(args);
	if (path && path[0] && path[1] == ':' &&
		(path[0] == 'd' || path[0] == 'D' || path[0] == 'z' || path[0] == 'Z')) {
		if (open_skip_prints < 8) {
			printf("HALO_PS2_LOCAL open-skip %s\n", path);
			open_skip_prints++;
		}
		errno = ENOENT;
		return -1;
	}
	return __real__open(path, flags, mode);
}

enum { HCU_FILE_SLOT_COUNT = 16 };

struct hcu_file_slot
{
	file_reader_t reader;
	uint32_t position;
	uint8_t active;
};

static struct hcu_file_slot s_slots[HCU_FILE_SLOT_COUNT];

static const char *relative_path(const char *path)
{
	if (!path) return NULL;
	if ((path[0] == 'd' || path[0] == 'D') && path[1] == ':' &&
		(path[2] == '\\' || path[2] == '/'))
		return path + 3;
	return path;
}

static struct hcu_file_slot *get_slot(int token)
{
	if (token < 0 || token >= HCU_FILE_SLOT_COUNT || !s_slots[token].active)
		return NULL;
	return &s_slots[token];
}

int hcu_file_bridge_open(const char *path, unsigned long *size_out)
{
	const char *relative = relative_path(path);
	int index, result;
	if (size_out) *size_out = 0;
	if (!relative || !relative[0]) return -1;
	for (index = 0; index < HCU_FILE_SLOT_COUNT; ++index)
		if (!s_slots[index].active) break;
	if (index == HCU_FILE_SLOT_COUNT) return -1;
	s_slots[index].reader.descriptor = -1;
	s_slots[index].reader.size = 0;
	result = file_reader_open(&s_slots[index].reader, relative);
	if (result != 0) {
		printf("HALO_PS2_LOCAL bridge-open-miss %s rc=%d\n", relative, result);
		return result;
	}
	s_slots[index].position = 0;
	s_slots[index].active = 1;
	if (size_out) *size_out = s_slots[index].reader.size;
	return index;
}

int hcu_file_bridge_close(int token)
{
	struct hcu_file_slot *slot = get_slot(token);
	if (!slot) return 0;
	file_reader_close(&slot->reader);
	memset(slot, 0, sizeof(*slot));
	slot->reader.descriptor = -1;
	return 1;
}

unsigned hcu_file_bridge_close_all(void)
{
	unsigned count = 0;
	int i;
	for (i = 0; i < HCU_FILE_SLOT_COUNT; ++i)
		if (s_slots[i].active) {
			/* file_reader_close waits for the global FileXio read-ahead
			 * completion before releasing its DMA buffer or descriptor. */
			(void)hcu_file_bridge_close(i);
			++count;
		}
	return count;
}

int hcu_file_bridge_read(int token, void *buffer, unsigned long count,
	unsigned long *read_out)
{
	struct hcu_file_slot *slot = get_slot(token);
	uint32_t remaining;
	size_t amount;
	if (read_out) *read_out = 0;
	if (!slot || (!buffer && count)) return 0;
	if (slot->position >= slot->reader.size) return 1;
	remaining = slot->reader.size - slot->position;
	amount = count < remaining ? (size_t)count : remaining;
	{
		size_t done = 0;
		while (done < amount) {
			/* One fileXio read per 256 KiB. The loading-screen cap runs at each
			 * return, including in the middle of a larger caller request. */
			size_t chunk = amount - done;
			if (chunk > 262144u) chunk = 262144u;
			hcu_boot_diag_note("file read", (unsigned)token, slot->position, (unsigned)chunk);
			if (file_reader_read_at(&slot->reader, slot->position, (uint8_t *)buffer + done, chunk) != 0)
				return 0;
			slot->position += (uint32_t)chunk;
			done += chunk;
			hcu_loading_screen_file_read((uint32_t)chunk);
		}
	}
	if (read_out) *read_out = (unsigned long)amount;
	return 1;
}

int hcu_file_bridge_prefetch(int token, uint32_t offset, uint32_t size)
{
	struct hcu_file_slot *slot = get_slot(token);
	if (!slot) return 1;
	return file_reader_prefetch(&slot->reader, offset, size);
}

int hcu_file_bridge_size(int token, unsigned long *size_out)
{
	struct hcu_file_slot *slot = get_slot(token);
	if (!slot || !size_out) return 0;
	*size_out = slot->reader.size;
	return 1;
}

long hcu_file_bridge_seek(int token, long distance, unsigned long origin)
{
	struct hcu_file_slot *slot = get_slot(token);
	int64_t base, position;
	if (!slot) return -1;
	if (origin == 0) base = 0;
	else if (origin == 1) base = slot->position;
	else if (origin == 2) base = slot->reader.size;
	else return -1;
	position = base + distance;
	if (position < 0 || position > slot->reader.size || position > UINT32_MAX)
		return -1;
	slot->position = (uint32_t)position;
	return (long)slot->position;
}

int hcu_file_bridge_stat(const char *path, unsigned long *size_out,
	int *directory_out)
{
	const char *relative = relative_path(path);
	uint32_t size = 0;
	int kind;
	if (size_out) *size_out = 0;
	if (directory_out) *directory_out = 0;
	if (!relative) return 0;
	kind = file_reader_path_info(relative, &size);
	if (!kind) return 0;
	if (size_out) *size_out = size;
	if (directory_out) *directory_out = kind == 2;
	return 1;
}

static int bridge_probe(const char *path, unsigned long *size_out,
	const char **failed_stage, int strict_metadata)
{
	unsigned long stat_size = 0, open_size = 0, got = 0;
	int directory = 0, token = -1, ok = 0, stat_ok;
	uint8_t first_byte;
	long position;
	const char *stage = "stat";
	if (size_out) *size_out = 0;
	if (failed_stage) *failed_stage = NULL;
	if (!path || !path[0]) goto done;
	/* This checks a known asset file, not a directory lookup. OPL CDVDMAN
	 * returns a sceCdlFILE starting at iox_stat.attr without writing mode;
	 * FileXio can therefore return a stale directory bit. Retain that advisory
	 * metadata, but prove readability/size using the actual disc descriptor. */
	hcu_boot_diag_note("UI stat call", 0, 0, 0);
	stat_ok = hcu_file_bridge_stat(path, &stat_size, &directory);
	hcu_boot_diag_note("UI stat ok", (unsigned)stat_ok, (unsigned)directory, (unsigned)stat_size);
	if (strict_metadata && !stat_ok) goto done;
	if (strict_metadata && (directory || stat_size == 0)) {
		stage = "validate-file"; goto done;
	}
	stage = "open";
	hcu_boot_diag_note("UI open call", 0, 0, 0);
	token = hcu_file_bridge_open(path, &open_size);
	if (token < 0) goto done;
	if (open_size == 0) { stage = "validate-size"; goto done; }
	if (strict_metadata && open_size != stat_size) { stage = "size"; goto done; }
	stage = "seek-start";
	if (hcu_file_bridge_seek(token, 0, 0) != 0) goto done;
	stage = "read-first-byte";
	if (!hcu_file_bridge_read(token, &first_byte, 1, &got) || got != 1)
		goto done;
	stage = "seek-eof";
	position = hcu_file_bridge_seek(token, 0, 2);
	if (position < 0 || (unsigned long)position != open_size) goto done;
	stage = "read-eof";
	got = 1;
	if (!hcu_file_bridge_read(token, &first_byte, 1, &got) || got != 0)
		goto done;
	stage = "close";
	if (!hcu_file_bridge_close(token)) { token = -1; goto done; }
	token = -1;
	if (size_out) *size_out = open_size;
	ok = 1;
done:
	hcu_boot_diag_note("UI stat/open/dir", (unsigned)stat_size, (unsigned)open_size, (unsigned)directory);
	hcu_boot_diag_note("UI token/got/ok", (unsigned)token, (unsigned)got, (unsigned)ok);
	hcu_boot_diag_note(stage, 0, 0, 0);
	if (token >= 0 && !hcu_file_bridge_close(token)) stage = "close";
	if (!ok && failed_stage) *failed_stage = stage;
	return ok;
}

int hcu_file_bridge_probe(const char *path, unsigned long *size_out,
	const char **failed_stage)
{
	return bridge_probe(path, size_out, failed_stage, 1);
}

int hcu_file_bridge_probe_asset(const char *path, unsigned long *size_out,
	const char **failed_stage)
{
	return bridge_probe(path, size_out, failed_stage, 0);
}
