// SPDX-License-Identifier: Apache-2.0
import SwiftUI
import Translation

@main
struct DumplingGoApp: App {
    var body: some Scene {
        WindowGroup {
            CompanionView()
        }
    }
}

private enum CompanionTab: Hashable {
    case conversation
    case device
}

@MainActor
struct CompanionView: View {
    @State private var tab: CompanionTab
    @StateObject private var model: CompanionModel

    init() {
        var initialTab = CompanionTab.conversation
        var initialLanguage = BLELanguage.english

        #if DEBUG
        let arguments = ProcessInfo.processInfo.arguments
        if arguments.contains("--device-preview") {
            initialTab = .device
        }
        if let argument = arguments.firstIndex(of: "--language"), arguments.indices.contains(argument + 1) {
            switch arguments[argument + 1] {
            case "japanese": initialLanguage = .japanese
            case "korean": initialLanguage = .korean
            default: break
            }
        }
        #endif

        _tab = State(initialValue: initialTab)
        _model = StateObject(wrappedValue: CompanionModel(language: initialLanguage))
    }

    var body: some View {
        TabView(selection: $tab) {
            Tab("翻译", systemImage: "bubble.left.and.bubble.right", value: CompanionTab.conversation) {
                NavigationStack {
                    ConversationView(model: model)
                }
            }

            Tab("设备", systemImage: "dot.radiowaves.left.and.right", value: CompanionTab.device) {
                NavigationStack {
                    DeviceView(bluetooth: model.bluetooth, playsOnPendant: $model.playsOnPendant)
                }
            }
        }
        .tint(.accentColor)
        .background {
            VStack(spacing: 0) {
                if let request = model.keyboardWork {
                    TranslationTaskView(work: request, model: model)
                        .id(request.id)
                }
                if let request = model.pendantWork {
                    TranslationTaskView(work: request, model: model)
                        .id(request.id)
                }
            }
            .allowsHitTesting(false)
            .accessibilityHidden(true)
        }
    }
}

private struct TranslationTaskView: View {
    let work: TranslationWork
    let model: CompanionModel

    var body: some View {
        Color.clear
            .frame(width: 0, height: 0)
            .translationTask(source: work.source.translationLocale, target: work.target.translationLocale) { session in
                await model.run(work, session: session)
            }
    }
}

struct BrandMark: View {
    let size: CGFloat

    var body: some View {
        Image(.brandMark)
            .resizable()
            .aspectRatio(contentMode: .fit)
            .frame(width: size, height: size)
            .accessibilityHidden(true)
    }
}

extension View {
    func companionCard() -> some View {
        frame(maxWidth: .infinity, alignment: .leading)
            .padding(18)
            .background(
                Color(uiColor: .secondarySystemGroupedBackground),
                in: RoundedRectangle(cornerRadius: 22)
            )
    }
}

#Preview {
    CompanionView()
}
