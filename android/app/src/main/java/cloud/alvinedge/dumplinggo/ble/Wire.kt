// SPDX-License-Identifier: Apache-2.0
package cloud.alvinedge.dumplinggo.ble

import java.util.UUID
import kotlin.math.abs

enum class BleLanguage(val tag: String) {
    ZH("zh-CN"), EN("en-US"), JA("ja-JP"), KO("ko-KR")
}

@ConsistentCopyVisibility
data class BleTurn internal constructor(
    val id: Int,
    val source: BleLanguage,
    val target: BleLanguage,
    internal val serial: Long,
    val isAutomatic: Boolean = false,
)

internal object Wire {
    val service: UUID = uuid("60")
    val info: UUID = uuid("61")
    val control: UUID = uuid("62")
    val audioUp: UUID = uuid("63")
    val audioDown: UUID = uuid("64")
    val cccd: UUID = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb")

    const val HELLO = 0x01
    const val UPLOAD_CREDIT = 0x02
    const val RESULT_LENGTHS = 0x10
    const val TEXT_CHUNK = 0x11
    const val PLAY_BEGIN = 0x12
    const val CANCEL = 0x13
    const val TEXT_ONLY = 0x14
    const val CLOCK_SYNC = 0x15
    const val HELLO_ACK = 0x81
    const val BEGIN = 0x82
    const val CAPTURE_END = 0x83
    const val CANCELLED = 0x84
    const val PLAY_CREDIT = 0x85
    const val DONE = 0x86
    const val HELLO_REJECT = 0x87
    const val CLOCK_REQUEST = 0x88

    const val SAMPLE_RATE = 16000
    const val FRAME_SAMPLES = 320
    const val FRAME_BYTES = 164
    const val MAX_CAPTURE = 600
    const val MAX_PLAY = 1200
    const val AUDIO_HEADER = 5
    const val MAX_VALUE = 244
    private const val CAPABILITY_ADPCM = 0x0001
    private const val CAPABILITY_AUTOMATIC_DIRECTION = 0x0002
    private const val CAPABILITY_CLOCK_SYNC = 0x0200

    private fun uuid(suffix: String) = UUID.fromString("f1c5e400-10a7-41f1-8d4d-2d1dec5a17$suffix")

    fun u8(value: ByteArray, offset: Int) = value[offset].toInt() and 255

    fun u16(value: ByteArray, offset: Int) = u8(value, offset) or (u8(value, offset + 1) shl 8)

    fun put16(value: ByteArray, offset: Int, number: Int) {
        value[offset] = number.toByte()
        value[offset + 1] = (number shr 8).toByte()
    }

    fun hello(automatic: Boolean = false, clockSync: Boolean = false): ByteArray {
        val options = (if (automatic) 1 else 0) or (if (clockSync) 2 else 0)
        return if (options == 0) byteArrayOf(HELLO.toByte(), 1)
        else byteArrayOf(HELLO.toByte(), 1, options.toByte())
    }

    data class DeviceInfo(val capacity: Int, val automaticDirection: Boolean, val clockSync: Boolean = false)

    fun deviceInfo(value: ByteArray): DeviceInfo? {
        if (value.size != 8 || u8(value, 0) != 'J'.code || u8(value, 1) != 'Z'.code ||
            u8(value, 2) != 1) return null
        val flags = u16(value, 6)
        val capacity = u16(value, 4)
        if (flags and CAPABILITY_ADPCM == 0 || capacity !in 20..MAX_VALUE) return null
        return DeviceInfo(capacity, flags and CAPABILITY_AUTOMATIC_DIRECTION != 0,
            flags and CAPABILITY_CLOCK_SYNC != 0)
    }

    fun helloCap(value: ByteArray): Int? {
        if (value.size != 9 || u8(value, 0) != HELLO_ACK || u8(value, 1) != 1 ||
            u8(value, 2) != 1 || u16(value, 5) != SAMPLE_RATE || u16(value, 7) != FRAME_SAMPLES) return null
        return u16(value, 3).takeIf { it in 20..MAX_VALUE }
    }

    fun begin(value: ByteArray, serial: Long, automatic: Boolean = false): BleTurn? {
        if (value.size != 5 || u8(value, 0) != BEGIN || u16(value, 1) == 0) return null
        val language = when (u8(value, 3)) {
            0 -> BleLanguage.EN
            1 -> BleLanguage.JA
            2 -> BleLanguage.KO
            else -> return null
        }
        return when (u8(value, 4)) {
            0 -> BleTurn(u16(value, 1), BleLanguage.ZH, language, serial)
            1 -> BleTurn(u16(value, 1), language, BleLanguage.ZH, serial)
            2 -> if (automatic) BleTurn(u16(value, 1), BleLanguage.ZH, language, serial, isAutomatic = true) else null
            else -> null
        }
    }

    fun turnValue(opcode: Int, turn: Int, number: Int? = null) =
        ByteArray(if (number == null) 3 else 5).also {
            it[0] = opcode.toByte()
            put16(it, 1, turn)
            if (number != null) put16(it, 3, number)
        }

    fun clockSync(unixSeconds: Long, offsetMinutes: Int): ByteArray? {
        if (unixSeconds !in 1_577_836_800L until 4_102_444_800L || offsetMinutes !in -720..840) return null
        return ByteArray(7).also {
            it[0] = CLOCK_SYNC.toByte()
            put16(it, 1, unixSeconds.toInt())
            put16(it, 3, (unixSeconds shr 16).toInt())
            put16(it, 5, offsetMinutes)
        }
    }

    fun text(value: String): ByteArray {
        val clean = StringBuilder()
        var offset = 0
        var bytes = 0
        while (offset < value.length) {
            val point = value.codePointAt(offset)
            offset += Character.charCount(point)
            if (point < 32 && point != 9 && point != 10 || point == 127) continue
            val scalar = if (point in 0xd800..0xdfff) 0xfffd else point
            val length = when {
                scalar < 0x80 -> 1
                scalar < 0x800 -> 2
                scalar < 0x10000 -> 3
                else -> 4
            }
            if (bytes + length > 512) break
            clean.appendCodePoint(scalar)
            bytes += length
        }
        return clean.toString().trim().toByteArray(Charsets.UTF_8)
    }

    fun resultText(turn: Int, original: ByteArray, translated: ByteArray, capacity: Int): List<ByteArray> {
        require(original.size in 1..512 && translated.size in 1..512 && capacity in 20..MAX_VALUE)
        val packets = mutableListOf(ByteArray(7).also {
            it[0] = RESULT_LENGTHS.toByte()
            put16(it, 1, turn)
            put16(it, 3, original.size)
            put16(it, 5, translated.size)
        })
        for ((field, value) in listOf(original, translated).withIndex()) {
            var offset = 0
            while (offset < value.size) {
                val count = minOf(value.size - offset, capacity - 6)
                val packet = ByteArray(6 + count)
                packet[0] = TEXT_CHUNK.toByte()
                put16(packet, 1, turn)
                packet[3] = field.toByte()
                put16(packet, 4, offset)
                value.copyInto(packet, 6, offset, offset + count)
                packets.add(packet)
                offset += count
            }
        }
        return packets
    }

    fun fragment(turn: Int, sequence: Int, offset: Int, frame: ByteArray, capacity: Int): ByteArray {
        require(frame.size == FRAME_BYTES && offset in frame.indices && capacity in 20..MAX_VALUE)
        val count = minOf(frame.size - offset, capacity - AUDIO_HEADER)
        return ByteArray(AUDIO_HEADER + count).also {
            put16(it, 0, turn)
            put16(it, 2, sequence)
            it[4] = offset.toByte()
            frame.copyInto(it, AUDIO_HEADER, offset, offset + count)
        }
    }
}

internal object ImaAdpcm {
    private val steps = intArrayOf(
        7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31,
        34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143,
        157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544,
        598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707,
        1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871,
        5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635,
        13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767
    )
    private val indexChange = intArrayOf(-1, -1, -1, -1, 2, 4, 6, 8)

    private fun apply(predictor: Int, step: Int, code: Int): Int {
        var difference = step shr 3
        if ((code and 4) != 0) difference += step
        if ((code and 2) != 0) difference += step shr 1
        if ((code and 1) != 0) difference += step shr 2
        return (if ((code and 8) == 0) predictor + difference else predictor - difference)
            .coerceIn(Short.MIN_VALUE.toInt(), Short.MAX_VALUE.toInt())
    }

    fun decode(frame: ByteArray, output: ShortArray, start: Int): Boolean {
        if (frame.size != Wire.FRAME_BYTES || start !in 0..(output.size - Wire.FRAME_SAMPLES) ||
            Wire.u8(frame, 2) !in steps.indices || frame[3] != 0.toByte() ||
            Wire.u8(frame, Wire.FRAME_BYTES - 1) >= 16) return false
        var index = Wire.u8(frame, 2)
        var predictor = Wire.u16(frame, 0).toShort().toInt()
        output[start] = predictor.toShort()
        for (sample in 1 until Wire.FRAME_SAMPLES) {
            val nibble = sample - 1
            val code = (Wire.u8(frame, 4 + nibble / 2) shr (4 * (nibble % 2))) and 15
            predictor = apply(predictor, steps[index], code)
            index = (index + indexChange[code and 7]).coerceIn(steps.indices)
            output[start + sample] = predictor.toShort()
        }
        return true
    }

    fun encode(pcm: ShortArray, start: Int): ByteArray {
        require(start in pcm.indices)
        fun sample(offset: Int) = pcm.getOrElse(start + offset) { 0 }.toInt()
        val frame = ByteArray(Wire.FRAME_BYTES)
        var predictor = sample(0)
        val change = abs(sample(1) - predictor)
        var index = steps.indexOfFirst { it >= change }.takeIf { it >= 0 } ?: steps.lastIndex
        Wire.put16(frame, 0, predictor)
        frame[2] = index.toByte()
        for (offset in 1 until Wire.FRAME_SAMPLES) {
            val delta = sample(offset) - predictor
            val step = steps[index]
            var remaining = abs(delta)
            var code = if (delta < 0) 8 else 0
            if (remaining >= step) {
                code = code or 4
                remaining -= step
            }
            if (remaining >= (step shr 1)) {
                code = code or 2
                remaining -= step shr 1
            }
            if (remaining >= (step shr 2)) code = code or 1
            predictor = apply(predictor, step, code)
            index = (index + indexChange[code and 7]).coerceIn(steps.indices)
            val nibble = offset - 1
            val position = 4 + nibble / 2
            frame[position] = (Wire.u8(frame, position) or (code shl (4 * (nibble % 2)))).toByte()
        }
        return frame
    }
}

internal class CaptureAssembler(private val turn: Int) {
    private val pcm = ShortArray(Wire.MAX_CAPTURE * Wire.FRAME_SAMPLES)
    private val frame = ByteArray(Wire.FRAME_BYTES)
    private var sequence = 0
    private var offset = 0
    private var expected: Int? = null

    fun receive(value: ByteArray): Boolean {
        if (value.size <= Wire.AUDIO_HEADER || Wire.u16(value, 0) != turn ||
            Wire.u16(value, 2) != sequence || Wire.u8(value, 4) != offset ||
            sequence >= (expected ?: Wire.MAX_CAPTURE)) return false
        val count = value.size - Wire.AUDIO_HEADER
        if (count > frame.size - offset) return false
        value.copyInto(frame, offset, Wire.AUDIO_HEADER)
        offset += count
        if (offset == frame.size) {
            if (!ImaAdpcm.decode(frame, pcm, sequence * Wire.FRAME_SAMPLES)) return false
            sequence++
            offset = 0
        }
        return true
    }

    fun end(count: Int): Boolean {
        if (count !in 1..Wire.MAX_CAPTURE || count < sequence ||
            count == sequence && offset != 0 || (expected != null && expected != count)) return false
        expected = count
        return true
    }

    fun complete(): ShortArray? = if (expected == sequence) pcm.copyOf(sequence * Wire.FRAME_SAMPLES) else null
}
