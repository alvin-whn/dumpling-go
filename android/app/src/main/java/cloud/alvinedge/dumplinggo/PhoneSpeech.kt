// SPDX-License-Identifier: Apache-2.0
package cloud.alvinedge.dumplinggo

import android.content.Context
import android.content.Intent
import android.media.AudioFormat
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.os.ParcelFileDescriptor
import android.speech.RecognitionListener
import android.speech.RecognizerIntent
import android.speech.SpeechRecognizer
import android.speech.tts.TextToSpeech
import android.speech.tts.UtteranceProgressListener
import android.speech.tts.Voice
import android.system.ErrnoException
import android.system.Os
import android.system.OsConstants
import cloud.alvinedge.dumplinggo.ble.BleLanguage
import cloud.alvinedge.dumplinggo.ble.Wire
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.delay
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull
import java.io.Closeable
import java.io.File
import java.io.RandomAccessFile
import java.util.Locale
import java.util.UUID
import java.util.concurrent.atomic.AtomicBoolean

class PhoneSpeech(context: Context) : Closeable {
    private val appContext = context.applicationContext
    private val main = Handler(Looper.getMainLooper())
    private val mutex = Mutex()
    private val closed = AtomicBoolean()
    private var activeJob: Job? = null

    companion object {
        fun supportsAutomaticDirection(context: Context): Boolean =
            Build.VERSION.SDK_INT >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE &&
                SpeechRecognizer.isOnDeviceRecognitionAvailable(context.applicationContext)
    }

    suspend fun transcribe(samples: ShortArray, language: BleLanguage): String =
        transcribeTurn(samples, language, null).second

    suspend fun transcribeAutomatically(samples: ShortArray, target: BleLanguage): Pair<BleLanguage, String> {
        require(target != BleLanguage.ZH)
        return transcribeTurn(samples, BleLanguage.ZH, target)
    }

    suspend fun synthesize(text: String, language: BleLanguage): ShortArray {
        require(text.isNotBlank() && text.length <= TextToSpeech.getMaxSpeechInputLength()) {
            "譯文長度超出語音播放範圍"
        }
        return runOperation(12_000, "離線語音合成逾時") {
            synthesizeOnDevice(text, language)
        }
    }

    override fun close() {
        if (!closed.compareAndSet(false, true)) return
        if (Looper.myLooper() == Looper.getMainLooper()) {
            activeJob?.cancel()
        } else {
            main.post { activeJob?.cancel() }
        }
    }

    private suspend fun <T : Any> runOperation(
        timeoutMillis: Long,
        timeoutMessage: String,
        operation: suspend () -> T,
    ): T = withContext(Dispatchers.Main.immediate) {
        mutex.withLock {
            check(!closed.get()) { "手機語音服務已關閉" }
            coroutineScope {
                activeJob = currentCoroutineContext()[Job]
                try {
                    withTimeoutOrNull(timeoutMillis) { operation() }
                        ?: throw PhoneSpeechException(timeoutMessage)
                } finally {
                    activeJob = null
                }
            }
        }
    }

    private suspend fun transcribeTurn(
        samples: ShortArray,
        language: BleLanguage,
        alternate: BleLanguage?,
    ): Pair<BleLanguage, String> {
        require(samples.isNotEmpty() && samples.size <= Wire.FRAME_SAMPLES * Wire.MAX_CAPTURE) {
            "錄音長度超出可辨識範圍"
        }
        return runOperation(20_000, "離線語音辨識逾時") {
            if (alternate != null && !supportsAutomaticDirection(appContext)) {
                throw PhoneSpeechException("這部手機未提供自動語言辨識")
            }
            val result = recognize(samples, language, alternate)
            // Switching can happen after the first few words. Decode the full
            // original recording once with the identified language in that case.
            if (result.first != language) recognize(samples, result.first, null) else result
        }
    }

    private suspend fun recognize(
        samples: ShortArray,
        language: BleLanguage,
        alternate: BleLanguage?,
    ): Pair<BleLanguage, String> {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.TIRAMISU ||
            !SpeechRecognizer.isOnDeviceRecognitionAvailable(appContext)
        ) {
            throw PhoneSpeechException("這部手機未提供所需的離線語音辨識服務")
        }

        val recognizer = SpeechRecognizer.createOnDeviceSpeechRecognizer(appContext)
        try {
            val (source, sink) = ParcelFileDescriptor.createPipe()
            return source.use {
                sink.use {
                    coroutineScope {
                        val complete = CompletableDeferred<Pair<BleLanguage, String>>()
                        val sentAllAudio = AtomicBoolean()
                        recognizer.setRecognitionListener(segmentListener(complete, sentAllAudio, language, alternate))
                        recognizer.startListening(Intent(RecognizerIntent.ACTION_RECOGNIZE_SPEECH).apply {
                            putExtra(RecognizerIntent.EXTRA_LANGUAGE_MODEL, RecognizerIntent.LANGUAGE_MODEL_FREE_FORM)
                            putExtra(RecognizerIntent.EXTRA_LANGUAGE, language.tag)
                            putExtra(RecognizerIntent.EXTRA_PREFER_OFFLINE, true)
                            putExtra(RecognizerIntent.EXTRA_MAX_RESULTS, 1)
                            putExtra(RecognizerIntent.EXTRA_AUDIO_SOURCE, source)
                            putExtra(RecognizerIntent.EXTRA_AUDIO_SOURCE_CHANNEL_COUNT, 1)
                            putExtra(RecognizerIntent.EXTRA_AUDIO_SOURCE_ENCODING, AudioFormat.ENCODING_PCM_16BIT)
                            putExtra(RecognizerIntent.EXTRA_AUDIO_SOURCE_SAMPLING_RATE, Wire.SAMPLE_RATE)
                            putExtra(RecognizerIntent.EXTRA_SEGMENTED_SESSION, RecognizerIntent.EXTRA_AUDIO_SOURCE)
                            if (alternate != null && Build.VERSION.SDK_INT >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE) {
                                val candidates = arrayListOf(language.tag, alternate.tag)
                                putExtra(RecognizerIntent.EXTRA_ENABLE_LANGUAGE_DETECTION, true)
                                putStringArrayListExtra(RecognizerIntent.EXTRA_LANGUAGE_DETECTION_ALLOWED_LANGUAGES, candidates)
                                putExtra(RecognizerIntent.EXTRA_ENABLE_LANGUAGE_SWITCH, RecognizerIntent.LANGUAGE_SWITCH_BALANCED)
                                putStringArrayListExtra(RecognizerIntent.EXTRA_LANGUAGE_SWITCH_ALLOWED_LANGUAGES, candidates)
                            }
                        })
                        val feeder = launch(Dispatchers.IO) {
                            try {
                                sink.use {
                                    writePcm(sink, samples)
                                    sentAllAudio.set(true)
                                }
                            } catch (_: ErrnoException) {
                                complete.completeExceptionally(PhoneSpeechException("無法輸入掛件錄音"))
                            }
                        }
                        try {
                            complete.await()
                        } finally {
                            feeder.cancel()
                        }
                    }
                }
            }
        } finally {
            try {
                recognizer.cancel()
            } finally {
                recognizer.destroy()
            }
        }
    }

    private fun segmentListener(
        complete: CompletableDeferred<Pair<BleLanguage, String>>,
        sentAllAudio: AtomicBoolean,
        language: BleLanguage,
        alternate: BleLanguage?,
    ): RecognitionListener = object : RecognitionListener {
        private val segments = mutableListOf<String>()
        private var transcriptLength = 0
        private val direction = alternate?.let { SpokenDirection(language, it) }

        override fun onReadyForSpeech(params: Bundle?) = Unit
        override fun onBeginningOfSpeech() = Unit
        override fun onRmsChanged(rmsdB: Float) = Unit
        override fun onBufferReceived(buffer: ByteArray?) = Unit
        override fun onEndOfSpeech() = Unit
        override fun onPartialResults(partialResults: Bundle?) = Unit
        override fun onEvent(eventType: Int, params: Bundle?) = Unit

        override fun onSegmentResults(segmentResults: Bundle) {
            if (complete.isCompleted) return
            val text = segmentResults.getStringArrayList(SpeechRecognizer.RESULTS_RECOGNITION)
                ?.firstOrNull()?.trim().orEmpty()
            if (text.isEmpty()) return
            if (text.length > MAX_TRANSCRIPT_LENGTH - transcriptLength - 1) {
                complete.completeExceptionally(PhoneSpeechException("辨識文字超出長度上限"))
                return
            }
            segments.add(text)
            transcriptLength += text.length + 1
        }

        override fun onLanguageDetection(results: Bundle) {
            if (complete.isCompleted || direction == null ||
                Build.VERSION.SDK_INT < Build.VERSION_CODES.UPSIDE_DOWN_CAKE
            ) return
            val tag = results.getString(SpeechRecognizer.DETECTED_LANGUAGE) ?: return
            val confidence = results.getInt(SpeechRecognizer.LANGUAGE_DETECTION_CONFIDENCE_LEVEL)
            direction.observe(tag, confidence)
        }

        override fun onEndOfSegmentedSession() {
            val detected = if (direction == null) language else direction.detected()
            val error = when {
                !sentAllAudio.get() -> "離線辨識服務提早結束裝置錄音輸入"
                segments.isEmpty() -> "沒有辨識到語音，請再說一次"
                detected == null -> "無法確認這一句的語言，請只用一種語言再說一次"
                else -> null
            }
            if (error != null) {
                complete.completeExceptionally(PhoneSpeechException(error))
            } else if (detected != null) {
                val separator = if (detected == BleLanguage.ZH || detected == BleLanguage.JA) "" else " "
                complete.complete(detected to segments.joinToString(separator))
            }
        }

        override fun onResults(results: Bundle?) {
            complete.completeExceptionally(PhoneSpeechException("離線辨識服務未使用裝置錄音分段模式"))
        }

        override fun onError(error: Int) {
            val message = when (error) {
                SpeechRecognizer.ERROR_NO_MATCH, SpeechRecognizer.ERROR_SPEECH_TIMEOUT ->
                    "沒有辨識到語音，請再說一次"
                SpeechRecognizer.ERROR_LANGUAGE_UNAVAILABLE, SpeechRecognizer.ERROR_LANGUAGE_NOT_SUPPORTED ->
                    "這部手機尚未提供此語言的離線語音辨識"
                SpeechRecognizer.ERROR_INSUFFICIENT_PERMISSIONS -> "請允許語音辨識所需的麥克風權限"
                else -> "離線語音辨識失敗（$error）"
            }
            complete.completeExceptionally(PhoneSpeechException(message))
        }
    }

    private suspend fun writePcm(sink: ParcelFileDescriptor, samples: ShortArray) {
        val descriptor = sink.fileDescriptor
        val flags = Os.fcntlInt(descriptor, OsConstants.F_GETFL, 0)
        // A service can reject the source before it starts reading. A full pipe
        // must never hold the operation open after a cancellation or timeout.
        Os.fcntlInt(descriptor, OsConstants.F_SETFL, flags or OsConstants.O_NONBLOCK)
        val bytes = ByteArray(4_096)
        var sampleOffset = 0
        while (sampleOffset < samples.size) {
            val count = minOf(bytes.size / 2, samples.size - sampleOffset)
            for (index in 0 until count) {
                val sample = samples[sampleOffset + index].toInt()
                bytes[index * 2] = sample.toByte()
                bytes[index * 2 + 1] = (sample shr 8).toByte()
            }
            var written = 0
            while (written < count * 2) {
                currentCoroutineContext().ensureActive()
                try {
                    written += Os.write(descriptor, bytes, written, count * 2 - written)
                } catch (error: ErrnoException) {
                    if (error.errno != OsConstants.EAGAIN && error.errno != OsConstants.EINTR) throw error
                    delay(10)
                }
            }
            sampleOffset += count
        }
    }

    private suspend fun synthesizeOnDevice(text: String, language: BleLanguage): ShortArray {
        val initialized = CompletableDeferred<Int>()
        val engine = TextToSpeech(appContext) { initialized.complete(it) }
        try {
            if (initialized.await() != TextToSpeech.SUCCESS) {
                throw PhoneSpeechException("無法啟動手機語音合成服務")
            }
            val locale = Locale.forLanguageTag(language.tag)
            val voice = engine.voices.orEmpty()
                .filter {
                    !it.isNetworkConnectionRequired && it.locale.language == locale.language &&
                        TextToSpeech.Engine.KEY_FEATURE_NOT_INSTALLED !in it.features.orEmpty()
                }
                .sortedWith(compareByDescending<Voice> { it.locale == locale }
                    .thenByDescending { it.locale.country == locale.country }
                    .thenByDescending { it.quality }
                    .thenBy { it.latency })
                .firstOrNull()
                ?: throw PhoneSpeechException("手機尚未安裝此語言的離線朗讀語音")
            if (engine.setVoice(voice) != TextToSpeech.SUCCESS || engine.voice?.name != voice.name) {
                throw PhoneSpeechException("無法選用手機上的離線朗讀語音")
            }

            val file = File.createTempFile("jz-speech-", ".wav", appContext.cacheDir)
            try {
                val utterance = UUID.randomUUID().toString()
                val generated = CompletableDeferred<Unit>()
                val listenerStatus = engine.setOnUtteranceProgressListener(object : UtteranceProgressListener() {
                    override fun onStart(utteranceId: String?) = Unit

                    override fun onDone(utteranceId: String?) {
                        if (utteranceId == utterance) generated.complete(Unit)
                    }

                    @Suppress("OVERRIDE_DEPRECATION")
                    override fun onError(utteranceId: String?) {
                        if (utteranceId == utterance) {
                            generated.completeExceptionally(PhoneSpeechException("離線語音合成失敗"))
                        }
                    }
                })
                if (listenerStatus != TextToSpeech.SUCCESS ||
                    engine.synthesizeToFile(text, Bundle(), file, utterance) != TextToSpeech.SUCCESS
                ) {
                    throw PhoneSpeechException("無法開始離線語音合成")
                }
                generated.await()
                return withContext(Dispatchers.IO) {
                    RandomAccessFile(file, "r").use { wave ->
                        val length = wave.length()
                        if (length !in 44..MAX_WAVE_BYTES.toLong()) invalidWave()
                        decodePhoneWave(ByteArray(length.toInt()).also(wave::readFully))
                    }
                }
            } finally {
                try {
                    engine.stop()
                } finally {
                    file.delete()
                }
            }
        } finally {
            engine.shutdown()
        }
    }
}

internal class PhoneSpeechException(message: String) : IllegalStateException(message)

internal class SpokenDirection(private val first: BleLanguage, private val second: BleLanguage) {
    private val firstCode = Locale.forLanguageTag(first.tag).language
    private val secondCode = Locale.forLanguageTag(second.tag).language
    private var firstConfidence = 0
    private var secondConfidence = 0

    fun observe(tag: String, confidence: Int) {
        if (confidence !in SpeechRecognizer.LANGUAGE_DETECTION_CONFIDENCE_LEVEL_CONFIDENT..
            SpeechRecognizer.LANGUAGE_DETECTION_CONFIDENCE_LEVEL_HIGHLY_CONFIDENT
        ) return
        when (Locale.forLanguageTag(tag).language) {
            firstCode -> firstConfidence = maxOf(firstConfidence, confidence)
            secondCode -> secondConfidence = maxOf(secondConfidence, confidence)
        }
    }

    fun detected(): BleLanguage? = when {
        firstConfidence > secondConfidence -> first
        secondConfidence > firstConfidence -> second
        else -> null
    }
}

private const val MAX_PLAY_SAMPLES = Wire.FRAME_SAMPLES * Wire.MAX_PLAY
private const val MAX_TRANSCRIPT_LENGTH = 2_048
private const val MAX_WAVE_BYTES = 20 * 1024 * 1024

internal fun decodePhoneWave(bytes: ByteArray): ShortArray {
    if (bytes.size !in 44..MAX_WAVE_BYTES || !bytes.tagAt(0, "RIFF") || !bytes.tagAt(8, "WAVE")) {
        invalidWave()
    }
    val riffEnd = bytes.u32(4) + 8
    if (riffEnd !in 44..bytes.size.toLong()) invalidWave()

    var format = -1
    var data = -1
    var dataSize = 0
    var chunk = 12
    while (chunk.toLong() + 8 <= riffEnd) {
        val body = chunk + 8
        val size = bytes.u32(chunk + 4)
        val end = body + size
        if (end > riffEnd) invalidWave()
        when {
            bytes.tagAt(chunk, "fmt ") -> {
                if (format >= 0 || size < 16) invalidWave()
                format = body
            }
            bytes.tagAt(chunk, "data") -> {
                if (data >= 0 || size == 0L) invalidWave()
                data = body
                dataSize = size.toInt()
            }
        }
        // Some engines omit padding on the final odd-sized PCM chunk.
        chunk = (end + if (end < riffEnd) size % 2 else 0).toInt()
    }
    if (format < 0 || data < 0 || chunk.toLong() != riffEnd) invalidWave()

    val encoding = bytes.u16(format)
    val channels = bytes.u16(format + 2)
    val sampleRate = bytes.u32(format + 4)
    val blockAlign = bytes.u16(format + 12)
    val bits = bytes.u16(format + 14)
    if (channels !in 1..2 || sampleRate !in 8_000L..96_000L ||
        !(encoding == 1 && bits in listOf(8, 16) || encoding == 3 && bits == 32) ||
        blockAlign != channels * bits / 8 || dataSize % blockAlign != 0
    ) {
        invalidWave()
    }

    val frames = dataSize / blockAlign
    val outputFrames = (frames.toLong() * Wire.SAMPLE_RATE + sampleRate - 1) / sampleRate
    if (outputFrames !in 1..MAX_PLAY_SAMPLES.toLong()) {
        throw PhoneSpeechException("合成語音超出裝置可播放長度")
    }
    fun monoSample(frame: Int): Int {
        val offset = data + frame * blockAlign
        val first = bytes.pcmSample(offset, encoding, bits)
        if (channels == 1) return first
        return (first + bytes.pcmSample(offset + bits / 8, encoding, bits)) / 2
    }
    return ShortArray(outputFrames.toInt()) { index ->
        val source = index * sampleRate
        val before = (source / Wire.SAMPLE_RATE).toInt()
        val fraction = (source % Wire.SAMPLE_RATE).toInt()
        val after = minOf(before + 1, frames - 1)
        ((monoSample(before) * (Wire.SAMPLE_RATE - fraction) + monoSample(after) * fraction) / Wire.SAMPLE_RATE).toShort()
    }
}

private fun ByteArray.tagAt(offset: Int, tag: String): Boolean =
    tag.indices.all { this[offset + it].toInt() == tag[it].code }

private fun ByteArray.u16(offset: Int): Int =
    (this[offset].toInt() and 0xff) or ((this[offset + 1].toInt() and 0xff) shl 8)

private fun ByteArray.u32(offset: Int): Long =
    u16(offset).toLong() or (u16(offset + 2).toLong() shl 16)

private fun ByteArray.pcmSample(offset: Int, encoding: Int, bits: Int): Int = when {
    encoding == 3 -> {
        val sample = Float.fromBits(u32(offset).toInt())
        if (!sample.isFinite()) invalidWave()
        (sample * 32_768f).toInt().coerceIn(Short.MIN_VALUE.toInt(), Short.MAX_VALUE.toInt())
    }
    bits == 8 -> ((this[offset].toInt() and 0xff) - 128) shl 8
    else -> u16(offset).toShort().toInt()
}

private fun invalidWave(): Nothing = throw PhoneSpeechException("手機語音格式無法在裝置播放")
