/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 * SPDX-FileCopyrightText: Copyright 2026 Fcitx5 for Android Contributors
 */

package org.fcitx.fcitx5.android.ui.main.settings.behavior

import androidx.preference.ListPreference
import androidx.preference.Preference
import androidx.preference.PreferenceScreen
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.data.prefs.AppPrefs
import org.fcitx.fcitx5.android.data.prefs.ManagedPreferenceFragment
import org.fcitx.fcitx5.android.input.config.UserConfigFiles
import org.fcitx.fcitx5.android.input.picker.SymbolCatalogType
import org.fcitx.fcitx5.android.input.picker.SymbolCatalogs
import org.fcitx.fcitx5.android.ui.main.settings.SettingsRoute
import org.fcitx.fcitx5.android.utils.navigateWithAnim
import org.fcitx.fcitx5.android.utils.setSettingsIcon

class SymbolSettingsFragment : ManagedPreferenceFragment(AppPrefs.getInstance().symbols) {

    private val catalogPreferences = linkedMapOf<SymbolCatalogType, Preference>()

    override fun onPreferenceUiCreated(screen: PreferenceScreen) {
        val prefs = AppPrefs.getInstance().symbols
        screen.findPreference<ListPreference>(prefs.symbolPanelStyle.key)
            ?.setDialogMessage(R.string.symbol_panel_style_summary)
        screen.findPreference<ListPreference>(prefs.defaultEmojiSkinTone.key)
            ?.setDialogMessage(R.string.emoji_skin_tone_summary)
        SymbolCatalogType.entries.forEach { type ->
            val pref = Preference(screen.context).apply {
                key = "symbol_catalog_${type.subDir}"
                setTitle(type.titleRes)
                summary = buildSummary(type)
                isSingleLineTitle = false
                widgetLayoutResource = R.layout.preference_settings_navigation
                setSettingsIcon(when (type) {
                    SymbolCatalogType.Symbols -> R.drawable.ic_baseline_emoji_symbols_24
                    SymbolCatalogType.Emoji -> R.drawable.ic_baseline_tag_faces_24
                    SymbolCatalogType.Kaomoji -> R.drawable.ic_settings_line_text
                })
                setOnPreferenceClickListener {
                    navigateWithAnim(SettingsRoute.SymbolCatalog(type.name))
                    true
                }
            }
            screen.addPreference(pref)
            catalogPreferences[type] = pref
        }
    }

    override fun onResume() {
        super.onResume()
        catalogPreferences.forEach { (type, pref) -> pref.summary = buildSummary(type) }
    }

    private fun buildSummary(type: SymbolCatalogType): String {
        val current = SymbolCatalogs.selectedName(type)
        return when {
            current == UserConfigFiles.SYMBOL_CATALOG_BUILTIN -> getString(R.string.symbol_catalog_summary_builtin)
            UserConfigFiles.symbolCatalogFile(type.subDir, current)?.isFile == true ->
                getString(R.string.symbol_catalog_summary_custom, current)
            else -> getString(R.string.symbol_catalog_summary_missing, current)
        }
    }
}
