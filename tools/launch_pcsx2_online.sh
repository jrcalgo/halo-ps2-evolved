#!/bin/bash
# Starts PCSX2 on a Halo PS2 ISO with the settings the online build needs, without touching ~/.config/PCSX2:
# the game reads its files through the host filesystem (HostFs) and reaches the link server through DEV9 Ethernet
# (Sockets). With either off the emulated IOP dies at once: "Jump to unmapped recLUT page (PC: 0xae620004)".
#   tools/launch_pcsx2_online.sh /tmp/HALO_PS2_online_world_death_20261113.iso [extra pcsx2 args]
set -e
iso="${1:?usage: $0 ISO [pcsx2 args]}"; shift
src="$HOME/.config/PCSX2"
data="${HALO_PCSX2_DATA:-$HOME/.local/share/halo-ps2-pcsx2}"
ini="$data/PCSX2/inis/PCSX2.ini"
if [ ! -f "$ini" ]; then
	mkdir -p "$data/PCSX2/inis"
	cp "$src/inis/PCSX2.ini" "$ini"
	bios=$(sed -n 's/^Bios = //p' "$ini" | head -1)
	[ -n "$bios" ] && sed -i "s|^Bios = .*|Bios = $(realpath -m "$src/$bios")|" "$ini"
fi
set_key() { sed -i "s|^$1 = .*|$1 = $2|" "$ini"; }
set_key HostFs true
set_key EthEnable true
set_key EthApi Sockets
set_key EthDevice Auto
set_key MultitapPort1 true
exec "${PCSX2:-$HOME/.local/bin/pcsx2}" -datapath "$data" -nofullscreen -- "$iso" "$@"
