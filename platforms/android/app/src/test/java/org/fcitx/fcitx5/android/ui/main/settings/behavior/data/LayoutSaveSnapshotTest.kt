/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.ui.main.settings.behavior.data

import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.jsonObject
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.input.config.BuiltinLayoutCatalog
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.fcitx.fcitx5.android.utils.appContext
import org.junit.Assert.*
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import java.io.File

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [Config.OLDEST_SDK], application = FcitxApplication::class, shadows = [EditorApplicationShadow::class])
class LayoutSaveSnapshotTest {
    @get:Rule val temp = TemporaryFolder()
    private fun manager() = LayoutDataManager(appContext).apply {
        entries["default"] = mutableListOf(mutableListOf(mutableMapOf("type" to "AlphabetKey", "main" to "a", "alt" to "!")))
    }
    @Test fun editsAfterCaptureStayDirtyAndNeverEnterTheSavedBaseline() {
        val manager = manager()
        val file = temp.newFile()
        val snapshot = manager.captureSaveSnapshot()
        manager.entries.getValue("default")[0][0]["main"] = "b"
        assertTrue(snapshot.saveToFile(file))
        manager.acceptSavedSnapshot(snapshot)
        assertTrue(file.readText().contains("\"a\""))
        assertFalse(file.readText().contains("\"b\""))
        assertTrue(manager.hasChanges())
    }
    @Test fun nestedMacrosAreDeepCopiedRatherThanShared() {
        val manager = manager()
        val steps = mutableListOf<Any>("a")
        val macro = mutableMapOf<String, Any?>("type" to "MacroKey", "tap" to mutableMapOf("macro" to steps))
        manager.entries.getValue("default")[0][0] = macro
        val snapshot = manager.captureSaveSnapshot()
        steps[0] = "b"
        val captured = snapshot.entries.getValue("default")[0][0]["tap"] as Map<*, *>
        assertEquals(listOf("a"), captured["macro"])
    }

    @Test fun alphabetKeysAllowAnAbsentOrEmptyAltButRejectInvalidValues() {
        val manager = manager()
        val key = manager.entries.getValue("default").single().single()
        key.remove("alt")
        assertTrue(manager.validateEntries().isEmpty())
        for (alt in listOf(null, "", "!")) {
            key["alt"] = alt
            assertTrue("alt=$alt", manager.validateEntries().isEmpty())
        }
        for (alt in listOf("ab", 123)) {
            key["alt"] = alt
            assertTrue("alt=$alt", manager.validateEntries().single().contains("alt"))
        }
        key.remove("alt")
        key.remove("main")
        assertTrue(manager.validateEntries().single().contains("main"))
    }

    @Test fun everyBundledLayoutCanBeCopiedAndSavedWithoutEditingItsKeys() {
        val asset = File("src/main/assets/bundled/default_keyboard_layout.json").readText()
        val catalog = requireNotNull(BuiltinLayoutCatalog.create(Json.parseToJsonElement(asset).jsonObject))
        for (preset in catalog.layouts.values) {
            val manager = LayoutDataManager(appContext)
            val file = temp.newFile()
            file.writeText(JsonObject(mapOf("default" to preset.content)).toString())
            assertTrue(preset.id, manager.loadFromFile(file, standalone = true))
            assertNull(preset.id, manager.lastLoadWarning)
            assertTrue(preset.id, manager.entries.getValue("default").isNotEmpty())
            val errors = manager.validateEntries()
            assertTrue("${preset.id}: $errors", errors.isEmpty())

            val snapshot = manager.captureSaveSnapshot()
            val saved = snapshot.exportCurrentJsonString()
            val rows = manager.parseJsonText(saved, fallbackToDefault = false).getValue("default")
            if (preset.id == "builtin-zh-18") {
                val editingKeys = rows[3].subList(1, 6)
                assertEquals(listOf("z", "x", "v", "b", "m"), editingKeys.map { it["main"] })
                assertTrue(editingKeys.all { it["alt"] == null && it["swipeDown"] != null })
            }
        }
    }

    @Test fun anExistingEmptyFileIsMarkedAsCorrupt() {
        val manager = manager()
        manager.loadFromFile(temp.newFile())
        assertTrue(manager.loadedFromCorruptFile)
    }
}
