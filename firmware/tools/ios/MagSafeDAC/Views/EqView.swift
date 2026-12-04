import Foundation
import SwiftUI
import UniformTypeIdentifiers

private func bandSummary(_ b: Band) -> String {
    switch b.type {
    case .off: return "off"
    case .lowPass, .highPass: return "\(b.type.name) \(Int(b.freq.rounded())) Hz, Q \(fmt2(b.q))"
    default:
        return "\(b.type.name) \(Int(b.freq.rounded())) Hz \(b.gain > 0 ? "+" : "")\(fmt1(b.gain)) dB, Q \(fmt2(b.q))"
    }
}

struct EqView: View {
    @EnvironmentObject private var m: DacModel
    @Environment(\.colorScheme) private var scheme
    @State private var autoEqText = ""
    @State private var importing = false
    @State private var confirmClear = false

    var body: some View {
        let pal = Palette(scheme)
        Form {
            if !m.connected { NotConnectedSection() }
            Section("EQ") {
                ChoiceRow(title: "Active EQ", options: opts(Names.eqs), value: m.value(.eq, m.prof?.eq)) { m.set(.eq, $0) }
                LogPlot(xmin: 20, xmax: 20000, ymin: -18, ymax: 12, ystep: 6, plus: true, series: curves(pal))
                PlotKey(items: [("custom bands + pre-amp", pal.accent), ("selected preset", pal.ink2)])
            }
            Section {
                ForEach(m.bands.indices, id: \.self) { i in
                    NavigationLink {
                        BandEditor(index: i)
                    } label: {
                        HStack {
                            Text("\(i + 1)").font(.system(.body, design: .monospaced)).foregroundStyle(.secondary).frame(width: 24, alignment: .leading)
                            Text(bandSummary(m.bands[i])).foregroundStyle(m.bands[i].type == .off ? Color.secondary : Color.primary)
                        }
                    }
                }
                HStack {
                    RowLabel(title: "Pre-amp", hint: "at or below minus the largest boost")
                    Spacer()
                    DecimalField(placeholder: "0.0", value: $m.preamp, digits: 1, range: -30...0).frame(width: 80)
                    Text("dB").foregroundStyle(.secondary)
                }
            } header: {
                Text("Custom bands (up to ten)")
            }
            Section {
                Button("Send to the DAC and use it") { Task { await m.sendEq() } }
                    .disabled(!m.connected)
                Button("Read from the DAC") { Task { await m.readEq() } }
                    .disabled(!m.connected)
                Button("Clear the table", role: .destructive) { confirmClear = true }
            }
            Section {
                TextEditor(text: $autoEqText)
                    .font(.system(.footnote, design: .monospaced))
                    .frame(minHeight: 110)
                    .autocorrectionDisabled(true)
                    .textInputAutocapitalization(.never)
                Button("Choose a file…") { importing = true }
                Button("Put into the table") { m.importAutoEq(autoEqText) }
                    .disabled(autoEqText.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty)
            } header: {
                Text("AutoEQ import")
            } footer: {
                Text("Paste a ParametricEQ.txt from AutoEQ, or choose the file. Up to ten filters are kept, the largest first.")
            }
        }
        .navigationTitle("EQ")
        .dacToolbar()
        .confirmationDialog("Clear all ten bands and the pre-amp?", isPresented: $confirmClear, titleVisibility: .visible) {
            Button("Clear", role: .destructive) { m.clearEq() }
        }
        .fileImporter(isPresented: $importing, allowedContentTypes: [.plainText, .text]) { result in
            guard case let .success(url) = result else { return }
            let ok = url.startAccessingSecurityScopedResource()
            defer { if ok { url.stopAccessingSecurityScopedResource() } }
            if let s = (try? String(contentsOf: url, encoding: .utf8)) ?? (try? String(contentsOf: url, encoding: .isoLatin1)) {
                autoEqText = s
            }
        }
    }

    private func curves(_ pal: Palette) -> [PlotSeries] {
        let fs = m.fs > 0 ? m.fs : 48000
        let fr = Eq.logf(20, 20000, 160)
        var s = [PlotSeries(points: fr.map { ($0, Eq.curve(m.bands, preamp: m.preamp, fs: fs, at: $0)) }, color: pal.accent)]
        if let p = m.prof, p.eq > 0, p.eq < Eq.presets.count {
            let ps = Eq.presets[p.eq]
            s.append(PlotSeries(points: fr.map { ($0, Eq.curve(ps.bands, preamp: ps.preamp, fs: fs, at: $0)) },
                                color: pal.ink2, dashed: true))
        }
        return s
    }
}

struct BandEditor: View {
    let index: Int
    @EnvironmentObject private var m: DacModel
    @Environment(\.colorScheme) private var scheme

    var body: some View {
        let pal = Palette(scheme)
        let b = m.bands[index]
        Form {
            Section {
                Picker("Type", selection: $m.bands[index].type) {
                    ForEach(BandType.allCases, id: \.self) { t in Text(t.name).tag(t) }
                }
                HStack {
                    Text("Frequency")
                    Spacer()
                    DecimalField(placeholder: "1000", value: $m.bands[index].freq, digits: 0, range: 10...24000).frame(width: 100)
                    Text("Hz").foregroundStyle(.secondary)
                }
                if b.type != .lowPass && b.type != .highPass {
                    HStack {
                        Text("Gain")
                        Spacer()
                        DecimalField(placeholder: "0.0", value: $m.bands[index].gain, digits: 1, range: -24...12).frame(width: 100)
                        Text("dB").foregroundStyle(.secondary)
                    }
                }
                HStack {
                    Text("Q")
                    Spacer()
                    DecimalField(placeholder: "1.00", value: $m.bands[index].q, digits: 2, range: 0.1...12).frame(width: 100)
                }
            } footer: {
                Text("Changes here stay in the app until you send the table to the DAC.")
            }
            Section("This band") {
                let fr = Eq.logf(20, 20000, 160)
                LogPlot(xmin: 20, xmax: 20000, ymin: -18, ymax: 12, ystep: 6, plus: true,
                        series: [PlotSeries(points: fr.map { ($0, Eq.bandDb(b.type, b.freq, b.gain, b.q, fs: 48000, at: $0)) },
                                            color: pal.accent)])
            }
        }
        .navigationTitle("Band \(index + 1)")
    }
}
