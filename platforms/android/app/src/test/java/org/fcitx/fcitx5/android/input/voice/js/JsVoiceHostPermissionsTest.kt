/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.voice.js

import com.dokar.quickjs.QuickJs
import com.dokar.quickjs.binding.function
import kotlinx.coroutines.runBlocking
import kotlinx.serialization.json.jsonPrimitive
import kotlinx.serialization.json.contentOrNull
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.junit.After
import org.junit.Assert.*
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [28], application = FcitxApplication::class, shadows = [EditorApplicationShadow::class])
class JsVoiceHostPermissionsTest {
    private val id = "js:permission-test"
    private val hosts = setOf("asr.example.com")
    private val policy get() = JsVoiceNetworkPolicy(id, hosts)

    // Network bindings return Promises. Exercise them through the same await/pump path as a plugin.
    private suspend fun invokeNative(js: QuickJs, code: String): String? {
        js.evaluate<Any?>("foxy.plugin.register({start: async function() { return ($code); }});")
        val result = JsVoiceInvoker.call({ js.evaluate<String>(it) }, "start", "{}", 5000)
        result.error?.let { error(it) }
        return result.result?.jsonPrimitive?.contentOrNull
    }

    @Before fun before() { JsVoiceHostPermissions.revoke(id); JsVoiceHostPermissions.revoke("js:other") }
    @After fun after() { before() }

    @Test fun oldInstallationsHaveNoImplicitConsentAndApprovalIsPerPluginAndHost() {
        assertFalse(JsVoiceHostPermissions.isApproved(id, hosts))
        assertNotNull(runCatching { policy.requireApproval() }.exceptionOrNull())
        JsVoiceHostPermissions.approve(id, hosts)
        policy.requireApproval()
        assertFalse(JsVoiceHostPermissions.isApproved("js:other", hosts))
        assertFalse(JsVoiceHostPermissions.isApproved(id, hosts + "new.example.com"))
        assertNotNull(runCatching { JsVoiceNetworkPolicy(id, hosts + "new.example.com").requireApproval() }.exceptionOrNull())
        JsVoiceHostPermissions.revoke(id)
        assertNotNull(runCatching { policy.requireApproval() }.exceptionOrNull())
    }

    @Test fun urlValidationUsesTheSameCanonicalHostAsTheRequest() {
        JsVoiceHostPermissions.approve(id, hosts)
        assertEquals("asr.example.com", policy.checkUrl("wss://ASR.EXAMPLE.COM/api").host)
        for (url in listOf(
            "https://asr.example.com@evil.example/x", "https://asr.example.com.evil.example/",
            "https://evil.example/", "http://asr.example.com/", "ws://asr.example.com/",
            "https://asr.example.com\\@evil.example/", "https://@asr.example.com/",
            "https://asr.example.com:bad/x", "https://asr.example.com%2e.evil.example/x",
        )) assertNotNull(url, runCatching { policy.checkUrl(url) }.exceptionOrNull())
    }

    @Test fun websocketAuthorizeRequiresDeclarationAndApproval() {
        assertFalse(policy.authorize("wss://asr.example.com/ws"))
        JsVoiceHostPermissions.approve(id, hosts)
        assertTrue(policy.authorize("wss://asr.example.com/ws"))
        assertTrue(policy.authorize("asr.example.com"))
        assertThrows(IllegalArgumentException::class.java) { policy.authorize("wss://evil.example.com/ws") }
    }

    @Test fun websocketAuthorizeForwardsToTheHost() = runBlocking {
        val js = JsVoiceRuntime.create()
        try {
            JsVoiceStubNatives.install(js, "zh-CN")
            var seen: String? = null
            js.function("__n_wsAuthorize") { args -> seen = args[0].toString(); true }
            JsVoiceRuntime.initialize(js, JsVoicePrelude.SOURCE)
            assertEquals("true", invokeNative(js, "foxy.websocket.authorize('wss://asr.example.com/ws')"))
            assertEquals("wss://asr.example.com/ws", seen)
        } finally { js.close() }
    }
}
