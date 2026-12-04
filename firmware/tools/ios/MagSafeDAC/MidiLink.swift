// CoreMIDI transport: finds MIDI devices with an input and an output, sends SysEx to one, and hands
// back every SysEx message that comes in. The DAC shows up as a class-compliant USB MIDI device
// (firmware 3.3), so this needs no entitlement and no permission prompt.
import Foundation
import CoreMIDI

/// One device's input and output (a CoreMIDI entity with a source and a destination).
struct MidiPortPair: Identifiable, Hashable {
    let id: String
    let name: String
    let source: MIDIEndpointRef
    let destination: MIDIEndpointRef

    /// Our DAC names itself "MagSafe Hi-Fi DAC" (ports "DIY Audio MIDI In / Out"); try those first.
    var looksLikeDac: Bool {
        let n = name.lowercased()
        return n.contains("magsafe") || n.contains("diy audio") || n.contains("hi-fi dac")
    }
}

enum MidiError: Error, LocalizedError {
    case os(String, OSStatus)
    var errorDescription: String? {
        switch self {
        case let .os(what, st): return "\(what) failed (CoreMIDI error \(st))"
        }
    }
}

final class MidiLink {
    private var client = MIDIClientRef()
    private var inPort = MIDIPortRef()
    private var outPort = MIDIPortRef()
    private var connected: Set<MIDIEndpointRef> = []
    private let lock = NSLock()
    private var assembler = UMPAssembler()

    /// Every SysEx message received (F0 ... F7), on a CoreMIDI thread.
    var onSysEx: (@Sendable ([UInt8]) -> Void)?
    /// MIDI devices came or went.
    var onSetupChanged: (@Sendable () -> Void)?

    init() throws {
        var st = MIDIClientCreateWithBlock("DAC Control" as CFString, &client) { [weak self] note in
            switch note.pointee.messageID {
            case .msgSetupChanged, .msgObjectAdded, .msgObjectRemoved:
                self?.onSetupChanged?()
            default:
                break
            }
        }
        guard st == noErr else { throw MidiError.os("MIDIClientCreate", st) }
        st = MIDIInputPortCreateWithProtocol(client, "DAC Control in" as CFString, ._1_0, &inPort) { [weak self] list, _ in
            self?.receive(list)
        }
        guard st == noErr else { throw MidiError.os("MIDIInputPortCreate", st) }
        st = MIDIOutputPortCreate(client, "DAC Control out" as CFString, &outPort)
        guard st == noErr else { throw MidiError.os("MIDIOutputPortCreate", st) }
    }

    deinit {
        MIDIClientDispose(client)
    }

    // ------------------------------------------------------------------ devices

    private static func string(_ obj: MIDIObjectRef, _ key: CFString) -> String? {
        var s: Unmanaged<CFString>?
        guard MIDIObjectGetStringProperty(obj, key, &s) == noErr, let v = s else { return nil }
        return v.takeRetainedValue() as String
    }

    private static func integer(_ obj: MIDIObjectRef, _ key: CFString) -> Int32? {
        var v: Int32 = 0
        guard MIDIObjectGetIntegerProperty(obj, key, &v) == noErr else { return nil }
        return v
    }

    /// The online devices that can both send and receive, most DAC-like first.
    func pairs() -> [MidiPortPair] {
        var out: [MidiPortPair] = []
        for d in 0..<MIDIGetNumberOfDevices() {
            let dev = MIDIGetDevice(d)
            if MidiLink.integer(dev, kMIDIPropertyOffline) == 1 { continue }
            let devName = MidiLink.string(dev, kMIDIPropertyName) ?? "MIDI device"
            for e in 0..<MIDIDeviceGetNumberOfEntities(dev) {
                let ent = MIDIDeviceGetEntity(dev, e)
                guard MIDIEntityGetNumberOfSources(ent) > 0, MIDIEntityGetNumberOfDestinations(ent) > 0 else { continue }
                let src = MIDIEntityGetSource(ent, 0), dst = MIDIEntityGetDestination(ent, 0)
                if MidiLink.integer(src, kMIDIPropertyOffline) == 1 { continue }
                let entName = MidiLink.string(ent, kMIDIPropertyName) ?? ""
                let name = entName.isEmpty || entName == devName ? devName : "\(devName) (\(entName))"
                let uid = MidiLink.integer(src, kMIDIPropertyUniqueID) ?? Int32(truncatingIfNeeded: src)
                out.append(MidiPortPair(id: "\(uid)", name: name, source: src, destination: dst))
            }
        }
        return out.filter { $0.looksLikeDac } + out.filter { !$0.looksLikeDac }
    }

    /// Listen to exactly these sources.
    func listen(to sources: [MIDIEndpointRef]) {
        let want = Set(sources)
        for s in connected.subtracting(want) {
            MIDIPortDisconnectSource(inPort, s)
        }
        for s in want.subtracting(connected) {
            MIDIPortConnectSource(inPort, s, nil)
        }
        connected = want
    }

    // ------------------------------------------------------------------ data

    /// Send one SysEx message (F0 ... F7) as UMP SysEx7 packets; CoreMIDI turns them into a
    /// MIDI 1.0 byte stream for the USB device.
    func send(_ sx: [UInt8], to dest: MIDIEndpointRef) -> OSStatus {
        let words = SysEx.ump(sx)
        let size = 1024 + words.count * 16
        let raw = UnsafeMutableRawPointer.allocate(byteCount: size, alignment: 8)
        defer { raw.deallocate() }
        let list = raw.bindMemory(to: MIDIEventList.self, capacity: 1)
        var packet = MIDIEventListInit(list, ._1_0)
        var i = 0
        while i + 1 < words.count {
            var pair: [UInt32] = [words[i], words[i + 1]]
            let next: UnsafeMutablePointer<MIDIEventPacket>? = MIDIEventListAdd(list, size, packet, 0, 2, &pair)
            guard let next else { return -1 }
            packet = next
            i += 2
        }
        return MIDISendEventList(outPort, dest, list)
    }

    private func receive(_ list: UnsafePointer<MIDIEventList>) {
        let offset = MemoryLayout<MIDIEventPacket>.offset(of: \MIDIEventPacket.words) ?? 12
        var done: [[UInt8]] = []
        lock.lock()
        for packet in list.unsafeSequence() {
            let n = min(Int(packet.pointee.wordCount), 64)
            let base = (UnsafeRawPointer(packet) + offset).assumingMemoryBound(to: UInt32.self)
            done += assembler.feed(UnsafeBufferPointer(start: base, count: n))
        }
        lock.unlock()
        if let cb = onSysEx {
            for m in done { cb(m) }
        }
    }
}
