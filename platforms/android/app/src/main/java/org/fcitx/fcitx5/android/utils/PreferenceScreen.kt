/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 * SPDX-FileCopyrightText: Copyright 2021-2024 Fcitx5 for Android Contributors
 */
package org.fcitx.fcitx5.android.utils

import android.content.Context
import android.graphics.Color
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.LayerDrawable
import android.view.Gravity
import androidx.annotation.DrawableRes
import androidx.annotation.StringRes
import androidx.preference.Preference
import androidx.preference.PreferenceCategory
import androidx.preference.PreferenceGroup
import androidx.preference.PreferenceScreen
import androidx.preference.PreferenceViewHolder
import org.fcitx.fcitx5.android.R
import splitties.resources.drawable

fun PreferenceScreen.addCategory(title: String, block: PreferenceCategory.() -> Unit) {
    val category = PreferenceCategory(context).apply {
        setTitle(title)
    }
    addPreference(category)
    block.invoke(category)
}

fun PreferenceScreen.addCategory(@StringRes title: Int, block: PreferenceCategory.() -> Unit) {
    addCategory(context.getString(title), block)
}

fun Preference.setup(
    title: String,
    summary: String? = null,
    @DrawableRes icon: Int? = null,
    onClick: (() -> Unit)? = null
) {
    isSingleLineTitle = false
    setTitle(title)
    setSummary(summary)
    if (icon == null) {
        isIconSpaceReserved = false
    } else {
        setSettingsIcon(icon)
    }
    onClick?.also {
        setOnPreferenceClickListener { _ ->
            it.invoke()
            true
        }
    }
}

/** Only settings rows receive badges. The source vector remains usable by the IME. */
fun Preference.setSettingsIcon(@DrawableRes resource: Int) {
    val id = outlinedSettingsIcon(resource)
    val glyph = context.drawable(id)?.mutate() ?: return
    glyph.setTint(Color.WHITE)
    val diameter = (40 * context.resources.displayMetrics.density + .5f).toInt()
    val circle = GradientDrawable().apply {
        shape = GradientDrawable.OVAL
        setSize(diameter, diameter)
        setColor(context.getColor(settingsIconColor(id)))
    }
    icon = LayerDrawable(arrayOf(circle, glyph)).apply {
        val size = diameter * 11 / 20
        setLayerSize(1, size, size)
        setLayerGravity(1, Gravity.CENTER)
    }
    isIconSpaceReserved = true
}

private fun settingsIconColor(@DrawableRes icon: Int) = when (icon) {
    R.drawable.ic_settings_line_keyboard, R.drawable.ic_settings_line_text,
    R.drawable.ic_cursor_move, R.drawable.ic_settings_touch, R.drawable.ic_settings_download -> R.color.settings_icon_blue
    R.drawable.ic_settings_line_palette, R.drawable.ic_settings_line_database,
    R.drawable.ic_baseline_extension_24, R.drawable.ic_split_keyboard_24, R.drawable.ic_settings_line_restore -> R.color.settings_icon_indigo
    R.drawable.ic_settings_feedback, R.drawable.ic_settings_line_lock,
    R.drawable.ic_settings_line_edit, R.drawable.ic_settings_line_user -> R.color.settings_icon_red
    R.drawable.ic_baseline_keyboard_voice_24, R.drawable.ic_settings_line_list,
    R.drawable.ic_settings_line_clipboard, R.drawable.ic_settings_line_sync -> R.color.settings_icon_teal
    R.drawable.ic_settings_line_folder_manage, R.drawable.ic_settings_line_folder,
    R.drawable.ic_baseline_filter_list_24, R.drawable.ic_baseline_emoji_symbols_24 -> R.color.settings_icon_orange
    R.drawable.ic_settings_line_code, R.drawable.ic_settings_resize, R.drawable.ic_settings_upload,
    R.drawable.ic_baseline_tag_faces_24, R.drawable.ic_settings_line_engine, R.drawable.ic_settings_line_archive -> R.color.settings_icon_green
    else -> R.color.settings_icon_slate
}

// Only substitute icons in settings; the keyboard and launcher retain their own assets.
private fun outlinedSettingsIcon(@DrawableRes resource: Int): Int = when (resource) {
    R.drawable.ic_baseline_keyboard_24 -> R.drawable.ic_settings_line_keyboard
    R.drawable.ic_baseline_palette_24 -> R.drawable.ic_settings_line_palette
    R.drawable.ic_clipboard -> R.drawable.ic_settings_line_clipboard
    R.drawable.ic_baseline_list_alt_24 -> R.drawable.ic_settings_line_list
    R.drawable.ic_baseline_tune_24 -> R.drawable.ic_settings_line_sliders
    R.drawable.ic_baseline_sync_24 -> R.drawable.ic_settings_line_sync
    R.drawable.ic_baseline_rotate_right_24 -> R.drawable.ic_settings_line_refresh
    R.drawable.ic_baseline_settings_backup_restore_24 -> R.drawable.ic_settings_line_restore
    R.drawable.ic_settings_folder -> R.drawable.ic_settings_line_folder
    R.drawable.ic_settings_folder_manage -> R.drawable.ic_settings_line_folder_manage
    R.drawable.ic_settings_archive_import -> R.drawable.ic_settings_line_archive
    R.drawable.ic_settings_password -> R.drawable.ic_settings_line_lock
    R.drawable.ic_baseline_edit_24 -> R.drawable.ic_settings_line_edit
    R.drawable.ic_baseline_info_24 -> R.drawable.ic_settings_line_info
    R.drawable.ic_baseline_code_24 -> R.drawable.ic_settings_line_code
    R.drawable.ic_baseline_text_format_24 -> R.drawable.ic_settings_line_text
    else -> resource
}

fun PreferenceGroup.addPreference(
    title: String,
    summary: String? = null,
    @DrawableRes icon: Int? = null,
    onClick: (() -> Unit)? = null
) {
    addPreference(Preference(context).apply { setup(title, summary, icon, onClick) })
}

fun PreferenceGroup.addPreference(
    @StringRes title: Int,
    summary: String,
    @DrawableRes icon: Int? = null,
    onClick: (() -> Unit)? = null
) {
    addPreference(context.getString(title), summary, icon, onClick)
}

fun PreferenceGroup.addPreference(
    @StringRes title: Int,
    @StringRes summary: Int? = null,
    @DrawableRes icon: Int? = null,
    onClick: (() -> Unit)? = null
) {
    addPreference(context.getString(title), summary?.let(context::getString), icon, onClick)
}

class LongClickPreference(context: Context) : Preference(context) {
    private var onLongClick: (() -> Unit)? = null

    fun setOnPreferenceLongClickListener(callback: (() -> Unit)? = null) {
        onLongClick = callback
    }

    override fun onBindViewHolder(holder: PreferenceViewHolder) {
        super.onBindViewHolder(holder)
        holder.itemView.setOnLongClickListener {
            onLongClick?.invoke()
            true
        }
    }
}

fun PreferenceGroup.addPreference(
    @StringRes title: Int,
    @StringRes summary: Int? = null,
    @DrawableRes icon: Int? = null,
    onClick: (() -> Unit)? = null,
    onLongClick: (() -> Unit)? = null,
) {
    addPreference(LongClickPreference(context).apply {
        setup(context.getString(title), summary?.let { context.getString(it) }, icon, onClick)
        setOnPreferenceLongClickListener(onLongClick)
    })
}
