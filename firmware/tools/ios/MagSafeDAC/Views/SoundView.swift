import Foundation
import SwiftUI

struct SoundView: View {
    @EnvironmentObject private var m: DacModel

    var body: some View {
        let p = m.prof
        Form {
            if !m.connected { NotConnectedSection() }
            Section("Space") {
                ChoiceRow(title: "Crossfeed", hint: "speakers: a stereo pair in a small room, up to 96 kHz",
                          options: opts(Names.xfeed), value: m.value(.xfeed, p?.xfeed)) { m.set(.xfeed, $0) }
                ToggleRow(title: "Loudness", hint: "bass and treble lift at low volume",
                          value: m.value(.loud, p?.loud).map { $0 != 0 }) { m.set(.loud, $0 ? 1 : 0) }
                ToggleRow(title: "Mono", value: m.value(.mono, m.profFlag(0)).map { $0 != 0 }) { m.set(.mono, $0 ? 1 : 0) }
                SliderRow(title: "Balance", hint: "+ = right louder", range: -40...40,
                          format: { fmt1($0 / 2) + " dB" }, value: m.value(.balance, p?.balance)) { m.set(.balance, $0) }
                ToggleRow(title: "Commute compressor", hint: "evens out loud and quiet passages",
                          value: m.value(.comp, m.profFlag(6)).map { $0 != 0 }) { m.set(.comp, $0 ? 1 : 0) }
            }
            Section("DAC") {
                ChoiceRow(title: "Filter", options: opts(Names.filters), value: m.value(.filter, p?.filter)) { m.set(.filter, $0) }
                ToggleRow(title: "Upsampling", hint: "the DAC runs at 352.8 / 384 kHz; DoP and the measurement stay at the stream rate",
                          value: m.value(.upsample, m.tel.map { Int($0[T.ups] & 1) }).map { $0 != 0 }) { m.set(.upsample, $0 ? 1 : 0) }
                ToggleRow(title: "DSD to PCM", hint: "DSD goes through the EQ, the limiters and the dose meter; off = the DAC decodes it, bit-perfect",
                          value: m.value(.dsdPcm, m.tel.map { Int(($0[T.bits] >> 10) & 1) }).map { $0 != 0 }) { m.set(.dsdPcm, $0 ? 1 : 0) }
                SliderRow(title: "Trim", hint: "extra attenuation in the DAC", range: 0...80,
                          format: { ($0 > 0 ? "−" : "") + fmt1($0 / 2) + " dB" }, value: m.value(.trim, p?.trim)) { m.set(.trim, $0) }
                ToggleRow(title: "Swap left and right", value: m.value(.swap, m.profFlag(1)).map { $0 != 0 }) { m.set(.swap, $0 ? 1 : 0) }
                ToggleRow(title: "Invert left", value: m.value(.invL, m.profFlag(2)).map { $0 != 0 }) { m.set(.invL, $0 ? 1 : 0) }
                ToggleRow(title: "Invert right", value: m.value(.invR, m.profFlag(3)).map { $0 != 0 }) { m.set(.invR, $0 ? 1 : 0) }
                ToggleRow(title: "DC-blocking high-pass", value: m.connected ? m.remembered("hpf", 0).map { $0 != 0 } : nil) {
                    m.setRemembered(.hpf, "hpf", $0 ? 1 : 0)
                }
                ToggleRow(title: "Force bit-exact", hint: "no DSP at all",
                          value: m.connected ? m.remembered("dsp_off", 0).map { $0 != 0 } : nil) {
                    m.setRemembered(.dspOff, "dsp_off", $0 ? 1 : 0)
                }
            }
            Section("Hearing safety") {
                ToggleRow(title: "Peak limiter", value: m.value(.limit, m.profFlag(4)).map { $0 != 0 }) { m.set(.limit, $0 ? 1 : 0) }
                NumberRow(title: "Peak limit", hint: "dB SPL (estimated)", range: 70...130, value: m.value(.limitDb, p?.limDb)) {
                    m.set(.limitDb, $0)
                }
                ToggleRow(title: "Average limiter", value: m.value(.agc, m.profFlag(5)).map { $0 != 0 }) { m.set(.agc, $0 ? 1 : 0) }
                NumberRow(title: "Average limit", hint: "dB SPL (estimated)", range: 60...110, value: m.value(.agcDb, p?.agcDb)) {
                    m.set(.agcDb, $0)
                }
                NumberRow(title: "Headphone sensitivity", hint: "dB SPL per Vrms; 0 = guess from the load", range: 0...140,
                          value: m.value(.sens, p?.sens)) { m.set(.sens, $0) }
            }
            Section {
                NumberRow(title: "Amplifier off after silence", hint: "seconds", range: 5...3600,
                          value: m.connected ? m.remembered("idle_s", 60) : nil) { m.setRemembered(.idleS, "idle_s", $0) }
                ToggleRow(title: "Pause when unplugged", value: m.connected ? m.remembered("pause_unplug", 1).map { $0 != 0 } : nil) {
                    m.setRemembered(.pauseUnplug, "pause_unplug", $0 ? 1 : 0)
                }
                ToggleRow(title: "Full scale from the load", hint: "auto gain",
                          value: m.connected ? m.remembered("auto_gain", 1).map { $0 != 0 } : nil) {
                    m.setRemembered(.autoGain, "auto_gain", $0 ? 1 : 0)
                }
            } header: {
                Text("Power and behaviour")
            } footer: {
                Text("The DAC doesn't report the high-pass, bit-exact, amplifier and unplug settings, so these show what this app last sent.")
            }
        }
        .navigationTitle("Sound")
        .dacToolbar()
    }
}
