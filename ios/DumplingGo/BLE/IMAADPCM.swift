// SPDX-License-Identifier: Apache-2.0
import Foundation

enum IMAADPCM {
    static let samplesPerFrame = 320
    static let bytesPerFrame = 164

    private static let steps = [
        7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31,
        34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143,
        157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544,
        598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707,
        1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871,
        5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635,
        13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767,
    ]
    private static let indexDelta = [-1, -1, -1, -1, 2, 4, 6, 8]

    private static func advance(_ code: Int, predictor: inout Int, index: inout Int) {
        let step = steps[index]
        var delta = step >> 3
        if code & 4 != 0 { delta += step }
        if code & 2 != 0 { delta += step >> 1 }
        if code & 1 != 0 { delta += step >> 2 }
        let output = predictor + (code & 8 == 0 ? delta : -delta)
        predictor = min(Int(Int16.max), max(Int(Int16.min), output))
        index = min(steps.count - 1, max(0, index + indexDelta[code & 7]))
    }

    static func decode(_ frame: [UInt8]) throws -> [Int16] {
        guard frame.count == bytesPerFrame,
              Int(frame[2]) < steps.count, frame[3] == 0, frame[bytesPerFrame - 1] & 0xf0 == 0 else {
            throw BLEWireError.invalidAudio
        }
        let first = UInt16(frame[0]) | (UInt16(frame[1]) << 8)
        var predictor = Int(Int16(bitPattern: first))
        var index = Int(frame[2])
        var output = [Int16]()
        output.reserveCapacity(samplesPerFrame)
        output.append(Int16(predictor))
        for sample in 1..<samplesPerFrame {
            let byte = Int(frame[4 + (sample - 1) / 2])
            let code = sample.isMultiple(of: 2) ? byte >> 4 : byte & 15
            advance(code, predictor: &predictor, index: &index)
            output.append(Int16(predictor))
        }
        return output
    }

    static func encode(_ samples: ArraySlice<Int16>) throws -> [UInt8] {
        guard !samples.isEmpty, samples.count <= samplesPerFrame else {
            throw BLEWireError.invalidAudio
        }
        let start = samples.startIndex
        var predictor = Int(samples[start])
        let second = samples.count > 1 ? Int(samples[start + 1]) : 0
        let firstDifference = abs(second - predictor)
        var index = steps.firstIndex { $0 >= firstDifference } ?? steps.count - 1
        let first = UInt16(bitPattern: samples[start])
        var frame = [UInt8](repeating: 0, count: bytesPerFrame)
        frame[0] = UInt8(truncatingIfNeeded: first)
        frame[1] = UInt8(first >> 8)
        frame[2] = UInt8(index)

        for sample in 1..<samplesPerFrame {
            let step = steps[index]
            let value = sample < samples.count ? Int(samples[start + sample]) : 0
            let residual = value - predictor
            var magnitude = abs(residual)
            var code = residual < 0 ? 8 : 0
            if magnitude >= step {
                code |= 4
                magnitude -= step
            }
            if magnitude >= step >> 1 {
                code |= 2
                magnitude -= step >> 1
            }
            if magnitude >= step >> 2 { code |= 1 }
            let offset = 4 + (sample - 1) / 2
            frame[offset] |= UInt8(sample.isMultiple(of: 2) ? code << 4 : code)
            advance(code, predictor: &predictor, index: &index)
        }
        return frame
    }
}
