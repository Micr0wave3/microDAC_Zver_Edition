// The DAC's console over USB MIDI SysEx (firmware 3.3, src/extensions/midi_sysex.h).
//
//   request  F0 7D 4D 53 01 seq req  packed(wValue lo, hi, wIndex lo, hi, data...)  chk F7
//   reply    F0 7D 4D 53 02 seq req status  packed(reply bytes)  chk F7
//
// "packed": 8 bytes for every 7 (a byte of top bits, bit 0 = first byte, then the 7 low bits of
// each); chk: XOR of every byte from the 01 / 02 to the last packed byte, & 0x7F.
// CoreMIDI's event lists carry SysEx as Universal MIDI Packets (type 3, six bytes per packet,
// without the F0 and F7); ump() and UMPAssembler convert.
import Foundation

enum SysEx {
    static let manufacturer: UInt8 = 0x7D       // MIDI manufacturer ID for non-commercial use
    static let id1: UInt8 = 0x4D                // "M"
    static let id2: UInt8 = 0x53                // "S"
    static let kindRequest: UInt8 = 0x01
    static let kindReply: UInt8 = 0x02

    enum Status: UInt8 {
        case ok = 0, unknown = 1, refused = 2, malformed = 3
    }

    struct Reply: Equatable {
        let seq: UInt8
        let req: UInt8
        let status: UInt8
        let data: [UInt8]
    }

    static func pack7(_ input: [UInt8]) -> [UInt8] {
        var out: [UInt8] = []
        out.reserveCapacity(input.count + (input.count + 6) / 7)
        var i = 0
        while i < input.count {
            let k = min(7, input.count - i)
            var hi: UInt8 = 0
            for j in 0..<k where input[i + j] & 0x80 != 0 {
                hi |= UInt8(1) << UInt8(j)
            }
            out.append(hi)
            for j in 0..<k {
                out.append(input[i + j] & 0x7F)
            }
            i += 7
        }
        return out
    }

    static func unpack7<C: Collection>(_ input: C) -> [UInt8] where C.Element == UInt8 {
        let a = Array(input)
        var out: [UInt8] = []
        out.reserveCapacity(a.count)
        var i = 0
        while i < a.count {
            let hi = a[i]
            let k = min(7, a.count - i - 1)
            if k <= 0 { break }
            for j in 0..<k {
                out.append((a[i + 1 + j] & 0x7F) | (((hi >> UInt8(j)) & 1) << 7))
            }
            i += 8
        }
        return out
    }

    static func checksum<C: Collection>(_ bytes: C) -> UInt8 where C.Element == UInt8 {
        var x: UInt8 = 0
        for b in bytes { x ^= b }
        return x & 0x7F
    }

    static func request(seq: UInt8, req: UInt8, value: UInt16, index: UInt16, data: [UInt8] = []) -> [UInt8] {
        var raw: [UInt8] = [UInt8(value & 0xFF), UInt8(value >> 8), UInt8(index & 0xFF), UInt8(index >> 8)]
        raw.append(contentsOf: data)
        var sx: [UInt8] = [0xF0, manufacturer, id1, id2, kindRequest, seq & 0x7F, req & 0x7F]
        sx.append(contentsOf: pack7(raw))
        sx.append(checksum(sx[4...]))
        sx.append(0xF7)
        return sx
    }

    /// A reply from the DAC, or nil for anything else (other devices' SysEx, a broken message).
    static func parseReply(_ sx: [UInt8]) -> Reply? {
        let n = sx.count
        guard n >= 10, sx[0] == 0xF0, sx[n - 1] == 0xF7, sx[1] == manufacturer, sx[2] == id1, sx[3] == id2,
              sx[4] == kindReply else { return nil }
        guard checksum(sx[4..<(n - 2)]) == sx[n - 2] else { return nil }
        return Reply(seq: sx[5], req: sx[6], status: sx[7], data: unpack7(sx[8..<(n - 2)]))
    }

    /// The MIDI universal identity request, which the DAC also answers.
    static let identityRequest: [UInt8] = [0xF0, 0x7E, 0x7F, 0x06, 0x01, 0xF7]

    // ------------------------------------------------------------------ Universal MIDI Packets

    /// One SysEx message (F0 ... F7) as UMP SysEx7 packets: two words each.
    static func ump(_ sx: [UInt8], group: UInt8 = 0) -> [UInt32] {
        var body = sx
        if body.first == 0xF0 { body.removeFirst() }
        if body.last == 0xF7 { body.removeLast() }
        var chunks: [ArraySlice<UInt8>] = []
        var i = 0
        repeat {
            chunks.append(body[i..<min(i + 6, body.count)])
            i += 6
        } while i < body.count
        var words: [UInt32] = []
        for (c, chunk) in chunks.enumerated() {
            let status: UInt32 = chunks.count == 1 ? 0 : (c == 0 ? 1 : (c == chunks.count - 1 ? 3 : 2))
            var b = [UInt8](repeating: 0, count: 6)
            for (j, v) in chunk.enumerated() { b[j] = v }
            let w0 = (UInt32(0x3) << 28) | (UInt32(group & 15) << 24) | (status << 20) | (UInt32(chunk.count) << 16)
                | (UInt32(b[0]) << 8) | UInt32(b[1])
            let w1 = (UInt32(b[2]) << 24) | (UInt32(b[3]) << 16) | (UInt32(b[4]) << 8) | UInt32(b[5])
            words.append(w0)
            words.append(w1)
        }
        return words
    }

    /// Words in each Universal MIDI Packet, by message type (the top four bits).
    static func umpWords(_ w0: UInt32) -> Int {
        switch w0 >> 28 {
        case 0x0, 0x1, 0x2, 0x6, 0x7: return 1
        case 0x3, 0x4, 0x8, 0x9, 0xA: return 2
        case 0xB, 0xC: return 3
        default: return 4
        }
    }
}

/// Puts SysEx7 packets back together into whole messages (F0 ... F7).
struct UMPAssembler {
    private var buf: [UInt8] = []
    private var active = false
    private var pending: [UInt32] = []

    /// Feed words as they arrive (any number); returns the SysEx messages they completed.
    mutating func feed<C: Collection>(_ words: C) -> [[UInt8]] where C.Element == UInt32 {
        var out: [[UInt8]] = []
        for w in words {
            pending.append(w)
            if pending.count < SysEx.umpWords(pending[0]) { continue }
            let p = pending
            pending.removeAll(keepingCapacity: true)
            guard p[0] >> 28 == 0x3 else { continue }
            if let m = feedSysEx7(p[0], p[1]) { out.append(m) }
        }
        return out
    }

    private mutating func feedSysEx7(_ w0: UInt32, _ w1: UInt32) -> [UInt8]? {
        let status = (w0 >> 20) & 0xF
        let n = Int(min((w0 >> 16) & 0xF, 6))
        let all: [UInt8] = [UInt8((w0 >> 8) & 0xFF), UInt8(w0 & 0xFF), UInt8(w1 >> 24),
                            UInt8((w1 >> 16) & 0xFF), UInt8((w1 >> 8) & 0xFF), UInt8(w1 & 0xFF)]
        let bytes = all[0..<n]
        switch status {
        case 0:
            active = false
            return [0xF0] + bytes + [0xF7]
        case 1:
            buf = [0xF0] + bytes
            active = true
            return nil
        case 2:
            if active {
                buf.append(contentsOf: bytes)
                if buf.count > 8192 { active = false; buf = [] }
            }
            return nil
        case 3:
            guard active else { return nil }
            active = false
            let m = buf + bytes + [0xF7]
            buf = []
            return m
        default:
            return nil
        }
    }
}

/// Puts a MIDI 1.0 byte stream (as an older CoreMIDI packet list carries it) back into SysEx messages.
struct ByteAssembler {
    private var buf: [UInt8] = []
    private var active = false

    mutating func feed<C: Collection>(_ bytes: C) -> [[UInt8]] where C.Element == UInt8 {
        var out: [[UInt8]] = []
        for b in bytes {
            if b >= 0xF8 { continue }
            if b == 0xF0 { buf = [0xF0]; active = true; continue }
            guard active else { continue }
            if b == 0xF7 { buf.append(0xF7); out.append(buf); buf = []; active = false; continue }
            if b & 0x80 != 0 { buf = []; active = false; continue }
            buf.append(b)
            if buf.count > 8192 { buf = []; active = false }
        }
        return out
    }
}
