/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 * SPDX-FileCopyrightText: Copyright 2026 Fcitx5 for Android Contributors
 */
package org.fcitx.fcitx5.android.input.dialog

import org.fcitx.fcitx5.android.ui.common.ImeChoiceDialogBuilder
import org.fcitx.fcitx5.android.ui.common.setSettingsChoices
import org.fcitx.fcitx5.android.ui.common.ChoiceWidth

import androidx.appcompat.app.AlertDialog
import android.content.Context
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.data.prefs.SettingsUiPreferences
import org.fcitx.fcitx5.android.core.FcitxAPI
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import org.fcitx.fcitx5.android.input.FcitxInputMethodService

/** The IME menu lists enabled Rime schemes and selects by schema ID. */
object RimeSchemaMenuDialog {
    fun build(
        fcitx: FcitxAPI,
        service: FcitxInputMethodService,
        context: Context,
        canSelect: () -> Boolean = { true }
    ): AlertDialog {
        val inputSession = fcitx.inputSession
        val themed = SettingsUiPreferences.themedContext(context, SettingsUiPreferences.read(context))
        val builder = ImeChoiceDialogBuilder(themed, ChoiceWidth(220, 340))
        val entries = fcitx.rimeSchemasCached
        val selectedId = fcitx.inputMethodEntryCached.schemaId
        val enabledIndex = entries.indexOfFirst { it.id == selectedId }
        return builder.setTitle(R.string.rime_schema_menu)
            .setSettingsChoices(entries.map { it.name }.toTypedArray(), enabledIndex) { dialog, index ->
                val schemaId = entries[index].id
                if (canSelect()) service.postRimeSchemaSwitch(inputSession) { session ->
                    if (withContext(Dispatchers.Main.immediate) { canSelect() }) {
                        selectRimeSchema(schemaId, session)
                    }
                }
                dialog.dismiss()
            }.create()
    }
}
