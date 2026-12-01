// SPDX-License-Identifier: Apache-2.0
package cloud.alvinedge.dumplinggo.ble

import android.annotation.SuppressLint
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothGatt
import android.bluetooth.BluetoothGattCallback
import android.bluetooth.BluetoothGattCharacteristic
import android.bluetooth.BluetoothGattDescriptor
import android.bluetooth.BluetoothManager
import android.bluetooth.BluetoothProfile
import android.bluetooth.BluetoothStatusCodes
import android.bluetooth.le.BluetoothLeScanner
import android.bluetooth.le.ScanCallback
import android.bluetooth.le.ScanFilter
import android.bluetooth.le.ScanResult
import android.bluetooth.le.ScanSettings
import android.content.Context
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.os.ParcelUuid
import android.os.SystemClock
import java.io.Closeable
import java.util.ArrayDeque
import java.util.UUID

enum class BleState { DISCONNECTED, SCANNING, CONNECTING, PAIRING, READY, ERROR }

data class BleDevice(val address: String, val name: String, val rssi: Int)

interface BleListener {
    fun onState(state: BleState, message: String?) {}
    fun onDevices(devices: List<BleDevice>) {}
    fun onTurn(turn: BleTurn) {}
    fun onPcm(turn: BleTurn, pcm: ShortArray) {}
    fun onTurnEnded(turn: BleTurn, reason: String?) {}
}

/** BLE work and listener callbacks are serialized on the Android main looper. */
@SuppressLint("MissingPermission")
@Suppress("DEPRECATION")
class DumplingBle(
    context: Context,
    private val listener: BleListener,
    private val enableAutomaticDirection: Boolean = false,
) : Closeable {
    private enum class Stage { DOWN, CONNECT, MTU, SERVICES, INFO, CONTROL_CCCD, AUDIO_CCCD, HELLO, READY }

    private data class Outgoing(val uuid: UUID, val value: ByteArray, val serial: Long = 0)

    private class ActiveTurn(val turn: BleTurn) {
        val capture = CaptureAssembler(turn.id)
        var delivered = false
        var resultStarted = false
        var resultFinalized = false
        var audio = ShortArray(0)
        var frameCount = 0
        var credit = 0
        var sequence = 0
        var offset = 0
        var cachedFrame: ByteArray? = null
    }

    private val appContext = context.applicationContext
    private val manager = appContext.getSystemService(BluetoothManager::class.java)
    private val handler = Handler(Looper.getMainLooper())
    private val seen = linkedMapOf<String, BleDevice>()
    private val writes = ArrayDeque<Outgoing>()
    private var scan: BluetoothLeScanner? = null
    private var gatt: BluetoothGatt? = null
    private var stage = Stage.DOWN
    private var control: BluetoothGattCharacteristic? = null
    private var audioUp: BluetoothGattCharacteristic? = null
    private var audioDown: BluetoothGattCharacteristic? = null
    private var activeWrite: Outgoing? = null
    private var writeBusySince: Long? = null
    private var turn: ActiveTurn? = null
    private var serial = 0L
    private var mtu = 23
    private var deviceCap = Wire.MAX_VALUE
    private var automaticDirection = false
    private var capacity = 20
    private var disposed = false

    private val scanTimeout = Runnable {
        stopScanInternal()
        if (gatt == null) listener.onState(BleState.DISCONNECTED, "掃描完成")
    }
    private val setupTimeout = Runnable {
        if (stage != Stage.READY && gatt != null) fail("連接逾時，請重新連接掛件")
    }
    private val mtuTimeout = Runnable {
        if (stage == Stage.MTU) discover()
    }
    private val helloRetry = Runnable {
        if (stage == Stage.HELLO && activeWrite == null && writes.isEmpty()) {
            writes.add(Outgoing(Wire.control, Wire.hello(automaticDirection)))
            pumpWrites()
        }
    }
    private val retryWrite = Runnable { pumpWrites() }
    private val writeTimeout = Runnable {
        if (activeWrite != null) fail("掛件未回應資料寫入")
    }
    private val captureTimeout = Runnable {
        turn?.takeIf { !it.delivered }?.let { abortTurn(it, "錄音資料未收齊，請重說") }
    }

    private val scannerCallback = object : ScanCallback() {
        override fun onScanResult(callbackType: Int, result: ScanResult) = dispatch {
            recordScan(result)
        }

        override fun onBatchScanResults(results: MutableList<ScanResult>) = dispatch {
            results.forEach(::recordScan)
        }

        override fun onScanFailed(errorCode: Int) = dispatch {
            if (scan != null) {
                stopScanInternal()
                listener.onState(BleState.ERROR, "無法掃描掛件（$errorCode）")
            }
        }
    }

    fun startScan() = dispatch {
        if (gatt != null || scan != null) return@dispatch
        try {
            val adapter = manager?.adapter
            val scanner = adapter?.takeIf { it.isEnabled }?.bluetoothLeScanner
            if (scanner == null) {
                listener.onState(BleState.ERROR, "請開啟藍牙")
                return@dispatch
            }
            seen.clear()
            listener.onDevices(emptyList())
            scan = scanner
            val filter = ScanFilter.Builder().setServiceUuid(ParcelUuid(Wire.service)).build()
            val settings = ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build()
            scanner.startScan(listOf(filter), settings, scannerCallback)
            listener.onState(BleState.SCANNING, null)
            handler.postDelayed(scanTimeout, 12000)
        } catch (_: SecurityException) {
            stopScanInternal()
            listener.onState(BleState.ERROR, "請授予附近裝置權限")
        } catch (_: IllegalStateException) {
            stopScanInternal()
            listener.onState(BleState.ERROR, "藍牙不可用，請重試")
        }
    }

    fun stopScan() = dispatch {
        if (scan != null) {
            stopScanInternal()
            listener.onState(BleState.DISCONNECTED, null)
        }
    }

    fun connect(address: String) = dispatch {
        stopScanInternal()
        release("已切換掛件")
        try {
            val adapter = manager?.adapter
            if (adapter == null || !adapter.isEnabled) {
                fail("請開啟藍牙")
                return@dispatch
            }
            val device = adapter.getRemoteDevice(address)
            stage = Stage.CONNECT
            gatt = device.connectGatt(appContext, false, callbacks, BluetoothDevice.TRANSPORT_LE)
            if (gatt == null) {
                fail("無法連接掛件")
                return@dispatch
            }
            listener.onState(BleState.CONNECTING, null)
            handler.postDelayed(setupTimeout, 15000)
        } catch (_: IllegalArgumentException) {
            fail("找不到掛件")
        } catch (_: SecurityException) {
            fail("請授予附近裝置權限")
        }
    }

    fun disconnect() = dispatch {
        stopScanInternal()
        release("已中斷連接")
        listener.onState(BleState.DISCONNECTED, null)
    }

    override fun close() {
        dispatch {
            disposed = true
            stopScanInternal()
            release("已中斷連接")
        }
    }

    fun cancel(turn: BleTurn) = dispatch {
        this.turn?.takeIf { it.turn == turn }?.let { abortTurn(it, "已取消") }
    }

    fun sendText(turn: BleTurn, original: String, translated: String) = dispatch {
        val current = this.turn?.takeIf { it.turn == turn && it.delivered && !it.resultStarted }
            ?: return@dispatch
        if (queueText(current, original, translated)) pumpWrites()
    }

    /** Optional speech is signed mono PCM at 16 kHz. A null value completes the text-only result. */
    fun finishWithSpeech(turn: BleTurn, speech: ShortArray?) = dispatch {
        val current = this.turn?.takeIf { it.turn == turn && it.resultStarted && !it.resultFinalized }
            ?: return@dispatch
        queueSpeech(current, speech)
        pumpWrites()
    }

    fun sendResult(turn: BleTurn, original: String, translated: String, speech: ShortArray?) = dispatch {
        val current = this.turn?.takeIf { it.turn == turn && it.delivered && !it.resultStarted }
            ?: return@dispatch
        if (!queueText(current, original, translated)) return@dispatch
        queueSpeech(current, speech)
        pumpWrites()
    }

    private fun queueText(current: ActiveTurn, original: String, translated: String): Boolean {
        val first = Wire.text(original)
        val second = Wire.text(translated)
        if (first.isEmpty() || second.isEmpty()) {
            abortTurn(current, "沒有可傳送的譯文")
            return false
        }
        current.resultStarted = true
        Wire.resultText(current.turn.id, first, second, capacity)
            .forEach { queueControl(it, current.turn.serial) }
        return true
    }

    private fun queueSpeech(current: ActiveTurn, speech: ShortArray?) {
        current.resultFinalized = true
        val limit = Wire.MAX_PLAY * Wire.FRAME_SAMPLES
        if (speech != null && speech.isNotEmpty()) {
            current.audio = speech.copyOf(minOf(speech.size, limit))
            current.frameCount = (current.audio.size + Wire.FRAME_SAMPLES - 1) / Wire.FRAME_SAMPLES
        }
        val terminal = if (current.frameCount == 0) Wire.turnValue(Wire.TEXT_ONLY, current.turn.id)
        else Wire.turnValue(Wire.PLAY_BEGIN, current.turn.id, current.frameCount)
        queueControl(terminal, current.turn.serial)
    }

    private fun recordScan(result: ScanResult) {
        if (scan == null) return
        val device = try {
            BleDevice(result.device.address, result.scanRecord?.deviceName ?: "Dumpling Go", result.rssi)
        } catch (_: SecurityException) {
            fail("請授予附近裝置權限")
            return
        }
        if (seen.put(device.address, device) != device) {
            listener.onDevices(seen.values.sortedByDescending { it.rssi })
        }
    }

    private fun stopScanInternal() {
        handler.removeCallbacks(scanTimeout)
        val scanner = scan
        scan = null
        if (scanner != null) runCatching { scanner.stopScan(scannerCallback) }
    }

    private fun release(reason: String) {
        listOf(setupTimeout, mtuTimeout, helloRetry, retryWrite, writeTimeout, captureTimeout)
            .forEach(handler::removeCallbacks)
        val previous = gatt
        gatt = null
        stage = Stage.DOWN
        control = null
        audioUp = null
        audioDown = null
        activeWrite = null
        writeBusySince = null
        writes.clear()
        mtu = 23
        deviceCap = Wire.MAX_VALUE
        automaticDirection = false
        capacity = 20
        turn?.let { finishTurn(it, reason) }
        if (previous != null) {
            runCatching { previous.disconnect() }
            runCatching { previous.close() }
        }
    }

    private fun fail(message: String) {
        stopScanInternal()
        release(message)
        listener.onState(BleState.ERROR, message)
    }

    private fun dispatch(action: () -> Unit) {
        if (Looper.myLooper() == Looper.getMainLooper()) {
            if (!disposed) action()
        } else handler.post { if (!disposed) action() }
    }

    private fun callback(peer: BluetoothGatt, action: () -> Unit) {
        handler.post {
            if (!disposed && gatt === peer) {
                try {
                    action()
                } catch (_: SecurityException) {
                    fail("請授予附近裝置權限")
                }
            }
        }
    }

    private val callbacks = object : BluetoothGattCallback() {
        override fun onConnectionStateChange(peer: BluetoothGatt, status: Int, state: Int) = callback(peer) {
            if (status != BluetoothGatt.GATT_SUCCESS || state == BluetoothProfile.STATE_DISCONNECTED) {
                release("與掛件的連接已中斷")
                listener.onState(BleState.DISCONNECTED, "與掛件的連接已中斷（$status）")
            } else if (state == BluetoothProfile.STATE_CONNECTED && stage == Stage.CONNECT) {
                handler.removeCallbacks(setupTimeout)
                handler.postDelayed(setupTimeout, 55000)
                stage = Stage.MTU
                peer.requestConnectionPriority(BluetoothGatt.CONNECTION_PRIORITY_HIGH)
                if (peer.requestMtu(247)) handler.postDelayed(mtuTimeout, 2000)
                else discover()
            }
        }

        override fun onMtuChanged(peer: BluetoothGatt, value: Int, status: Int) = callback(peer) {
            if (status == BluetoothGatt.GATT_SUCCESS && value >= 23) mtu = value
            if (stage == Stage.MTU) discover()
        }

        override fun onServicesDiscovered(peer: BluetoothGatt, status: Int) = callback(peer) {
            if (stage != Stage.SERVICES) return@callback
            val service = peer.getService(Wire.service)
            val info = service?.getCharacteristic(Wire.info)
            control = service?.getCharacteristic(Wire.control)
            audioUp = service?.getCharacteristic(Wire.audioUp)
            audioDown = service?.getCharacteristic(Wire.audioDown)
            if (status != BluetoothGatt.GATT_SUCCESS || info == null ||
                control == null || audioUp == null || audioDown == null) {
                fail("掛件韌體未提供所需的 BLE 服務")
                return@callback
            }
            stage = Stage.INFO
            if (!peer.readCharacteristic(info)) fail("無法讀取掛件資訊")
        }

        override fun onCharacteristicRead(peer: BluetoothGatt, characteristic: BluetoothGattCharacteristic,
                                          value: ByteArray, status: Int) {
            val copy = value.copyOf()
            callback(peer) { readDeviceInfo(characteristic.uuid, copy, status) }
        }

        override fun onCharacteristicRead(peer: BluetoothGatt, characteristic: BluetoothGattCharacteristic,
                                          status: Int) {
            if (Build.VERSION.SDK_INT >= 33) return
            val copy = characteristic.value?.copyOf() ?: ByteArray(0)
            callback(peer) { readDeviceInfo(characteristic.uuid, copy, status) }
        }

        override fun onDescriptorWrite(peer: BluetoothGatt, descriptor: BluetoothGattDescriptor,
                                      status: Int) = callback(peer) {
            val currentStage = stage
            val expected = when (currentStage) {
                Stage.CONTROL_CCCD -> Wire.control
                Stage.AUDIO_CCCD -> Wire.audioUp
                else -> return@callback
            }
            if (descriptor.uuid != Wire.cccd || descriptor.characteristic.uuid != expected) return@callback
            if (status == BluetoothGatt.GATT_SUCCESS) {
                if (currentStage == Stage.CONTROL_CCCD) subscribe(Stage.AUDIO_CCCD)
                else {
                    stage = Stage.HELLO
                    helloRetry.run()
                }
            } else if (authPending(status)) {
                handler.postDelayed({
                    if (gatt === peer && stage == currentStage) subscribe(currentStage)
                }, 750)
            } else fail("無法訂閱掛件藍牙服務（$status）")
        }

        override fun onCharacteristicChanged(peer: BluetoothGatt, characteristic: BluetoothGattCharacteristic,
                                             value: ByteArray) {
            val copy = value.copyOf()
            callback(peer) { readNotification(characteristic.uuid, copy) }
        }

        override fun onCharacteristicChanged(peer: BluetoothGatt, characteristic: BluetoothGattCharacteristic) {
            if (Build.VERSION.SDK_INT >= 33) return
            val copy = characteristic.value?.copyOf() ?: return
            callback(peer) { readNotification(characteristic.uuid, copy) }
        }

        override fun onCharacteristicWrite(peer: BluetoothGatt, characteristic: BluetoothGattCharacteristic,
                                           status: Int) = callback(peer) {
            completeWrite(characteristic.uuid, status)
        }
    }

    private fun discover() {
        val peer = gatt ?: return
        handler.removeCallbacks(mtuTimeout)
        stage = Stage.SERVICES
        try {
            if (!peer.discoverServices()) fail("無法探索掛件藍牙服務")
        } catch (_: SecurityException) {
            fail("請授予附近裝置權限")
        }
    }

    private fun readDeviceInfo(uuid: UUID, value: ByteArray, status: Int) {
        if (stage != Stage.INFO || uuid != Wire.info) return
        val info = Wire.deviceInfo(value)
        if (status != BluetoothGatt.GATT_SUCCESS || info == null) {
            fail("掛件的協議版本不相容")
            return
        }
        deviceCap = info.capacity
        automaticDirection = enableAutomaticDirection && info.automaticDirection
        listener.onState(BleState.PAIRING, "請確認手機與掛件上的六位數字相同")
        subscribe(Stage.CONTROL_CCCD)
    }

    private fun subscribe(target: Stage) {
        val peer = gatt ?: return
        val characteristic = if (target == Stage.CONTROL_CCCD) control else audioUp
        val descriptor = characteristic?.getDescriptor(Wire.cccd)
        val value = if (target == Stage.CONTROL_CCCD) BluetoothGattDescriptor.ENABLE_INDICATION_VALUE
        else BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE
        stage = target
        try {
            if (characteristic == null || descriptor == null || !peer.setCharacteristicNotification(characteristic, true)) {
                fail("掛件缺少可用的通知特徵")
                return
            }
            val accepted = if (Build.VERSION.SDK_INT >= 33) {
                peer.writeDescriptor(descriptor, value) == BluetoothStatusCodes.SUCCESS
            } else {
                descriptor.value = value
                peer.writeDescriptor(descriptor)
            }
            if (!accepted) fail("無法啟用掛件通知")
        } catch (_: SecurityException) {
            fail("請授予附近裝置權限")
        }
    }

    private fun authPending(status: Int) = status == 5 || status == 8 || status == 15

    private fun queueControl(value: ByteArray, serial: Long) {
        writes.add(Outgoing(Wire.control, value, serial))
    }

    private fun pumpWrites() {
        if (activeWrite != null) return
        val peer = gatt ?: return
        val queued = writes.peek()
        val next = queued ?: nextAudio()
        if (next == null) {
            writeBusySince = null
            return
        }
        val characteristic = (if (next.uuid == Wire.control) control else audioDown) ?: return
        val kind = if (next.uuid == Wire.control) BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT
        else BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE
        try {
            val result = if (Build.VERSION.SDK_INT >= 33) peer.writeCharacteristic(characteristic, next.value, kind)
            else {
                characteristic.writeType = kind
                characteristic.value = next.value
                if (peer.writeCharacteristic(characteristic)) BluetoothStatusCodes.SUCCESS
                else BluetoothStatusCodes.ERROR_GATT_WRITE_REQUEST_BUSY
            }
            if (result == BluetoothStatusCodes.SUCCESS) {
                if (queued != null) writes.remove()
                activeWrite = next
                writeBusySince = null
                handler.removeCallbacks(retryWrite)
                // Android can keep an authenticated write pending while the
                // user finishes the system Numeric Comparison prompt.
                handler.postDelayed(writeTimeout, if (next.serial == 0L) 50000 else 8000)
            } else if (result == BluetoothStatusCodes.ERROR_GATT_WRITE_REQUEST_BUSY) {
                val now = SystemClock.uptimeMillis()
                val since = writeBusySince ?: now.also { writeBusySince = it }
                if (now - since >= 8000) {
                    fail("掛件資料傳輸逾時")
                    return
                }
                handler.removeCallbacks(retryWrite)
                handler.postDelayed(retryWrite, 30)
            } else fail("掛件無法接收資料（$result）")
        } catch (_: SecurityException) {
            fail("請授予附近裝置權限")
        }
    }

    private fun completeWrite(uuid: UUID, status: Int) {
        val operation = activeWrite?.takeIf { it.uuid == uuid } ?: return
        activeWrite = null
        handler.removeCallbacks(writeTimeout)
        if (operation.serial == 0L) {
            if (stage == Stage.HELLO) {
                if (status == BluetoothGatt.GATT_SUCCESS || authPending(status)) {
                    handler.removeCallbacks(helloRetry)
                    handler.postDelayed(helloRetry, 1000)
                } else {
                    fail("掛件未能完成配對（$status）")
                    return
                }
            }
        } else {
            val current = turn?.takeIf { it.turn.serial == operation.serial }
            if (current != null) {
                if (status != BluetoothGatt.GATT_SUCCESS) {
                    abortTurn(current, "傳輸未完成，請重試")
                    return
                }
                if (uuid == Wire.audioDown) {
                    current.offset += operation.value.size - Wire.AUDIO_HEADER
                    if (current.offset == Wire.FRAME_BYTES) {
                        current.sequence++
                        current.offset = 0
                        current.cachedFrame = null
                    }
                }
            } else if (uuid == Wire.control && Wire.u8(operation.value, 0) == Wire.CANCEL &&
                status != BluetoothGatt.GATT_SUCCESS) {
                fail("無法取消掛件的當前會話")
                return
            }
        }
        pumpWrites()
    }

    private fun nextAudio(): Outgoing? {
        val current = turn ?: return null
        if (current.sequence >= current.credit || current.sequence >= current.frameCount) return null
        val frame = current.cachedFrame ?: ImaAdpcm.encode(current.audio, current.sequence * Wire.FRAME_SAMPLES)
            .also { current.cachedFrame = it }
        val packet = Wire.fragment(current.turn.id, current.sequence, current.offset, frame, capacity)
        return Outgoing(Wire.audioDown, packet, current.turn.serial)
    }

    private fun readNotification(uuid: UUID, value: ByteArray) {
        if (value.isEmpty()) return
        if (uuid == Wire.audioUp && stage == Stage.READY) {
            val current = turn ?: return
            if (current.delivered || value.size < 2 || Wire.u16(value, 0) != current.turn.id) return
            if (value.size > Wire.MAX_VALUE || !current.capture.receive(value)) {
                abortTurn(current, "錄音封包不完整，請重說")
            } else deliverCapture(current)
        } else if (uuid == Wire.control) readControl(value)
    }

    private fun readControl(value: ByteArray) {
        val opcode = Wire.u8(value, 0)
        if (stage == Stage.HELLO) {
            if (opcode == Wire.HELLO_REJECT) {
                fail("掛件與 App 的協議版本不相容")
            } else if (opcode == Wire.HELLO_ACK) {
                val cap = Wire.helloCap(value)
                if (cap == null) {
                    fail("掛件送出了無法辨識的協議參數")
                    return
                }
                capacity = minOf(mtu - 3, cap, deviceCap)
                stage = Stage.READY
                writes.removeAll { it.serial == 0L }
                handler.removeCallbacks(setupTimeout)
                handler.removeCallbacks(helloRetry)
                listener.onState(BleState.READY, null)
            }
            return
        }
        if (stage != Stage.READY) return
        if (opcode == Wire.BEGIN) {
            val next = Wire.begin(value, ++serial, automaticDirection) ?: return
            if (turn?.turn?.id == next.id) return
            turn?.let { finishTurn(it, "掛件已開始新的一句") }
            if (stage != Stage.READY) return
            val current = ActiveTurn(next)
            turn = current
            queueControl(Wire.turnValue(Wire.UPLOAD_CREDIT, next.id, Wire.MAX_CAPTURE), next.serial)
            listener.onTurn(next)
            pumpWrites()
            return
        }
        val current = turn ?: return
        if (value.size < 3 || Wire.u16(value, 1) != current.turn.id) return
        when (opcode) {
            Wire.CAPTURE_END -> {
                if (current.delivered) return
                if (value.size != 5 || !current.capture.end(Wire.u16(value, 3))) {
                    abortTurn(current, "掛件回傳的錄音長度無效")
                } else {
                    handler.removeCallbacks(captureTimeout)
                    handler.postDelayed(captureTimeout, 4000)
                    deliverCapture(current)
                }
            }
            Wire.PLAY_CREDIT -> {
                if (value.size != 5 || current.frameCount == 0) return
                val cap = Wire.u16(value, 3)
                if (cap !in 1..current.frameCount) {
                    abortTurn(current, "掛件回傳的播報額度無效")
                } else if (cap > current.credit) {
                    current.credit = cap
                    pumpWrites()
                }
            }
            Wire.DONE -> if (value.size == 3) finishTurn(current, null)
            Wire.CANCELLED -> if (value.size == 4) finishTurn(current, cancellation(Wire.u8(value, 3)))
        }
    }

    private fun deliverCapture(current: ActiveTurn) {
        if (current.delivered) return
        val pcm = current.capture.complete() ?: return
        current.delivered = true
        handler.removeCallbacks(captureTimeout)
        listener.onPcm(current.turn, pcm)
    }

    private fun cancellation(reason: Int) = when (reason) {
        1 -> "已在掛件上取消"
        2 -> "掛件的資料傳輸中斷"
        3 -> "掛件音訊出錯"
        4 -> "掛件拒絕了資料格式"
        5 -> "掛件等待逾時"
        else -> "掛件已取消這一句"
    }

    private fun abortTurn(current: ActiveTurn, message: String) {
        val peer = gatt
        finishTurn(current, message)
        if (gatt !== peer || stage != Stage.READY) return
        writes.addFirst(Outgoing(Wire.control, Wire.turnValue(Wire.CANCEL, current.turn.id), current.turn.serial))
        pumpWrites()
    }

    private fun finishTurn(current: ActiveTurn, message: String?) {
        if (turn !== current) return
        turn = null
        handler.removeCallbacks(captureTimeout)
        writes.removeAll { it.serial == current.turn.serial }
        listener.onTurnEnded(current.turn, message)
    }
}
