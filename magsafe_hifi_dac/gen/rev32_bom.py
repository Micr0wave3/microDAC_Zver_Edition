"""Rev 3.2 order lists, from lcsc_parts.py:

- parts/magsafe_hifi_dac_order_LCSC.csv: every LCSC part of one board, for LCSC's BOM Tool (map
  "Quantity" and "LCSC Part Number"), with the stock and price on the day it was checked
- parts/magsafe_hifi_dac_user_sourced.csv: the parts LCSC doesn't sell (XU316, sealed USB-C
  sockets, sealed keys), with a DigiKey reference
- magsafe_hifi_dac_parts_order.csv: both, with line prices and the cost check
Every placed part of the board is on exactly one line (asserted)."""
import csv, os
from design2 import PARTS, PROJECT
from lcsc_parts import LINES, USER, NOT_PLACED, by_ref

USD_CHF = 1 / 1.2221        # xe.com mid-market, 2026-11-09
EUR_CHF = 0.9237            # wise.com mid-market, 2026-11-09
ROOT = "/home/claude/" + PROJECT
os.makedirs(ROOT + "/parts", exist_ok=True)

m = by_ref()
placed = {p["ref"]: p for p in PARTS if p["ref"] not in NOT_PLACED}
assert set(m) == set(placed), set(m) ^ set(placed)
for r, p in placed.items():
    assert m[r][1][1] == p["value"], (r, p["value"], m[r][1][1])

lc_rows, cost_rows, lc_total = [], [], 0.0
for refs, val, num, man, mpn, desc, qty, unit, basis, stock, day in LINES:
    n = len(refs.split(","))
    assert qty >= n, (refs, qty)
    assert stock >= qty, (num, stock, qty)
    line = qty * unit * USD_CHF
    lc_total += line
    note = ""
    if stock < 100:
        note = "only %d in stock on %s: order soon" % (stock, day)
    lc_rows.append([qty, num, mpn, man, refs, desc, n, "{:,}".format(stock), day,
                    ("from %.4f" if basis == "from" else "%.4f") % unit + (" (est.)" if basis == "est." else ""), note])
    cost_rows.append([refs if n <= 6 else "%s ... (%d)" % (",".join(refs.split(",")[:3]), n), "%s %s" % (man, mpn),
                      "LCSC", num, qty, "USD %.4f" % unit, "%.2f" % line, basis])

user_total = 0.0
us_rows = []
for refs, val, man, mpn, desc, qty, dk, price, stock, why in USER:
    cur, amount = price.split()
    unit_chf = float(amount) * (EUR_CHF if cur == "EUR" else 1.0)
    user_total += qty * unit_chf
    us_rows.append([qty, mpn, man, refs, desc, dk, price, "{:,}".format(stock), why])
    cost_rows.append([refs, "%s %s" % (man, mpn), "you (e.g. DigiKey)", dk, qty, price, "%.2f" % (qty * unit_chf), "quote"])

with open(ROOT + "/parts/%s_order_LCSC.csv" % PROJECT, "w", newline="") as f:
    w = csv.writer(f)
    w.writerow(["Quantity", "LCSC Part Number", "Manufacturer Part Number", "Manufacturer", "Designator",
                "Description", "Qty per board", "LCSC stock", "Stock checked", "Unit price USD", "Note"])
    w.writerows(lc_rows)
with open(ROOT + "/parts/%s_user_sourced.csv" % PROJECT, "w", newline="") as f:
    w = csv.writer(f)
    w.writerow(["Quantity", "Manufacturer Part Number", "Manufacturer", "Designator", "Description",
                "DigiKey Part Number (reference)", "DigiKey unit price (25 Nov 2026)", "DigiKey stock (25 Nov 2026)",
                "Why not LCSC"])
    w.writerows(us_rows)
with open(ROOT + "/%s_parts_order.csv" % PROJECT, "w", newline="") as f:
    w = csv.writer(f)
    w.writerow(["Refs", "Part", "Source", "Order number", "Order qty", "Unit price", "Line CHF", "Price"])
    w.writerows(cost_rows)
    w.writerow([])
    w.writerow(["", "Subtotal LCSC (%d lines)" % len(LINES), "", "", "", "", "%.2f" % lc_total, ""])
    w.writerow(["", "Subtotal parts you source (XU316, USB-C sockets, keys; DigiKey prices)", "", "", "", "",
                "%.2f" % user_total, ""])
    w.writerow(["", "PARTS TOTAL (excl. delivery)", "", "", "", "", "%.2f" % (lc_total + user_total), ""])
    w.writerow(["", "Board fabrication + delivery (your figure)", "", "", "", "", "15.00", ""])
    w.writerow(["", "GRAND TOTAL", "", "", "", "", "%.2f" % (lc_total + user_total + 15), ""])
print("LCSC lines %d, %.2f CHF | your parts %.2f CHF | parts %.2f CHF | with the board %.2f CHF"
      % (len(LINES), lc_total, user_total, lc_total + user_total, lc_total + user_total + 15))
print("low stock:", [(r[1], r[7]) for r in lc_rows if int(r[7].replace(",", "")) < 1000])
