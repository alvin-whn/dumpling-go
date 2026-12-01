// SPDX-License-Identifier: Apache-2.0
import Foundation

@main
enum SpeechDirectionChecks {
    static func main() {
        let mandarin = candidate(.mandarin, "请问火车站怎么走？", 0.91, 0.95)
        let poorMandarin = candidate(.mandarin, "请问车站", 0.45, 0.75)
        let english = candidate(.english, "Where is the train station?", 0.92, 0.97)
        let japanese = candidate(.japanese, "駅へはどう行けばいいですか？", 0.92, 0.98)
        let korean = candidate(.korean, "기차역까지 어떻게 가나요?", 0.91, 0.95)

        expect(.mandarin, mandarin, candidate(.english, "Some way chair chan", 0.50, 0.85))
        expect(.english, poorMandarin, english)
        expect(.japanese, poorMandarin, japanese)
        expect(.korean, poorMandarin, korean)
        expect(nil, mandarin, english)
        expect(nil, mandarin, candidate(.japanese, "東京駅", 0.55, 0.35))
        expect(nil, poorMandarin, candidate(.english, "Hello", 0.96, 0.95))
        expect(nil, candidate(.mandarin, "今天在哪里见面？", .nan, 0.99), english)
        expect(nil, candidate(.mandarin, "你好", 0.98, 0.95), candidate(.korean, "안녕", 0.20, 0.80))
        print("Verified four language winners and five ambiguous or invalid results.")
    }

    private static func candidate(_ language: BLELanguage, _ text: String, _ confidence: Double, _ agreement: Double) -> SpeechHypothesis {
        SpeechHypothesis(language: language, text: text, recognitionConfidence: confidence, languageAgreement: agreement)
    }

    private static func expect(_ expected: BLELanguage?, _ mandarin: SpeechHypothesis, _ alternate: SpeechHypothesis) {
        precondition(SpeechDirection.choose(mandarin: mandarin, alternate: alternate)?.language == expected)
    }
}
