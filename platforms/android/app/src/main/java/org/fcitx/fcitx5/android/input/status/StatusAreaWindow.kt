/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 * SPDX-FileCopyrightText: Copyright 2021-2025 Fcitx5 for Android Contributors
 */
package org.fcitx.fcitx5.android.input.status

import android.net.Uri
import android.view.View
import androidx.lifecycle.lifecycleScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.core.Action
import org.fcitx.fcitx5.android.core.DirectRimeStatusMenu
import org.fcitx.fcitx5.android.core.InputMethodEntry
import org.fcitx.fcitx5.android.daemon.FcitxConnection
import org.fcitx.fcitx5.android.daemon.FcitxDaemon
import org.fcitx.fcitx5.android.daemon.launchOnReady
import org.fcitx.fcitx5.android.data.prefs.AppPrefs
import org.fcitx.fcitx5.android.data.theme.IconThemeManager
import org.fcitx.fcitx5.android.data.theme.ThemeManager
import org.fcitx.fcitx5.android.input.FcitxInputMethodService
import org.fcitx.fcitx5.android.input.action.ButtonAction
import org.fcitx.fcitx5.android.input.action.executeMacroSteps
import org.fcitx.fcitx5.android.input.bar.ui.ToolButton
import org.fcitx.fcitx5.android.input.broadcast.InputBroadcastReceiver
import org.fcitx.fcitx5.android.input.config.ButtonsLayoutConfig
import org.fcitx.fcitx5.android.input.config.ConfigChangeListener
import org.fcitx.fcitx5.android.input.config.ConfigProviders
import org.fcitx.fcitx5.android.input.config.ConfigurableButton
import org.fcitx.fcitx5.android.input.config.displayedStatusAreaButtons
import org.fcitx.fcitx5.android.input.dependency.fcitx
import org.fcitx.fcitx5.android.input.dependency.inputMethodService
import org.fcitx.fcitx5.android.input.dependency.theme
import org.fcitx.fcitx5.android.input.editorinfo.EditorInfoWindow
import org.fcitx.fcitx5.android.input.keyboard.KeyboardWindow
import org.fcitx.fcitx5.android.input.popup.ThemedPopupMenu
import org.fcitx.fcitx5.android.input.status.StatusAreaEntry.ActionEntry
import org.fcitx.fcitx5.android.input.wm.InputWindow
import org.fcitx.fcitx5.android.input.wm.InputWindowManager
import org.fcitx.fcitx5.android.ui.main.settings.SettingsRoute
import org.fcitx.fcitx5.android.utils.AppUtil
import org.mechdancer.dependency.manager.must
import splitties.dimensions.dp
import splitties.views.backgroundColor
import splitties.views.dsl.core.add
import splitties.views.dsl.core.horizontalLayout
import splitties.views.dsl.core.lParams
import splitties.views.dsl.recyclerview.recyclerView
import splitties.views.recyclerview.gridLayoutManager
import timber.log.Timber

class StatusAreaWindow : InputWindow.ExtendedInputWindow<StatusAreaWindow>(StatusAreaWindow::class),
    InputBroadcastReceiver {

    private val service: FcitxInputMethodService by manager.inputMethodService()
    private val fcitx: FcitxConnection by manager.fcitx()
    private val theme by manager.theme()
    private val windowManager: InputWindowManager by manager.must()

    private val editorInfoInspector by AppPrefs.getInstance().internal.editorInfoInspector

    // Load buttons config from file or use default
    private fun loadButtonsConfig(): List<ConfigurableButton> {
        return try {
            val snapshot = ConfigProviders.readButtonsLayoutConfig<ButtonsLayoutConfig>()
            val config = snapshot?.value ?: ButtonsLayoutConfig.default()
            config.displayedStatusAreaButtons()
        } catch (e: Exception) {
            ButtonsLayoutConfig.default().displayedStatusAreaButtons()
        }
    }

    private var currentButtonsConfig: List<ConfigurableButton> = emptyList()
    private var currentActions = emptyArray<Action>()
    private val buttonsChanged: ConfigChangeListener = {
        currentButtonsConfig = loadButtonsConfig()
        renderEntries(currentActions)
    }

    private val iconThemeChangeListener = IconThemeManager.OnIconThemeChangeListener {
        renderEntries(fcitx.runImmediately { statusAreaActionsCached })
        refreshBarExtensionIcons()
    }

    private fun staticEntries(): Array<StatusAreaEntry> {
        val configurableEntries = currentButtonsConfig.mapNotNull { button ->
            // Handle custom action buttons
            if (button.macroSteps != null) {
                val label = button.label ?: button.id
                val iconRes = if (!button.text.isNullOrEmpty()) 0
                else ButtonAction.fromId(button.id)?.defaultIcon ?: R.drawable.ic_baseline_more_horiz_24
                return@mapNotNull StatusAreaEntry.CustomEntry(
                    button.id,
                    button.macroSteps,
                    label,
                    iconRes,
                    displayText = button.text,
                    customIcon = button.icon
                )
            }
            // Find the corresponding ButtonAction
            val action = ButtonAction.fromId(button.id) ?: return@mapNotNull null

            // Get label (custom or default)
            val label = button.label ?: context.getString(action.defaultLabelRes)

            // Use text icon if custom text is set, otherwise use action default icon
            val iconRes = if (!button.text.isNullOrEmpty()) 0 else action.defaultIcon

            // Check if button should be active
            val active = action.isActive(service)

            StatusAreaEntry.ActionEntry(
                action,
                label,
                iconRes,
                active,
                displayText = button.text,
                customIcon = button.icon
            )
        }

        return configurableEntries.toTypedArray()
    }

    private fun renderEntries(actions: Array<Action>) {
        currentActions = actions
        adapter.entries = arrayOf(
            *staticEntries(),
            *Array(actions.size) { StatusAreaEntry.fromAction(actions[it]) }
        )
    }

    private fun activateAction(action: Action) {
        // Check if this action opens addon config
        // Supports: fcitx://multiselect/addon/{addon}/{path}?option={option}&min={min}
        val addonConfigRoute = parseAddonConfigAction(action)
        if (addonConfigRoute != null) {
            AppUtil.launchMainToAddonMultiSelect(
                context = context,
                title = addonConfigRoute.title,
                addon = addonConfigRoute.addon,
                path = addonConfigRoute.path,
                option = addonConfigRoute.option,
                min = addonConfigRoute.min
            )
            return
        }
        
        service.postFcitxJob {
            activateStatusAreaAction(action.id) { failure ->
                kotlinx.coroutines.withContext(kotlinx.coroutines.Dispatchers.Main.immediate) {
                    android.widget.Toast.makeText(context,
                        failure.message ?: context.getString(org.fcitx.fcitx5.android.R.string.unknown_error),
                        android.widget.Toast.LENGTH_LONG).show()
                }
            }
        }
    }

    /**
     * Parse action name to check if it's an addon config action
     * Currently supports: fcitx://multiselect/addon/{addon}/{path}?option={option}&min={min}
     * Returns a Pair of (title, SettingsRoute.MultiSelect) if successful
     */
    private fun parseAddonConfigAction(action: Action): SettingsRoute.MultiSelect? {
        val actionName = action.name
        val prefix = "fcitx://multiselect/addon/"
        if (!actionName.startsWith(prefix)) return null
        
        return try {
            val uri = Uri.parse(actionName)
            val pathSegments = uri.pathSegments ?: return null
            
            // pathSegments: ["addon", "{addon}", "{path}..."]
            if (pathSegments.size < 3 || pathSegments[0] != "addon") return null
            
            val addon = pathSegments[1]
            val path = pathSegments.drop(2).joinToString("/")
            
            val option = uri.getQueryParameter("option") ?: return null
            val min = uri.getQueryParameter("min")?.toIntOrNull() ?: 0
            
            SettingsRoute.MultiSelect(
                title = action.shortText,
                addon = addon,
                path = path,
                option = option,
                min = min
            )
        } catch (e: Exception) {
            Timber.w("Failed to parse addon config action for $actionName: $e")
            null
        }
    }

    var popupMenu: ThemedPopupMenu? = null

    private class SchemaSelection(val inputSession: Long) {
        var confirmed: InputMethodEntry? = null
    }

    private var schemaSelection: SchemaSelection? = null
    private var lastImeUpdate: InputMethodEntry? = null

    private fun selectSchema(schemaId: String, inputSession: Long) {
        val selection = SchemaSelection(inputSession)
        schemaSelection = selection
        service.postRimeSchemaSwitch(inputSession) { session ->
            val previous = inputMethodEntryCached
            selectRimeSchema(schemaId, session)
            val confirmed = inputMethodEntryCached
            withContext(Dispatchers.Main.immediate) {
                if (schemaSelection !== selection) return@withContext
                selection.confirmed = confirmed
                // Rime emits no IM change if the selected scheme and mode stayed the same.
                // Otherwise wait for the confirmed entry to reach the detached keyboard.
                if (previous == confirmed || lastImeUpdate === confirmed) {
                    returnFromSchemaSelection(selection, confirmed)
                }
            }
        }
    }

    override fun onImeUpdate(ime: InputMethodEntry) {
        lastImeUpdate = ime
        val selection = schemaSelection ?: return
        if (selection.confirmed === ime) returnFromSchemaSelection(selection, ime)
    }

    private fun returnFromSchemaSelection(selection: SchemaSelection, ime: InputMethodEntry) {
        if (!FcitxDaemon.isCurrentInputSession(selection.inputSession) || !windowManager.isAttached(this)) return
        schemaSelection = null
        val keyboard = windowManager.getEssentialWindow(KeyboardWindow) as KeyboardWindow
        if (lastImeUpdate !== ime) keyboard.onImeUpdate(ime)
        windowManager.attachWindow(keyboard)
    }

    private val adapter: StatusAreaAdapter by lazy {
        object : StatusAreaAdapter() {
            override fun onItemClick(view: View, entry: StatusAreaEntry) {
                when (entry) {
                    is StatusAreaEntry.Fcitx -> {
                        val actions = entry.action.menu
                        if (actions.isNullOrEmpty()) {
                            activateAction(entry.action)
                            return
                        }
                        val inputSession = FcitxDaemon.currentInputSession
                        lateinit var popup: ThemedPopupMenu
                        popup = ThemedPopupMenu(context, theme) {
                            if (popupMenu === popup) popupMenu = null
                        }
                        val items = buildList {
                            actions.forEach { action ->
                                if (action.isSeparator) {
                                    add(ThemedPopupMenu.Item.Divider)
                                } else {
                                    add(
                                        ThemedPopupMenu.Item.Action(
                                            label = action.shortText,
                                            onClick = {
                                                val isRimeMenu = entry.action.id == DirectRimeStatusMenu.ROOT_ID
                                                if (isRimeMenu && action.id != DirectRimeStatusMenu.MODE_ID) {
                                                    selectSchema(action.name, inputSession)
                                                } else {
                                                    if (isRimeMenu) {
                                                        popupMenu?.dismiss()
                                                        if (windowManager.isAttached(this@StatusAreaWindow))
                                                            windowManager.attachWindow(KeyboardWindow)
                                                    }
                                                    activateAction(action)
                                                }
                                            },
                                        )
                                    )
                                }
                            }
                        }
                        popupMenu?.dismiss()
                        popupMenu = popup
                        popup.show(view, items)
                    }
                    is StatusAreaEntry.Android -> when (entry.type) {
                        StatusAreaEntry.Android.Type.InputMethod -> fcitx.runImmediately { inputMethodEntryCached }.let {
                            AppUtil.launchMainToInputMethodConfig(
                                context, it.uniqueName, it.displayName
                            )
                        }
                        StatusAreaEntry.Android.Type.RedeployRime -> service.requestRimeRedeploy()
                        StatusAreaEntry.Android.Type.Keyboard -> AppUtil.launchMainToKeyboard(context)
                        StatusAreaEntry.Android.Type.ThemeList -> AppUtil.launchMainToThemeList(context)
                        StatusAreaEntry.Android.Type.OneHandKeyboard -> {
                            service.toggleOneHandKeyboard()
                            renderEntries(fcitx.runImmediately { statusAreaActionsCached })
                        }
                    }
                    is StatusAreaEntry.ActionEntry -> {
                        // Execute the button action
                        entry.buttonAction.execute(
                            context = context,
                            service = service,
                            fcitx = fcitx,
                            windowManager = windowManager,
                            view = view,
                            onActionComplete = {
                                // Refresh UI state after action completion (for floating toggle, etc.)
                                if (entry.buttonAction.id == "floating_toggle") {
                                    renderEntries(fcitx.runImmediately { statusAreaActionsCached })
                                    // Close Status Area and return to keyboard
                                    windowManager.attachWindow(KeyboardWindow)
                                }
                            }
                        )
                        // Actions that open their own windows should not close Status Area
                        val opensOwnWindow = entry.buttonAction.id in listOf("cursor_move", "clipboard", "emoji")
                        // For non-floating-toggle and non-window-opening actions that should close the Status Area
                        if (entry.buttonAction.id != "floating_toggle" && !opensOwnWindow) {
                            windowManager.attachWindow(KeyboardWindow)
                        }
                    }
                    is StatusAreaEntry.CustomEntry -> {
                        executeMacroSteps(entry.macroSteps, service, context)
                        windowManager.attachWindow(KeyboardWindow)
                    }
                }
            }

            override fun onItemLongClick(view: View, entry: StatusAreaEntry): Boolean {
                if (entry !is StatusAreaEntry.ActionEntry) return false
                val action = entry.buttonAction
                if (!action.hasLongPress) return false
                action.onLongPress(
                    context = context,
                    service = service,
                    fcitx = fcitx,
                    windowManager = windowManager,
                    view = view
                )
                // Close Status Area window and return to text keyboard
                windowManager.attachWindow(KeyboardWindow)
                return true
            }

            override val theme = this@StatusAreaWindow.theme
        }
    }

    private val keyBorder by ThemeManager.prefs.keyBorder

    val view by lazy {
        context.recyclerView {
            if (!keyBorder) {
                backgroundColor = theme.barColor
            }
            layoutManager = gridLayoutManager(4)
            adapter = this@StatusAreaWindow.adapter
        }
    }

    override fun onStatusAreaUpdate(actions: Array<Action>) {
        renderEntries(actions)
    }

    override fun onCreateView() = view

    private val editorInfoButton by lazy {
        ToolButton(context, R.drawable.ic_baseline_info_24, theme).apply {
            contentDescription = context.getString(R.string.editor_info_inspector)
            setIconFromTheme(SLOT_EDITOR_INFO, R.drawable.ic_baseline_info_24)
            setOnClickListener { windowManager.attachWindow(EditorInfoWindow()) }
        }
    }

    private val settingsButton by lazy {
        ToolButton(context, R.drawable.ic_baseline_settings_24, theme).apply {
            contentDescription = context.getString(R.string.open_input_method_settings)
            setIconFromTheme(SLOT_SETTINGS, R.drawable.ic_baseline_settings_24)
            setOnClickListener { AppUtil.launchMain(context) }
        }
    }

    private fun refreshBarExtensionIcons() {
        editorInfoButton.setIconFromTheme(SLOT_EDITOR_INFO, R.drawable.ic_baseline_info_24)
        settingsButton.setIconFromTheme(SLOT_SETTINGS, R.drawable.ic_baseline_settings_24)
    }

    private val barExtension by lazy {
        context.horizontalLayout {
            if (editorInfoInspector) {
                add(editorInfoButton, lParams(dp(40), dp(40)))
            }
            add(settingsButton, lParams(dp(40), dp(40)))
        }
    }

    override fun onCreateBarExtension() = barExtension

    override fun onAttached() {
        // Load config when attached
        currentButtonsConfig = loadButtonsConfig()
        ConfigProviders.addButtonsLayoutListener(buttonsChanged)
        IconThemeManager.addOnChangedListener(iconThemeChangeListener)
        fcitx.launchOnReady {
            val data = it.statusArea()
            service.lifecycleScope.launch {
                onStatusAreaUpdate(data)
            }
        }
    }

    override fun onDetached() {
        schemaSelection = null
        lastImeUpdate = null
        ConfigProviders.removeButtonsLayoutListener(buttonsChanged)
        IconThemeManager.removeOnChangedListener(iconThemeChangeListener)
        popupMenu?.dismiss()
        popupMenu = null
    }

    companion object {
        /** 图标主题槽位：状态区标题栏的编辑器信息按钮。 */
        const val SLOT_EDITOR_INFO = "system.editor_info"

        /** 图标主题槽位：状态区标题栏的输入法设置按钮。 */
        const val SLOT_SETTINGS = "system.settings"
    }
}
