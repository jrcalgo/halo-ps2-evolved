from pathlib import Path
import subprocess
import sys
import pytest
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from build_hcu_opl_iso import assert_opl_filename_limits

@pytest.mark.parametrize('name,safe', [('MTEX.BIN', True), ('ABCDEFGH.HSB', True), ('ABCDEFGHI.HSB', False), ('PACKAGESMENU_TEXTURES.BIN', False)])
def test_opl_directory_buffer_limit(tmp_path, name, safe):
    source = tmp_path / 'source'
    source.mkdir()
    (source / name).write_bytes(b'input')
    iso = tmp_path / 'test.iso'
    subprocess.run(['xorriso', '-as', 'mkisofs', '-iso-level', '2', '--norock',
                    '-o', str(iso), str(source)], check=True, capture_output=True)
    if safe:
        assert_opl_filename_limits(iso)
    else:
        with pytest.raises(RuntimeError, match='OPL filename buffer overflow'):
            assert_opl_filename_limits(iso)

def test_runtime_menu_and_bank_aliases_match_short_disc_names(tmp_path):
    import hcu_mp_map_table as mp
    root = Path(__file__).resolve().parents[1]
    source = tmp_path / 'aliases.c'
    header = root / 'submodules/halo-ps2/engine/src/stream/iso9660_name.h'
    source.write_text('#include "' + str(header) + '"\n#include <stdio.h>\n'
                      'int main(int n,char **v){char p[256];for(int i=1;i<n;i+=2){'
                      'strcpy(p,v[i]);iso9660_alias_cdrom_path(p);'
                      'if(strcmp(p,v[i+1])){fprintf(stderr,"%s != %s",p,v[i+1]);return 1;}}return 0;}')
    exe = tmp_path / 'aliases'
    subprocess.run(['cc', '-std=c99', '-Wall', '-Wextra', '-Werror', str(source), '-o', str(exe)], check=True)
    pairs = [('PACKAGES/MENU_TEXTURES.BIN','MTEX.BIN'),
             ('PACKAGES/MENU_FRONTEND.BIN','MFRONT.BIN'),
             ('PACKAGES/MENU_AUDIO.HSB','MAUDIO.HSB'), ('PACKAGES/MENU_MUSIC.HMS','MMUSIC.HMS'), ('PACKAGES/LOAD.RGB','LOAD.RGB')]
    for item in mp.maps():
        assert len((item.elf_iso + ';1').encode()) < 15
        pairs.append((f'PACKAGES/{item.name.upper()}.HSB',f'PACKAGES/{item.token}.HSB'))
    args = [str(exe)]
    for a,b in pairs:
        args.extend(['cdrom:\\'+a.replace('/','\\'), 'cdrom:\\'+b.replace('/','\\')])
    subprocess.run(args, check=True)
