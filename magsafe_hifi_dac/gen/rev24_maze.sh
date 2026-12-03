#!/bin/bash
# Rev 2.4, step 4: maze-routed signal nets (run after rev24_place.py, rev24_route.py, rev24_route2.py)
set -e
cd "$(dirname "$0")"
m() { python3 maze.py "$@" 2>&1 | grep -v "memory leak"; }
m /CC2 C64 1 J1 B5 0.25
m /CC1 C63 1 J1 A5 0.25
m /PD_I2CC_IRQ U14 17 R34 1
m /PD_LDO3V3 R34 2 C65 1 0.2
m /I2C_SDA U14 8 U15 15
m /I2C_SCL U14 9 U15 14
m /I2C_SDA U15 15 R17 1
m /I2C_SCL U15 14 R16 1
m /+1V8_D C74 1 C3 1 0.2
MAZE_LAYERS=1,0 m /+3V3_USB @ 57.05,81.25 D7 1 0.25
m /+3V3_USB D7 1 C75 1 0.25
MAZE_LAYERS=0,1 m /+3V3_USB U4 5 @ 57.05,81.25 0.25
