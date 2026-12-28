/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 * SPDX-FileCopyrightText: Copyright 2025 Fcitx5 for Android Contributors
 */
package org.fcitx.fcitx5.android.ui.main.settings.behavior

import org.fcitx.fcitx5.android.ui.common.SettingsChoiceDialogBuilder
import org.fcitx.fcitx5.android.ui.common.setSettingsChoices

import org.fcitx.fcitx5.android.utils.FileUtil
import org.fcitx.fcitx5.android.utils.setSettingsIcon
import org.fcitx.fcitx5.android.utils.copyBoundedTo

import org.fcitx.fcitx5.android.ui.common.SettingsEditorPageBuilder

import android.content.Intent
import android.net.Uri
import android.os.Bundle
import android.view.View
import androidx.activity.result.contract.ActivityResultContracts
import androidx.fragment.app.activityViewModels
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.lifecycleScope
import androidx.lifecycle.repeatOnLifecycle
import androidx.preference.ListPreference
import androidx.preference.Preference
import androidx.preference.PreferenceScreen
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.onSubscription
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.data.prefs.AppPrefs
import org.fcitx.fcitx5.android.data.prefs.ManagedPreference
import org.fcitx.fcitx5.android.data.prefs.ManagedPreferenceFragment
import org.fcitx.fcitx5.android.data.prefs.ManagedPreferenceUi
import org.fcitx.fcitx5.android.input.config.UserConfigFiles
import org.fcitx.fcitx5.android.input.voice.OfflineVoiceMode
import org.fcitx.fcitx5.android.input.voice.OfflineVoiceModel
import org.fcitx.fcitx5.android.input.voice.OfflineVoiceModelDialog
import org.fcitx.fcitx5.android.input.voice.js.JsVoiceSelection
import org.fcitx.fcitx5.android.ui.main.MainViewModel
import org.fcitx.fcitx5.android.ui.main.settings.behavior.webeditor.ImeWebEditorBridgeServer
import org.fcitx.fcitx5.android.ui.main.settings.voice.JsVoicePluginsActivity
import org.fcitx.fcitx5.android.utils.queryFileName
import org.fcitx.fcitx5.android.utils.toast

/**
 * Sub-fragment showing only the preferences belonging to one keyboard settings group.
 * Extends [ManagedPreferenceFragment] to inherit consistent lifecycle, visibility
 * evaluation and styling, then filters out items not belonging to the requested group.
 */
class KeyboardGroupFragment : ManagedPreferenceFragment(AppPrefs.getInstance().keyboard) {

    private val group: Int get() = arguments?.getInt("group", -1) ?: -1
    private val viewModel: MainViewModel by activityViewModels()

    private var webEditorBridgePreference: Preference? = null
    private var customKeySoundPreference: Preference? = null
    private val offlineModeListener = ManagedPreference.OnChangeListener<OfflineVoiceMode> { _, _ ->
        refreshOfflineVoiceModel()
    }

    private val customKeySoundLauncher = registerForActivityResult(
        ActivityResultContracts.OpenDocument()
    ) { uri: Uri? ->
        if (uri == null) return@registerForActivityResult
        importKeySound(uri)
    }
    override fun onPreferenceUiCreated(screen: PreferenceScreen) {
        val groupKeys = KEYS_BY_GROUP[group] ?: emptySet()

        // Remove managed preferences not belonging to this group
        val toRemove = mutableListOf<Preference>()
        for (i in 0 until screen.preferenceCount) {
            val pref = screen.getPreference(i)
            if (pref.key.isNotEmpty() && pref.key !in groupKeys) {
                toRemove.add(pref)
            }
        }
        toRemove.forEach { screen.removePreference(it) }

        // Group 5 extras: keyboard definition tools
        if (group == GROUP_EDITORS) {
            addTool(screen, "tool_text_layout_manager",
                R.string.keyboard_library_title, getString(R.string.keyboard_library_summary)
            ) { startActivity(Intent(requireContext(), TextKeyboardLayoutProfileManagerActivity::class.java)) }

            // 2026-09-29 由「外观」移来：它编辑的是**长按按键弹出的字符映射**，
            // 属于键盘的内容定义，与「布局编辑」同类；放在外观下与「主题/图标」
            // 并列会让外观的小字对不上内容。
            addTool(screen, "tool_popup_editor",
                R.string.edit_popup_preset, ""
            ) { startActivity(Intent(requireContext(), PopupEditorActivity::class.java)) }

            webEditorBridgePreference = addTool(screen, "tool_web_editor_bridge",
                R.string.web_editor_bridge_title, ""
            ) { toggleWebEditorBridge() }
        }

        // Group 2 extras: imported sound files used for all keys
        if (group == GROUP_FEEDBACK) {
            customKeySoundPreference = addTool(
                screen,
                AppPrefs.getInstance().keyboard.customKeySound.key,
                R.string.custom_key_sound,
                buildCustomKeySoundSummary()
            ) { showCustomKeySoundDialog() }
        }

        // Group 3 extras: edit buttons (toolbar customization)
        if (group == GROUP_TOOLBAR) {
            addTool(screen, "tool_edit_buttons",
                R.string.edit_buttons, R.string.edit_buttons_summary
            ) { startActivity(Intent(requireContext(), ButtonsCustomizerActivity::class.java)) }
        }

        if (group == GROUP_VOICE) {
            val service = addTool(screen, VOICE_SERVICE_KEY, R.string.voice_service_title,
                R.string.offline_voice_model_title, ::chooseVoiceService)
            // The fragment attaches this screen after onPreferenceUiCreated returns.
            screen.findPreference<Preference>(OfflineVoiceMode.PREFERENCE_KEY)?.let { mode ->
                val nextOrder = service.order
                service.order = mode.order
                mode.order = nextOrder
            }
            addTool(
                screen,
                "tool_js_voice_plugins",
                R.string.js_voice_plugins_title,
                R.string.js_voice_plugins_summary
            ) { startActivity(JsVoicePluginsActivity.intent(requireContext())) }
            addTool(
                screen,
                OFFLINE_VOICE_MODEL_KEY,
                R.string.offline_voice_model_title,
                "",
            ) {
                OfflineVoiceModelDialog.showFromSettings(requireContext(), viewLifecycleOwner)
            }.also(::refreshOfflineVoiceModel)
        }
        for (index in 0 until screen.preferenceCount) {
            val preference = screen.getPreference(index)
            val icon = when (preference.key) {
                "keyboard_height_percent", "toolbar_height_percent", "expanded_candidate_grid_span_count_portrait" -> R.drawable.ic_settings_resize
                "keyboard_side_padding", "swipe_symbol_behavior", "horizontal_candidate_overflow_scroll" -> R.drawable.ic_baseline_swap_horiz_24
                "keyboard_bottom_padding" -> R.drawable.ic_baseline_arrow_downward_24
                "expand_keypress_area", "popup_on_key_press" -> R.drawable.ic_settings_touch
                "keyboard_long_press_delay", "button_vibration_press_milliseconds" -> R.drawable.ic_baseline_access_time_24
                "candidate_index_badge_content" -> R.drawable.ic_baseline_text_format_24
                "reset_keyboard_on_focus_change" -> R.drawable.ic_baseline_settings_backup_restore_24
                "space_swipe_move_cursor", "candidate_index_badge_position" -> R.drawable.ic_cursor_move
                "show_lang_switch_key" -> R.drawable.ic_baseline_language_24
                "haptic_on_keypress", "haptic_on_keyup", "sound_on_keypress", "custom_key_sound" -> R.drawable.ic_settings_feedback
                "haptic_on_repeat" -> R.drawable.ic_baseline_rotate_right_24
                "button_vibration_press_amplitude", "button_sound_volume", "tool_edit_buttons" -> R.drawable.ic_baseline_tune_24
                "inline_suggestions", "horizontal_candidate_style", "expanded_candidate_style" -> R.drawable.ic_baseline_list_alt_24
                "toolbar_num_row_on_password" -> R.drawable.ic_settings_password
                "show_voice_input_button", "preferred_voice_input" -> R.drawable.ic_baseline_keyboard_voice_24
                "highlight_first_candidate" -> R.drawable.ic_baseline_auto_awesome_24
                "show_candidate_index_badge" -> R.drawable.ic_number_pad
                "tool_text_layout_manager" -> R.drawable.ic_settings_folder_manage
                "tool_popup_editor" -> R.drawable.ic_baseline_emoji_symbols_24
                "tool_web_editor_bridge" -> R.drawable.ic_baseline_code_24
                "tool_js_voice_plugins" -> R.drawable.ic_baseline_extension_24
                "show_voice_input_button", VOICE_SERVICE_KEY -> R.drawable.ic_baseline_keyboard_voice_24
                OFFLINE_VOICE_MODEL_KEY, OfflineVoiceMode.PREFERENCE_KEY -> R.drawable.ic_settings_line_database
                else -> continue
            }
            preference.setSettingsIcon(icon)
        }
    }

    override fun onViewCreated(view: View, savedInstanceState: Bundle?) {
        super.onViewCreated(view, savedInstanceState)
        if (group != GROUP_VOICE) return
        AppPrefs.getInstance().keyboard.offlineVoiceMode.registerOnChangeListener(offlineModeListener)
        val owner = viewLifecycleOwner
        owner.lifecycleScope.launch {
            owner.repeatOnLifecycle(Lifecycle.State.STARTED) {
                OfflineVoiceModel.changes
                    .onSubscription { emit(Unit) }
                    .collect { refreshOfflineVoiceModel() }
            }
        }
    }

    override fun onDestroyView() {
        if (group == GROUP_VOICE) {
            AppPrefs.getInstance().keyboard.offlineVoiceMode.unregisterOnChangeListener(offlineModeListener)
        }
        super.onDestroyView()
    }

    override fun onResume() {
        super.onResume()
        if (group == GROUP_VOICE) {
            refreshVoiceService()
            refreshOfflineVoiceModel()
            val preferred = AppPrefs.getInstance().keyboard.preferredVoiceInput
            findPreference<ListPreference>(preferred.key)?.let {
                ManagedPreferenceUi.VoiceInputList.refreshEntries(it)
                it.value = preferred.getValue()
            }
        }
        if (group == GROUP_FEEDBACK) {
            customKeySoundPreference?.summary = buildCustomKeySoundSummary()
        }
        if (group == GROUP_EDITORS) {
            updateWebEditorBridgeStatus()
        }
    }

    // ---- helpers ----

    private fun refreshVoiceService() {
        val service = findPreference<Preference>(VOICE_SERVICE_KEY) ?: return
        val unlocked = OfflineVoiceModel.isUnlocked(requireContext())
        service.isEnabled = unlocked
        if (!unlocked) {
            service.setSummary(R.string.offline_voice_unlock_required)
            return
        }
        val selected = JsVoiceSelection.selected()
        service.summary = selected?.label ?: getString(R.string.offline_voice_model_title)
    }

    private fun chooseVoiceService() {
        if (!OfflineVoiceModel.isUnlocked(requireContext())) return
        viewLifecycleOwner.lifecycleScope.launch {
            val choices = withContext(Dispatchers.IO) { JsVoiceSelection.available() }
            if (!isResumed) return@launch
            val labels = listOf(getString(R.string.offline_voice_model_title)) + choices.map { it.label }
            val selected = JsVoiceSelection.selected()
            val checked = choices.indexOfFirst { it.id == selected?.id } + 1
            SettingsChoiceDialogBuilder(requireContext())
                .setTitle(R.string.voice_service_title)
                .setSettingsChoices(labels.toTypedArray(), checked) { dialog, index ->
                    dialog.dismiss()
                    val choice = if (index == 0) null else choices[index - 1]
                    viewLifecycleOwner.lifecycleScope.launch {
                        val saved = withContext(Dispatchers.IO) { JsVoiceSelection.select(choice) }
                        if (!saved) toast(getString(R.string.voice_save_failed))
                        refreshVoiceService()
                    }
                }
                .setNegativeButton(android.R.string.cancel, null)
                .show()
        }
    }

    private fun refreshOfflineVoiceModel(preference: Preference? = findPreference(OFFLINE_VOICE_MODEL_KEY)) {
        preference ?: return
        preference.summary = OfflineVoiceModelDialog.summary(preference.context)
        val unlocked = OfflineVoiceModel.isUnlocked(preference.context)
        preference.isEnabled = unlocked
        findPreference<Preference>(OfflineVoiceMode.PREFERENCE_KEY)?.isEnabled = unlocked
    }

    private fun addTool(
        screen: PreferenceScreen, key: String, titleRes: Int, summary: CharSequence,
        onClick: () -> Unit
    ): Preference = Preference(requireContext()).apply {
        this.key = key
        widgetLayoutResource = R.layout.preference_settings_navigation
        setTitle(titleRes)
        setSummary(summary)
        isSingleLineTitle = false
        isIconSpaceReserved = false
        setOnPreferenceClickListener { onClick(); true }
    }.also { screen.addPreference(it) }

    private fun addTool(
        screen: PreferenceScreen, key: String, titleRes: Int, summaryRes: Int,
        onClick: () -> Unit
    ): Preference = addTool(screen, key, titleRes, getString(summaryRes), onClick)

    private fun buildCustomKeySoundSummary(): String {
        val selected = AppPrefs.getInstance().keyboard.customKeySound.getValue()
        return selected.ifBlank { getString(R.string.custom_key_sound_system_default) }
    }

    private fun showCustomKeySoundDialog() {
        val files = UserConfigFiles.listKeySoundFiles()
        val items = listOf(getString(R.string.custom_key_sound_system_default)) + files
        val selected = AppPrefs.getInstance().keyboard.customKeySound.getValue()
        val checked = if (selected.isBlank()) 0 else (files.indexOf(selected) + 1).coerceAtLeast(0)
        SettingsChoiceDialogBuilder(requireContext())
            .setTitle(R.string.custom_key_sound)
            .setSettingsChoices(items.toTypedArray(), checked) { dialog, which ->
                AppPrefs.getInstance().keyboard.customKeySound.setValue(
                    if (which == 0) "" else files[which - 1]
                )
                customKeySoundPreference?.summary = buildCustomKeySoundSummary()
                dialog.dismiss()
            }
            .setNeutralButton(R.string.custom_key_sound_import) { _, _ ->
                customKeySoundLauncher.launch(arrayOf("audio/*"))
            }
            .setNegativeButton(android.R.string.cancel, null)
            .show()
    }

    private fun importKeySound(uri: Uri) {
        val resolver = requireContext().contentResolver
        val sourceName = resolver.queryFileName(uri).orEmpty()
        val safeName = sourceName
            .replace(Regex("[^A-Za-z0-9._ -]"), "_")
            .trim()
        val target = UserConfigFiles.keySoundFile(safeName)
        if (target == null || safeName.isBlank()) {
            requireContext().toast(R.string.custom_key_sound_invalid)
            return
        }
        lifecycleScope.launch {
            val imported = withContext(Dispatchers.IO) {
                runCatching {
                    target.parentFile?.mkdirs()
                    resolver.openInputStream(uri)?.use { input ->
                        FileUtil.writeAtomically(target) { output -> input.copyBoundedTo(output, 16L * 1024 * 1024) }
                    } ?: error("Unable to open audio file")
                }.isSuccess
            }
            if (imported) {
                AppPrefs.getInstance().keyboard.customKeySound.setValue(target.name)
                customKeySoundPreference?.summary = buildCustomKeySoundSummary()
            } else {
                requireContext().toast(R.string.custom_key_sound_invalid)
            }
        }
    }

    private fun toggleWebEditorBridge() {
        val session = ImeWebEditorBridgeServer.currentSession()
        if (session != null) {
            // Already running — show dialog with open/stop options
            showWebEditorBridgeDialog(session)
        } else {
            // Not running — start it
            val result = runCatching { ImeWebEditorBridgeServer.start() }
            result.onSuccess {
                showWebEditorBridgeDialog(it)
            }.onFailure {
                toast(it.localizedMessage ?: getString(R.string.web_editor_bridge_start_failed, ""))
            }
        }
    }

    private fun updateWebEditorBridgeStatus() {
        val session = ImeWebEditorBridgeServer.currentSession()
        webEditorBridgePreference?.summary = if (session != null) {
            getString(R.string.web_editor_bridge_running_status, session.host, session.port)
        } else {
            getString(R.string.web_editor_bridge_summary)
        }
    }

    private fun showWebEditorBridgeDialog(session: ImeWebEditorBridgeServer.Session) {
        val msg = getString(
            R.string.web_editor_bridge_running_message, session.editorUrl, session.apiBaseUrl) +
            "\n\n" + getString(R.string.web_editor_bridge_pairing_code, session.pairingCode)
        SettingsEditorPageBuilder(requireContext())
            .setTitle(R.string.web_editor_bridge_title)
            .setMessage(msg)
            .setPositiveButton(R.string.web_editor_bridge_open) { _, _ ->
                startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(session.editorUrl)))
            }
            .setNeutralButton(R.string.web_editor_bridge_stop) { _, _ ->
                ImeWebEditorBridgeServer.stop()
                updateWebEditorBridgeStatus()
            }
            .setNegativeButton(android.R.string.cancel, null)
            .show()
            .setOnDismissListener {
                updateWebEditorBridgeStatus()
            }
    }

    private fun toast(msg: String) {
        android.widget.Toast.makeText(requireContext(), msg, android.widget.Toast.LENGTH_SHORT).show()
    }

    companion object {
        /**
         * 设置页没有真实输入法上下文，按本应用的固定基线（rime）优先；
         * 其他文件交给「只有一套基线带数字层」的兜底规则。
         */


        const val GROUP_LAYOUT = 0
        const val GROUP_BEHAVIOR = 1
        const val GROUP_FEEDBACK = 2
        const val GROUP_TOOLBAR = 3
        const val GROUP_EDITORS = 4

        /** 候选栏样式：从 [GROUP_TOOLBAR] 拆出，与「候选窗口」同属一族。 */
        const val GROUP_CANDIDATE = 5

        /** 语音输入：从 [GROUP_TOOLBAR] 拆出，语音是一种输入方式而非工具栏属性。 */
        const val GROUP_VOICE = 6
        internal const val VOICE_SERVICE_KEY = "voice_input_service"
        internal const val OFFLINE_VOICE_MODEL_KEY = "offline_voice_model"

        val KEYS_BY_GROUP: Map<Int, Set<String>> = mapOf(
            GROUP_LAYOUT to setOf(
                "keyboard_height_percent", "keyboard_side_padding",
                "keyboard_bottom_padding", "expand_keypress_area",
            ),
            GROUP_BEHAVIOR to setOf(
                "popup_on_key_press", "keyboard_long_press_delay",
                "swipe_symbol_behavior",
                "reset_keyboard_on_focus_change",
                "space_swipe_move_cursor", "show_lang_switch_key",
            ),
            GROUP_FEEDBACK to setOf(
                "haptic_on_keypress", "haptic_on_keyup", "haptic_on_repeat",
                "button_vibration_press_milliseconds", "button_vibration_press_amplitude",
                "sound_on_keypress", "button_sound_volume", "custom_key_sound"
            ),
            // 工具栏只保留真正属于工具栏自身的项；候选栏样式与语音已各自成组。
            // 「工具栏大小」是工具栏自身尺寸，放这里才符合"工具栏的设置进工具栏组"的直觉。
            GROUP_TOOLBAR to setOf(
                "toolbar_height_percent",
                "inline_suggestions", "toolbar_num_row_on_password",
            ),
            GROUP_CANDIDATE to setOf(
                "horizontal_candidate_style", "horizontal_candidate_overflow_scroll",
                "highlight_first_candidate", "show_candidate_index_badge",
                "candidate_index_badge_position", "candidate_index_badge_content",
                "expanded_candidate_style",
                "expanded_candidate_grid_span_count_portrait",
            ),
            GROUP_VOICE to setOf(
                "show_voice_input_button", "preferred_voice_input", OfflineVoiceMode.PREFERENCE_KEY,
            ),
            GROUP_EDITORS to emptySet(),
        )

        fun groupTitleRes(group: Int): Int = when (group) {
            GROUP_LAYOUT -> R.string.keyboard_category_layout
            GROUP_BEHAVIOR -> R.string.keyboard_category_behavior
            GROUP_FEEDBACK -> R.string.keyboard_category_feedback
            GROUP_TOOLBAR -> R.string.keyboard_category_toolbar
            GROUP_EDITORS -> R.string.keyboard_category_editors
            GROUP_CANDIDATE -> R.string.keyboard_category_candidate
            GROUP_VOICE -> R.string.keyboard_category_voice
            else -> throw IllegalArgumentException("Unknown group: $group")
        }
    }
}
