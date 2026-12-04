import Foundation
import SwiftUI

struct HearingView: View {
    @EnvironmentObject private var m: DacModel
    @Environment(\.colorScheme) private var scheme
    @State private var ears = "LR"

    var body: some View {
        let pal = Palette(scheme)
        Form {
            if !m.connected { NotConnectedSection() }
            Section {
                Text("Finds the quietest beeps you can hear at eight frequencies in each ear, through your headphones and this DAC, and turns the result into a personal EQ. It is not a medical test: it shows how you hear through these headphones, which is what an EQ can use.")
                    .font(.callout).foregroundStyle(.secondary)
                Text("Before you start: a quiet room, music paused, the volume where you usually listen. Don't change the volume during the test. Each step plays three short beeps in one ear; say whether you heard them.")
                    .font(.callout).foregroundStyle(.secondary)
                Picker("Test", selection: $ears) {
                    Text("both ears").tag("LR")
                    Text("left").tag("L")
                    Text("right").tag("R")
                }
                .pickerStyle(.segmented)
                .disabled(m.hearing != nil)
                if let h = m.hearing {
                    VStack(spacing: 10) {
                        Text(h.label).font(.headline)
                        Button { Task { await m.hearingAnswer(true) } } label: {
                            Text("I heard it").frame(maxWidth: .infinity).padding(.vertical, 10)
                        }
                        .buttonStyle(.borderedProminent)
                        .disabled(!h.canAnswer)
                        Button { Task { await m.hearingAnswer(false) } } label: {
                            Text("I heard nothing").frame(maxWidth: .infinity).padding(.vertical, 10)
                        }
                        .buttonStyle(.bordered)
                        .disabled(!h.canAnswer)
                        HStack {
                            Button("Play again") { Task { await m.hearingPresent(again: true) } }
                                .disabled(!h.canAnswer)
                            Spacer()
                            Button("Stop", role: .destructive) { Task { await m.hearingStop() } }
                        }
                        .buttonStyle(.borderless)
                    }
                    .padding(.vertical, 6)
                } else {
                    Button("Start the test") { Task { await m.hearingStart(ears) } }
                        .disabled(!m.connected)
                    if m.hearingDone { Text("Done. The personal EQ below is worked out from it.").foregroundStyle(.secondary) }
                }
            } header: {
                Text("Hearing test")
            }
            Section {
                let l = m.thresholds.losses()
                LogPlot(xmin: 200, xmax: 10000, ymin: -5, ymax: 50, ystep: 10, invert: true,
                        series: l.map { l in
                            [PlotSeries(points: Array(zip(Eq.persHz, l.left)), color: pal.left, marks: .cross),
                             PlotSeries(points: Array(zip(Eq.persHz, l.right)), color: pal.right, marks: .circle)]
                        } ?? [])
                PlotKey(items: [("left", pal.left), ("right", pal.right)])
            } header: {
                Text("Your thresholds")
            } footer: {
                Text(m.thresholds.losses() == nil ? "No test yet."
                     : "0 = your best point (after the normal shape of hearing); a point 20 lower needed beeps 20 dB louder.")
            }
            Section {
                LocalSliderRow(title: "Strength", hint: "how much of the difference to make up (a half is the usual start)",
                               range: 0...100, format: { "\(Int($0)) %" }, value: $m.strength)
                LocalSliderRow(title: "Ear balance", hint: "+ makes the right ear louder", range: -12...12,
                               format: { fmt1($0 / 2) + " dB" }, value: $m.persBalance)
                LogPlot(xmin: 100, xmax: 16000, ymin: -6, ymax: 15, ystep: 3, plus: true, series: persCurves(pal))
                Button("Send to the DAC and switch it on") { Task { await m.persSend() } }
                    .disabled(m.persGains == nil || !m.connected)
                ToggleRow(title: "Personal EQ in the DAC", value: m.persOn) { m.set(.pers, $0 ? 1 : 0) }
            } header: {
                Text("Personal EQ")
            } footer: {
                Text("Boosts are 0 to +12 dB per band. The DAC takes the largest boost off the digital level and gives it back with its volume, so nothing clips; at full volume the music is that much quieter.")
            }
        }
        .navigationTitle("Hearing test")
        .dacToolbar()
    }

    private func persCurves(_ pal: Palette) -> [PlotSeries] {
        guard let g = m.persGains else { return [] }
        let fr = Eq.logf(100, 16000, 140), bal = m.persBalance / 2
        return [
            PlotSeries(points: fr.map { ($0, Hearing.curve(gains: g.left, fs: 48000, at: $0) - max(0, bal)) }, color: pal.left),
            PlotSeries(points: fr.map { ($0, Hearing.curve(gains: g.right, fs: 48000, at: $0) - max(0, -bal)) }, color: pal.right),
        ]
    }
}
