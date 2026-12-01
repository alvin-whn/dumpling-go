// SPDX-License-Identifier: Apache-2.0
package cloud.alvinedge.dumplinggo

import cloud.alvinedge.dumplinggo.ble.BleLanguage
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import org.json.JSONArray
import org.json.JSONException
import org.json.JSONObject
import java.io.ByteArrayOutputStream
import java.io.IOException
import java.io.InputStream
import java.net.URI
import java.net.URISyntaxException
import javax.net.ssl.HttpsURLConnection

internal class LibreTranslation(baseUrl: String) {
    val normalizedBaseUrl: String = libreBaseUrl(baseUrl)

    private data class Capabilities(val routes: Map<String, Set<String>>, val readAt: Long)

    private val capabilityLock = Mutex()
    private var cachedCapabilities: Capabilities? = null

    suspend fun supportsPair(target: BleLanguage): Boolean {
        require(target != BleLanguage.ZH)
        val routes = capabilities()
        val chinese = BleLanguage.ZH.code
        return target.code in routes[chinese].orEmpty() && chinese in routes[target.code].orEmpty()
    }

    suspend fun translate(text: String, source: BleLanguage, target: BleLanguage): String {
        require(source != target && text.isNotBlank() && text.length <= MAX_TRANSLATION_INPUT)
        if (target.code !in capabilities()[source.code].orEmpty()) {
            throw LibreTranslationException("服务器尚未安装此翻译方向所需的模型。")
        }
        val payload = JSONObject()
            .put("q", text)
            .put("source", source.code)
            .put("target", target.code)
            .put("format", "text")
            .toString()
            .toByteArray(Charsets.UTF_8)
        val response = request("translate", payload, MAX_TRANSLATION_BYTES)
        val translated = try {
            (JSONObject(response).opt("translatedText") as? String)?.trim()
        } catch (_: JSONException) {
            null
        }
        return translated?.takeIf { it.isNotEmpty() && it.length <= MAX_TRANSLATION_RESULT }
            ?: throw LibreTranslationException("服务器返回的译文格式不正确。")
    }

    private suspend fun capabilities(): Map<String, Set<String>> = capabilityLock.withLock {
        cachedCapabilities?.let {
            if (System.nanoTime() - it.readAt < CAPABILITIES_TTL_NANOS) return@withLock it.routes
        }
        val response = request("languages", payload = null, MAX_CAPABILITY_BYTES)
        val routes: Map<String, Set<String>> = try {
            val languages = JSONArray(response)
            buildMap {
                for (index in 0 until languages.length()) {
                    val language = languages.getJSONObject(index)
                    val code = language.getString("code")
                    val targets = language.getJSONArray("targets")
                    put(code, buildSet {
                        for (target in 0 until targets.length()) add(targets.getString(target))
                    })
                }
            }
        } catch (_: JSONException) {
            throw LibreTranslationException("服务器返回的语言清单格式不正确。")
        }
        cachedCapabilities = Capabilities(routes, System.nanoTime())
        routes
    }

    private suspend fun request(endpoint: String, payload: ByteArray?, limit: Int): String =
        withContext(Dispatchers.IO) {
            val connection = URI("$normalizedBaseUrl/$endpoint").toURL().openConnection() as HttpsURLConnection
            try {
                connection.instanceFollowRedirects = false
                connection.useCaches = false
                connection.connectTimeout = 2_500
                connection.readTimeout = 4_500
                connection.setRequestProperty("Accept", "application/json")
                if (payload != null) {
                    connection.requestMethod = "POST"
                    connection.doOutput = true
                    connection.setRequestProperty("Content-Type", "application/json; charset=utf-8")
                    connection.setFixedLengthStreamingMode(payload.size)
                    connection.outputStream.use {
                        currentCoroutineContext().ensureActive()
                        it.write(payload)
                    }
                }
                val status = connection.responseCode
                if (status != HttpsURLConnection.HTTP_OK) {
                    throw LibreTranslationException("翻译服务器请求未成功（HTTP $status）。")
                }
                if (connection.contentLengthLong > limit) oversizedLibreResponse()
                connection.inputStream.use { input ->
                    readLibreResponse(input, limit) { currentCoroutineContext().ensureActive() }
                        .toString(Charsets.UTF_8)
                }
            } catch (_: IOException) {
                throw LibreTranslationException("无法连接翻译服务器，请检查网络与服务器地址。")
            } finally {
                connection.disconnect()
            }
        }

    private val BleLanguage.code: String get() = tag.substringBefore('-')
}

internal class LibreTranslationException(message: String) : IllegalStateException(message)

internal fun libreBaseUrl(value: String): String {
    val clean = value.trim()
    require(clean.length <= 512) { INVALID_ENDPOINT }
    val uri = try {
        URI(clean)
    } catch (_: URISyntaxException) {
        throw IllegalArgumentException(INVALID_ENDPOINT)
    }
    require(uri.scheme.equals("https", ignoreCase = true) && !uri.host.isNullOrBlank() &&
        uri.rawUserInfo == null && uri.rawQuery == null && uri.rawFragment == null &&
        (uri.port == -1 || uri.port in 1..65_535)
    ) { INVALID_ENDPOINT }
    return "https://" + uri.rawAuthority + uri.rawPath.orEmpty().trimEnd('/')
}

internal inline fun readLibreResponse(input: InputStream, limit: Int, checkActive: () -> Unit): ByteArray {
    val bytes = ByteArrayOutputStream()
    val buffer = ByteArray(4_096)
    while (true) {
        checkActive()
        val count = input.read(buffer)
        if (count < 0) break
        if (count > limit - bytes.size()) oversizedLibreResponse()
        bytes.write(buffer, 0, count)
    }
    return bytes.toByteArray()
}

private fun oversizedLibreResponse(): Nothing =
    throw LibreTranslationException("翻译服务器返回的数据超出大小限制。")

private const val INVALID_ENDPOINT = "请输入有效的 HTTPS 服务器地址，地址中不可包含凭据、查询或片段。"
private const val MAX_TRANSLATION_INPUT = 2_048
private const val MAX_TRANSLATION_RESULT = 4_096
private const val MAX_TRANSLATION_BYTES = 32_768
private const val MAX_CAPABILITY_BYTES = 131_072
private const val CAPABILITIES_TTL_NANOS = 300_000_000_000L
