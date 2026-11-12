#!/bin/bash
# Relink a gameplay guest against halo-ce-universal HEAD + patches/halo-ce-universal-chain-players.patch
# without touching the submodule working tree (useful while it is mid-merge).
# WARNING: HEAD has less than the working tree the shipped ELFs were built from (camo shimmer, FOV zoom ...); use this to
# check the profile hand-off, not to replace shipped guests. It overwrites build/c3/<guest>/<ELF>: copy the shipped one first.
# usage: tools/build_guest_from_ce_head.sh <guest-name>   (e.g. bloodgulch)
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
TREE="${TMPDIR:-/tmp}/hcu-ce-head-tree"
rm -rf "$TREE" && mkdir -p "$TREE"
git -C "$ROOT/submodules/halo-ce-universal" archive HEAD | tar -x -C "$TREE"
( cd "$TREE" && git init -q . && git apply "$ROOT/patches/halo-ce-universal-chain-players.patch" \
  && git add -A >/dev/null && git -c user.name=build -c user.email=build@localhost commit -qm head+patch )
cd "$ROOT"
unshare -rm bash -c "mount --bind '$TREE' '$ROOT/submodules/halo-ce-universal' && python3 -c \"import sys;sys.path.insert(0,'tools');import hcu_build_mp_guests as g;g.link_guest('$1',None,False)\""
