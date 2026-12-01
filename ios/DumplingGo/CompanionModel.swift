// SPDX-License-Identifier: Apache-2.0
import Combine
import Foundation
import Translation

extension BLELanguage {
    static let companionTargets: [Self] = [.english, .japanese, .korean]

    var displayName: String {
        switch self {
        case .mandarin: "中文"
        case .english: "英语"
        case .japanese: "日语"
        case .korean: "韩语"
        }
    }

    var nativeName: String {
        switch self {
        case .mandarin: "普通话"
        case .english: "英语"
        case .japanese: "日语"
        case .korean: "韩语"
        }
    }

    var translationLocale: Locale.Language {
        switch self {
        case .mandarin: Locale.Language(identifier: "zh-Hans")
        case .english: Locale.Language(identifier: "en")
        case .japanese: Locale.Language(identifier: "ja")
        case .korean: Locale.Language(identifier: "ko")
        }
    }
}

struct ConversationResult {
    let source: BLELanguage
    let target: BLELanguage
    let original: String
    let translated: String
}

struct TranslationWork: Identifiable {
    enum Owner {
        case keyboard
        case prepare
        case pendant(BLETurn)
    }

    let id = UUID()
    let source: BLELanguage
    let target: BLELanguage
    let original: String
    let owner: Owner
}

@MainActor
final class CompanionModel: ObservableObject {
    let bluetooth = DumplingBluetooth()
    private let speech = AppleSpeech()

    @Published var language: BLELanguage {
        didSet {
            guard language != oldValue else { return }
            keyboardResult = nil
            keyboardError = nil
            languageStatus = nil
        }
    }
    @Published var input = ""
    @Published var reverse = false
    @Published var playsOnPendant = true

    @Published private(set) var keyboardWork: TranslationWork?
    @Published private(set) var pendantWork: TranslationWork?
    @Published private(set) var keyboardResult: ConversationResult?
    @Published private(set) var pendantResult: ConversationResult?
    @Published private(set) var keyboardError: String?
    @Published private(set) var languageStatus: String?
    @Published private(set) var pendantStatus: String?

    private var currentTurn: BLETurn?
    private var turnTask: Task<Void, Never>?

    var keyboardSource: BLELanguage { reverse ? language : .mandarin }
    var keyboardTarget: BLELanguage { reverse ? .mandarin : language }

    init(language: BLELanguage = .english) {
        self.language = language
        bluetooth.onAudioTurn = { [weak self] audio in
            self?.receive(audio)
        }
        bluetooth.onTurnEnd = { [weak self] turn, outcome in
            self?.turnEnded(turn, outcome: outcome)
        }
    }

    func translateInput() {
        let text = input.trimmingCharacters(in: .whitespacesAndNewlines)
        guard keyboardWork == nil, !text.isEmpty else { return }
        keyboardError = nil
        keyboardResult = nil
        keyboardWork = TranslationWork(source: keyboardSource, target: keyboardTarget, original: text, owner: .keyboard)
    }

    func prepareLanguagePair() {
        guard keyboardWork == nil else { return }
        keyboardError = nil
        languageStatus = nil
        keyboardWork = TranslationWork(source: .mandarin, target: language, original: "", owner: .prepare)
    }

    func cancelKeyboardWork() {
        keyboardWork = nil
    }

    func run(_ work: TranslationWork, session: TranslationSession) async {
        guard owns(work) else { return }
        do {
            if case .prepare = work.owner {
                try await session.prepareTranslation()
                let availability = await LanguageAvailability().status(
                    from: work.source.translationLocale, to: work.target.translationLocale
                )
                guard owns(work) else { return }
                if case .installed = availability {
                    languageStatus = "语言包已就绪"
                } else {
                    languageStatus = "请在系统提示中完成下载"
                }
                keyboardWork = nil
                return
            }

            if case .keyboard = work.owner {
                let availability = await LanguageAvailability().status(
                    from: work.source.translationLocale, to: work.target.translationLocale
                )
                guard owns(work) else { return }
                if case .unsupported = availability { throw ConversationError.languagePairUnavailable }
            }
            let response = try await session.translate(work.original)
            let translated = response.targetText.trimmingCharacters(in: .whitespacesAndNewlines)
            guard owns(work) else { return }
            guard !translated.isEmpty else { throw ConversationError.emptyTranslation }
            let result = ConversationResult(
                source: work.source, target: work.target, original: work.original, translated: translated
            )
            switch work.owner {
            case .keyboard:
                keyboardResult = result
                keyboardWork = nil
            case .pendant(let turn):
                try deliverText(result, to: turn)
            case .prepare:
                break
            }
        } catch {
            guard owns(work) else { return }
            switch work.owner {
            case .keyboard:
                keyboardError = (error as? ConversationError)?.localizedDescription ?? "翻译未完成，请检查语言包后重试。"
                keyboardWork = nil
            case .prepare:
                keyboardError = "语言包准备未完成，请重试。"
                keyboardWork = nil
            case .pendant(let turn):
                failTurn(turn, error: error)
            }
        }
    }

    private func owns(_ work: TranslationWork) -> Bool {
        switch work.owner {
        case .keyboard, .prepare:
            keyboardWork?.id == work.id
        case .pendant(let turn):
            currentTurn == turn && pendantWork?.id == work.id
        }
    }

    private func receive(_ audio: BLEAudioTurn) {
        let turn = audio.turn
        turnTask?.cancel()
        currentTurn = turn
        pendantWork = nil
        pendantResult = nil
        pendantStatus = turn.isAutomatic ? "正在判断发言语言" : "正在识别挂件语音"

        turnTask = Task { [weak self] in
            guard let self else { return }
            do {
                let availability = await LanguageAvailability().status(
                    from: turn.source.translationLocale, to: turn.target.translationLocale
                )
                guard currentTurn == turn, !Task.isCancelled else { return }
                guard case .installed = availability else {
                    if case .unsupported = availability {
                        throw ConversationError.languagePairUnavailable
                    }
                    throw ConversationError.languagePackNeeded
                }
                guard audio.sampleRate == BLEWire.sampleRate else { throw ConversationError.audioFormat }
                let source: BLELanguage
                let target: BLELanguage
                let original: String
                if turn.isAutomatic {
                    let alternate = turn.source == .mandarin ? turn.target : turn.source
                    let hypothesis = try await speech.transcribeAutomatically(audio.pcm, alternate: alternate)
                    source = hypothesis.language
                    target = source == .mandarin ? alternate : .mandarin
                    original = hypothesis.text
                } else {
                    source = turn.source
                    target = turn.target
                    original = try await speech.transcribe(audio.pcm, localeIdentifier: source.localeIdentifier)
                }
                guard currentTurn == turn, !Task.isCancelled else { return }
                guard !original.isEmpty else { throw ConversationError.emptyTranscription }
                pendantStatus = turn.isAutomatic ? "识别为\(source.displayName)，正在翻译" : "正在翻译挂件语音"
                pendantWork = TranslationWork(source: source, target: target, original: original, owner: .pendant(turn))
            } catch {
                guard !Task.isCancelled else { return }
                failTurn(turn, error: error)
            }
        }
    }

    private func deliverText(_ result: ConversationResult, to turn: BLETurn) throws {
        try bluetooth.submitText(turn, original: result.original, translated: result.translated)
        pendantResult = result

        guard playsOnPendant else {
            try bluetooth.finish(turn, playback: nil)
            pendantWork = nil
            pendantStatus = "译文已送往挂件"
            return
        }

        pendantWork = nil
        pendantStatus = "正在准备挂件播报"
        turnTask = Task { [weak self] in
            guard let self else { return }
            let audio = try? await speech.synthesize(result.translated, localeIdentifier: result.target.localeIdentifier)
            guard currentTurn == turn, !Task.isCancelled else { return }
            do {
                try bluetooth.finish(turn, playback: audio)
                pendantStatus = audio == nil ? "译文已送往挂件，语音未能产生" : "译文与播报已送往挂件"
            } catch {
                do {
                    try bluetooth.finish(turn, playback: nil)
                    pendantStatus = "译文已送往挂件，这段语音未能传送"
                } catch {
                    failTurn(turn, error: error)
                }
            }
        }
    }

    private func failTurn(_ turn: BLETurn, error: Error) {
        guard currentTurn == turn else { return }
        currentTurn = nil
        turnTask?.cancel()
        turnTask = nil
        pendantWork = nil
        let description = (error as? ConversationError)?.localizedDescription
            ?? (error as? AppleSpeech.Failure)?.localizedDescription
            ?? (error as? BLEWireError)?.localizedDescription
        pendantStatus = description ?? "挂件会话未完成，请重试。"
        bluetooth.cancel(turn)
    }

    private func turnEnded(_ turn: BLETurn, outcome: BLETurnOutcome) {
        guard currentTurn == turn else { return }
        currentTurn = nil
        turnTask?.cancel()
        turnTask = nil
        pendantWork = nil
        switch outcome {
        case .done:
            break
        case .cancelled(let reason):
            pendantStatus = reason
        }
    }

}

private enum ConversationError: LocalizedError {
    case languagePackNeeded, languagePairUnavailable, audioFormat, emptyTranscription, emptyTranslation

    var errorDescription: String? {
        switch self {
        case .languagePackNeeded: "请先在 iPhone 翻译页准备对应语言包。"
        case .languagePairUnavailable: "这部 iPhone 不支持此语言组合。"
        case .audioFormat: "挂件音频格式不兼容。"
        case .emptyTranscription: "没有识别到文字，请重新说一次。"
        case .emptyTranslation: "未获得译文，请重试。"
        }
    }
}
