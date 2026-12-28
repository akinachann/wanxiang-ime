/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.ui.main.wanxiang

import android.app.Application
import kotlinx.coroutines.CancellationException
import kotlinx.serialization.json.Json
import org.fcitx.fcitx5.android.utils.FileUtil
import org.junit.Assert.*
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config
import java.io.File
import java.util.UUID

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [Config.OLDEST_SDK, 35], application = Application::class)
class WanxiangExtraDictionariesTest {
    @get:Rule val temp = TemporaryFolder()
    private fun put(root: File, path: String, value: String) = File(root, path).apply { parentFile!!.mkdirs(); writeText(value) }
    @Test fun catalogRejectsDuplicateOrEscapingIdsRatherThanTreatingThemAsUrls() {
        val valid = WanxiangExtraDictionaries.parse("[{\"id\":\"medical\",\"name\":\"医学\"}]")
        assertEquals("medical", valid.single().id)
        for (data in listOf("[{\"id\":\"../secret\",\"name\":\"bad\"}]", "[]", "[{\"id\":\"a\",\"name\":\"A\"},{\"id\":\"a\",\"name\":\"B\"}]"))
            assertTrue(runCatching { WanxiangExtraDictionaries.parse(data) }.isFailure)
    }
    @Test fun extraDictionaryIsCopiedByteForByteWithoutAnyCharacterTable() {
        val payload = temp.newFolder("payload")
        val download = temp.newFile().apply {
            writeBytes("\uFEFF---\r\nname: original\r\nversion: '1'\r\n...\r\n女儿\tnǚ ér\t100\r\n".toByteArray())
        }
        val asset = WanxiangPackage(WanxiangPackage.Kind.EXTRA, "medical.dict.yaml", "https://example.invalid/file")
        WanxiangExtraDictionaries.stage(download, payload, asset)
        assertArrayEquals(download.readBytes(), File(payload, "dicts/medical.dict.yaml").readBytes())
        assertFalse(File(payload, "dicts/medical.pro.dict.yaml").exists())
        assertFalse(File(payload, "dicts/medical.lite.dict.yaml").exists())
    }

    @Test fun invalidResponseOrCancellationCannotPublishAnExtra() {
        val payload = temp.newFolder("cancel-payload")
        val download = temp.newFile().apply { writeText("<html>error</html>") }
        val asset = WanxiangPackage(WanxiangPackage.Kind.EXTRA, "medical.dict.yaml", "https://example.invalid/file")
        assertTrue(runCatching { WanxiangExtraDictionaries.stage(download, payload, asset) }.isFailure)
        download.writeText("---\nname: medical\n...\n中\tzhōng\t1\n")
        val cancelled = runCatching {
            WanxiangExtraDictionaries.stage(download, payload, asset) { throw CancellationException("cancelled") }
        }
        assertTrue(cancelled.exceptionOrNull() is CancellationException)
        assertFalse(File(payload, "dicts/medical.dict.yaml").exists())
    }
    @Test fun largeProtectionConfigurationsUsePrivateJobStorageAndLegacyJobsStillLoad() {
        val context = RuntimeEnvironment.getApplication()
        val id = UUID.randomUUID()
        val selection = WanxiangSelection(protection = "#" + "comment".repeat(1800), extraDictionaries = listOf("medical"))
        val text = Json.encodeToString(selection)
        assertTrue(text.toByteArray().size > 10 * 1024)
        FileUtil.writeAtomically(File(WanxiangUpdates.directory(context, id), "selection.json"), text)
        assertEquals(selection, WanxiangUpdates.jobSelection(context, id))
        assertEquals(WanxiangSelection(), WanxiangUpdates.jobSelection(context, id, "{}"))
    }
}
