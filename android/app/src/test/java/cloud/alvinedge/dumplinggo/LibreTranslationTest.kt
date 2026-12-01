// SPDX-License-Identifier: Apache-2.0
package cloud.alvinedge.dumplinggo

import kotlinx.coroutines.CancellationException
import java.io.ByteArrayInputStream
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertThrows
import org.junit.Test

class LibreTranslationTest {
    @Test fun preservesHttpsReverseProxyPrefixAndPort() {
        assertEquals("https://translate.example:8443/service",
            libreBaseUrl(" HTTPS://translate.example:8443/service/// "))
        assertEquals("https://[2001:db8::1]/models", libreBaseUrl("https://[2001:db8::1]/models/"))
    }

    @Test fun rejectsNonHttpsCredentialsAndAmbiguousBaseUrls() {
        val invalid = listOf(
            "http://translate.example",
            "https://account:secret@translate.example",
            "https://translate.example?token=secret",
            "https://translate.example/#fragment",
            "https://translate.example:0",
            "https://translate.example:65536",
            "https:///models",
            "translate.example",
        )
        for (url in invalid) {
            assertThrows(url, IllegalArgumentException::class.java) { libreBaseUrl(url) }
        }
    }

    @Test fun networkReaderBoundsChunkedBodiesAndChecksCancellation() {
        val body = ByteArray(12_300) { it.toByte() }
        assertArrayEquals(body, readLibreResponse(ByteArrayInputStream(body), body.size) {})
        assertThrows(LibreTranslationException::class.java) {
            readLibreResponse(ByteArrayInputStream(body), body.size - 1) {}
        }
        var reads = 0
        assertThrows(CancellationException::class.java) {
            readLibreResponse(ByteArrayInputStream(body), body.size) {
                if (++reads == 2) throw CancellationException()
            }
        }
    }
}
