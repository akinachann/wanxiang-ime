/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.config

import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonElement
import kotlinx.serialization.json.JsonNull
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import org.fcitx.fcitx5.android.input.keyboard.AuxBarConfig
import org.fcitx.fcitx5.android.input.keyboard.normalizeSharedKeyLetters
import java.security.MessageDigest

/** Only the bundled preset supplies default schema bindings. The old editor
 * still reads the legacy source during the staged migration. The runtime
 * indexes these rows as independent peer layouts, not as Rime sub-modes. */
internal object BuiltinLayoutCatalog {
    const val CHINESE_ID = "builtin-zh-26"
    const val ENGLISH_ID = "builtin-en-26"
    const val NUMBER_ID = "builtin-number"
    const val SYMBOL_PICKER_ID = "builtin-symbol-picker"
    val COMPACT_CHINESE_LAYOUT_IDS = setOf("builtin-zh-9", "builtin-zh-14", "builtin-zh-17", "builtin-zh-18")
    val DEFAULT_CHINESE_SCHEMA_IDS = listOf(
        "wanxiang_9key",
        "wanxiang_14key",
        "wanxiang_17key",
        "wanxiang_18key"
    )

    fun schemaIdsForPreparation(bindings: Map<String, String>, currentSchemaId: String?): List<String> =
        buildList {
            addAll(DEFAULT_CHINESE_SCHEMA_IDS)
            addAll(bindings.keys)
            currentSchemaId?.let(::add)
        }.filter { it.isNotBlank() }.distinct()

    fun create(root: JsonObject): KeyboardLayoutCatalog? {
        val source = root["default"] as? JsonObject ?: return null
        val full = source["default"] ?: return null
        fun preset(id: String, name: String, role: KeyboardRole, content: JsonElement) =
            KeyboardLayoutDefinition(
                id, name, role, content, author = "万象", alias = "万象",
                uppercaseLetters = role == KeyboardRole.CHINESE,
            )
        val layouts = mutableListOf(
            preset(CHINESE_ID, "中文26键", KeyboardRole.CHINESE, full),
            preset(ENGLISH_ID, "英文26键", KeyboardRole.ENGLISH, full),
        )
        fun chinese(id: String, name: String, content: JsonElement?) {
            if (content == null || (content !is JsonArray && content !is JsonObject)) return
            layouts += preset(id, name, KeyboardRole.CHINESE, content)
        }
        chinese("builtin-zh-9", "中文9键", source["wanxiang_t9"])
        chinese("builtin-zh-14", "中文14键", source["wanxiang_14key"])
        chinese("builtin-zh-17", "中文17键", source["wanxiang_17key"])
        chinese("builtin-zh-18", "中文18键", source["wanxiang_zrm_18keys"])
        source["__layer__:数字"]?.let {
            layouts += preset(NUMBER_ID, "数字键盘", KeyboardRole.NUMBER, it)
        }
        root["text_editor"]?.let {
            layouts += preset("builtin-editor", "文本编辑", KeyboardRole.FUNCTION, it)
        }
        return KeyboardLayoutCatalog(KeyboardLayoutLibrary(layouts))
    }

    private val oldFixedHeightLayouts = setOf("builtin-zh-14", "builtin-zh-17", "builtin-zh-18")
    private val oldFixedHeight = mapOf(
        "keyboard_height_percent" to JsonPrimitive(28),
        "keyboard_height_percent_landscape" to JsonPrimitive(28),
    )

    fun refreshPresetHeight(
        saved: KeyboardLayoutDefinition,
        preset: KeyboardLayoutDefinition,
    ): KeyboardLayoutDefinition {
        if (saved.id !in oldFixedHeightLayouts) return saved
        val content = preset.content as? JsonObject ?: return saved
        val metadata = (content["__meta__"] as? JsonObject).orEmpty()
        val oldContent = JsonObject(content + ("__meta__" to JsonObject(metadata + oldFixedHeight)))
        // Only the shipped content identifies the legacy default without erasing custom heights.
        return if (saved.content == oldContent) saved.copy(content = preset.content) else saved
    }

    // Upgrade saved built-in rows only when the user has left them as shipped.
    private val oldNumberLayouts = setOf(
        "df721c2b6881e1ffdab38a0589097c4f4b5a2e9a152a2fd1125b7b8618e0d69b",
        "8e9fe1737d3d443bd300c23e0a87dd3485aeb3b2019ab6088161bf8147b22bf9",
        "bc6bd72fa3f01a6bc3b9b0ac04765d0ad4b01ffe15ac3b497c5854667e6719d6",
        "025aa7bc0225d959bf598229beb999dbdcf42ac833897a3eb36a66bc7d01a20e",
    )
    private val oldTwentySixRows = setOf(
        "4acb8e9d5bc4c9b97ca2cc424ee00565f0146b541fd7240ec39add14dd6c4213",
        "d3ef6cb072f6dd3ff9b42a43a1721687dc8c67b7c1b174755563bf0ab730686a",
    )
    private val oldFourteenAndEighteenRows = setOf(
        "035f85fb2f27e03e84b1d36ed89ce3dc622523e48fbf8eb64c89c15b118b7a4f",
        "bfd939084f407bff1fb8ecd3a18baba1f1b0e665165500371936885ddef7b658",
        "4134df1d76129dc531c81ebd07777475bbc41a6071884caed742e6c9edcbd481",
        "7fe10daefcc8dfa3d87a4a59fd2fc78fc7d1a245a878ee3c8b43b9bcac930342",
        "60bf86d4aae92fadc263797ddc48e8421baf4057a1b1e8b981fc397ff3682655",
    )
    private const val NINE_KEY_BOTTOM_WITH_LANGUAGE =
        "0e4a69babad0b223c13ffeae766a636005648c3dcd57d835885e4a24378fd97b"

    private val oldBottomRows = mapOf(
        CHINESE_ID to oldTwentySixRows,
        ENGLISH_ID to oldTwentySixRows,
        "builtin-zh-9" to setOf(
            "cfdb3d53132bc88db26449bb4bfd7a1c82c069affae6a2fc6ed54a128a468f8d",
            "e507b882ae5d9cab7390033fb7c9200b89071497a23c8c35f85fc3434dc425c6",
            "13d9b0ec8e185fe840ca76057419a6fea9273f59b0b7b62c2984598f71229af9",
            "d27f76434fd1498bfaa9ae7811b4f4cfe303b18449776e462b12d447e1d4d818",
            "ef32a740350e80a64e72cc8f0381b8afbde55352c10b71b7a18f54b1d5a8990b",
            NINE_KEY_BOTTOM_WITH_LANGUAGE,
        ),
        "builtin-zh-14" to oldFourteenAndEighteenRows,
        "builtin-zh-17" to setOf(
            "035f85fb2f27e03e84b1d36ed89ce3dc622523e48fbf8eb64c89c15b118b7a4f",
            "e4defb8804b831919ac3fbc3038ff8bf3df8a0770ee28c3348c72a722f8caa35",
            "2eaa418673975fcb570233fd866e881b3da3509f0b0cc6a8c6c0dffcc8adf683",
            "1915d4d8b235f3594d4d6f495330ebe01d0d57f5cd8ab5876177523394126995",
            "a532f4fc20994f140c2ed78f26bd465d23bb9ea184ef7c9a681ea88100398658",
            "e826dbf47784b003f634ab5a39971faf911ac2c47954d460daa5735cd0ec3a1e",
        ),
        "builtin-zh-18" to oldFourteenAndEighteenRows,
    )

    private val beforeCodeChoiceRows = mapOf(
        "builtin-zh-9" to (
            "ab860cfc43babf66877f8b9ff86a26e7e8f5b752afd622b229d10dd3776a2fa8" to
                "449bd043e6a0c2ee2a405ceb0a54adfa96325101e878409e09d8d7f645991c8b"
            ),
        "builtin-zh-14" to (
            "60e0d3f8bdc579295c898b321ced8dafa4f76bf74ec95f10dd789873e23f7b32" to
                "60bf86d4aae92fadc263797ddc48e8421baf4057a1b1e8b981fc397ff3682655"
            ),
    )

    private val oldEighteenKeyEditRows = setOf(
        "1316e78192380587cb14ce7afcbf0fa1da99c35e1d5e7211364d76e91c1ea4d8",
        "54c5dae01a964822f32aaf0b365dad182be0452afdb71924bef0b6b285bf9971",
    )

    private const val oldSeventeenKeyUpperRows =
        "93f4c037b8d87fae025cc774c1e0ced58fa82ab4e287546ec3fc007c7acccf44"

    // Persist an explicit opt-out so a later read cannot reapply the bundled selector.
    fun preserveAuxBarChoice(saved: KeyboardLayoutDefinition, preset: KeyboardLayoutDefinition?): KeyboardLayoutDefinition {
        if (AuxBarConfig.parse(preset?.content)?.codeChoiceSymbols == null) return saved
        val content = saved.content as? JsonObject ?: JsonObject(mapOf("default" to saved.content))
        val meta = (content["__meta__"] as? JsonObject).orEmpty()
        if ("aux_bar" in meta) return saved
        return saved.copy(content = JsonObject(content + ("__meta__" to JsonObject(meta + ("aux_bar" to JsonNull)))))
    }

    private fun fingerprint(rows: JsonElement): String = MessageDigest.getInstance("SHA-256")
        .digest(rows.toString().toByteArray(Charsets.UTF_8))
        .joinToString("") { "%02x".format(it) }

    fun refreshPresetRows(
        saved: KeyboardLayoutDefinition,
        preset: KeyboardLayoutDefinition,
    ): KeyboardLayoutDefinition {
        if (saved.id == NUMBER_ID) {
            return if (saved.content != preset.content && fingerprint(saved.content) in oldNumberLayouts) {
                saved.copy(content = preset.content)
            } else saved
        }
        val refreshed = refreshLegacyPresetRows(saved, preset)
        val presetRows = defaultRows(preset.content) ?: return refreshed
        val presetKeys = presetRows.flatMap { (it as? JsonArray).orEmpty().filterIsInstance<JsonObject>() }
            .associateWith { it }
        val legacyKeys = buildMap {
            if (preset.id == "builtin-zh-9") {
                val separatorKey = presetKeys.keys.firstOrNull { key ->
                    key["label"] == JsonPrimitive("1") && key["displayText"] == JsonPrimitive("分词")
                }
                if (separatorKey != null) {
                    val previousSeparator = JsonObject(separatorKey + mapOf(
                        "label" to JsonPrimitive("'"),
                        "tap" to legacyTap("apostrophe"),
                        "swipeDown" to legacyTap("KP_1"),
                    ))
                    put(previousSeparator, separatorKey)

                    val composingFace = JsonObject(separatorKey - "weight")
                    val previousNumberFace = JsonObject(separatorKey - "displayText" - "swipeDownLabel" +
                        ("composeOverride" to composingFace))
                    put(previousNumberFace, separatorKey)
                }
            }
            val legacySeparator = if (preset.id == "builtin-zh-17") "" else " "
            for (key in presetKeys.keys) {
                val members = key["sharedLetters"] as? JsonArray ?: continue
                put(JsonObject(key - "sharedLetters"), key)
                if ("displayText" in key) continue
                val letters = normalizeSharedKeyLetters(members.map { (it as? JsonPrimitive)?.content }).orEmpty()
                if (letters.isEmpty()) continue

                // Previous presets wrote the group in displayText, with or without sharedLetters.
                val oldLabel = letters.joinToString(legacySeparator) { it.uppercase() }
                val oldKey = JsonObject(key + ("displayText" to JsonPrimitive(oldLabel)))
                put(oldKey, key)
                put(JsonObject(oldKey - "sharedLetters"), key)
            }
        }
        val content = refreshed.content
        val rows = defaultRows(content) ?: return refreshed
        val hadFixedLetterLabels = saved.id in COMPACT_CHINESE_LAYOUT_IDS

        // Replace only stock keys. Custom labels, actions and explicit shared-letter membership survive.
        fun refreshKey(key: JsonElement): JsonElement {
            if (key !is JsonObject || key in presetKeys) return key
            legacyKeys[key]?.let { return it }
            val letter = normalizeLegacyLetter(key, hadFixedLetterLabels) ?: return key
            return presetKeys[letter] ?: legacyKeys[letter] ?: key
        }
        val updated = JsonArray(rows.map { row ->
            if (row is JsonArray) JsonArray(row.map(::refreshKey)) else row
        })
        if (updated == rows) return refreshed
        return refreshed.copy(content = replaceDefaultRows(content, updated))
    }

    private val legacySymbolNames = mapOf(
        "@" to "at", "/" to "slash", "`" to "grave", "-" to "minus", "=" to "equal",
        "'" to "apostrophe", "\"" to "quotedbl", "?" to "question", "\\" to "backslash",
    )

    private fun legacyTap(code: String) = JsonObject(mapOf("macro" to JsonArray(listOf(
        JsonObject(mapOf(
            "type" to JsonPrimitive("tap"),
            "keys" to JsonArray(listOf(JsonObject(mapOf("fcitx" to JsonPrimitive(code))))),
        )),
    ))))

    private fun normalizeLegacyLetter(key: JsonObject, hadFixedLetterLabels: Boolean): JsonObject? {
        val kind = (key["type"] as? JsonPrimitive)?.content
        val letterField = when (kind) {
            "AlphabetKey" -> "main"
            "MacroKey" -> "label"
            else -> return null
        }
        val previous = key[letterField] as? JsonPrimitive ?: return null
        val letter = previous.content.singleOrNull()?.takeIf { it in 'A'..'Z' } ?: return null
        val fields = key.toMutableMap()
        fields["main"] = JsonPrimitive(letter.lowercaseChar().toString())
        if (hadFixedLetterLabels && fields["displayText"] == previous) fields.remove("displayText")
        if (kind == "MacroKey") {
            if (key["tap"] != legacyTap(letter.toString())) return null
            fields["type"] = JsonPrimitive("AlphabetKey")
            fields.remove("label")
            fields.remove("tap")
            val alt = fields.remove("altLabel") as? JsonPrimitive
            if (alt != null) {
                fields["alt"] = alt
                val code = legacySymbolNames[alt.content] ?: alt.content
                if (key["swipe"] == legacyTap(code)) fields.remove("swipe")
            }
        }
        return JsonObject(fields)
    }

    private fun defaultRows(content: JsonElement): JsonArray? =
        (content as? JsonArray) ?: (content as? JsonObject)?.get("default") as? JsonArray

    private fun replaceDefaultRows(content: JsonElement, rows: JsonArray): JsonElement =
        if (content is JsonObject) JsonObject(content + ("default" to rows)) else rows

    private fun refreshLegacyPresetRows(
        saved: KeyboardLayoutDefinition,
        preset: KeyboardLayoutDefinition,
    ): KeyboardLayoutDefinition {
        val previousBottom = oldBottomRows[saved.id] ?: return saved
        val content = saved.content
        val savedRows = defaultRows(content) ?: return saved
        val presetRows = defaultRows(preset.content) ?: return saved
        beforeCodeChoiceRows[saved.id]?.let { (upperRowsHash, bottomRowHash) ->
            val root = (content as? JsonObject).orEmpty()
            val metadata = (root["__meta__"] as? JsonObject).orEmpty()
            val presetBar = ((preset.content as? JsonObject)?.get("__meta__") as? JsonObject)?.get("aux_bar")
            val bottom = savedRows.lastOrNull()
            if (presetBar != null && bottom != null && "aux_bar" !in metadata &&
                root.keys.all { it == "default" || it == "__meta__" } &&
                fingerprint(JsonArray(savedRows.dropLast(1))) == upperRowsHash &&
                (bottom == presetRows.lastOrNull() || fingerprint(bottom) in (previousBottom + bottomRowHash))
            ) {
                return saved.copy(content = JsonObject(mapOf(
                    "__meta__" to JsonObject(metadata + ("aux_bar" to presetBar)),
                    "default" to presetRows,
                )))
            }
            // Older nine-key rows were updated together. The previous stock bottom can update on its own.
            if (saved.id == "builtin-zh-9" && bottom?.let(::fingerprint) != NINE_KEY_BOTTOM_WITH_LANGUAGE) return saved
        }
        val updatedRows = savedRows.toMutableList()
        fun refreshRow(offsetFromEnd: Int, fingerprints: Set<String>) {
            val index = savedRows.lastIndex - offsetFromEnd
            val row = savedRows.getOrNull(index) as? JsonArray ?: return
            if (fingerprint(row) in fingerprints) {
                val replacement = presetRows.getOrNull(presetRows.lastIndex - offsetFromEnd) as? JsonArray ?: return
                updatedRows[index] = replacement
            }
        }
        refreshRow(offsetFromEnd = 0, previousBottom)
        if (saved.id == "builtin-zh-18") refreshRow(offsetFromEnd = 1, oldEighteenKeyEditRows)
        if (saved.id == "builtin-zh-17" && presetRows.size == savedRows.size + 1 &&
            fingerprint(JsonArray(savedRows.dropLast(1))) == oldSeventeenKeyUpperRows
        ) {
            updatedRows.add(0, presetRows.first())
        }
        if (updatedRows == savedRows) return saved
        return saved.copy(content = replaceDefaultRows(content, JsonArray(updatedRows)))
    }

    /** Only the application preset knows these default scheme mappings. */
    fun defaultId(role: KeyboardRole, schemaId: String? = null): String = when (role) {
        KeyboardRole.ENGLISH -> ENGLISH_ID
        KeyboardRole.NUMBER -> NUMBER_ID
        KeyboardRole.SYMBOL -> SYMBOL_PICKER_ID
        KeyboardRole.FUNCTION -> "builtin-editor"
        KeyboardRole.CHINESE -> when (schemaId) {
            "wanxiang_9key" -> "builtin-zh-9"
            "wanxiang_14key" -> "builtin-zh-14"
            "wanxiang_17key" -> "builtin-zh-17"
            "wanxiang_18key" -> "builtin-zh-18"
            else -> CHINESE_ID
        }
    }

    /** Temporary write-back target for the old height editor. */
    fun legacyKey(id: String): String? = when (id) {
        CHINESE_ID, ENGLISH_ID -> "default"
        "builtin-zh-9" -> "default:wanxiang_t9"
        "builtin-zh-14" -> "default:wanxiang_14key"
        "builtin-zh-17" -> "default:wanxiang_17key"
        "builtin-zh-18" -> "default:wanxiang_zrm_18keys"
        NUMBER_ID -> "default:__layer__:数字"
        else -> null
    }
}
