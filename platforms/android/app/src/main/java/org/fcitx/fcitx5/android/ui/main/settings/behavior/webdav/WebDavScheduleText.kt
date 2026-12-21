/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.ui.main.settings.behavior.webdav

import android.content.Context
import java.util.Calendar
import java.util.Date
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.data.webdav.WebDavSchedule
import java.text.DateFormat as TextDateFormat

/**
 * Turns the persisted schedule into the single line shown in the UI. The plan itself is visible
 * in the dropdowns, so the line reports when the background job is expected to run next.
 */
object WebDavScheduleText {
    fun nextSync(context: Context, schedule: WebDavSchedule, nextSyncAt: Long): String {
        if (!schedule.enabled) return context.getString(R.string.webdav_sync_schedule_off)
        val now = System.currentTimeMillis()
        if (nextSyncAt <= 0L || nextSyncAt <= now + 60_000L) {
            return context.getString(R.string.webdav_sync_next_sync_pending)
        }
        val time = if (isSameDay(nextSyncAt, now)) {
            android.text.format.DateFormat.getTimeFormat(context).format(Date(nextSyncAt))
        } else {
            TextDateFormat.getDateTimeInstance(
                TextDateFormat.MEDIUM,
                TextDateFormat.SHORT
            ).format(Date(nextSyncAt))
        }
        return context.getString(R.string.webdav_sync_next_sync, time)
    }

    fun time(hour: Int, minute: Int): String =
        String.format(java.util.Locale.US, "%02d:%02d", hour, minute)

    fun interval(context: Context, schedule: WebDavSchedule): String {
        val total = schedule.normalizedIntervalMinutes
        val hours = total / 60
        val minutes = total % 60
        return when {
            hours > 0 && minutes > 0 -> context.getString(
                R.string.webdav_sync_interval_hours_minutes,
                context.getString(R.string.webdav_sync_interval_hours, hours),
                context.getString(R.string.webdav_sync_interval_minutes, minutes)
            )

            hours > 0 -> context.getString(R.string.webdav_sync_interval_hours, hours)
            else -> context.getString(R.string.webdav_sync_interval_minutes, minutes)
        }
    }

    private fun isSameDay(first: Long, second: Long): Boolean {
        val a = Calendar.getInstance().apply { timeInMillis = first }
        val b = Calendar.getInstance().apply { timeInMillis = second }
        return a.get(Calendar.YEAR) == b.get(Calendar.YEAR) &&
            a.get(Calendar.DAY_OF_YEAR) == b.get(Calendar.DAY_OF_YEAR)
    }
}
