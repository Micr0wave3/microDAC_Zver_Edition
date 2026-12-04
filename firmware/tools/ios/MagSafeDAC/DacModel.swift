// The app's state: finds the DAC on the MIDI port, polls its telemetry twice a second, and sends
// settings. The same flows as the control page (firmware/tools/webusb/index.html).
import Foundation
import SwiftUI
import CoreMIDI

enum DacError: Error, LocalizedError {
    case notConnected, timeout, send(OSStatus)
    var errorDescription: String? {
        switch self {
        case .notConnected: return "The DAC is not connected."
        case .timeout: return "The DAC did not answer."
        case let .send(st): return "Could not send to the DAC (CoreMIDI error \(st))."
        }
    }
}

struct Banner: Equatable, Identifiable {
    enum Kind { case info, warn, bad }
    let id = UUID()
    let text: String
    let kind: Kind
}

/// The hearing test in progress.
struct HearingRun: Equatable {
    static func == (a: HearingRun, b: HearingRun) -> Bool {
        a.token == b.token && a.ei == b.ei && a.fi == b.fi && a.canAnswer == b.canAnswer && a.label == b.label
            && a.stair.level == b.stair.level
    }
    let token = UUID()
    var ears: [String]
    var ei = 0
    var fi = 0
    var stair: Hearing.Staircase
    var atten: Int
    var hostVol: UInt32
    var canAnswer = false
    var label = ""
}

@MainActor
final class DacModel: ObservableObject {
    @Published private(set) var info: Info?
    @Published private(set) var tel: Telemetry?
    @Published private(set) var live = false
    @Published private(set) var portName = ""
    @Published private(set) var searching = false
    @Published private(set) var midiProblem: String?
    @Published var banner: Banner?

    // EQ editor
    @Published var bands: [Band] = Array(repeating: .empty, count: Eq.maxBands)
    @Published var preamp: Double = 0

    // hearing test and personal EQ
    @Published var thresholds: Hearing.Thresholds { didSet { save("thresholds", thresholds) } }
    @Published private(set) var hearing: HearingRun?
    @Published private(set) var hearingDone = false
    @Published var strength: Double = 50
    @Published var persBalance: Double = 0          // 0.5 dB steps, + = right louder

    // impulse responses (firmware 3.4)
    @Published private(set) var irSlots: [IrSlot] = []
    @Published private(set) var irProgress: Double?
    @Published private(set) var irDesigned: [Double]?
    @Published private(set) var irDesc = ""

    // self-measurement
    @Published private(set) var meas: MeasResult?
    @Published var measForce = false
    @Published var measCorrect = true

    /// Settings the DAC does not report back: what this app last sent.
    @Published private(set) var sent: [String: Int] { didSet { save("sent", sent) } }

    private struct Override { let value: Int; let at: Date }
    @Published private var overrides: [P: Override] = [:]

    private var link: MidiLink?
    private var pair: MidiPortPair?
    private var seq: UInt8 = 0
    private var waiters: [UInt8: CheckedContinuation<SysEx.Reply, Error>] = [:]
    private var busy = false
    private var queue: [CheckedContinuation<Void, Never>] = []
    private var pollTask: Task<Void, Never>?
    private var measSeen: UInt32 = .max
    private var bannerTask: Task<Void, Never>?
    private var searchRetries = 0

    init() {
        thresholds = DacModel.load("thresholds") ?? Hearing.Thresholds()
        sent = DacModel.load("sent") ?? [:]
    }

    // ------------------------------------------------------------------ persistence

    private func save<V: Encodable>(_ key: String, _ v: V) {
        if let d = try? JSONEncoder().encode(v) { UserDefaults.standard.set(d, forKey: "msdac." + key) }
    }

    private static func load<V: Decodable>(_ key: String) -> V? {
        guard let d = UserDefaults.standard.data(forKey: "msdac." + key) else { return nil }
        return try? JSONDecoder().decode(V.self, from: d)
    }

    // ------------------------------------------------------------------ banner

    func say(_ text: String, _ kind: Banner.Kind = .info, seconds: Double = 4) {
        let b = Banner(text: text, kind: kind)
        banner = b
        bannerTask?.cancel()
        bannerTask = Task { [weak self] in
            try? await Task.sleep(nanoseconds: UInt64(seconds * 1e9))
            if self?.banner?.id == b.id { self?.banner = nil }
        }
    }

    // ------------------------------------------------------------------ connection

    func start() {
        if link == nil {
            do {
                let l = try MidiLink()
                l.onSysEx = { [weak self] sx in
                    Task { @MainActor in self?.received(sx) }
                }
                l.onSetupChanged = { [weak self] in
                    Task { @MainActor in await self?.setupChanged() }
                }
                link = l
                midiProblem = nil
            } catch {
                midiProblem = error.localizedDescription
                return
            }
        }
        Task { await search() }
    }

    /// Back in the foreground: poll right away, and look again if the DAC went quiet.
    func resume() {
        if pair == nil { Task { await search() } } else { startPolling() }
    }

    private func setupChanged() async {
        guard let link else { return }
        searchRetries = 0
        if let p = pair, !link.pairs().contains(where: { $0.source == p.source }) {
            lost()
        }
        if pair == nil { await search() }
    }

    func search() async {
        guard let link, !searching, pair == nil else { return }
        searching = true
        defer { searching = false }
        let all = link.pairs()
        link.listen(to: all.map { $0.source })
        for p in all {
            pair = p
            if let r = try? await request(DC.info, timeout: 0.4), r.status == 0, let i = Info.parse(r.data) {
                searchRetries = 0
                info = i
                portName = p.name
                live = true
                measSeen = .max
                startPolling()
                await readEq()
                if i.proto < 2 { say("Firmware \(i.fwString): most of this app needs 3.3 or later.", .warn, seconds: 8) }
                else if i.proto < 3 { say("Firmware \(i.fwString): effects, calls and games need 3.4.", .warn, seconds: 6) }
                await readIrSlots()
                return
            }
            pair = nil
        }
        link.listen(to: [])
        info = nil
        live = false
        // a DAC that was only just plugged in can show its MIDI port a moment before it answers
        if all.contains(where: { $0.looksLikeDac }) && searchRetries < 3 {
            searchRetries += 1
            Task { [weak self] in
                try? await Task.sleep(nanoseconds: 1_500_000_000)
                await self?.search()
            }
        }
    }

    private func lost() {
        pollTask?.cancel()
        pollTask = nil
        pair = nil
        info = nil
        tel = nil
        live = false
        portName = ""
        if hearing != nil { hearing = nil }
        for (_, c) in waiters { c.resume(throwing: DacError.notConnected) }
        waiters.removeAll()
    }

    var connected: Bool { pair != nil && info != nil }

    private func startPolling() {
        pollTask?.cancel()
        pollTask = Task { [weak self] in
            var misses = 0
            while !Task.isCancelled {
                guard let self else { return }
                misses = await self.pollOnce() ? 0 : misses + 1
                if misses >= 4 {
                    self.lost()
                    await self.search()
                    return
                }
                try? await Task.sleep(nanoseconds: 500_000_000)
            }
        }
    }

    private func pollOnce() async -> Bool {
        guard let info else { return false }
        guard let r = try? await request(DC.telemetry, timeout: 0.6), r.status == 0,
              let t = Telemetry(bytes: r.data, info: info) else {
            live = false
            return false
        }
        tel = t
        live = true
        await checkMeasurement(t)
        return true
    }

    /// A quick extra poll after a change, so the controls catch up.
    private func pollSoon() {
        Task { [weak self] in
            try? await Task.sleep(nanoseconds: 150_000_000)
            _ = await self?.pollOnce()
        }
    }

    // ------------------------------------------------------------------ requests

    private func acquire() async {
        if !busy { busy = true; return }
        await withCheckedContinuation { queue.append($0) }
    }

    private func release() {
        if queue.isEmpty { busy = false } else { queue.removeFirst().resume() }
    }

    private func received(_ sx: [UInt8]) {
        guard let r = SysEx.parseReply(sx), let c = waiters.removeValue(forKey: r.seq) else { return }
        c.resume(returning: r)
    }

    /// One request and its reply (requests go one at a time).
    func request(_ req: UInt8, _ value: UInt16 = 0, _ index: UInt16 = 0, _ data: [UInt8] = [],
                 timeout: Double = 0.5) async throws -> SysEx.Reply {
        await acquire()
        defer { release() }
        guard let link, let pair else { throw DacError.notConnected }
        seq = (seq &+ 1) & 0x7F
        let s = seq
        let sx = SysEx.request(seq: s, req: req, value: value, index: index, data: data)
        return try await withCheckedThrowingContinuation { (c: CheckedContinuation<SysEx.Reply, Error>) in
            waiters[s] = c
            let st = link.send(sx, to: pair.destination)
            if st != noErr {
                waiters[s] = nil
                c.resume(throwing: DacError.send(st))
                return
            }
            Task { [weak self] in
                try? await Task.sleep(nanoseconds: UInt64(timeout * 1e9))
                if let w = self?.waiters.removeValue(forKey: s) { w.resume(throwing: DacError.timeout) }
            }
        }
    }

    /// A host-to-DAC request, tried again while the DAC's command queue is full.
    @discardableResult
    func send(_ req: UInt8, _ value: UInt16 = 0, _ index: UInt16 = 0, _ data: [UInt8] = []) async -> Bool {
        for _ in 0..<6 {
            do {
                let r = try await request(req, value, index, data)
                if r.status == SysEx.Status.ok.rawValue { return true }
                if r.status != SysEx.Status.refused.rawValue { break }
            } catch DacError.notConnected {
                break
            } catch {}
            try? await Task.sleep(nanoseconds: 30_000_000)
        }
        say("The DAC did not take request \(String(req, radix: 16)).", .bad)
        return false
    }

    @discardableResult
    func setNow(_ p: P, _ v: Int) async -> Bool {
        overrides[p] = Override(value: v, at: Date())
        let ok = await send(DC.param, p.rawValue, UInt16(bitPattern: Int16(clamping: v)))
        pollSoon()
        return ok
    }

    func set(_ p: P, _ v: Int) {
        Task { await setNow(p, v) }
    }

    /// For settings the DAC doesn't report: send, and remember what was sent.
    func setRemembered(_ p: P, _ key: String, _ v: Int) {
        sent[key] = v
        set(p, v)
    }

    func remembered(_ key: String, _ fallback: Int?) -> Int? { sent[key] ?? fallback }

    /// A control's value: what was just sent (for a moment), else what the DAC reports.
    func value(_ p: P, _ reported: Int?) -> Int? {
        if let o = overrides[p], Date().timeIntervalSince(o.at) < 1.5 { return o.value }
        return reported
    }

    func action(_ a: UInt16, _ arg: UInt16 = 0) {
        Task { await send(DC.action, a, arg) }
    }

    // ------------------------------------------------------------------ decoded state

    var prof: Prof? { tel?.prof }
    func profFlag(_ bit: Int) -> Int? { prof.map { $0.flag(bit) } }
    var fs: Double { Double(tel?[T.fs] ?? 0) }

    // ------------------------------------------------------------------ EQ

    func readEq() async {
        guard let r = try? await request(DC.eq), r.status == 0 else { return }
        let w = words(r.data)
        guard w.count >= 2 else { return }
        let n = Int(w[0]), nb = (w.count - 2) / 4
        preamp = Double(s32(w[1])) / 10
        for i in 0..<Eq.maxBands {
            if i < min(n, nb) {
                let o = 2 + 4 * i
                bands[i] = Band(type: BandType(rawValue: Int(w[o])) ?? .off, freq: Double(w[o + 1]),
                                gain: Double(s32(w[o + 2])) / 10, q: Double(w[o + 3]) / 1000)
            } else {
                bands[i] = .empty
            }
        }
    }

    func sendEq() async {
        let used = bands.filter { $0.type != .off }
        for (i, b) in used.enumerated() {
            guard await send(DC.band, 0, 0, b.request(index: i)) else { return }
        }
        await setNow(.customPreamp, Int((min(0, preamp) * 10).rounded()))
        await setNow(.customCount, used.count)
        await setNow(.eq, 5)
        say("Custom EQ sent: \(used.count) band\(used.count == 1 ? "" : "s").")
        await readEq()
    }

    func clearEq() {
        bands = Array(repeating: .empty, count: Eq.maxBands)
        preamp = 0
    }

    func importAutoEq(_ text: String) {
        let r = Eq.parseAutoEq(text)
        guard !r.bands.isEmpty else { say("No filters found in that text.", .warn); return }
        for i in 0..<Eq.maxBands { bands[i] = i < r.bands.count ? r.bands[i] : .empty }
        preamp = min(0, r.preamp)
        say("\(r.bands.count) filters put into the table. Check them, then send.")
    }

    // ------------------------------------------------------------------ hearing test

    func hearingStart(_ which: String) async {
        guard let t = tel else { say("Connect the DAC first.", .warn); return }
        guard t.stat(0) else { say("Plug the headphones in first.", .warn); return }
        let ears = which == "LR" ? ["L", "R"] : [which]
        let maxLevel = Hearing.maxLevel(limitDb: t.prof.limDb, limitThresholdCdb: s32(t[T.limThr]))
        let run = HearingRun(ears: ears, stair: Hearing.Staircase(maxLevel: maxLevel), atten: Int(t[T.dacVol] & 255),
                             hostVol: t[T.hostVol])
        var th = thresholds
        th.atten = run.atten
        for e in ears {
            if e == "L" { th.left = Array(repeating: nil, count: 8) } else { th.right = Array(repeating: nil, count: 8) }
        }
        thresholds = th
        hearing = run
        hearingDone = false
        await setNow(.genMode, 0)
        await setNow(.genLevel, -120)
        await setNow(.genFreq, Int(Eq.persHz[Hearing.order[0]]))
        await setNow(.genCh, ears[0] == "L" ? 1 : 2)
        await setNow(.genMode, 7)
        await hearingPresent(again: false)
    }

    func hearingStop() async {
        hearing = nil
        await setNow(.genMode, 0)
    }

    func hearingPresent(again: Bool) async {
        guard var h = hearing else { return }
        let token = h.token
        if let t = tel, t[T.hostVol] != h.hostVol {
            say("The volume changed during the test: the results won't match. Put it back, or start again.", .warn, seconds: 6)
        }
        let fi = Hearing.order[h.fi], ear = h.ears[h.ei]
        h.canAnswer = false
        h.label = "\(ear == "L" ? "left" : "right") ear, \(Int(Eq.persHz[fi])) Hz" + (again ? " (again)" : "")
        hearing = h
        await setNow(.genLevel, Int(h.stair.level.rounded()))
        try? await Task.sleep(nanoseconds: UInt64((0.3 + Double.random(in: 0...0.7)) * 1e9))
        guard hearing?.token == token else { return }
        await setNow(.genTrigger, 1)
        try? await Task.sleep(nanoseconds: 1_300_000_000)
        guard hearing?.token == token else { return }
        hearing?.canAnswer = true
    }

    func hearingAnswer(_ heard: Bool) async {
        guard var h = hearing, h.canAnswer else { return }
        h.canAnswer = false
        if let result = h.stair.answer(heard) {
            let ear = h.ears[h.ei], fi = Hearing.order[h.fi]
            let v = result.map { $0 - Double(h.atten) / 2 }          // re the DAC at 0 dB
            if ear == "L" { thresholds.left[fi] = v } else { thresholds.right[fi] = v }
            h.fi += 1
            if h.fi >= Hearing.order.count {
                h.fi = 0
                h.ei += 1
                if h.ei >= h.ears.count {
                    await hearingStop()
                    hearingDone = true
                    return
                }
            }
            h.stair = Hearing.Staircase(maxLevel: h.stair.maxLevel)
            hearing = h
            await setNow(.genFreq, Int(Eq.persHz[Hearing.order[h.fi]]))
            await setNow(.genCh, h.ears[h.ei] == "L" ? 1 : 2)
        } else {
            hearing = h
        }
        await hearingPresent(again: false)
    }

    var persGains: (left: [Double], right: [Double])? { thresholds.gains(strength: strength / 100) }

    func persSend() async {
        guard let g = persGains else { return }
        if await send(DC.pers, 0, 0, Hearing.persRequest(gains: g, balanceHalfDb: Int(persBalance))) {
            say("Personal EQ sent and switched on.")
            pollSoon()
        }
    }

    var persOn: Bool? {
        if let o = overrides[.pers], Date().timeIntervalSince(o.at) < 1.5 { return o.value != 0 }
        return tel?.tile0(T0.pers).map { $0 & 1 == 1 }
    }

    // ------------------------------------------------------------------ impulse responses (firmware 3.4)

    var irSelected: Int? {
        guard let w = tel?.tile0(T0.ir) else { return nil }
        let s = Int(w >> 4 & 15)
        return s == 15 ? nil : s
    }

    func readIrSlots() async {
        guard let info, info.proto >= 3, let r = try? await request(DC.block, 3, 0, [], timeout: 0.6), r.status == 0 else { return }
        irSlots = IrSlot.parse(words(r.data))
    }

    func irSelect(_ slot: Int?) async {
        await send(DC.ir, DIR.select, UInt16(slot ?? 0xFFFF))
        try? await Task.sleep(nanoseconds: 300_000_000)
        _ = await pollOnce()
        await readIrSlots()
    }

    func irDelete(_ slot: Int) async {
        await send(DC.ir, DIR.delete, UInt16(slot))
        try? await Task.sleep(nanoseconds: 300_000_000)
        _ = await pollOnce()
        await readIrSlots()
    }

    /// AutoEQ text into a filter (kept for the plot and the upload).
    func irDesign(_ text: String, phase: IrDesign.Phase) -> Bool {
        do {
            let r = try IrDesign.parseResponse(text)
            irDesigned = IrDesign.design(r, phase: phase)
            irDesc = r.desc + ", \(irDesigned!.count) taps, " + (phase == .linear ? "16 ms delay" : "no delay")
            return true
        } catch {
            irDesigned = nil
            irDesc = ""
            say(error.localizedDescription, .warn)
            return false
        }
    }

    /// 16-bit taps into a slot, checked by the DAC, then in use.
    func irUpload(slot: Int, kind: Int, fs: Int, q: IrDesign.Quantised, taps: Int, name: String) async {
        guard connected else { say("Connect the DAC first.", .warn); return }
        let bytes = IrDesign.bytes(q.samples)
        irProgress = 0
        defer { irProgress = nil }
        guard await send(DC.ir, DIR.begin, UInt16(slot), IrDesign.header(kind: kind, taps: taps, gain: q.gain, fs: fs, name: name)) else { return }
        var off = 0
        while off < q.samples.count {
            let end = min(off + 32, q.samples.count)
            guard await send(DC.ir, DIR.data, UInt16(off), Array(bytes[(2 * off)..<(2 * end)])) else { return }
            off = end
            irProgress = Double(off) / Double(q.samples.count)
        }
        let c = IrDesign.crc32(bytes)
        guard await send(DC.ir, DIR.end, 0, [UInt8(c & 255), UInt8(c >> 8 & 255), UInt8(c >> 16 & 255), UInt8(c >> 24)]) else { return }
        for _ in 0..<40 {
            try? await Task.sleep(nanoseconds: 150_000_000)
            _ = await pollOnce()
            guard let w = tel?.tile0(T0.ir) else { continue }
            let state = Int(w >> 8 & 15), res = Int(w >> 12 & 15)
            if state == 0 && res != 0 {
                if res != 1 {
                    say("The DAC refused it: " + Names.irResults[min(res, Names.irResults.count - 1)] + ".", .bad)
                    await readIrSlots()
                    return
                }
                await irSelect(slot)
                say("Slot \(slot) written and in use.")
                return
            }
        }
        say("No answer from the DAC about the upload.", .bad)
    }

    func irSendDesigned(slot: Int, name: String) async {
        guard let h = irDesigned else { say("Design the filter first.", .warn); return }
        let q = IrDesign.quantise([h, h])
        await irUpload(slot: slot, kind: 1, fs: Int(IrDesign.fs), q: q, taps: h.count, name: name)
    }

    func irSendWav(_ data: [UInt8], room: Bool, slot: Int, name: String) async {
        do {
            let w = try IrDesign.readWav(data)
            let c = w.channels
            guard [1, 2, 4].contains(c.count) else { say("\(c.count) channels: 1, 2 or 4 please.", .warn); return }
            let kind = c.count == 4 ? 3 : (room ? 2 : 1)
            let paths = c.count == 1 ? [c[0], c[0]] : c
            let n = IrDesign.usableTaps(kind: kind, fs: w.rate, n: paths[0].count)
            let q = IrDesign.quantise(paths.map { Array($0.prefix(n)) })
            await irUpload(slot: slot, kind: kind, fs: w.rate, q: q, taps: n, name: name)
        } catch {
            say(error.localizedDescription, .warn)
        }
    }

    // ------------------------------------------------------------------ self-measurement

    func measureStart() {
        meas = nil
        measSeen = .max
        action(DA.measure, measForce ? 1 : 0)
    }

    func measureStop() { action(DA.measureAbort) }

    var measState: String {
        guard let t = tel else { return "—" }
        let m = t[T.meas], st = Int(m & 255), pr = Int(m >> 8 & 255)
        if st == 7, let r = meas, r.failed {
            return "failed: " + Names.measErrors[min(r.error, Names.measErrors.count - 1)]
        }
        return Names.measStates[min(st, 7)] + (st > 0 && st < 6 ? " — \(pr) %" : "")
    }

    private func checkMeasurement(_ t: Telemetry) async {
        let m = t[T.meas]
        guard m != measSeen else { return }
        measSeen = m
        let st = Int(m & 255)
        guard st == 6 || st == 7 else { return }
        guard let r = try? await request(DC.block, 1, 0, [], timeout: 0.6), r.status == 0,
              let res = MeasResult(words(r.data)) else {
            measSeen = .max
            return
        }
        if res.state != st { measSeen = .max }          // tile 0 had not published it yet: next poll
        meas = res
    }
}
