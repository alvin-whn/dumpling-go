// SPDX-License-Identifier: Apache-2.0
import Foundation

enum BLELanguage: String, Hashable, Sendable {
    case mandarin = "zh-CN"
    case english = "en-US"
    case japanese = "ja-JP"
    case korean = "ko-KR"

    var localeIdentifier: String { rawValue }

    fileprivate init?(targetCode: UInt8) {
        switch targetCode {
        case 0: self = .english
        case 1: self = .japanese
        case 2: self = .korean
        default: return nil
        }
    }
}

enum BLESourceDirection: UInt8, Hashable, Sendable {
    case mandarin = 0
    case selectedLanguage = 1
    case automatic = 2
}

struct BLETurn: Hashable, Sendable {
    let id: UInt16
    let connectionID: UUID
    let source: BLELanguage
    let target: BLELanguage
    let direction: BLESourceDirection
    private let token = UUID()

    var isAutomatic: Bool { direction == .automatic }

    init(id: UInt16, connectionID: UUID, source: BLELanguage, target: BLELanguage, direction: BLESourceDirection) {
        self.id = id
        self.connectionID = connectionID
        self.source = source
        self.target = target
        self.direction = direction
    }
}

struct BLEAudioTurn: Sendable {
    let turn: BLETurn
    let pcm: [Int16]
    var sampleRate: Int { BLEWire.sampleRate }
}

enum BLETurnOutcome: Equatable, Sendable {
    case done
    case cancelled(String)
}

struct BLEDeviceInfo: Equatable, Sendable {
    let major: UInt8
    let minor: UInt8
    let maximumValueLength: Int
    let capabilities: UInt16

    var requiresEncryption: Bool { capabilities & 0x0001 != 0 }
    var supportsAutomaticSource: Bool { capabilities & 0x0002 != 0 }
    var supportsClockSync: Bool { capabilities & 0x0200 != 0 }
}

enum BLEWireError: LocalizedError, Equatable {
    case incompatible
    case invalidControl
    case invalidAudio
    case missingAudio
    case invalidText
    case playbackTooLong
    case invalidTurn
    case unavailable

    var errorDescription: String? {
        switch self {
        case .incompatible: return "挂件的蓝牙协议版本不兼容。"
        case .invalidControl: return "挂件控制消息的格式不正确。"
        case .invalidAudio: return "音频格式不正确。"
        case .missingAudio: return "录音传输不完整，请重新录音。"
        case .invalidText: return "原文和译文都需要有可传送的内容。"
        case .playbackTooLong: return "播报超过挂件可接收的长度。"
        case .invalidTurn: return "这轮对话已经结束。"
        case .unavailable: return "挂件尚未就绪。"
        }
    }
}

enum BLEWire {
    static let service = "f1c5e400-10a7-41f1-8d4d-2d1dec5a1760"
    static let info = "f1c5e400-10a7-41f1-8d4d-2d1dec5a1761"
    static let control = "f1c5e400-10a7-41f1-8d4d-2d1dec5a1762"
    static let audioUp = "f1c5e400-10a7-41f1-8d4d-2d1dec5a1763"
    static let audioDown = "f1c5e400-10a7-41f1-8d4d-2d1dec5a1764"
    static let version: UInt8 = 1
    static let sampleRate = 16_000
    static let minimumValueLength = 20
    static let maximumValueLength = 244
    static let maximumRecordingFrames = 600
    static let maximumPlaybackFrames = 1_200
    static let maximumTextBytes = 512
    static let audioHeader = 5

    enum Notice: Equatable {
        case hello(maximumValueLength: Int)
        case helloRejected(version: UInt8)
        case begin(id: UInt16, source: BLELanguage, target: BLELanguage, direction: BLESourceDirection)
        case captureEnd(id: UInt16, frameCount: Int)
        case playbackCredit(id: UInt16, limit: Int)
        case cancelled(id: UInt16, reason: UInt8)
        case done(id: UInt16)
        case clockRequest
    }

    static func deviceInfo(_ data: Data) throws -> BLEDeviceInfo {
        let bytes = Array(data)
        guard bytes.count == 8, bytes[0] == 0x4a, bytes[1] == 0x5a, bytes[2] == version else {
            throw BLEWireError.incompatible
        }
        let length = Int(word(bytes, 4))
        guard (minimumValueLength...maximumValueLength).contains(length), word(bytes, 6) & 1 != 0 else {
            throw BLEWireError.incompatible
        }
        return BLEDeviceInfo(major: bytes[2], minor: bytes[3], maximumValueLength: length, capabilities: word(bytes, 6))
    }

    static func notice(_ data: Data) throws -> Notice {
        let bytes = Array(data)
        guard let opcode = bytes.first else { throw BLEWireError.invalidControl }
        switch opcode {
        case 0x81:
            guard bytes.count == 9, bytes[1] == version, bytes[2] == 1,
                  Int(word(bytes, 5)) == sampleRate, Int(word(bytes, 7)) == IMAADPCM.samplesPerFrame,
                  (minimumValueLength...maximumValueLength).contains(Int(word(bytes, 3))) else {
                throw BLEWireError.incompatible
            }
            return .hello(maximumValueLength: Int(word(bytes, 3)))
        case 0x87:
            guard bytes.count == 2 else { throw BLEWireError.invalidControl }
            return .helloRejected(version: bytes[1])
        case 0x82:
            guard bytes.count == 5, word(bytes, 1) != 0,
                  let language = BLELanguage(targetCode: bytes[3]),
                  let direction = BLESourceDirection(rawValue: bytes[4]) else {
                throw BLEWireError.invalidControl
            }
            let mandarinSource = direction != .selectedLanguage
            return .begin(id: word(bytes, 1), source: mandarinSource ? .mandarin : language,
                          target: mandarinSource ? language : .mandarin, direction: direction)
        case 0x83, 0x85:
            guard bytes.count == 5, word(bytes, 1) != 0 else { throw BLEWireError.invalidControl }
            let count = Int(word(bytes, 3))
            if opcode == 0x83 {
                guard (1...maximumRecordingFrames).contains(count) else { throw BLEWireError.invalidControl }
                return .captureEnd(id: word(bytes, 1), frameCount: count)
            }
            guard (1...maximumPlaybackFrames).contains(count) else { throw BLEWireError.invalidControl }
            return .playbackCredit(id: word(bytes, 1), limit: count)
        case 0x84:
            guard bytes.count == 4, word(bytes, 1) != 0 else { throw BLEWireError.invalidControl }
            return .cancelled(id: word(bytes, 1), reason: bytes[3])
        case 0x86:
            guard bytes.count == 3, word(bytes, 1) != 0 else { throw BLEWireError.invalidControl }
            return .done(id: word(bytes, 1))
        case 0x88:
            guard bytes.count == 1 else { throw BLEWireError.invalidControl }
            return .clockRequest
        default:
            throw BLEWireError.invalidControl
        }
    }

    static func word(_ bytes: [UInt8], _ offset: Int) -> UInt16 {
        UInt16(bytes[offset]) | (UInt16(bytes[offset + 1]) << 8)
    }

    static func littleEndian(_ word: UInt16) -> [UInt8] {
        [UInt8(truncatingIfNeeded: word), UInt8(word >> 8)]
    }

    static let hello = Data([0x01, version])

    static func helloRequest(automaticSource: Bool, clockSync: Bool = false) -> Data {
        let options: UInt8 = (automaticSource ? 0x01 : 0) | (clockSync ? 0x02 : 0)
        return options == 0 ? hello : Data([0x01, version, options])
    }

    static func uploadCredit(_ turn: UInt16) -> Data { command(0x02, turn, maximumRecordingFrames) }
    static func playbackBegin(_ turn: UInt16, frames: Int) throws -> Data {
        guard turn != 0 else { throw BLEWireError.invalidTurn }
        guard (1...maximumPlaybackFrames).contains(frames) else { throw BLEWireError.invalidAudio }
        return command(0x12, turn, frames)
    }
    static func cancel(_ turn: UInt16) -> Data { command(0x13, turn) }
    static func textOnly(_ turn: UInt16) -> Data { command(0x14, turn) }
    static func clockSync(unixSeconds: UInt32, offsetMinutes: Int16) -> Data? {
        guard (1_577_836_800..<4_102_444_800).contains(unixSeconds),
              (-720...840).contains(offsetMinutes) else { return nil }
        var bytes: [UInt8] = [0x15]
        bytes += littleEndian(UInt16(truncatingIfNeeded: unixSeconds))
        bytes += littleEndian(UInt16(unixSeconds >> 16))
        bytes += littleEndian(UInt16(bitPattern: offsetMinutes))
        return Data(bytes)
    }

    private static func command(_ opcode: UInt8, _ turn: UInt16, _ value: Int? = nil) -> Data {
        var bytes = [opcode] + littleEndian(turn)
        if let value { bytes += littleEndian(UInt16(value)) }
        return Data(bytes)
    }

    private static func textBytes(_ text: String) -> [UInt8] {
        var result: [UInt8] = []
        let normalized = text.replacingOccurrences(of: "\r\n", with: "\n").replacingOccurrences(of: "\r", with: "\n")
        for scalar in normalized.unicodeScalars {
            if (scalar.value < 0x20 && scalar != "\n" && scalar != "\t") || scalar.value == 0x7f { continue }
            let next = String(scalar).utf8
            guard result.count + next.count <= maximumTextBytes else { break }
            result.append(contentsOf: next)
        }
        return result
    }

    static func resultText(turn: UInt16, original: String, translated: String, maxValue: Int) throws -> [Data] {
        guard turn != 0 else { throw BLEWireError.invalidTurn }
        guard (7...maximumValueLength).contains(maxValue) else { throw BLEWireError.incompatible }
        let fields = [textBytes(original), textBytes(translated)]
        guard fields.allSatisfy({ !$0.isEmpty }) else { throw BLEWireError.invalidText }
        let prefix = littleEndian(turn)
        var lengths = [UInt8(0x10)] + prefix
        for field in fields { lengths += littleEndian(UInt16(field.count)) }
        var packets = [Data(lengths)]
        let payloadSize = maxValue - 6
        for (number, bytes) in fields.enumerated() {
            for offset in stride(from: 0, to: bytes.count, by: payloadSize) {
                let end = min(bytes.count, offset + payloadSize)
                let header = [UInt8(0x11)] + prefix + [UInt8(number)] + littleEndian(UInt16(offset))
                packets.append(Data(header + bytes[offset..<end]))
            }
        }
        return packets
    }
}

struct BLEAudioFragment {
    let turn: UInt16
    let frame: Int
    let offset: Int
    let bytes: [UInt8]

    init(_ value: Data) throws {
        let input = Array(value)
        guard (BLEWire.audioHeader + 1...BLEWire.maximumValueLength).contains(input.count) else {
            throw BLEWireError.invalidAudio
        }
        turn = BLEWire.word(input, 0)
        frame = Int(BLEWire.word(input, 2))
        offset = Int(input[4])
        bytes = Array(input.dropFirst(BLEWire.audioHeader))
        guard turn != 0, offset + bytes.count <= IMAADPCM.bytesPerFrame else { throw BLEWireError.invalidAudio }
    }
}

struct BLEAudioAssembly {
    private(set) var samples: [Int16] = []
    private(set) var expectedFrames: Int?
    private var pending: [UInt8] = []

    var frameCount: Int { samples.count / IMAADPCM.samplesPerFrame }
    var isComplete: Bool { expectedFrames == frameCount && pending.isEmpty }

    mutating func expect(_ frames: Int) throws {
        guard (1...BLEWire.maximumRecordingFrames).contains(frames),
              expectedFrames == nil || expectedFrames == frames,
              frames >= frameCount, frames > frameCount || pending.isEmpty else {
            throw BLEWireError.missingAudio
        }
        expectedFrames = frames
        samples.reserveCapacity(frames * IMAADPCM.samplesPerFrame)
    }

    mutating func append(_ fragment: BLEAudioFragment) throws {
        guard fragment.frame == frameCount, frameCount < (expectedFrames ?? BLEWire.maximumRecordingFrames),
              fragment.offset == pending.count else { throw BLEWireError.missingAudio }
        pending.append(contentsOf: fragment.bytes)
        if pending.count == IMAADPCM.bytesPerFrame {
            samples.append(contentsOf: try IMAADPCM.decode(pending))
            pending.removeAll(keepingCapacity: true)
        }
    }
}

struct BLEAudioOutput {
    private let frames: [[UInt8]]
    private(set) var limit = 0
    private var nextFrame = 0
    private var offset = 0

    var frameCount: Int { frames.count }
    var isComplete: Bool { nextFrame == frameCount }

    init(_ pcm: [Int16]) throws {
        let samples = IMAADPCM.samplesPerFrame
        guard !pcm.isEmpty else { throw BLEWireError.invalidAudio }
        guard pcm.count <= samples * BLEWire.maximumPlaybackFrames else { throw BLEWireError.playbackTooLong }
        frames = try stride(from: 0, to: pcm.count, by: samples).map { start in
            try IMAADPCM.encode(pcm[start..<min(start + samples, pcm.count)])
        }
    }

    mutating func grant(_ value: Int) throws {
        guard (1...frameCount).contains(value), value >= limit else { throw BLEWireError.invalidControl }
        limit = value
    }

    mutating func next(turn: UInt16, maxValue: Int) throws -> Data? {
        guard turn != 0 else { throw BLEWireError.invalidTurn }
        guard (BLEWire.audioHeader + 1...BLEWire.maximumValueLength).contains(maxValue) else {
            throw BLEWireError.incompatible
        }
        guard nextFrame < limit else { return nil }
        let end = min(IMAADPCM.bytesPerFrame, offset + maxValue - BLEWire.audioHeader)
        let prefix = BLEWire.littleEndian(turn) + BLEWire.littleEndian(UInt16(nextFrame)) + [UInt8(offset)]
        let packet = Data(prefix + frames[nextFrame][offset..<end])
        offset = end
        if offset == IMAADPCM.bytesPerFrame {
            nextFrame += 1
            offset = 0
        }
        return packet
    }
}
