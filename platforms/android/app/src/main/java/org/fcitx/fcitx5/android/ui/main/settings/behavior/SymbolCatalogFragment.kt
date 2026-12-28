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
import androidx.preference.Preference
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.data.prefs.AppPrefs
import org.fcitx.fcitx5.android.input.config.UserConfigFiles
import org.fcitx.fcitx5.android.input.picker.SymbolCatalogType
import org.fcitx.fcitx5.android.input.picker.SymbolCatalogs
import org.fcitx.fcitx5.android.ui.common.PaddingPreferenceFragment
import org.fcitx.fcitx5.android.ui.main.settings.SettingsRoute
import org.fcitx.fcitx5.android.utils.addCategory
import org.fcitx.fcitx5.android.utils.addPreference
import org.fcitx.fcitx5.android.utils.appContext
import org.fcitx.fcitx5.android.utils.lazyRoute
import org.fcitx.fcitx5.android.utils.queryFileName
import org.fcitx.fcitx5.android.utils.setup
import org.fcitx.fcitx5.android.utils.toast
import timber.log.Timber
import java.io.IOException

@get:StringRes
internal val SymbolCatalogType.titleRes get() = when (this) {
    SymbolCatalogType.Symbols -> R.string.symbol_catalog_symbols_title
    SymbolCatalogType.Emoji -> R.string.symbol_catalog_emoji_title
    SymbolCatalogType.Kaomoji -> R.string.symbol_catalog_kaomoji_title
}

class SymbolCatalogFragment : PaddingPreferenceFragment() {
    private val args by lazyRoute<SettingsRoute.SymbolCatalog>()
    private val type by lazy { SymbolCatalogType.valueOf(args.type) }
    internal val pageTitle get() = type.titleRes
    private var pendingExport: String? = null
    private val importLauncher = registerForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        if (uri != null) importCatalog(uri)
    }
    private val exportLauncher = registerForActivityResult(
        ActivityResultContracts.CreateDocument("application/json")
    ) { uri ->
        val source = pendingExport
        pendingExport = null
        if (uri != null && source != null) exportCatalog(source, uri)
    }

    override fun onCreatePreferences(savedInstanceState: Bundle?, rootKey: String?) {
        pendingExport = savedInstanceState?.getString(EXPORT_SELECTION)
        render()
    }

    override fun onSaveInstanceState(outState: Bundle) {
        super.onSaveInstanceState(outState)
        outState.putString(EXPORT_SELECTION, pendingExport)
    }

    private fun render() {
        val builtin = UserConfigFiles.SYMBOL_CATALOG_BUILTIN
        val sources = listOf(builtin) + SymbolCatalogs.availableFiles(type)
        val selected = SymbolCatalogs.selectedName(type).takeIf { it in sources } ?: builtin
        fun label(source: String) = if (source == builtin) getString(R.string.symbol_catalog_builtin) else source
        preferenceScreen = preferenceManager.createPreferenceScreen(requireContext()).apply {
            addCategory(R.string.symbol_catalog_source) {
                for (source in sources) {
                    addPreference(Preference(context).apply {
                        setup(label(source)) {
                            applySelection(source)
                            render()
                        }
                        if (source == selected) widgetLayoutResource = R.layout.preference_settings_selected
                    })
                }
            }
            addCategory(R.string.symbol_catalog_files) {
                addPreference(R.string.export, label(selected), R.drawable.ic_settings_upload) {
                    pendingExport = selected
                    exportLauncher.launch(if (selected == builtin) "${type.subDir}.json" else selected)
                }
                addPreference(R.string.symbol_catalog_import, R.string.symbol_catalog_format_hint,
                    R.drawable.ic_settings_download) {
                    importLauncher.launch(arrayOf("application/json", "text/plain", "*/*"))
                }
            }
        }
    }

    private fun applySelection(selected: String) {
        AppPrefs.getInstance().symbols.catalogPreference(type).setValue(selected)
        SymbolCatalogs.invalidate()
    }

    private fun importCatalog(uri: Uri) {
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
                applySelection(name)
                render()
                requireContext().toast(getString(R.string.symbol_catalog_import_ok, name))
            }.onFailure {
                Timber.w(it, "Failed to import symbol catalog")
                requireContext().toast(R.string.symbol_catalog_import_failed)
            }
        }
    }

    private fun exportCatalog(source: String, uri: Uri) {
        val resolver = appContext.contentResolver
        viewLifecycleOwner.lifecycleScope.launch {
            val result = withContext(Dispatchers.IO) {
                runCatching {
                    SymbolCatalogs.openDocument(type, source).use { input ->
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

    private companion object {
        const val EXPORT_SELECTION = "export_selection"
    }
}
