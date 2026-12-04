// Hearing test and personal EQ: the same method as the control page (firmware/tools/webusb).
//
// Each step plays three short beeps from the DAC's own generator in one ear. Down 10 dB after a
// "heard", up 5 dB after a "nothing"; the threshold is the lowest level heard twice on the way up.
// Thresholds are kept relative to the DAC at 0 dB attenuation (the DAC's volume at the time of the
// test is added back), and compared with the normal shape of hearing (ISO 226:2003 at threshold,
// relative to 1 kHz). The personal EQ makes up a share ("strength") of each point's loss.
import Foundation

enum Hearing {
    /// ISO 226:2003 threshold relative to 1 kHz, at Eq.persHz.
    static let refShape: [Double] = [9.0, 2.0, 0.0, -3.7, -7.9, -7.8, 2.0, 10.2]
    /// Test order: 1k, 2k, 3k, 4k, 6k, 8k, 500, 250 (indices into Eq.persHz).
    static let order = [2, 3, 4, 5, 6, 7, 1, 0]
    static let startLevel = -50.0

    /// The loudest the test may go: about 85 dB SPL by the DAC's own estimate, never above -10 dBFS.
    static func maxLevel(limitDb: Int, limitThresholdCdb: Int) -> Double {
        let fsSpl = Double(limitDb) - Double(limitThresholdCdb) / 100     // SPL of a full-scale sine now
        return min(-10, (85 - fsSpl).rounded(.down))
    }

    struct Staircase {
        var level: Double = Hearing.startLevel
        let maxLevel: Double
        private(set) var history: [(level: Double, heard: Bool)] = []
        private(set) var ascending: [Double?] = []

        init(maxLevel: Double) { self.maxLevel = maxLevel }

        /// nil: keep going. .some(threshold): this frequency is done (threshold nil: not heard at all).
        mutating func answer(_ heard: Bool) -> Double?? {
            let prevNo = !(history.last?.heard ?? true)
            history.append((level, heard))
            var done = false
            if heard && prevNo {
                ascending.append(level)
                let lv = level
                if ascending.filter({ $0 == lv }).count >= 2 { done = true }
            }
            level += heard ? -10 : 5
            if !heard && level > maxLevel {
                level = maxLevel
                if history.suffix(2).allSatisfy({ !$0.heard && $0.level >= maxLevel }) {
                    done = true
                    ascending.append(nil)
                }
            }
            if level < -120 { level = -120 }
            if history.count >= 16 && !done {
                done = true
                // no level heard twice on the way up: the lowest one heard on the way up, else the
                // lowest heard at all (someone who heard every beep down to the floor)
                ascending.append(ascending.compactMap { $0 }.min() ?? history.filter { $0.heard }.map { $0.level }.min())
            }
            return done ? .some(ascending.last ?? nil) : nil
        }
    }

    /// Both ears' thresholds (dBFS re the DAC at 0 dB), nil where not tested.
    struct Thresholds: Codable, Equatable {
        var left: [Double?] = Array(repeating: nil, count: 8)
        var right: [Double?] = Array(repeating: nil, count: 8)
        var atten: Int? = nil

        /// dB worse than your best point, after the normal shape, per ear (nil: no test yet).
        func losses() -> (left: [Double?], right: [Double?])? {
            let rl = left.enumerated().map { i, t in t.map { $0 - Hearing.refShape[i] } }
            let rr = right.enumerated().map { i, t in t.map { $0 - Hearing.refShape[i] } }
            let all = (rl + rr).compactMap { $0 }
            guard let best = all.min() else { return nil }
            return (rl.map { $0.map { $0 - best } }, rr.map { $0.map { $0 - best } })
        }

        /// Personal EQ boosts, 0 to +12 dB in 0.5 dB steps.
        func gains(strength: Double) -> (left: [Double], right: [Double])? {
            guard let l = losses() else { return nil }
            let f: (Double?) -> Double = { v in
                guard let v else { return 0 }
                return max(0, min(12, (2 * strength * v).rounded() / 2))
            }
            return (l.left.map(f), l.right.map(f))
        }
    }

    /// The 18 bytes of a DC_SET_PERS request: on, balance (0.5 dB), 8 left and 8 right gains (0.5 dB).
    static func persRequest(gains: (left: [Double], right: [Double]), balanceHalfDb: Int) -> [UInt8] {
        var d = [UInt8](repeating: 0, count: 18)
        d[0] = 1
        d[1] = UInt8(bitPattern: Int8(clamping: balanceHalfDb))
        for i in 0..<8 {
            d[2 + i] = UInt8(bitPattern: Int8(clamping: Int((gains.left[i] * 2).rounded())))
            d[10 + i] = UInt8(bitPattern: Int8(clamping: Int((gains.right[i] * 2).rounded())))
        }
        return d
    }

    /// The personal EQ's curve for one ear, as the DAC builds it (peaking bands at Eq.persHz).
    static func curve(gains: [Double], fs: Double, at f: Double) -> Double {
        var y = 0.0
        for i in 0..<min(8, gains.count) {
            y += Eq.bandDb(.peak, Eq.persHz[i], gains[i], Eq.persQ[i], fs: fs, at: f)
        }
        return y
    }
}
