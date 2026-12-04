// A plot over a log frequency axis (EQ curves, thresholds, measurements), as the control page draws.
import Foundation
import SwiftUI

struct PlotSeries {
    enum Mark { case none, cross, circle }
    var points: [(Double, Double?)]
    var color: Color
    var width: CGFloat = 2
    var dashed = false
    var marks: Mark = .none
}

struct LogPlot: View {
    var xmin: Double
    var xmax: Double
    var ymin: Double
    var ymax: Double
    var ystep: Double
    var invert = false
    var plus = false
    var series: [PlotSeries]
    var height: CGFloat = 210

    @Environment(\.colorScheme) private var scheme

    var body: some View {
        let pal = Palette(scheme)
        Canvas { ctx, size in
            let L: CGFloat = 36, R: CGFloat = 8, Tp: CGFloat = 8, B: CGFloat = 20
            let pw = max(1, size.width - L - R), ph = max(1, size.height - Tp - B)
            func fx(_ f: Double) -> CGFloat { L + pw * CGFloat(log(f / xmin) / log(xmax / xmin)) }
            func fy(_ v: Double) -> CGFloat {
                let t = CGFloat((v - ymin) / (ymax - ymin))
                return invert ? Tp + ph * t : Tp + ph * (1 - t)
            }
            // frequency grid
            var dec = 10.0
            while dec <= 100_000 {
                for m in [1.0, 2.0, 5.0] {
                    let f = dec * m
                    if f < xmin || f > xmax { continue }
                    var p = Path()
                    p.move(to: CGPoint(x: fx(f), y: Tp))
                    p.addLine(to: CGPoint(x: fx(f), y: Tp + ph))
                    ctx.stroke(p, with: .color(m == 1 ? pal.grid2 : pal.grid), lineWidth: 1)
                    let label = f >= 1000 ? "\(fmtAxis(f / 1000))k" : fmtAxis(f)
                    ctx.draw(Text(label).font(.system(size: 10)).foregroundColor(pal.ink2),
                             at: CGPoint(x: fx(f), y: size.height - 8), anchor: .center)
                }
                dec *= 10
            }
            // level grid
            var v = (ymin / ystep).rounded(.up) * ystep
            while v <= ymax + 1e-9 {
                var p = Path()
                p.move(to: CGPoint(x: L, y: fy(v)))
                p.addLine(to: CGPoint(x: L + pw, y: fy(v)))
                ctx.stroke(p, with: .color(abs(v) < 1e-9 ? pal.grid2 : pal.grid), lineWidth: 1)
                let label = (v > 0 && plus ? "+" : "") + fmtAxis(v)
                ctx.draw(Text(label).font(.system(size: 10)).foregroundColor(pal.ink2),
                         at: CGPoint(x: L - 5, y: fy(v)), anchor: .trailing)
                v += ystep
            }
            // series
            for s in series {
                var p = Path()
                var pen = false
                for (f, y) in s.points {
                    guard let y, y.isFinite, f >= xmin, f <= xmax else { pen = false; continue }
                    let pt = CGPoint(x: fx(f), y: fy(min(max(y, ymin), ymax)))
                    if pen { p.addLine(to: pt) } else { p.move(to: pt) }
                    pen = true
                }
                let style = StrokeStyle(lineWidth: s.width, lineCap: .round, lineJoin: .round, dash: s.dashed ? [5, 4] : [])
                ctx.stroke(p, with: .color(s.color), style: style)
                if s.marks != .none {
                    for (f, y) in s.points {
                        guard let y, y.isFinite, f >= xmin, f <= xmax else { continue }
                        let c = CGPoint(x: fx(f), y: fy(min(max(y, ymin), ymax)))
                        var m = Path()
                        if s.marks == .cross {
                            m.move(to: CGPoint(x: c.x - 4, y: c.y - 4)); m.addLine(to: CGPoint(x: c.x + 4, y: c.y + 4))
                            m.move(to: CGPoint(x: c.x + 4, y: c.y - 4)); m.addLine(to: CGPoint(x: c.x - 4, y: c.y + 4))
                        } else {
                            m.addEllipse(in: CGRect(x: c.x - 4, y: c.y - 4, width: 8, height: 8))
                        }
                        ctx.stroke(m, with: .color(s.color), lineWidth: 2)
                    }
                }
            }
        }
        .frame(height: height)
        .accessibilityLabel("Plot")
    }
}

private func fmtAxis(_ v: Double) -> String {
    if abs(v - v.rounded()) < 1e-9 { return String(Int(v.rounded())).replacingOccurrences(of: "-", with: "−") }
    return String(format: "%.1f", v).replacingOccurrences(of: "-", with: "−")
}

/// Colour key under a plot.
struct PlotKey: View {
    let items: [(String, Color)]
    var note: String? = nil
    var body: some View {
        HStack(spacing: 12) {
            ForEach(items.indices, id: \.self) { i in
                HStack(spacing: 5) {
                    RoundedRectangle(cornerRadius: 1).fill(items[i].1).frame(width: 14, height: 3)
                    Text(items[i].0)
                }
            }
            if let note { Text(note) }
        }
        .font(.caption)
        .foregroundStyle(.secondary)
    }
}
