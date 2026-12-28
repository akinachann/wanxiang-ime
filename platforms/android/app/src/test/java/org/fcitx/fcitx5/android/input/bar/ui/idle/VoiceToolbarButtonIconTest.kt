/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.bar.ui.idle

import android.view.View
import androidx.core.view.allViews
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.data.theme.IconTheme
import org.fcitx.fcitx5.android.data.theme.IconThemeManager
import org.fcitx.fcitx5.android.data.theme.ThemePreset
import org.fcitx.fcitx5.android.input.action.ButtonAction
import org.fcitx.fcitx5.android.input.bar.ui.ToolButton
import org.fcitx.fcitx5.android.input.config.ConfigurableButton
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config

/**
 * "voice_input" is a Fork-only toolbar button. Upstream removed its [ButtonAction] in v0.1.32,
 * so the generic icon lookup must not degrade it to the "more" placeholder.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [28], application = FcitxApplication::class, shadows = [EditorApplicationShadow::class])
class VoiceToolbarButtonIconTest {
    private val context get() = RuntimeEnvironment.getApplication()

    private fun withIconTheme(icons: Map<String, String>, block: () -> Unit) {
        val previous = IconThemeManager.activeTheme
        try {
            IconThemeManager.activeTheme = IconTheme(name = "voice slot", icons = icons)
            block()
        } finally {
            IconThemeManager.activeTheme = previous
        }
    }

    private fun voiceButton(): ToolButton {
        val ui = ButtonsBarUi(context, ThemePreset.PixelLight, listOf(ConfigurableButton("voice_input")))
        return ui.root.allViews.filterIsInstance<ToolButton>().single { it.tag == "voice_input" }
    }

    @Test
    fun voiceButtonHasNoButtonActionAndFallsBackToMicrophone() = withIconTheme(emptyMap()) {
        assertNull(ButtonAction.fromId("voice_input"))
        val button = voiceButton()
        assertEquals(View.VISIBLE, button.image.visibility)
        assertEquals(View.GONE, button.textView.visibility)
        // Robolectric keys the drawable cache by theme, so compare with a placeholder button that
        // goes through the very same code path (unknown id -> "more" fallback).
        val voiceState = button.image.drawable!!.constantState
        val placeholder = ButtonsBarUi(
            context, ThemePreset.PixelLight, listOf(ConfigurableButton("no_such_button"))
        ).root.allViews.filterIsInstance<ToolButton>().single().image.drawable!!.constantState
        assertNotNull(voiceState)
        assertNotEquals(placeholder, voiceState)
    }

    @Test
    fun legacyVoiceIconThemeSlotIsStillHonoured() = withIconTheme(
        mapOf("system.voice_input" to "麦")
    ) {
        val button = voiceButton()
        assertEquals(View.GONE, button.image.visibility)
        assertEquals(View.VISIBLE, button.textView.visibility)
        assertEquals("麦", button.textView.text.toString())
    }
}
