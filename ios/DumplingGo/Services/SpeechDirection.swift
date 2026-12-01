// SPDX-License-Identifier: Apache-2.0
import Foundation

struct SpeechHypothesis: Sendable {
    let language: BLELanguage
    let text: String
    let recognitionConfidence: Double
    let languageAgreement: Double

    fileprivate var score: Double { 0.75 * recognitionConfidence + 0.25 * languageAgreement }
}

enum SpeechDirection {
    static func choose(mandarin: SpeechHypothesis, alternate: SpeechHypothesis) -> SpeechHypothesis? {
        guard mandarin.language == .mandarin, alternate.language != .mandarin,
              [mandarin, alternate].allSatisfy({
                  (0.0...1.0).contains($0.recognitionConfidence) && (0.0...1.0).contains($0.languageAgreement)
              }) else { return nil }

        let best = mandarin.score >= alternate.score ? mandarin : alternate
        let margin = alternate.language == .japanese ? 0.19 : 0.14
        guard abs(mandarin.score - alternate.score) >= margin,
              best.recognitionConfidence >= 0.60, best.languageAgreement >= 0.75,
              ScriptEvidence(best.text).supports(best.language) else { return nil }

        // A plausible kanji-only reading leaves the Mandarin/Japanese pair unresolved.
        if best.language == .mandarin, alternate.language == .japanese,
           alternate.recognitionConfidence >= 0.50 {
            let evidence = ScriptEvidence(alternate.text)
            if evidence.han >= 2 && evidence.kana < 2 { return nil }
        }
        return best
    }
}

private struct ScriptEvidence {
    var han = 0
    var kana = 0
    var hangul = 0
    var latin = 0
    let latinWords: Int

    init(_ text: String) {
        latinWords = text.split(whereSeparator: { !$0.isLetter }).filter {
            $0.unicodeScalars.allSatisfy(Self.isLatin)
        }.count
        for scalar in text.unicodeScalars {
            switch scalar.value {
            case 0x3400...0x4dbf, 0x4e00...0x9fff, 0xf900...0xfaff, 0x20000...0x323af:
                han += 1
            case 0x3041...0x3096, 0x30a1...0x30fa, 0xff66...0xff9d:
                kana += 1
            case 0x1100...0x11ff, 0x3131...0x318e, 0xac00...0xd7a3:
                hangul += 1
            default:
                if Self.isLatin(scalar) { latin += 1 }
            }
        }
    }

    func supports(_ language: BLELanguage) -> Bool {
        switch language {
        case .mandarin:
            han >= 4 && kana == 0 && hangul == 0 && han > latin
        case .english:
            latin >= 6 && latinWords >= 2 && han + kana + hangul == 0
        case .japanese:
            kana >= 2 && kana + han >= 4 && hangul == 0 && kana + han > latin
        case .korean:
            hangul >= 4 && kana == 0 && hangul > han + latin
        }
    }

    private static func isLatin(_ scalar: Unicode.Scalar) -> Bool {
        switch scalar.value {
        case 0x41...0x5a, 0x61...0x7a, 0xc0...0xd6, 0xd8...0xf6, 0xf8...0x24f: true
        default: false
        }
    }
}
