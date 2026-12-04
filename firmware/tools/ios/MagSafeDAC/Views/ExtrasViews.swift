// Firmware 3.4: character and convolution (with the AutoEQ filter designer), calls, games.
import Foundation
import SwiftUI
import UniformTypeIdentifiers

struct EffectsView: View {
    @EnvironmentObject private var m: DacModel
    @Environment(\.colorScheme) private var scheme
    @State private var text = ""
    @State private var phase: IrDesign.Phase = .minimum
    @State private var slotA = 0
    @State private var nameA = "AutoEQ"
    @State private var importingText = false
    @State private var importingWav = false
    @State private var wav: [UInt8]?
    @State private var wavInfo = ""
    @State private var wavRoom = false
    @State private var slotB = 1
    @State private var nameB = "Room"
    @State private var confirmDelete: Int?

    var body: some View {
        let pal = Palette(scheme)
        let ch = m.tel.flatMap { $0.t.count > T.char ? $0[T.char] : nil }
        let cv = m.tel.flatMap { $0.t.count > T.conv ? $0[T.conv] : nil }
        Form {
            if !m.connected { NotConnectedSection() }
            Section {
                ChoiceRow(title: "Character", options: opts(Names.character), value: m.value(.char, ch.map { Int($0 & 3) })) { m.set(.char, $0) }
                SliderRow(title: "Drive", hint: "saturation", range: 0...100, format: { "\(Int($0))" },
                          value: m.value(.charDrive, ch.map { Int($0 >> 8 & 255) })) { m.set(.charDrive, $0) }
                SliderRow(title: "Noise", hint: "hiss, surface noise, crackle", range: 0...100, format: { "\(Int($0))" },
                          value: m.value(.charNoise, ch.map { Int($0 >> 16 & 255) })) { m.set(.charNoise, $0) }
                SliderRow(title: "Wow and flutter", range: 0...100, format: { "\(Int($0))" },
                          value: m.value(.charWow, ch.map { Int($0 >> 24) })) { m.set(.charWow, $0) }
            } header: {
                Text("Character")
            } footer: {
                Text("Tape: soft saturation behind a treble pre-emphasis, head bump, wow and flutter, hiss. Tube: the second harmonic first. Vinyl: a softer top, wow at 33⅓, surface noise and crackle, narrower bass. Small signals keep their level.")
            }
            Section {
                if let cv, let t = m.tel {
                    let info = t[T.convInfo]
                    Readout(title: "Engine", value: Names.convStates[min(Int(cv & 15), 6)]
                        + ((cv & 15) != 0 ? ", " + IrDesign.kindNames[Int(cv >> 4 & 3)] : ""))
                    Readout(title: "Taps", value: "\(info & 0xFFFF) per path" + ((info >> 25) != 0 ? " at \(info >> 25) kHz" : "")
                        + ((info >> 16 & 0x1FF) != 0 ? ", tail \(10 * (info >> 16 & 0x1FF)) ms" : ""))
                    Readout(title: "Load, late blocks", value: "\(cv >> 16 & 255) %, \(cv >> 24)")
                    Readout(title: "Level against the IR", value: fmt2(Double(s32(t[T.convNorm])) / 100) + " dB")
                }
                ForEach(m.irSlots) { s in
                    HStack {
                        RowLabel(title: "\(s.id): " + (s.valid ? s.name : "empty"),
                                 hint: s.valid ? "\(IrDesign.kindNames[s.kind]), \(s.taps) taps at \(s.fs) Hz" : nil)
                        Spacer()
                        if s.valid {
                            Button(m.irSelected == s.id ? "in use" : "use") { Task { await m.irSelect(s.id) } }
                                .buttonStyle(.bordered)
                                .disabled(m.irSelected == s.id)
                            Button(role: .destructive) { confirmDelete = s.id } label: { Image(systemName: "trash") }
                                .buttonStyle(.borderless)
                        }
                    }
                }
                Button(m.irSelected == nil ? "Convolution off" : "Switch it off") { Task { await m.irSelect(nil) } }
                    .disabled(!m.connected || m.irSelected == nil)
                if let p = m.irProgress {
                    ProgressView(value: p) { Text("Sending") }
                }
            } header: {
                Text("Convolution")
            } footer: {
                Text("Four slots in the DAC's flash. A room takes the place of the speakers simulation.")
            }
            Section {
                TextEditor(text: $text)
                    .font(.system(.footnote, design: .monospaced))
                    .frame(minHeight: 100)
                    .autocorrectionDisabled(true)
                    .textInputAutocapitalization(.never)
                Button("Choose a file…") { importingText = true }
                Picker("Phase", selection: $phase) {
                    Text("minimum").tag(IrDesign.Phase.minimum)
                    Text("linear").tag(IrDesign.Phase.linear)
                }
                .pickerStyle(.segmented)
                Button("Design") { _ = m.irDesign(text, phase: phase) }
                    .disabled(text.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty)
                if let h = m.irDesigned {
                    let fr = Eq.logf(20, 20000, 120)
                    let target = (try? IrDesign.parseResponse(text)).map { r in fr.map { ($0, Optional(r.db($0))) } } ?? []
                    LogPlot(xmin: 20, xmax: 20000, ymin: -24, ymax: 12, ystep: 6, plus: true,
                            series: [PlotSeries(points: target, color: pal.ink2, dashed: true),
                                     PlotSeries(points: fr.map { ($0, Optional(IrDesign.responseDb(h, at: $0))) }, color: pal.accent)])
                    PlotKey(items: [("as designed", pal.accent), ("target", pal.ink2)], note: m.irDesc)
                }
                Picker("Slot", selection: $slotA) { ForEach(0..<4, id: \.self) { Text("\($0)").tag($0) } }
                TextField("Name", text: $nameA)
                Button("Send and use it") {
                    Task {
                        if m.irDesign(text, phase: phase) { await m.irSendDesigned(slot: slotA, name: String(nameA.prefix(12))) }
                    }
                }
                .disabled(!m.connected || m.irProgress != nil || text.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty)
            } header: {
                Text("Headphone correction from AutoEQ")
            } footer: {
                Text("AutoEQ's ParametricEQ.txt, GraphicEQ.txt or its results CSV becomes a 48 kHz filter (any number of filters); the DAC resamples it for every rate. Minimum phase adds no delay; linear phase adds 16 ms.")
            }
            Section {
                Button("Choose a WAV…") { importingWav = true }
                if !wavInfo.isEmpty { Text(wavInfo).font(.caption).foregroundStyle(.secondary) }
                Toggle("Two channels are a symmetric room", isOn: $wavRoom)
                Picker("Slot", selection: $slotB) { ForEach(0..<4, id: \.self) { Text("\($0)").tag($0) } }
                TextField("Name", text: $nameB)
                Button("Send and use it") {
                    if let wav { Task { await m.irSendWav(wav, room: wavRoom, slot: slotB, name: String(nameB.prefix(12))) } }
                }
                .disabled(!m.connected || wav == nil || m.irProgress != nil)
            } header: {
                Text("Impulse response file")
            } footer: {
                Text("One or two channels: an EQ (left, right) or a symmetric room (ipsilateral, contralateral). Four: a room (LL, LR, RL, RR, the speaker first). It's cut to what the engine runs.")
            }
        }
        .navigationTitle("Effects")
        .dacToolbar()
        .task { await m.readIrSlots() }
        .onChange(of: m.irSelected) { _ in Task { await m.readIrSlots() } }
        .confirmationDialog("Delete slot \(confirmDelete ?? 0)?", isPresented: Binding(get: { confirmDelete != nil }, set: { if !$0 { confirmDelete = nil } }),
                            titleVisibility: .visible) {
            Button("Delete", role: .destructive) { if let s = confirmDelete { Task { await m.irDelete(s) } } }
        }
        .fileImporter(isPresented: $importingText, allowedContentTypes: [.plainText, .text, .commaSeparatedText]) { result in
            guard case let .success(url) = result else { return }
            let ok = url.startAccessingSecurityScopedResource()
            defer { if ok { url.stopAccessingSecurityScopedResource() } }
            if let s = (try? String(contentsOf: url, encoding: .utf8)) ?? (try? String(contentsOf: url, encoding: .isoLatin1)) {
                text = s
                _ = m.irDesign(s, phase: phase)
            }
        }
        .fileImporter(isPresented: $importingWav, allowedContentTypes: [.wav, .audio]) { result in
            guard case let .success(url) = result else { return }
            let ok = url.startAccessingSecurityScopedResource()
            defer { if ok { url.stopAccessingSecurityScopedResource() } }
            guard let d = try? Data(contentsOf: url) else { return }
            let bytes = [UInt8](d)
            do {
                let w = try IrDesign.readWav(bytes)
                wav = bytes
                wavInfo = "\(w.channels.count) channels, \(w.channels.first?.count ?? 0) samples at \(w.rate) Hz"
                nameB = String(url.deletingPathExtension().lastPathComponent.prefix(12))
            } catch {
                wav = nil
                wavInfo = ""
                m.say(error.localizedDescription, .warn)
            }
        }
    }
}

struct CallsView: View {
    @EnvironmentObject private var m: DacModel

    var body: some View {
        let aw = m.tel.flatMap { $0.t.count > T.aware ? $0[T.aware] : nil }
        let ns = m.tel?.tile0(T0.ns)
        Form {
            if !m.connected { NotConnectedSection() }
            Section {
                ToggleRow(title: "On during calls", value: m.value(.ns, ns.map { Int($0 & 1) }).map { $0 != 0 }) { m.set(.ns, $0 ? 1 : 0) }
                if let ns {
                    Readout(title: "Now", value: ns & 16 != 0 ? "not in this firmware build"
                        : (ns & 2 != 0 ? "cleaning the mic" : "not in use") + (ns & 8 != 0 ? " (gave up: too slow)" : ""))
                    Readout(title: "Load, speech", value: "\(ns >> 8 & 255) % of a frame, speech \(ns >> 16 & 255) %")
                }
            } header: {
                Text("Noise suppression")
            } footer: {
                Text("RNNoise cleans the headset mic while an app records it (a call), at 44.1 or 48 kHz. It replaces the noise gate and adds 30 ms.")
            }
            Section {
                ChoiceRow(title: "Awareness", options: opts(["off", "music down", "and the room"]),
                          value: m.value(.aware, aw.map { Int($0 & 3) })) { m.set(.aware, $0) }
                SliderRow(title: "Music down by", range: 6...30, format: { "\(Int($0)) dB" },
                          value: m.value(.duckDb, aw.map { Int($0 >> 8 & 255) })) { m.set(.duckDb, $0) }
                SliderRow(title: "Room level", range: -20...12, format: { "\(Int($0) > 0 ? "+" : "")\(Int($0)) dB" },
                          value: m.value(.talkDb, aw.map { Int($0 >> 16 & 255) - 64 })) { m.set(.talkDb, $0) }
                if let aw {
                    Readout(title: "Now", value: (aw >> 4 & 1 != 0 ? "you're talking" : "quiet") + (aw >> 5 & 1 != 0 ? ", music down" : ""))
                }
            } header: {
                Text("Conversation awareness")
            } footer: {
                Text("The music goes down while you talk into the headset mic; it learns how much music leaks into the mic, so the music doesn't set it off. With the room on you hear what the mic hears while it's down.")
            }
            Section {
                let st = aw.map { s8($0 >> 24) }
                ToggleRow(title: "Sidetone on calls", value: m.value(.sidetone, st).map { $0 != 0 }) { m.set(.sidetone, $0 ? -24 : 0) }
                SliderRow(title: "Level", range: -40...(-6), format: { "\(Int($0)) dB" },
                          value: m.value(.sidetone, st.map { $0 == 0 ? -24 : $0 })) { m.set(.sidetone, $0) }
                if let aw { Readout(title: "Call", value: aw >> 6 & 1 != 0 ? "an app records the mic" : "no") }
            } header: {
                Text("Sidetone")
            } footer: {
                Text("Your own voice in the headphones during calls, straight from the mic.")
            }
        }
        .navigationTitle("Calls")
        .dacToolbar()
    }
}

struct GamesView: View {
    @EnvironmentObject private var m: DacModel

    var body: some View {
        let g = m.tel?.tile0(T0.game)
        let beat = m.tel.flatMap { $0.t.count > T.beat ? $0[T.beat] : nil } ?? 0
        Form {
            if !m.connected { NotConnectedSection() }
            Section {
                ForEach([(1, "Snake"), (2, "Tetris"), (3, "Pong"), (4, "Rhythm"), (5, "Menu")], id: \.0) { item in
                    Button(item.1) { m.set(.game, item.0) }.disabled(!m.connected)
                }
                Button("Leave", role: .destructive) { m.set(.game, 0) }.disabled(!m.connected)
                SliderRow(title: "Sound level", range: -40...(-6), format: { "\(Int($0)) dBFS" },
                          value: m.remembered("sfx_db", -24)) { m.setRemembered(.sfxDb, "sfx_db", $0) }
            } header: {
                Text("Games")
            } footer: {
                Text("VOL+ and VOL− held together for 2 s opens the menu on the display. While a game is up the keys play it: VOL+ up, VOL− down, PREV left, NEXT right, PLAY the action. The music keeps playing.")
            }
            if let g {
                Section("Now") {
                    Readout(title: "Playing", value: Names.games[min(Int(g & 15), 5)]
                        + (g >> 4 & 1 != 0 ? (g >> 5 & 1 != 0 ? " (over, a new best!)" : " (over)") : ""))
                    Readout(title: "Score, best", value: "\(g >> 8 & 0xFFF), \(g >> 20)")
                    Readout(title: "Beat in the music", value: (beat & 0xFFFF) != 0
                        ? fmt1(Double(beat & 0xFFFF) / 10) + " BPM, \(beat >> 16 & 255) % sure" : "none (a metronome)")
                }
            }
        }
        .navigationTitle("Games")
        .dacToolbar()
    }
}
