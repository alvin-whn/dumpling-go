// SPDX-License-Identifier: Apache-2.0
package cloud.alvinedge.dumplinggo.ble

import java.security.MessageDigest
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class WireTest {
    @Test fun deviceDiscoveryAndDirection() {
        assertEquals(Wire.DeviceInfo(Wire.MAX_VALUE, false),
            Wire.deviceInfo(bytes(0x4a, 0x5a, 1, 0, 244, 0, 1, 0)))
        assertEquals(Wire.DeviceInfo(Wire.MAX_VALUE, true),
            Wire.deviceInfo(bytes(0x4a, 0x5a, 1, 0, 244, 0, 3, 0)))
        assertNull(Wire.deviceInfo(bytes(0x4a, 0x5a, 2, 0, 244, 0, 1, 0)))
        assertEquals(20, Wire.helloCap(bytes(0x81, 1, 1, 20, 0, 0x80, 0x3e, 0x40, 1)))
        assertNull(Wire.helloCap(bytes(0x81, 1, 1, 19, 0, 0x80, 0x3e, 0x40, 1)))
        assertNull(Wire.helloCap(bytes(0x81, 1, 2, 20, 0, 0x80, 0x3e, 0x40, 1)))
        assertEquals(BleTurn(65535, BleLanguage.JA, BleLanguage.ZH, 7),
            Wire.begin(bytes(0x82, 255, 255, 1, 1), 7))
        assertEquals(BleTurn(1, BleLanguage.ZH, BleLanguage.KO, 8),
            Wire.begin(bytes(0x82, 1, 0, 2, 0), 8))
        assertNull(Wire.begin(bytes(0x82, 0, 0, 1, 1), 9))
        assertNull(Wire.begin(bytes(0x82, 1, 0, 3, 0), 9))
    }

    @Test fun automaticDirectionRequiresCapabilityOptIn() {
        assertArrayEquals(bytes(1, 1), Wire.hello())
        assertArrayEquals(bytes(1, 1, 1), Wire.hello(automatic = true))
        val automatic = bytes(0x82, 2, 0, 2, 2)
        assertNull(Wire.begin(automatic, 9))
        assertEquals(BleTurn(2, BleLanguage.ZH, BleLanguage.KO, 9, isAutomatic = true),
            Wire.begin(automatic, 9, automatic = true))
        assertFalse(Wire.begin(bytes(0x82, 1, 0, 2, 0), 8, automatic = true)!!.isAutomatic)
    }

    @Test fun phoneClockRequiresItsOwnCapabilityAndUsesLittleEndian() {
        val clockInfo = Wire.deviceInfo(bytes(0x4a, 0x5a, 1, 0, 244, 0, 3, 2))
        assertEquals(Wire.DeviceInfo(Wire.MAX_VALUE, true, true), clockInfo)
        assertArrayEquals(bytes(1, 1, 3), Wire.hello(automatic = true, clockSync = true))
        assertArrayEquals(bytes(1, 1, 2), Wire.hello(clockSync = true))
        assertArrayEquals(bytes(0x15, 0, 0xe1, 0x0b, 0x5e, 0xb6, 0xfe), Wire.clockSync(1_577_836_800, -330))
        assertArrayEquals(bytes(0x15, 0, 0xe1, 0x0b, 0x5e, 0xe0, 1), Wire.clockSync(1_577_836_800, 480))
        assertNull(Wire.clockSync(4_102_444_800, 0))
        assertNull(Wire.clockSync(1_577_836_800, 841))
    }

    @Test fun knownFirmwareAdpcmFrames() {
        val frame = ByteArray(Wire.FRAME_BYTES)
        val pcm = ShortArray(Wire.FRAME_SAMPLES)
        assertTrue(ImaAdpcm.decode(frame, pcm, 0))
        assertTrue(pcm.all { it == 0.toShort() })
        Wire.put16(frame, 0, 1000)
        assertTrue(ImaAdpcm.decode(frame, pcm, 0))
        assertTrue(pcm.all { it == 1000.toShort() })

        Wire.put16(frame, 0, 0)
        frame[4] = 0x71
        assertTrue(ImaAdpcm.decode(frame, pcm, 0))
        assertArrayEquals(shortArrayOf(0, 1, 12, 14), pcm.copyOf(4))
        frame[163] = 0x10
        assertFalse(ImaAdpcm.decode(frame, pcm, 0))
        frame[163] = 0
        frame[2] = 89
        assertFalse(ImaAdpcm.decode(frame, pcm, 0))
        assertArrayEquals(ByteArray(Wire.FRAME_BYTES),
            ImaAdpcm.encode(ShortArray(Wire.FRAME_SAMPLES), 0))
    }

    @Test fun fragmentedAudioBothMtuExtremesAndEarlyEnd() {
        val speech = ShortArray(Wire.FRAME_SAMPLES * 2) { (it * 1237 + 91).toShort() }
        val decoded = ShortArray(speech.size)
        for (sequence in 0..1) {
            val frame = ImaAdpcm.encode(speech, sequence * Wire.FRAME_SAMPLES)
            assertTrue(ImaAdpcm.decode(frame, decoded, sequence * Wire.FRAME_SAMPLES))
        }
        for (capacity in intArrayOf(20, 63, 244)) {
            val rx = CaptureAssembler(0x1234)
            for (sequence in 0..1) {
                val frame = ImaAdpcm.encode(speech, sequence * Wire.FRAME_SAMPLES)
                var offset = 0
                while (offset < frame.size) {
                    val packet = Wire.fragment(0x1234, sequence, offset, frame, capacity)
                    assertTrue(packet.size <= capacity)
                    assertTrue(rx.receive(packet))
                    offset += packet.size - Wire.AUDIO_HEADER
                    if (sequence == 0 && offset == frame.size) {
                        assertTrue(rx.end(2))
                        assertNull(rx.complete())
                    }
                }
            }
            assertNotNull(rx.complete())
            assertArrayEquals(decoded, rx.complete())
            assertFalse(rx.receive(Wire.fragment(0x1234, 2, 0, ByteArray(Wire.FRAME_BYTES), capacity)))
        }
    }

    @Test fun encoderMatchesFirmwareCFixture() {
        val speech = ShortArray(Wire.FRAME_SAMPLES * 2) { (it * 1237 + 91).toShort() }
        val first = ImaAdpcm.encode(speech, 0)
        val second = ImaAdpcm.encode(speech, Wire.FRAME_SAMPLES)
        val digest = MessageDigest.getInstance("SHA-256").digest(first + second)
        assertEquals("09ead5d4fed495edc2bde32109c3200c8cf22d7cd3b505937e9c94097948ca18",
            digest.joinToString("") { "%02x".format(it.toInt() and 255) })
    }

    @Test fun bufferRejectsMissingAndDuplicateFragments() {
        val rx = CaptureAssembler(3)
        val frame = ByteArray(Wire.FRAME_BYTES)
        assertFalse(rx.receive(Wire.fragment(3, 1, 0, frame, 20)))
        val first = Wire.fragment(3, 0, 0, frame, 20)
        assertTrue(rx.receive(first))
        assertFalse(rx.receive(first))
        assertFalse(rx.receive(Wire.fragment(3, 0, 30, frame, 20)))
        assertFalse(rx.end(0))
        assertFalse(rx.end(Wire.MAX_CAPTURE + 1))
    }

    @Test fun textPacketsAreOrderedAndPreserveUtf8() {
        val original = Wire.text("請問\u0000火車站\r在哪裡？")
        val translated = Wire.text("😀".repeat(130))
        assertEquals(512, translated.size)
        assertEquals("請問火車站在哪裡？", original.toString(Charsets.UTF_8))
        val messages = Wire.resultText(31, original, translated, 20)
        assertArrayEquals(bytes(0x10, 31, 0, original.size, 0, 0, 2), messages.first())
        val reconstructed = arrayOf(ByteArray(original.size), ByteArray(translated.size))
        val offsets = IntArray(2)
        for (packet in messages.drop(1)) {
            val field = Wire.u8(packet, 3)
            val offset = Wire.u16(packet, 4)
            assertTrue(packet.size <= 20)
            assertEquals(offsets[field], offset)
            packet.copyInto(reconstructed[field], offset, 6)
            offsets[field] += packet.size - 6
        }
        assertArrayEquals(original, reconstructed[0])
        assertArrayEquals(translated, reconstructed[1])
    }

    private fun bytes(vararg input: Int) = ByteArray(input.size) { input[it].toByte() }
}
