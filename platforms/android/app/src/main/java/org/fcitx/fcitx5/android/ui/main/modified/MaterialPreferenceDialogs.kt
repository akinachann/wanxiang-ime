/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 * SPDX-FileCopyrightText: Copyright 2026 Fcitx5 for Android Contributors
 */
package org.fcitx.fcitx5.android.ui.main.modified

import org.fcitx.fcitx5.android.ui.common.SettingsChoiceDialogBuilder
import org.fcitx.fcitx5.android.ui.common.setChoiceHint

import android.content.Context
import android.view.View
import androidx.appcompat.app.AlertDialog
import androidx.preference.PreferenceDialogFragmentCompat
import org.fcitx.fcitx5.android.ui.common.SettingsEditorPageBuilder

/** Keep AndroidX's value/validation callbacks while presenting a full settings page. */
internal fun PreferenceDialogFragmentCompat.materialDialog(
    createView: (Context) -> View?,
    bindView: (View) -> Unit,
    prepare: (AlertDialog.Builder) -> Unit,
    choiceDialog: Boolean = false,
): AlertDialog {
    val pref = preference
    val builder = (if (choiceDialog) SettingsChoiceDialogBuilder(requireContext(), revealSelected = true)
        else SettingsEditorPageBuilder(requireContext()))
        .setTitle(pref.dialogTitle)
        .setIcon(pref.dialogIcon)
        .setPositiveButton(pref.positiveButtonText, this)
        .setNegativeButton(pref.negativeButtonText?.takeUnless {
            it == getString(android.R.string.cancel)
        }, this)
    val content = createView(builder.context)
    if (content == null) {
        if (choiceDialog) pref.dialogMessage?.takeIf { it.isNotBlank() }?.let { builder.setChoiceHint(it) }
        else builder.setMessage(pref.dialogMessage)
    } else {
        bindView(content)
        builder.setView(content)
    }
    prepare(builder)
    return builder.create()
}
