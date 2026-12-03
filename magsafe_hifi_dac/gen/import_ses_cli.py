"""python3 import_ses_cli.py <file.ses> [replace]: add the routed tracks/vias to the board (fresh process).
With 'replace', the board's unlocked routing is removed first (the SES then holds the complete routing)."""
import sys, subprocess, os
import pcbnew
from ses_import import import_ses
PCB = "/home/claude/magsafe_hifi_dac/magsafe_hifi_dac.kicad_pcb"
src = PCB
if len(sys.argv) > 2 and sys.argv[2] == "replace":
    src = "/tmp/fr/_stripped.kicad_pcb"
    subprocess.run(["python3", os.path.join(os.path.dirname(os.path.abspath(__file__)), "strip_cli.py"), PCB, src],
                   check=True)
board = pcbnew.LoadBoard(src)
print("imported tracks/vias", import_ses(board, sys.argv[1], skip=("GND", "/+0V9")))
pcbnew.SaveBoard(PCB, board)
