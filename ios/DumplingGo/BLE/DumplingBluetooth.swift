// SPDX-License-Identifier: Apache-2.0
@preconcurrency import CoreBluetooth
import Combine
import Foundation

enum BLEConnectionState: Equatable {
    case idle, scanning, connecting, pairing, ready, reconnecting
    case unavailable(String), failed(String)
}

struct BLEDevice: Identifiable, Equatable {
    let id: UUID
    let name: String
    let rssi: Int
}

@MainActor
final class DumplingBluetooth: NSObject, ObservableObject {
    @Published private(set) var status: BLEConnectionState = .idle
    @Published private(set) var devices: [BLEDevice] = []
    @Published private(set) var deviceName: String?
    @Published private(set) var deviceInfo: BLEDeviceInfo?
    @Published private(set) var activeTurn: BLETurn?

    var onAudioTurn: ((BLEAudioTurn) -> Void)?
    var onTurnEnd: ((BLETurn, BLETurnOutcome) -> Void)?

    private static let serviceID = CBUUID(string: BLEWire.service)
    private static let infoID = CBUUID(string: BLEWire.info)
    private static let controlID = CBUUID(string: BLEWire.control)
    private static let audioUpID = CBUUID(string: BLEWire.audioUp)
    private static let audioDownID = CBUUID(string: BLEWire.audioDown)

    private enum Phase { case receiving, processing, textQueued, playback, waitingDone }
    private enum Purpose { case hello, uploadCredit, text, playbackBegin, textOnly, cancel, clockSync }

    private struct ControlWrite {
        let data: Data
        let purpose: Purpose
        let turn: BLETurn?
        var retries = 0
    }

    private final class Exchange {
        let turn: BLETurn
        var recording = BLEAudioAssembly()
        var playback: BLEAudioOutput?
        var phase: Phase = .receiving
        var deadline: TimeInterval
        var limit: TimeInterval
        var playbackBeginConfirmed = false

        init(turn: BLETurn, now: TimeInterval) {
            self.turn = turn
            deadline = now + 23
            limit = now + 80
        }
    }

    private var manager: CBCentralManager?
    private var discovered: [UUID: CBPeripheral] = [:]
    private var peer: CBPeripheral?
    private var selected: CBPeripheral?
    private var wantsScan = false
    private var scanUntil: TimeInterval?
    private var reconnectAt: TimeInterval?
    private var reconnectAttempts = 0
    private var closeUntil: TimeInterval?
    private var connectUntil: TimeInterval?
    private var poller: Task<Void, Never>?

    private var connectionID: UUID?
    private var info: CBCharacteristic?
    private var control: CBCharacteristic?
    private var audioUp: CBCharacteristic?
    private var audioDown: CBCharacteristic?
    private var negotiatedSize: Int?
    private var helloQueued = false
    private var automaticSourceRequested = false
    private var helloReplyUntil: TimeInterval?
    private var exchange: Exchange?

    private var writes: [ControlWrite] = []
    private var inFlight: ControlWrite?
    private var writeUntil: TimeInterval?
    private var retryWriteAt: TimeInterval?
    private var audioPumpTurn: BLETurn?

    private var now: TimeInterval { ProcessInfo.processInfo.systemUptime }

    func scan() {
        guard peer == nil else { return }
        selected = nil
        reconnectAt = nil
        wantsScan = true
        devices.removeAll()
        discovered.removeAll()
        ensureManager()
        if let manager, manager.state == .poweredOn { startScanning(manager) }
    }

    func stopScan() {
        wantsScan = false
        scanUntil = nil
        manager?.stopScan()
        if status == .scanning { status = .idle }
    }

    func connect(to id: UUID) {
        guard let target = discovered[id], let manager, manager.state == .poweredOn else { return }
        if peer === target, closeUntil == nil { return }
        stopScan()
        selected = target
        reconnectAttempts = 0
        reconnectAt = now
        status = .connecting
        if peer != nil { closePhysical(reason: "已切换挂件。") }
        tick()
    }

    func disconnect() {
        stopScan()
        selected = nil
        reconnectAt = nil
        status = .idle
        closePhysical(reason: "已断开连接。")
    }

    func cancel(_ turn: BLETurn) {
        guard exchange?.turn == turn else { return }
        discardTurn(.cancelled("已取消这轮对话。"), notifyPeer: true)
    }

    func submitText(_ turn: BLETurn, original: String, translated: String) throws {
        guard let active = exchange, active.turn == turn, active.phase == .processing else {
            throw BLEWireError.invalidTurn
        }
        guard status == .ready, let peer, let maximum = negotiatedSize else { throw BLEWireError.unavailable }
        let size = min(maximum, peer.maximumWriteValueLength(for: .withResponse))
        let packets = try BLEWire.resultText(turn: turn.id, original: original, translated: translated, maxValue: size)
        active.phase = .textQueued
        // Send the captions immediately and leave time for an independently synthesized reply.
        active.deadline = now + 12
        active.limit = active.deadline
        writes.append(contentsOf: packets.map { ControlWrite(data: $0, purpose: .text, turn: turn) })
        pumpControl()
    }

    func finish(_ turn: BLETurn, playback: [Int16]? = nil) throws {
        guard let active = exchange, active.turn == turn, active.phase == .textQueued else {
            throw BLEWireError.invalidTurn
        }
        guard status == .ready else { throw BLEWireError.unavailable }
        if let playback, !playback.isEmpty {
            let output = try BLEAudioOutput(playback)
            let start = try BLEWire.playbackBegin(turn.id, frames: output.frameCount)
            active.phase = .playback
            active.playback = output
            active.deadline = now + 8
            active.limit = now + 60
            writes.append(ControlWrite(data: start, purpose: .playbackBegin, turn: turn))
        } else {
            active.phase = .waitingDone
            active.deadline = now + 10
            active.limit = active.deadline
            writes.append(ControlWrite(data: BLEWire.textOnly(turn.id), purpose: .textOnly, turn: turn))
        }
        pumpControl()
    }

    func submit(_ turn: BLETurn, original: String, translated: String, playback: [Int16]? = nil) throws {
        if let playback, playback.count > BLEWire.maximumPlaybackFrames * IMAADPCM.samplesPerFrame {
            throw BLEWireError.playbackTooLong
        }
        try submitText(turn, original: original, translated: translated)
        try finish(turn, playback: playback)
    }

    private func ensureManager() {
        guard manager == nil else { return }
        manager = CBCentralManager(delegate: self, queue: nil)
        poller = Task { [weak self] in
            while !Task.isCancelled {
                do { try await Task.sleep(for: .milliseconds(200)) }
                catch { return }
                guard let self else { return }
                self.tick()
            }
        }
    }

    private func startScanning(_ central: CBCentralManager) {
        guard wantsScan, peer == nil, !central.isScanning else { return }
        status = .scanning
        scanUntil = now + 15
        central.scanForPeripherals(withServices: [Self.serviceID])
    }

    private func clearSession(_ reason: String) {
        connectionID = nil
        connectUntil = nil
        deviceName = nil
        deviceInfo = nil
        info = nil
        control = nil
        audioUp = nil
        audioDown = nil
        negotiatedSize = nil
        helloQueued = false
        automaticSourceRequested = false
        helloReplyUntil = nil
        inFlight = nil
        writeUntil = nil
        retryWriteAt = nil
        audioPumpTurn = nil
        writes.removeAll(keepingCapacity: true)
        discardTurn(.cancelled(reason), notifyPeer: false)
    }

    private func closePhysical(reason: String) {
        clearSession(reason)
        guard let peer, closeUntil == nil else { return }
        closeUntil = now + 8
        manager?.cancelPeripheralConnection(peer)
    }

    private func scheduleReconnect(_ reason: String, allowed: Bool) {
        if allowed, selected != nil, reconnectAttempts < 3 {
            reconnectAttempts += 1
            reconnectAt = now + TimeInterval(reconnectAttempts)
            status = .reconnecting
        } else {
            selected = nil
            reconnectAt = nil
            status = .failed(reason)
        }
    }

    private func failConnection(_ reason: String, retry: Bool) {
        scheduleReconnect(reason, allowed: retry)
        closePhysical(reason: reason)
    }

    private func ended(_ peripheral: CBPeripheral) {
        guard peer === peripheral else { return }
        let wasClosing = closeUntil != nil
        let previously = status
        peer?.delegate = nil
        peer = nil
        closeUntil = nil
        if !wasClosing {
            let reason = previously == .pairing ? "配对未完成，请在设备页重新连接。" : "挂件连接已中断。"
            clearSession(reason)
            scheduleReconnect(reason, allowed: previously != .pairing)
        }
        tick()
    }

    private func tick() {
        let time = now
        if let scanUntil, time >= scanUntil { stopScan() }
        if let closeUntil, time >= closeUntil {
            let reason = "无法结束蓝牙连接，请重新搜索挂件。"
            peer?.delegate = nil
            peer = nil
            selected = nil
            self.closeUntil = nil
            reconnectAt = nil
            clearSession(reason)
            status = .failed(reason)
        }
        if let connectUntil, time >= connectUntil {
            let pairing = status == .pairing
            failConnection(pairing ? "配对超时，请确认手机和挂件上的六位数字。" : "连接超时，请将挂件移近。",
                           retry: !pairing)
        }
        if let writeUntil, time >= writeUntil {
            failConnection("挂件未回复，已结束这次连接。", retry: status == .ready)
        }
        if let helloReplyUntil, time >= helloReplyUntil, status == .pairing, inFlight == nil {
            self.helloReplyUntil = nil
            helloQueued = false
            queueHelloIfReady()
        }
        if let exchange, time >= min(exchange.deadline, exchange.limit) {
            discardTurn(.cancelled("挂件对话超时，请重试。"), notifyPeer: true)
        }
        if let reconnectAt, time >= reconnectAt, let selected, peer == nil,
           let manager, manager.state == .poweredOn {
            self.reconnectAt = nil
            peer = selected
            connectUntil = time + 15
            manager.connect(selected)
        }
        pumpControl()
    }

    private func queueHelloIfReady() {
        guard status == .pairing, let deviceInfo, control?.isNotifying == true, audioUp?.isNotifying == true,
              !helloQueued else { return }
        helloQueued = true
        automaticSourceRequested = deviceInfo.supportsAutomaticSource
        writes.append(ControlWrite(data: BLEWire.helloRequest(automaticSource: automaticSourceRequested,
                                                              clockSync: deviceInfo.supportsClockSync),
                                   purpose: .hello, turn: nil))
        pumpControl()
    }

    private func queueClockSync() {
        guard status == .ready, deviceInfo?.supportsClockSync == true, inFlight?.purpose != .clockSync,
              !writes.contains(where: { $0.purpose == .clockSync }) else { return }
        let date = Date()
        guard let seconds = UInt32(exactly: date.timeIntervalSince1970.rounded(.down)),
              let offset = Int16(exactly: TimeZone.autoupdatingCurrent.secondsFromGMT(for: date) / 60),
              let data = BLEWire.clockSync(unixSeconds: seconds, offsetMinutes: offset) else { return }
        writes.append(ControlWrite(data: data, purpose: .clockSync, turn: nil))
        pumpControl()
    }

    private func pumpControl() {
        guard closeUntil == nil, let peer, peer.state == .connected, let control, inFlight == nil,
              !writes.isEmpty, retryWriteAt.map({ now >= $0 }) != false else { return }
        retryWriteAt = nil
        let request = writes.removeFirst()
        let capacity = min(negotiatedSize ?? BLEWire.minimumValueLength, peer.maximumWriteValueLength(for: .withResponse))
        guard request.data.count <= capacity else {
            failConnection(BLEWireError.incompatible.localizedDescription, retry: false)
            return
        }
        inFlight = request
        writeUntil = request.purpose == .hello ? connectUntil : now + 5
        peer.writeValue(request.data, for: control, type: .withResponse)
    }

    private func retryControl(_ request: ControlWrite, after seconds: TimeInterval) {
        var retry = request
        retry.retries += 1
        writes.insert(retry, at: 0)
        retryWriteAt = now + seconds
    }

    private func discardTurn(_ outcome: BLETurnOutcome, notifyPeer: Bool) {
        guard let turn = exchange?.turn else { return }
        exchange = nil
        activeTurn = nil
        audioPumpTurn = nil
        writes.removeAll { $0.turn == turn }
        if notifyPeer, status == .ready {
            writes.append(ControlWrite(data: BLEWire.cancel(turn.id), purpose: .cancel, turn: turn))
            pumpControl()
        }
        onTurnEnd?(turn, outcome)
    }

    private func failTurn(_ error: Error) {
        discardTurn(.cancelled(error.localizedDescription), notifyPeer: true)
    }

    private func receiveControl(_ data: Data) throws {
        switch try BLEWire.notice(data) {
        case let .hello(maximumValueLength):
            guard status == .pairing else { return }
            guard helloQueued, let deviceInfo, maximumValueLength <= deviceInfo.maximumValueLength else {
                throw BLEWireError.incompatible
            }
            negotiatedSize = maximumValueLength
            writes.removeAll { $0.purpose == .hello }
            retryWriteAt = nil
            helloReplyUntil = nil
            connectUntil = nil
            // A HELLO indication is sufficient proof of the protected session even
            // if Core Bluetooth dispatches its write completion after the indication.
            if inFlight?.purpose == .hello { writeUntil = now + 5 }
            reconnectAttempts = 0
            status = .ready
        case .helloRejected:
            if status == .pairing { throw BLEWireError.incompatible }
        case let .begin(id, source, target, direction):
            guard status == .ready, let connectionID else { return }
            guard direction != .automatic || automaticSourceRequested else { throw BLEWireError.invalidControl }
            if let current = exchange {
                if current.turn.id == id { return }
                discardTurn(.cancelled("挂件已开始新一轮对话。"), notifyPeer: false)
            }
            let turn = BLETurn(id: id, connectionID: connectionID, source: source, target: target, direction: direction)
            exchange = Exchange(turn: turn, now: now)
            activeTurn = turn
            writes.append(ControlWrite(data: BLEWire.uploadCredit(id), purpose: .uploadCredit, turn: turn))
            pumpControl()
        case let .captureEnd(id, frames):
            guard let active = exchange, active.turn.id == id, active.phase == .receiving else { return }
            try active.recording.expect(frames)
            active.deadline = now + 8
            deliverRecordingIfReady(active)
        case let .playbackCredit(id, limit):
            guard let active = exchange, active.turn.id == id, active.phase == .playback else { return }
            try active.playback?.grant(limit)
            active.deadline = now + 8
            pumpAudio()
        case let .cancelled(id, reason):
            guard exchange?.turn.id == id else { return }
            let messages = [1: "挂件已取消这轮对话。", 2: "挂件传输中断，请重试。", 3: "挂件音频发生问题。",
                            4: "挂件无法处理这轮对话的数据。", 5: "挂件等待超时，请重试。"]
            discardTurn(.cancelled(messages[Int(reason)] ?? "挂件已结束这轮对话。"), notifyPeer: false)
        case let .done(id):
            guard exchange?.turn.id == id, exchange?.phase == .waitingDone else { return }
            discardTurn(.done, notifyPeer: false)
        case .clockRequest:
            queueClockSync()
        }
    }

    private func receiveAudio(_ data: Data) throws {
        guard let active = exchange, active.phase == .receiving else { return }
        // Ignore a fragment tagged with a previously discarded turn before validating its remainder.
        let head = Array(data.prefix(2))
        if head.count == 2, BLEWire.word(head, 0) != active.turn.id { return }
        let fragment = try BLEAudioFragment(data)
        try active.recording.append(fragment)
        if active.recording.expectedFrames != nil { active.deadline = now + 8 }
        else { active.deadline = max(active.deadline, now + 8) }
        deliverRecordingIfReady(active)
    }

    private func deliverRecordingIfReady(_ active: Exchange) {
        guard active.recording.isComplete else { return }
        let pcm = active.recording.samples
        active.recording = BLEAudioAssembly()
        active.phase = .processing
        active.deadline = now + 27
        active.limit = active.deadline
        onAudioTurn?(BLEAudioTurn(turn: active.turn, pcm: pcm))
    }

    private func pumpAudio() {
        guard let active = exchange, active.phase == .playback, active.playbackBeginConfirmed,
              audioPumpTurn == nil, let peer, let audioDown, let maximum = negotiatedSize, status == .ready else { return }
        let capacity = min(maximum, peer.maximumWriteValueLength(for: .withoutResponse))
        do {
            for _ in 0..<8 {
                guard peer.canSendWriteWithoutResponse,
                      let packet = try active.playback?.next(turn: active.turn.id, maxValue: capacity) else { return }
                peer.writeValue(packet, for: audioDown, type: .withoutResponse)
                active.deadline = now + 8
                if let output = active.playback, output.isComplete {
                    active.playback = nil
                    active.phase = .waitingDone
                    active.deadline = now + Double(output.frameCount) * 0.02 + 8
                    active.limit = active.deadline
                    return
                }
            }
        } catch {
            failTurn(error)
            return
        }
        let turn = active.turn
        audioPumpTurn = turn
        Task { [weak self] in
            if capacity < maximum { try? await Task.sleep(for: .milliseconds(10)) }
            else { await Task.yield() }
            guard let self, self.audioPumpTurn == turn else { return }
            self.audioPumpTurn = nil
            self.pumpAudio()
        }
    }
}

extension DumplingBluetooth: @preconcurrency CBCentralManagerDelegate, @preconcurrency CBPeripheralDelegate {
    func centralManagerDidUpdateState(_ central: CBCentralManager) {
        guard central === manager else { return }
        if central.state == .poweredOn {
            if case .unavailable = status { status = .idle }
            startScanning(central)
            tick()
            return
        }
        if central.state == .unknown { return }
        let reason: String
        switch central.state {
        case .poweredOff: reason = "请开启 iPhone 蓝牙。"
        case .unauthorized: reason = "请在 iPhone 设置中允许饺子游使用蓝牙。"
        case .unsupported: reason = "这部设备不支持低功耗蓝牙。"
        default: reason = "蓝牙暂时无法使用。"
        }
        manager?.stopScan()
        scanUntil = nil
        reconnectAt = nil
        selected = nil
        closeUntil = nil
        peer?.delegate = nil
        peer = nil
        clearSession(reason)
        status = .unavailable(reason)
    }

    func centralManager(_ central: CBCentralManager, didDiscover peripheral: CBPeripheral,
                        advertisementData: [String: Any], rssi RSSI: NSNumber) {
        guard central === manager, wantsScan, discovered[peripheral.identifier] != nil || discovered.count < 32 else {
            return
        }
        let name = (advertisementData[CBAdvertisementDataLocalNameKey] as? String) ?? peripheral.name ?? "Dumpling Go"
        let device = BLEDevice(id: peripheral.identifier, name: name, rssi: RSSI.intValue)
        discovered[device.id] = peripheral
        if let index = devices.firstIndex(where: { $0.id == device.id }) {
            devices[index] = device
        } else {
            devices.append(device)
        }
        devices.sort { $0.rssi > $1.rssi }
    }

    func centralManager(_ central: CBCentralManager, didConnect peripheral: CBPeripheral) {
        guard central === manager, peer === peripheral else { return }
        guard closeUntil == nil, selected === peripheral else {
            central.cancelPeripheralConnection(peripheral)
            return
        }
        connectionID = UUID()
        deviceName = peripheral.name ?? devices.first(where: { $0.id == peripheral.identifier })?.name ?? "Dumpling Go"
        connectUntil = now + 10
        peripheral.delegate = self
        peripheral.discoverServices([Self.serviceID])
    }

    func centralManager(_ central: CBCentralManager, didFailToConnect peripheral: CBPeripheral, error: Error?) {
        guard central === manager else { return }
        ended(peripheral)
    }

    func centralManager(_ central: CBCentralManager, didDisconnectPeripheral peripheral: CBPeripheral, error: Error?) {
        guard central === manager else { return }
        ended(peripheral)
    }

    func peripheral(_ peripheral: CBPeripheral, didDiscoverServices error: Error?) {
        guard peer === peripheral, connectionID != nil else { return }
        guard error == nil, let service = peripheral.services?.first(where: { $0.uuid == Self.serviceID }) else {
            failConnection("找不到饺子游设备服务。", retry: false)
            return
        }
        peripheral.discoverCharacteristics([Self.infoID, Self.controlID, Self.audioUpID, Self.audioDownID], for: service)
    }

    func peripheral(_ peripheral: CBPeripheral, didDiscoverCharacteristicsFor service: CBService, error: Error?) {
        guard peer === peripheral, connectionID != nil, service.uuid == Self.serviceID else { return }
        guard error == nil, let characteristics = service.characteristics,
              let info = characteristics.first(where: { $0.uuid == Self.infoID }), info.properties.contains(.read),
              let control = characteristics.first(where: { $0.uuid == Self.controlID }),
              control.properties.contains(.indicate), control.properties.contains(.write),
              let audioUp = characteristics.first(where: { $0.uuid == Self.audioUpID }), audioUp.properties.contains(.notify),
              let audioDown = characteristics.first(where: { $0.uuid == Self.audioDownID }),
              audioDown.properties.contains(.writeWithoutResponse) else {
            failConnection(BLEWireError.incompatible.localizedDescription, retry: false)
            return
        }
        self.info = info
        self.control = control
        self.audioUp = audioUp
        self.audioDown = audioDown
        status = .pairing
        connectUntil = now + 42
        peripheral.readValue(for: info)
    }

    func peripheral(_ peripheral: CBPeripheral, didModifyServices invalidatedServices: [CBService]) {
        guard peer === peripheral, connectionID != nil,
              invalidatedServices.contains(where: { $0.uuid == Self.serviceID }) else { return }
        failConnection("挂件服务已更新，正在重新连接。", retry: true)
    }

    func peripheral(_ peripheral: CBPeripheral, didUpdateNotificationStateFor characteristic: CBCharacteristic, error: Error?) {
        guard peer === peripheral, connectionID != nil, characteristic === control || characteristic === audioUp else { return }
        guard error == nil, characteristic.isNotifying else {
            failConnection("无法订阅挂件，请重新连接。", retry: status == .ready)
            return
        }
        queueHelloIfReady()
    }

    func peripheral(_ peripheral: CBPeripheral, didUpdateValueFor characteristic: CBCharacteristic, error: Error?) {
        guard peer === peripheral, connectionID != nil else { return }
        if characteristic === info {
            guard let control, let audioUp, error == nil, let bytes = characteristic.value,
                  let parsed = try? BLEWire.deviceInfo(bytes) else {
                failConnection(BLEWireError.incompatible.localizedDescription, retry: false)
                return
            }
            deviceInfo = parsed
            peripheral.setNotifyValue(true, for: control)
            peripheral.setNotifyValue(true, for: audioUp)
            return
        }
        guard characteristic === control || characteristic === audioUp else { return }
        guard error == nil, let bytes = characteristic.value else {
            failConnection("无法接收挂件数据，请重新连接。", retry: status == .ready)
            return
        }
        do {
            if characteristic === control { try receiveControl(bytes) }
            else { try receiveAudio(bytes) }
        } catch {
            if status == .pairing || exchange == nil {
                failConnection(error.localizedDescription, retry: false)
            } else {
                failTurn(error)
            }
        }
    }

    func peripheral(_ peripheral: CBPeripheral, didWriteValueFor characteristic: CBCharacteristic, error: Error?) {
        guard peer === peripheral, connectionID != nil, characteristic === control, let request = inFlight else { return }
        inFlight = nil
        writeUntil = nil
        if request.purpose == .hello, status == .ready {
            pumpControl()
            return
        }
        if let turn = request.turn, exchange?.turn != turn, request.purpose != .cancel {
            pumpControl()
            return
        }
        if let error {
            if request.purpose == .clockSync {
                pumpControl()
                return
            }
            let code = (error as? CBATTError)?.code
            let needsPairing = code == .insufficientAuthentication || code == .insufficientEncryption ||
                               code == .insufficientEncryptionKeySize
            if request.purpose == .hello, status == .pairing, needsPairing {
                retryControl(request, after: 0.8)
                return
            }
            if code == .insufficientResources, request.retries < 5 {
                retryControl(request, after: 0.15)
                return
            }
            failConnection("挂件未接受蓝牙指令，请重新连接。", retry: status == .ready)
            return
        }

        switch request.purpose {
        case .hello:
            helloReplyUntil = now + 4
        case .playbackBegin:
            if let active = exchange, active.turn == request.turn {
                active.playbackBeginConfirmed = true
                active.deadline = now + 8
                active.limit = now + 60
                pumpAudio()
            }
        case .textOnly:
            if let active = exchange, active.turn == request.turn {
                active.deadline = now + 8
                active.limit = active.deadline
            }
        default:
            break
        }
        pumpControl()
    }

    func peripheralIsReady(toSendWriteWithoutResponse peripheral: CBPeripheral) {
        guard peer === peripheral, connectionID != nil else { return }
        pumpAudio()
    }
}
