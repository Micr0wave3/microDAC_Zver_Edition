"""Minimal S-expression reader/writer for KiCad files."""
import re

class Sym(str):
    """Unquoted atom."""
    pass

_tok = re.compile(r'\s*(?:(\()|(\))|"((?:[^"\\]|\\.)*)"|([^\s()"]+))', re.S)

def parse(text):
    pos = 0
    stack = [[]]
    n = len(text)
    while pos < n:
        m = _tok.match(text, pos)
        if not m:
            if text[pos:].strip() == "":
                break
            raise ValueError("parse error at %d: %r" % (pos, text[pos:pos + 40]))
        pos = m.end()
        if m.group(1):
            stack.append([])
        elif m.group(2):
            lst = stack.pop()
            stack[-1].append(lst)
        elif m.group(3) is not None:
            s = m.group(3).replace('\\"', '"').replace('\\\\', '\\')
            stack[-1].append(s)
        else:
            stack[-1].append(Sym(m.group(4)))
    return stack[0][0] if len(stack[0]) == 1 else stack[0]

def q(s):
    return '"' + str(s).replace('\\', '\\\\').replace('"', '\\"') + '"'

def fmt(v):
    if isinstance(v, Sym):
        return str(v)
    if isinstance(v, bool):
        return "yes" if v else "no"
    if isinstance(v, (int,)):
        return str(v)
    if isinstance(v, float):
        s = ("%.4f" % v).rstrip("0").rstrip(".")
        return "0" if s in ("-0", "") else s
    if isinstance(v, str):
        return q(v)
    raise TypeError(v)

def dump(e, indent=0):
    if not isinstance(e, list):
        return fmt(e)
    if not e:
        return "()"
    # keep short lists on one line
    flat = "(" + " ".join(dump(x, 0) if isinstance(x, list) else fmt(x) for x in e) + ")"
    if len(flat) + indent < 100 and not any(isinstance(x, list) and len(x) > 0 and isinstance(x[0], Sym) and x[0] in ("symbol", "pin", "property", "footprint", "pad", "wire") for x in e[1:]):
        return flat
    out = "(" + fmt(e[0])
    for x in e[1:]:
        if isinstance(x, list):
            out += "\n" + " " * (indent + 2) + dump(x, indent + 2)
        else:
            out += " " + fmt(x)
    out += "\n" + " " * indent + ")"
    return out

def S(*a):
    """Build list with first element as symbol."""
    return [Sym(a[0])] + list(a[1:])

def find(e, key):
    return [x for x in e if isinstance(x, list) and x and x[0] == key]

def find1(e, key):
    r = find(e, key)
    return r[0] if r else None
