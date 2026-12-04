// Shared controls: rows that read their value from the DAC (nil = not known yet) and send changes.
import Foundation
import SwiftUI
import UIKit

extension UIColor {
    convenience init(rgb: UInt32) {
        self.init(red: CGFloat((rgb >> 16) & 255) / 255, green: CGFloat((rgb >> 8) & 255) / 255,
                  blue: CGFloat(rgb & 255) / 255, alpha: 1)
    }
}

/// The control page's palette, light and dark.
struct Palette {
    let accent, left, right, grid, grid2, ink2, ok, warn, bad: Color

    init(_ scheme: ColorScheme) {
        let d = scheme == .dark
        func c(_ light: UInt32, _ dark: UInt32) -> Color { Color(uiColor: UIColor(rgb: d ? dark : light)) }
        accent = c(0xB4532A, 0xE07A4C)
        left = c(0x2A62B4, 0x6C9FF0)
        right = c(0xC0392B, 0xF07466)
        grid = c(0xE6E1D8, 0x2C2A27)
        grid2 = c(0xD2CCC1, 0x3D3A35)
        ink2 = c(0x5B5852, 0xA39E95)
        ok = c(0x2F7D4F, 0x5CBF86)
        warn = c(0xA86B00, 0xE0A73C)
        bad = c(0xB3261E, 0xEF6B5F)
    }

    static let accentDynamic = Color(uiColor: UIColor { tc in
        UIColor(rgb: tc.userInterfaceStyle == .dark ? 0xE07A4C : 0xB4532A)
    })
}

struct Opt: Identifiable, Hashable {
    let id: Int
    let label: String
}

func opts(_ names: [String], from first: Int = 0) -> [Opt] {
    names.enumerated().map { Opt(id: first + $0.offset, label: $0.element) }
}

struct RowLabel: View {
    let title: String
    var hint: String?
    var body: some View {
        VStack(alignment: .leading, spacing: 2) {
            Text(title)
            if let hint {
                Text(hint).font(.caption).foregroundStyle(.secondary)
            }
        }
    }
}

struct ToggleRow: View {
    let title: String
    var hint: String? = nil
    let value: Bool?
    let set: (Bool) -> Void

    var body: some View {
        Toggle(isOn: Binding(get: { value ?? false }, set: { set($0) })) {
            RowLabel(title: title, hint: hint)
        }
        .disabled(value == nil)
    }
}

/// Segments for up to four choices, a menu for more.
struct ChoiceRow: View {
    let title: String
    var hint: String? = nil
    let options: [Opt]
    let value: Int?
    let set: (Int) -> Void

    private var binding: Binding<Int> {
        Binding(get: { value ?? Int.min }, set: { set($0) })
    }

    var body: some View {
        if options.count <= 4 {
            VStack(alignment: .leading, spacing: 6) {
                RowLabel(title: title, hint: hint)
                Picker(title, selection: binding) {
                    ForEach(options) { o in Text(o.label).tag(o.id) }
                }
                .pickerStyle(.segmented)
                .labelsHidden()
                .disabled(value == nil)
            }
            .padding(.vertical, 2)
        } else {
            Picker(selection: binding) {
                if !options.contains(where: { $0.id == (value ?? Int.min) }) { Text("—").tag(value ?? Int.min) }
                ForEach(options) { o in Text(o.label).tag(o.id) }
            } label: {
                RowLabel(title: title, hint: hint)
            }
            .pickerStyle(.menu)
            .disabled(value == nil)
        }
    }
}

/// A slider that sends when let go.
struct SliderRow: View {
    let title: String
    var hint: String? = nil
    let range: ClosedRange<Double>
    var step: Double = 1
    let format: (Double) -> String
    let value: Int?
    let set: (Int) -> Void

    @State private var local = 0.0
    @State private var editing = false

    var body: some View {
        VStack(alignment: .leading, spacing: 4) {
            HStack(alignment: .firstTextBaseline) {
                RowLabel(title: title, hint: hint)
                Spacer()
                Text(shown).font(.system(.subheadline, design: .monospaced)).foregroundStyle(.secondary)
            }
            Slider(value: Binding(get: { editing ? local : Double(value ?? Int(range.lowerBound)) },
                                  set: { local = $0; editing = true }),
                   in: range, step: step,
                   onEditingChanged: { e in
                       if e {
                           if !editing { local = Double(value ?? Int(range.lowerBound)) }
                           editing = true
                       } else {
                           editing = false
                           set(Int(local.rounded()))
                       }
                   })
            .disabled(value == nil)
        }
        .padding(.vertical, 2)
    }

    private var shown: String {
        if editing { return format(local) }
        guard let value else { return "—" }
        return format(Double(value))
    }
}

/// A slider for a value kept in the app (not sent on its own).
struct LocalSliderRow: View {
    let title: String
    var hint: String? = nil
    let range: ClosedRange<Double>
    var step: Double = 1
    let format: (Double) -> String
    @Binding var value: Double

    var body: some View {
        VStack(alignment: .leading, spacing: 4) {
            HStack(alignment: .firstTextBaseline) {
                RowLabel(title: title, hint: hint)
                Spacer()
                Text(format(value)).font(.system(.subheadline, design: .monospaced)).foregroundStyle(.secondary)
            }
            Slider(value: $value, in: range, step: step)
        }
        .padding(.vertical, 2)
    }
}

func parseNumber(_ s: String) -> Double? {
    Double(s.trimmingCharacters(in: .whitespaces).replacingOccurrences(of: "−", with: "-")
        .replacingOccurrences(of: ",", with: "."))
}

/// A whole number typed in, sent on return or when the field loses focus.
struct NumberRow: View {
    let title: String
    var hint: String? = nil
    let range: ClosedRange<Int>
    let value: Int?
    let set: (Int) -> Void

    @State private var text = ""
    @FocusState private var focused: Bool

    var body: some View {
        HStack {
            RowLabel(title: title, hint: hint)
            Spacer()
            TextField("—", text: $text)
                .keyboardType(.numbersAndPunctuation)
                .multilineTextAlignment(.trailing)
                .font(.system(.body, design: .monospaced))
                .frame(width: 96)
                .focused($focused)
                .submitLabel(.done)
                .onSubmit { focused = false }
                .disabled(value == nil)
        }
        .onAppear { text = value.map(String.init) ?? "" }
        .onChange(of: value) { v in
            if !focused { text = v.map(String.init) ?? "" }
        }
        .onChange(of: focused) { f in
            if !f { commit() }
        }
    }

    private func commit() {
        guard let d = parseNumber(text) else {
            text = value.map(String.init) ?? ""
            return
        }
        let v = min(max(Int(d.rounded()), range.lowerBound), range.upperBound)
        text = String(v)
        if v != value { set(v) }
    }
}

/// A decimal field bound to a value kept in the app.
struct DecimalField: View {
    let placeholder: String
    @Binding var value: Double
    var digits = 1
    var range: ClosedRange<Double> = -1e9...1e9

    @State private var text = ""
    @FocusState private var focused: Bool

    var body: some View {
        TextField(placeholder, text: $text)
            .keyboardType(.numbersAndPunctuation)
            .multilineTextAlignment(.trailing)
            .font(.system(.body, design: .monospaced))
            .focused($focused)
            .submitLabel(.done)
            .onSubmit { focused = false }
            .onAppear { text = show(value) }
            .onChange(of: value) { v in if !focused { text = show(v) } }
            .onChange(of: focused) { f in
                if !f {
                    if let d = parseNumber(text) { value = min(max(d, range.lowerBound), range.upperBound) }
                    text = show(value)
                }
            }
    }

    private func show(_ v: Double) -> String { String(format: "%.\(digits)f", v) }
}

struct Readout: View {
    let title: String
    let value: String
    var body: some View {
        HStack(alignment: .firstTextBaseline) {
            Text(title)
            Spacer(minLength: 12)
            Text(value)
                .font(.system(.subheadline, design: .monospaced))
                .foregroundStyle(.secondary)
                .multilineTextAlignment(.trailing)
        }
    }
}

/// Lays its children out in rows, wrapping (status chips).
struct FlowLayout: Layout {
    var spacing: CGFloat = 6

    func sizeThatFits(proposal: ProposedViewSize, subviews: Subviews, cache: inout ()) -> CGSize {
        let maxW = proposal.width ?? .infinity
        var x: CGFloat = 0, y: CGFloat = 0, rowH: CGFloat = 0, w: CGFloat = 0
        for s in subviews {
            let sz = s.sizeThatFits(.unspecified)
            if x > 0 && x + sz.width > maxW {
                x = 0
                y += rowH + spacing
                rowH = 0
            }
            x += sz.width + spacing
            rowH = max(rowH, sz.height)
            w = max(w, x - spacing)
        }
        return CGSize(width: proposal.width ?? w, height: y + rowH)
    }

    func placeSubviews(in bounds: CGRect, proposal: ProposedViewSize, subviews: Subviews, cache: inout ()) {
        var x = bounds.minX, y = bounds.minY, rowH: CGFloat = 0
        for s in subviews {
            let sz = s.sizeThatFits(.unspecified)
            if x > bounds.minX && x + sz.width > bounds.maxX {
                x = bounds.minX
                y += rowH + spacing
                rowH = 0
            }
            s.place(at: CGPoint(x: x, y: y), proposal: ProposedViewSize(sz))
            x += sz.width + spacing
            rowH = max(rowH, sz.height)
        }
    }
}

struct Chip: View {
    let text: String
    var hot = false
    @Environment(\.colorScheme) private var scheme
    var body: some View {
        let p = Palette(scheme)
        Text(text)
            .font(.caption)
            .padding(.horizontal, 8)
            .padding(.vertical, 3)
            .background(Capsule().fill(hot ? p.accent : Color(uiColor: .tertiarySystemFill)))
            .foregroundStyle(hot ? Color.white : Color.secondary)
    }
}

/// The connection dot in the navigation bar.
struct LiveBadge: View {
    @EnvironmentObject private var model: DacModel
    @Environment(\.colorScheme) private var scheme
    var body: some View {
        HStack(spacing: 5) {
            Circle().fill(model.live ? Palette(scheme).ok : Color.gray.opacity(0.5)).frame(width: 8, height: 8)
            Text(model.live ? "live" : (model.searching ? "looking…" : "offline"))
                .font(.caption).foregroundStyle(.secondary)
        }
    }
}

extension View {
    func dacToolbar() -> some View {
        toolbar {
            ToolbarItem(placement: .navigationBarTrailing) { LiveBadge() }
        }
    }
}
