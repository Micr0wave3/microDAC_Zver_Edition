// Core tests for the app (test_core.sh): the SysEx codec, UMP packing, decoding, EQ maths, the
// hearing test, and requests against fw_sim (the firmware's own SysEx console code, built for the
// host). Runs on macOS and Linux; no CoreMIDI, no SwiftUI.
import Foundation

var passed = 0, failed = 0
func check(_ c: Bool, _ msg: String, file: String = #file, line: Int = #line) {
    if c { passed += 1 } else { failed += 1; print("FAIL \((file as NSString).lastPathComponent):\(line): \(msg)") }
}
func hex(_ b: [UInt8]) -> String { b.map { String(format: "%02X", $0) }.joined(separator: " ") }

// ------------------------------------------------------------------ codec
check(SysEx.pack7([0x80, 0x01, 0xFF]) == [0x05, 0x00, 0x01, 0x7F], "pack7 vector")
do {
    var ok = true
    var len = 0
    while len <= 300 {
        let a = (0..<len).map { UInt8(truncatingIfNeeded: $0 * 151 + len * 7 + 3) }
        let p = SysEx.pack7(a)
        ok = ok && p.count == len + (len + 6) / 7 && p.allSatisfy { $0 < 0x80 } && SysEx.unpack7(p) == a
        len += 1 + len / 7
    }
    check(ok, "pack7 / unpack7 round trip")
}
check(hex(SysEx.request(seq: 5, req: DC.info, value: 0, index: 0)) == "F0 7D 4D 53 01 05 60 00 00 00 00 00 64 F7",
      "info request bytes (same as the firmware tests build)")
do {
    let r = SysEx.request(seq: 1, req: DC.param, value: 5, index: 0xFFFE)
    var bad = r
    bad[bad.count - 2] ^= 1
    var rep: [UInt8] = [0xF0, 0x7D, 0x4D, 0x53, 0x02, 0x01, 0x62, 0x00]
    rep.append(SysEx.checksum(rep[4...]))
    rep.append(0xF7)
    check(SysEx.parseReply(rep) == SysEx.Reply(seq: 1, req: 0x62, status: 0, data: []), "empty reply parsed")
    var rep2 = rep
    rep2[rep2.count - 2] ^= 2
    check(SysEx.parseReply(rep2) == nil, "bad checksum rejected")
    check(SysEx.parseReply(r) == nil, "a request is not a reply")
}

// ------------------------------------------------------------------ UMP
do {
    var ok = true
    for n in [0, 1, 5, 6, 7, 11, 12, 13, 100, 340] {
        let sx = [0xF0] + (0..<n).map { UInt8($0 % 127) } + [0xF7]
        let w = SysEx.ump(sx)
        ok = ok && w.count == 2 * max(1, (n + 5) / 6)
        var a = UMPAssembler()
        // feed one word at a time, with a MIDI 1.0 note-on and a utility (JR timestamp) message between
        var got: [[UInt8]] = []
        for (i, x) in w.enumerated() {
            got += a.feed([x])
            if i % 2 == 1 { got += a.feed([0x2090_3C64, 0x0010_1234]) }
        }
        ok = ok && got == [sx]
        if !ok { print("UMP length \(n): \(got.map(hex))"); break }
    }
    check(ok, "UMP SysEx7 round trip, other packets in between")
    let w = SysEx.ump([0xF0, 1, 2, 3, 4, 5, 6, 7, 0xF7])
    check(w == [0x3016_0102, 0x0304_0506, 0x3031_0700, 0x0000_0000], "UMP start / end packets: \(w.map { String($0, radix: 16) })")
    var b = ByteAssembler()
    check(b.feed([0xF0, 0x7D, 0xF8, 0x01, 0xF7, 0x90, 0x3C, 0xF0, 0x02, 0x80, 0xF0, 0x03, 0xF7]) == [[0xF0, 0x7D, 0x01, 0xF7], [0xF0, 0x03, 0xF7]],
          "byte-stream SysEx with clock and a cut-off message")
}

// ------------------------------------------------------------------ decoding
do {
    var t = [UInt32](repeating: 0, count: 53)
    t[T.prof] = (12 << 16) | (5 << 24) | (3 << 28) | (1 << 30)
    t[T.prof + 1] = 0xFE | (0b0100_0011 << 8) | (2 << 16) | (95 << 24)
    t[T.prof + 2] = 100 | (85 << 8)
    t[T.status] = 1 | (1 << 22)
    let tel = Telemetry(t: t, t0: [UInt32](repeating: 0, count: 19))
    let p = tel.prof
    check(p == Prof(trim: 12, eq: 5, xfeed: 3, loud: 1, balance: -2, flags: 0x43, filter: 2, sens: 95, limDb: 100, agcDb: 85),
          "profile words decoded: \(p)")
    check(p.flag(0) == 1 && p.flag(1) == 1 && p.flag(6) == 1 && p.flag(2) == 0, "profile flags")
    check(tel.stat(0) && tel.stat(22) && !tel.stat(1), "status bits")
    check(cdb(UInt32(bitPattern: -123)) == "−1.2" && cdb(UInt32(bitPattern: -100_000)) == "−∞" && cdb(0) == "0.0", "centi-dB text")
    check(fmt1(-0.04) == "0.0", "no minus zero")
}
do {
    var w = [UInt32](repeating: 0, count: 72)
    w[0] = 6
    w[1] = 48000
    w[2] = 12 | (UInt32(UInt8(bitPattern: -20)) << 8)
    w[3] = UInt32(UInt16(bitPattern: -1250)) | (UInt32(UInt16(bitPattern: -1260)) << 16)
    w[8] = UInt32(UInt16(bitPattern: -30)) | (0x8000 << 16)
    w[23] = UInt32(UInt16(bitPattern: 12))
    let m = MeasResult(w)!
    check(m.done && m.sampleRate == 48000 && m.micGainDb == 12 && m.generatorDbfs == -20, "measurement header")
    check(abs(m.level1k.0 + 12.5) < 1e-9 && abs(m.level1k.1 + 12.6) < 1e-9, "1 kHz levels")
    check(m.point(8, 0) == -0.3 && m.point(8, 1) == nil && m.point(8, 30) == 0.12, "response points")
    check(abs(MeasResult.coupling(1000)) < 1e-12 && abs(MeasResult.coupling(20) - 1.79) < 0.01, "coupling correction")
}

// ------------------------------------------------------------------ EQ
do {
    let fs = 48000.0
    check(abs(Eq.bandDb(.peak, 1000, 6, 1, fs: fs, at: 1000) - 6) < 1e-6, "peak gain at its centre")
    check(abs(Eq.bandDb(.lowShelf, 100, -4, 0.707, fs: fs, at: 20) + 4) < 0.2, "low shelf below its corner")
    check(abs(Eq.bandDb(.highPass, 1000, 0, 0.707, fs: fs, at: 1000) + 3.01) < 0.05, "high-pass -3 dB at its corner")
    check(Eq.bandDb(.off, 1000, 6, 1, fs: fs, at: 1000) == 0, "off is flat")
    let txt = """
    Preamp: -6.4 dB
    Filter 1: ON LSC Fc 105 Hz Gain 5.8 dB Q 0.70
    Filter 2: ON PK Fc 2800 Hz Gain -3.1 dB Q 1.41
    Filter 3: OFF PK Fc 4000 Hz Gain 9 dB Q 1
    Filter 4: ON HSC Fc 10000 Hz Gain -7.5 dB Q 0.7
    """
    let r = Eq.parseAutoEq(txt)
    check(r.preamp == -6.4 && r.bands.count == 3 && r.bands[0] == Band(type: .highShelf, freq: 10000, gain: -7.5, q: 0.7)
          && r.bands[2].type == .peak, "AutoEQ import: \(r)")
    check(Band(type: .lowShelf, freq: 100, gain: -3, q: 0.722).request(index: 2) == [2, 2, 0x64, 0, 0xE2, 0xFF, 0xD2, 0x02],
          "band request bytes (as the firmware's devcon test)")
    let f = Eq.logf(20, 20000, 4)
    check(abs(f[1] - 200) < 1e-9 && abs(f[3] - 20000) < 1e-9, "log spacing")
}

// ------------------------------------------------------------------ hearing test
do {
    func run(threshold: Double, max: Double) -> (Double?, Int) {
        var s = Hearing.Staircase(maxLevel: max)
        for step in 1...40 {
            if let r = s.answer(s.level >= threshold) { return (r, step) }
        }
        return (-999, 40)
    }
    let a = run(threshold: -63, max: -10)
    check(a.0 == -60 && a.1 < 16, "threshold found: \(String(describing: a))")
    let b = run(threshold: 0, max: -10)
    check(b.0 == nil, "never heard: \(String(describing: b))")
    let c = run(threshold: -200, max: -10)
    check(c.0 == -120, "always heard: \(String(describing: c))")
    check(Hearing.maxLevel(limitDb: 70, limitThresholdCdb: 0) == -10, "max level capped at -10 dBFS")
    check(Hearing.maxLevel(limitDb: 100, limitThresholdCdb: -3000) == -45, "max level from the DAC's SPL estimate")

    var th = Hearing.Thresholds()
    check(th.losses() == nil && th.gains(strength: 0.5) == nil, "no test, no losses")
    th.left = [-70, -72, -75, -80, -80, -70, -60, -66]
    th.right[2] = -70
    let l = th.losses()!
    check(l.left[0] == 0 && l.left[2] == 4 && l.right[2] == 9 && l.right[0] == nil, "losses re the best point: \(l)")
    let g = th.gains(strength: 0.5)!
    check(g.right[2] == 4.5 && g.left[2] == 2 && g.right[0] == 0 && g.left.allSatisfy { $0 >= 0 && $0 <= 12 }, "gains: \(g)")
    let d = Hearing.persRequest(gains: g, balanceHalfDb: -3)
    check(d.count == 18 && d[0] == 1 && d[1] == 0xFD && d[4] == 4 && d[12] == 9, "personal EQ request bytes")
    check(abs(Hearing.curve(gains: [0, 0, 6, 0, 0, 0, 0, 0], fs: 48000, at: 1000) - 6) < 0.3, "personal EQ curve")
}

// ------------------------------------------------------------------ against the firmware's own console code
func runSim(_ path: String) {
    let p = Process()
    p.executableURL = URL(fileURLWithPath: path)
    let inp = Pipe(), out = Pipe()
    p.standardInput = inp
    p.standardOutput = out
    do { try p.run() } catch { check(false, "fw_sim did not start: \(error)"); return }
    var pending = Data()
    func ask(_ sx: [UInt8]) -> (replies: [[UInt8]], cmds: [[Int]]) {
        inp.fileHandleForWriting.write((hex(sx) + "\n").data(using: .utf8)!)
        var lines: [String] = []
        while true {
            if let r = pending.firstIndex(of: 0x0A) {
                let line = String(decoding: pending[pending.startIndex..<r], as: UTF8.self)
                pending.removeSubrange(pending.startIndex...r)
                if line == "." { break }
                lines.append(line)
                continue
            }
            let d = out.fileHandleForReading.availableData
            if d.isEmpty { break }
            pending.append(d)
        }
        var replies: [[UInt8]] = [], cmds: [[Int]] = []
        for l in lines {
            let f = l.split(separator: " ")
            if f.first == "R" { replies.append(f.dropFirst().compactMap { UInt8($0, radix: 16) }) }
            if f.first == "C" { cmds.append(f.dropFirst().compactMap { Int($0) }) }
        }
        return (replies, cmds)
    }
    var seq: UInt8 = 0
    func req(_ r: UInt8, _ v: UInt16 = 0, _ i: UInt16 = 0, _ d: [UInt8] = []) -> (SysEx.Reply?, [[Int]]) {
        seq = (seq + 1) & 0x7F
        let a = ask(SysEx.request(seq: seq, req: r, value: v, index: i, data: d))
        let rep = a.replies.first.flatMap(SysEx.parseReply)
        if let rep, rep.seq != seq { return (nil, a.cmds) }
        return (rep, a.cmds)
    }

    let (ri, _) = req(DC.info)
    let info = ri.flatMap { Info.parse($0.data) }
    check(info?.fw == 0x0003_0500 && info?.proto == 4 && info?.tWords == 59 && info?.t0Words == 22, "info: \(String(describing: info))")
    let (rt, _) = req(DC.telemetry)
    if let rt, let info, let tel = Telemetry(bytes: rt.data, info: info) {
        check(tel.t.count == 59 && tel.t0.count == 22 && tel[5] == (0x5A5A_0000 ^ (5 &* 0x0100_0193)) && tel.tile0(18) == 0xA500_0012
              && tel.tile0(T0.ir) == 0xA500_0015, "telemetry words")
    } else { check(false, "telemetry") }
    let (rs, cs) = req(DC.param, P.balance.rawValue, UInt16(bitPattern: -3))
    check(rs?.status == 0 && cs == [[1, Int(P.balance.rawValue), -3, 0, 0, 0]], "set param: \(cs)")
    let (rb, cb) = req(DC.band, 0, 0, Band(type: .peak, freq: 2800, gain: -3.1, q: 1.41).request(index: 1))
    check(rb?.status == 0 && cb == [[2, 1, 1, 2800, -31, 1410]], "set band: \(cb)")
    let pe = Hearing.persRequest(gains: ([0, 1, 2, 3, 4, 5, 6, 12], [0.5, 0, 0, 0, 0, 0, 0, 0]), balanceHalfDb: 4)
    let (rp, cp) = req(DC.pers, 0, 0, pe)
    check(rp?.status == 0 && cp.count == 1 && cp[0][0] == 4 && cp[0][1] == (1 | (4 << 8) | (0x5E << 24)), "personal EQ: \(cp)")
    let (re, _) = req(DC.eq)
    let ew = re.map { words($0.data) } ?? []
    check(ew.count == 42 && ew[0] == 3 && s32(ew[1]) == -35 && ew[41] == 39, "EQ readback")
    let (rm, _) = req(DC.block, 1)
    let mw = rm.map { words($0.data) } ?? []
    check(MeasResult(mw)?.done == true && mw[71] == 0x0001_0001 * 71, "measurement block")
    let (ru, _) = req(0x6E)
    check(ru?.status == SysEx.Status.unknown.rawValue, "unknown request")
    let (rr, _) = req(DC.block, 9)
    check(rr?.status == SysEx.Status.refused.rawValue, "refused")
    var refused = 0
    for _ in 0..<33 {
        if req(DC.action, DA.saveNow).0?.status == SysEx.Status.refused.rawValue { refused += 1 }
    }
    // firmware 3.4: an IR upload's requests reach the console queue with their bytes
    let hdr = IrDesign.header(kind: 1, taps: 2048, gain: -805, fs: 48000, name: "Test EQ")
    let (rh, ch) = req(DC.ir, DIR.begin, 2, hdr)
    check(rh?.status == 0 && ch == [[5, 1, 2, 24, 1, 0]], "IR begin: \(ch)")
    let (rd, cd) = req(DC.ir, DIR.data, 32, IrDesign.bytes((0..<32).map { Int16($0 * 100 - 1600) }))
    check(rd?.status == 0 && cd == [[5, 2, 32, 64, 1, 0]], "IR data: \(cd)")
    let (rbad, _) = req(DC.ir, DIR.data, 0, [1, 2, 3])
    check(rbad?.status == SysEx.Status.refused.rawValue, "an odd byte count refused")
    check(refused == 0 || refused == 1, "the simulator drains its queue each line (\(refused) refused)")
    let id = ask(SysEx.identityRequest)
    check(id.replies.first.map { Array($0.prefix(8)) } == [0xF0, 0x7E, 0x7F, 0x06, 0x02, 0x7D, 0x4D, 0x53], "identity")
    // the app's UMP packets, reassembled the way CoreMIDI hands them over, must still be accepted
    let sx = SysEx.request(seq: 99, req: DC.param, value: P.trim.rawValue, index: 7)
    var asm = UMPAssembler()
    let back = asm.feed(SysEx.ump(sx))
    let a = back.first.map { ask($0) }
    check(a?.cmds == [[1, Int(P.trim.rawValue), 7, 0, 0, 0]], "request through UMP and back")
    inp.fileHandleForWriting.closeFile()
    p.waitUntilExit()
}

// ------------------------------------------------------------------ firmware 3.4: the IR designer, against
// firmware/tools/ir_design.py (numpy): the same taps to 1e-9, the same 16-bit samples
do {
    let peq = "Preamp: -6.4 dB\nFilter 1: ON LSC Fc 105 Hz Gain 5.6 dB Q 0.70\nFilter 2: ON PK Fc 2150 Hz Gain -3.1 dB Q 1.21\nFilter 3: ON PK Fc 5300 Hz Gain 2.5 dB Q 3.40\nFilter 4: ON PK Fc 7800 Hz Gain -4.0 dB Q 2.00\nFilter 5: ON HSC Fc 10000 Hz Gain -1.5 dB Q 0.70\nFilter 6: ON PK Fc 300 Hz Gain -0.8 dB Q 0.90\nFilter 7: ON PK Fc 1200 Hz Gain 0.3 dB Q 1.50\n"
    let geq = "GraphicEQ: 20 -4.1; 50 -2.0; 120 3.0; 1000 0; 3000 -4; 8000 2.5; 16000 -6; 20000 -9"
    let csv = "frequency,raw,error,smoothed,error_smoothed,equalization\n20,1,0,0,0,5.0\n100,0,0,0,0,3.2\n1000,0,0,0,0,0\n4000,0,0,0,0,-2.5\n10000,0,0,0,0,4\n20000,0,0,0,0,-3\n"
    struct Ref { let text: String; let phase: IrDesign.Phase; let desc: String; let n: Int; let gain: Int; let h: [Double]; let s: [Int16]; let e: Double }
    let pick = [0, 1, 2, 5, 40, 300, 767, 1000]
    let refs = [
        Ref(text: peq, phase: .minimum, desc: "parametric EQ, 7 filters, preamp -6.4 dB", n: 2048, gain: -805,
            h: [3.957992735899790e-01, 2.144231318058200e-03, 2.326095788804200e-02, -1.886152578032229e-02, 2.835574440061517e-03, 4.185778953536756e-05, 4.850447962319353e-06, 7.484679794586365e-07],
            s: [32766, 32766, 178, 178, 1926, 1926], e: 1.621085540119421e-01),
        Ref(text: peq, phase: .linear, desc: "parametric EQ, 7 filters, preamp -6.4 dB", n: 1535, gain: -798,
            h: [9.868725920859342e-12, 3.965191442882153e-11, 8.960861476091224e-11, 3.629738988557630e-10, 1.826388781998226e-08, -1.299365350365618e-05, 3.989919641544065e-01, 7.958021324920366e-05],
            s: [0, 0, 0, 0, 0, 0], e: 1.620800077778028e-01),
        Ref(text: geq, phase: .minimum, desc: "graphic EQ, 8 points", n: 2048, gain: -371,
            h: [6.518896648145731e-01, 3.495056445782101e-01, -4.530636188063515e-02, 5.188413869516804e-02, -2.036911880661884e-03, 1.525912340117233e-04, 7.404694144067152e-05, -4.415373312622687e-05],
            s: [32743, 32743, 17555, 17555, -2276, -2276], e: 6.008228363794343e-01),
        Ref(text: geq, phase: .linear, desc: "graphic EQ, 8 points", n: 1535, gain: -291,
            h: [1.363618970459296e-10, 5.181099489668275e-10, 1.144529597130953e-09, 5.093489664430646e-09, 1.421422586184912e-07, 2.691372861022106e-05, 7.148220728469425e-01, -5.040696133771190e-04],
            s: [0, 0, 0, 0, 0, 0], e: 6.007044244612884e-01),
        Ref(text: csv, phase: .minimum, desc: "response, 6 points", n: 2048, gain: -28,
            h: [9.677953519604776e-01, 1.613806658096276e-01, -2.398265189674237e-01, 1.274018673488564e-01, 4.904921248945158e-03, 3.674776736232179e-04, 1.377398195411052e-06, -2.714416723824364e-05],
            s: [32752, 32752, 5461, 5461, -8116, -8116], e: 1.068249739472821e+00),
        Ref(text: csv, phase: .linear, desc: "response, 6 points", n: 1535, gain: 0,
            h: [-1.559532324843457e-11, -8.430429696484616e-11, -1.604632244651844e-10, -3.199366706770004e-10, 5.153820299728278e-10, 2.401512487266348e-05, 9.998396696805529e-01, 2.074913119697619e-04],
            s: [0, 0, 0, 0, 0, 0], e: 1.068212263311869e+00),
    ]
    for r in refs {
        guard let resp = try? IrDesign.parseResponse(r.text) else { check(false, "parse \(r.desc)"); continue }
        let h = IrDesign.design(resp, phase: r.phase)
        let q = IrDesign.quantise([h, h])
        let worst = zip(pick, r.h).map { abs(h[$0.0] - $0.1) }.max() ?? 1
        let e = h.reduce(0) { $0 + $1 * $1 }
        check(resp.desc == r.desc && h.count == r.n && worst < 1e-9 && abs(e - r.e) < 1e-9 && q.gain == r.gain
              && Array(q.samples.prefix(6)) == r.s, "IR design \(r.desc) \(r.phase.rawValue): taps \(h.count), worst \(worst), gain \(q.gain)")
    }
    check(IrDesign.crc32(Array("123456789".utf8)) == 0xCBF4_3926, "CRC-32")
    // a 24-bit stereo WAV
    var w: [UInt8] = Array("RIFF".utf8) + [0, 0, 0, 0] + Array("WAVEfmt ".utf8) + [16, 0, 0, 0, 1, 0, 2, 0]
    w += [0x80, 0xBB, 0, 0, 0, 0, 0, 0, 6, 0, 24, 0] + Array("data".utf8) + [12, 0, 0, 0]
    w += [0x00, 0x00, 0x40, 0x00, 0x00, 0xC0, 0xFF, 0xFF, 0x7F, 0x01, 0x00, 0x80]
    if let r = try? IrDesign.readWav(w) {
        check(r.rate == 48000 && r.channels.count == 2 && r.channels[0] == [0.5, 8_388_607.0 / 8_388_608] && r.channels[1] == [-0.5, -1 + 1.0 / 8_388_608],
              "WAV read: \(r.channels)")
    } else { check(false, "WAV read") }
    check(IrDesign.usableTaps(kind: 3, fs: 96000, n: 12000) == 4523 && IrDesign.usableTaps(kind: 1, fs: 48000, n: 2048) == 2048,
          "usable taps")
    let h = IrDesign.header(kind: 3, taps: 4523, gain: -81, fs: 96000, name: "Room 96k")
    check(h.count == 24 && h[0] == 3 && h[1] == 4 && h[4] == 0xAB && h[5] == 0x11 && h[6] == 0xAF && h[7] == 0xFF && h[9] == 0x77 && h[10] == 1
          && String(decoding: h[12..<20], as: UTF8.self) == "Room 96k", "IR header bytes")
    let slots = IrSlot.parse([1 | 2 << 8 | 1 << 16, 2048, 48000, UInt32(bitPattern: -805), 0x7473_6554, 0x0051_4520, 0, 0x1234] + [UInt32](repeating: 0, count: 24))
    check(slots.count == 4 && slots[0].valid && slots[0].name == "Test EQ" && slots[0].gain == -805 && !slots[1].valid, "slot listing: \(slots[0])")
}

if CommandLine.arguments.count > 1 {
    runSim(CommandLine.arguments[1])
} else {
    print("(no fw_sim given: skipping the firmware round trips)")
}
print("\(passed) passed, \(failed) failed")
exit(failed == 0 ? 0 : 1)
