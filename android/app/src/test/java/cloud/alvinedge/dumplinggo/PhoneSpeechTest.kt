// SPDX-License-Identifier: Apache-2.0
package cloud.alvinedge.dumplinggo

import android.speech.SpeechRecognizer
import cloud.alvinedge.dumplinggo.ble.BleLanguage
import java.nio.ByteBuffer
import java.nio.ByteOrder
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertThrows
import org.junit.Test

class PhoneSpeechTest {
    @Test fun stereoWavMixesAndResamplesWithAlignedMetadata() {
        val pcm = ByteBuffer.allocate(12).order(ByteOrder.LITTLE_ENDIAN)
        for (sample in shortArrayOf(0, 2_000, 1_000, 3_000, 2_000, 0)) pcm.putShort(sample)
        val wave = wave(pcm.array(), channels = 2, rate = 8_000, oddMetadata = true)
        assertArrayEquals(shortArrayOf(1_000, 1_500, 2_000, 1_500, 1_000, 1_000), decodePhoneWave(wave))
    }

    @Test fun eightBitWavConvertsUnsignedSamples() {
        val wave = wave(byteArrayOf(0, 128.toByte(), 255.toByte()), bits = 8)
        assertArrayEquals(shortArrayOf(Short.MIN_VALUE, 0, 32_512), decodePhoneWave(wave))
    }

    @Test fun floatWavClampsSamplesAndRejectsIndefiniteValues() {
        val pcm = ByteBuffer.allocate(12).order(ByteOrder.LITTLE_ENDIAN)
        pcm.putFloat(-1.5f).putFloat(0.5f).putFloat(1.5f)
        val wave = wave(pcm.array(), bits = 32, encoding = 3)
        assertArrayEquals(shortArrayOf(Short.MIN_VALUE, 16_384, Short.MAX_VALUE), decodePhoneWave(wave))
        pcm.putFloat(0, Float.NaN)
        assertThrows(PhoneSpeechException::class.java) { decodePhoneWave(wave(pcm.array(), bits = 32, encoding = 3)) }
    }

    @Test fun rejectsIncompleteBadAlignmentAndOverlongAudio() {
        val wave = wave(ByteArray(2))
        assertThrows(PhoneSpeechException::class.java) { decodePhoneWave(wave.copyOf(45)) }
        assertThrows(PhoneSpeechException::class.java) { decodePhoneWave(wave(ByteArray(3))) }
        val mangled = wave.copyOf().also { it[43] = 0x7f }
        assertThrows(PhoneSpeechException::class.java) { decodePhoneWave(mangled) }
        assertThrows(PhoneSpeechException::class.java) { decodePhoneWave(wave(ByteArray(768_002))) }
    }

    @Test fun onlyConfidentWinnerAmongSelectedLanguagesDeterminesDirection() {
        val direction = SpokenDirection(BleLanguage.ZH, BleLanguage.EN)
        direction.observe("ko-KR", SpeechRecognizer.LANGUAGE_DETECTION_CONFIDENCE_LEVEL_HIGHLY_CONFIDENT)
        direction.observe("en-GB", SpeechRecognizer.LANGUAGE_DETECTION_CONFIDENCE_LEVEL_NOT_CONFIDENT)
        assertNull(direction.detected())
        direction.observe("en-GB", SpeechRecognizer.LANGUAGE_DETECTION_CONFIDENCE_LEVEL_CONFIDENT)
        assertEquals(BleLanguage.EN, direction.detected())
        direction.observe("zh-Hans", SpeechRecognizer.LANGUAGE_DETECTION_CONFIDENCE_LEVEL_CONFIDENT)
        assertNull(direction.detected())
        direction.observe("zh-CN", SpeechRecognizer.LANGUAGE_DETECTION_CONFIDENCE_LEVEL_HIGHLY_CONFIDENT)
        assertEquals(BleLanguage.ZH, direction.detected())
    }

    private fun wave(
        pcm: ByteArray,
        bits: Int = 16,
        encoding: Int = 1,
        channels: Int = 1,
        rate: Int = 16_000,
        oddMetadata: Boolean = false,
    ): ByteArray {
        val align = bits / 8 * channels
        val buffer = ByteBuffer.allocate(44 + pcm.size + (if (oddMetadata) 10 else 0))
            .order(ByteOrder.LITTLE_ENDIAN)
        buffer.put("RIFF".toByteArray(Charsets.US_ASCII)).putInt(buffer.capacity() - 8)
        buffer.put("WAVEfmt ".toByteArray(Charsets.US_ASCII)).putInt(16)
        buffer.putShort(encoding.toShort()).putShort(channels.toShort()).putInt(rate)
        buffer.putInt(rate * align).putShort(align.toShort()).putShort(bits.toShort())
        if (oddMetadata) {
            buffer.put("JUNK".toByteArray(Charsets.US_ASCII)).putInt(1).put(5).put(0)
        }
        return buffer.put("data".toByteArray(Charsets.US_ASCII)).putInt(pcm.size).put(pcm).array()
    }
}
