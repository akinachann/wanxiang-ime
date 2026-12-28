/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 * SPDX-FileCopyrightText: Copyright 2026 Fcitx5 for Android Contributors
 */
package org.fcitx.fcitx5.android.ui.main.settings

import android.os.Bundle
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.widget.FrameLayout
import android.widget.TextView
import androidx.fragment.app.Fragment
import androidx.fragment.app.activityViewModels
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.lifecycleScope
import androidx.lifecycle.repeatOnLifecycle
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.launch
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.core.RawConfig
import org.fcitx.fcitx5.android.core.RimeRuntimeSetting
import org.fcitx.fcitx5.android.input.config.KeyboardLibraryStore
import org.fcitx.fcitx5.android.input.config.KeyboardLayoutCatalog
import org.fcitx.fcitx5.android.ui.common.showSettingsChoices
import org.fcitx.fcitx5.android.ui.common.BaseDynamicListUi
import org.fcitx.fcitx5.android.ui.main.MainViewModel
import org.fcitx.fcitx5.android.ui.main.withSettingsPage
import org.fcitx.fcitx5.android.utils.lazyRoute
import org.fcitx.fcitx5.android.utils.toast
import timber.log.Timber

class GenericMultiSelectFragment : Fragment() {
    private val args by lazyRoute<SettingsRoute.MultiSelect>()
    private val viewModel: MainViewModel by activityViewModels()

    private var containerView: FrameLayout? = null
    private var ui: BaseDynamicListUi<MultiItem>? = null
    private var schemes: SchemeSettingsList? = null
    private var dirty = false
    private var selectionRevision = 0L
    private var isLoading = true
    private var configurationRevision: StateFlow<Long>? = null
    private var loadedRevision: Long? = null
    private val schemeRefresh = Mutex()
    private var keyboardCatalog: KeyboardLayoutCatalog? = null

    private val isSchemaSelector: Boolean
        get() = args.addon == ADDON_RIME && args.path == PATH_SCHEMA_SELECTOR &&
                args.option == OPTION_SCHEMA_ITEMS

    override fun onCreateView(
        inflater: LayoutInflater,
        container: ViewGroup?,
        savedInstanceState: Bundle?
    ): View {
        val root = FrameLayout(requireContext())
        containerView = root
        val page = withSettingsPage(root)
        val preparing = page.findViewById<View>(R.id.settings_preparing_data)
        if (isSchemaSelector) {
            page.findViewById<TextView>(R.id.settings_preparing_message)?.setText(R.string.rime_scheme_reading)
            preparing?.visibility = View.VISIBLE
            viewLifecycleOwner.lifecycleScope.launch {
                val catalog = withContext(Dispatchers.IO) {
                    runCatching { KeyboardLibraryStore.read() }
                        .onFailure { Timber.w(it, "Failed to load keyboard library") }.getOrNull()
                }
                if (containerView === root && keyboardCatalog == null) {
                    keyboardCatalog = catalog
                    schemes?.refreshKeyboardSummaries()
                }
            }
        }
        viewLifecycleOwner.lifecycleScope.launch {
            val loaded = try {
                if (isSchemaSelector) {
                    configurationRevision = viewModel.fcitx.runOnReady { schemeConfigurationRevision }
                    loadedRevision = configurationRevision?.value
                }
                loadItems()
            } catch (c: CancellationException) {
                throw c
            } catch (e: Exception) {
                Timber.w(e, "Failed to load scheme selection")
                if (isAdded) requireContext().toast(R.string.direct_rime_config_unavailable)
                return@launch
            } finally {
                preparing?.visibility = View.GONE
            }

            if (isSchemaSelector) {
                renderSchemes(root, loaded,
                    savedInstanceState?.getStringArrayList("expanded_schemes")?.toSet(),
                    savedInstanceState?.getInt("scheme_scroll") ?: 0)
                viewModel.disableToolbarEditButton()
                isLoading = false
                observeSchemeChanges(root)
                return@launch
            }

            var uiRef: BaseDynamicListUi<MultiItem>? = null
            val listUi = object : BaseDynamicListUi<MultiItem>(
                requireContext(),
                Mode.Custom(),
                loaded,
                enableOrder = false,
                initCheckBox = { item ->
                    visibility = View.VISIBLE
                    // Do not set text, checkbox width is only dp(30), text will overflow
                    // nameText already displays the item label
                    contentDescription = item.label
                    isChecked = item.selected
                    setOnCheckedChangeListener { _, checked ->
                        if (isLoading) return@setOnCheckedChangeListener
                        val idx = uiRef?.entries?.indexOfFirst { it.id == item.id } ?: -1
                        if (idx >= 0) {
                            uiRef?.updateItem(idx, item.copy(selected = checked))
                            dirty = true
                            selectionRevision++
                        }
                    }
                }
            ) {
                override fun showEntry(x: MultiItem): String = x.label
            }
            uiRef = listUi
            ui = listUi
            viewModel.disableToolbarEditButton()
            withContext(Dispatchers.Main) {
                containerView?.removeAllViews()
                containerView?.addView(listUi.root)
            }
            isLoading = false
        }
        return page
    }

    private suspend fun loadItems(): List<MultiItem> =
        viewModel.fcitx.runOnReady {
            val raw = getAddonSubConfig(args.addon, args.path)
            val cfg = raw.findByName("cfg") ?: raw
            val payload = cfg.findByName(args.option)?.value.orEmpty()
            val items = parseItems(payload)
            val current = if (isSchemaSelector) readCurrentSchema() else null
            Timber.i(
                "GenericMultiSelect load addon=%s path=%s option=%s rawItems=%s payloadLen=%d",
                args.addon,
                args.path,
                args.option,
                cfg.subItems?.joinToString(",") { it.name },
                payload.length
            )
            if (isSchemaSelector) items.map { item ->
                val settings = if (item.selected && !item.failed) {
                    try { readRimeRuntimeSettings(item.id) }
                    catch (cancelled: CancellationException) { throw cancelled }
                    catch (error: Exception) {
                        Timber.w(error, "Failed to read cached settings for %s", item.id)
                        null
                    }
                } else emptyList()
                item.copy(current = !item.failed && item.id == current,
                    keyboardBindingAvailable = true,
                    runtimeSettings = settings.orEmpty(), runtimeSettingsLoaded = settings != null)
            } else items
        }

    private fun renderSchemes(root: FrameLayout, items: List<MultiItem>,
                              expanded: Set<String>?, scroll: Int) {
        val schemeUi = SchemeSettingsList(
            requireContext(), items, args.min, expanded,
            onSelectionChanged = ::deploySelection,
            onMinimumReached = {
                requireContext().toast(getString(R.string.generic_multiselect_min, args.min))
            },
            onSettingChanged = ::switchRuntimeSetting,
            onLoadSettings = ::loadSchemeSettings,
            onChooseKeyboard = ::chooseKeyboard,
            keyboardSummary = ::keyboardSummary,
        )
        schemes = schemeUi
        root.removeAllViews()
        root.addView(schemeUi.root)
        schemeUi.root.post { schemeUi.root.scrollTo(0, scroll) }
        schemeUi.loadExpanded()
    }

    private suspend fun observeSchemeChanges(root: FrameLayout) {
        val revisions = configurationRevision ?: return
        viewLifecycleOwner.repeatOnLifecycle(Lifecycle.State.STARTED) {
            revisions.collect {
                schemeRefresh.withLock {
                    if (containerView === root && revisions.value != loadedRevision) {
                        refreshSchemes(root)
                    }
                }
            }
        }
    }

    // The owner publishes a new deployment snapshot. Preserve expansion and scroll
    // while replacing all rows from that snapshot; neither page entry nor expansion scans files.
    private suspend fun refreshSchemes(root: FrameLayout) {
        val previous = schemes ?: return
        previous.setDeploying(true)
        val revision = configurationRevision?.value
        try {
            val refreshed = loadItems()
            if (containerView === root) {
                renderSchemes(root, refreshed, previous.expandedSchemes,
                    previous.root.scrollY)
                loadedRevision = revision
            }
        } catch (c: CancellationException) {
            throw c
        } catch (e: Exception) {
            Timber.w(e, "Failed to refresh input schemes")
            if (isAdded) context?.toast(R.string.direct_rime_config_unavailable)
        } finally {
            previous.setDeploying(false)
        }
    }

    private fun keyboardSummary(item: MultiItem): String {
        val layout = keyboardCatalog?.groupFor(item.id, KeyboardLibraryStore.bindings())
        return layout?.let { it.name + if (it.alias.isBlank()) "" else " · " + it.alias }
            ?: getString(R.string.default_)
    }

    private fun chooseKeyboard(item: MultiItem, updated: (String) -> Unit) {
        viewLifecycleOwner.lifecycleScope.launch {
            try {
                val catalog = withContext(Dispatchers.IO) { KeyboardLibraryStore.read() }
                keyboardCatalog = catalog
                if (!isAdded) return@launch
                val layouts = catalog.layouts.values.filter { it.isGroup }
                    .sortedWith(compareBy({ it.name }, { it.alias }))
                val current = KeyboardLibraryStore.bindings()[item.id]
                val default = catalog.groupFor(item.id)?.name.orEmpty()
                val labels = listOf(getString(R.string.rime_schema_keyboard_default, default)) +
                    layouts.map { it.name + if (it.alias.isEmpty()) "" else " · " + it.alias }
                showSettingsChoices(requireContext(), labels,
                    layouts.indexOfFirst { it.id == current } + 1,
                    title = getString(R.string.rime_schema_keyboard)) { index ->
                        try {
                            KeyboardLibraryStore.bind(item.id, layouts.getOrNull(index - 1)?.id)
                            updated(keyboardSummary(item))
                        } catch (e: Exception) {
                            Timber.w(e, "Failed to bind keyboard to %s", item.id)
                            context?.toast(R.string.keyboard_library_error)
                        }
                    }
            } catch (c: CancellationException) { throw c }
            catch (e: Exception) {
                Timber.w(e, "Failed to load keyboard choices")
                context?.toast(R.string.keyboard_library_error)
            }
        }
    }

    private fun loadSchemeSettings(item: MultiItem) {
        val schemeUi = schemes ?: return
        viewLifecycleOwner.lifecycleScope.launch {
            var settings: List<RimeRuntimeSetting>? = null
            try {
                settings = viewModel.fcitx.runOnReady { readRimeRuntimeSettings(item.id) }
            } catch (c: CancellationException) {
                throw c
            } catch (e: Exception) {
                Timber.w(e, "Failed to read settings for scheme %s", item.id)
            } finally {
                if (schemes === schemeUi) schemeUi.finishLoading(item.id, settings)
            }
        }
    }

    private fun deploySelection() {
        val previous = schemes ?: return
        val root = containerView ?: return
        val page = view ?: return
        val preparing = page.findViewById<View>(R.id.settings_preparing_data)
        page.findViewById<TextView>(R.id.settings_preparing_message)?.setText(R.string.rime_scheme_deploying)
        preparing?.visibility = View.VISIBLE
        previous.setDeploying(true)
        val payload = encodeItems(previous.entries)
        val ctx = requireContext()
        viewLifecycleOwner.lifecycleScope.launch {
            try {
                schemeRefresh.withLock {
                    try {
                        withContext(NonCancellable) {
                            viewModel.fcitx.runOnReady {
                                setAddonSubConfig(args.addon, args.path, RawConfig(arrayOf(RawConfig(args.option, payload))))
                            }
                        }
                    } catch (c: CancellationException) {
                        throw c
                    } catch (e: Exception) {
                        Timber.e(e, "Failed to deploy selected schemes")
                        if (isAdded) ctx.toast(R.string.rime_scheme_deploy_failed)
                    } finally {
                        if (containerView === root) refreshSchemes(root)
                    }
                }
            } finally {
                previous.setDeploying(false)
                preparing?.visibility = View.GONE
            }
        }
    }

    private suspend fun org.fcitx.fcitx5.android.core.FcitxAPI.readCurrentSchema(): String? = try {
        getAddonSubConfig(ADDON_RIME, PATH_CURRENT_SCHEMA)
            .findByName("Schema")?.value?.takeIf { it.isNotBlank() }
    } catch (c: CancellationException) {
        throw c
    } catch (e: Exception) {
        Timber.w(e, "Failed to read the active scheme")
        null
    }

    private fun switchRuntimeSetting(setting: RimeRuntimeSetting, values: List<String>) {
        val schemeUi = schemes ?: return
        val target = setting.target
        val ctx = requireContext()
        viewLifecycleOwner.lifecycleScope.launch {
            var updated: RimeRuntimeSetting? = null
            try {
                updated = viewModel.fcitx.runOnReady { saveRimeRuntimeSetting(target, values) }
            } catch (c: CancellationException) {
                throw c
            } catch (e: Exception) {
                Timber.w(e, "Failed to select runtime setting %s", target.group)
                if (isAdded) ctx.toast(R.string.rime_runtime_settings_failed)
                // The write can succeed before reading its result fails.
                try {
                    updated = viewModel.fcitx.runOnReady {
                        readRimeRuntimeSettings(target.schemaId).firstOrNull { it.target == target }
                    }
                } catch (c: CancellationException) {
                    throw c
                } catch (e: Exception) {
                    Timber.w(e, "Failed to refresh runtime setting %s", target.group)
                }
            } finally {
                if (schemes === schemeUi) schemeUi.finishSetting(target.schemaId, target.group, updated)
            }
        }
    }

    override fun onSaveInstanceState(outState: Bundle) {
        super.onSaveInstanceState(outState)
        schemes?.let {
            outState.putStringArrayList("expanded_schemes", ArrayList(it.expandedSchemes))
            outState.putInt("scheme_scroll", it.root.scrollY)
        }
    }

    override fun onStop() {
        super.onStop()
        val entries = (schemes?.entries ?: ui?.entries)?.toList() ?: return
        if (isSchemaSelector || !dirty) return
        val selectedCount = entries.count { it.selected }
        if (selectedCount < args.min) {
            requireContext().toast(getString(R.string.generic_multiselect_min, args.min))
            return
        }

        val payload = encodeItems(entries)
        val revision = selectionRevision
        lifecycleScope.launch(NonCancellable) {
            Timber.i(
                "GenericMultiSelect save addon=%s path=%s option=%s rows=%d payloadLen=%d",
                args.addon,
                args.path,
                args.option,
                entries.size,
                payload.length
            )
            val config = RawConfig(arrayOf(RawConfig(args.option, payload)))
            try {
                viewModel.fcitx.runOnReady {
                    setAddonSubConfig(args.addon, args.path, config)
                }
                if (revision == selectionRevision) dirty = false
            } catch (c: CancellationException) {
                throw c
            } catch (e: Exception) {
                Timber.e(e, "Failed to save selection")
                context?.toast(R.string.direct_rime_config_unavailable)
            }
        }
    }

    override fun onDestroyView() {
        containerView = null
        ui = null
        schemes = null
        configurationRevision = null
        loadedRevision = null
        keyboardCatalog = null
        isLoading = true
        super.onDestroyView()
    }

    private fun parseItems(text: String): List<MultiItem> {
        if (text.isBlank()) return emptyList()
        return text.lineSequence().mapNotNull { line ->
            if (line.isBlank()) return@mapNotNull null
            val parts = line.split('\t', limit = 3)
            if (parts.size < 3) return@mapNotNull null
            MultiItem(
                selected = parts[0] == "1" || parts[0] == "2",
                id = parts[1],
                label = sanitizeLabel(parts[2]),
                failed = parts[0] == "2" || parts[0] == "3"
            )
        }.toList()
    }

    private fun sanitizeLabel(raw: String): String {
        val cleaned = raw.replace('\t', ' ').replace('|', ' ').trim()
        return cleaned.ifEmpty { raw.trim() }
    }

    private fun encodeItems(items: List<MultiItem>): String =
        items.joinToString("\n") { "${if (it.selected) "1" else "0"}\t${it.id}\t${it.label}" }

    companion object {
        private const val ADDON_RIME = "rime"
        private const val PATH_SCHEMA_SELECTOR = "schema-selector"
        private const val PATH_CURRENT_SCHEMA = "current-schema"
        private const val OPTION_SCHEMA_ITEMS = "Items"
    }
}
