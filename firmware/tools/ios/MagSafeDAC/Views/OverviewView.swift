import Foundation
import SwiftUI

struct NotConnectedSection: View {
    @EnvironmentObject private var model: DacModel
    var body: some View {
        Section {
            if let problem = model.midiProblem {
                Text("MIDI is not available: \(problem)").foregroundStyle(.secondary)
            } else if model.searching {
                HStack(spacing: 10) {
                    ProgressView()
                    Text("Looking for the DAC…")
                }
            } else {
                VStack(alignment: .leading, spacing: 8) {
                    Text("No DAC found").font(.headline)
                    Text("Plug the DAC into the iPhone. It needs firmware 3.3 or later, which adds the USB MIDI port this app talks through; nothing needs pairing or setting up.")
                        .font(.callout).foregroundStyle(.secondary)
                }
                .padding(.vertical, 4)
                Button("Look again") { Task { await model.search() } }
            }
        }
    }
}

struct Kpi: View {
    let value: String
    let label: String
    var body: some View {
        VStack(alignment: .leading, spacing: 2) {
            Text(value).font(.system(size: 19, weight: .semibold, design: .monospaced)).lineLimit(1).minimumScaleFactor(0.6)
            Text(label).font(.caption).foregroundStyle(.secondary).lineLimit(1)
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .padding(.horizontal, 10)
        .padding(.vertical, 8)
        .background(RoundedRectangle(cornerRadius: 8).fill(Color(uiColor: .tertiarySystemFill)))
    }
}

struct OverviewView: View {
    @EnvironmentObject private var model: DacModel

    var body: some View {
        Form {
            if let t = model.tel {
                let p = t.prof
                Section("Now") {
                    LazyVGrid(columns: [GridItem(.adaptive(minimum: 104), spacing: 8)], spacing: 8) {
                        let fs = t[T.fs], i2s = t[T.i2s] == 0 ? fs : t[T.i2s]
                        Kpi(value: fs > 0 ? String(format: "%.1f kHz", Double(fs) / 1000) : "—", label: "stream")
                        Kpi(value: i2s > 0 ? String(format: "%.1f kHz", Double(i2s) / 1000) : "—", label: "DAC rate")
                        Kpi(value: "\(t[T.bits] & 255) bit", label: (t[T.bits] >> 9) & 1 == 1 ? "DSD to PCM" : (t[T.bits] >> 8) & 1 == 1 ? "DoP" : "effective bits")
                        Kpi(value: cdb(t[T.spl]), label: "dB(A) SPL est.")
                        Kpi(value: "−" + fmt1(Double(t[T.hostVol] & 255) / 2), label: "phone volume dB")
                        Kpi(value: Names.xfeed[min(p.xfeed, 3)], label: "crossfeed")
                        Kpi(value: p.eq < Names.eqs.count ? Names.eqs[p.eq] : "?", label: "EQ")
                    }
                    .padding(.vertical, 4)
                    let chips = Names.status.indices.filter { t.stat($0) }
                    if !chips.isEmpty {
                        FlowLayout {
                            ForEach(chips, id: \.self) { i in Chip(text: Names.status[i], hot: Names.hotStatus.contains(i)) }
                        }
                        .padding(.vertical, 2)
                    }
                }
                Section("Output") {
                    let load = s32(t[T.load])
                    Readout(title: "Load", value: (load >= 0 ? "\(load) Ω" : "unknown") + ", "
                            + Names.range[min(Int(t[T.range]), 2)] + " full scale")
                    let h = t[T.hostVol]
                    Readout(title: "Phone volume", value: "−\(fmt1(Double(h & 255) / 2)) / −\(fmt1(Double(h >> 8 & 255) / 2)) dB"
                            + ((h >> 16) & 1 == 1 ? " muted" : ""))
                    let d = t[T.dacVol]
                    Readout(title: "DAC volume", value: "−\(fmt1(Double(d & 255) / 2)) / −\(fmt1(Double(d >> 8 & 255) / 2)) dB")
                    Readout(title: "Peak since last look", value: "\(cdb(t[T.pkL])) / \(cdb(t[T.pkR])) dBFS, \(t[T.clips]) clipped")
                    let l = t[T.levels]
                    Readout(title: "Output RMS (last second)", value: "\(rms(l & 0xFFFF)) / \(rms(l >> 16)) dBFS")
                }
                Section("DSP") {
                    Readout(title: "Pre-gain, loudness", value: "\(cdb(t[T.preGain])) dB, +\(cdb(t[T.loud])) dB")
                    Readout(title: "Headroom not given back", value: "\(cdb(t[T.lost])) dB")
                    let f = Double(max(1, t[T.frame]))
                    let pct = { (x: UInt32) in "\(Int((100 * Double(x) / f).rounded()))" }
                    Readout(title: "Load per frame", value: "EQ \(pct(t[T.ticksEq] & 0xFFFF))/\(pct(t[T.ticksEq] >> 16)) %, "
                            + "stereo \(pct(t[T.ticksSt] & 0xFFFF)) %, upsampler \(pct(t[T.ticksUps])) %")
                    Readout(title: "Upsampling", value: upsText(t[T.ups]))
                    Readout(title: "Limiter / average / compressor", value: "\(cdb(t[T.limGr])) / \(cdb(t[T.agcGr])) / \(cdb(t[T.compGr])) dB")
                }
                Section("Listening") {
                    Readout(title: "Level now", value: "\(cdb(t[T.spl])) dB(A) SPL (estimate)")
                    Readout(title: "This week's dose", value: "\(fmt1(Double(t[T.dosePm]) / 10)) % (\(Int((Double(t[T.play]) / 60).rounded())) min listened)")
                    Readout(title: "Oscillator", value: "\(fmt2(Double(s32(t[T.ppm])) / 100)) ppm")
                }
                Section("Headset") {
                    Readout(title: "State", value: Names.headset[Int(t[T.hs] & 3)])
                    Readout(title: "Mic", value: ((t[T.mic] >> 8) & 1 == 1 ? "on" : "off") + ", \(t[T.mic] & 255) dB gain")
                    Readout(title: "Remote presses", value: "\(t[T.hs] >> 16)")
                }
            } else {
                NotConnectedSection()
            }
        }
        .navigationTitle(model.connected ? "DAC" : "DAC Control")
        .dacToolbar()
        .refreshable { await model.search() }
    }

    private func rms(_ x: UInt32) -> String { x == 0xFFFF ? "−∞" : fmt1(-Double(x) / 10) }

    private func upsText(_ u: UInt32) -> String {
        let held = ["DoP", "measuring", "overload"].enumerated().filter { (u >> 8) & (1 << UInt32($0.offset)) != 0 }.map { $0.element }
        return (u & 1 == 1 ? "on" : "off") + ", ×\((u >> 4) & 15)" + (held.isEmpty ? "" : " (held: \(held.joined(separator: ", ")))")
            + ", \(u >> 16) late"
    }
}
