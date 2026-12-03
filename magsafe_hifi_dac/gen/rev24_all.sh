#!/bin/bash
# Rev 2.4 board edit, from the rev 2.3 board (board24_start = rev 2.3 final) to the routed rev 2.4 board.
set -e
cd "$(dirname "$0")"
PCB=/home/claude/magsafe_hifi_dac/magsafe_hifi_dac.kicad_pcb
cp /tmp/fr/board24_start.kicad_pcb $PCB
python3 rev24_place.py 2>&1 | grep -v "memory leak"
python3 rev24_route.py 2>&1 | grep -v "memory leak"
python3 rev24_route2.py 2>&1 | grep -v "memory leak"
./rev24_maze.sh
python3 gnd_vias.py J4 R1 R2 D4 D1 D3 Q1 Q2 C68 C69 C62 C71 C63 C64 D2 C72 C73 C65 C66 R32 R33 R35 R36 C67 R34 \
    U15 C74 C75 R37 R38 R39 R40 D7 R41 D5 D6 2>&1 | grep -v "memory leak" | grep -i "no via\|added"
python3 rev24_finish.py 2>&1 | grep -v "memory leak"
