// SPDX-License-Identifier: Apache-2.0
package cloud.alvinedge.dumplinggo

import cloud.alvinedge.dumplinggo.ble.BleLanguage
import com.google.mlkit.common.model.DownloadConditions
import com.google.mlkit.nl.translate.Translation
import com.google.mlkit.nl.translate.Translator
import com.google.mlkit.nl.translate.TranslatorOptions
import java.io.Closeable
import kotlinx.coroutines.tasks.await

internal class OfflineTranslation : Closeable {
    private val clients = mutableMapOf<Pair<BleLanguage, BleLanguage>, Translator>()

    private fun client(source: BleLanguage, target: BleLanguage): Translator {
        require(source != target)
        return clients.getOrPut(source to target) {
            Translation.getClient(
                TranslatorOptions.Builder()
                    .setSourceLanguage(source.tag.substringBefore('-'))
                    .setTargetLanguage(target.tag.substringBefore('-'))
                    .build()
            )
        }
    }

    suspend fun prepare(pair: BleLanguage) {
        client(BleLanguage.ZH, pair)
            .downloadModelIfNeeded(DownloadConditions.Builder().requireWifi().build())
            .await()
    }

    suspend fun translate(text: String, source: BleLanguage, target: BleLanguage): String {
        require(text.isNotBlank() && text.length <= 2_000)
        return client(source, target).translate(text).await().trim()
    }

    override fun close() {
        clients.values.forEach(Translator::close)
        clients.clear()
    }
}
