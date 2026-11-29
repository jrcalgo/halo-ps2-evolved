"""Exercise production profile-file ownership with audio occupying token zero."""
from pathlib import Path
import subprocess
import pytest
import resource


@pytest.mark.parametrize("original_cleanup", [False, True])
def test_profile_reopen_preserves_sound_bank(tmp_path, original_cleanup):
    root = Path(__file__).resolve().parents[1]
    source = (root / 'src/stream/hcu_main.c').read_text()
    start = source.index('typedef struct {\n\tint token;')
    end = source.index('/* Bounded read of an open slot', start)
    harness = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#define hcu_boot_diag_note(...) ((void)0)
#define HCU_C2_IMAGE_SOURCE_COUNT 2
#define HCU_C2_IMAGE_PACKAGE_PATH "package"
#define HCU_C2_IMAGE_PACKAGE_BYTES 100
static const struct { const char *key; const char *path; unsigned long bytes; }
HCU_C2_IMAGE_SOURCES[] = {{"a", "a", 100}, {"b", "b", 100}};
static int live[16] = {1}; /* streaming bank owns token zero */
static int calls, fail_at;
static int hcu_file_bridge_open(const char *path, unsigned long *size) {
    int i; (void)path;
    if (++calls == fail_at) return -1;
    for (i = 1; i < 16 && live[i]; ++i) {}
    assert(i < 16); live[i] = 1; *size = 100; return i;
}
static int hcu_file_bridge_close(int token) {
    assert(token > 0 && token < 16 && live[token]);
    live[token] = 0; return 1;
}
'''
    production = source[start:end]
    if original_cleanup:
        production = production.replace('i < s_c2_source_open_count; ++i)',
                                        'i < HCU_C2_IMAGE_SOURCE_COUNT; ++i)')
    harness += production
    harness += r'''
int main(void) {
    int cycle, i;
    for (cycle = 0; cycle < 20; ++cycle) {
        assert(hcu_c2_open_image_files());
        assert(live[0]);
    }
    hcu_c2_close_image_files();
    hcu_c2_close_image_files();
    for (i = 1; i < 16; ++i) assert(!live[i]);
    /* Failure opening either source must close only the owned prefix. */
    for (i = 2; i <= 3; ++i) {
        calls = 0; fail_at = i;
        assert(!hcu_c2_open_image_files());
        assert(s_c2_image_open_error == -310 - (i - 2));
        assert(live[0]);
        for (int j = 1; j < 16; ++j) assert(!live[j]);
    }
    return 0;
}
'''
    c = tmp_path / 'ownership.c'
    exe = tmp_path / 'ownership'
    c.write_text(harness)
    subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror', str(c), '-o', str(exe)], check=True)
    result = subprocess.run([str(exe)], capture_output=True,
                            preexec_fn=lambda: resource.setrlimit(resource.RLIMIT_CORE, (0, 0)))
    if original_cleanup:
        assert result.returncode != 0
        assert b'token > 0' in result.stderr
    else:
        assert result.returncode == 0, result.stderr.decode()
