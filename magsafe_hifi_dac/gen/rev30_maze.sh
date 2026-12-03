#!/bin/bash
# Rev 3.0, step F: maze-routed connections after the hand-placed copper of steps A-E
cd "$(dirname "$0")"
export MAZE_PCB=${MAZE_PCB:-/home/claude/magsafe_hifi_dac/magsafe_hifi_dac.kicad_pcb}
m() { python3 maze.py "$@" 2>&1 | grep -v "memory leak" | grep -i "no path\|error\|Trace" ; true; }
ALLF="0,0,64,95"
# ---- keys: bottom side from the lane vias to the vias at the XMOS
MAZE_LAYERS=1,1 MAZE_NOF=$ALLF m /BTN_PREV @ 35.6,37.9 @ 37.8,62.6
MAZE_LAYERS=1,1 MAZE_NOF=$ALLF m /BTN_VOLDN @ 36.8,37.9 @ 38.5,63.1
MAZE_LAYERS=1,1 MAZE_NOF=$ALLF m /BTN_NEXT @ 38.0,37.9 @ 39.2,63.6
MAZE_LAYERS=1,1 MAZE_NOF=$ALLF m /BTN_PLAY @ 39.2,37.9 @ 39.9,64.1
MAZE_LAYERS=1,1 MAZE_NOF=$ALLF m /BTN_VOLUP @ 40.4,37.9 @ 40.6,64.6
m /+1V8_D R30 2 FB3 1 0.2
# ---- display driver
m /LED_5V @ 52.0,55.75 R42 2 0.3
m /LED_5V C78 1 C77 1 0.25
m /+5V @ 49.09,57.88 R42 1 0.3
MAZE_LAYERS=1,0 m /I2C_SCL @ 60.5,49.1 U15 14
MAZE_LAYERS=1,0 m /I2C_SDA @ 59.4,50.2 U15 15
m /+1V8_D R44 2 C79 1 0.2
m /+1V8_D C79 1 C74 1 0.2
# ---- jack / DAC side
m /HP_DET R41 1 @ 20.2,47.55
m /+3V3_VP R41 2 U13 26 0.2
m /+3V3_VP C83 1 R41 2 0.2
# ---- mic ADC links
m /+1V8_D C85 1 @ 22.2645,63.4201 0.2
m /ADC_DOUT U17 6 U9 53
MAZE_LAYERS=0,1 m /I2C_SCL U17 13 @ 27.542,60.1018
MAZE_LAYERS=0,1 m /I2C_SDA U17 12 @ 27.1245,61.38
# ---- USB-C CC lines
MAZE_LAYERS=1,0 m /CC1 @ 33.8,87.3 C63 1
MAZE_LAYERS=1,0 m /CC2 @ 33.25,93.05 C64 1
