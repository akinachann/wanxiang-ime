/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.dialog

import android.content.Context
import android.content.Intent
import androidx.appcompat.app.AlertDialog
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.data.prefs.AppPrefs
import org.fcitx.fcitx5.android.data.prefs.SettingsUiPreferences
import org.fcitx.fcitx5.android.input.voice.VoiceInputChoices
import org.fcitx.fcitx5.android.ui.main.settings.voice.JsVoicePluginsActivity

internal object VoiceInputPickerDialog {
    /**
     * 键盘内的小弹窗：单行标签 + 单选列表。
     * 不用 `SettingsChoiceDialogBuilder`（那是整页设置对话框，在输入法窗口里会占满屏幕）。
     */
    fun build(context: Context, onSelected: (String) -> Unit): AlertDialog {
        val entries = VoiceInputChoices.list(context)
        val current = AppPrefs.getInstance().keyboard.preferredVoiceInput.getValue()
        val themed = SettingsUiPreferences.themedContext(context, SettingsUiPreferences.read(context))
        val labels = entries.map { it.label }.toTypedArray()
        return AlertDialog.Builder(themed)
            .setTitle(R.string.choose_voice_engine)
            .setSingleChoiceItems(labels, entries.indexOfFirst { it.id == current }) { dialog, index ->
                val id = entries[index].id
                if (id != current) {
                    AppPrefs.getInstance().keyboard.preferredVoiceInput.setValue(id)
                    onSelected(id)
                }
                dialog.dismiss()
            }
            .setNeutralButton(R.string.js_voice_plugins_settings) { dialog, _ ->
                dialog.dismiss()
                context.startActivity(JsVoicePluginsActivity.intent(context).apply {
                    addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
                })
            }
            .setNegativeButton(android.R.string.cancel, null)
            .create()
    }
}
