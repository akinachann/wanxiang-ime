/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.wm

import android.view.View
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.junit.Assert.assertSame
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.util.ReflectionHelpers

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [Config.OLDEST_SDK], application = FcitxApplication::class, shadows = [EditorApplicationShadow::class])
class InputWindowManagerTest {
    private class MountedWindow : InputWindow.SimpleInputWindow<MountedWindow>(MountedWindow::class) {
        override fun onCreateView(): View = error("The current view already exists")
        override fun onAttached(): Unit = error("The current view is already attached")
        override fun onDetached(): Unit = error("The current view should stay attached")
    }

    @Test fun attachingTheCurrentWindowLeavesItMounted() {
        val manager = InputWindowManager()
        val window = MountedWindow()
        ReflectionHelpers.setField(manager, "currentWindow", window)
        manager.onWindowChanged = { error("The current window has not changed") }

        manager.attachWindow(window)

        assertSame(window, manager.currentWindowOrNull())
    }
}
