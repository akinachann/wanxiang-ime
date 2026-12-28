/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.voice.js

import kotlinx.coroutines.runBlocking
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.junit.Assert.*
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [Config.OLDEST_SDK], application = FcitxApplication::class, shadows = [EditorApplicationShadow::class])
class JsVoiceSelectionTest {
    @Test fun localWarmupDoesNotStartRecordingSelectOrAuthorizeAnyService() = runBlocking {
        val manager = org.fcitx.fcitx5.android.input.voice.VoiceInputProviderManager
        val spec = requireNotNull(JsVoiceProviders.specOf("js:doubao-asr"))
        JsVoiceHostPermissions.revoke(spec.id)
        JsVoiceProviders.prewarm()
        JsVoiceProviders.prewarm()
        org.fcitx.fcitx5.android.input.voice.OfflineVoiceInputBackend.prewarm()
        assertFalse(manager.isActive())
        assertFalse(JsVoiceHostPermissions.isApproved(spec.id, spec.hosts))
        assertNull(JsVoiceSelection.selected())
    }

    @Test fun bundledFormsRequireOnlyActiveCredentialsAndValidDestinations() = runBlocking {
        for (id in listOf("js:doubao-asr", "js:tencent-asr", "js:qwen-asr")) {
            val spec = requireNotNull(JsVoiceProviders.specOf(id))
            val script = JsVoiceProviders.readScript(spec)
            val fields = JsVoiceScript.describe(script, "zh-CN", strict = true)
            val initial = JsVoiceFields.currentValues(fields, emptyMap())
            fun invalid(values: Map<String, String>, secret: Boolean = true) =
                JsVoiceFields.invalidVoiceField(id, fields, values, spec.hosts) { secret }?.key
            if (id == "js:tencent-asr") {
                assertEquals("appId", invalid(initial))
                assertEquals("appId", invalid(initial + ("appId" to "01234")))
                val app = initial + ("appId" to "1234567890")
                assertEquals("secretId", invalid(app + ("secretId" to "  ")))
                val complete = app + ("secretId" to "fixture")
                assertEquals("secretKey", invalid(complete, false))
                assertNull(invalid(complete))
            } else {
                assertEquals("apiKey", invalid(initial, false))
                assertNull(invalid(initial))
                val endpoint = if (id == "js:qwen-asr") "streamEndpoint" else "endpoint"
                assertEquals(endpoint, invalid(initial + (endpoint to "wss://untrusted.example/test")))
            }
            assertFalse(JsVoiceSelection.save(spec, JsVoicePluginStore.digest(script.toByteArray()),
                fields, initial, emptyMap(), emptyList()))
            assertFalse(JsVoiceSelection.select(spec))
        }
    }

    @Test fun approvalAloneCannotSelectAndSourceReplacementInvalidatesTheSavedChoice() = runBlocking {
        val script = """
            foxy.plugin.register({id:'voice-selection-test',hosts:['example.com'],
              features:[{type:'voice.asr',id:'recognizer'}],
              configure(ui){ui.text('account','Account','',{required:true});},
              start(){foxy.voice.ready();},stop(){return {ended:true};}});
        """.trimIndent()
        val result = JsVoiceImporter.inspect(script, "en", JsVoiceProviders.builtInIds())
            as JsVoiceImportResult.Success
        val record = JsVoicePluginRecord(result.meta, "test.js", 1)
        val id = result.meta.providerId
        val digest = JsVoicePluginStore.digest(script.toByteArray())
        try {
            assertTrue(JsVoicePluginStore.save(record, script))
            JsVoiceProviders.reload()
            val spec = requireNotNull(JsVoiceProviders.specOf(id))
            val fields = JsVoiceProviders.describe(id)
            fun save(account: String) = JsVoiceSelection.save(spec, digest, fields,
                mapOf("account" to account), emptyMap(), emptyList())
            JsVoiceHostPermissions.approve(id, spec.hosts)
            assertFalse(JsVoiceSelection.select(spec))
            assertFalse(save("  "))
            assertTrue(JsVoiceSelection.available().isEmpty())
            assertTrue(save("demo"))
            assertEquals(listOf(id), JsVoiceSelection.available().map { it.id })
            assertNull(JsVoiceSelection.selected())
            assertTrue(JsVoiceSelection.select(spec))
            assertEquals(id, JsVoiceSelection.selected()?.id)
            assertFalse(save(""))
            assertEquals("demo", JsVoiceSettingsStore.value(id, "account"))
            assertTrue(JsVoiceSelection.select(null))
            assertNull(JsVoiceSelection.selected())
            assertTrue(JsVoiceSelection.select(spec))
            JsVoiceHostPermissions.revoke(id)
            assertNull(JsVoiceSelection.selected())
            assertFalse(JsVoiceSelection.ready(spec))
            assertTrue(JsVoiceSelection.available().isEmpty())
            assertTrue(save("demo"))
            assertTrue(JsVoiceSelection.select(spec))
            assertTrue(JsVoicePluginStore.save(record, script + "\n// new version"))
            JsVoiceProviders.reload()
            assertNull(JsVoiceSelection.selected())
            assertFalse(save("stale"))
            assertTrue(JsVoiceSelection.available().isEmpty())
            assertFalse(JsVoiceSelection.ready(requireNotNull(JsVoiceProviders.specOf(id))))
        } finally {
            JsVoicePluginStore.delete(result.meta.id)
            JsVoiceProviders.reload()
        }
    }
}
