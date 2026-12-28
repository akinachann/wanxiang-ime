/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.ui.main.settings.theme

import android.os.Bundle
import android.view.LayoutInflater
import android.view.View
import android.widget.FrameLayout
import androidx.preference.ListPreference
import androidx.preference.Preference
import androidx.preference.PreferenceViewHolder
import androidx.preference.PreferenceManager
import com.google.android.material.chip.Chip
import com.google.android.material.chip.ChipGroup
import androidx.preference.SwitchPreferenceCompat
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.data.prefs.SettingsUiPreferences
import org.fcitx.fcitx5.android.ui.common.SettingsUiActivity
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.Shadows.shadowOf
import org.robolectric.android.controller.ActivityController
import org.robolectric.annotation.Config
import androidx.appcompat.app.AlertDialog as AppCompatAlertDialog
import org.robolectric.shadows.ShadowDialog

/**
 * The page keeps no draft: touching a row writes the preference immediately, and the one
 * irreversible action (restore defaults) is the only row that asks first.
 *
 * The activity is rebuilt after a change so the new theme becomes visible. A themed page cannot be
 * patched in place, which is why these tests assert on the stored preference instead of on pixels:
 * the rebuild itself is exercised by the device regression.
 */
@RunWith(RobolectricTestRunner::class)
@Config(
    sdk = [Config.OLDEST_SDK], qualifiers = "zh-rCN-w360dp-h640dp-mdpi", application = FcitxApplication::class,
    shadows = [EditorApplicationShadow::class]
)
class SettingsUiAppearanceImmediateTest {
    private class HostActivity : SettingsUiActivity() {
        override fun onCreate(savedInstanceState: Bundle?) {
            super.onCreate(savedInstanceState)
            setContentView(FrameLayout(this).apply { id = CONTAINER_ID })
        }

        companion object {
            const val CONTAINER_ID = 0x7f0f0777
        }
    }

    private lateinit var controller: ActivityController<HostActivity>
    private lateinit var fragment: SettingsUiAppearanceFragment
    private lateinit var original: SettingsUiPreferences.Selection

    private val context get() = RuntimeEnvironment.getApplication()

    @Before fun setup() {
        original = SettingsUiPreferences.read(context)
        controller = Robolectric.buildActivity(HostActivity::class.java).setup()
        attachFreshFragment()
    }

    /** A page instance reads the store once, so a test that seeds a baseline needs a fresh page. */
    private fun attachFreshFragment() {
        fragment = SettingsUiAppearanceFragment()
        controller.get().supportFragmentManager.beginTransaction()
            .replace(HostActivity.CONTAINER_ID, fragment)
            .commitNow()
        idle()
    }

    @After fun tearDown() {
        SettingsUiPreferences.save(context, original)
        runCatching { controller.pause().stop().destroy() }
    }

    private fun idle() = shadowOf(android.os.Looper.getMainLooper()).idle()

    private fun stored() = SettingsUiPreferences.read(context)

    private fun flippedMode() = if (original.mode == SettingsUiPreferences.MODE_DARK) {
        SettingsUiPreferences.MODE_LIGHT
    } else {
        SettingsUiPreferences.MODE_DARK
    }

    private inline fun <reified T : Preference> find(key: String): T {
        val preference = fragment.preferenceScreen.findPreference<T>(key)
        assertNotNull("missing preference $key", preference)
        return preference!!
    }

    /** The restore-default row carries no key on purpose; there is exactly one destructive row. */
    private fun restoreDefaultRow(): Preference {
        val screen = fragment.preferenceScreen
        val title = context.getString(R.string.settings_ui_restore_default)
        for (index in 0 until screen.preferenceCount) {
            val preference = screen.getPreference(index)
            if (preference.title?.toString() == title) return preference
        }
        throw AssertionError("restore default row is missing")
    }

    @Test fun modeChangeIsStoredWithoutConfirmation() {
        val target = flippedMode()
        assertTrue(find<ListPreference>("settings_ui_mode").callChangeListener(target))
        idle()
        assertEquals(target, stored().mode)
    }

    @Test fun pureBlackToggleIsStoredWithoutConfirmation() {
        assertFalse("fixture needs the toggle to be usable", original.mode == SettingsUiPreferences.MODE_LIGHT)
        assertTrue(find<SwitchPreferenceCompat>(SettingsUiPreferences.KEY_PURE_BLACK)
            .callChangeListener(!original.pureBlack))
        idle()
        assertEquals(!original.pureBlack, stored().pureBlack)
    }

    @Test fun removedTuningOptionsNoLongerOverrideThePalette() {
        SettingsUiPreferences.save(context, SettingsUiPreferences.defaultSelection())
        val prefs = PreferenceManager.getDefaultSharedPreferences(context)
        prefs.edit().putString("settings_ui_recipe", "vibrant2025")
            .putString("settings_ui_contrast", "high").commit()
        attachFreshFragment()
        assertNull(fragment.preferenceScreen.findPreference<Preference>("settings_ui_recipe"))
        assertNull(fragment.preferenceScreen.findPreference<Preference>("settings_ui_contrast"))
        assertEquals(SettingsUiPreferences.CONTRAST_STANDARD, stored().contrast)
        val theme = SettingsUiPreferences.themeResource(context, stored().copy(mode = SettingsUiPreferences.MODE_LIGHT))
        assertEquals("Theme.FcitxSettings.pine.neutral2025.standard.light",
            context.resources.getResourceEntryName(theme))
        SettingsUiPreferences.save(context, stored())
        assertFalse(prefs.contains("settings_ui_recipe"))
        assertFalse(prefs.contains("settings_ui_contrast"))
    }

    @Test fun compactPalettePillsKeepMorandiLastAndFourShortLabelsOnFirstRow() {
        SettingsUiPreferences.save(context, SettingsUiPreferences.defaultSelection())
        attachFreshFragment()
        val preference = find<Preference>("settings_ui_palette")
        // Bind in the actual Chinese settings theme.
        val row = LayoutInflater.from(fragment.requireContext()).inflate(preference.layoutResource, null)
        preference.onBindViewHolder(PreferenceViewHolder.createInstanceForTests(row))
        val chips = row.findViewById<ChipGroup>(R.id.settings_ui_palette_chips)
        assertEquals(8, chips.childCount)
        assertEquals(SettingsUiPreferences.PALETTE_MORANDI, chips.getChildAt(7).tag)
        val width = (328 * fragment.resources.displayMetrics.density).toInt()
        chips.measure(View.MeasureSpec.makeMeasureSpec(width, View.MeasureSpec.EXACTLY),
            View.MeasureSpec.makeMeasureSpec(0, View.MeasureSpec.UNSPECIFIED))
        chips.layout(0, 0, width, chips.measuredHeight)
        assertEquals(chips.getChildAt(0).top, chips.getChildAt(3).top)
        assertTrue(chips.getChildAt(4).top > chips.getChildAt(0).top)
        assertEquals(chips.getChildAt(4).top, chips.getChildAt(7).top)
        assertTrue((chips.getChildAt(7) as Chip).isEnabled)
    }

    @Test fun restoreDefaultOnlyReadsUntilConfirmed() {
        // A non-default baseline, written directly so no rebuild is scheduled while the dialog is up.
        val baseline = SettingsUiPreferences.defaultSelection().copy(mode = flippedMode(), pureBlack = false)
        SettingsUiPreferences.save(context, baseline)
        attachFreshFragment()
        assertEquals(baseline, stored())
        restoreDefaultRow().performClick()
        idle()
        // Opening the confirmation must leave everything exactly as the user left it.
        assertEquals(baseline, stored())
        val dialog = ShadowDialog.getLatestDialog() as? AppCompatAlertDialog
        assertNotNull("restore default must ask first", dialog)
        dialog!!.getButton(android.content.DialogInterface.BUTTON_NEGATIVE).performClick()
        idle()
        assertEquals(baseline, stored())
    }

    @Test fun confirmingRestoreDefaultWritesTheDefaults() {
        SettingsUiPreferences.save(context, SettingsUiPreferences.defaultSelection()
            .copy(mode = flippedMode(), pureBlack = false))
        attachFreshFragment()
        restoreDefaultRow().performClick()
        idle()
        (ShadowDialog.getLatestDialog() as AppCompatAlertDialog)
            .getButton(android.content.DialogInterface.BUTTON_POSITIVE).performClick()
        idle()
        assertEquals(SettingsUiPreferences.defaultSelection(), stored())
    }
    @Test fun colorSourcesAreMutuallyExclusiveAndRememberManualPalette() {
        val initial = SettingsUiPreferences.defaultSelection().copy(palette = SettingsUiPreferences.PALETTE_MORANDI)
        val keyboard = SettingsUiPreferences.withColorSource(initial, SettingsUiPreferences.COLOR_SOURCE_KEYBOARD)
        assertTrue(keyboard.followKeyboardTheme)
        assertEquals(SettingsUiPreferences.PALETTE_MORANDI, keyboard.palette)
        val system = SettingsUiPreferences.withColorSource(keyboard, SettingsUiPreferences.COLOR_SOURCE_SYSTEM)
        assertFalse(system.followKeyboardTheme)
        assertEquals(SettingsUiPreferences.PALETTE_SYSTEM, system.palette)
        assertEquals(SettingsUiPreferences.PALETTE_MORANDI, system.manualPalette)
        val manual = SettingsUiPreferences.withColorSource(system, SettingsUiPreferences.COLOR_SOURCE_MANUAL)
        assertFalse(manual.followKeyboardTheme)
        assertEquals(SettingsUiPreferences.PALETTE_MORANDI, manual.palette)
        val back = SettingsUiPreferences.withColorSource(system, SettingsUiPreferences.COLOR_SOURCE_KEYBOARD)
        assertTrue(back.followKeyboardTheme)
        assertEquals(SettingsUiPreferences.PALETTE_MORANDI, back.palette)
    }

    @Test fun android11CanFollowTheKeyboardButNotSystemDynamicColors() {
        SettingsUiPreferences.save(context, SettingsUiPreferences.defaultSelection())
        attachFreshFragment()
        val source = find<Preference>("settings_ui_color_source")
        assertTrue(source.isVisible)
        assertTrue(source.callChangeListener(SettingsUiPreferences.COLOR_SOURCE_KEYBOARD))
        assertTrue(stored().followKeyboardTheme)
        assertFalse(source.callChangeListener(SettingsUiPreferences.COLOR_SOURCE_SYSTEM))
        assertTrue(source.callChangeListener(SettingsUiPreferences.COLOR_SOURCE_MANUAL))
        assertTrue(find<Preference>("settings_ui_palette").isVisible)
        assertTrue(find<Preference>("settings_ui_palette").isEnabled)
    }

    @Test fun morandiPalettePersistsWithItsAuthoredTheme() {
        val selection = original.copy(
            palette = SettingsUiPreferences.PALETTE_MORANDI,
            followKeyboardTheme = false,
            pureBlack = false
        )
        SettingsUiPreferences.save(context, selection)
        assertEquals(SettingsUiPreferences.PALETTE_MORANDI, stored().palette)
        assertEquals(SettingsUiPreferences.PALETTE_MORANDI, stored().manualPalette)
        attachFreshFragment()
        assertNull(fragment.preferenceScreen.findPreference<Preference>("settings_ui_recipe"))
        for (mode in listOf(SettingsUiPreferences.MODE_LIGHT, SettingsUiPreferences.MODE_DARK)) {
            for (contrast in listOf(SettingsUiPreferences.CONTRAST_STANDARD,
                SettingsUiPreferences.CONTRAST_MEDIUM, SettingsUiPreferences.CONTRAST_HIGH)) {
                val target = selection.copy(mode = mode, contrast = contrast)
                val theme = SettingsUiPreferences.themeResource(context, target)
                val expected = "Theme.FcitxSettings.morandi.brand.$contrast.$mode"
                assertEquals(expected, context.resources.getResourceEntryName(theme))
            }
        }
    }
}
