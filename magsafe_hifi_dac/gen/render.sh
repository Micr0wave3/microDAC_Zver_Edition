#!/bin/bash
# render.sh <pcb> <out.png> <layers> [width]
P=$1; O=$2; LY=$3; W=${4:-2000}
kicad-cli pcb export svg --exclude-drawing-sheet --page-size-mode 2 -l "$LY" -o /tmp/_r.svg "$P" >/dev/null 2>&1
rsvg-convert -w $W -b white /tmp/_r.svg -o "$O"
