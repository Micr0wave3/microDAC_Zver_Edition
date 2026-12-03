#!/bin/bash
# Rev 2.5 board edit, from the rev 2.4 board (board24_final = rev 2.4 as shipped) to the routed rev 2.5 board.
set -e
cd "$(dirname "$0")"
PCB=/home/claude/magsafe_hifi_dac/magsafe_hifi_dac.kicad_pcb
cp "${BOARD24:-/tmp/fr/board24_final.kicad_pcb}" $PCB
python3 rev25_place.py 2>&1 | grep -v "memory leak"
./rev25_maze.sh
python3 gnd_vias.py C76 C77 C78 C79 R43 C18 2>&1 | grep -v "memory leak" | grep -i "no via\|added"
python3 rev25_finish.py 2>&1 | grep -v "memory leak"
