// EQ curves (the RBJ cookbook magnitude, as dsp_design.c dsp_band_db()), the presets, AutoEQ import.
import Foundation

enum BandType: Int, CaseIterable, Codable {
    case off = 0, peak = 1, lowShelf = 2, highShelf = 3, lowPass = 4, highPass = 5
    var name: String { ["off", "peak", "low shelf", "high shelf", "low-pass", "high-pass"][rawValue] }
}

struct Band: Equatable, Codable {
    var type: BandType = .off
    var freq: Double = 1000
    var gain: Double = 0
    var q: Double = 1

    static let empty = Band()

    /// The 8 bytes of a DC_SET_BAND request.
    func request(index: Int) -> [UInt8] {
        let f = UInt16(clamping: Int((freq).rounded()))
        let g = Int16(clamping: Int((gain * 10).rounded()))
        let qq = UInt16(clamping: Int((q * 1000).rounded()))
        let gb = UInt16(bitPattern: g)
        return [UInt8(index & 255), UInt8(type.rawValue), UInt8(f & 255), UInt8(f >> 8),
                UInt8(gb & 255), UInt8(gb >> 8), UInt8(qq & 255), UInt8(qq >> 8)]
    }
}

struct Preset {
    let name: String
    let preamp: Double
    let bands: [Band]
}

enum Eq {
    static let presets: [Preset] = [
        Preset(name: "Flat", preamp: 0, bands: []),
        Preset(name: "Warm", preamp: -3, bands: [Band(type: .lowShelf, freq: 120, gain: 3, q: 0.707),
                                                 Band(type: .highShelf, freq: 7000, gain: -2, q: 0.707)]),
        Preset(name: "Bass", preamp: -6, bands: [Band(type: .lowShelf, freq: 90, gain: 6, q: 0.707),
                                                 Band(type: .peak, freq: 300, gain: -1.5, q: 1)]),
        Preset(name: "Vocal", preamp: -2, bands: [Band(type: .peak, freq: 2200, gain: 2, q: 1),
                                                  Band(type: .lowShelf, freq: 150, gain: -2, q: 0.707)]),
        Preset(name: "Smooth", preamp: 0, bands: [Band(type: .peak, freq: 6500, gain: -3, q: 2),
                                                  Band(type: .highShelf, freq: 10000, gain: -1.5, q: 0.707)]),
    ]
    static let maxBands = 10

    static let persHz: [Double] = [250, 500, 1000, 2000, 3000, 4000, 6000, 8000]
    static let persQ: [Double] = [1, 1, 1, 1.2, 1.8, 1.8, 1.8, 1.4]

    /// Magnitude in dB of one band at frequency f.
    static func bandDb(_ type: BandType, _ f0In: Double, _ gainIn: Double, _ qIn: Double, fs: Double, at f: Double) -> Double {
        if type == .off { return 0 }
        let f0 = min(max(f0In, 10), 0.45 * fs)
        let qv = min(max(qIn, 0.1), 12)
        let gain = min(max(gainIn, -24), 12)
        let w0 = 2 * Double.pi * f0 / fs, cw = cos(w0), al = sin(w0) / (2 * qv), A = pow(10, gain / 40)
        let sa = 2 * A.squareRoot() * al
        var b0 = 0.0, b1 = 0.0, b2 = 0.0, a0 = 1.0, a1 = 0.0, a2 = 0.0
        switch type {
        case .peak:
            b0 = 1 + al * A; b1 = -2 * cw; b2 = 1 - al * A; a0 = 1 + al / A; a1 = -2 * cw; a2 = 1 - al / A
        case .lowShelf:
            b0 = A * ((A + 1) - (A - 1) * cw + sa); b1 = 2 * A * ((A - 1) - (A + 1) * cw)
            b2 = A * ((A + 1) - (A - 1) * cw - sa); a0 = (A + 1) + (A - 1) * cw + sa
            a1 = -2 * ((A - 1) + (A + 1) * cw); a2 = (A + 1) + (A - 1) * cw - sa
        case .highShelf:
            b0 = A * ((A + 1) + (A - 1) * cw + sa); b1 = -2 * A * ((A - 1) + (A + 1) * cw)
            b2 = A * ((A + 1) + (A - 1) * cw - sa); a0 = (A + 1) - (A - 1) * cw + sa
            a1 = 2 * ((A - 1) - (A + 1) * cw); a2 = (A + 1) - (A - 1) * cw - sa
        case .lowPass:
            b0 = (1 - cw) / 2; b1 = 1 - cw; b2 = b0; a0 = 1 + al; a1 = -2 * cw; a2 = 1 - al
        case .highPass:
            b0 = (1 + cw) / 2; b1 = -(1 + cw); b2 = b0; a0 = 1 + al; a1 = -2 * cw; a2 = 1 - al
        case .off:
            return 0
        }
        let w = 2 * Double.pi * f / fs, c1 = cos(w), s1 = -sin(w), c2 = cos(2 * w), s2 = -sin(2 * w)
        let nr = b0 + b1 * c1 + b2 * c2, ni = b1 * s1 + b2 * s2, dr = a0 + a1 * c1 + a2 * c2, di = a1 * s1 + a2 * s2
        return 10 * log10((nr * nr + ni * ni) / (dr * dr + di * di))
    }

    static func curve(_ bands: [Band], preamp: Double, fs: Double, at f: Double) -> Double {
        bands.reduce(preamp) { $0 + bandDb($1.type, $1.freq, $1.gain, $1.q, fs: fs, at: f) }
    }

    /// n frequencies from a to b, evenly spaced on a log scale.
    static func logf(_ a: Double, _ b: Double, _ n: Int) -> [Double] {
        (0..<n).map { a * pow(b / a, Double($0) / Double(n - 1)) }
    }

    /// AutoEQ's ParametricEQ.txt: the preamp and up to ten filters, the largest first.
    static func parseAutoEq(_ text: String) -> (preamp: Double, bands: [Band]) {
        let map: [String: BandType] = ["PK": .peak, "PEQ": .peak, "LSC": .lowShelf, "LS": .lowShelf,
                                       "HSC": .highShelf, "HS": .highShelf, "LP": .lowPass, "LPQ": .lowPass,
                                       "HP": .highPass, "HPQ": .highPass]
        var pre = 0.0
        var out: [Band] = []
        for rawLine in text.components(separatedBy: .newlines) {
            let line = rawLine.trimmingCharacters(in: .whitespaces)
            let tok = line.split(whereSeparator: { $0 == " " || $0 == "\t" }).map(String.init)
            guard !tok.isEmpty else { continue }
            if tok[0].lowercased().hasPrefix("preamp") {
                if let v = tok.dropFirst().lazy.compactMap({ Double($0) }).first { pre = v }
                continue
            }
            guard tok[0].lowercased() == "filter", let on = tok.firstIndex(where: { $0.uppercased() == "ON" }),
                  on + 1 < tok.count, let type = map[tok[on + 1].uppercased()] else { continue }
            func value(after key: String) -> Double? {
                guard let i = tok.firstIndex(where: { $0.lowercased() == key }), i + 1 < tok.count else { return nil }
                return Double(tok[i + 1])
            }
            guard let fc = value(after: "fc") else { continue }
            out.append(Band(type: type, freq: fc, gain: value(after: "gain") ?? 0, q: value(after: "q") ?? 0.707))
        }
        out.sort { abs($0.gain) > abs($1.gain) }
        return (pre, Array(out.prefix(maxBands)))
    }
}
