// Impulse responses for the DAC's convolution engine (firmware 3.4): headphone correction from
// AutoEQ data, and WAV files. Step for step as firmware/tools/ir_design.py and the control page's
// IRD; the core tests check the three agree. Plain Swift (no Apple frameworks).
import Foundation

enum IrDesign {
    static let fs = 48000.0
    static let nfft = 16384
    static let minTaps = 2048, minFade = 256, linTaps = 1535
    static let dbMin = -30.0, dbMax = 20.0
    static let paths: [Int: Int] = [1: 2, 2: 2, 3: 4]
    static let caps: [Int: Int] = [1: 3072, 2: 3072, 3: 2048]
    static let maxTaps = 16384, maxSamples = 32768
    static let kindNames = ["none", "EQ", "symmetric room", "room"]

    enum Phase: String, CaseIterable { case minimum = "min", linear }

    struct Response {
        let db: (Double) -> Double
        let desc: String
    }

    struct Quantised {
        let samples: [Int16]        // tap-major: tap 0 of every path, then tap 1 ...
        let gain: Int               // 0.01 dB: the true IR is samples / 32768 * 10^(gain / 2000)
    }

    // ------------------------------------------------------------------ FFT

    /// In-place radix-2 complex FFT (sign -1 forward, +1 inverse, unscaled).
    static func fft(_ re: inout [Double], _ im: inout [Double], inverse: Bool) {
        let n = re.count
        var j = 0
        for i in 1..<n {
            var bit = n >> 1
            while j & bit != 0 { j ^= bit; bit >>= 1 }
            j ^= bit
            if i < j { re.swapAt(i, j); im.swapAt(i, j) }
        }
        var len = 2
        while len <= n {
            let a = (inverse ? 2.0 : -2.0) * Double.pi / Double(len), wr = cos(a), wi = sin(a)
            var i = 0
            while i < n {
                var cr = 1.0, ci = 0.0
                for k in 0..<(len / 2) {
                    let p = i + k, q = i + k + len / 2
                    let vr = re[q] * cr - im[q] * ci, vi = re[q] * ci + im[q] * cr
                    let ur = re[p], ui = im[p]
                    re[p] = ur + vr; im[p] = ui + vi; re[q] = ur - vr; im[q] = ui - vi
                    let t = cr * wr - ci * wi
                    ci = cr * wi + ci * wr
                    cr = t
                }
                i += len
            }
            len <<= 1
        }
    }

    /// numpy's irfft: bins 0 ... N/2 (the imaginary parts of 0 and N/2 ignored) to N real samples.
    static func irfft(_ br: [Double], _ bi: [Double]) -> [Double] {
        var re = [Double](repeating: 0, count: nfft), im = [Double](repeating: 0, count: nfft)
        for k in 0...(nfft / 2) {
            re[k] = br[k]
            im[k] = (k == 0 || k == nfft / 2) ? 0 : bi[k]
        }
        for k in 1..<(nfft / 2) {
            re[nfft - k] = re[k]
            im[nfft - k] = -im[k]
        }
        fft(&re, &im, inverse: true)
        return re.map { $0 / Double(nfft) }
    }

    static func rfft(_ x: [Double]) -> (re: [Double], im: [Double]) {
        var re = x, im = [Double](repeating: 0, count: nfft)
        fft(&re, &im, inverse: false)
        return (Array(re[0...(nfft / 2)]), Array(im[0...(nfft / 2)]))
    }

    // ------------------------------------------------------------------ AutoEQ

    static func interp(_ input: [(Double, Double)]) -> (Double) -> Double {
        let pts = input.filter { $0.0 > 0 }.sorted { $0.0 < $1.0 }
        let lf = pts.map { log10($0.0) }
        return { x in
            if x <= pts[0].0 { return pts[0].1 }
            if x >= pts[pts.count - 1].0 { return pts[pts.count - 1].1 }
            let lx = log10(x)
            var lo = 0, hi = pts.count - 1
            while hi - lo > 1 {
                let mid = (lo + hi) / 2
                if lf[mid] <= lx { lo = mid } else { hi = mid }
            }
            let t = (lx - lf[lo]) / (lf[hi] - lf[lo])
            return pts[lo].1 + t * (pts[hi].1 - pts[lo].1)
        }
    }

    enum Problem: Error, LocalizedError {
        case noData, wav(String)
        var errorDescription: String? {
            switch self {
            case .noData: return "No AutoEQ data found (ParametricEQ.txt, GraphicEQ.txt or a CSV)."
            case let .wav(s): return s
            }
        }
    }

    private static let bandMap: [String: BandType] = ["PK": .peak, "PEQ": .peak, "LSC": .lowShelf, "LS": .lowShelf,
                                                      "HSC": .highShelf, "HS": .highShelf, "LP": .lowPass, "LPQ": .lowPass,
                                                      "HP": .highPass, "HPQ": .highPass]

    static func parseResponse(_ text: String) throws -> Response {
        let lines = text.components(separatedBy: .newlines)
        if let g = lines.first(where: { $0.contains("GraphicEQ:") }) {
            let body = g.components(separatedBy: "GraphicEQ:")[1]
            var pts: [(Double, Double)] = []
            for item in body.split(separator: ";") {
                let v = item.split(whereSeparator: { $0 == " " || $0 == "\t" })
                if v.count >= 2, let f = Double(v[0]), let d = Double(v[1]) { pts.append((f, d)) }
            }
            guard pts.count >= 1 else { throw Problem.noData }
            return Response(db: interp(pts), desc: "graphic EQ, \(pts.count) points")
        }
        /* "Filter", spaces, digits, spaces, then ":" (as the Python's ^\s*Filter\s*\d*\s*:) */
        let isFilter: (String) -> Bool = { l in
            let t = Array(l.trimmingCharacters(in: .whitespaces).lowercased())
            guard t.count > 6, String(t[0..<6]) == "filter" else { return false }
            var i = 6
            while i < t.count, t[i] == " " || t[i] == "\t" { i += 1 }
            while i < t.count, t[i].isNumber { i += 1 }
            while i < t.count, t[i] == " " || t[i] == "\t" { i += 1 }
            return i < t.count && t[i] == ":"
        }
        if lines.contains(where: isFilter) {
            var pre = 0.0
            var bands: [Band] = []
            for raw in lines {
                let t = raw.split(whereSeparator: { $0 == " " || $0 == "\t" }).map(String.init)
                guard let first = t.first else { continue }
                if first.lowercased().hasPrefix("preamp") {
                    if let v = t.dropFirst().lazy.compactMap({ Double($0) }).first { pre = v }
                    continue
                }
                let up = t.map { $0.uppercased() }, low = t.map { $0.lowercased() }
                guard first.lowercased().hasPrefix("filter"), let on = up.firstIndex(of: "ON"), on + 1 < t.count,
                      let type = bandMap[up[on + 1]] else { continue }
                func val(_ k: String) -> Double? {
                    guard let i = low.firstIndex(of: k), i + 1 < t.count else { return nil }
                    return Double(t[i + 1])
                }
                guard let fc = val("fc") else { continue }
                bands.append(Band(type: type, freq: fc, gain: val("gain") ?? 0, q: val("q") ?? 0.707))
            }
            let b = bands
            return Response(db: { f in b.reduce(pre) { $0 + Eq.bandDb($1.type, $1.freq, $1.gain, $1.q, fs: fs, at: f) } },
                            desc: "parametric EQ, \(b.count) filters, preamp \(String(format: "%.1f", pre)) dB")
        }
        let rows = lines.map { $0.trimmingCharacters(in: .whitespaces) }.filter { !$0.isEmpty }
        var col = 1, start = 0
        if let h = rows.first, let c = h.first, c.isLetter {
            let head = h.split(separator: ",", omittingEmptySubsequences: false).map { $0.trimmingCharacters(in: .whitespaces).lowercased() }
            col = head.firstIndex(of: "equalization") ?? 1
            start = 1
        }
        var pts: [(Double, Double)] = []
        for l in rows.dropFirst(start) {
            let v = l.replacingOccurrences(of: ";", with: ",").replacingOccurrences(of: "\t", with: ",")
                .split(separator: ",", omittingEmptySubsequences: false)
            if v.count > col, let a = Double(v[0].trimmingCharacters(in: .whitespaces)),
               let b = Double(v[col].trimmingCharacters(in: .whitespaces)) { pts.append((a, b)) }
        }
        guard pts.count >= 2 else { throw Problem.noData }
        return Response(db: interp(pts), desc: "response, \(pts.count) points")
    }

    // ------------------------------------------------------------------ the filter

    static func design(_ r: Response, phase: Phase) -> [Double] {
        let nb = nfft / 2 + 1
        let db = (0..<nb).map { min(max(r.db(Double($0) * fs / Double(nfft)), dbMin), dbMax) }
        let zero = [Double](repeating: 0, count: nb)
        if phase == .linear {
            let h0 = irfft(db.map { pow(10, $0 / 20) }, zero), half = (linTaps - 1) / 2
            var h = [Double](repeating: 0, count: linTaps)
            for n in 0..<linTaps {
                let k = ((n - half) % nfft + nfft) % nfft
                let x = 2 * Double.pi * Double(n + 1) / Double(linTaps + 1)
                h[n] = h0[k] * (0.5 - 0.5 * cos(x))
            }
            return h
        }
        let c = irfft(db.map { $0 * log(10) / 20 }, zero)        // real cepstrum of the magnitude
        var fold = [Double](repeating: 0, count: nfft)
        fold[0] = c[0]
        for n in 1..<(nfft / 2) { fold[n] = 2 * c[n] }
        fold[nfft / 2] = c[nfft / 2]
        let F = rfft(fold)
        var er = [Double](repeating: 0, count: nb), ei = er
        for k in 0..<nb {
            let a = exp(F.re[k])
            er[k] = a * cos(F.im[k])
            ei[k] = a * sin(F.im[k])
        }
        var h = Array(irfft(er, ei)[0..<minTaps])
        for i in 0..<minFade {
            h[minTaps - minFade + i] *= 0.5 + 0.5 * cos(Double.pi * (Double(i) + 0.5) / Double(minFade))
        }
        return h
    }

    /// The response of n taps at f, dB (for the plot).
    static func responseDb(_ h: [Double], at f: Double) -> Double {
        let w = 2 * Double.pi * f / fs
        var a = 0.0, b = 0.0
        for (n, x) in h.enumerated() {
            a += x * cos(w * Double(n))
            b -= x * sin(w * Double(n))
        }
        return 10 * log10(a * a + b * b + 1e-20)
    }

    /// Python's round(): halves to even.
    static func pyRound(_ x: Double) -> Double { x.rounded(.toNearestOrEven) }

    static func quantise(_ p: [[Double]]) -> Quantised {
        var peak = 0.0
        for path in p { for x in path { peak = max(peak, abs(x)) } }
        let gain = Int(ceil(2000 * log10(peak > 0 ? peak : 1)))
        let scale = 32768 / pow(10, Double(gain) / 2000)
        var out: [Int16] = []
        out.reserveCapacity(p[0].count * p.count)
        for n in 0..<p[0].count {
            for path in p { out.append(Int16(max(-32768, min(32767, pyRound(path[n] * scale))))) }
        }
        return Quantised(samples: out, gain: gain)
    }

    static func usableTaps(kind: Int, fs: Int, n: Int) -> Int {
        let need = Int(ceil(Double(caps[kind] ?? 3072) * Double(fs) / 44100)) + 64
        return max(1, min(n, need, maxTaps, maxSamples / (paths[kind] ?? 2)))
    }

    // ------------------------------------------------------------------ WAV

    static func readWav(_ d: [UInt8]) throws -> (rate: Int, channels: [[Double]]) {
        func u16(_ o: Int) -> Int { Int(d[o]) | Int(d[o + 1]) << 8 }
        func u32(_ o: Int) -> Int { u16(o) | u16(o + 2) << 16 }
        func tag(_ o: Int) -> String { String(bytes: d[o..<(o + 4)], encoding: .ascii) ?? "" }
        guard d.count >= 12, tag(0) == "RIFF", tag(8) == "WAVE" else { throw Problem.wav("Not a WAV file.") }
        var pos = 12
        var code = 0, ch = 0, rate = 0, bits = 0, dataOff = -1, dataSize = 0
        while pos + 8 <= d.count {
            let id = tag(pos), size = u32(pos + 4)
            if id == "fmt " {
                code = u16(pos + 8); ch = u16(pos + 10); rate = u32(pos + 12); bits = u16(pos + 22)
                if code == 0xFFFE && size >= 26 { code = u16(pos + 32) }
            } else if id == "data" {
                dataOff = pos + 8
                dataSize = min(size, d.count - pos - 8)
            }
            pos += 8 + size + (size & 1)
        }
        guard ch > 0, dataOff >= 0 else { throw Problem.wav("A WAV without fmt or data.") }
        guard code == 1 || code == 3 else { throw Problem.wav("WAV format \(code): PCM or float only.") }
        let bps = bits / 8
        guard [2, 3, 4, 8].contains(bps), !(code == 1 && bps == 8) else { throw Problem.wav("\(bits)-bit samples.") }
        let n = dataSize / (bps * ch)
        var chans = [[Double]](repeating: [Double](repeating: 0, count: n), count: ch)
        for i in 0..<n {
            for c in 0..<ch {
                let o = dataOff + (i * ch + c) * bps
                var x = 0.0
                if code == 3 {
                    if bps == 4 { x = Double(Float(bitPattern: UInt32(u32(o)))) }
                    else { x = Double(bitPattern: UInt64(u32(o)) | UInt64(u32(o + 4)) << 32) }
                } else if bps == 2 {
                    x = Double(Int16(truncatingIfNeeded: u16(o))) / 32768
                } else if bps == 3 {
                    var u = Int(d[o]) | Int(d[o + 1]) << 8 | Int(d[o + 2]) << 16
                    if u & 0x80_0000 != 0 { u -= 0x100_0000 }
                    x = Double(u) / 8_388_608
                } else {
                    x = Double(Int32(truncatingIfNeeded: u32(o))) / 2_147_483_648
                }
                chans[c][i] = x
            }
        }
        return (rate, chans)
    }

    // ------------------------------------------------------------------ the upload

    /// The 24 bytes of DIR_BEGIN.
    static func header(kind: Int, taps: Int, gain: Int, fs: Int, name: String) -> [UInt8] {
        var b = [UInt8](repeating: 0, count: 24)
        b[0] = UInt8(kind)
        b[1] = UInt8(paths[kind] ?? 2)
        b[4] = UInt8(taps & 255); b[5] = UInt8(taps >> 8 & 255)
        let g = UInt16(bitPattern: Int16(clamping: gain))
        b[6] = UInt8(g & 255); b[7] = UInt8(g >> 8)
        for k in 0..<4 { b[8 + k] = UInt8(fs >> (8 * k) & 255) }
        for (i, c) in Array(name.utf8.prefix(12)).enumerated() { b[12 + i] = c }
        return b
    }

    static func bytes(_ s: [Int16]) -> [UInt8] {
        var b: [UInt8] = []
        b.reserveCapacity(2 * s.count)
        for v in s {
            let u = UInt16(bitPattern: v)
            b.append(UInt8(u & 255)); b.append(UInt8(u >> 8))
        }
        return b
    }

    static func crc32(_ bytes: [UInt8]) -> UInt32 {
        var c: UInt32 = 0xFFFF_FFFF
        for x in bytes {
            c ^= UInt32(x)
            for _ in 0..<8 { c = (c >> 1) ^ (0xEDB8_8320 & (0 &- (c & 1))) }
        }
        return ~c
    }
}

/// One of the DAC's four impulse-response slots (BLK_IR).
struct IrSlot: Identifiable, Equatable {
    let id: Int
    let valid: Bool
    let name: String
    let kind: Int
    let taps: Int
    let fs: Int
    let gain: Int

    static func parse(_ w: [UInt32]) -> [IrSlot] {
        (0..<4).map { i in
            guard w.count >= 8 * i + 8, (w[8 * i] >> 16) & 1 == 1 else {
                return IrSlot(id: i, valid: false, name: "", kind: 0, taps: 0, fs: 0, gain: 0)
            }
            var nb: [UInt8] = []
            for k in 0..<3 { let x = w[8 * i + 4 + k]; for b in 0..<4 { nb.append(UInt8(x >> (8 * UInt32(b)) & 255)) } }
            while nb.last == 0 { nb.removeLast() }
            return IrSlot(id: i, valid: true, name: String(decoding: nb, as: UTF8.self), kind: Int(w[8 * i] & 3),
                          taps: Int(w[8 * i + 1]), fs: Int(w[8 * i + 2]), gain: s32(w[8 * i + 3]))
        }
    }
}
