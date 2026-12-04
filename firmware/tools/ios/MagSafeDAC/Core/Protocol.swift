// The dev console's requests, settings keys and telemetry layout (firmware 3.4: devcon.h, board.h).
// Same numbers as firmware/tools/webusb/index.html and magsafe_ctl.py.
import Foundation

enum DC {
    static let info: UInt8 = 0x60
    static let telemetry: UInt8 = 0x61
    static let param: UInt8 = 0x62
    static let band: UInt8 = 0x63
    static let action: UInt8 = 0x64
    static let eq: UInt8 = 0x65
    static let pers: UInt8 = 0x66
    static let block: UInt8 = 0x67
    static let ir: UInt8 = 0x69                 // firmware 3.4: impulse-response slots
    static let magic: UInt32 = 0x4344_534D      // "MSDC"
}

/// DC_IR operations (wValue).
enum DIR {
    static let begin: UInt16 = 1, data: UInt16 = 2, end: UInt16 = 3, select: UInt16 = 4, delete: UInt16 = 5, abort: UInt16 = 6
}

enum DA {
    static let saveNow: UInt16 = 1
    static let forgetProfiles: UInt16 = 2
    static let doseReset: UInt16 = 3
    static let measure: UInt16 = 4
    static let measureAbort: UInt16 = 5
}

/// Settings keys (DC_SET_PARAM wValue).
enum P: UInt16, CaseIterable {
    case trim = 1, eq = 2, xfeed = 3, loud = 4, balance = 5, mono = 6, swap = 7, invL = 8, invR = 9, filter = 10
    case sens = 11, limit = 12, limitDb = 13, agc = 14, agcDb = 15, comp = 16
    case customPreamp = 32, customCount = 33
    case genMode = 40, genFreq = 41, genLevel = 42, genCh = 43, spectrum = 44
    case idleS = 47, pauseUnplug = 48, autoGain = 49, hpf = 50, dspOff = 51
    case display = 52, dispBright = 53, dispPeak = 54, dispTop = 55, dispStep = 56
    case micGain = 57, mic = 58, remote = 59, upsample = 60, micHpf = 61, micGate = 62, micAgc = 63
    case dispMode = 64, dispIdle = 65, dispOverlay = 66, pers = 67, genTrigger = 68, micTarget = 69
    case char = 70, charDrive = 71, charNoise = 72, charWow = 73, conv = 74, ns = 75, aware = 76
    case duckDb = 77, talkDb = 78, sidetone = 79, sfxDb = 80, game = 81
    case dsdPcm = 82                                    // firmware 3.5
}

/// Tile-1 telemetry words.
enum T {
    static let fs = 0, status = 1, load = 2, range = 3, hostVol = 4, dacVol = 5, prof = 6
    static let preGain = 10, loud = 11, limThr = 12, limGr = 13, agcGr = 14, compGr = 15
    static let ticksEq = 16, ticksSt = 17, frame = 18, over = 19, pkL = 20, pkR = 21, clips = 22
    static let bits = 23, ppm = 24, spl = 25, dose = 26, dosePm = 27, i2c = 28, gen = 29, up = 30, play = 31
    static let spec = 32, lost = 42, ver = 43, hs = 44, micMv = 45, mic = 46, ups = 47, i2s = 48
    static let ticksUps = 49, micProc = 50, meas = 51, levels = 52
    static let char = 53, conv = 54, convInfo = 55, convNorm = 56, aware = 57, beat = 58
}

/// Tile-0 telemetry words (after the tile-1 block).
enum T0 {
    static let pd = 0, pdFlags = 1, store = 3, disp = 14, ui = 15, opts = 16, pers = 17, midi = 18
    static let ns = 19, game = 20, ir = 21
}

enum Names {
    static let status = ["plugged", "playing", "hi-res", "DoP", "44.1 family", "amp on", "crossfeed", "DSP bypassed",
                         "loudness", "compressor", "limiting", "dose used up", "overload", "generator", "muted",
                         "processing", "display", "headset", "upsampling", "speakers", "personal EQ", "measuring",
                         "clipped", "convolution", "character", "ducked", "noise suppression", "DSD to PCM"]
    static let hotStatus: Set<Int> = [10, 11, 12, 22]
    static let xfeed = ["off", "bs2b", "head", "speakers"]
    static let filters = ["fast lin", "slow lin", "fast min", "slow min", "NOS"]
    static let eqs = ["Flat", "Warm", "Bass", "Vocal", "Smooth", "Custom"]
    static let headset = ["nothing in the jack", "settling", "3-pole (no mic)", "headset with a mic"]
    static let range = ["1 V", "1.41 V", "1.73 V"]
    static let generator = ["off", "sine", "pink", "white", "L/R", "polarity", "sweep"]
    static let displayModes = ["spectrum", "VU", "peak", "spectrogram", "beat", "life"]
    static let measStates = ["idle", "preparing", "setting the mic gain", "left channel", "right channel",
                             "noise floor", "done", "failed"]
    static let character = ["off", "tape", "tube", "vinyl"]
    static let convStates = ["off", "loading", "building", "ready", "overload", "rate too high", "needs sending again"]
    static let irResults = ["", "ok", "bad header", "out of order", "ended early", "CRC mismatch", "flash error",
                            "flash busy", "aborted", "no data partition"]
    static let games = ["none", "snake", "tetris", "pong", "rhythm", "menu"]
    static let measErrors = ["", "no 4-pole plug with a mic line in the jack", "nothing comes back (check the plug)",
                             "too loud even at the lowest gain", "stopped",
                             "no stream rate: start playing (or open the audio device) first", "timed out"]
}

func s8(_ v: UInt32) -> Int { Int(Int8(truncatingIfNeeded: v)) }
func s16(_ v: UInt32) -> Int { Int(Int16(truncatingIfNeeded: v)) }
func s32(_ v: UInt32) -> Int { Int(Int32(bitPattern: v)) }

/// Centi-dB words: "−∞" at or below -1000 dB, else one decimal.
func cdb(_ v: UInt32) -> String {
    let x = s32(v)
    if x <= -100_000 { return "−∞" }
    return fmt1(Double(x) / 100)
}

func fmt1(_ x: Double) -> String {
    let s = String(format: "%.1f", x)
    return s == "-0.0" ? "0.0" : s.replacingOccurrences(of: "-", with: "−")
}

func fmt2(_ x: Double) -> String {
    let s = String(format: "%.2f", x)
    return s == "-0.00" ? "0.00" : s.replacingOccurrences(of: "-", with: "−")
}

/// The per-headphone profile words (T_PROF .. T_PROF + 2).
struct Prof: Equatable {
    var trim = 0, eq = 0, xfeed = 0, loud = 0, balance = 0, flags = 0, filter = 0, sens = 0, limDb = 0, agcDb = 0
    func flag(_ bit: Int) -> Int { (flags >> bit) & 1 }
}

struct Info: Equatable {
    var fw: UInt32 = 0
    var proto: UInt32 = 0
    var tWords = 53
    var t0Words = 19
    var fwString: String { "\(fw >> 16).\((fw >> 8) & 255).\(fw & 255)" }

    static func parse(_ d: [UInt8]) -> Info? {
        let w = words(d)
        guard w.count >= 5, w[0] == DC.magic else { return nil }
        return Info(fw: w[1], proto: w[2], tWords: Int(w[3]), t0Words: Int(w[4]))
    }
}

/// Little-endian bytes to words (a trailing partial word is dropped).
func words(_ d: [UInt8]) -> [UInt32] {
    var w: [UInt32] = []
    w.reserveCapacity(d.count / 4)
    var i = 0
    while i + 3 < d.count {
        w.append(UInt32(d[i]) | UInt32(d[i + 1]) << 8 | UInt32(d[i + 2]) << 16 | UInt32(d[i + 3]) << 24)
        i += 4
    }
    return w
}

/// One telemetry snapshot: the tile-1 words and the tile-0 words.
struct Telemetry: Equatable {
    var t: [UInt32]
    var t0: [UInt32]

    init(t: [UInt32], t0: [UInt32]) {
        self.t = t
        self.t0 = t0
    }

    init?(bytes: [UInt8], info: Info) {
        let w = words(bytes)
        guard w.count >= info.tWords, info.tWords > T.levels else { return nil }
        t = Array(w[0..<info.tWords])
        t0 = Array(w[info.tWords...])
    }

    subscript(_ i: Int) -> UInt32 { i < t.count ? t[i] : 0 }
    func tile0(_ i: Int) -> UInt32? { i < t0.count ? t0[i] : nil }

    var prof: Prof {
        let w0 = self[T.prof], w1 = self[T.prof + 1], w2 = self[T.prof + 2]
        return Prof(trim: Int(w0 >> 16 & 255), eq: Int(w0 >> 24 & 15), xfeed: Int(w0 >> 28 & 3), loud: Int(w0 >> 30 & 1),
                    balance: s8(w1), flags: Int(w1 >> 8 & 255), filter: Int(w1 >> 16 & 15), sens: Int(w1 >> 24),
                    limDb: Int(w2 & 255), agcDb: Int(w2 >> 8 & 255))
    }

    func stat(_ bit: Int) -> Bool { (self[T.status] >> UInt32(bit)) & 1 == 1 }

    /// The display options byte from the stored options word (bits 16-23).
    var dispOpts: Int? { tile0(T0.opts).map { Int(($0 >> 16) & 255) } }
    var ui: UInt32? { tile0(T0.ui) }
}
