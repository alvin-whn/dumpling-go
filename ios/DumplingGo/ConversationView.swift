// SPDX-License-Identifier: Apache-2.0
import Foundation
import SwiftUI

private extension BLELanguage {
    var example: ExampleDialogue {
        switch self {
        case .mandarin, .english:
            ExampleDialogue(
                question: "Excuse me, how do I get to the train station?",
                answer: "Go straight and turn left at the next corner."
            )
        case .japanese:
            ExampleDialogue(
                question: "すみません、駅へはどう行けばいいですか？",
                answer: "まっすぐ進んで、次の角を左に曲がってください。"
            )
        case .korean:
            ExampleDialogue(
                question: "실례지만 기차역에 어떻게 가나요?",
                answer: "쭉 가다가 다음 모퉁이에서 왼쪽으로 도세요."
            )
        }
    }
}

private struct ExampleDialogue {
    static let chineseQuestion = "请问，火车站怎么走？"
    static let chineseAnswer = "直走，在下一个路口左转。"

    let question: String
    let answer: String
}

struct ConversationView: View {
    @Environment(\.colorScheme) private var colorScheme
    @Environment(\.dynamicTypeSize) private var dynamicTypeSize
    @FocusState private var editingInput: Bool
    @ObservedObject var model: CompanionModel

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 22) {
                introduction
                languagePanel
                textInput
                pendantDialogue
                examples
            }
            .frame(maxWidth: 560)
            .padding(.horizontal, 20)
            .padding(.vertical, 12)
            .frame(maxWidth: .infinity)
        }
        .background(Color(uiColor: .systemGroupedBackground).ignoresSafeArea())
        .navigationTitle("翻译")
    }

    private var introduction: some View {
        HStack(alignment: .center, spacing: 12) {
            if !dynamicTypeSize.isAccessibilitySize {
                BrandMark(size: 46)
            }

            VStack(alignment: .leading, spacing: 3) {
                Text("饺子游 · Dumpling Go")
                    .font(.headline)
                Text("在 iPhone 输入文字，或用挂件说话")
                    .font(.subheadline)
                    .foregroundStyle(.secondary)
            }
            .accessibilityElement(children: .combine)
        }
    }

    private var languagePanel: some View {
        VStack(alignment: .leading, spacing: 12) {
            Text("双向翻译")
                .font(.subheadline.weight(.semibold))
                .foregroundStyle(.secondary)
                .accessibilityAddTraits(.isHeader)

            ViewThatFits(in: .horizontal) {
                HStack(spacing: 12) {
                    Text(verbatim: model.keyboardSource.nativeName)
                    directionIcon
                    Text(verbatim: model.keyboardTarget.nativeName)
                }
                .fixedSize(horizontal: true, vertical: false)

                VStack(alignment: .leading, spacing: 6) {
                    Text(verbatim: model.keyboardSource.nativeName)
                    directionIcon
                    Text(verbatim: model.keyboardTarget.nativeName)
                }
            }
            .font(.title2.weight(.semibold))
            .accessibilityElement(children: .ignore)
            .accessibilityLabel("从\(model.keyboardSource.displayName)翻译成\(model.keyboardTarget.displayName)")
            .accessibilityIdentifier("conversation.languagePair")

            if dynamicTypeSize.isAccessibilitySize {
                languagePicker.pickerStyle(.menu)
            } else {
                languagePicker
                    .pickerStyle(.segmented)
                    .frame(minHeight: 44)
            }

            ViewThatFits(in: .horizontal) {
                HStack(spacing: 18) {
                    languageActions
                }
                VStack(alignment: .leading, spacing: 4) {
                    languageActions
                }
            }
            .font(.subheadline.weight(.semibold))

            if let languageStatus = model.languageStatus {
                Text(verbatim: languageStatus)
                    .font(.footnote)
                    .foregroundStyle(.secondary)
            }
        }
        .companionCard()
    }

    @ViewBuilder private var languageActions: some View {
        Button {
            model.reverse.toggle()
        } label: {
            Label("切换方向", systemImage: "arrow.left.arrow.right")
                .frame(minHeight: 44)
        }
        .disabled(model.keyboardWork != nil)
        .accessibilityIdentifier("conversation.reverse")

        Button {
            editingInput = false
            model.prepareLanguagePair()
        } label: {
            Label("准备语言包", systemImage: "arrow.down.circle")
                .frame(minHeight: 44)
        }
        .disabled(model.keyboardWork != nil)
        .accessibilityIdentifier("conversation.prepareLanguages")
    }

    private var directionIcon: some View {
        Image(systemName: "arrow.right")
            .font(.subheadline.weight(.semibold))
            .foregroundStyle(Color.accentColor)
            .accessibilityHidden(true)
    }

    private var languagePicker: some View {
        Picker("对话语言", selection: $model.language) {
            ForEach(BLELanguage.companionTargets, id: \.self) { option in
                Text(verbatim: option.displayName).tag(option)
            }
        }
        .disabled(model.keyboardWork != nil)
        .accessibilityIdentifier("conversation.languagePicker")
    }

    private var textInput: some View {
        VStack(alignment: .leading, spacing: 12) {
            Text("文字翻译")
                .font(.title3.bold())
                .accessibilityAddTraits(.isHeader)

            TextEditor(text: $model.input)
                .font(.body)
                .focused($editingInput)
                .scrollContentBackground(.hidden)
                .frame(minHeight: 96)
                .padding(6)
                .background(Color(uiColor: .systemGroupedBackground), in: RoundedRectangle(cornerRadius: 12))
                .overlay(alignment: .topLeading) {
                    if model.input.isEmpty {
                        Text("输入要翻译的文字")
                            .foregroundStyle(.secondary)
                            .padding(.horizontal, 11)
                            .padding(.vertical, 14)
                            .allowsHitTesting(false)
                            .accessibilityHidden(true)
                    }
                }
                .accessibilityLabel("输入要翻译的文字")
                .accessibilityIdentifier("conversation.input")

            if model.keyboardWork != nil {
                ProgressView("正在处理")
                    .frame(minHeight: 44)
                Button("取消", action: model.cancelKeyboardWork)
                    .frame(minHeight: 44)
            } else {
                Button {
                    editingInput = false
                    model.translateInput()
                } label: {
                    Label("翻译文字", systemImage: "character.bubble")
                        .frame(maxWidth: .infinity, minHeight: 44)
                        .foregroundStyle(colorScheme == .dark ? Color.black : Color.white)
                }
                .buttonStyle(.borderedProminent)
                .disabled(model.input.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty)
                .accessibilityIdentifier("conversation.translate")
            }

            if let error = model.keyboardError {
                Label(error, systemImage: "exclamationmark.circle")
                    .font(.footnote)
                    .foregroundStyle(.secondary)
            }
            if let result = model.keyboardResult {
                Divider().accessibilityHidden(true)
                TranslationContents(result: result)
                    .accessibilityIdentifier("conversation.keyboardResult")
            }
        }
        .companionCard()
    }

    private var pendantDialogue: some View {
        VStack(alignment: .leading, spacing: 12) {
            Text("挂件会话")
                .font(.title3.bold())
                .accessibilityAddTraits(.isHeader)

            if let status = model.pendantStatus {
                Text(verbatim: status)
                    .font(.subheadline)
                    .foregroundStyle(.secondary)
            } else {
                Text("配对后，在挂件上选择语言并开始说话。")
                    .font(.subheadline)
                    .foregroundStyle(.secondary)
            }

            if let result = model.pendantResult {
                Divider().accessibilityHidden(true)
                TranslationContents(result: result)
                    .accessibilityIdentifier("conversation.pendantResult")
            }
        }
        .companionCard()
    }

    private var examples: some View {
        DisclosureGroup("查看示例对话") {
            VStack(alignment: .leading, spacing: 18) {
                TranslationContents(result: ConversationResult(
                    source: .mandarin,
                    target: model.language,
                    original: ExampleDialogue.chineseQuestion,
                    translated: model.language.example.question
                ))

                Divider().accessibilityHidden(true)

                TranslationContents(result: ConversationResult(
                    source: model.language,
                    target: .mandarin,
                    original: model.language.example.answer,
                    translated: ExampleDialogue.chineseAnswer
                ))
            }
            .padding(.top, 14)
            .accessibilityIdentifier("conversation.exampleDialogue")
        }
        .companionCard()
    }
}

private struct TranslationContents: View {
    let result: ConversationResult

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            VStack(alignment: .leading, spacing: 4) {
                Text("原文 · \(result.source.displayName)")
                    .font(.caption.weight(.medium))
                    .foregroundStyle(.secondary)
                Text(verbatim: result.original)
                    .font(.body)
                    .foregroundStyle(.secondary)
                    .textSelection(.enabled)
            }

            Divider()
                .accessibilityHidden(true)

            VStack(alignment: .leading, spacing: 4) {
                Text("译文 · \(result.target.displayName)")
                    .font(.caption.weight(.medium))
                    .foregroundStyle(Color.accentColor)
                Text(verbatim: result.translated)
                    .font(.title3.weight(.semibold))
                    .textSelection(.enabled)
            }
        }
        .accessibilityElement(children: .contain)
    }
}

#Preview {
    NavigationStack {
        ConversationView(model: CompanionModel(language: .japanese))
    }
}
