/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.config

import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonElement
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import kotlinx.serialization.json.jsonArray
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive
import org.fcitx.fcitx5.android.input.keyboard.AuxBarConfig
import org.fcitx.fcitx5.android.input.keyboard.AuxBarPosition
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertSame
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File

class BuiltinLayoutCatalogTest {
    @Test fun preparationIncludesBuiltInBoundAndActiveSchemasWithoutDuplicates() {
        assertEquals(
            listOf("wanxiang_9key", "wanxiang_14key", "wanxiang_17key", "wanxiang_18key", "custom", "active"),
            BuiltinLayoutCatalog.schemaIdsForPreparation(
                bindings = mapOf("custom" to "layout", "wanxiang_17key" to "another-layout"),
                currentSchemaId = "active"
            )
        )
    }

    @Test fun preparationIgnoresBlankSchemaIds() {
        assertEquals(
            BuiltinLayoutCatalog.DEFAULT_CHINESE_SCHEMA_IDS,
            BuiltinLayoutCatalog.schemaIdsForPreparation(mapOf("" to "layout"), " ")
        )
    }

    @Test fun defaultMappingsMatchThePreparedBuiltInSchemaSet() {
        assertEquals("builtin-zh-9", BuiltinLayoutCatalog.defaultId(KeyboardRole.CHINESE, "wanxiang_9key"))
        assertEquals("builtin-zh-14", BuiltinLayoutCatalog.defaultId(KeyboardRole.CHINESE, "wanxiang_14key"))
        assertEquals("builtin-zh-17", BuiltinLayoutCatalog.defaultId(KeyboardRole.CHINESE, "wanxiang_17key"))
        assertEquals("builtin-zh-18", BuiltinLayoutCatalog.defaultId(KeyboardRole.CHINESE, "wanxiang_18key"))
    }

    @Test fun bundledNumberPadBindsItsOperatorsAndKeepsVirtualDigits() {
        val preset = loadBuiltinLayouts().layouts.getValue(BuiltinLayoutCatalog.NUMBER_ID)
        val rows = preset.content.jsonObject.getValue("default").jsonArray.map { row ->
            row.jsonArray.map { it.jsonObject }
        }
        val column = requireNotNull(AuxBarConfig.parse(preset.content))
        assertEquals(KeyboardRole.NUMBER, preset.role)
        assertEquals(AuxBarPosition.Left, column.position)
        assertEquals(17f, column.sizePercent, 0.001f)
        assertTrue(column.symbolsOnly)
        assertTrue(column.reservesBottomRow(rows.size))
        val operators = requireNotNull(column.codeChoiceSymbols)
        assertEquals(
            listOf("%", "+", "-", "/", "*", "=", "×", "÷", "(", ")", "^", "√", "±", "<", ">", "≈", ","),
            operators,
        )
        assertEquals(listOf(4, 4, 4, 5), rows.map { it.size })
        assertTrue(rows.all { it.first()["splitRowDisabled"] == JsonPrimitive(true) })
        assertEquals(JsonPrimitive("BackspaceKey"), rows[0].last()["type"])
        assertEquals(JsonPrimitive("@"), rows[1].last()["label"])
        assertEquals(JsonPrimitive("."), rows[2].last()["label"])
        assertEquals(
            listOf("LayoutSwitchKey", "LayoutSwitchKey", "MacroKey", "MiniSpaceKey", "ReturnKey").map(::JsonPrimitive),
            rows.last().map { it["type"] },
        )
        assertEquals(listOf("Symbol", "Text").map(::JsonPrimitive), rows.last().take(2).map { it["subLabel"] })
        assertEquals(JsonPrimitive("system.back"), rows.last()[1]["iconSlot"])
        assertFalse("iconSlot" in rows.last()[3])
        for (key in rows.take(3).flatMap { it.take(3) } + rows.last()[2]) {
            val digit = key.getValue("label").jsonPrimitive.content
            val tap = key.getValue("tap").jsonObject.getValue("macro").jsonArray.single().jsonObject
            assertEquals(JsonPrimitive("KP_$digit"), tap.getValue("keys").jsonArray.single().jsonObject["fcitx"])
        }
    }

    @Test fun bundledTypingLayoutsPutTheSymbolPickerAtBottomLeft() {
        val catalog = loadBuiltinLayouts()
        for (role in setOf(KeyboardRole.CHINESE, KeyboardRole.ENGLISH, KeyboardRole.NUMBER)) {
            for (preset in catalog.layouts.values.filter { it.role == role }) {
                val rows = (preset.content as? JsonObject)?.getValue("default") ?: preset.content
                val key = rows.jsonArray.last().jsonArray.first().jsonObject
                assertEquals(preset.id, JsonPrimitive("Symbol"), key["subLabel"])
            }
        }
    }

    @Test fun untouchedNumberPadRefreshesThePreviousOperatorOrder() {
        val preset = loadBuiltinLayouts().layouts.getValue(BuiltinLayoutCatalog.NUMBER_ID)
        val content = preset.content.jsonObject
        val meta = content.getValue("__meta__").jsonObject
        val bar = meta.getValue("aux_bar").jsonObject
        val choices = bar.getValue("code_choices").jsonObject
        val symbols = choices.getValue("symbols").jsonArray
        val oldPrefix = listOf("=", "/", "*", "%", "+", "-").map(::JsonPrimitive)
        val oldChoices = JsonObject(choices + ("symbols" to JsonArray(oldPrefix + symbols.drop(6))))
        val oldBar = JsonObject(bar + ("code_choices" to oldChoices))
        val oldMeta = JsonObject(meta + ("aux_bar" to oldBar))
        val saved = preset.copy(content = JsonObject(content + ("__meta__" to oldMeta)))

        assertEquals(preset, BuiltinLayoutCatalog.refreshPresetRows(saved, preset))
    }

    @Test fun customizedNumberPadKeepsItsOwnRows() {
        val preset = loadBuiltinLayouts().layouts.getValue(BuiltinLayoutCatalog.NUMBER_ID)
        val custom = preset.copy(content = Json.parseToJsonElement("""[[{"type":"NumPadKey","label":"9"}]]"""))
        assertSame(custom, BuiltinLayoutCatalog.refreshPresetRows(custom, preset))
    }

    @Test fun builtInLetterKeysSendLowercaseWithUppercaseKeycapsEnabledOnlyForChinese() {
        val catalog = loadBuiltinLayouts()
        for ((id, expectedCount) in mapOf(
            BuiltinLayoutCatalog.CHINESE_ID to 26, BuiltinLayoutCatalog.ENGLISH_ID to 26,
            "builtin-zh-14" to 14, "builtin-zh-17" to 17, "builtin-zh-18" to 18,
        )) {
            val layout = catalog.layouts.getValue(id)
            val rows = (layout.content as? JsonObject)?.getValue("default") ?: layout.content
            val keys = rows.jsonArray.flatMap { it.jsonArray.map { key -> key.jsonObject } }
            val letters = keys.filter { it["type"] == JsonPrimitive("AlphabetKey") }
            assertEquals(id, expectedCount, letters.size)
            assertEquals(id, id != BuiltinLayoutCatalog.ENGLISH_ID, layout.uppercaseLetters)
            for (letter in letters) {
                assertTrue(letter.getValue("main").jsonPrimitive.content.single() in 'a'..'z')
                assertFalse("tap" in letter)
                assertFalse("literalMain" in letter)
                assertFalse("displayText" in letter)
            }
            val groups = letters.mapNotNull { key -> key["sharedLetters"] as? JsonArray }
            val expectedGroups = mapOf("builtin-zh-14" to 12, "builtin-zh-17" to 9, "builtin-zh-18" to 8)
            assertEquals(id, expectedGroups[id] ?: 0, groups.size)
            for (group in groups) {
                val members = group.map { it.jsonPrimitive.content.single() }
                assertEquals(2, members.toSet().size)
                assertTrue(members.all { it in 'a'..'z' })
            }
            assertFalse(keys.any { key ->
                key["type"] == JsonPrimitive("MacroKey") &&
                    key["label"]?.jsonPrimitive?.content?.singleOrNull()?.let { it in 'A'..'Z' } == true
            })
        }
    }

    @Test fun savedStockMacroLettersUpgradeAlongsideEditedKeysAndKeepTheKeycapSetting() {
        val preset = loadBuiltinLayouts().layouts.getValue(BuiltinLayoutCatalog.CHINESE_ID)
        val keys = preset.content.jsonArray.flatMap { it.jsonArray }.map { it.jsonObject }
        val oldA = Json.parseToJsonElement("""
            {"type":"MacroKey","label":"A","altLabel":"@","weight":0.1,
             "tap":{"macro":[{"type":"tap","keys":[{"fcitx":"A"}]}]},
             "swipe":{"macro":[{"type":"tap","keys":[{"fcitx":"at"}]}]}}
        """.trimIndent()).jsonObject
        val oldZ = Json.parseToJsonElement("""
            {"type":"MacroKey","label":"Z","altLabel":"全","weight":0.1,
             "tap":{"macro":[{"type":"tap","keys":[{"fcitx":"Z"}]}]},
             "swipe":{"macro":[{"type":"edit","action":"selectAll"}]}}
        """.trimIndent()).jsonObject
        val editedA = JsonObject(oldA + ("displayText" to JsonPrimitive("我的按键")))
        val fixedA = JsonObject(oldA + ("displayText" to JsonPrimitive("A")))
        val saved = preset.copy(
            uppercaseLetters = false,
            content = JsonArray(listOf(JsonArray(listOf(oldA, oldZ, editedA, fixedA)))),
        )
        val refreshed = BuiltinLayoutCatalog.refreshPresetRows(saved, preset)
        assertEquals(
            listOf(
                keys.single { it["main"] == JsonPrimitive("a") },
                keys.single { it["main"] == JsonPrimitive("z") },
                editedA, fixedA,
            ),
            refreshed.content.jsonArray.single().jsonArray,
        )
        assertFalse(refreshed.uppercaseLetters)
        assertSame(refreshed, BuiltinLayoutCatalog.refreshPresetRows(refreshed, preset))
    }

    @Test fun bundledNineKeySeparatorKeepsItsLabelAndUpgradesUneditedKeys() {
        val preset = loadBuiltinLayouts().layouts.getValue("builtin-zh-9")
        val key = preset.content.jsonObject.getValue("default").jsonArray.first().jsonArray.first().jsonObject
        assertEquals(JsonPrimitive("分词"), key["displayText"])
        assertEquals(JsonPrimitive("1"), key["swipeDownLabel"])
        assertFalse("composeOverride" in key)
        val tap = key.getValue("tap").jsonObject.getValue("macro").jsonArray.single().jsonObject
        assertEquals(JsonPrimitive("1"), tap.getValue("keys").jsonArray.single().jsonObject["fcitx"])
        val swipe = key.getValue("swipeDown").jsonObject.getValue("macro").jsonArray.single().jsonObject
        assertEquals(JsonPrimitive("text"), swipe["type"])
        assertEquals(JsonPrimitive("1"), swipe["text"])

        val oldKey = Json.parseToJsonElement("""
            {"type":"MacroKey","displayText":"分词","label":"'","swipeDownLabel":"1","weight":0,
             "tap":{"macro":[{"type":"tap","keys":[{"fcitx":"apostrophe"}]}]},
             "swipeDown":{"macro":[{"type":"tap","keys":[{"fcitx":"KP_1"}]}]}}
        """.trimIndent()).jsonObject
        val oldNumberFace = Json.parseToJsonElement("""
            {"type":"MacroKey","label":"1","weight":0,
             "tap":{"macro":[{"type":"tap","keys":[{"fcitx":"1"}]}]},
             "swipeDown":{"macro":[{"type":"text","text":"1"}]},
             "composeOverride":{"type":"MacroKey","label":"1","displayText":"分词","swipeDownLabel":"1",
               "tap":{"macro":[{"type":"tap","keys":[{"fcitx":"1"}]}]},
               "swipeDown":{"macro":[{"type":"text","text":"1"}]}}}
        """.trimIndent()).jsonObject
        val customKey = JsonObject(oldKey + ("displayText" to JsonPrimitive("我的分词键")))
        val saved = preset.copy(content = JsonArray(listOf(JsonArray(listOf(oldKey, oldNumberFace, customKey)))))
        val refreshed = BuiltinLayoutCatalog.refreshPresetRows(saved, preset)
        assertEquals(listOf(key, key, customKey), refreshed.content.jsonArray.single().jsonArray)
        assertSame(refreshed, BuiltinLayoutCatalog.refreshPresetRows(refreshed, preset))
    }

    @Test fun nineKeyBottomUpgradeKeepsAnEditedBottomRow() {
        val preset = loadBuiltinLayouts().layouts.getValue("builtin-zh-9")
        val content = preset.content.jsonObject
        val rows = content.getValue("default").jsonArray
        val oldBottom = rows.last().jsonArray.toMutableList()
        oldBottom[3] = Json.parseToJsonElement("""{"type":"LanguageKey","weight":0.15}""")
        fun saved(bottom: List<JsonElement>) = preset.copy(content = JsonObject(
            content + ("default" to JsonArray(rows.dropLast(1) + listOf(JsonArray(bottom))))
        ))

        assertEquals(preset, BuiltinLayoutCatalog.refreshPresetRows(saved(oldBottom), preset))

        oldBottom[1] = JsonObject(oldBottom[1].jsonObject + ("label" to JsonPrimitive("数字")))
        val edited = saved(oldBottom)
        assertSame(edited, BuiltinLayoutCatalog.refreshPresetRows(edited, preset))
    }

    @Test fun sharedLettersAreAddedOnlyToMatchingKeysWithoutAnExplicitSetting() {
        val oldKey = JsonObject(mapOf(
            "type" to JsonPrimitive("AlphabetKey"),
            "main" to JsonPrimitive("Q"),
            "alt" to JsonPrimitive("1"),
            "displayText" to JsonPrimitive("Q W")
        ))
        val members = JsonArray(listOf(JsonPrimitive("q"), JsonPrimitive("w")))
        val presetKey = JsonObject(oldKey - "displayText" + mapOf(
            "main" to JsonPrimitive("q"),
            "sharedLetters" to members,
        ))
        val fixedKey = JsonObject(oldKey + mapOf("main" to JsonPrimitive("q"), "sharedLetters" to members))
        val customKey = JsonObject(fixedKey + ("displayText" to JsonPrimitive("快捷")))
        val disabledKey = JsonObject(fixedKey + ("sharedLetters" to JsonArray(emptyList())))
        val explicitKey = JsonObject(fixedKey + ("sharedLetters" to JsonArray(listOf(JsonPrimitive("w"), JsonPrimitive("e")))))
        val layout = KeyboardLayoutDefinition("builtin-zh-14", "14键", KeyboardRole.CHINESE,
            JsonArray(listOf(JsonArray(listOf(oldKey, fixedKey, customKey, disabledKey, explicitKey)))),
            uppercaseLetters = false)
        val preset = layout.copy(content = JsonArray(listOf(JsonArray(listOf(presetKey)))), uppercaseLetters = true)

        val refreshed = BuiltinLayoutCatalog.refreshPresetRows(layout, preset)
        assertEquals(listOf(presetKey, presetKey, customKey, disabledKey, explicitKey),
            refreshed.content.jsonArray.single().jsonArray)
        assertFalse(refreshed.uppercaseLetters)
        assertSame(refreshed, BuiltinLayoutCatalog.refreshPresetRows(refreshed, preset))
    }

    private fun loadBuiltinLayouts(): KeyboardLayoutCatalog {
        val asset = File("src/main/assets/bundled/default_keyboard_layout.json").readText()
        return requireNotNull(BuiltinLayoutCatalog.create(Json.parseToJsonElement(asset).jsonObject))
    }
}
