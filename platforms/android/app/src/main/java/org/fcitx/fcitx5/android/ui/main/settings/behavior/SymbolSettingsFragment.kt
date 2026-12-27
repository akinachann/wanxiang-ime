/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 * SPDX-FileCopyrightText: Copyright 2026 Fcitx5 for Android Contributors
 */

package org.fcitx.fcitx5.android.ui.main.settings.behavior

import android.net.Uri
import android.os.Bundle
import androidx.activity.result.contract.ActivityResultContracts
import androidx.annotation.StringRes
import androidx.lifecycle.lifecycleScope
import androidx.preference.ListPreference
import androidx.preference.Preference
import androidx.preference.PreferenceScreen
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.data.prefs.AppPrefs
import org.fcitx.fcitx5.android.data.prefs.ManagedPreferenceFragment
import org.fcitx.fcitx5.android.input.config.UserConfigFiles
import org.fcitx.fcitx5.android.input.picker.SymbolCatalogType
import org.fcitx.fcitx5.android.input.picker.SymbolCatalogs
import org.fcitx.fcitx5.android.ui.common.SettingsChoiceDialogBuilder
import org.fcitx.fcitx5.android.ui.common.setChoiceHint
import org.fcitx.fcitx5.android.ui.common.setSettingsChoices
import org.fcitx.fcitx5.android.utils.appContext
import org.fcitx.fcitx5.android.utils.queryFileName
import org.fcitx.fcitx5.android.utils.toast
import timber.log.Timber
import java.io.IOException

class SymbolSettingsFragment : ManagedPreferenceFragment(AppPrefs.getInstance().symbols) {

    private data class ExportSource(val type: SymbolCatalogType, val selection: String)

    private var pendingImportType: SymbolCatalogType? = null
    private var pendingExportSource: ExportSource? = null
    private val catalogPreferences = linkedMapOf<SymbolCatalogType, Preference>()

    private val importLauncher = registerForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        val type = pendingImportType
        pendingImportType = null
        if (uri != null && type != null) importCatalog(type, uri)
    }

    private val exportLauncher = registerForActivityResult(
        ActivityResultContracts.CreateDocument("application/json")
    ) { uri ->
        val source = pendingExportSource
        pendingExportSource = null
        if (uri != null && source != null) exportCatalog(source, uri)
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        pendingImportType = savedInstanceState?.catalogType(IMPORT_TYPE)
        val type = savedInstanceState?.catalogType(EXPORT_TYPE)
        val selection = savedInstanceState?.getString(EXPORT_SELECTION)
        if (type != null && selection != null) pendingExportSource = ExportSource(type, selection)
    }

    override fun onSaveInstanceState(outState: Bundle) {
        super.onSaveInstanceState(outState)
        outState.putString(IMPORT_TYPE, pendingImportType?.name)
        outState.putString(EXPORT_TYPE, pendingExportSource?.type?.name)
        outState.putString(EXPORT_SELECTION, pendingExportSource?.selection)
    }

    override fun onPreferenceUiCreated(screen: PreferenceScreen) {
        val prefs = AppPrefs.getInstance().symbols
        addListHint(screen, prefs.symbolPanelStyle.key, R.string.symbol_panel_style_summary)
        addListHint(screen, prefs.defaultEmojiSkinTone.key, R.string.emoji_skin_tone_summary)
        SymbolCatalogType.entries.forEach { type ->
            val pref = Preference(screen.context).apply {
                key = "symbol_catalog_${type.subDir}"
                setTitle(catalogTitleRes(type))
                summary = buildSummary(type)
                isSingleLineTitle = false
                isIconSpaceReserved = false
                setOnPreferenceClickListener {
                    showCatalogDialog(type)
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

    private fun addListHint(screen: PreferenceScreen, key: String, @StringRes hint: Int) {
        screen.findPreference<ListPreference>(key)?.summaryProvider =
            Preference.SummaryProvider<ListPreference> { pref ->
                listOfNotNull(pref.entry, pref.context.getString(hint)).joinToString("\n")
            }
    }

    private fun showCatalogDialog(type: SymbolCatalogType) {
        val builtin = UserConfigFiles.SYMBOL_CATALOG_BUILTIN
        val current = SymbolCatalogs.selectedName(type)
        val options = listOf(builtin) + SymbolCatalogs.availableFiles(type)
        val labels = options.map {
            if (it == builtin) getString(R.string.symbol_catalog_builtin) else it
        }.toTypedArray()
        val selectedIndex = options.indexOf(current)
        SettingsChoiceDialogBuilder(requireContext(), revealSelected = true)
            .setTitle(catalogTitleRes(type))
            .setSettingsChoices(labels, selectedIndex.takeIf { it >= 0 } ?: 0) { dialog, which ->
                applySelection(type, options[which])
                dialog.dismiss()
            }
            .setChoiceHint(getString(R.string.symbol_catalog_format_hint))
            .setNeutralButton(R.string.symbol_catalog_import) { _, _ ->
                pendingImportType = type
                importLauncher.launch(arrayOf("application/json", "text/plain", "*/*"))
            }
            .setNegativeButton(android.R.string.cancel, null)
            .setPositiveButton(R.string.export) { _, _ ->
                val source = options[selectedIndex.coerceAtLeast(0)]
                pendingExportSource = ExportSource(type, source)
                exportLauncher.launch(if (source == builtin) "${type.subDir}.json" else source)
            }
            .show()
    }

    private fun applySelection(type: SymbolCatalogType, selected: String) {
        AppPrefs.getInstance().symbols.catalogPreference(type).setValue(selected)
        SymbolCatalogs.invalidate()
        catalogPreferences[type]?.summary = buildSummary(type)
    }

    private fun importCatalog(type: SymbolCatalogType, uri: Uri) {
        val resolver = appContext.contentResolver
        viewLifecycleOwner.lifecycleScope.launch {
            val result = withContext(Dispatchers.IO) {
                runCatching {
                    val name = runCatching { resolver.queryFileName(uri) }.getOrNull()
                    resolver.openInputStream(uri)?.use { SymbolCatalogs.importDocument(type, name, it) }
                        ?: throw IOException("Could not open catalog")
                }
            }
            result.onSuccess { name ->
                applySelection(type, name)
                requireContext().toast(getString(R.string.symbol_catalog_import_ok, name))
            }.onFailure {
                Timber.w(it, "Failed to import symbol catalog")
                requireContext().toast(R.string.symbol_catalog_import_failed)
            }
        }
    }

    private fun exportCatalog(source: ExportSource, uri: Uri) {
        val resolver = appContext.contentResolver
        viewLifecycleOwner.lifecycleScope.launch {
            val result = withContext(Dispatchers.IO) {
                runCatching {
                    SymbolCatalogs.openDocument(source.type, source.selection).use { input ->
                        val output = resolver.openOutputStream(uri, "wt")
                            ?: throw IOException("Could not open export destination")
                        output.use { input.copyTo(it) }
                    }
                }
            }
            result.onSuccess {
                requireContext().toast(R.string.symbol_catalog_export_ok)
            }.onFailure {
                Timber.w(it, "Failed to export symbol catalog")
                requireContext().toast(R.string.symbol_catalog_export_failed)
            }
        }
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

    private fun Bundle.catalogType(key: String): SymbolCatalogType? =
        SymbolCatalogType.entries.firstOrNull { it.name == getString(key) }

    @StringRes
    private fun catalogTitleRes(type: SymbolCatalogType): Int = when (type) {
        SymbolCatalogType.Symbols -> R.string.symbol_catalog_symbols_title
        SymbolCatalogType.Emoji -> R.string.symbol_catalog_emoji_title
        SymbolCatalogType.Kaomoji -> R.string.symbol_catalog_kaomoji_title
    }

    private companion object {
        const val IMPORT_TYPE = "import_type"
        const val EXPORT_TYPE = "export_type"
        const val EXPORT_SELECTION = "export_selection"
    }
}
