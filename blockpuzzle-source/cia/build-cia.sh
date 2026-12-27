#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
: "${MAKEROM:=makerom}"
"$MAKEROM" -f cia -o PuzzleBlock.cia -rsf cia/puzzle.rsf -target t \
  -elf blockpuzzle.elf -icon cia/icon.smdh -banner cia/banner.bnr -exefslogo
