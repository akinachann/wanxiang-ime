/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input

import android.text.InputType
import android.view.MotionEvent
import android.view.inputmethod.EditorInfo
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.data.prefs.AppPrefs
import org.fcitx.fcitx5.android.input.candidates.floating.FloatingCandidatesMode
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [Config.OLDEST_SDK], application = FcitxApplication::class, shadows = [EditorApplicationShadow::class])
class InputDeviceManagerTest {
    private val textEditor = EditorInfo().apply { inputType = InputType.TYPE_CLASS_TEXT }

    @Test fun sameEditorRestartAndReshowKeepThePhysicalCandidateBar() {
        withHorizontalCandidateBar {
            for (mode in FloatingCandidatesMode.entries) {
                val visibilityChanges = mutableListOf<Boolean>()
                val manager = InputDeviceManager({ visibilityChanges += it }, { mode })
                manager.notifyOnStartInput(textEditor, restarting = false)
                assertTrue(manager.evaluateOnStartInputView(textEditor) { true })
                assertFalse(manager.evaluateOnKeyDown(hasCharacter = true))
                assertTrue(manager.isPhysicalCandidateBarMode)

                // Android 16 may report an unknown editor tool type when a key is forwarded.
                manager.evaluateOnUpdateEditorToolType(MotionEvent.TOOL_TYPE_UNKNOWN) { true }
                manager.notifyOnStartInput(textEditor, restarting = true)
                assertFalse(manager.evaluateOnStartInputView(textEditor) { true })

                manager.onFinishInputView()
                assertFalse(manager.evaluateOnStartInputView(textEditor) { true })
                assertTrue(manager.isPhysicalCandidateBarMode)
                assertEquals(listOf(false), visibilityChanges)

                manager.evaluateOnUpdateEditorToolType(MotionEvent.TOOL_TYPE_FINGER) { true }
                assertTrue(manager.isVirtualKeyboard)
            }
        }
    }

    @Test fun firstHardwareCharacterCanShowOnlyTheBarAndANewEditorUsesItsOwnMode() {
        withHorizontalCandidateBar {
            val manager = InputDeviceManager({}, { FloatingCandidatesMode.InputDevice })
            manager.notifyOnStartInput(textEditor, restarting = false)
            assertTrue(manager.evaluateOnKeyDown(hasCharacter = true))
            assertFalse(manager.evaluateOnStartInputView(textEditor) { true })
            assertTrue(manager.isPhysicalCandidateBarMode)

            manager.onFinishInputView()
            manager.notifyOnStartInput(textEditor, restarting = false)
            assertTrue(manager.evaluateOnStartInputView(textEditor) { true })
            assertFalse(manager.isPhysicalCandidateBarMode)
        }
    }

    @Test fun touchBeforeTheViewStartsCanOpenTheSoftwareKeyboard() {
        withHorizontalCandidateBar {
            val manager = InputDeviceManager({}, { FloatingCandidatesMode.InputDevice })
            manager.notifyOnStartInput(textEditor, restarting = false)
            assertTrue(manager.evaluateOnKeyDown(hasCharacter = true))
            manager.evaluateOnUpdateEditorToolType(MotionEvent.TOOL_TYPE_FINGER) { false }
            assertTrue(manager.evaluateOnStartInputView(textEditor) { false })
        }
    }

    private inline fun withHorizontalCandidateBar(block: () -> Unit) {
        val preference = AppPrefs.getInstance().candidates.physicalKeyboardHorizontalCandidateBar
        val oldValue = preference.getValue()
        preference.setValue(true)
        try {
            block()
        } finally {
            preference.setValue(oldValue)
        }
    }
}
