import Foundation
import SwiftUI

/// The loopback plug's wiring, as the control page draws it.
struct LoopbackDiagram: View {
    @Environment(\.colorScheme) private var scheme
    var body: some View {
        let pal = Palette(scheme)
        Canvas { ctx, size in
            let s = size.width / 520
            func P(_ x: CGFloat, _ y: CGFloat) -> CGPoint { CGPoint(x: x * s, y: y * s) }
            func box(_ x: CGFloat, _ y: CGFloat, _ w: CGFloat, _ h: CGFloat) {
                let r = CGRect(x: x * s, y: y * s, width: w * s, height: h * s)
                ctx.fill(Path(roundedRect: r, cornerRadius: 3 * s), with: .color(Color(uiColor: .tertiarySystemFill)))
                ctx.stroke(Path(roundedRect: r, cornerRadius: 3 * s), with: .color(pal.ink2), lineWidth: 1)
            }
            func wire(_ pts: [(CGFloat, CGFloat)]) {
                var p = Path()
                p.move(to: P(pts[0].0, pts[0].1))
                for q in pts.dropFirst() { p.addLine(to: P(q.0, q.1)) }
                ctx.stroke(p, with: .color(.primary), lineWidth: 1.6)
            }
            func label(_ t: String, _ x: CGFloat, _ y: CGFloat) {
                ctx.draw(Text(t).font(.system(size: 12 * s)), at: P(x, y), anchor: .bottomLeading)
            }
            box(10, 70, 150, 70)
            label("4-pole 3.5 mm plug (CTIA)", 12, 64)
            label("tip: left", 20, 94); label("ring 1: right", 20, 112); label("ring 2: ground", 20, 130)
            label("sleeve: mic", 92, 160)
            wire([(160, 88), (200, 88)]); box(200, 80, 40, 16); label("10 µF", 200, 77)
            wire([(240, 88), (270, 88)]); box(270, 80, 46, 16); label("10 k", 278, 77)
            wire([(160, 106), (190, 106), (190, 120), (200, 120)]); box(200, 112, 40, 16); label("10 µF", 200, 146)
            wire([(240, 120), (270, 120)]); box(270, 112, 46, 16); label("10 k", 278, 146)
            wire([(316, 88), (360, 88), (360, 180), (160, 180), (160, 142)])
            wire([(316, 120), (360, 120)])
            wire([(360, 140), (400, 140)]); box(400, 132, 46, 16); label("4.7 k", 404, 129)
            wire([(446, 140), (480, 140), (480, 124), (160, 124)])
            for (x, y) in [(CGFloat(360), CGFloat(140)), (360, 120)] {
                ctx.fill(Path(ellipseIn: CGRect(x: (x - 3) * s, y: (y - 3) * s, width: 6 * s, height: 6 * s)), with: .color(.primary))
            }
            label("sleeve node", 372, 198); label("to ring 2", 452, 120)
        }
        .aspectRatio(520.0 / 210.0, contentMode: .fit)
        .accessibilityLabel("Loopback plug: tip and ring 1 each through 10 µF and 10 k to the sleeve; 4.7 k from the sleeve to ring 2.")
    }
}

struct MeasureView: View {
    @EnvironmentObject private var m: DacModel
    @Environment(\.colorScheme) private var scheme

    var body: some View {
        let pal = Palette(scheme)
        let r = m.meas.flatMap { $0.done ? $0 : nil }
        Form {
            if !m.connected { NotConnectedSection() }
            Section {
                LoopbackDiagram()
                Text("About −20 dB into the headset mic input, and the 4.7 k makes the jack see a headset mic. Electrolytic caps: + towards the sleeve (it sits at about 1.8 V). Film or ceramic are fine too.")
                    .font(.callout).foregroundStyle(.secondary)
                Text("What it measures is the DAC, the headphone amplifier and the mic input together. The mic input's coupling capacitor takes about 2 dB off at 20 Hz (the correction below takes it out), and its noise and distortion set the floor: THD+N near −90 dB means the analogue path is as good as this method can see. Use a 44.1 or 48 kHz stream.")
                    .font(.footnote).foregroundStyle(.secondary)
            } header: {
                Text("Loopback plug")
            }
            Section("Run") {
                HStack {
                    Button("Measure") { m.measureStart() }.buttonStyle(.borderedProminent)
                    Button("Stop") { m.measureStop() }.buttonStyle(.bordered)
                }
                .disabled(!m.connected)
                Toggle("Run without a mic line seen", isOn: $m.measForce)
                Readout(title: "State", value: m.measState)
                Readout(title: "1 kHz at the ADC", value: r.map { "\(fmt1($0.level1k.0)) / \(fmt1($0.level1k.1)) dBFS" } ?? "—")
                Readout(title: "THD+N at 1 kHz", value: r.map { "\(fmt1($0.thdn1k.0)) / \(fmt1($0.thdn1k.1)) dB" } ?? "—")
                Readout(title: "Noise floor", value: r.map { "\(fmt1($0.noise)) dBFS" } ?? "—")
                Readout(title: "Balance (R − L)", value: r.map { "\(fmt2($0.balance)) dB" } ?? "—")
                Readout(title: "Mic gain used", value: r.map { "\($0.micGainDb) dB, generator \($0.generatorDbfs) dBFS, \($0.sampleRate) Hz" } ?? "—")
                Toggle("Correct for the mic input's 14 Hz coupling", isOn: $m.measCorrect)
            }
            Section {
                LogPlot(xmin: 20, xmax: 20000, ymin: -3, ymax: 1, ystep: 0.5, plus: true,
                        series: r.map { r in
                            [PlotSeries(points: r.response(ear: 0, corrected: m.measCorrect), color: pal.left, marks: .circle),
                             PlotSeries(points: r.response(ear: 1, corrected: m.measCorrect), color: pal.right, marks: .circle)]
                        } ?? [])
                PlotKey(items: [("left", pal.left), ("right", pal.right)], note: "dB re 1 kHz")
            } header: {
                Text("Frequency response")
            }
            Section {
                LogPlot(xmin: 20, xmax: 20000, ymin: -110, ymax: -40, ystep: 10,
                        series: r.map { r in
                            [PlotSeries(points: r.thdn(ear: 0), color: pal.left, marks: .circle),
                             PlotSeries(points: r.thdn(ear: 1), color: pal.right, marks: .circle)]
                        } ?? [])
                PlotKey(items: [("left", pal.left), ("right", pal.right)], note: "dB re the tone")
            } header: {
                Text("THD+N")
            }
        }
        .navigationTitle("Measure")
        .dacToolbar()
    }
}
