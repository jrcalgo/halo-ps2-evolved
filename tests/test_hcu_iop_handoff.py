"""The real handoff helper must get reset acceptance before polling completion."""
from pathlib import Path
import subprocess


def test_handoff_retries_reset_before_sync_and_rebind(tmp_path):
    root = Path(__file__).resolve().parents[1]
    (tmp_path / 'iopcontrol.h').write_text('int SifIopReset(const char *, int); int SifIopSync(void);')
    (tmp_path / 'loadfile.h').write_text('void SifLoadFileInit(void);')
    (tmp_path / 'sifrpc.h').write_text('void SifInitRpc(int);')
    source = tmp_path / 'handoff.c'
    source.write_text(r'''
#include <assert.h>
#include "stream/hcu_iop_handoff.h"
static int attempts, syncs, rpc, loadfile, closed;
unsigned hcu_file_bridge_close_all(void) {
    assert(!rpc && !attempts && !syncs);
    ++closed; return 3;
}
void SifInitRpc(int mode) {
    assert(mode == 0 && closed == 1);
    if (rpc) assert(attempts == 3 && syncs == 2);
    ++rpc;
}
int SifIopReset(const char *args, int mode) {
    assert(rpc == 1 && syncs == 0 && args[0] == 0 && mode == 0);
    return ++attempts == 3;
}
int SifIopSync(void) {
    assert(attempts == 3 && rpc == 1);
    return ++syncs == 2;
}
void SifLoadFileInit(void) {
    assert(rpc == 2 && syncs == 2);
    ++loadfile;
}
int main(void) {
    /* Repeat the full leave/relaunch protocol using the production helper. */
    for (int i = 0; i < 20; ++i) {
        attempts = syncs = rpc = loadfile = closed = 0;
        hcu_iop_handoff_reset();
        assert(attempts == 3 && syncs == 2 && rpc == 2 && loadfile == 1);
    }
}
''')
    exe = tmp_path / 'handoff'
    subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror',
                    '-I' + str(tmp_path), '-I' + str(root / 'src'),
                    str(source), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
