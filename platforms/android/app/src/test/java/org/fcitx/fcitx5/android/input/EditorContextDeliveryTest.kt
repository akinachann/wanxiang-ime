/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input

import android.os.Looper
import android.text.InputType
import android.view.View
import android.view.inputmethod.BaseInputConnection
import android.view.inputmethod.EditorInfo
import java.util.concurrent.TimeUnit
import kotlinx.coroutines.Dispatchers
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.core.InputEditorContext
import org.fcitx.fcitx5.android.input.cursor.CursorTracker
import org.fcitx.fcitx5.android.testing.FcitxDaemonTestDelegate
import org.fcitx.fcitx5.android.testing.FcitxDaemonTestShadow
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import org.robolectric.util.ReflectionHelpers

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [Config.OLDEST_SDK], application = FcitxApplication::class,
    shadows = [EditorApplicationShadow::class, StatisticsInputConnectionShadow::class, FcitxDaemonTestShadow::class])
class EditorContextDeliveryTest {
    private lateinit var service: FcitxInputMethodService
    private var generation = 1L
    private var caret = 0
    private var reads = 0

    @Before fun openEditor() {
        FcitxDaemonTestShadow.install(object : FcitxDaemonTestDelegate {
            override fun getCurrentInputSession() = generation
        })
        service = Robolectric.buildService(FcitxInputMethodService::class.java).get()
        // Keep only the frame boundary asynchronous, without sleeping for an IO worker.
        ReflectionHelpers.setField(service, "editorContextReader", Dispatchers.Unconfined)
        service.editorSession.start(EditorSessionTracker.Editor("editor", 1, InputType.TYPE_CLASS_TEXT, 0), false)
        StatisticsInputConnectionShadow.editorInfo = EditorInfo().apply { inputType = InputType.TYPE_CLASS_TEXT }
        StatisticsInputConnectionShadow.connection =
            object : BaseInputConnection(View(RuntimeEnvironment.getApplication()), false) {
                override fun getTextBeforeCursor(length: Int, flags: Int): CharSequence {
                    reads++
                    return "hello".take(caret)
                }

                override fun getTextAfterCursor(length: Int, flags: Int): CharSequence = "hello".drop(caret)
            }
    }

    @After fun closeEditor() {
        service.editorSession.end()
        StatisticsInputConnectionShadow.connection = null
        StatisticsInputConnectionShadow.editorInfo = null
        FcitxDaemonTestShadow.reset()
    }

    private fun moveTo(position: Int) {
        val old = caret
        caret = position
        // Mirror a keyboard arrow followed by the host confirming its selection.
        ReflectionHelpers.getField<CursorTracker>(service, "selection").predict(caret)
        service.onUpdateSelection(old, old, caret, caret, -1, -1)
    }

    @Test fun readsTheFinalCaretBeforeAnyKeyArrives() {
        moveTo(2)
        moveTo(5)
        assertEquals(0, reads)
        shadowOf(Looper.getMainLooper()).idleFor(50, TimeUnit.MILLISECONDS)
        val context = ReflectionHelpers.getField<InputEditorContext?>(service, "editorContext")
        assertEquals(1, reads)
        assertEquals("hello", context?.before)
        assertEquals("", context?.after)
        assertEquals(InputEditorContext.Selection.Caret, context?.selection)
    }

    @Test fun doesNotReadAcrossInputSessions() {
        moveTo(5)
        generation++
        shadowOf(Looper.getMainLooper()).idleFor(50, TimeUnit.MILLISECONDS)
        assertEquals(0, reads)
        assertNull(ReflectionHelpers.getField<InputEditorContext?>(service, "editorContext"))
    }
}
