/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.picker

import android.graphics.Color
import android.widget.TextView
import androidx.activity.ComponentActivity
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.data.prefs.AppPrefs
import org.fcitx.fcitx5.android.data.theme.Theme
import org.fcitx.fcitx5.android.data.theme.ThemePreset
import org.fcitx.fcitx5.android.input.keyboard.KeyActionListener
import org.fcitx.fcitx5.android.input.popup.PopupActionListener
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.fcitx.fcitx5.android.utils.alpha
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [Config.OLDEST_SDK, 35], application = FcitxApplication::class, shadows = [EditorApplicationShadow::class])
class SymbolPanelColorTest {
    @Test fun pickerUsesTheKeyboardPaletteWithoutRevealingTheWallpaper() {
        val theme = ThemePreset.Pulan
        assertEquals(theme.backgroundColor, theme.pickerBackgroundColor(keyBorder = true))
        assertEquals(theme.keyboardColor, theme.pickerBackgroundColor(keyBorder = false))

        for (preset in listOf(ThemePreset.TransparentLight, ThemePreset.TransparentDark)) {
            val custom = preset.deriveCustomNoBackground("test").copy(
                backgroundImage = Theme.Custom.CustomBackground("cropped", "source", cropRect = null)
            )
            assertEquals(preset.backgroundColor, custom.pickerBackgroundColor(keyBorder = false))
            assertEquals(255, Color.alpha(custom.copy(backgroundColor = Color.TRANSPARENT)
                .pickerBackgroundColor(keyBorder = true)))
        }
    }

    @Test fun pickerViewsDoNotOverrideTheSharedSolidBackground() {
        val controller = Robolectric.buildActivity(ComponentActivity::class.java).setup()
        try {
            for ((key, catalog) in listOf(
                PickerWindow.Key.Symbol to SymbolCatalogType.Symbols,
                PickerWindow.Key.Emoji to SymbolCatalogType.Emoji,
                PickerWindow.Key.Kaomoji to SymbolCatalogType.Kaomoji
            )) {
                val layout = PickerLayout(
                    controller.get(), ThemePreset.Pulan, key, catalog, 6, 18f,
                    DefaultPickerPolicy(), KeyActionListener { _, _ -> }, PopupActionListener {},
                    onCommitText = { _, _ -> }, onSwitchExpression = {}
                )
                assertNull("$key outer background", layout.background)
                assertNull("$key grid background", layout.symbolPanel.root.background)
            }
        } finally {
            controller.pause().stop().destroy()
        }
    }

    @Test fun selectedGroupsUseTheirOwnForegroundAcrossStylesAndCatalogs() {
        val controller = Robolectric.buildActivity(ComponentActivity::class.java).setup()
        val preference = AppPrefs.getInstance().symbols.symbolPanelStyle
        val previous = preference.getValue()
        // Accent keys deliberately use white text, independent of the green selected text.
        val theme = ThemePreset.PixelLight.copy(
            genericActiveBackgroundColor = Color.WHITE,
            genericActiveForegroundColor = 0xff08744e.toInt(),
            accentKeyTextColor = Color.WHITE
        )
        try {
            for (style in SymbolPanelStyle.entries) {
                preference.setValue(style)
                for (catalog in SymbolCatalogType.entries) {
                    val panel = SymbolPanelUi(controller.get(), theme, catalog, 6, 18f,
                        DefaultPickerPolicy(), KeyActionListener { _, _ -> }, PopupActionListener { },
                        onCommitText = { _, _ -> })
                    fun color(index: Int) = (categoryButton(panel, index) as TextView).currentTextColor
                    assertEquals("$style / $catalog selected foreground", theme.genericActiveForegroundColor, color(0))
                    assertEquals(theme.keyTextColor.alpha(0.65f), color(1))

                    categoryButton(panel, 1).performClick()
                    assertEquals(theme.keyTextColor.alpha(0.65f), color(0))
                    assertEquals(theme.genericActiveForegroundColor, color(1))
                }
            }
        } finally {
            preference.setValue(previous)
            controller.pause().stop().destroy()
        }
    }
}
