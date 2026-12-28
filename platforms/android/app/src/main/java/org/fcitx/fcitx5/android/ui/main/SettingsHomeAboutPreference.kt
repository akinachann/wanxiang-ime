/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.ui.main

import android.content.Context
import android.content.Intent
import android.view.View
import android.widget.TextView
import androidx.core.text.buildSpannedString
import androidx.core.text.color
import androidx.preference.Preference
import androidx.preference.PreferenceViewHolder
import org.fcitx.fcitx5.android.BuildConfig
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.ui.main.update.ReleaseInfo
import org.fcitx.fcitx5.android.ui.main.update.UpdateCheckActivity
import org.fcitx.fcitx5.android.ui.main.update.UpdateRepository
import org.fcitx.fcitx5.android.utils.Const
import org.fcitx.fcitx5.android.utils.settingsColor
import org.fcitx.fcitx5.android.utils.setup

/** The row opens About. Only the version line offers a shortcut to a newer Android release. */
internal class SettingsHomeAboutPreference(context: Context, openAbout: () -> Unit) : Preference(context) {
    private val version = context.getString(R.string.settings_home_about_version, BuildConfig.VERSION_NAME)
    private var hasUpdate = false

    init {
        setup(context.getString(R.string.about), version, R.drawable.ic_baseline_info_24, openAbout)
        widgetLayoutResource = R.layout.preference_settings_navigation
    }

    fun showRelease(release: ReleaseInfo) {
        val available = UpdateRepository.isAndroidUpdateAvailable(release, Const.versionName, BuildConfig.BUILD_TIME)
        if (available == hasUpdate) return
        hasUpdate = available
        summary = if (available) buildSpannedString {
            append(version)
            append(' ')
            color(context.settingsColor(androidx.appcompat.R.attr.colorPrimary)) {
                append(context.getString(R.string.update_new_version_badge))
            }
        } else version
    }

    override fun onBindViewHolder(holder: PreferenceViewHolder) {
        super.onBindViewHolder(holder)
        val line = holder.findViewById(android.R.id.summary) as TextView
        line.setOnClickListener(if (hasUpdate) View.OnClickListener {
            context.startActivity(Intent(context, UpdateCheckActivity::class.java))
        } else null)
        line.isClickable = hasUpdate
        line.isFocusable = hasUpdate
    }
}
