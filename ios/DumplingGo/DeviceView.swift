// SPDX-License-Identifier: Apache-2.0
import SwiftUI
import UIKit

struct DeviceView: View {
    @Environment(\.colorScheme) private var colorScheme
    @Environment(\.dynamicTypeSize) private var dynamicTypeSize
    @Environment(\.openURL) private var openURL
    @State private var showsPairingPreview = false
    @ObservedObject var bluetooth: DumplingBluetooth
    @Binding var playsOnPendant: Bool

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 22) {
                deviceCard
                if !bluetooth.devices.isEmpty && !isBusy && !isReady {
                    nearbyDevices
                }
                deviceDetails
                aboutLink
            }
            .frame(maxWidth: 560)
            .padding(.horizontal, 20)
            .padding(.vertical, 12)
            .frame(maxWidth: .infinity)
        }
        .background(Color(uiColor: .systemGroupedBackground).ignoresSafeArea())
        .navigationTitle("设备")
        .sheet(isPresented: $showsPairingPreview) {
            PairingPreviewView()
        }
    }

    private var deviceCard: some View {
        VStack(alignment: .leading, spacing: 14) {
            HStack(spacing: 14) {
                if !dynamicTypeSize.isAccessibilitySize {
                    BrandMark(size: 62)
                }

                VStack(alignment: .leading, spacing: 4) {
                    Text(verbatim: bluetooth.deviceName ?? "饺子游挂件")
                        .font(.title2.bold())
                        .accessibilityAddTraits(.isHeader)
                    Text(verbatim: connectionTitle)
                        .font(.subheadline)
                        .foregroundStyle(.secondary)
                        .accessibilityIdentifier("device.connectionStatus")
                }
            }

            if let connectionDetail {
                Text(verbatim: connectionDetail)
                    .font(.subheadline)
                    .foregroundStyle(.secondary)
            }

            connectionAction
        }
        .companionCard()
    }

    @ViewBuilder private var connectionAction: some View {
        switch bluetooth.status {
        case .ready, .connecting, .pairing, .reconnecting:
            Button(role: .destructive, action: bluetooth.disconnect) {
                Text(isReady ? "断开连接" : "取消连接")
                    .frame(minHeight: 44)
            }
            .buttonStyle(.bordered)
            .accessibilityIdentifier("device.disconnect")
        case .scanning:
            ProgressView("正在搜索附近的挂件")
            Button("停止搜索", action: bluetooth.stopScan)
                .frame(minHeight: 44)
                .accessibilityIdentifier("device.stopScan")
        default:
            Button(action: bluetooth.scan) {
                Label("搜索附近的挂件", systemImage: "dot.radiowaves.left.and.right")
                    .frame(maxWidth: .infinity, minHeight: 44)
                    .foregroundStyle(colorScheme == .dark ? Color.black : Color.white)
            }
            .buttonStyle(.borderedProminent)
            .accessibilityIdentifier("device.scan")

            if case .unavailable = bluetooth.status,
               let settings = URL(string: UIApplication.openSettingsURLString) {
                Button("打开系统设置") { openURL(settings) }
                    .frame(minHeight: 44)
            }
        }
    }

    private var nearbyDevices: some View {
        VStack(alignment: .leading, spacing: 8) {
            Text("附近的挂件")
                .font(.title3.bold())
                .accessibilityAddTraits(.isHeader)

            VStack(alignment: .leading, spacing: 0) {
                ForEach(bluetooth.devices) { device in
                    Button {
                        bluetooth.connect(to: device.id)
                    } label: {
                        HStack(spacing: 12) {
                            Label(device.name, systemImage: "dot.radiowaves.left.and.right")
                            Spacer()
                            Image(systemName: "chevron.forward")
                                .font(.caption.weight(.semibold))
                                .accessibilityHidden(true)
                        }
                        .frame(maxWidth: .infinity, minHeight: 48, alignment: .leading)
                        .contentShape(.rect)
                    }
                    .buttonStyle(.plain)
                    .accessibilityHint("连接此挂件")

                    if device.id != bluetooth.devices.last?.id {
                        Divider().accessibilityHidden(true)
                    }
                }
            }
            .companionCard()
        }
    }

    private var deviceDetails: some View {
        VStack(alignment: .leading, spacing: 12) {
            Text("设备设置")
                .font(.title3.bold())
                .accessibilityAddTraits(.isHeader)

            VStack(alignment: .leading, spacing: 13) {
                Toggle(isOn: $playsOnPendant) {
                    Label("挂件播报译文", systemImage: "speaker.wave.2")
                }
                if let info = bluetooth.deviceInfo {
                    Divider().accessibilityHidden(true)
                    DeviceDetailRow("通信协议", value: LocalizedStringKey("\(info.major).\(info.minor)"), icon: "cpu")
                    Divider().accessibilityHidden(true)
                    DeviceDetailRow("发言方向", value: info.supportsAutomaticSource ? "自动 / 手动" : "手动", icon: "arrow.left.arrow.right")
                }
            }
            .companionCard()
        }
    }

    private var aboutLink: some View {
        VStack(alignment: .leading, spacing: 8) {
            Button {
                showsPairingPreview = true
            } label: {
                optionsRow("数字比对说明", icon: "number.square")
            }
            .buttonStyle(.plain)
            .accessibilityIdentifier("device.previewPairing")

            Divider().accessibilityHidden(true)

            NavigationLink {
                AboutView()
            } label: {
                optionsRow("关于饺子游", icon: "info.circle")
            }
            .buttonStyle(.plain)
        }
        .companionCard()
    }

    private func optionsRow(_ title: LocalizedStringKey, icon: String) -> some View {
        HStack(spacing: 12) {
            Label(title, systemImage: icon)
                .foregroundStyle(.primary)
            Spacer()
            Image(systemName: "chevron.forward")
                .font(.caption.weight(.semibold))
                .foregroundStyle(.secondary)
                .accessibilityHidden(true)
        }
        .frame(minHeight: 44)
        .contentShape(.rect)
    }

    private var isReady: Bool {
        if case .ready = bluetooth.status { return true }
        return false
    }

    private var isBusy: Bool {
        switch bluetooth.status {
        case .connecting, .pairing, .reconnecting: true
        default: false
        }
    }

    private var connectionTitle: String {
        switch bluetooth.status {
        case .idle: "尚未连接"
        case .scanning: "正在搜索"
        case .connecting: "正在连接"
        case .pairing: "正在配对"
        case .ready: "已连接，可以使用"
        case .reconnecting: "正在重新连接"
        case .unavailable: "蓝牙不可用"
        case .failed: "连接未完成"
        }
    }

    private var connectionDetail: String? {
        switch bluetooth.status {
        case .idle: "打开挂件电源后，将它放在 iPhone 附近。"
        case .pairing: "如果 iPhone 显示配对号码，请和挂件核对。号码相同才确认。"
        case .ready: "请在挂件上选择语言并开始说话。"
        case .unavailable(let reason), .failed(let reason): reason
        default: nil
        }
    }
}

private struct DeviceDetailRow: View {
    let title: LocalizedStringKey
    let value: LocalizedStringKey
    let icon: String

    init(_ title: LocalizedStringKey, value: LocalizedStringKey, icon: String) {
        self.title = title
        self.value = value
        self.icon = icon
    }

    var body: some View {
        ViewThatFits(in: .horizontal) {
            HStack(spacing: 12) {
                rowLabel.fixedSize(horizontal: true, vertical: false)
                Spacer(minLength: 8)
                rowValue.fixedSize(horizontal: true, vertical: false)
            }

            VStack(alignment: .leading, spacing: 5) {
                rowLabel
                rowValue
            }
        }
        .accessibilityElement(children: .combine)
    }

    private var rowLabel: some View {
        Label {
            Text(title)
        } icon: {
            Image(systemName: icon)
                .foregroundStyle(Color.accentColor)
        }
        .font(.body.weight(.medium))
    }

    private var rowValue: some View {
        Text(value)
            .font(.body)
            .foregroundStyle(.secondary)
    }
}

private struct PairingPreviewView: View {
    @Environment(\.dismiss) private var dismiss

    var body: some View {
        NavigationStack {
            ScrollView {
                VStack(alignment: .leading, spacing: 16) {
                    Label("核对配对号码", systemImage: "lock.shield")
                        .font(.headline)
                        .foregroundStyle(Color.accentColor)
                        .accessibilityAddTraits(.isHeader)

                    Text("000007")
                        .font(.system(.largeTitle, design: .monospaced, weight: .semibold))
                        .lineLimit(1)
                        .minimumScaleFactor(0.5)
                        .accessibilityLabel("示例号码，零、零、零、零、零、七")
                        .accessibilityIdentifier("pairing.exampleNumber")

                    Text("配对时，请比对 iPhone 与挂件上的六位数字。号码相同才确认。")
                        .font(.body)
                        .foregroundStyle(.secondary)
                }
                .companionCard()
                .frame(maxWidth: 560)
                .padding(20)
                .frame(maxWidth: .infinity)
            }
            .background(Color(uiColor: .systemGroupedBackground).ignoresSafeArea())
            .navigationTitle("数字比对示例")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .confirmationAction) {
                    Button("关闭") { dismiss() }
                        .accessibilityIdentifier("pairing.closePreview")
                }
            }
        }
    }
}

private struct AboutView: View {
    var body: some View {
        ScrollView {
            VStack(spacing: 8) {
                BrandMark(size: 92)
                    .padding(.bottom, 8)
                Text("饺子游")
                    .font(.title.bold())
                    .accessibilityAddTraits(.isHeader)
                Text("Dumpling Go")
                    .font(.title3)
                    .foregroundStyle(.secondary)

                Text("ALVIN EDGE CLOUD 出品")
                    .font(.headline)
                    .padding(.top, 14)
                Text("Copyright © 2026 ALVIN EDGE CLOUD.\nAll Rights Reserved.")
                    .font(.footnote)
                    .foregroundStyle(.secondary)

                if let privacyPolicy = URL(string: "https://github.com/alvin-whn/dumpling-go/blob/main/docs/privacy.md") {
                    Link(destination: privacyPolicy) {
                        Label("隐私政策", systemImage: "hand.raised")
                            .frame(minHeight: 44)
                    }
                    .accessibilityHint("在浏览器中打开")
                    .accessibilityIdentifier("about.privacyPolicy")
                    .padding(.top, 8)
                }
            }
            .multilineTextAlignment(.center)
            .padding(24)
            .frame(maxWidth: .infinity)
        }
        .background(Color(uiColor: .systemGroupedBackground).ignoresSafeArea())
        .navigationTitle("关于")
        .navigationBarTitleDisplayMode(.inline)
    }
}

#Preview {
    NavigationStack {
        DeviceView(bluetooth: DumplingBluetooth(), playsOnPendant: .constant(true))
    }
}
