/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 * SPDX-FileCopyrightText: Copyright 2026 Fcitx5 for Android Contributors
 */
package org.fcitx.fcitx5.android.input.action

import android.content.Intent
import android.content.Context
import android.view.KeyEvent
import android.view.View
import androidx.annotation.DrawableRes
import androidx.lifecycle.lifecycleScope
import kotlinx.coroutines.launch
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.daemon.FcitxConnection
import org.fcitx.fcitx5.android.daemon.launchOnReady
import org.fcitx.fcitx5.android.data.clipboard.ClipboardManager
import org.fcitx.fcitx5.android.data.prefs.AppPrefs
import org.fcitx.fcitx5.android.data.theme.ThemeManager
import org.fcitx.fcitx5.android.input.FcitxInputMethodService
import org.fcitx.fcitx5.android.input.clipboard.ClipboardWindow
import org.fcitx.fcitx5.android.input.editing.TextEditingWindow
import org.fcitx.fcitx5.android.input.keyboard.KeyboardWindow
import org.fcitx.fcitx5.android.input.picker.PickerWindow
import org.fcitx.fcitx5.android.input.status.StatusAreaWindow
import org.fcitx.fcitx5.android.input.wm.InputWindowManager
import org.fcitx.fcitx5.android.ui.main.settings.SettingsRoute
import org.fcitx.fcitx5.android.ui.main.settings.group.SettingsGroupSpecs
import org.fcitx.fcitx5.android.ui.main.settings.behavior.ButtonsCustomizerActivity
import org.fcitx.fcitx5.android.ui.main.settings.behavior.TextKeyboardLayoutProfileManagerActivity
import org.fcitx.fcitx5.android.ui.main.settings.voice.JsVoicePluginsActivity
import org.fcitx.fcitx5.android.ui.main.rimeupdate.RimeSchemeUpdateActivity
import org.fcitx.fcitx5.android.ui.main.stats.InputStatsActivity
import org.fcitx.fcitx5.android.input.voice.js.JsAppButtonBinding
import org.fcitx.fcitx5.android.utils.AppUtil
import org.fcitx.fcitx5.android.utils.InputMethodUtil
import org.fcitx.fcitx5.android.utils.buildDocumentsProviderIntent
import org.fcitx.fcitx5.android.utils.toast

/**
 * Represents a configurable button action that can be used in Kawaii Bar, Status Area, or keyboard.
 */
sealed class ButtonAction {
    /**
     * Unique identifier for this button action.
     */
    abstract val id: String

    /**
     * Default icon resource for this button.
     */
    @get:DrawableRes
    abstract val defaultIcon: Int

    /**
     * Default label string resource for this button.
     */
    abstract val defaultLabelRes: Int

    /**
     * Icon theme slot name for this button. Null if not covered by icon themes.
     */
    open val iconSlot: String? = null

    /**
     * Execute the action.
     * @param context Android context
     * @param service Input method service
     * @param fcitx Fcitx connection
     * @param windowManager Window manager for attaching/detaching windows
     * @param view The view that triggered this action (for popup menus, etc.)
     * @param onActionComplete Callback to be invoked after action is completed
     */
    abstract fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View? = null,
        onActionComplete: (() -> Unit)? = null
    )

    /**
     * Check if this button should be active (highlighted).
     * @param service Input method service
     * @return true if the button should be shown as active
     */
    open fun isActive(service: FcitxInputMethodService): Boolean = false

    /**
     * Whether this action overrides [onLongPress] with an actual behavior. Toolbar buttons
     * consult this to decide whether a long press is handled; when false the press falls
     * through to a normal click on release.
     */
    open val hasLongPress: Boolean = false

    /**
     * Long press action for this button, if different from short press.
     * @param context Android context
     * @param service Input method service
     * @param fcitx Fcitx connection
     * @param windowManager Window manager
     * @param view The view that triggered this action
     */
    open fun onLongPress(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View
    ) {
        // Default: no long press action
    }

    companion object {
        /**
         * Get a ButtonAction by its ID.
         * @param id The button ID
         * @return The corresponding ButtonAction, or null if not found
         */
        fun fromId(id: String): ButtonAction? =
            if (id == AsciiModeToggleAction.id) AsciiModeToggleAction
            else JsAppButtonBinding.decode(id)?.let { JsAppButtonAction(it.pluginId, it.appId) }
                ?: allActions.find { it.id == id }

        /**
         * All available button actions.
         */
        val allActions by lazy {
            listOf(
                UndoAction,
                RedoAction,
                CursorMoveAction,
                FloatingToggleAction,
                SplitKeyboardAction,
                ClipboardAction,
                EmojiPickerAction,
                AiAssistantAction,
                JsToolsAction,
                ThemeToggleAction,
                RandomThemeAction,
                LanguageSwitchAction,
                ThemeAction,
                IconThemeAction,
                InputMethodOptionsAction,
                SyncRimeAction,
                RedeployRimeAction,
                VirtualKeyboardAction,
                OneHandedKeyboardAction,
                BrowseUserDataDirAction,
                SettingsGlobalOptionsAction,
                SettingsInputMethodsAction,
                SettingsCandidatesWindowAction,
                SettingsClipboardSettingsAction,
                SettingsSymbolSettingsAction,
                SettingsInputStatsAction,
                SettingsJsPluginsAction,
                SettingsSchemeUpdatesAction,
                SettingsDataBackupAction,
                SettingsAdvancedAction,
                SettingsDeveloperAction,
                SettingsAboutAction,
                SettingsLicenseAction,
                EditTextKeyboardLayoutAction,
                TextKeyboardLayoutFileSelectAction,
                TextKeyboardLayoutProfilesAction,
                EditFontsetAction,
                SwitchInputMethodAction,
                RimeSchemaMenuAction,
                MoreAction
            )
        }

        /**
         * Button actions available for Kawaii Bar.
         */
        val kawaiiBarActions by lazy {
            listOf(
                UndoAction,
                RedoAction,
                CursorMoveAction,
                FloatingToggleAction,
                SplitKeyboardAction,
                ClipboardAction,
                EmojiPickerAction,
                AiAssistantAction,
                JsToolsAction,
                ThemeToggleAction,
                RandomThemeAction
            )
        }

        /**
         * Button actions available for Status Area.
         */
        val statusAreaActions by lazy {
            listOf(
                ThemeAction,
                OneHandedKeyboardAction,
                SyncRimeAction,
                RedeployRimeAction,
                LanguageSwitchAction,
                RandomThemeAction
            )
        }

        /**
         * All actions that can be added to either section.
         */
        val allConfigurableActions by lazy {
            (kawaiiBarActions + statusAreaActions).distinctBy { it.id }
        }
    }
}

// Kawaii Bar Actions

data object UndoAction : ButtonAction() {
    override val id = "undo"
    override val defaultIcon = R.drawable.ic_baseline_undo_24
    override val defaultLabelRes = R.string.undo
    override val iconSlot = "toolbar.undo"

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        service.sendCombinationKeyEvents(KeyEvent.KEYCODE_Z, ctrl = true)
    }
}

data object RedoAction : ButtonAction() {
    override val id = "redo"
    override val defaultIcon = R.drawable.ic_baseline_redo_24
    override val defaultLabelRes = R.string.redo
    override val iconSlot = "toolbar.redo"

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        service.sendCombinationKeyEvents(KeyEvent.KEYCODE_Z, ctrl = true, shift = true)
    }
}

data object CursorMoveAction : ButtonAction() {
    override val id = "cursor_move"
    override val defaultIcon = R.drawable.ic_cursor_move
    override val defaultLabelRes = R.string.text_editing
    override val iconSlot = "toolbar.cursor_move"

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        windowManager.attachWindow(TextEditingWindow())
    }
}

data object FloatingToggleAction : ButtonAction() {
    override val id = "floating_toggle"
    override val defaultIcon = R.drawable.ic_floating_toggle_24
    override val defaultLabelRes = R.string.floating_keyboard
    override val iconSlot = "toolbar.floating_toggle"
    override val hasLongPress = true

    override fun isActive(service: FcitxInputMethodService): Boolean {
        return service.inputView?.isFloating == true
    }

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        val inputView = service.inputView ?: return
        if (inputView.isAdjustingMode) {
            inputView.exitAdjustingMode()
        } else {
            inputView.toggleFloatingMode()
        }
        onActionComplete?.invoke()
    }

    override fun onLongPress(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View
    ) {
        service.inputView?.enterAdjustingMode()
    }
}

/**
 * 分体键盘开关。
 *
 * foxy 的键盘工具栏有独立的「分体」按钮，本项目此前只有设置页里的开关；这个动作让
 * 工具栏也能一键切换 [AppPrefs.keyboard.splitKeyboardEnabled]。实际是否分体还受屏幕
 * 宽度和阈值影响，按钮只负责切换开关。
 */
data object SplitKeyboardAction : ButtonAction() {
    override val id = "split_keyboard"
    override val defaultIcon = R.drawable.ic_split_keyboard_24
    override val defaultLabelRes = R.string.keyboard_modes_category_split
    override val iconSlot = "toolbar.split_keyboard"

    override fun isActive(service: FcitxInputMethodService): Boolean {
        return AppPrefs.getInstance().keyboard.splitKeyboardEnabled.getValue()
    }

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        val pref = AppPrefs.getInstance().keyboard.splitKeyboardEnabled
        pref.setValue(!pref.getValue())
        onActionComplete?.invoke()
    }
}

data object ClipboardAction : ButtonAction() {
    override val id = "clipboard"
    override val defaultIcon = R.drawable.ic_clipboard
    override val defaultLabelRes = R.string.clipboard
    override val iconSlot = "toolbar.clipboard"

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        windowManager.attachWindow(ClipboardWindow())
    }
}

data object EmojiPickerAction : ButtonAction() {
    override val id = "emoji"
    override val defaultIcon = R.drawable.ic_baseline_tag_faces_24
    override val defaultLabelRes = R.string.emoji_picker_keyboard
    override val iconSlot = "keys.emoji"

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        if (!service.editorSession.isActive) return
        (windowManager.getEssentialWindow(KeyboardWindow) as KeyboardWindow)
            .switchLayout(PickerWindow.Key.Emoji.name, remember = false)
    }
}

data object MoreAction : ButtonAction() {
    override val id = "more"
    override val defaultIcon = R.drawable.ic_baseline_more_horiz_24
    override val defaultLabelRes = R.string.status_area
    override val iconSlot = "toolbar.more"

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        windowManager.attachWindow(StatusAreaWindow())
    }
}

data object ThemeToggleAction : ButtonAction() {
    override val id = "theme_toggle"
    override val defaultIcon = R.drawable.ic_theme_light_dark_24
    override val defaultLabelRes = R.string.toggle_day_night_theme
    override val iconSlot = "toolbar.theme_toggle"

    override fun isActive(service: FcitxInputMethodService): Boolean {
        return ThemeManager.isUsingConfiguredDarkTheme()
    }

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        ThemeManager.toggleConfiguredDayNightTheme()
        onActionComplete?.invoke()
    }

}

data object RandomThemeAction : ButtonAction() {
    override val id = "random_theme"
    override val defaultIcon = R.drawable.ic_random_theme_24
    override val defaultLabelRes = R.string.random_theme
    override val iconSlot = "toolbar.random_theme"

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        service.lifecycleScope.launch {
            val result = ThemeManager.randomizeTheme()
            context.toast(
                context.getString(
                    R.string.random_theme_toast,
                    result.total,
                    result.contrast,
                    result.hue,
                    result.sat,
                    result.light
                )
            )
            onActionComplete?.invoke()
        }
    }
}

// Status Area Actions

data object LanguageSwitchAction : ButtonAction() {
    override val id = "language_switch"

    override val defaultIcon = R.drawable.ic_baseline_language_24
    override val defaultLabelRes = R.string.language_switch
    override val iconSlot = "toolbar.language_switch"
    override val hasLongPress = true

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        service.toggleKeyboardLanguage()
    }

    override fun onLongPress(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View
    ) {
        InputMethodUtil.showPicker()
    }
}

/** The explicit Chinese/Latin toggle used by existing space-bar and custom macros. */
private data object AsciiModeToggleAction : ButtonAction() {
    override val id = "ascii_mode_toggle"
    override val defaultIcon = R.drawable.ic_baseline_language_24
    override val defaultLabelRes = R.string.ascii_mode_toggle

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        service.toggleKeyboardLanguage()
    }
}

data object ThemeAction : ButtonAction() {
    override val id = "theme"
    override val defaultIcon = R.drawable.ic_baseline_palette_24
    override val defaultLabelRes = R.string.theme
    override val iconSlot = "toolbar.theme"

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        AppUtil.launchMainToThemeList(context)
    }
}

data object IconThemeAction : ButtonAction() {
    override val id = "icon_theme"
    override val defaultIcon = R.drawable.ic_icon_theme_24
    override val defaultLabelRes = R.string.icon_theme
    override val iconSlot = "toolbar.icon_theme"

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        AppUtil.launchMainToThemeList(context)
    }
}

data object InputMethodOptionsAction : ButtonAction() {
    override val id = "input_method_options"
    override val defaultIcon = R.drawable.ic_baseline_language_24
    override val defaultLabelRes = R.string.input_method_options
    override val iconSlot = "toolbar.input_method_options"

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        fcitx.runImmediately { inputMethodEntryCached }.let {
            AppUtil.launchMainToInputMethodConfig(context, it.uniqueName, it.displayName)
        }
    }
}

/**
 * 呼出 Android 系统输入法选择器，供宏按键「应用操作」和自定义按钮使用。
 */
data object SwitchInputMethodAction : ButtonAction() {
    override val id = "switch_input_method"
    override val defaultIcon = R.drawable.ic_baseline_keyboard_24
    override val defaultLabelRes = R.string.switch_input_method
    override val iconSlot = "toolbar.switch_input_method"

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        InputMethodUtil.showPicker()
    }
}

/**
 * 供显式配置了「Rime 方案选单」的宏按键和自定义按钮使用。
 * @see org.fcitx.fcitx5.android.input.dialog.RimeSchemaMenuDialog
 */
data object RimeSchemaMenuAction : ButtonAction() {
    override val id = "rime_schema_menu"
    override val defaultIcon = R.drawable.ic_baseline_library_books_24
    override val defaultLabelRes = R.string.rime_schema_menu
    override val iconSlot = "toolbar.rime_schema_menu"

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        fcitx.launchOnReady {
            service.lifecycleScope.launch {
                service.showDialog(
                    org.fcitx.fcitx5.android.input.dialog.RimeSchemaMenuDialog.build(it, service, context)
                )
            }
        }
    }
}

data object SyncRimeAction : ButtonAction() {
    override val id = "rime_sync"
    override val defaultIcon = R.drawable.ic_baseline_sync_24
    override val defaultLabelRes = R.string.rime_sync_user_dictionary
    override val iconSlot = "toolbar.rime_sync"

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        service.requestRimeSync()
    }
}

data object RedeployRimeAction : ButtonAction() {
    // Persisted button/macro IDs and icon slots are a user configuration contract.
    override val id = "reload_config"
    override val defaultIcon = R.drawable.ic_log_refresh_24
    override val defaultLabelRes = R.string.reload_config
    override val iconSlot = "toolbar.reload_config"

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        service.requestRimeRedeploy()
    }
}

data object VirtualKeyboardAction : ButtonAction() {
    override val id = "virtual_keyboard"
    override val defaultIcon = R.drawable.ic_baseline_keyboard_24
    override val defaultLabelRes = R.string.virtual_keyboard
    override val iconSlot = "toolbar.virtual_keyboard"

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        AppUtil.launchMainToKeyboard(context)
    }
}

data object OneHandedKeyboardAction : ButtonAction() {
    override val id = "one_handed_keyboard"
    override val defaultIcon = R.drawable.ic_baseline_keyboard_tab_24
    override val defaultLabelRes = R.string.one_handed_keyboard
    override val iconSlot = "toolbar.one_handed_keyboard"

    override fun isActive(service: FcitxInputMethodService): Boolean {
        return service.isOneHandKeyboardEnabled()
    }

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        service.toggleOneHandKeyboard()
    }
}

data object BrowseUserDataDirAction : ButtonAction() {
    override val id = "browse_user_data_dir"
    override val defaultIcon = R.drawable.ic_baseline_more_horiz_24
    override val defaultLabelRes = R.string.browse_user_data_dir
    override val iconSlot = "toolbar.browse_user_data"

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        runCatching {
            context.startActivity(buildDocumentsProviderIntent())
        }.onFailure {
            context.toast(it)
        }
    }
}

data object SettingsGlobalOptionsAction : ButtonAction() {
    override val id = "settings_global_options"
    override val defaultIcon = R.drawable.ic_baseline_tune_24
    override val defaultLabelRes = R.string.settings_group_input
    override val iconSlot = "toolbar.settings_global"

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        AppUtil.launchMainToRoute(context, SettingsRoute.SettingsGroup(SettingsGroupSpecs.ID_INPUT))
    }
}

data object SettingsInputMethodsAction : ButtonAction() {
    override val id = "settings_input_methods"
    override val defaultIcon = R.drawable.ic_baseline_language_24
    override val defaultLabelRes = R.string.rime_schema_selector_title
    override val iconSlot = "toolbar.settings_ime"

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        AppUtil.launchMainToAddonMultiSelect(context, context.getString(R.string.rime_schema_selector_title),
            "rime", "schema-selector", "Items", 1)
    }
}

data object SettingsCandidatesWindowAction : ButtonAction() {
    override val id = "settings_candidates_window"
    override val defaultIcon = R.drawable.ic_baseline_list_alt_24
    override val defaultLabelRes = R.string.candidates_window

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        AppUtil.launchMainToRoute(context, SettingsRoute.CandidatesWindow)
    }
}

data object SettingsClipboardSettingsAction : ButtonAction() {
    override val id = "settings_clipboard"
    override val defaultIcon = R.drawable.ic_clipboard
    override val defaultLabelRes = R.string.clipboard

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        AppUtil.launchMainToRoute(context, SettingsRoute.Clipboard)
    }
}

data object SettingsSymbolSettingsAction : ButtonAction() {
    override val id = "settings_symbol"
    override val defaultIcon = R.drawable.ic_baseline_emoji_symbols_24
    override val defaultLabelRes = R.string.emoji_and_symbols

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        AppUtil.launchMainToRoute(context, SettingsRoute.Symbol)
    }
}

data object SettingsInputStatsAction : ButtonAction() {
    override val id = "settings_input_stats"
    override val defaultIcon = R.drawable.ic_baseline_list_alt_24
    override val defaultLabelRes = R.string.stats_title

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        context.startActivity(Intent(context, InputStatsActivity::class.java).apply {
            addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        })
    }
}

data object SettingsJsPluginsAction : ButtonAction() {
    override val id = "settings_js_plugins"
    override val defaultIcon = R.drawable.ic_baseline_extension_24
    override val defaultLabelRes = R.string.js_voice_plugins_title

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        context.startActivity(JsVoicePluginsActivity.intent(context).apply {
            addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        })
    }
}

data object SettingsSchemeUpdatesAction : ButtonAction() {
    override val id = "settings_scheme_updates"
    override val defaultIcon = R.drawable.ic_settings_download
    override val defaultLabelRes = R.string.scheme_update_title

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        context.startActivity(Intent(context, RimeSchemeUpdateActivity::class.java).apply {
            addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        })
    }
}

data object SettingsDataBackupAction : ButtonAction() {
    override val id = "settings_data_backup"
    override val defaultIcon = R.drawable.ic_baseline_settings_backup_restore_24
    override val defaultLabelRes = R.string.settings_group_data

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        AppUtil.launchMainToRoute(context, SettingsRoute.DataBackup)
    }
}

data object SettingsAdvancedAction : ButtonAction() {
    override val id = "settings_advanced"
    override val defaultIcon = R.drawable.ic_baseline_more_horiz_24
    override val defaultLabelRes = R.string.advanced

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        AppUtil.launchMainToRoute(context, SettingsRoute.Advanced)
    }
}

data object SettingsDeveloperAction : ButtonAction() {
    override val id = "settings_developer"
    override val defaultIcon = R.drawable.ic_baseline_more_horiz_24
    override val defaultLabelRes = R.string.developer

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        AppUtil.launchMainToRoute(context, SettingsRoute.Developer)
    }
}

data object SettingsAboutAction : ButtonAction() {
    override val id = "settings_about"
    override val defaultIcon = R.drawable.ic_baseline_more_horiz_24
    override val defaultLabelRes = R.string.about

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        AppUtil.launchMainToRoute(context, SettingsRoute.About)
    }
}

data object SettingsLicenseAction : ButtonAction() {
    override val id = "settings_license"
    override val defaultIcon = R.drawable.ic_baseline_more_horiz_24
    override val defaultLabelRes = R.string.license

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        AppUtil.launchMainToRoute(context, SettingsRoute.License)
    }
}

data object EditTextKeyboardLayoutAction : ButtonAction() {
    override val id = "edit_text_keyboard_layout"
    override val defaultIcon = R.drawable.ic_baseline_keyboard_24
    override val defaultLabelRes = R.string.edit_text_keyboard_layout
    override val iconSlot = "toolbar.edit_layout"

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        context.startActivity(Intent(context, TextKeyboardLayoutProfileManagerActivity::class.java).apply {
            addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        })
    }
}

data object TextKeyboardLayoutFileSelectAction : ButtonAction() {
    override val id = "text_keyboard_layout_file_select"
    override val defaultIcon = R.drawable.ic_baseline_library_books_24
    override val defaultLabelRes = R.string.keyboard_library_title

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        context.startActivity(Intent(context, TextKeyboardLayoutProfileManagerActivity::class.java).apply {
            addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        })
    }
}

data object TextKeyboardLayoutProfilesAction : ButtonAction() {
    override val id = "text_keyboard_layout_profiles"
    override val defaultIcon = R.drawable.ic_baseline_keyboard_24
    override val defaultLabelRes = R.string.keyboard_library_title

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        context.startActivity(Intent(context, TextKeyboardLayoutProfileManagerActivity::class.java).apply {
            addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        })
    }
}

data object EditFontsetAction : ButtonAction() {
    override val id = "edit_fontset"
    override val defaultIcon = R.drawable.ic_baseline_text_format_24
    override val defaultLabelRes = R.string.edit_fontset
    override val iconSlot = "toolbar.edit_fontset"

    override fun execute(
        context: Context,
        service: FcitxInputMethodService,
        fcitx: FcitxConnection,
        windowManager: InputWindowManager,
        view: View?,
        onActionComplete: (() -> Unit)?
    ) {
        AppUtil.launchMainToKeyboardFonts(context)
    }
}

/** The same action is offered in both toolbar and status area configuration. */
data object AiAssistantAction : ButtonAction() {
    override val id = "ai_assistant"
    override val defaultIcon = R.drawable.ic_auto_awesome_24
    override val defaultLabelRes = R.string.ai_assistant
    override val iconSlot = "toolbar.ai_assistant"
    override val hasLongPress = true

    override fun execute(context: Context, service: FcitxInputMethodService, fcitx: FcitxConnection,
        windowManager: InputWindowManager, view: View?, onActionComplete: (() -> Unit)?) {
        org.fcitx.fcitx5.android.input.voice.js.JsApps.toggle(service)
    }

    override fun onLongPress(context: Context, service: FcitxInputMethodService, fcitx: FcitxConnection,
        windowManager: InputWindowManager, view: View) {
        org.fcitx.fcitx5.android.input.voice.js.JsApps.configure(context)
    }
}

/** One exact JS App shortcut encoded entirely in [id], so layout JSON needs no new schema. */
internal data class JsAppButtonAction(
    val pluginId: String,
    val appId: String,
) : ButtonAction() {
    override val id = requireNotNull(JsAppButtonBinding.encode(pluginId, appId))
    override val defaultIcon = JsAppButtonBinding.Target(pluginId, appId).icon
    override val defaultLabelRes = R.string.js_tools
    override val iconSlot = "toolbar.js_tools"
    override val hasLongPress = true

    override fun execute(context: Context, service: FcitxInputMethodService, fcitx: FcitxConnection,
        windowManager: InputWindowManager, view: View?, onActionComplete: (() -> Unit)?) {
        org.fcitx.fcitx5.android.input.voice.js.JsApps.toggleExact(service, pluginId, appId)
    }

    override fun onLongPress(context: Context, service: FcitxInputMethodService, fcitx: FcitxConnection,
        windowManager: InputWindowManager, view: View) {
        org.fcitx.fcitx5.android.input.voice.js.JsApps.configure(context, pluginId)
    }
}

/** Editor template and compatibility behavior for the unreleased generic JS picker button. */
data object JsToolsAction : ButtonAction() {
    override val id = "js_tools"
    override val defaultIcon = R.drawable.ic_baseline_code_24
    override val defaultLabelRes = R.string.js_tools
    override val iconSlot = "toolbar.js_tools"
    override val hasLongPress = true

    override fun execute(context: Context, service: FcitxInputMethodService, fcitx: FcitxConnection,
        windowManager: InputWindowManager, view: View?, onActionComplete: (() -> Unit)?) {
        service.toast(R.string.js_tools_select_hint)
        context.startActivity(Intent(context, ButtonsCustomizerActivity::class.java).apply {
            addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        })
    }

    override fun onLongPress(context: Context, service: FcitxInputMethodService, fcitx: FcitxConnection,
        windowManager: InputWindowManager, view: View) {
        context.startActivity(Intent(context, ButtonsCustomizerActivity::class.java).apply {
            addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        })
    }
}
