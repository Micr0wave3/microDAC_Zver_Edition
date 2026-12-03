"""python3 drc_cli.py [board]: fill zones on a copy and print the DRC summary (board as it is)."""
import sys, re, collections
import pcbnew
PCB = sys.argv[1] if len(sys.argv) > 1 else "/home/claude/magsafe_hifi_dac/magsafe_hifi_dac.kicad_pcb"
b = pcbnew.LoadBoard(PCB)
pcbnew.ZONE_FILLER(b).Fill(b.Zones())
pcbnew.SaveBoard("/tmp/drc_copy.kicad_pcb", b)
b = pcbnew.LoadBoard("/tmp/drc_copy.kicad_pcb")
pcbnew.WriteDRCReport(b, "/tmp/drc_copy.rpt", pcbnew.EDA_UNITS_MILLIMETRES, True)
txt = open("/tmp/drc_copy.rpt").read()
print("\n".join(l for l in txt.splitlines() if l.startswith("** Found")))
print(collections.Counter(re.findall(r"^\[(\w+)\]", txt, re.M)).most_common())
sec = txt.split("unconnected pads")[1] if "unconnected pads" in txt else ""
print([(k, v) for k, v in collections.Counter(re.findall(r"\[([^\]]+)\]", sec)).most_common(30) if k != "unconnected_items"])
