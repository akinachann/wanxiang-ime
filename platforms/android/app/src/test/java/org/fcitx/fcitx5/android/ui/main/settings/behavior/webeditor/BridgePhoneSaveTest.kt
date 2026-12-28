/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.ui.main.settings.behavior.webeditor

import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonPrimitive
import kotlinx.serialization.json.boolean
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.jsonArray
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.input.config.KeyboardLayoutDefinition
import org.fcitx.fcitx5.android.input.config.KeyboardLibraryStore
import org.fcitx.fcitx5.android.input.config.KeyboardRole
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.junit.Assert.*
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import java.net.Socket

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [Config.OLDEST_SDK], application = FcitxApplication::class, shadows = [EditorApplicationShadow::class])
class BridgePhoneSaveTest {
    private fun request(session: ImeWebEditorBridgeServer.Session, method: String, path: String,
                        body: String = "", cookie: String? = null): String = Socket("127.0.0.1", session.port).use { socket ->
        socket.soTimeout = 5000
        val bytes = body.toByteArray(Charsets.UTF_8)
        val headers = "$method $path HTTP/1.1\r\nHost: 127.0.0.1:${session.port}\r\n" +
            "Content-Length: ${bytes.size}\r\n" + (cookie?.let { "Cookie: $it\r\n" } ?: "") + "\r\n"
        socket.getOutputStream().apply { write(headers.toByteArray()); write(bytes) }
        socket.getInputStream().bufferedReader().readText()
    }

    private fun pair(session: ImeWebEditorBridgeServer.Session): String {
        val paired = request(session, "POST", "/pair", "code=${session.pairingCode}")
        assertTrue(paired.startsWith("HTTP/1.1 303"))
        return paired.lineSequence().first { it.startsWith("Set-Cookie: ") }
            .removePrefix("Set-Cookie: ").substringBefore(';')
    }

    @Test fun pairingPageAndEditorPageCarryTheWanxiangFavicon() {
        ImeWebEditorBridgeServer.stop()
        try {
            val session = ImeWebEditorBridgeServer.start()
            val pairing = request(session, "GET", "/editor")
            assertTrue(pairing.startsWith("HTTP/1.1 200"))
            assertTrue(pairing.contains("""<link rel="icon" type="image/svg+xml" href="data:image/svg+xml;base64,"""))
            val cookie = pair(session)
            val editor = request(session, "GET", "/editor", cookie = cookie)
            assertTrue(editor.startsWith("HTTP/1.1 200"))
            assertTrue(editor.contains("""href="/favicon.svg?v="""))
            val favicon = request(session, "GET", "/favicon.svg?v=2026122001", cookie = cookie)
            assertTrue(favicon.startsWith("HTTP/1.1 200"))
            assertTrue(favicon.contains("image/svg+xml"))
        } finally {
            ImeWebEditorBridgeServer.stop()
        }
    }

    @Test fun aPairedBrowserSavesDirectlyToThePhonesKeyboardLibrary() {
        ImeWebEditorBridgeServer.stop()
        val id = "bridge-phone-save-test"
        KeyboardLibraryStore.deleteLayout(id)
        KeyboardLibraryStore.saveLayout(
            KeyboardLayoutDefinition(
                id = id,
                name = "Bridge test keyboard",
                role = KeyboardRole.CHINESE,
                content = Json.parseToJsonElement("""[[{"type":"SpaceKey"}]]"""),
                uppercaseLetters = true,
            )
        )
        try {
            val session = ImeWebEditorBridgeServer.start()
            val content = Json.parseToJsonElement(
                """[[{"type":"AlphabetKey","main":"q","sharedLetters":["q","w"],"swipeDown":{"macro":[{"type":"edit","action":"copy"}]}}]]"""
            )
            val document = buildJsonObject { put("default", content) }
            val body = buildJsonObject {
                put("profile", JsonPrimitive(id))
                put("json", JsonPrimitive(document.toString()))
                put("uppercaseLetters", JsonPrimitive(false))
            }.toString()
            assertTrue(request(session, "PUT", "/api/v1/layout", body).startsWith("HTTP/1.1 401"))
            val cookie = pair(session)
            val saved = request(session, "PUT", "/api/v1/layout", body, cookie)
            assertTrue(saved, saved.startsWith("HTTP/1.1 200"))
            val layout = KeyboardLibraryStore.read().layouts.getValue(id)
            assertEquals(content, layout.content)
            assertFalse(layout.uppercaseLetters)
            assertNotNull(layout.companions)
            val read = request(session, "GET", "/api/v1/layout?profile=$id", cookie = cookie)
            assertTrue(read.startsWith("HTTP/1.1 200"))
            val payload = Json.parseToJsonElement(read.substringAfter("\r\n\r\n")).jsonObject
            assertEquals(id, payload.getValue("profile").jsonPrimitive.content)
            assertEquals(document, Json.parseToJsonElement(payload.getValue("json").jsonPrimitive.content))
            assertFalse(payload.getValue("uppercaseLetters").jsonPrimitive.boolean)
            val legacyBody = buildJsonObject {
                put("profile", JsonPrimitive(id))
                put("json", JsonPrimitive(document.toString()))
            }.toString()
            val legacySave = request(session, "PUT", "/api/v1/layout", legacyBody, cookie)
            assertTrue(legacySave, legacySave.startsWith("HTTP/1.1 200"))
            assertFalse(KeyboardLibraryStore.read().layouts.getValue(id).uppercaseLetters)
            val missing = request(session, "GET", "/api/v1/layout?profile=$id-missing", cookie = cookie)
            assertTrue(missing, missing.startsWith("HTTP/1.1 404"))
        } finally {
            ImeWebEditorBridgeServer.stop()
            KeyboardLibraryStore.deleteLayout(id)
        }
    }

    @Test fun aPairedBrowserChangesSchemaBindings() {
        ImeWebEditorBridgeServer.stop()
        val id = "bridge-group-test"
        KeyboardLibraryStore.deleteLayout(id)
        KeyboardLibraryStore.saveLayout(
            KeyboardLayoutDefinition(
                id = id,
                name = "Bridge group test",
                role = KeyboardRole.CHINESE,
                content = Json.parseToJsonElement("""[[{"type":"SpaceKey"}]]""")
            )
        )
        val schema = "bridge-test-schema"
        try {
            val session = ImeWebEditorBridgeServer.start()
            val cookie = pair(session)
            val library = request(session, "GET", "/api/v1/keyboard/library", cookie = cookie)
            assertTrue(library.startsWith("HTTP/1.1 200"))
            assertTrue(library.contains("schemaBindings"))
            assertTrue(library.contains(id))

            val binding = request(session, "PUT", "/api/v1/keyboard/library/binding",
                """{"schema":"$schema","layoutId":"$id"}""", cookie)
            assertTrue(binding, binding.startsWith("HTTP/1.1 200"))
            assertEquals(id, KeyboardLibraryStore.bindings()[schema])

            val reset = request(session, "PUT", "/api/v1/keyboard/library/binding",
                """{"schema":"$schema","layoutId":null}""", cookie)
            assertTrue(reset, reset.startsWith("HTTP/1.1 200"))
            assertNull(KeyboardLibraryStore.bindings()[schema])
        } finally {
            ImeWebEditorBridgeServer.stop()
            runCatching { KeyboardLibraryStore.bind(schema, null) }
            KeyboardLibraryStore.deleteLayout(id)
        }
    }

    @Test fun aPairedBrowserImportsAKeyboardLibraryFileByMergingIds() {
        ImeWebEditorBridgeServer.stop()
        val id = "bridge-library-import-test"
        KeyboardLibraryStore.deleteLayout(id)
        try {
            val session = ImeWebEditorBridgeServer.start()
            val cookie = pair(session)
            val file = """{"version":2,"library":{"layouts":[{"id":"$id","name":"Bridge import","role":"CHINESE","content":[[{"type":"Shift_L"}]]}]}}"""
            val body = buildJsonObject { put("json", JsonPrimitive(file)) }.toString()
            assertTrue(request(session, "POST", "/api/v1/keyboard/library/import", body).startsWith("HTTP/1.1 401"))
            val imported = request(session, "POST", "/api/v1/keyboard/library/import", body, cookie)
            assertTrue(imported, imported.startsWith("HTTP/1.1 200"))
            assertTrue(imported.contains(id))
            assertEquals("Bridge import", KeyboardLibraryStore.read().layouts.getValue(id).name)
        } finally {
            ImeWebEditorBridgeServer.stop()
            KeyboardLibraryStore.deleteLayout(id)
        }
    }

    @Test fun aPairedBrowserExportsAKeyboardGroupAsALibraryFile() {
        ImeWebEditorBridgeServer.stop()
        try {
            val session = ImeWebEditorBridgeServer.start()
            val cookie = pair(session)
            val path = "/api/v1/keyboard/library/export?group=builtin-zh-18"
            assertTrue(request(session, "GET", path).startsWith("HTTP/1.1 401"))
            val exported = request(session, "GET", path, cookie = cookie)
            assertTrue(exported, exported.startsWith("HTTP/1.1 200"))
            val payload = Json.parseToJsonElement(exported.substringAfter("\r\n\r\n")).jsonObject
            val file = Json.parseToJsonElement(payload.getValue("json").jsonPrimitive.content).jsonObject
            assertEquals("2", file.getValue("version").jsonPrimitive.content)
            val ids = file.getValue("library").jsonObject.getValue("layouts").jsonArray
                .map { it.jsonObject.getValue("id").jsonPrimitive.content }
            assertEquals(setOf("builtin-zh-18", "builtin-en-26", "builtin-number"), ids.toSet())
        } finally {
            ImeWebEditorBridgeServer.stop()
        }
    }
}
