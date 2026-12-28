/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input

import android.text.InputType
import android.view.KeyEvent
import android.view.View
import android.view.inputmethod.BaseInputConnection
import android.view.inputmethod.EditorInfo
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.core.CapabilityFlags
import org.fcitx.fcitx5.android.input.cursor.CursorTracker
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config
import org.robolectric.util.ReflectionHelpers
import org.robolectric.util.ReflectionHelpers.ClassParameter

/** Arrow keys and selection swipes must land on whole characters, never inside an emoji. */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [Config.OLDEST_SDK, 35], application = FcitxApplication::class,
    shadows = [EditorApplicationShadow::class, StatisticsInputConnectionShadow::class])
class CharacterCursorMovementTest {
    private lateinit var service: FcitxInputMethodService
    private lateinit var tracker: CursorTracker
    private var text = ""
    private var start = 0
    private var end = 0
    private var readable = true
    private var returnsEmpty = false
    private var reads = 0
    private var selectionReads = 0
    private val requests = mutableListOf<Pair<Int, Int>>()

    @Before fun openEditor() {
        service = Robolectric.buildService(FcitxInputMethodService::class.java).get()
        tracker = ReflectionHelpers.getField(service, "selection")
        StatisticsInputConnectionShadow.editorInfo = EditorInfo().apply { inputType = InputType.TYPE_CLASS_TEXT }
        StatisticsInputConnectionShadow.connection =
            object : BaseInputConnection(View(RuntimeEnvironment.getApplication()), false) {
                override fun getTextBeforeCursor(length: Int, flags: Int): CharSequence? {
                    reads++
                    if (returnsEmpty) return ""
                    return if (readable) text.take(start).takeLast(length) else null
                }

                override fun getSelectedText(flags: Int): CharSequence? {
                    selectionReads++
                    return if (readable && start != end) text.substring(start, end) else null
                }

                override fun getTextAfterCursor(length: Int, flags: Int): CharSequence? {
                    reads++
                    if (returnsEmpty) return ""
                    return if (readable) text.drop(end).take(length) else null
                }

                // Like a real editor, apply at once and ignore positions outside the text.
                override fun setSelection(newStart: Int, newEnd: Int): Boolean {
                    requests += newStart to newEnd
                    if (newStart in 0..text.length && newEnd in 0..text.length) {
                        start = newStart
                        end = newEnd
                    }
                    return true
                }
            }
    }

    @After fun closeEditor() {
        StatisticsInputConnectionShadow.connection = null
        StatisticsInputConnectionShadow.editorInfo = null
    }

    private fun edit(value: String, selectionStart: Int = value.length, selectionEnd: Int = selectionStart) {
        text = value
        start = selectionStart
        end = selectionEnd
        tracker.resetTo(start, end)
        requests.clear()
    }

    private fun arrow(keyCode: Int) {
        ReflectionHelpers.callInstanceMethod<Unit>(service, "handleArrowKey",
            ClassParameter.from(Int::class.javaPrimitiveType!!, keyCode))
    }

    private fun left() = arrow(KeyEvent.KEYCODE_DPAD_LEFT)
    private fun right() = arrow(KeyEvent.KEYCODE_DPAD_RIGHT)

    private fun assertSelection(expectedStart: Int, expectedEnd: Int = expectedStart) {
        assertEquals("editor", expectedStart to expectedEnd, start to end)
        assertEquals("prediction", expectedStart to expectedEnd, tracker.latest.start to tracker.latest.end)
    }

    @Test fun arrowsCrossEachEmojiInOneStep() {
        EMOJI.forEach { emoji ->
            edit("甲${emoji}乙", 1 + emoji.length)
            left()
            assertSelection(1)
            right()
            assertSelection(1 + emoji.length)
        }
    }

    @Test fun consecutiveArrowsPredictWithoutWaitingForTheEditorToReport() {
        val value = "a" + EMOJI.joinToString("") + "文"
        val stops = (listOf("a") + EMOJI + "文").runningFold(0) { sum, part -> sum + part.length }
        edit(value)
        stops.reversed().drop(1).forEach { left(); assertSelection(it) }
        left()
        assertSelection(0)
        stops.drop(1).forEach { right(); assertSelection(it) }
        // Overshooting the end must not cost the next left arrow a step.
        right()
        right()
        assertSelection(value.length)
        left()
        assertSelection(value.length - 1)
    }

    @Test fun lateReportsDuringASwipeKeepTheNewestPrediction() {
        edit("😀😀😀")
        left()
        left()
        service.onUpdateSelection(6, 6, 4, 4, -1, -1)
        assertSelection(2)
        left()
        assertSelection(0)
        service.onUpdateSelection(4, 4, 2, 2, -1, -1)
        service.onUpdateSelection(2, 2, 0, 0, -1, -1)
        assertSelection(0)
    }

    @Test fun arrowsCollapseASelectionToItsEdge() {
        edit("甲😀乙", 1, 3)
        left()
        assertSelection(1)
        edit("甲😀乙", 1, 3)
        right()
        assertSelection(3)
    }

    @Test fun flagsStayPairedInALongRun() {
        edit("🇨🇳".repeat(100))
        repeat(3) { left() }
        assertSelection(97 * 4)
        right()
        assertSelection(98 * 4)
    }

    @Test fun selectionSwipesExtendAndShrinkByWholeCharacters() {
        edit("甲$FAMILY😀乙")
        service.applySelectionOffset(-1)
        service.applySelectionOffset(-1)
        assertSelection(1 + FAMILY.length, text.length)
        service.applySelectionOffset(-1)
        assertSelection(1, text.length)
        service.applySelectionOffset(2)
        assertSelection(1 + FAMILY.length + 2, text.length)
        service.applySelectionOffset(-20)
        assertSelection(0, text.length)
        service.applySelectionOffset(0, -2)
        assertSelection(0, 1 + FAMILY.length)
        service.applySelectionOffset(0, 20)
        assertSelection(0, text.length)
    }

    @Test fun selectionStartNeverPassesItsEnd() {
        edit("😀😀", 2)
        service.applySelectionOffset(1)
        assertSelection(2)
        assertEquals(emptyList<Pair<Int, Int>>(), requests)
    }

    @Test fun unreadableTextKeepsMovingByCodeUnits() {
        readable = false
        edit("😀😀")
        left()
        assertSelection(3)
        right()
        assertSelection(4)
        service.applySelectionOffset(-3)
        assertSelection(1, 4)
        service.applySelectionOffset(-9)
        assertSelection(0, 4)
    }

    @Test fun emptyReadAwayFromTheStartCountsAsUnreadable() {
        edit("", 0)
        tracker.resetTo(5)
        left()
        right()
        right()
        assertEquals(listOf(4 to 4, 5 to 5, 6 to 6), requests)
    }

    @Test fun emptyReadAtTheStartDoesNotSwallowRight() {
        edit("abc", 0)
        returnsEmpty = true
        right()
        assertSelection(1)
    }

    @Test fun staleEditorPositionDoesNotShiftTheTextWindowToThePrediction() {
        edit("甲😀乙", 1)
        tracker.predict(3)
        right()
        assertSelection(4)
    }

    @Test fun extendingALargeSelectionDoesNotReadTheWholeSelection() {
        edit("😀" + "文".repeat(200_000), 2, 200_002)
        service.applySelectionOffset(-1)
        assertEquals(0, selectionReads)
        assertSelection(0, text.length)
    }

    @Test fun sensitiveEditorsSkipTextReadsForArrowsAndSwipes() {
        val info = EditorInfo().apply {
            inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_VARIATION_PASSWORD
        }
        StatisticsInputConnectionShadow.editorInfo = info
        ReflectionHelpers.setField(service, "capabilityFlags", CapabilityFlags.fromEditorInfo(info).flags.toLong())
        edit("abc")
        left()
        service.applySelectionOffset(-1)
        assertSelection(1, 2)
        assertEquals(0, reads + selectionReads)
    }

    @Test fun unknownCursorIgnoresSelectionOffsets() {
        edit("😀😀")
        tracker.resetTo(-1)
        service.applySelectionOffset(-1)
        service.applySelectionOffset(1, 2)
        assertEquals(emptyList<Pair<Int, Int>>(), requests)
        assertEquals(-1, tracker.latest.start)
        assertEquals(-1, tracker.latest.end)
    }

    private companion object {
        const val FAMILY = "👨‍👩‍👧‍👦"
        val EMOJI = listOf("😀", "👍🏽", "❤️", "1️⃣", "🇨🇳", "🏳️‍🌈", "👩🏽‍💻", FAMILY, "e\u0301", "𠮷")
    }
}
