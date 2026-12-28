/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.keyboard

import android.os.Looper
import android.os.SystemClock
import android.view.MotionEvent
import android.view.View
import androidx.activity.ComponentActivity
import androidx.core.view.allViews
import androidx.lifecycle.setViewTreeLifecycleOwner
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.data.prefs.AppPrefs
import org.fcitx.fcitx5.android.data.prefs.SplitKeyboardStateManager
import org.fcitx.fcitx5.android.data.theme.ThemePreset
import org.fcitx.fcitx5.android.input.EditorSessionTracker
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.junit.Assert.assertEquals
import org.junit.Assert.assertSame
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import java.time.Duration

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [Config.OLDEST_SDK], application = FcitxApplication::class, shadows = [EditorApplicationShadow::class])
class CustomGestureViewHoldTest {
    @Test fun aShortTapClicksWhileA331msHoldOpensCandidateActionsBeforeRelease() {
        val delay = AppPrefs.getInstance().keyboard.longPressDelay
        val previous = delay.getValue()
        delay.setValue(300)
        try {
            for (holdMs in listOf(20L, 331L)) {
                val controller = Robolectric.buildActivity(ComponentActivity::class.java).setup()
                var clicks = 0
                var longClicks = 0
                try {
                    val view = CustomGestureView(controller.get()).apply {
                        holdSwipeEnabled = true
                        longPressFeedbackEnabled = false
                        setOnClickListener { clicks++ }
                        setOnLongClickListener { longClicks++; true }
                    }
                    controller.get().setContentView(view)
                    view.setViewTreeLifecycleOwner(controller.get())
                    view.layout(0, 0, 100, 100)
                    val down = SystemClock.uptimeMillis()
                    fun touch(action: Int) {
                        val event = MotionEvent.obtain(down, SystemClock.uptimeMillis(), action, 20f, 20f, 0)
                        try { view.onTouchEvent(event) } finally { event.recycle() }
                    }
                    touch(MotionEvent.ACTION_DOWN)
                    shadowOf(Looper.getMainLooper()).idleFor(Duration.ofMillis(holdMs))
                    assertEquals("hold=$holdMs before release", if (holdMs < 300) 0 else 1, longClicks)
                    touch(MotionEvent.ACTION_UP)
                    assertEquals("hold=$holdMs", if (holdMs < 300) 1 else 0, clicks)
                    assertEquals("hold=$holdMs", if (holdMs < 300) 0 else 1, longClicks)
                } finally { controller.pause().stop().destroy() }
            }
        } finally { delay.setValue(previous) }
    }

    @Test fun aSpaceHoldEndsWithItsOwnPointerEvenWhenAnotherFingerTouchesTheKey() {
        val controller = Robolectric.buildActivity(ComponentActivity::class.java).setup()
        try {
            for (releaseFirstFingerFirst in listOf(false, true)) {
                val press = Any()
                val ended = mutableListOf<Pair<Any, Boolean>>()
                var clicks = 0
                var longClicks = 0
                val view = CustomGestureView(controller.get()).apply {
                    onTrackedPressStart = { press }
                    onTrackedPressEnd = { owner, cancelled -> ended.add(owner to cancelled) }
                    longPressFeedbackEnabled = false
                    setOnClickListener { clicks++ }
                    setOnLongClickListener { longClicks++; true }
                }
                controller.get().setContentView(view)
                view.setViewTreeLifecycleOwner(controller.get())
                view.layout(0, 0, 100, 100)
                val down = SystemClock.uptimeMillis()
                fun touch(action: Int, vararg ids: Int) {
                    val pointers = ids.map { id ->
                        MotionEvent.PointerProperties().apply { this.id = id }
                    }.toTypedArray()
                    val coords = ids.map { MotionEvent.PointerCoords().apply { x = 20f; y = 20f } }.toTypedArray()
                    val event = MotionEvent.obtain(down, SystemClock.uptimeMillis(), action, ids.size,
                        pointers, coords, 0, 0, 1f, 1f, 0, 0, 0, 0)
                    try { view.onTouchEvent(event) } finally { event.recycle() }
                }
                touch(MotionEvent.ACTION_DOWN, 2)
                val delay = CustomGestureView.longPressDelay.toLong()
                val main = shadowOf(Looper.getMainLooper())
                main.idleFor(Duration.ofMillis(delay - 1))
                assertEquals(0, longClicks)
                main.idleFor(Duration.ofMillis(1))
                assertEquals(1, longClicks)
                assertEquals(0, ended.size)
                touch(MotionEvent.ACTION_POINTER_DOWN or (1 shl MotionEvent.ACTION_POINTER_INDEX_SHIFT), 2, 4)
                val index = if (releaseFirstFingerFirst) 0 else 1
                touch(MotionEvent.ACTION_POINTER_UP or (index shl MotionEvent.ACTION_POINTER_INDEX_SHIFT), 2, 4)
                assertEquals(if (releaseFirstFingerFirst) 1 else 0, ended.size)
                touch(MotionEvent.ACTION_UP, if (releaseFirstFingerFirst) 4 else 2)
                assertEquals(listOf(press to false), ended)
                assertEquals(0, clicks)

                touch(MotionEvent.ACTION_DOWN, 2)
                main.idleFor(Duration.ofMillis(delay))
                view.cancelGestures()
                touch(MotionEvent.ACTION_UP, 2)
                assertEquals(listOf(press to false, press to true), ended)
                assertEquals(0, clicks)
            }
        } finally {
            controller.pause().stop().destroy()
        }
    }

    @Test fun keyboardSpaceKeysDispatchVoiceWithTheSamePressOnRelease() {
        val controller = Robolectric.buildActivity(ComponentActivity::class.java).setup()
        try {
            val activity = controller.get()
            SplitKeyboardStateManager.init(activity)
            val editor = EditorSessionTracker().apply {
                start(EditorSessionTracker.Editor("test", 1, 1, 0), restarting = false)
            }
            val actions = mutableListOf<KeyAction>()
            val keyboard = object : BaseKeyboard(activity, ThemePreset.PixelLight,
                { listOf(listOf(SpaceKey(percentWidth = 0.6f), MiniSpaceKey(percentWidth = 0.4f))) }) {
                override fun currentLayoutSignature() = "voice-space"
            }
            keyboard.captureSpaceEditor = editor::capture
            keyboard.keyActionListener = KeyActionListener { action, _ -> actions.add(action) }
            activity.setContentView(keyboard)
            keyboard.setViewTreeLifecycleOwner(activity)
            keyboard.measure(View.MeasureSpec.makeMeasureSpec(400, View.MeasureSpec.EXACTLY),
                View.MeasureSpec.makeMeasureSpec(60, View.MeasureSpec.EXACTLY))
            keyboard.layout(0, 0, 400, 60)

            for (id in listOf(R.id.button_space, R.id.button_mini_space)) {
                val key = keyboard.allViews.filterIsInstance<KeyView>().single { it.def.viewId == id }
                val down = SystemClock.uptimeMillis()
                fun touch(action: Int) {
                    val event = MotionEvent.obtain(down, SystemClock.uptimeMillis(), action,
                        key.width / 2f, key.height / 2f, 0)
                    try { key.onTouchEvent(event) } finally { event.recycle() }
                }
                actions.clear()
                touch(MotionEvent.ACTION_DOWN)
                val main = shadowOf(Looper.getMainLooper())
                main.idleFor(Duration.ofMillis(CustomGestureView.longPressDelay.toLong() + 1))
                val start = actions.single() as KeyAction.VoiceInputHoldStart
                touch(MotionEvent.ACTION_UP)
                assertEquals(2, actions.size)
                val end = actions.last() as KeyAction.VoiceInputHoldEnd
                assertSame(start.press, end.press)
                assertEquals(false, end.cancelled)
            }
        } finally {
            controller.pause().stop().destroy()
        }
    }
}
