// SPDX-License-Identifier: Apache-2.0
@preconcurrency import AVFoundation
@preconcurrency import Speech
import Foundation
import NaturalLanguage

@MainActor
final class AppleSpeech {
    private static let deviceSampleRate = 16_000.0
    private static let maximumSpeechSeconds = 24.0
    private let synthesizer = AVSpeechSynthesizer()
    private var isSynthesizing = false

    enum Failure: LocalizedError {
        case permission, recognizerUnavailable, emptyAudio, noSpeech, timeout, voiceUnavailable, audioFormat, utteranceTooLong
        case automaticDirectionUncertain

        var errorDescription: String? {
            switch self {
            case .permission: String(localized: "请在设置中允许语音识别。")
            case .recognizerUnavailable: String(localized: "此设备尚未提供该语言的离线语音识别。")
            case .emptyAudio: String(localized: "挂件未传来可识别的录音。")
            case .noSpeech: String(localized: "未识别到发言。")
            case .timeout: String(localized: "语音处理超时，请重试。")
            case .voiceUnavailable: String(localized: "目前无法使用该语言的播报语音。")
            case .audioFormat: String(localized: "无法处理设备的音频格式。")
            case .utteranceTooLong: String(localized: "译文太长，请阅读文字结果。")
            case .automaticDirectionUncertain: String(localized: "无法可靠判断发言语言。请重说，或在挂件上手动选择发言方向。")
            }
        }
    }

    func transcribe(_ samples: [Int16], localeIdentifier: String) async throws -> String {
        let buffer = try recognitionBuffer(samples)
        try await authorizeRecognition()
        let recognizer = try onDeviceRecognizer(localeIdentifier)
        return try await recognize(buffer, using: recognizer, timeout: .seconds(18)).text
    }

    func transcribeAutomatically(_ samples: [Int16], alternate: BLELanguage) async throws -> SpeechHypothesis {
        let buffer = try recognitionBuffer(samples)
        try await authorizeRecognition()
        do {
            guard alternate != .mandarin else { throw Failure.automaticDirectionUncertain }
            let mandarinRecognizer = try onDeviceRecognizer(BLELanguage.mandarin.localeIdentifier)
            let otherRecognizer = try onDeviceRecognizer(alternate.localeIdentifier)
            let mandarin = try await recognize(buffer, using: mandarinRecognizer, timeout: .seconds(7))
            let other = try await recognize(buffer, using: otherRecognizer, timeout: .seconds(7))
            let languageCandidates = Self.textLanguages(for: .mandarin) + Self.textLanguages(for: alternate)
            let mandarinHypothesis = Self.hypothesis(mandarin, for: .mandarin, constrainedTo: languageCandidates)
            let otherHypothesis = Self.hypothesis(other, for: alternate, constrainedTo: languageCandidates)
            guard let chosen = SpeechDirection.choose(mandarin: mandarinHypothesis, alternate: otherHypothesis) else {
                throw Failure.automaticDirectionUncertain
            }
            return chosen
        } catch {
            try Task.checkCancellation()
            throw Failure.automaticDirectionUncertain
        }
    }

    private func authorizeRecognition() async throws {
        let authorization: SFSpeechRecognizerAuthorizationStatus
        if SFSpeechRecognizer.authorizationStatus() == .notDetermined {
            authorization = await withCheckedContinuation { continuation in
                SFSpeechRecognizer.requestAuthorization { continuation.resume(returning: $0) }
            }
        } else {
            authorization = SFSpeechRecognizer.authorizationStatus()
        }
        try Task.checkCancellation()
        guard authorization == .authorized else { throw Failure.permission }
    }

    private func onDeviceRecognizer(_ localeIdentifier: String) throws -> SFSpeechRecognizer {
        guard let recognizer = SFSpeechRecognizer(locale: Locale(identifier: localeIdentifier)),
              recognizer.isAvailable, recognizer.supportsOnDeviceRecognition else {
            throw Failure.recognizerUnavailable
        }
        return recognizer
    }

    private func recognitionBuffer(_ samples: [Int16]) throws -> AVAudioPCMBuffer {
        guard !samples.isEmpty, samples.count <= 192_000 else { throw Failure.emptyAudio }
        let format = AVAudioFormat(standardFormatWithSampleRate: Self.deviceSampleRate, channels: 1)
        guard let format, let buffer = AVAudioPCMBuffer(pcmFormat: format, frameCapacity: AVAudioFrameCount(samples.count)),
              let channel = buffer.floatChannelData?[0] else { throw Failure.audioFormat }

        buffer.frameLength = AVAudioFrameCount(samples.count)
        for index in samples.indices { channel[index] = Float(samples[index]) / 32_768 }
        return buffer
    }

    private struct Recognition: Sendable {
        let text: String
        let confidence: Double
    }

    private nonisolated static func evidence(from transcription: SFTranscription) -> Recognition {
        var sum = 0.0
        var total = 0.0
        for segment in transcription.segments {
            let confidence = Double(segment.confidence)
            guard (0.0...1.0).contains(confidence) else { continue }
            let weight = Double(max(1, segment.substringRange.length))
            total += weight
            sum += weight * confidence
        }
        return Recognition(
            text: transcription.formattedString.trimmingCharacters(in: .whitespacesAndNewlines),
            confidence: total > 0 ? sum / total : 0
        )
    }

    private func recognize(_ buffer: AVAudioPCMBuffer, using recognizer: SFSpeechRecognizer, timeout: Duration) async throws -> Recognition {
        let request = SFSpeechAudioBufferRecognitionRequest()
        request.requiresOnDeviceRecognition = true
        request.shouldReportPartialResults = false
        let (results, continuation) = AsyncThrowingStream<Recognition, Error>.makeStream(bufferingPolicy: .bufferingNewest(1))
        let recognition = recognizer.recognitionTask(with: request) { result, error in
            if let result, result.isFinal {
                continuation.yield(Self.evidence(from: result.bestTranscription))
                continuation.finish()
            } else if let error {
                continuation.finish(throwing: error)
            }
        }
        defer { recognition.cancel() }
        request.append(buffer)
        request.endAudio()

        return try await withThrowingTaskGroup(of: Recognition.self) { group in
            group.addTask {
                for try await candidate in results {
                    if !candidate.text.isEmpty { return candidate }
                }
                try Task.checkCancellation()
                throw Failure.noSpeech
            }
            group.addTask {
                try await Task.sleep(for: timeout)
                throw Failure.timeout
            }
            defer { group.cancelAll() }
            guard let result = try await group.next() else { throw Failure.noSpeech }
            try Task.checkCancellation()
            return result
        }
    }

    private static func textLanguages(for language: BLELanguage) -> [NLLanguage] {
        switch language {
        case .mandarin: [.simplifiedChinese, .traditionalChinese]
        case .english: [.english]
        case .japanese: [.japanese]
        case .korean: [.korean]
        }
    }

    private static func hypothesis(_ recognition: Recognition, for language: BLELanguage,
                                   constrainedTo candidates: [NLLanguage]) -> SpeechHypothesis {
        let recognizer = NLLanguageRecognizer()
        recognizer.languageConstraints = candidates
        recognizer.processString(recognition.text)
        let scores = recognizer.languageHypotheses(withMaximum: candidates.count)
        let agreement = textLanguages(for: language).reduce(0.0) { $0 + (scores[$1] ?? 0) }
        return SpeechHypothesis(
            language: language, text: recognition.text, recognitionConfidence: recognition.confidence,
            languageAgreement: min(1, agreement)
        )
    }

    private struct AudioChunk: Sendable {
        let rate: Double
        let samples: [Float]
    }

    private nonisolated static func chunk(from buffer: AVAudioPCMBuffer) -> AudioChunk? {
        let frames = Int(buffer.frameLength)
        guard buffer.format.channelCount == 1 else { return nil }
        let samples: [Float]
        if let channel = buffer.floatChannelData?[0] {
            samples = Array(UnsafeBufferPointer(start: channel, count: frames))
        } else if let channel = buffer.int16ChannelData?[0] {
            samples = (0..<frames).map { Float(channel[$0]) / 32_768 }
        } else if let channel = buffer.int32ChannelData?[0] {
            samples = (0..<frames).map { Float(channel[$0]) / 2_147_483_648 }
        } else {
            return nil
        }
        return AudioChunk(rate: buffer.format.sampleRate, samples: samples)
    }

    func synthesize(_ text: String, localeIdentifier: String) async throws -> [Int16] {
        guard !isSynthesizing, let voice = AVSpeechSynthesisVoice(language: localeIdentifier) else {
            throw Failure.voiceUnavailable
        }
        try Task.checkCancellation()
        let utterance = AVSpeechUtterance(string: text)
        utterance.voice = voice
        let (chunks, continuation) = AsyncThrowingStream<AudioChunk, Error>.makeStream()
        isSynthesizing = true
        defer {
            synthesizer.stopSpeaking(at: .immediate)
            isSynthesizing = false
        }
        synthesizer.write(utterance) { buffer in
            guard let pcm = buffer as? AVAudioPCMBuffer else {
                continuation.finish(throwing: Failure.audioFormat)
                return
            }
            if pcm.frameLength == 0 {
                continuation.finish()
            } else if let chunk = Self.chunk(from: pcm) {
                continuation.yield(chunk)
            } else {
                continuation.finish(throwing: Failure.audioFormat)
            }
        }
        return try await withThrowingTaskGroup(of: [Int16].self) { group in
            group.addTask {
                var samples: [Float] = []
                var rate: Double = 0
                for try await chunk in chunks {
                    try Task.checkCancellation()
                    guard chunk.rate >= 8_000, chunk.rate <= 96_000, rate == 0 || rate == chunk.rate else {
                        throw Failure.audioFormat
                    }
                    rate = chunk.rate
                    guard Double(samples.count + chunk.samples.count) <= rate * Self.maximumSpeechSeconds else {
                        throw Failure.utteranceTooLong
                    }
                    samples.append(contentsOf: chunk.samples)
                }
                try Task.checkCancellation()
                guard !samples.isEmpty else { throw Failure.voiceUnavailable }
                let ratio = rate / Self.deviceSampleRate
                let count = Int((Double(samples.count) / ratio).rounded(.down))
                return (0..<count).map { index in
                    let position = Double(index) * ratio
                    let lower = min(Int(position), samples.count - 1)
                    let upper = min(lower + 1, samples.count - 1)
                    let value = samples[lower] + Float(position - Double(lower)) * (samples[upper] - samples[lower])
                    guard value.isFinite else { return 0 }
                    return Int16(max(-32_768, min(32_767, Int((Double(value) * 32_768).rounded()))))
                }
            }
            group.addTask {
                try await Task.sleep(for: .seconds(11))
                throw Failure.timeout
            }
            defer { group.cancelAll() }
            guard let result = try await group.next(), !result.isEmpty else { throw Failure.voiceUnavailable }
            try Task.checkCancellation()
            return result
        }
    }
}
