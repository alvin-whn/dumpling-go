// SPDX-License-Identifier: Apache-2.0
import Foundation

@main
enum BLEProtocolChecks {
    static func main() throws {
        try controlVectors()
        try codecVectors()
        try fragmentedTurn()
        try textVectors()
        print("BLE v1 vectors passed: authenticated device info, control packets, C codec parity, UTF-8 and flow-controlled audio.")
    }

    private static func bytes(_ hex: String) -> Data {
        Data(hex.split(whereSeparator: \.isWhitespace).map { UInt8($0, radix: 16)! })
    }

    private static func check(_ condition: Bool, _ name: String) {
        precondition(condition, name)
    }

    private static func rejects(_ expected: BLEWireError, _ operation: () throws -> Void) {
        do {
            try operation()
            preconditionFailure("Expected rejection: \(expected)")
        } catch {
            check((error as? BLEWireError) == expected, "Expected \(expected), got \(error)")
        }
    }

    private static func controlVectors() throws {
        let info = try BLEWire.deviceInfo(bytes("4a 5a 01 00 f4 00 01 00"))
        check(info == BLEDeviceInfo(major: 1, minor: 0, maximumValueLength: 244, capabilities: 0x0001), "Legacy Device Info")
        check(!info.supportsAutomaticSource && info.requiresEncryption, "Legacy capability bits")
        let automatic = try BLEWire.deviceInfo(bytes("4a 5a 01 00 f4 00 03 00"))
        check(automatic.supportsAutomaticSource && automatic.requiresEncryption, "Automatic capability bits")
        let clock = try BLEWire.deviceInfo(bytes("4a 5a 01 00 f4 00 03 02"))
        check(clock.supportsClockSync && !automatic.supportsClockSync, "Clock capability is separate from automatic direction")
        rejects(.incompatible) { _ = try BLEWire.deviceInfo(bytes("4a 5a 01 00 f4 00 00 00")) }
        check(BLEWire.hello == bytes("01 01"), "HELLO")
        check(BLEWire.helloRequest(automaticSource: info.supportsAutomaticSource) == bytes("01 01"), "Legacy HELLO")
        check(BLEWire.helloRequest(automaticSource: automatic.supportsAutomaticSource) == bytes("01 01 01"), "Automatic HELLO")
        check(BLEWire.helloRequest(automaticSource: true, clockSync: true) == bytes("01 01 03"), "Clock and automatic HELLO")
        check(BLEWire.helloRequest(automaticSource: false, clockSync: true) == bytes("01 01 02"), "Clock-only HELLO")
        check(try BLEWire.notice(bytes("81 01 01 14 00 80 3e 40 01")) == .hello(maximumValueLength: 20), "HELLO ACK")
        check(try BLEWire.notice(bytes("81 01 01 f4 00 80 3e 40 01")) == .hello(maximumValueLength: 244), "HELLO at MTU 247")
        check(try BLEWire.notice(bytes("87 01")) == .helloRejected(version: 1), "HELLO REJECT")
        check(try BLEWire.notice(bytes("82 05 01 00 00")) == .begin(id: 261, source: .mandarin, target: .english, direction: .mandarin), "EN outward")
        check(try BLEWire.notice(bytes("82 00 04 01 01")) == .begin(id: 1024, source: .japanese, target: .mandarin, direction: .selectedLanguage), "JA inward")
        check(try BLEWire.notice(bytes("82 01 00 02 01")) == .begin(id: 1, source: .korean, target: .mandarin, direction: .selectedLanguage), "KO inward")
        check(try BLEWire.notice(bytes("82 01 00 02 02")) == .begin(id: 1, source: .mandarin, target: .korean, direction: .automatic), "Automatic KO pair")
        check(try BLEWire.notice(bytes("83 05 01 58 02")) == .captureEnd(id: 261, frameCount: 600), "CAPTURE END")
        check(try BLEWire.notice(bytes("84 05 01 05")) == .cancelled(id: 261, reason: 5), "CANCELLED")
        check(try BLEWire.notice(bytes("85 05 01 b0 04")) == .playbackCredit(id: 261, limit: 1200), "PLAY CREDIT")
        check(try BLEWire.notice(bytes("86 05 01")) == .done(id: 261), "DONE")
        check(try BLEWire.notice(bytes("88")) == .clockRequest, "Clock request")
        check(BLEWire.clockSync(unixSeconds: 1_577_836_800, offsetMinutes: -330) == bytes("15 00 e1 0b 5e b6 fe"), "Clock UTC and negative offset")
        check(BLEWire.clockSync(unixSeconds: 1_577_836_800, offsetMinutes: 480) == bytes("15 00 e1 0b 5e e0 01"), "Clock positive offset")
        check(BLEWire.clockSync(unixSeconds: 4_102_444_800, offsetMinutes: 0) == nil, "Clock invalid date")
        check(BLEWire.clockSync(unixSeconds: 1_577_836_800, offsetMinutes: 841) == nil, "Clock invalid offset")
        check(BLEWire.uploadCredit(261) == bytes("02 05 01 58 02"), "UPLOAD CREDIT")
        check(try BLEWire.playbackBegin(261, frames: 1200) == bytes("12 05 01 b0 04"), "PLAY BEGIN")
        rejects(.invalidAudio) { _ = try BLEWire.playbackBegin(261, frames: -1) }
        check(BLEWire.cancel(261) == bytes("13 05 01"), "CANCEL")
        check(BLEWire.textOnly(261) == bytes("14 05 01"), "TEXT ONLY")
        for malformed in ["", "82 00 00 00 00", "82 01 00 03 00", "82 01 00 02 03", "83 01 00 59 02", "85 01 00 00 00", "88 00"] {
            rejects(.invalidControl) { _ = try BLEWire.notice(bytes(malformed)) }
        }
        rejects(.incompatible) { _ = try BLEWire.notice(bytes("81 01 02 f4 00 80 3e 40 01")) }
        rejects(.incompatible) { _ = try BLEWire.notice(bytes("81 01 01 f5 00 80 3e 40 01")) }
    }

    private static func codecVectors() throws {
        let zero = [UInt8](repeating: 0, count: 164)
        check(try IMAADPCM.decode(zero) == [Int16](repeating: 0, count: 320), "Decode silence")
        let dc: [UInt8] = [0xe8, 0x03, 0, 0] + [UInt8](repeating: 0, count: 160)
        check(try IMAADPCM.decode(dc) == [Int16](repeating: 1000, count: 320), "Decode positive predictor")
        let nibble: [UInt8] = [0, 0, 0, 0, 0x71] + [UInt8](repeating: 0, count: 159)
        check(Array(try IMAADPCM.decode(nibble).prefix(4)) == [0, 1, 12, 14], "Low nibble first")
        var bad = zero
        bad[2] = 89
        rejects(.invalidAudio) { _ = try IMAADPCM.decode(bad) }
        bad = zero
        bad[3] = 1
        rejects(.invalidAudio) { _ = try IMAADPCM.decode(bad) }
        bad = zero
        bad[163] = 0x10
        rejects(.invalidAudio) { _ = try IMAADPCM.decode(bad) }

        // Generated independently using the firmware jz_adpcm_encode function.
        let expected = Array(bytes("""
            c0 e0 34 00 43 33 43 43 33 24 24 33 ff 0e 00 00 01 01 11 11 ff 80 00 10 00 10 10 10 f1 0e 00 00
            00 10 10 10 f1 0f 00 00 00 00 01 10 01 df 00 00 00 10 10 01 11 ff 00 18 00 00 10 10 10 f1 0f 00
            00 00 00 01 10 f1 0d 00 00 00 01 01 11 11 ff 80 00 10 00 10 10 10 df 00 00 00 10 10 10 11 ff 00
            08 01 00 10 10 10 f1 0f 00 00 00 00 01 10 f1 0d 00 00 10 00 01 11 20 ff 80 00 10 00 10 10 10 df 00
            00 00 10 10 10 11 f1 8f 00 00 01 00 01 11 f1 0f 00 00 00 00 01 10 01 df 00 00 00 10 10 01 11 ff
            00 18 00
            """))
        let input = (0..<320).map { Int16(($0 * 973 % 16001) - 8000) }
        check(try IMAADPCM.encode(input[...]) == expected, "Firmware C encoder parity")
    }

    private static func fragmentedTurn() throws {
        let turn: UInt16 = 258
        let pcm = [Int16](repeating: 0, count: 321)
        var outgoing = try BLEAudioOutput(pcm)
        check(outgoing.frameCount == 2, "Pad the final frame")
        check(try outgoing.next(turn: turn, maxValue: 20) == nil, "No data before credit")
        rejects(.invalidControl) { try outgoing.grant(3) }
        try outgoing.grant(1)
        var firstPackets: [Data] = []
        while let packet = try outgoing.next(turn: turn, maxValue: 20) { firstPackets.append(packet) }
        check(firstPackets.map(\.count) == Array(repeating: 20, count: 10) + [19], "Default-MTU fragmentation")
        check(firstPackets[0].prefix(5) == bytes("02 01 00 00 00"), "First fragment header")
        check(firstPackets[10].prefix(5) == bytes("02 01 00 00 96"), "Last fragment offset 150")
        check(!outgoing.isComplete, "One frame of credit")
        try outgoing.grant(2)
        let second = try outgoing.next(turn: turn, maxValue: 244)!
        check(second.count == 169 && outgoing.isComplete, "Single-frame value when MTU permits")
        rejects(.invalidControl) { try outgoing.grant(1) }

        var incoming = BLEAudioAssembly()
        for packet in firstPackets.prefix(4) { try incoming.append(BLEAudioFragment(packet)) }
        try incoming.expect(2)
        check(!incoming.isComplete, "Capture end can arrive before remaining fragments")
        rejects(.missingAudio) { try incoming.append(BLEAudioFragment(firstPackets[5])) }
        for packet in firstPackets.dropFirst(4) { try incoming.append(BLEAudioFragment(packet)) }
        try incoming.append(BLEAudioFragment(second))
        check(incoming.isComplete && incoming.samples == [Int16](repeating: 0, count: 640), "Reassemble padded capture")
        rejects(.missingAudio) { try incoming.append(BLEAudioFragment(second)) }
        rejects(.invalidAudio) { _ = try BLEAudioFragment(bytes("02 01 00 00 a4 00")) }
        rejects(.playbackTooLong) { _ = try BLEAudioOutput([Int16](repeating: 0, count: 384_001)) }
    }

    private static func textVectors() throws {
        let paragraphs = try BLEWire.resultText(turn: 1, original: "你好", translated: "hi", maxValue: 20)
        check(paragraphs == [bytes("10 01 00 06 00 02 00"), bytes("11 01 00 00 00 00 e4 bd a0 e5 a5 bd"),
                             bytes("11 01 00 01 00 00 68 69")], "Manual GATT reference transcript")
        let input = String(repeating: "日", count: 300) + "\r\n"
        let tiny = try BLEWire.resultText(turn: 9, original: input, translated: "Hi\r\n\u{0000}there", maxValue: 20)
        let header = Array(tiny[0])
        check(BLEWire.word(header, 3) == 510, "Limit UTF-8 without cutting the last scalar")
        var fields: [[UInt8]] = [[], []]
        for packet in tiny.dropFirst() {
            let bytes = Array(packet)
            check(bytes.count <= 20 && bytes[0] == 0x11, "Bound payload to characteristic write size")
            let field = Int(bytes[3])
            check(Int(BLEWire.word(bytes, 4)) == fields[field].count, "Byte offsets follow prior fragments")
            fields[field].append(contentsOf: bytes.dropFirst(6))
        }
        check(String(bytes: fields[0], encoding: .utf8) == String(repeating: "日", count: 170), "Decode split UTF-8")
        check(String(bytes: fields[1], encoding: .utf8) == "Hi\nthere", "Normalize line endings and remove NUL")
        rejects(.invalidText) { _ = try BLEWire.resultText(turn: 1, original: "\u{0000}", translated: "hi", maxValue: 20) }
    }
}
