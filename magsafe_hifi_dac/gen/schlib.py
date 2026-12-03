"""Reusable KiCad 7 schematic writer: embeds library symbols, places parts with
wire stubs + net labels (or GND symbols / no-connect flags) on every pin."""
import math, re, uuid, copy
import sexp
from sexp import S, Sym, find, find1, dump

_ns = uuid.UUID("6f1e3c2a-1d0b-4c55-9a77-2b6d3f0e9c11")

class Sheet:
    def __init__(self, project, custom_symbols, power_nets=("GND",), uuid_salt=""):
        self.project = project
        self.custom = custom_symbols          # name -> symbol sexp (unprefixed)
        self.power_nets = set(power_nets)
        self.salt = uuid_salt
        self.items = []
        self.lib_ids = set()
        self.pwr = 0
        self.ends_done = set()
        self.root = self.U("root-sheet")
        self._libs = {}
        self.segs = []      # (x1,y1,x2,y2,net)
        self.pts = []       # (x,y,net,what)

    # ------------------------------------------------------------ utils
    def U(self, key):
        return str(uuid.uuid5(_ns, self.salt + key))

    def lib(self, name):
        if name not in self._libs:
            self._libs[name] = sexp.parse(open("/usr/share/kicad/symbols/%s.kicad_sym" % name).read())
        return self._libs[name]

    def get_symbol(self, lib_id):
        libname, name = lib_id.split(":")
        if libname == self.project:
            s = copy.deepcopy(self.custom[name])
        else:
            s = None
            for x in find(self.lib(libname), "symbol"):
                if x[1] == name:
                    s = copy.deepcopy(x)
            assert s is not None, lib_id
            ext = find1(s, "extends")
            if ext:
                parent = None
                for x in find(self.lib(libname), "symbol"):
                    if x[1] == ext[1]:
                        parent = copy.deepcopy(x)
                if find1(parent, "extends"):
                    raise ValueError("nested extends " + lib_id)
                props = find(s, "property")
                ps = [Sym("symbol"), name] + [x for x in parent[2:] if not (isinstance(x, list) and x and x[0] in ("property", "symbol"))]
                ps += props
                for u in find(parent, "symbol"):
                    u = copy.deepcopy(u)
                    u[1] = u[1].replace(ext[1], name, 1)
                    ps.append(u)
                s = ps
        s[1] = lib_id
        return s

    @staticmethod
    def lib_pins(sym):
        out = {}
        def walk(e):
            for x in e:
                if isinstance(x, list) and x and x[0] == "pin":
                    at = find1(x, "at")
                    num = find1(x, "number")[1]
                    out.setdefault(num, []).append((float(at[1]), float(at[2]), float(at[3]) if len(at) > 3 else 0.0))
                elif isinstance(x, list):
                    walk(x)
        walk(sym)
        return out

    # ------------------------------------------------------------ primitives
    @staticmethod
    def F(size=1.27, hide=False, justify=None):
        e = S("effects", S("font", S("size", size, size)))
        if justify:
            e.append(S("justify", *[Sym(j) for j in justify.split()]))
        if hide:
            e.append(Sym("hide"))
        return e

    @staticmethod
    def g(v):
        return round(v, 2)

    @staticmethod
    def rot(x, y, r):
        a = math.radians(r)
        c, s = round(math.cos(a)), round(math.sin(a))
        return (x * c + y * s, -x * s + y * c)

    def wire(self, x1, y1, x2, y2):
        g = self.g
        self.items.append(S("wire", S("pts", S("xy", g(x1), g(y1)), S("xy", g(x2), g(y2))),
                            S("stroke", S("width", 0), S("type", Sym("default"))),
                            S("uuid", self.U("w%s,%s,%s,%s" % (g(x1), g(y1), g(x2), g(y2))))))

    def junction(self, x, y):
        g = self.g
        self.items.append(S("junction", S("at", g(x), g(y)), S("diameter", 0), S("color", 0, 0, 0, 0),
                            S("uuid", self.U("j%s,%s" % (g(x), g(y))))))

    def label(self, name, x, y, d):
        ang, just = {(1, 0): (0, "left bottom"), (-1, 0): (180, "right bottom"),
                     (0, -1): (90, "left bottom"), (0, 1): (270, "right bottom")}[d]
        g = self.g
        self.items.append(S("label", name, S("at", g(x), g(y), ang), S("fields_autoplaced"),
                            self.F(justify=just), S("uuid", self.U("l%s,%s,%s" % (name, g(x), g(y))))))

    def noconnect(self, x, y):
        g = self.g
        self.items.append(S("no_connect", S("at", g(x), g(y)), S("uuid", self.U("nc%s,%s" % (g(x), g(y))))))

    def text(self, t, x, y, size=1.27):
        self.items.append(S("text", t, S("at", x, y, 0), self.F(size=size, justify="left bottom"),
                            S("uuid", self.U("t" + t[:40] + str(x) + str(y)))))

    def symbol_inst(self, lib_id, ref, value, x, y, r=0, fp="", props=None, ref_at=None, val_at=None,
                    hide_ref=False):
        g = self.g
        self.lib_ids.add(lib_id)
        sym = self.get_symbol(lib_id)
        pins = self.lib_pins(sym)
        uid = self.U("sym" + ref)
        ra = ref_at or (x + 2.54, y - 1.27, "left")
        va = val_at or (x + 2.54, y + 1.27, "left")
        e = S("symbol", S("lib_id", lib_id), S("at", g(x), g(y), r), S("unit", 1),
              S("in_bom", Sym("no" if lib_id.startswith("Mechanical:MountingHole") else "yes")), S("on_board", Sym("yes")), S("dnp", Sym("no")),
              S("uuid", uid),
              S("property", "Reference", ref, S("at", g(ra[0]), g(ra[1]), r % 180), self.F(hide=hide_ref, justify=ra[2])),
              S("property", "Value", value, S("at", g(va[0]), g(va[1]), r % 180), self.F(justify=va[2])),
              S("property", "Footprint", fp, S("at", g(x), g(y), 0), self.F(hide=True)),
              S("property", "Datasheet", "~", S("at", g(x), g(y), 0), self.F(hide=True)))
        for k, v in (props or {}).items():
            e.append(S("property", k, v, S("at", g(x), g(y), 0), self.F(hide=True)))
        for num in sorted(pins):
            e.append(S("pin", num, S("uuid", self.U("pin" + ref + num))))
        e.append(S("instances", S("project", self.project, S("path", "/" + self.root, S("reference", ref), S("unit", 1)))))
        self.items.append(e)
        ends = {}
        for num, lst in pins.items():
            out = []
            for (px, py, pa) in lst:
                sx, sy = self.rot(px, -py, r)
                a = math.radians(pa)
                dx, dy = self.rot(-round(math.cos(a)), round(math.sin(a)), r)
                out.append((g(x + sx), g(y + sy), (dx, dy)))
            ends[num] = out
        return ends

    def power(self, name, x, y, r=0):
        g = self.g
        self.pwr += 1
        is_flag = name == "PWR_FLAG"
        ref = ("#FLG%02d" if is_flag else "#PWR%03d") % self.pwr
        lib_id = "power:" + name
        if is_flag:
            va = (x, y - 3.81)
        elif r == 0:
            va = (x, y + 3.81) if name == "GND" else (x, y - 3.81)
        else:
            va = (x, y - 3.81) if name == "GND" else (x, y + 3.81)
        self.lib_ids.add(lib_id)
        self.items.append(S("symbol", S("lib_id", lib_id), S("at", g(x), g(y), r), S("unit", 1),
                            S("in_bom", Sym("yes")), S("on_board", Sym("yes")), S("dnp", Sym("no")),
                            S("uuid", self.U("pwr%d" % self.pwr)),
                            S("property", "Reference", ref, S("at", g(x), g(y) + 5, 0), self.F(hide=True)),
                            S("property", "Value", name, S("at", g(va[0]), g(va[1]), 0), self.F(hide=(name == "GND"))),
                            S("property", "Footprint", "", S("at", g(x), g(y), 0), self.F(hide=True)),
                            S("property", "Datasheet", "", S("at", g(x), g(y), 0), self.F(hide=True)),
                            S("pin", "1", S("uuid", self.U("pwrpin%d" % self.pwr))),
                            S("instances", S("project", self.project, S("path", "/" + self.root, S("reference", ref), S("unit", 1))))))

    def attach(self, x, y, d, conn, stub=2.54):
        g = self.g
        if (x, y) in self.ends_done:
            return
        self.ends_done.add((x, y))
        if conn is None:
            self.noconnect(x, y)
            return
        ex, ey = g(x + d[0] * stub), g(y + d[1] * stub)
        self.wire(x, y, ex, ey)
        self.segs.append((x, y, ex, ey, conn))
        self.pts.append((ex, ey, conn, "stub-end"))
        if conn in self.power_nets:
            if d[0] != 0:
                self.power(conn, ex, ey, 90 if d[0] == 1 else 270)
            else:
                self.power(conn, ex, ey, 0 if d[1] == 1 else 180)
        else:
            self.label(conn, ex, ey, d)

    def place(self, part, x, y, r=0, stub=2.54, special=(), ref_at=None, val_at=None):
        props = {}
        if part.get("mpn"):
            props["MPN"] = part["mpn"]
        if part.get("desc"):
            props["Description"] = part["desc"]
        ends = self.symbol_inst(part["lib"], part["ref"], part["value"], x, y, r, part["fp"], props,
                                ref_at=ref_at, val_at=val_at)
        for num, lst in ends.items():
            for (px, py, d) in lst:
                self.pts.append((px, py, part["nets"].get(num), part["ref"] + "." + num))
            if num in special:
                continue
            for (px, py, d) in lst:
                self.attach(px, py, d, part["nets"].get(num), stub=stub)
        return ends

    def flag(self, net, x, y):
        g = self.g
        self.power("PWR_FLAG", x, y)
        self.wire(x, y, x, g(y + 2.54))
        if net in self.power_nets:
            self.power(net, x, g(y + 2.54), 0)
        else:
            self.label(net, x, g(y + 2.54), (0, 1))

    def check(self):
        """report places where different nets touch (pin/stub end on a foreign wire)."""
        bad = []
        def on(px, py, x1, y1, x2, y2):
            if abs(x1 - x2) < 1e-6:
                return abs(px - x1) < 1e-6 and min(y1, y2) - 1e-6 <= py <= max(y1, y2) + 1e-6
            if abs(y1 - y2) < 1e-6:
                return abs(py - y1) < 1e-6 and min(x1, x2) - 1e-6 <= px <= max(x1, x2) + 1e-6
            return False
        for (px, py, net, what) in self.pts:
            for (x1, y1, x2, y2, n2) in self.segs:
                if n2 != net and on(px, py, x1, y1, x2, y2):
                    bad.append((what, net, n2, px, py))
        return bad

    def write(self, path, title, rev, date, comments=(), paper="A2"):
        lib_symbols = S("lib_symbols", *[self.get_symbol(l) for l in sorted(self.lib_ids)])
        tb = S("title_block", S("title", title), S("date", date), S("rev", rev), S("company", ""))
        for i, c in enumerate(comments):
            tb.append(S("comment", i + 1, c))
        sch = S("kicad_sch", S("version", 20230121), S("generator", Sym("eeschema")),
                S("uuid", self.root), S("paper", paper), tb, lib_symbols, *self.items,
                S("sheet_instances", S("path", "/", S("page", "1"))))
        text = dump(sch) + "\n"
        # KiCad 7 (format 20230121) writes UUIDs bare; quoted UUIDs are a KiCad 8 habit that
        # KiCad 7 tolerates but stricter third-party importers (EasyEDA) may not
        text = re.sub(r'\(uuid "([0-9a-fA-F-]{36})"\)', r"(uuid \1)", text)
        open(path, "w").write(text)

# ---------------------------------------------------------------- custom symbol builder
def F(size=1.27, hide=False, justify=None):
    return Sheet.F(size, hide, justify)

def build_symbol(name, ref_prefix, value, footprint, left, right, bottom=(), top=(), width=None,
                 description="", datasheet="~", keywords=""):
    """left/right: list of (pin_number, pin_name, type) or None for a gap.
    bottom/top: list of (num, name, type)."""
    pitch = 2.54
    n = max(len(left), len(right))
    h = (n + 1) * pitch
    if width is None:
        longest = max([len(p[1]) for p in left + right if p] + [4])
        width = max(15.24, round((longest * 1.27 * 2 + 5) / pitch) * pitch)
    hw = round(width / 2 / pitch) * pitch
    top_y = round(h / 2 / pitch) * pitch
    pins = []
    def pin(ptype, x, y, ang, nm, num):
        return S("pin", Sym(ptype), Sym("line"), S("at", x, y, ang), S("length", 2.54),
                 S("name", nm, F()), S("number", num, F()))
    for i, p in enumerate(left):
        if p:
            pins.append(pin(p[2], -hw - 2.54, round(top_y - (i + 1) * pitch, 2), 0, p[1], p[0]))
    for i, p in enumerate(right):
        if p:
            pins.append(pin(p[2], hw + 2.54, round(top_y - (i + 1) * pitch, 2), 180, p[1], p[0]))
    bot_y = round(top_y - (n + 1) * pitch, 2)
    for i, p in enumerate(bottom):
        x = round((i - (len(bottom) - 1) / 2) * pitch, 2)
        x = round(round(x / 1.27) * 1.27, 2)
        pins.append(pin(p[2], x, bot_y - 2.54, 90, p[1], p[0]))
    for i, p in enumerate(top):
        x = round((i - (len(top) - 1) / 2) * pitch, 2)
        x = round(round(x / 1.27) * 1.27, 2)
        pins.append(pin(p[2], x, top_y + 2.54, 270, p[1], p[0]))
    body = S("symbol", name + "_0_1",
             S("rectangle", S("start", -hw, top_y), S("end", hw, bot_y),
               S("stroke", S("width", 0.254), S("type", Sym("default"))), S("fill", S("type", Sym("background")))))
    def prop(k, v, x, y, hide=False, j=None):
        return S("property", k, v, S("at", x, y, 0), F(hide=hide, justify=j))
    return S("symbol", name, S("in_bom", Sym("yes")), S("on_board", Sym("yes")),
             prop("Reference", ref_prefix, -hw, top_y + 1.27 + (2.54 if top else 0), j="left"),
             prop("Value", value, -hw, bot_y - 1.27 - (2.54 if bottom else 0), j="left top"),
             prop("Footprint", footprint, 0, bot_y - 6, hide=True),
             prop("Datasheet", datasheet, 0, bot_y - 8, hide=True),
             prop("ki_keywords", keywords, 0, 0, hide=True),
             prop("ki_description", description, 0, 0, hide=True),
             body, S("symbol", name + "_1_1", *pins))
