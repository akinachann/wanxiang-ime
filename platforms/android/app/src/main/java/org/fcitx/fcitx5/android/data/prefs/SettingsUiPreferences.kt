/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 * SPDX-FileCopyrightText: Copyright 2026 Fcitx5 for Android Contributors
 */
package org.fcitx.fcitx5.android.data.prefs

import android.content.Context
import android.content.res.Configuration
import android.os.Build
import androidx.appcompat.view.ContextThemeWrapper
import androidx.core.content.edit
import androidx.preference.PreferenceManager
import com.google.android.material.color.DynamicColors
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.data.theme.SettingsKeyboardColors

/** Preferences for the app's settings shell, kept independent from keyboard ThemeManager data. */
object SettingsUiPreferences {
    const val MODE_SYSTEM = "system"
    const val MODE_LIGHT = "light"
    const val MODE_DARK = "dark"

    const val COLOR_SOURCE_KEYBOARD = "keyboard"
    const val COLOR_SOURCE_SYSTEM = "system"
    const val COLOR_SOURCE_MANUAL = "manual"

    const val PALETTE_COMPAT = "compat"
    const val PALETTE_SYSTEM = "system"
    const val PALETTE_SEA_SALT = "sea_salt"
    const val PALETTE_PINE = "pine"
    const val PALETTE_MORANDI = "morandi"
    const val PALETTE_BERRY = "berry"
    const val PALETTE_AMBER = "amber"
    const val PALETTE_WISTERIA = "wisteria"
    const val PALETTE_GRAPHITE = "graphite"

    private const val DEFAULT_RECIPE = "neutral2025"

    const val CONTRAST_STANDARD = "standard"
    const val CONTRAST_MEDIUM = "medium"
    const val CONTRAST_HIGH = "high"

    private const val KEY_INITIALIZED = "settings_ui_initialized"
    private const val KEY_MODE = "settings_ui_mode"
    private const val KEY_PALETTE = "settings_ui_palette"
    private const val KEY_RECIPE = "settings_ui_recipe"
    private const val KEY_CONTRAST = "settings_ui_contrast"
    const val KEY_PURE_BLACK = "settings_ui_pure_black"
    const val KEY_FOLLOW_KEYBOARD = "settings_ui_follow_keyboard_theme"
    private const val KEY_MANUAL_PALETTE = "settings_ui_manual_palette"

    private val manualPalettes = setOf(PALETTE_COMPAT, PALETTE_SEA_SALT, PALETTE_PINE,
        PALETTE_BERRY, PALETTE_AMBER, PALETTE_WISTERIA, PALETTE_GRAPHITE, PALETTE_MORANDI)

    data class Selection(
        val mode: String = MODE_SYSTEM,
        val palette: String = PALETTE_PINE,
        val contrast: String = CONTRAST_STANDARD,
        val pureBlack: Boolean = false,
        val manualPalette: String = PALETTE_PINE,
        val followKeyboardTheme: Boolean = false
    )

    /**
     * Existing installations retain their saved colors. New installations use the neutral
     * pine palette, while system dynamic colors remain available as an explicit choice.
     */
    fun initialize(context: Context, hadInitializedSettings: Boolean) {
        val prefs = PreferenceManager.getDefaultSharedPreferences(context)
        if (prefs.getBoolean(KEY_INITIALIZED, false)) return
        prefs.edit {
            putString(KEY_MODE, MODE_SYSTEM)
            putString(
                KEY_PALETTE,
                if (hadInitializedSettings) PALETTE_COMPAT else PALETTE_PINE
            )
            putBoolean(KEY_INITIALIZED, true)
        }
    }

    fun read(context: Context): Selection {
        val prefs = PreferenceManager.getDefaultSharedPreferences(context)
        val palette = prefs.getString(KEY_PALETTE, PALETTE_PINE) ?: PALETTE_PINE
        return normalize(Selection(
            mode = prefs.getString(KEY_MODE, MODE_SYSTEM) ?: MODE_SYSTEM,
            palette = palette,
            pureBlack = prefs.getBoolean(KEY_PURE_BLACK, false),
            followKeyboardTheme = prefs.getBoolean(KEY_FOLLOW_KEYBOARD, false),
            manualPalette = prefs.getString(KEY_MANUAL_PALETTE,
                palette.takeIf { it in manualPalettes } ?: PALETTE_COMPAT) ?: PALETTE_COMPAT
        )).let {
            if (it.palette == PALETTE_SYSTEM && !systemDynamicColorsAvailable()) {
                it.copy(palette = it.manualPalette)
            } else it
        }
    }

    private fun normalize(selection: Selection): Selection = selection.copy(
        mode = selection.mode.takeIf { it in setOf(MODE_SYSTEM, MODE_LIGHT, MODE_DARK) } ?: MODE_SYSTEM,
        palette = if (selection.followKeyboardTheme && selection.palette == PALETTE_SYSTEM) {
            selection.manualPalette.takeIf { it in manualPalettes } ?: PALETTE_COMPAT
        } else selection.palette.takeIf { it == PALETTE_SYSTEM || it in manualPalettes }
            ?: PALETTE_COMPAT,
        manualPalette = selection.palette.takeIf { it in manualPalettes }
            ?: selection.manualPalette.takeIf { it in manualPalettes } ?: PALETTE_COMPAT,
        contrast = selection.contrast.takeIf {
            it in setOf(CONTRAST_STANDARD, CONTRAST_MEDIUM, CONTRAST_HIGH)
        } ?: CONTRAST_STANDARD
    )

    fun save(context: Context, selection: Selection) {
        val value = normalize(selection)
        PreferenceManager.getDefaultSharedPreferences(context).edit {
            putString(KEY_MODE, value.mode)
            putString(KEY_PALETTE, value.palette)
            // Removed user-facing tuning options; do not persist old overrides.
            remove(KEY_RECIPE)
            remove(KEY_CONTRAST)
            putBoolean(KEY_PURE_BLACK, value.pureBlack)
            putBoolean(KEY_FOLLOW_KEYBOARD, value.followKeyboardTheme)
            putString(KEY_MANUAL_PALETTE, value.manualPalette)
        }
    }

    fun systemDynamicColorsAvailable(): Boolean =
        Build.VERSION.SDK_INT >= Build.VERSION_CODES.S && DynamicColors.isDynamicColorAvailable()

    fun defaultSelection() = Selection()

    fun colorSource(selection: Selection): String = when {
        usesKeyboardColors(selection) -> COLOR_SOURCE_KEYBOARD
        selection.palette == PALETTE_SYSTEM && systemDynamicColorsAvailable() -> COLOR_SOURCE_SYSTEM
        else -> COLOR_SOURCE_MANUAL
    }

    fun isColorSourceAvailable(source: String): Boolean = when (source) {
        COLOR_SOURCE_SYSTEM -> systemDynamicColorsAvailable()
        COLOR_SOURCE_KEYBOARD, COLOR_SOURCE_MANUAL -> true
        else -> false
    }

    /** Change sources atomically while remembering the last manual palette. */
    fun withColorSource(selection: Selection, source: String): Selection {
        val value = normalize(selection)
        return when (source) {
            COLOR_SOURCE_KEYBOARD -> value.copy(palette = value.manualPalette, followKeyboardTheme = true)
            COLOR_SOURCE_SYSTEM -> value.copy(palette = PALETTE_SYSTEM, followKeyboardTheme = false)
            COLOR_SOURCE_MANUAL -> value.copy(palette = value.manualPalette, followKeyboardTheme = false)
            else -> value
        }
    }

    fun usesSystemDynamicColors(context: Context, selection: Selection = read(context)): Boolean =
        !usesKeyboardColors(selection) && selection.palette == PALETTE_SYSTEM && systemDynamicColorsAvailable()

    fun usesKeyboardColors(selection: Selection): Boolean =
        selection.followKeyboardTheme

    fun applySurfaceOptions(context: Context, selection: Selection = read(context)) {
        if (selection.pureBlack && isDark(context, selection)) {
            context.theme.applyStyle(R.style.ThemeOverlay_FcitxSettings_Amoled, true)
        }
    }

    fun isDark(context: Context, selection: Selection = read(context)): Boolean = when (selection.mode) {
        MODE_DARK -> true
        MODE_LIGHT -> false
        else -> context.applicationContext.resources.configuration.uiMode and Configuration.UI_MODE_NIGHT_MASK ==
            Configuration.UI_MODE_NIGHT_YES
    }

    fun themeResource(context: Context, selection: Selection = read(context)): Int {
        if (usesKeyboardColors(selection) || usesSystemDynamicColors(context, selection)) {
            return when (selection.mode) {
                MODE_LIGHT -> R.style.Theme_FcitxSettings_System_Light
                MODE_DARK -> R.style.Theme_FcitxSettings_System_Dark
                else -> R.style.Theme_FcitxSettings_System
            }
        }

        val family = if (selection.palette == PALETTE_SYSTEM) PALETTE_COMPAT else selection.palette
        val recipe = when (family) {
            PALETTE_COMPAT -> "compat"
            PALETTE_MORANDI -> "brand"
            else -> DEFAULT_RECIPE
        }
        val dark = if (selection.mode == MODE_SYSTEM) isDark(context, selection)
        else selection.mode == MODE_DARK
        val mode = if (dark) "dark" else "light"
        val styleName = "Theme.FcitxSettings.$family.$recipe.${selection.contrast}.$mode"
        return context.resources.getIdentifier(styleName, "style", context.packageName)
            .takeIf { it != 0 } ?: if (dark) {
                R.style.Theme_FcitxSettings_compat_compat_standard_dark
            } else R.style.Theme_FcitxSettings_compat_compat_standard_light
    }

    /** Theme previews and dialogs without losing their host's window services. */
    fun themedContext(context: Context, selection: Selection): Context {
        val configuration = Configuration(context.resources.configuration).apply {
            uiMode = (uiMode and Configuration.UI_MODE_NIGHT_MASK.inv()) or
                if (isDark(context, selection)) Configuration.UI_MODE_NIGHT_YES else Configuration.UI_MODE_NIGHT_NO
        }
        // createConfigurationContext() drops the Activity's WindowManager/default token.
        // Override resources on the wrapper while retaining the original host as its base.
        val themed = ContextThemeWrapper(context, themeResource(context, selection)).apply {
            applyOverrideConfiguration(configuration)
        }
        return (when {
            usesKeyboardColors(selection) -> SettingsKeyboardColors.wrapContext(
                themed, requireNotNull(SettingsKeyboardColors.current(context, selection)))
            usesSystemDynamicColors(context, selection) -> DynamicColors.wrapContextIfAvailable(themed)
            else -> themed
        }).also { applySurfaceOptions(it, selection) }
    }
}
