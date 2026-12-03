#!/bin/bash
# Rev 2.5, step 2: maze-routed thin nets for the spectrum display (after rev25_place.py)
set -e
cd "$(dirname "$0")"
m() { python3 maze.py "$@" 2>&1 | grep -v "memory leak"; }
MAZE_LAYERS=1,0 m /I2C_SCL @ 62.25,48.14 U15 14
MAZE_LAYERS=1,0 m /I2C_SDA @ 62.5,49.04 U15 15
m /+1V8_D R44 2 C74 1 0.2
m /+5V @ 49.09,57.88 R42 1 0.3
