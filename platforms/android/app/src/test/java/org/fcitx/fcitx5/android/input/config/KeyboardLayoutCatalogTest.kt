/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.config

import kotlinx.serialization.encodeToString
import kotlinx.serialization.json.*
import org.fcitx.fcitx5.android.input.keyboard.AuxBarConfig
import org.junit.Assert.*
import org.junit.Test
import java.io.File

class KeyboardLayoutCatalogTest {
    private val rows = JsonArray(listOf(JsonArray(listOf(JsonObject(mapOf("type" to JsonPrimitive("SpaceKey")))))))
    private fun oldSharedLabel(key: JsonObject, separator: String = " "): JsonPrimitive? =
        (key["sharedLetters"] as? JsonArray)
            ?.joinToString(separator) { it.jsonPrimitive.content.uppercase() }?.let(::JsonPrimitive)

    private fun beforeSharedKeycaps(row: JsonElement, separator: String = " ") = JsonArray(row.jsonArray.map { entry ->
        val key = entry.jsonObject
        val label = oldSharedLabel(key, separator) ?: return@map key
        buildJsonObject {
            for ((field, value) in key) {
                if (field == "sharedLetters") put("displayText", label) else put(field, value)
            }
        }
    })

    // Keep the original field order for the published row fingerprints.
    private fun oldAlphabetRow(row: JsonElement, separator: String = " ") = JsonArray(beforeSharedKeycaps(row, separator).map { entry ->
        val key = entry.jsonObject
        if (key["type"] != JsonPrimitive("AlphabetKey")) return@map key
        val main = JsonPrimitive(key.getValue("main").jsonPrimitive.content.uppercase())
        buildJsonObject {
            for ((field, value) in key) {
                if (field == "displayText") continue
                put(field, if (field == "main") main else value)
                if (field == "alt") put("displayText", key["displayText"] ?: main)
            }
        }
    })

    private fun keyboard(id: String, role: KeyboardRole = KeyboardRole.CHINESE) =
        KeyboardLayoutDefinition(id, id, role, rows)
    private val catalog = KeyboardLayoutCatalog(KeyboardLayoutLibrary(listOf(
        keyboard("builtin-zh-26"), keyboard("builtin-zh-9"), keyboard("custom"),
        keyboard("builtin-en-26", KeyboardRole.ENGLISH), keyboard("builtin-number", KeyboardRole.NUMBER)
    )))

    @Test fun schemesOwnTheBindingAndUnknownSchemesUseTheDefault() {
        assertEquals("builtin-zh-9", catalog.resolve(KeyboardRole.CHINESE, "wanxiang_9key")?.id)
        assertEquals("builtin-zh-26", catalog.resolve(KeyboardRole.CHINESE, "other")?.id)
        assertEquals("custom", catalog.resolve(KeyboardRole.CHINESE, "other",
            mapOf("other" to "custom"))?.id)
        assertEquals("builtin-zh-9", catalog.resolve(KeyboardRole.CHINESE, "wanxiang_9key",
            mapOf("wanxiang_9key" to "deleted"))?.id)
        assertEquals("builtin-zh-26", catalog.resolve(KeyboardRole.CHINESE, "other",
            mapOf("other" to "builtin-number"))?.id)
    }

    @Test fun schemeBindingSelectsAllGroupMembers() {
        val companions = KeyboardCompanions("english", "number", "symbols")
        val grouped = KeyboardLayoutCatalog(KeyboardLayoutLibrary(catalog.layouts.values.toList() + listOf(
            keyboard("main").copy(companions = companions),
            keyboard("english", KeyboardRole.ENGLISH),
            keyboard("number", KeyboardRole.NUMBER),
            keyboard("symbols", KeyboardRole.SYMBOL),
        )))
        val bindings = mapOf("wanxiang" to "main", "wanxiang_9key" to "builtin-zh-9")
        assertEquals("main", grouped.resolve(KeyboardRole.CHINESE, "wanxiang", bindings)?.id)
        assertEquals("english", grouped.resolve(KeyboardRole.ENGLISH, "wanxiang", bindings)?.id)
        assertEquals("number", grouped.resolve(KeyboardRole.NUMBER, "wanxiang", bindings)?.id)
        assertEquals("symbols", grouped.resolve(KeyboardRole.SYMBOL, "wanxiang", bindings)?.id)
        assertEquals("builtin-en-26", grouped.resolve(KeyboardRole.ENGLISH, "wanxiang_9key", bindings)?.id)
        assertEquals("builtin-number", grouped.resolve(KeyboardRole.NUMBER, "wanxiang_9key", bindings)?.id)
        assertNull(grouped.resolve(KeyboardRole.SYMBOL, "wanxiang_9key", bindings))
        assertEquals("builtin-en-26", grouped.resolve(KeyboardRole.ENGLISH)?.id)
    }

    @Test fun replacingTheMainKeyboardKeepsTheSelectedGroupAndItsOtherMembers() {
        val replacement = keyboard("replacement").copy(companions = KeyboardCompanions(numberId = "other-pad"))
        val group = keyboard("group").copy(companions = KeyboardCompanions(
            numberId = "group-pad", mainId = replacement.id,
        ))
        val layouts = catalog.layouts.values + listOf(group, replacement,
            keyboard("group-pad", KeyboardRole.NUMBER), keyboard("other-pad", KeyboardRole.NUMBER))
        val file = KeyboardLibraryFile(library = KeyboardLayoutLibrary(layouts))
        val reopened = KeyboardLayoutCatalog(Json.decodeFromString<KeyboardLibraryFile>(Json.encodeToString(file)).library)
        val bindings = mapOf("wanxiang" to group.id)
        assertEquals(group.id, reopened.groupFor("wanxiang", bindings)?.id)
        assertEquals(replacement.id, reopened.resolve(KeyboardRole.CHINESE, "wanxiang", bindings)?.id)
        assertEquals("group-pad", reopened.resolve(KeyboardRole.NUMBER, "wanxiang", bindings)?.id)
        val afterDeletion = KeyboardLayoutCatalog(KeyboardLayoutLibrary(layouts.filterNot { it.id == replacement.id }))
        assertEquals(group.id, afterDeletion.resolve(KeyboardRole.CHINESE, "wanxiang", bindings)?.id)
        assertEquals("group-pad", afterDeletion.resolve(KeyboardRole.NUMBER, "wanxiang", bindings)?.id)
    }

    @Test fun missingAndWrongRoleMembersUseDefaultAndCannotBindAsMain() {
        val invalid = KeyboardCompanions("builtin-number", "missing", "builtin-en-26", mainId = "builtin-number")
        val main = keyboard("main").copy(companions = invalid)
        val grouped = KeyboardLayoutCatalog(KeyboardLayoutLibrary(catalog.layouts.values.toList() + main))
        assertEquals(KeyboardCompanions(), grouped.companionsFor(main))
        val bindings = mapOf("wanxiang" to "main", "other" to "builtin-en-26")
        assertEquals("builtin-zh-26", grouped.resolve(KeyboardRole.CHINESE, "other", bindings)?.id)
        assertEquals(main.id, grouped.resolve(KeyboardRole.CHINESE, "wanxiang", bindings)?.id)
        assertEquals("builtin-en-26", grouped.resolve(KeyboardRole.ENGLISH, "wanxiang", bindings)?.id)
        assertEquals("builtin-number", grouped.resolve(KeyboardRole.NUMBER, "wanxiang", bindings)?.id)
        assertNull(grouped.resolve(KeyboardRole.SYMBOL, "wanxiang", bindings))
    }

    @Test fun standaloneChineseKeyboardSurvivesReloadAndDoesNotResolveAsAGroup() {
        val standalone = keyboard("standalone").copy(companions = null)
        val file = KeyboardLibraryFile(library = KeyboardLayoutLibrary(catalog.layouts.values.toList() + standalone))
        val reopened = KeyboardLayoutCatalog(Json.decodeFromString<KeyboardLibraryFile>(Json.encodeToString(file)).library)
        assertEquals(standalone, reopened.layouts[standalone.id])
        assertFalse(reopened.layouts.getValue(standalone.id).isGroup)
        assertEquals(BuiltinLayoutCatalog.CHINESE_ID, reopened.resolve(
            KeyboardRole.CHINESE, "other", mapOf("other" to standalone.id)
        )?.id)
    }

    @Test fun compactPresetBottomRowsUseThe26KeyPunctuationAndSpaceActions() {
        val asset = File("src/main/assets/bundled/default_keyboard_layout.json").readText()
        val builtins = requireNotNull(BuiltinLayoutCatalog.create(Json.parseToJsonElement(asset).jsonObject))
        fun bottom(id: String): List<JsonObject> {
            val content = builtins.layouts.getValue(id).content
            val rows = if (content is JsonObject) content.getValue("default").jsonArray else content.jsonArray
            return rows.last().jsonArray.map { it.jsonObject }
        }
        val full = bottom(BuiltinLayoutCatalog.CHINESE_ID)
        fun behavior(key: JsonObject) = key.filterKeys {
            it != "weight" && it != "rowHeightPercent" && !it.endsWith("Color") && !it.endsWith("ColorMonet")
        }
        for (id in listOf("builtin-zh-14", "builtin-zh-17", "builtin-zh-18")) {
            val row = bottom(id)
            assertFalse(row.any { "composeOverride" in it })
            assertEquals("符号", row[0].getValue("label").jsonPrimitive.content)
            assertEquals("123", row[1].getValue("label").jsonPrimitive.content)
            assertEquals("Number", row[1].getValue("subLabel").jsonPrimitive.content)
            assertEquals(full.subList(2, 5).map(::behavior), row.subList(2, 5).map(::behavior))
            assertEquals(listOf(0.12, 0.12, 0.1, 0.0, 0.1, 0.1, 0.15),
                row.map { it.getValue("weight").jsonPrimitive.double })
            val comma = row[2]
            assertEquals("theme:altKeyBackgroundColor", comma["backgroundColorMonet"]?.jsonPrimitive?.content)
            assertEquals("theme:altKeyTextColor", comma["textColorMonet"]?.jsonPrimitive?.content)
            assertFalse("backgroundColorMonet" in row[4])
            assertEquals(full[5], row[row.lastIndex - 1])
        }
    }

    @Test fun compactPresetUpgradeKeepsSavedLayoutEdits() {
        val asset = File("src/main/assets/bundled/default_keyboard_layout.json").readText()
        val defaults = requireNotNull(BuiltinLayoutCatalog.create(Json.parseToJsonElement(asset).jsonObject))
        val digits = "1234567890".map(Char::toString)
        for (id in listOf("builtin-zh-14", "builtin-zh-17", "builtin-zh-18")) {
            val current = defaults.layouts.getValue(id)
            val content = current.content.jsonObject
            val rows = content.getValue("default").jsonArray
            assertEquals(digits, rows.first().jsonArray.map { it.jsonObject.getValue("label").jsonPrimitive.content })
            assertEquals(digits.map { "KP_$it" }, rows.first().jsonArray.map {
                it.jsonObject.getValue("sym").jsonPrimitive.content
            })
            val previousRows = if (id == "builtin-zh-17") {
                rows.drop(1).map { oldAlphabetRow(it, separator = "") }.toMutableList<JsonElement>()
            } else {
                rows.map { beforeSharedKeycaps(it) }.toMutableList<JsonElement>()
            }
            val previousBottom = previousRows.last().jsonArray.toMutableList()
            for ((index, width) in mapOf(1 to 0.15, 2 to 0.12, 4 to 0.12)) {
                previousBottom[index] = JsonObject(previousBottom[index].jsonObject + ("weight" to JsonPrimitive(width)))
            }
            previousRows[previousRows.lastIndex] = JsonArray(previousBottom)
            fun saved(rows: List<JsonElement>) =
                current.copy(content = JsonObject(content + ("default" to JsonArray(rows))))
            assertEquals(current, BuiltinLayoutCatalog.refreshPresetRows(saved(previousRows), current))

            val editedKey = JsonObject(previousBottom[1].jsonObject + ("label" to JsonPrimitive("数字")))
            val editedBottom = JsonArray(previousBottom.toMutableList().apply { this[1] = editedKey })
            previousRows[previousRows.lastIndex] = editedBottom
            val edited = saved(previousRows)
            val refreshed = BuiltinLayoutCatalog.refreshPresetRows(edited, current)
            assertEquals(editedBottom, refreshed.content.jsonObject.getValue("default").jsonArray.last())
            if (id == "builtin-zh-17") {
                val customTop = previousRows.first().jsonArray.toMutableList()
                customTop[0] = JsonObject(customTop[0].jsonObject + ("displayText" to JsonPrimitive("自定义")))
                previousRows[0] = JsonArray(customTop)
                val custom = saved(previousRows)
                val updatedRows = BuiltinLayoutCatalog.refreshPresetRows(custom, current)
                    .content.jsonObject.getValue("default").jsonArray
                assertEquals(previousRows.size, updatedRows.size)
                assertEquals(customTop[0], updatedRows.first().jsonArray.first())
            }
        }
    }

    @Test fun nineAndFourteenKeySelectorsStopAboveTheSymbolKey() {
        val asset = File("src/main/assets/bundled/default_keyboard_layout.json").readText()
        val builtins = requireNotNull(BuiltinLayoutCatalog.create(Json.parseToJsonElement(asset).jsonObject))
        for (id in listOf("builtin-zh-9", "builtin-zh-14")) {
            val content = builtins.layouts.getValue(id).content.jsonObject
            val rows = content.getValue("default").jsonArray
            val selector = requireNotNull(AuxBarConfig.parse(content))
            val symbol = rows.last().jsonArray.first().jsonObject
            assertEquals("符号", symbol.getValue("label").jsonPrimitive.content)
            assertEquals(symbol.getValue("weight").jsonPrimitive.float, selector.sizePercent / 100f, 0.00001f)
            assertTrue(selector.reservesBottomRow(rows.size))
            assertEquals(AuxBarConfig.defaultCodeChoiceSymbols, selector.codeChoiceSymbols)
        }
        assertNull(AuxBarConfig.parse(builtins.layouts.getValue("builtin-zh-17").content))
        assertNull(AuxBarConfig.parse(builtins.layouts.getValue("builtin-zh-18").content))
    }

    @Test fun nineKeyRetypeAndZeroUseTheRightColumnAndTheBottomHasASpaceAndPeriod() {
        val asset = File("src/main/assets/bundled/default_keyboard_layout.json").readText()
        val builtins = requireNotNull(BuiltinLayoutCatalog.create(Json.parseToJsonElement(asset).jsonObject))
        val rows = builtins.layouts.getValue("builtin-zh-9").content.jsonObject.getValue("default").jsonArray
        assertEquals(listOf(4, 4, 4, 5), rows.map { it.jsonArray.size })
        val bottom = rows.last().jsonArray.map { it.jsonObject }
        assertEquals(listOf("LayoutSwitchKey", "LayoutSwitchKey", "SpaceKey", "SymbolKey", "ReturnKey"),
            bottom.map { it.getValue("type").jsonPrimitive.content })
        assertEquals("123", bottom[1].getValue("label").jsonPrimitive.content)
        val full = builtins.layouts.getValue(BuiltinLayoutCatalog.CHINESE_ID).content.jsonArray
        val fullPeriod = full.last().jsonArray[4].jsonObject
        assertEquals(fullPeriod - "weight", bottom[3] - "weight")
        assertEquals(0.15, bottom[3].getValue("weight").jsonPrimitive.double, 0.0)
        val space = bottom[2].getValue("swipe").jsonObject.getValue("macro").jsonArray.single().jsonObject
        assertEquals("ascii_mode_toggle", space.getValue("id").jsonPrimitive.content)
        val slash = rows[1].jsonArray.last().jsonObject
        val retype = slash.getValue("composeOverride").jsonObject
        fun tapSym(key: JsonObject) = key.getValue("tap").jsonObject.getValue("macro").jsonArray.single()
            .jsonObject.getValue("keys").jsonArray.single().jsonObject.getValue("fcitx").jsonPrimitive.content
        assertEquals("/", slash.getValue("label").jsonPrimitive.content)
        assertEquals("slash", tapSym(slash))
        assertEquals("重输", retype.getValue("label").jsonPrimitive.content)
        assertEquals("Escape", tapSym(retype))
        val zero = rows[2].jsonArray.last().jsonObject
        assertEquals("0", zero.getValue("label").jsonPrimitive.content)
        assertEquals("KP_0", zero.getValue("sym").jsonPrimitive.content)
    }

    @Test fun stockFourteenKeyGetsTheSelectorUnlessTheUserChoseOtherwise() {
        val asset = File("src/main/assets/bundled/default_keyboard_layout.json").readText()
        val builtins = requireNotNull(BuiltinLayoutCatalog.create(Json.parseToJsonElement(asset).jsonObject))
        val preset = builtins.layouts.getValue("builtin-zh-14")
        val content = preset.content.jsonObject
        val height = JsonObject(mapOf("keyboard_height_percent" to JsonPrimitive(32)))
        val oldRows = JsonArray(content.getValue("default").jsonArray.map { oldAlphabetRow(it) })
        val old = preset.copy(alias = "原布局", content = JsonObject(content + mapOf(
            "__meta__" to height, "default" to oldRows
        )))
        val refreshed = BuiltinLayoutCatalog.refreshPresetRows(old, preset)
        assertEquals(old.alias, refreshed.alias)
        assertEquals(JsonPrimitive(32), refreshed.content.jsonObject.getValue("__meta__").jsonObject["keyboard_height_percent"])
        assertEquals(AuxBarConfig.parse(preset.content), AuxBarConfig.parse(refreshed.content))
        val disabled = BuiltinLayoutCatalog.preserveAuxBarChoice(old, preset)
        val updatedDisabled = BuiltinLayoutCatalog.refreshPresetRows(disabled, preset)
        assertNull(AuxBarConfig.parse(updatedDisabled.content))
        assertEquals(content["default"], updatedDisabled.content.jsonObject["default"])
    }

    @Test fun old26KeyBottomRowUpgradesOnlyWhenStillUnedited() {
        val asset = File("src/main/assets/bundled/default_keyboard_layout.json").readText()
        val builtins = requireNotNull(BuiltinLayoutCatalog.create(Json.parseToJsonElement(asset).jsonObject))
        for (id in listOf(BuiltinLayoutCatalog.CHINESE_ID, BuiltinLayoutCatalog.ENGLISH_ID)) {
            val preset = builtins.layouts.getValue(id)
            val rows = preset.content.jsonArray
            val bottom = rows.last().jsonArray.toMutableList()
            bottom[1] = JsonObject(bottom[1].jsonObject + ("label" to JsonPrimitive("?123")))
            val old = preset.copy(alias = "我的键盘", content = JsonArray(rows.dropLast(1) + listOf(JsonArray(bottom))))
            val updated = BuiltinLayoutCatalog.refreshPresetRows(old, preset)
            assertEquals(old.copy(content = preset.content), updated)

            bottom[2] = JsonObject(bottom[2].jsonObject + ("label" to JsonPrimitive("，")))
            val edited = old.copy(content = JsonArray(rows.dropLast(1) + listOf(JsonArray(bottom))))
            assertSame(edited, BuiltinLayoutCatalog.refreshPresetRows(edited, preset))
        }
    }

    @Test fun eighteenKeyEditingHintsUseSingleGlyphsAndRefreshOnlyStockRows() {
        val asset = File("src/main/assets/bundled/default_keyboard_layout.json").readText()
        val builtins = requireNotNull(BuiltinLayoutCatalog.create(Json.parseToJsonElement(asset).jsonObject))
        val preset = builtins.layouts.getValue("builtin-zh-18")
        val content = preset.content.jsonObject
        val rows = content.getValue("default").jsonArray
        val editRowIndex = rows.lastIndex - 1
        val editRow = rows[editRowIndex].jsonArray
        val oldLabels = mapOf("全" to "全选", "复" to "复制", "贴" to "粘贴", "切" to "剪切")
        val editActions = mapOf("全" to "selectAll", "复" to "copy", "贴" to "paste", "切" to "cut")
        val previousM = Json.parseToJsonElement(
            """{"type":"AlphabetKey","main":"M","alt":";","displayText":"M","weight":0.14}"""
        )
        fun oldEditRow(useLongLabels: Boolean) = JsonArray(editRow.map { entry ->
            val key = entry.jsonObject
            val main = key["main"]?.jsonPrimitive?.content?.uppercase() ?: return@map key
            if (main == "M") return@map previousM
            val label = key.getValue("swipeDownLabel").jsonPrimitive.content
            val action = key.getValue("swipeDown").jsonObject.getValue("macro").jsonArray.single()
                .jsonObject.getValue("action").jsonPrimitive.content
            assertEquals(editActions.getValue(label), action)
            buildJsonObject {
                put("type", "MacroKey")
                put("displayText", oldSharedLabel(key) ?: JsonPrimitive(main))
                put("label", main)
                put("swipeDownLabel", if (useLongLabels) oldLabels.getValue(label) else label)
                put("weight", key.getValue("weight"))
                put("tap", Json.parseToJsonElement("""{"macro":[{"type":"tap","keys":[{"fcitx":"$main"}]}]}"""))
                put("swipeDown", key.getValue("swipeDown"))
            }
        })
        assertEquals(oldLabels.keys.toList() + "首",
            editRow.mapNotNull { it.jsonObject["swipeDownLabel"]?.jsonPrimitive?.content })
        val home = editRow.map { it.jsonObject }.single { it["main"] == JsonPrimitive("m") }
        val full = builtins.layouts.getValue(BuiltinLayoutCatalog.CHINESE_ID).content.jsonArray
        val fullM = full[full.lastIndex - 1].jsonArray.map { it.jsonObject }
            .single { it["main"] == JsonPrimitive("m") }
        assertEquals(JsonPrimitive("AlphabetKey"), home["type"])
        assertFalse("alt" in home)
        assertEquals(fullM.getValue("swipe"), home.getValue("swipeDown"))
        fun layoutWithRow(index: Int, row: JsonArray, from: JsonArray = rows): KeyboardLayoutDefinition {
            val replaced = from.toMutableList().apply { this[index] = row }
            return preset.copy(content = JsonObject(content + ("default" to JsonArray(replaced))))
        }

        val oldRow = oldEditRow(useLongLabels = true)
        val old = layoutWithRow(editRowIndex, oldRow)
        assertEquals(preset, BuiltinLayoutCatalog.refreshPresetRows(old, preset))
        val recent = layoutWithRow(editRowIndex, oldEditRow(useLongLabels = false))
        assertEquals(preset, BuiltinLayoutCatalog.refreshPresetRows(recent, preset))

        val edited = JsonArray(oldRow.toMutableList().apply {
            this[2] = JsonObject(this[2].jsonObject + ("swipeDownLabel" to JsonPrimitive("自定义")))
        })
        val userLayout = layoutWithRow(editRowIndex, edited)
        assertSame(userLayout, BuiltinLayoutCatalog.refreshPresetRows(userLayout, preset))

        val customBottom = JsonArray(rows.last().jsonArray.toMutableList().apply {
            this[0] = JsonObject(this[0].jsonObject + ("label" to JsonPrimitive("符")))
        })
        val oldWithCustomBottom = layoutWithRow(rows.lastIndex, customBottom,
            old.content.jsonObject.getValue("default").jsonArray)
        assertEquals(layoutWithRow(rows.lastIndex, customBottom),
            BuiltinLayoutCatalog.refreshPresetRows(oldWithCustomBottom, preset))
    }

    @Test fun metadataRoundTripsWithoutAffectingResourceIdentity() {
        val layout = keyboard("stable").copy(name = "中文26键", alias = "声笔", author = "作者",
            uppercaseLetters = false, companions = KeyboardCompanions(numberId = "numpad"))
        val source = KeyboardLibraryFile(library = KeyboardLayoutLibrary(listOf(layout)))
        val json = Json.encodeToString(source)
        assertEquals(source, Json.decodeFromString<KeyboardLibraryFile>(json))
        assertFalse(json.contains("supportedSchemaIds"))
        assertFalse(json.contains("targetSchemaId"))
        assertFalse(json.contains("groups"))
        assertTrue(KeyboardLibraryStore.validContent(rows))
        assertFalse(KeyboardLibraryStore.validContent(JsonObject(emptyMap())))
    }

    @Test fun versionOneLayoutContentSurvivesDiscardedGroupMetadata() {
        val old = """{"version":1,"library":{"layouts":[{"id":"old","name":"旧键盘","role":"CHINESE","content":${rows},"supportedSchemaIds":["x"],"targetSchemaId":"x"}],"groups":[]}}"""
        val decoded = Json { ignoreUnknownKeys = true }.decodeFromString<KeyboardLibraryFile>(old)
        assertEquals("old", decoded.library.layouts.single().id)
        assertEquals(rows, decoded.library.layouts.single().content)
        assertEquals(KeyboardCompanions(), decoded.library.layouts.single().companions)
        assertTrue(decoded.library.layouts.single().uppercaseLetters)
    }
}
