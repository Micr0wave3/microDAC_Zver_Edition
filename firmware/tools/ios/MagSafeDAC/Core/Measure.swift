// The self-measurement's result block (BLK_MEAS, 72 words; firmware src/extensions/meas.h).
import Foundation

struct MeasResult: Equatable {
    static let freqs: [Double] = [20, 25, 31, 40, 50, 63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630, 800, 1000,
                                  1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300, 8000, 10000, 12500, 16000, 20000]
    static let words = 72
    /// The mic input's coupling corner (C80 and the ADC's input resistance).
    static let couplingHz = 14.3

    let w: [UInt32]

    init?(_ w: [UInt32]) {
        guard w.count >= MeasResult.words else { return nil }
        self.w = w
    }

    var state: Int { Int(w[0] & 255) }
    var error: Int { Int(w[0] >> 8 & 255) }
    var sampleRate: Int { Int(w[1]) }
    var micGainDb: Int { Int(w[2] & 255) }
    var generatorDbfs: Int { s8(w[2] >> 8) }
    var done: Bool { state == 6 }
    var failed: Bool { state == 7 }

    private func pair(_ i: Int) -> (Double, Double) { (Double(s16(w[i])) / 100, Double(s16(w[i] >> 16)) / 100) }
    var level1k: (Double, Double) { pair(3) }
    var thdn1k: (Double, Double) { pair(4) }
    var noise: Double { Double(s16(w[5])) / 100 }
    var balance: Double { Double(s16(w[6])) / 100 }

    /// Point i of a 31-point series starting at word `base`; nil where the DAC had none.
    func point(_ base: Int, _ i: Int) -> Double? {
        let v = s16(w[base + (i >> 1)] >> (16 * UInt32(i & 1)))
        return v == -32768 ? nil : Double(v) / 100
    }

    static func coupling(_ f: Double) -> Double {
        let fc = couplingHz
        return 10 * log10(1 + (fc / f) * (fc / f)) - 10 * log10(1 + (fc / 1000) * (fc / 1000))
    }

    /// Frequency response, dB re 1 kHz (ear 0 left, 1 right), optionally with the coupling taken out.
    func response(ear: Int, corrected: Bool) -> [(Double, Double?)] {
        MeasResult.freqs.enumerated().map { i, f in
            (f, point(ear == 0 ? 8 : 24, i).map { $0 + (corrected ? MeasResult.coupling(f) : 0) })
        }
    }

    func thdn(ear: Int) -> [(Double, Double?)] {
        MeasResult.freqs.enumerated().map { i, f in (f, point(ear == 0 ? 40 : 56, i)) }
    }
}
