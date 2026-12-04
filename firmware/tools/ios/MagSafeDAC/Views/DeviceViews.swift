import Foundation
import SwiftUI

struct DisplayView: View {
    @EnvironmentObject private var m: DacModel

    var body: some View {
        let ui = m.tel?.ui, dop = m.tel?.dispOpts
        Form {
            if !m.connected { NotConnectedSection() }
            Section("Display") {
                ToggleRow(title: "Display on", hint: "also NEXT + PREV held 5 s",
                          value: m.value(.display, m.tel?.tile0(T0.disp).map { Int($0 & 1) }).map { $0 != 0 }) { m.set(.display, $0 ? 1 : 0) }
                ChoiceRow(title: "Mode", hint: "also NEXT + PREV held 0.5–5 s", options: opts(Names.displayModes),
                          value: m.value(.dispMode, dop.map { $0 & 7 })) { m.set(.dispMode, $0) }
                ToggleRow(title: "Game of Life when idle", hint: "10 s after the music stops, for 5 minutes",
                          value: m.value(.dispIdle, dop.map { ($0 & 8) == 0 ? 1 : 0 }).map { $0 != 0 }) { m.set(.dispIdle, $0 ? 1 : 0) }
            }
            Section("Scale and brightness") {
                SliderRow(title: "Brightness", range: 1...8, format: { "\(Int($0))" },
                          value: m.value(.dispBright, ui.map { let b = Int($0 >> 8 & 15); return b == 0 ? 5 : b })) { m.set(.dispBright, $0) }
                ToggleRow(title: "Peak dots", value: m.value(.dispPeak, ui.map { ($0 & 2) == 0 ? 1 : 0 }).map { $0 != 0 }) {
                    m.set(.dispPeak, $0 ? 1 : 0)
                }
                SliderRow(title: "Red LED at", hint: "spectrum: the band level that lights it", range: -30...0,
                          format: { "\(Int($0)) dBFS" },
                          value: m.value(.dispTop, ui.map { let t = Int($0 >> 16 & 255); return t == 0 ? -6 : 1 - t })) { m.set(.dispTop, $0) }
                SliderRow(title: "Step", hint: "dB per LED", range: 2...10, format: { "\(Int($0)) dB" },
                          value: m.value(.dispStep, ui.map { let s = Int($0 >> 24 & 15); return s == 0 ? 5 : s })) { m.set(.dispStep, $0) }
            }
            Section("Overlays") {
                overlay(1, "Volume bar when the volume changes", dop)
                overlay(2, "EQ curve on a preset change", dop)
                overlay(4, "Battery when charging the phone starts", dop)
                overlay(8, "Red column on clipping", dop)
            }
        }
        .navigationTitle("Display")
        .dacToolbar()
    }

    /// The options byte keeps the overlays switched OFF in bits 4-7; P_DISP_OVERLAY takes the ones ON.
    private func overlay(_ bit: Int, _ name: String, _ dop: Int?) -> some View {
        let on = m.value(.dispOverlay, dop.map { (~($0 >> 4)) & 15 })
        return ToggleRow(title: name, value: on.map { $0 & bit != 0 }) { v in
            var cur = on ?? 15
            cur = v ? cur | bit : cur & ~bit
            m.set(.dispOverlay, cur)
        }
    }
}

struct MicView: View {
    @EnvironmentObject private var m: DacModel

    var body: some View {
        let mic = m.tel?[T.mic], mp = m.tel?[T.micProc]
        Form {
            if !m.connected { NotConnectedSection() }
            Section("Headset mic") {
                ToggleRow(title: "Mic to the phone", value: m.value(.mic, mic.map { Int($0 >> 8 & 1) }).map { $0 != 0 }) { m.set(.mic, $0 ? 1 : 0) }
                ToggleRow(title: "Remote keys", value: m.value(.remote, mic.map { Int($0 >> 9 & 1) }).map { $0 != 0 }) { m.set(.remote, $0 ? 1 : 0) }
                SliderRow(title: "Mic gain", hint: "analogue, in the ADC", range: 0...42, format: { "\(Int($0)) dB" },
                          value: m.value(.micGain, mic.map { Int($0 & 255) })) { m.set(.micGain, $0) }
            }
            Section("Call clean-up") {
                ToggleRow(title: "High-pass", hint: "100 Hz: rumble, handling, wind",
                          value: m.value(.micHpf, mp.map { Int($0 >> 17 & 1) }).map { $0 != 0 }) { m.set(.micHpf, $0 ? 1 : 0) }
                ToggleRow(title: "Noise gate", hint: "15 dB down between words; learns the room in 1.5 s",
                          value: m.value(.micGate, mp.map { Int($0 >> 18 & 1) }).map { $0 != 0 }) { m.set(.micGate, $0 ? 1 : 0) }
                ToggleRow(title: "Automatic level", hint: "−6 to +15 dB on speech",
                          value: m.value(.micAgc, mp.map { Int($0 >> 19 & 1) }).map { $0 != 0 }) { m.set(.micAgc, $0 ? 1 : 0) }
                SliderRow(title: "Speech level", hint: "what the automatic level aims for", range: -30...(-10),
                          format: { "\(Int($0)) dBFS" }, value: m.value(.micTarget, mp.map { -Int($0 >> 24) })) { m.set(.micTarget, $0) }
            }
            if let t = m.tel {
                Section("Live") {
                    Readout(title: "Headset", value: Names.headset[Int(t[T.hs] & 3)])
                    Readout(title: "Mic", value: (t[T.hs] >> 5) & 1 == 1 ? "live" : "gated")
                    Readout(title: "Clean-up gain now", value: fmt1(Double(s16(t[T.micProc])) / 10) + " dB"
                            + ((t[T.micProc] >> 16) & 1 == 1 ? " (gate closed)" : ""))
                    let pk = t[T.mic] >> 16
                    Readout(title: "Peak", value: pk == 0xFFFF ? "−∞" : fmt1(-Double(pk) / 10) + " dBFS")
                    Readout(title: "Contact voltage", value: "\(s32(t[T.micMv])) mV")
                }
            }
        }
        .navigationTitle("Mic")
        .dacToolbar()
    }
}

struct DeviceView: View {
    @EnvironmentObject private var m: DacModel
    @State private var confirm: (UInt16, String)? = nil
    @State private var showConfirm = false

    var body: some View {
        let g = m.tel?[T.gen]
        Form {
            if !m.connected { NotConnectedSection() }
            Section {
                ChoiceRow(title: "Signal", options: opts(Names.generator), value: m.value(.genMode, g.map { Int($0 & 255) })) {
                    m.set(.genMode, $0)
                }
                NumberRow(title: "Frequency", hint: "Hz", range: 10...40000, value: m.value(.genFreq, g.map { Int($0 >> 16) })) {
                    m.set(.genFreq, $0)
                }
                NumberRow(title: "Level", hint: "dBFS (careful: this goes straight to your ears)", range: -120...0,
                          value: m.connected ? m.remembered("gen_level", -20) : nil) { m.setRemembered(.genLevel, "gen_level", $0) }
                ChoiceRow(title: "Channels", options: [Opt(id: 1, label: "left"), Opt(id: 2, label: "right"), Opt(id: 3, label: "both")],
                          value: m.value(.genCh, g.map { Int($0 >> 8 & 3) })) { m.set(.genCh, $0) }
            } header: {
                Text("Test generator")
            } footer: {
                Text("The level isn't reported by the DAC: this shows what the app last sent.")
            }
            Section("Housekeeping") {
                Button("Save settings now") { m.action(DA.saveNow) }
                Button("Forget headphone profiles", role: .destructive) {
                    confirm = (DA.forgetProfiles, "Forget every headphone profile the DAC has learned?")
                    showConfirm = true
                }
                Button("Reset the listening dose", role: .destructive) {
                    confirm = (DA.doseReset, "Reset this week's listening dose?")
                    showConfirm = true
                }
            }
            .disabled(!m.connected)
            Section("About") {
                if let i = m.info {
                    Readout(title: "Firmware", value: "\(i.fwString), console protocol \(i.proto)")
                }
                if !m.portName.isEmpty { Readout(title: "MIDI port", value: m.portName) }
                if let t = m.tel {
                    Readout(title: "Uptime", value: "\(Int((Double(t[T.up]) / 60).rounded())) min")
                    if let st = t.tile0(T0.store), let wr = t.tile0(T0.store + 2), let pr = t.tile0(T0.store + 5), let busy = t.tile0(T0.store + 4) {
                        Readout(title: "Settings store", value: "boot \(st), \(wr) writes, \(pr) profiles"
                                + (busy & 0x8000_0000 != 0 ? ", NO DATA PARTITION" : ""))
                    }
                    Readout(title: "I²C errors", value: "\(t[T.i2c])")
                    if let mw = t.tile0(T0.midi) {
                        Readout(title: "MIDI requests", value: "\(mw & 0xFFFF), \(mw >> 16 & 255) malformed, \(mw >> 24) dropped")
                    }
                }
            }
            if let t = m.tel {
                Section("Raw telemetry") {
                    Text(raw(t)).font(.system(size: 11, design: .monospaced)).foregroundStyle(.secondary).textSelection(.enabled)
                }
            }
        }
        .navigationTitle("Device")
        .dacToolbar()
        .confirmationDialog(confirm?.1 ?? "", isPresented: $showConfirm, titleVisibility: .visible) {
            Button("Yes", role: .destructive) { if let c = confirm { m.action(c.0) } }
        }
    }

    private func raw(_ t: Telemetry) -> String {
        let h = { (i: Int, v: UInt32) in "\(i): " + String(format: "%08x", v) }
        return t.t.enumerated().map { h($0.offset, $0.element) }.joined(separator: "  ")
            + "\ntile 0: " + t.t0.enumerated().map { h($0.offset, $0.element) }.joined(separator: "  ")
    }
}
