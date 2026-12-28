/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.keyboard

import android.graphics.Rect
import android.os.SystemClock
import android.util.TypedValue
import android.view.MotionEvent
import androidx.core.view.allViews
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleOwner
import androidx.lifecycle.LifecycleRegistry
import androidx.lifecycle.setViewTreeLifecycleOwner
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonArray
import kotlinx.serialization.json.jsonPrimitive
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.core.InputMethodEntry
import org.fcitx.fcitx5.android.data.prefs.AppPrefs
import org.fcitx.fcitx5.android.data.prefs.SplitKeyboardStateManager
import org.fcitx.fcitx5.android.data.theme.ThemeManager
import org.fcitx.fcitx5.android.data.theme.ThemePrefs.PunctuationPosition
import org.fcitx.fcitx5.android.data.theme.ThemePreset
import org.fcitx.fcitx5.android.input.font.FontProviderApi
import org.fcitx.fcitx5.android.input.font.FontProviders
import org.fcitx.fcitx5.android.input.popup.PopupAction
import org.fcitx.fcitx5.android.input.popup.PopupActionListener
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config
import org.robolectric.util.ReflectionHelpers
import org.robolectric.util.ReflectionHelpers.ClassParameter

/** Exercise the real keyboard refresh and popup dispatch with layout-owned labels. */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [Config.OLDEST_SDK, 35], application = FcitxApplication::class,
    shadows = [EditorApplicationShadow::class])
class TextKeyboardLabelsTest {
    private val layout = Json.parseToJsonElement("""
        {"default":[[
          {"type":"AlphabetKey","main":"a","alt":"!"},
          {"type":"AlphabetKey","main":"b","displayText":"固定 B","alt":"@"},
          {"type":"SymbolKey","label":"。"},
          {"type":"PlaceholderKey","main":"Decorative A","alt":"▴"}
        ]]}
    """).jsonObject

    // 只有层子布局：不是"按方案细分"，中文与 ASCII 必须共用同一份行缓存。
    private val layeredLayout = Json.parseToJsonElement("""
        {"preview":{
          "default":[[{"type":"AlphabetKey","main":"a","alt":"!"}]],
          "__layer__:数字":[[{"type":"MacroKey","label":"1"}]]
        }}
    """).jsonObject

    // 真正的方案子布局：仍应进入按方案细分路径。
    private val subModeLayout = Json.parseToJsonElement("""
        {"preview":{
          "default":[[{"type":"AlphabetKey","main":"a","alt":"!"}]],
          "英文":[[{"type":"AlphabetKey","main":"q","alt":"@"}]]
        }}
    """).jsonObject

    private val sharedLayout = Json.parseToJsonElement("""
        {"default":[[
          {"type":"AlphabetKey","main":"q","alt":"!","swipeUpLabel":"!","sharedLetters":["q","w"],
            "composeOverride":{"type":"AlphabetKey","main":"x","sharedLetters":["x","c"]}},
          {"type":"MacroKey","sharedLetters":["a","b","c"],
            "tap":{"macro":[{"type":"tap","keys":[{"fcitx":"2"}]}]},
            "longPress":{"macro":[{"type":"text","text":"快捷"}]},"longPressLabel":"快捷"}
        ]]}
    """).jsonObject

    private fun keyboard(preview: JsonObject = layout, block: (TextKeyboard) -> Unit) =
        TextKeyboard.withPreviewLayout(preview) {
            val context = RuntimeEnvironment.getApplication()
            SplitKeyboardStateManager.init(context)
            val ime = InputMethodEntry("preview")
            val keyboard = TextKeyboard(context, ThemePreset.PixelLight, initialIme = ime, isPreview = true)
            keyboard.onInputMethodUpdate(ime)
            try { block(keyboard) } finally { keyboard.onDetach() }
        }

    private fun TextKeyboard.caps() {
        ReflectionHelpers.callInstanceMethod<Unit>(this, "onAction",
            ClassParameter.from(KeyAction::class.java, KeyAction.CapsAction(false)),
            ClassParameter.from(KeyActionListener.Source::class.java, KeyActionListener.Source.Keyboard))
    }

    private fun usesSubMode(keyboard: TextKeyboard, ime: InputMethodEntry): Boolean =
        ReflectionHelpers.callInstanceMethod(
            keyboard, "layoutUsesSubMode",
            ClassParameter.from(InputMethodEntry::class.java, ime)
        )

    private fun TextKeyboard.popup(action: PopupAction) {
        ReflectionHelpers.callInstanceMethod<Unit>(this, "onPopupAction",
            ClassParameter.from(PopupAction::class.java, action))
    }

    @Test fun explicitMainCaseControlsSendingIndependentlyOfAutomaticKeycaps() {
        val rows = Json.parseToJsonElement("""
            {"draft":[[
              {"type":"AlphabetKey","main":"Q","alt":"1"},
              {"type":"AlphabetKey","main":"W","alt":"2","literalMain":true},
              {"type":"AlphabetKey","main":"e","alt":"3"}
            ]]}
        """).jsonObject
        val context = RuntimeEnvironment.getApplication()
        SplitKeyboardStateManager.init(context)
        val ime = InputMethodEntry("draft")
        for (uppercase in listOf(false, true)) {
            val keyboard = TextKeyboard(context, ThemePreset.PixelLight, ime, isPreview = true,
                previewEnglishLayout = false, previewUppercaseLetters = uppercase, previewLayout = rows)
            try {
                keyboard.onInputMethodUpdate(ime)
                val sent = mutableListOf<String>()
                keyboard.keyActionListener = KeyActionListener { action, _ ->
                    (action as? KeyAction.FcitxKeyAction)?.act?.let(sent::add)
                }
                val keys = keyboard.allViews.filterIsInstance<AltTextKeyView>().toList()
                assertEquals(if (uppercase) listOf("Q", "W", "E") else listOf("q", "W", "e"),
                    keys.map { it.mainText.text.toString() })
                keys.forEach { it.performClick() }
                assertEquals(listOf("q", "W", "e"), sent)
            } finally { keyboard.onDetach() }
        }
    }

    @Test fun draftUsesTheCompactPresetKeycapSizesForItsLayoutId() {
        val rows = Json.parseToJsonElement("""
            [[
              {"type":"AlphabetKey","main":"a","alt":"1"},
              {"type":"AlphabetKey","main":"w","alt":"2","sharedLetters":["w","e"]}
            ]]
        """)
        val context = RuntimeEnvironment.getApplication()
        SplitKeyboardStateManager.init(context)
        val ime = InputMethodEntry("draft")
        val original = FontProviders.provider
        FontProviders.provider = object : FontProviderApi by original {
            override val fontSizeMap = mutableMapOf("key_main_font_size" to 25f)
        }
        fun keycapSizes(layoutKey: String, layoutId: String): List<Float> {
            val keyboard = TextKeyboard(
                context, ThemePreset.PixelLight, ime, isPreview = true,
                previewEnglishLayout = false, previewUppercaseLetters = true,
                previewLayout = JsonObject(mapOf(layoutKey to rows)), previewLayoutId = layoutId,
            )
            try {
                keyboard.onInputMethodUpdate(ime)
                return keyboard.allViews.filterIsInstance<AltTextKeyView>()
                    .map { it.mainText.textSize }.toList()
            } finally {
                keyboard.onDetach()
            }
        }
        fun sp(size: Float) = TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_SP, size, context.resources.displayMetrics)
        try {
            val compact = listOf(sp(25f * 0.80f), sp(25f * 0.74f))
            assertEquals(compact, keycapSizes("draft", "builtin-zh-14"))
            assertEquals(compact, keycapSizes("default", "builtin-zh-14"))
            assertEquals(listOf(sp(25f), sp(25f)), keycapSizes("draft", "custom"))
        } finally {
            FontProviders.provider = original
        }
    }

    @Test fun fourteenKeyDraftKeepsItsOwnRowsOnRefreshWithEitherCaseSetting() {
        fun layout(count: Int) = JsonObject(mapOf("default" to JsonArray(
            ('a' until 'a' + count).chunked(7).map { row -> JsonArray(row.map { letter -> JsonObject(mapOf(
                "type" to JsonPrimitive("AlphabetKey"),
                "main" to JsonPrimitive(letter.toString()),
                "alt" to JsonPrimitive("1")
            )) }) }
        )))
        val context = RuntimeEnvironment.getApplication()
        SplitKeyboardStateManager.init(context)
        val ime = InputMethodEntry("default")
        val placement = ThemeManager.prefs.punctuationPosition
        val original = placement.getValue()
        try {
            for (uppercase in listOf(false, true)) {
                val keyboard = TextKeyboard(context, ThemePreset.PixelLight, ime, isPreview = true,
                    previewEnglishLayout = false, previewUppercaseLetters = uppercase, previewLayout = layout(14))
                try {
                    for (position in listOf(PunctuationPosition.TopCenter, PunctuationPosition.TopRight)) {
                        placement.setValue(position)
                        TextKeyboard.withPreviewLayout(layout(26)) {
                            keyboard.refreshStyle()
                            keyboard.onInputMethodUpdate(ime)
                        }
                        val keys = keyboard.allViews.filterIsInstance<AltTextKeyView>().toList()
                        assertEquals(14, keys.size)
                        assertEquals(if (uppercase) "A" else "a", keys.first().mainText.text.toString())
                        assertEquals("1", keys.first().altText.text.toString())
                    }
                } finally { keyboard.onDetach() }
            }
        } finally {
            placement.setValue(original)
        }
    }

    @Test fun labelsSurviveCapsCompositionAndStyleRefresh() = keyboard { keyboard ->
        fun check(letter: String) {
            val keys = keyboard.allViews.filterIsInstance<TextKeyView>().toList()
            assertEquals(listOf(letter, "固定 B", "。", "Decorative A"),
                keys.map { it.mainText.text.toString() })
            assertEquals("keys.period", keys[2].themedIconSlot)
            assertEquals(listOf("!", "@", "", "▴"),
                keys.filterIsInstance<AltTextKeyView>().map { it.altText.text.toString() })
        }
        check("A")
        keyboard.caps()
        check("A")
        keyboard.onCompositionStateChanged(true)
        check("A")
        keyboard.refreshStyle()
        check("A")
        keyboard.caps()
        keyboard.onCompositionStateChanged(false)
        keyboard.refreshStyle()
        check("A")
    }

    @Test fun uppercaseLetterSizeIsSlightlySmallerAndDoesNotAffectOtherLabels() = keyboard { keyboard ->
        val fonts = org.fcitx.fcitx5.android.input.font.FontProviders
        val original = fonts.provider
        val sizes = mutableMapOf<String, Float>()
        val testFonts = object : org.fcitx.fcitx5.android.input.font.FontProviderApi by original {
            override val fontSizeMap: MutableMap<String, Float> get() = sizes
        }
        val cache = org.fcitx.fcitx5.android.core.DirectRimeInputMethodEntryCache()
        val chinese = cache.get(false, "wanxiang", "万象拼音", "Rime")
        val english = cache.get(true, "wanxiang", "万象拼音", "Rime")
        fun sizesOfKeys() = keyboard.allViews.filterIsInstance<TextKeyView>()
            .map { it.mainText.textSize }.toList()
        fun altSize() = keyboard.allViews.filterIsInstance<AltTextKeyView>().first().altText.textSize
        try {
            fonts.provider = testFonts
            keyboard.onInputMethodUpdate(english)
            keyboard.refreshStyle()
            val lowercase = sizesOfKeys()
            val secondary = altSize()

            keyboard.onInputMethodUpdate(chinese)
            val uppercase = sizesOfKeys()
            assertEquals(lowercase[0] * 0.92f, uppercase[0], 0.5f)
            assertEquals(lowercase.drop(1), uppercase.drop(1))
            assertEquals(secondary, altSize(), 0.01f)
            keyboard.refreshStyle()
            assertEquals(uppercase, sizesOfKeys())
            keyboard.onInputMethodUpdate(english)
            assertEquals(lowercase, sizesOfKeys())
            keyboard.caps()
            assertEquals(uppercase, sizesOfKeys())
            keyboard.caps()
            assertEquals(lowercase, sizesOfKeys())

            sizes["key_main_font_size"] = 27f
            fonts.provider = testFonts
            keyboard.refreshStyle()
            val custom = sizesOfKeys()
            keyboard.onInputMethodUpdate(chinese)
            assertEquals(custom, sizesOfKeys())
        } finally {
            fonts.provider = original
        }
    }

    @Test fun chineseAndEnglishKeycapsFollowModeWithoutChangingInputOrCustomLabels() {
        val modeLayout = Json.parseToJsonElement("""
            {"default":[[
              {"type":"AlphabetKey","main":"a","alt":"!"},
              {"type":"MacroKey","label":"b","tap":{"macro":[{"type":"tap","keys":[{"fcitx":"B"}]}]}},
              {"type":"AlphabetKey","main":"c","displayText":"c","alt":"#"},
              {"type":"AlphabetKey","main":"d","displayText":"D","alt":"$"},
              {"type":"PlaceholderKey","main":"x"}
            ]]}
        """).jsonObject
        val context = RuntimeEnvironment.getApplication()
        SplitKeyboardStateManager.init(context)
        val cache = org.fcitx.fcitx5.android.core.DirectRimeInputMethodEntryCache()
        val chinese = cache.get(false, "wanxiang", "万象拼音", "Rime")
        val english = cache.get(true, "wanxiang", "万象拼音", "Rime")
        for (theme in listOf(ThemePreset.Pulan, ThemePreset.Watercolor)) {
            TextKeyboard.withPreviewLayout(modeLayout) {
                val keyboard = TextKeyboard(context, theme, initialIme = chinese, isPreview = true)
                fun labels() = keyboard.allViews.filterIsInstance<TextKeyView>().map { it.mainText.text.toString() }.toList()
                try {
                    keyboard.onInputMethodUpdate(chinese)
                    assertEquals(listOf("A", "B", "c", "D", "x"), labels())
                    val macro = MacroAction(listOf(MacroStep.Tap(listOf(KeyRef.Fcitx("B")))))
                    val transformed = ReflectionHelpers.callInstanceMethod<MacroAction>(
                        keyboard, "preprocessMacroAction",
                        ClassParameter.from(MacroAction::class.java, macro),
                        ClassParameter.from(KeyActionListener.Source::class.java, KeyActionListener.Source.Keyboard)
                    )
                    assertEquals(MacroAction(listOf(MacroStep.Tap(listOf(KeyRef.Fcitx("b"))))), transformed)
                    keyboard.onInputMethodUpdate(english)
                    assertEquals(listOf("a", "b", "c", "D", "x"), labels())
                    keyboard.caps()
                    assertEquals(listOf("A", "B", "c", "D", "x"), labels())
                    keyboard.caps()
                    assertEquals(listOf("a", "b", "c", "D", "x"), labels())
                    keyboard.onInputMethodUpdate(chinese)
                    keyboard.onCompositionStateChanged(true)
                    keyboard.refreshStyle()
                    assertEquals(listOf("A", "B", "c", "D", "x"), labels())
                } finally {
                    keyboard.onDetach()
                }
            }
        }
    }

    @Test fun layoutCaseSettingKeepsCustomTextAndPunctuationLiteral() {
        val rows = Json.parseToJsonElement("""
            {"default":[[
              {"type":"AlphabetKey","main":"a","alt":"!"},
              {"type":"MacroKey","label":"b","tap":{"macro":[{"type":"tap","keys":[{"fcitx":"b"}]}]}},
              {"type":"AlphabetKey","main":"c","displayText":"c","alt":"#"},
              {"type":"AlphabetKey","main":"j","displayText":"J j","alt":"@"},
              {"type":"SymbolKey","label":"。"}
            ]]}
        """).jsonObject
        val context = RuntimeEnvironment.getApplication()
        SplitKeyboardStateManager.init(context)
        val ime = InputMethodEntry("default")
        TextKeyboard.withPreviewLayout(rows) {
            for (uppercase in listOf(false, true)) {
                val keyboard = TextKeyboard(context, ThemePreset.Pulan, ime,
                    isPreview = true, previewUppercaseLetters = uppercase)
                fun labels() = keyboard.allViews.filterIsInstance<TextKeyView>().map { it.mainText.text.toString() }.toList()
                try {
                    keyboard.onInputMethodUpdate(ime)
                    val fixed = listOf("c", "J j", "。")
                    val automatic = if (uppercase) listOf("A", "B") else listOf("a", "b")
                    assertEquals(automatic + fixed, labels())
                    keyboard.caps()
                    assertEquals(listOf("A", "B") + fixed, labels())
                    keyboard.caps()
                    assertEquals(automatic + fixed, labels())
                } finally { keyboard.onDetach() }
            }
        }
    }

    @Test fun sharedKeycapsFollowLayoutCaseInNormalAndComposingPreviews() {
        val rows = Json.parseToJsonElement("""
            {"draft":[[
              {"type":"AlphabetKey","main":"q","sharedLetters":["w","e"],
                "composeOverride":{"type":"AlphabetKey","main":"z","sharedLetters":["x","c"]}},
              {"type":"MacroKey","sharedLetters":["a","b","c"],
                "tap":{"macro":[{"type":"tap","keys":[{"fcitx":"2"}]}]}},
              {"type":"AlphabetKey","main":"j","displayText":"j J","sharedLetters":["j","k"]}
            ]]}
        """).jsonObject
        val context = RuntimeEnvironment.getApplication()
        SplitKeyboardStateManager.init(context)
        val ime = InputMethodEntry("draft")
        for (uppercase in listOf(null, false, true)) {
            val keyboard = TextKeyboard(context, ThemePreset.PixelLight, ime, isPreview = true,
                previewEnglishLayout = false, previewUppercaseLetters = uppercase, previewLayout = rows)
            fun labels() = keyboard.allViews.filterIsInstance<AltTextKeyView>().map { it.mainText.text.toString() }.toList()
            try {
                keyboard.onInputMethodUpdate(ime)
                val macro = if (uppercase == true) "A B C" else "a b c"
                val normal = if (uppercase == true) "W E" else "w e"
                val composing = if (uppercase == true) "X C" else "x c"
                assertEquals(listOf(normal, macro, "j J"), labels())
                keyboard.onCompositionStateChanged(true)
                assertEquals(listOf(composing, macro, "j J"), labels())
                keyboard.onCompositionStateChanged(false)
                assertEquals(listOf(normal, macro, "j J"), labels())
            } finally {
                keyboard.onDetach()
            }
        }
    }

    @Test fun builtinCompactAlphabetKeysSendUppercaseOnce() {
        val context = RuntimeEnvironment.getApplication()
        val root = context.assets.open("bundled/default_keyboard_layout.json").bufferedReader().use {
            Json.parseToJsonElement(it.readText()).jsonObject["default"]!!.jsonObject
        }
        for (id in listOf("wanxiang_14key", "wanxiang_17key", "wanxiang_zrm_18keys")) {
            val rows = root[id]!!.jsonObject["default"]!!.jsonArray
            val keyDef = rows.flatMap { it.jsonArray }.first {
                it.jsonObject["type"]?.jsonPrimitive?.content == "AlphabetKey" &&
                    it.jsonObject["sharedLetters"] != null
            }.jsonObject
            val expected = keyDef["main"]!!.jsonPrimitive.content
            val preview = JsonObject(mapOf("default" to JsonArray(listOf(JsonArray(listOf(keyDef))))))
            keyboard(preview) { keyboard ->
                val sent = mutableListOf<Pair<String, Boolean>>()
                keyboard.keyActionListener = KeyActionListener { action, _ ->
                    (action as? KeyAction.FcitxKeyAction)?.let { sent.add(it.act to it.states.shift) }
                }
                val key = keyboard.allViews.filterIsInstance<AltTextKeyView>().first()
                keyboard.caps()
                key.performClick()
                key.performClick()
                assertEquals(id, listOf(expected.uppercase() to true, expected.lowercase() to false), sent)
            }
        }
    }

    @Test fun sharedLetterTapUsesShiftOnlyForFirstLetterAndKeepsLock() = keyboard(sharedLayout) { keyboard ->
        val key = keyboard.allViews.filterIsInstance<AltTextKeyView>().first()
        val sent = mutableListOf<Pair<String, Boolean>>()
        keyboard.keyActionListener = KeyActionListener { action, _ ->
            (action as? KeyAction.FcitxKeyAction)?.let { sent.add(it.act to it.states.shift) }
        }
        keyboard.caps()
        key.performClick()
        key.performClick()
        ReflectionHelpers.callInstanceMethod<Unit>(keyboard, "onAction",
            ClassParameter.from(KeyAction::class.java, KeyAction.CapsAction(true)),
            ClassParameter.from(KeyActionListener.Source::class.java, KeyActionListener.Source.Keyboard))
        key.performClick()
        key.performClick()
        assertEquals(listOf("Q" to true, "q" to false, "Q" to true, "Q" to true), sent)
    }

    @Test fun sharedLetterFlicksSendOneKeyAndKeepTapAndVerticalSwipe() = keyboard(sharedLayout) { keyboard ->
        val key = keyboard.allViews.filterIsInstance<AltTextKeyView>().first()
        val density = key.resources.displayMetrics.density
        key.layout(0, 0, (150 * density).toInt(), (150 * density).toInt())
        val owner = object : LifecycleOwner {
            override val lifecycle = LifecycleRegistry(this)
        }
        owner.lifecycle.currentState = Lifecycle.State.STARTED
        keyboard.setViewTreeLifecycleOwner(owner)
        val swipe = AppPrefs.getInstance().keyboard.swipeSymbolDirection
        val previous = swipe.getValue()
        swipe.setValue(SwipeSymbolDirection.Up)
        val sent = mutableListOf<String>()
        keyboard.keyActionListener = KeyActionListener { action, _ ->
            (action as? KeyAction.FcitxKeyAction)?.act?.let(sent::add)
        }

        fun stroke(
            dx: Float,
            dy: Float,
            sendMove: Boolean = true,
            cancelled: Boolean = false,
            beforeRelease: () -> Unit = {},
        ) {
            val downTime = SystemClock.uptimeMillis()
            fun touch(action: Int, x: Float, y: Float) {
                val event = MotionEvent.obtain(
                    downTime, SystemClock.uptimeMillis(), action, x * density, y * density, 0
                )
                try {
                    key.onTouchEvent(event)
                } finally {
                    event.recycle()
                }
            }
            val startX = 75f
            val startY = 55f
            touch(MotionEvent.ACTION_DOWN, startX, startY)
            if (sendMove) touch(MotionEvent.ACTION_MOVE, startX + dx, startY + dy)
            beforeRelease()
            touch(if (cancelled) MotionEvent.ACTION_CANCEL else MotionEvent.ACTION_UP, startX + dx, startY + dy)
        }

        try {
            stroke(3f, 1f, sendMove = false)
            stroke(24f, 4f, sendMove = false)
            stroke(-60f, 4f)
            stroke(20f, -42f)
            stroke(24f, 4f, cancelled = true)
            stroke(0f, 0f, sendMove = false) { keyboard.onCompositionStateChanged(true) }
            assertEquals(listOf("q", "w", "q", "!", "x"), sent)
            keyboard.onCompositionStateChanged(false)
            keyboard.caps()
            stroke(24f, 4f, sendMove = false)
            stroke(24f, 4f, sendMove = false)
            assertEquals(listOf("q", "w", "q", "!", "x", "W", "w"), sent)
        } finally {
            swipe.setValue(previous)
            owner.lifecycle.currentState = Lifecycle.State.DESTROYED
        }
    }

    @Test fun sharedLetterPopupsFollowCapsAndComposeAndKeepTheLongPressMacro() = keyboard(sharedLayout) { keyboard ->
        val popups = mutableListOf<PopupAction.ShowKeyboardAction>()
        val macroPopups = mutableListOf<PopupAction.ShowLongPressKeyboardAction>()
        keyboard.popupActionListener = PopupActionListener { action ->
            when (action) {
                is PopupAction.ShowKeyboardAction -> popups.add(action)
                is PopupAction.ShowLongPressKeyboardAction -> macroPopups.add(action)
                else -> Unit
            }
        }
        fun firstKey() = keyboard.allViews.filterIsInstance<AltTextKeyView>().first()
        firstKey().performLongClick()
        val macroKey = keyboard.allViews.filterIsInstance<AltTextKeyView>().elementAt(1)
        macroKey.performLongClick()
        assertEquals(listOf("a", "b", "c"), macroPopups.single().sharedLetters)
        assertEquals("快捷", macroPopups.single().keyboard.displayLabel)
        assertEquals(MacroAction(listOf(MacroStep.Text("快捷"))), macroPopups.single().keyboard.action)

        keyboard.caps()
        firstKey().performLongClick()
        keyboard.caps()
        keyboard.onCompositionStateChanged(true)
        firstKey().performLongClick()
        assertEquals(
            listOf(listOf("q", "w"), listOf("Q", "W"), listOf("x", "c")),
            popups.map { it.sharedLetters }
        )
    }

    @Test fun independentEnglishLayoutPreviewUsesHalfWidthPunctuationWithoutAnAsciiIme() {
        val context = RuntimeEnvironment.getApplication()
        SplitKeyboardStateManager.init(context)
        val ime = InputMethodEntry("default")
        val punctuation = Json.parseToJsonElement("""
            {"default":[[
              {"type":"SymbolKey","label":"。","swipeUpLabel":"？",
                "swipeUp":{"macro":[{"type":"tap","keys":[{"fcitx":"question"}]}]}},
              {"type":"MacroKey","label":"，","tap":{"macro":[{"type":"tap","keys":[{"fcitx":"comma"}]}]}},
              {"type":"AlphabetKey","main":"a","alt":"!"}
            ]]}
        """).jsonObject
        TextKeyboard.withPreviewLayout(punctuation) {
            for (english in listOf(false, true)) {
                val keyboard = TextKeyboard(context, ThemePreset.Pulan, initialIme = ime,
                    isPreview = true, previewEnglishLayout = english)
                try {
                    keyboard.onInputMethodUpdate(ime)
                    keyboard.refreshStyle()
                    val keys = keyboard.allViews.filterIsInstance<AltTextKeyView>().toList()
                    assertEquals(if (english) "." else "。", keys[0].mainText.text.toString())
                    assertEquals(if (english) "?" else "？", keys[0].altText.text.toString())
                    assertEquals(if (english) "," else "，", keys[1].mainText.text.toString())
                } finally { keyboard.onDetach() }
            }
        }
    }

    @Test fun directInputPunctuationFollowsModeAndRestoresChineseLabels() {
        val punctuationLayout = Json.parseToJsonElement("""
            {"default":[[
              {"type":"SymbolKey","label":"。","swipeUpLabel":"？",
                "swipeUp":{"macro":[{"type":"tap","keys":[{"fcitx":"question"}]}]}},
              {"type":"MacroKey","label":",","tap":{"macro":[{"type":"tap","keys":[{"fcitx":"comma"}]}]},
                "swipeUpLabel":"、","swipeUp":{"macro":[{"type":"text","text":"、","directText":"\\"}]}},
              {"type":"PlaceholderKey","main":"。"}
            ]]}
        """).jsonObject
        val context = RuntimeEnvironment.getApplication()
        SplitKeyboardStateManager.init(context)
        val cache = org.fcitx.fcitx5.android.core.DirectRimeInputMethodEntryCache()
        val chinese = cache.get(false, "wanxiang", "万象拼音", "Rime")
        val english = cache.get(true, "wanxiang", "万象拼音", "Rime")
        val previousPassword = TextKeyboard.isPasswordDefaultLayout()
        TextKeyboard.setPasswordDefaultLayout(false)
        try {
            TextKeyboard.withPreviewLayout(punctuationLayout) {
                val keyboard = TextKeyboard(context, ThemePreset.Pulan, initialIme = chinese)
                fun check(main: String, question: String, enumeration: String) {
                    val keys = keyboard.allViews.filterIsInstance<AltTextKeyView>().toList()
                    assertEquals(main, keys[0].mainText.text.toString())
                    assertEquals(question, keys[0].altText.text.toString())
                    assertEquals(enumeration, keys[1].altText.text.toString())
                    assertEquals("。", keys[2].mainText.text.toString())
                }
                fun transform(text: String, directText: String? = null): MacroAction = ReflectionHelpers.callInstanceMethod(
                    keyboard, "preprocessMacroAction",
                    ClassParameter.from(MacroAction::class.java, MacroAction(listOf(MacroStep.Text(text, directText)))),
                    ClassParameter.from(KeyActionListener.Source::class.java, KeyActionListener.Source.Keyboard)
                )
                try {
                    keyboard.onInputMethodUpdate(chinese)
                    check("。", "？", "、")
                    keyboard.onInputMethodUpdate(english)
                    check(".", "?", "\\")
                    keyboard.caps()
                    check(".", "?", "\\")
                    keyboard.caps()
                    check(".", "?", "\\")
                    assertEquals(MacroAction(listOf(MacroStep.Text("\\"))), transform("、", "\\"))
                    assertEquals(MacroAction(listOf(MacroStep.Text("、"))), transform("、"))
                    assertEquals(MacroAction(listOf(MacroStep.Text("你好，世界"))), transform("你好，世界"))
                    keyboard.onCompositionStateChanged(true)
                    keyboard.refreshStyle()
                    check(".", "?", "\\")
                    keyboard.onInputMethodUpdate(chinese)
                    check("。", "？", "、")
                    assertEquals(MacroAction(listOf(MacroStep.Text("、"))), transform("、", "\\"))
                    TextKeyboard.setPasswordDefaultLayout(true)
                    keyboard.onInputMethodUpdate(chinese)
                    check(".", "?", "\\")
                    assertEquals(MacroAction(listOf(MacroStep.Text("\\"))), transform("、", "\\"))
                    assertEquals(MacroAction(listOf(MacroStep.Text("、"))), transform("、"))
                    TextKeyboard.setPasswordDefaultLayout(false)
                    keyboard.onInputMethodUpdate(chinese)
                    check("。", "？", "、")
                } finally {
                    keyboard.onDetach()
                }
            }
        } finally {
            TextKeyboard.setPasswordDefaultLayout(previousPassword)
        }
    }

    @Test fun directPunctuationKeepsTheOriginalLongPressPresetLookup() = keyboard { keyboard ->
        val selected = mutableListOf<KeyDef.Popup.Keyboard.Preset>()
        keyboard.popupActionListener = PopupActionListener { action ->
            if (action is PopupAction.ShowKeyboardAction && action.keyboard is KeyDef.Popup.Keyboard.Preset) {
                selected.add(action.keyboard)
            }
        }
        val cache = org.fcitx.fcitx5.android.core.DirectRimeInputMethodEntryCache()
        keyboard.onInputMethodUpdate(cache.get(true, "wanxiang", "万象拼音", "Rime"))
        val preset = KeyDef.Popup.Keyboard.Preset("。", fallbackLabel = ".")
        keyboard.popup(PopupAction.ShowKeyboardAction(1, preset, Rect(0, 0, 40, 60)))
        assertEquals(listOf(preset), selected)
    }

    @Test fun customSwipeLabelsStayIndependentOfEventsInEnglishPreviewAndRuntime() {
        val customLayout = Json.parseToJsonElement("""
            {"default":[[
              {"type":"AlphabetKey","main":"q","swipeUpLabel":"1","swipeDownLabel":"!",
                "swipeDown":{"macro":[{"type":"text","text":"1"}]}},
              {"type":"AlphabetKey","main":"w","swipeUpLabel":"@","swipeDownLabel":"?",
                "swipeUp":{"macro":[{"type":"tap","keys":[{"fcitx":"M"}]}]},
                "swipeDown":{"macro":[{"type":"tap","keys":[{"fcitx":"1"}]}]}},
              {"type":"AlphabetKey","main":"e","swipeUpLabel":"？","swipeDownLabel":"！",
                "swipeUp":{"macro":[{"type":"tap","keys":[{"fcitx":"exclam"}]}]},
                "swipeDown":{"macro":[{"type":"text","text":"M"}]}},
              {"type":"MacroKey","label":"5","tap":{"macro":[{"type":"tap","keys":[{"fcitx":"5"}]}]},
                "swipeUpLabel":"-","swipeDownLabel":"x",
                "swipeUp":{"macro":[{"type":"text","text":"?"}]},
                "swipeDown":{"macro":[{"type":"tap","keys":[{"fcitx":"2"}]}]}}
            ]]}
        """).jsonObject
        val expected = listOf("1" to "!", "@" to "?", "？" to "！", "-" to "x")
        val context = RuntimeEnvironment.getApplication()
        SplitKeyboardStateManager.init(context)
        val cache = org.fcitx.fcitx5.android.core.DirectRimeInputMethodEntryCache()
        val chinese = cache.get(false, "wanxiang", "万象拼音", "Rime")
        val english = cache.get(true, "wanxiang", "万象拼音", "Rime")
        val previousPassword = TextKeyboard.isPasswordDefaultLayout()
        TextKeyboard.setPasswordDefaultLayout(false)
        try {
            TextKeyboard.withPreviewLayout(customLayout) {
                // Reproduce the English layout editor preview even without a live ASCII IME.
                val preview = TextKeyboard(context, ThemePreset.Pulan, initialIme = chinese,
                    isPreview = true, previewEnglishLayout = true)
                fun check(keyboard: TextKeyboard) {
                    val keys = keyboard.allViews.filterIsInstance<AltTextKeyView>().toList()
                    assertEquals(expected, keys.map { it.altText.text.toString() to it.altText1.text.toString() })
                    val qSwipe = keys[0].boundBehaviors.filterIsInstance<KeyDef.Behavior.Swipe>().single()
                    assertEquals(MacroAction(listOf(MacroStep.Text("1"))), qSwipe.downMacro)
                    val wSwipe = keys[1].boundBehaviors.filterIsInstance<KeyDef.Behavior.Swipe>().single()
                    assertEquals(MacroAction(listOf(MacroStep.Tap(listOf(KeyRef.Fcitx("M"))))), wSwipe.upMacro)
                    assertEquals(MacroAction(listOf(MacroStep.Tap(listOf(KeyRef.Fcitx("1"))))), wSwipe.downMacro)
                }
                try {
                    preview.onInputMethodUpdate(chinese)
                    check(preview)
                    preview.caps()
                    preview.onCompositionStateChanged(true)
                    preview.refreshStyle()
                    check(preview)
                } finally { preview.onDetach() }

                // Use the same draft with the real runtime mode-switch path.
                val keyboard = TextKeyboard(context, ThemePreset.Pulan, initialIme = chinese)
                try {
                    for (ime in listOf(chinese, english, chinese)) {
                        keyboard.onInputMethodUpdate(ime)
                        check(keyboard)
                        keyboard.refreshStyle()
                        check(keyboard)
                    }
                } finally { keyboard.onDetach() }
            }
        } finally {
            TextKeyboard.setPasswordDefaultLayout(previousPassword)
        }
    }

    @Test fun directLabelsFollowActionsRatherThanACharacterConversionTable() {
        assertEquals(".", directActionLabel("。", KeyAction.FcitxKeyAction("."), true))
        assertEquals("。", directActionLabel("。", KeyAction.FcitxKeyAction("."), false))
        assertEquals("、", directActionLabel("、", MacroAction(listOf(MacroStep.Text("、"))), true))
        assertEquals("\\", directActionLabel("、", MacroAction(listOf(MacroStep.Text("、", "\\"))), true))
        assertEquals("?", directActionLabel("？", MacroAction(listOf(MacroStep.Tap(listOf(KeyRef.Fcitx("question"))))), true))
        assertEquals("自定义", directActionLabel("自定义", KeyAction.FcitxKeyAction("."), true))
        assertEquals("！", directActionLabel("！", MacroAction(listOf(MacroStep.Text("！"))), true))
        assertEquals("*", directActionLabel("×", MacroAction(listOf(MacroStep.Tap(listOf(KeyRef.Fcitx("KP_Multiply"))))), true))
        // A custom label is not the output of its event, in either direction.
        assertEquals("!", directActionLabel("!", MacroAction(listOf(MacroStep.Text("1"))), true))
        assertEquals("!", directActionLabel("!", MacroAction(listOf(MacroStep.Tap(listOf(KeyRef.Fcitx("M"))))), true))
        assertEquals("?", directActionLabel("?", KeyAction.FcitxKeyAction("exclam"), true))
        assertEquals("1", directActionLabel("1", KeyAction.FcitxKeyAction("M"), true))
        assertEquals("a", directActionLabel("a", KeyAction.FcitxKeyAction("1"), true))
        assertEquals("？", directActionLabel("？", KeyAction.FcitxKeyAction("exclam"), true))
        assertEquals("！", directActionLabel("！", MacroAction(listOf(MacroStep.Text("M"))), true))
        assertEquals("←", directActionLabel("←", KeyAction.FcitxKeyAction("question"), true))
        assertEquals("？", directActionLabel("？", MacroAction(listOf(MacroStep.Text("、", "\\"))), true))
        assertEquals(",", directActionLabel("，", KeyAction.FcitxKeyAction("comma"), true))
        assertEquals("/", directActionLabel("÷", KeyAction.FcitxKeyAction("/"), true))
        assertEquals("\\", directActionLabel("、", KeyAction.FcitxKeyAction("backslash"), true))
        val action = MacroAction(listOf(MacroStep.Text("、", "\\")))
        val codec = org.fcitx.fcitx5.android.ui.main.settings.behavior.utils.LayoutJsonUtils
        assertEquals(action, codec.parseMacroAction(codec.macroActionToJson(action)))
    }

    @Test fun layerEntriesDoNotMakeAFlatLayoutSubModeSpecific() {
        TextKeyboard.withPreviewLayout(layeredLayout) {
            val context = RuntimeEnvironment.getApplication()
            SplitKeyboardStateManager.init(context)
            val previewIme = InputMethodEntry("preview")
            val keyboard = TextKeyboard(context, ThemePreset.PixelLight, initialIme = previewIme, isPreview = true)
            keyboard.onInputMethodUpdate(previewIme)
            try {
                // __layer__:数字 是布局内的层，不是按方案细分；ASCII/中文不能再各存一份行缓存。
                assertFalse(usesSubMode(keyboard, previewIme))
            } finally {
                keyboard.onDetach()
            }
        }
        TextKeyboard.withPreviewLayout(subModeLayout) {
            val context = RuntimeEnvironment.getApplication()
            SplitKeyboardStateManager.init(context)
            val previewIme = InputMethodEntry("preview")
            val keyboard = TextKeyboard(context, ThemePreset.PixelLight, initialIme = previewIme, isPreview = true)
            keyboard.onInputMethodUpdate(previewIme)
            try {
                // 真正的子模式布局仍要进入按方案细分路径。
                assertTrue(usesSubMode(keyboard, previewIme))
            } finally {
                keyboard.onDetach()
            }
        }
    }

    @Test fun popupPreviewsKeepLiteralSymbolsAndExistingLetterCaps() = keyboard { keyboard ->
        val previews = mutableListOf<String>()
        keyboard.popupActionListener = PopupActionListener { action ->
            when (action) {
                is PopupAction.PreviewAction -> previews.add(action.content)
                is PopupAction.PreviewUpdateAction -> previews.add(action.content)
                else -> Unit
            }
        }
        keyboard.caps()
        keyboard.popup(PopupAction.PreviewAction(1, "a", Rect(0, 0, 40, 60)))
        keyboard.popup(PopupAction.PreviewUpdateAction(1, "."))
        keyboard.popup(PopupAction.PreviewUpdateAction(1, "，"))
        keyboard.popup(PopupAction.PreviewUpdateAction(1, "👨‍💻"))
        assertEquals(listOf("A", ".", "，", "👨‍💻"), previews)
    }
}
