/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.data.webdav

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.content.Context
import android.content.Intent
import android.os.Build
import androidx.core.app.NotificationCompat
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.ui.main.settings.behavior.webdav.WebDavSyncActivity

/** Notification channel and builders shared by the foreground sync and its result message. */
object WebDavNotifications {
    const val CHANNEL_ID = "webdav-sync"
    const val PROGRESS_NOTIFICATION_ID = 0x21000001
    private const val RESULT_NOTIFICATION_ID = 0x21000002

    fun ensureChannel(context: Context) {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.O) return
        val manager = context.getSystemService(NotificationManager::class.java) ?: return
        if (manager.getNotificationChannel(CHANNEL_ID) != null) return
        manager.createNotificationChannel(
            NotificationChannel(
                CHANNEL_ID,
                context.getString(R.string.webdav_notify_channel),
                NotificationManager.IMPORTANCE_LOW
            ).apply {
                description = context.getString(R.string.webdav_notify_channel_description)
                setShowBadge(false)
            }
        )
    }

    fun progress(context: Context, done: Int, total: Int, item: String): Notification {
        ensureChannel(context)
        val builder = NotificationCompat.Builder(context, CHANNEL_ID)
            .setSmallIcon(android.R.drawable.stat_sys_upload)
            .setContentTitle(context.getString(R.string.webdav_notify_progress_title))
            .setContentText(context.getString(R.string.webdav_notify_progress_text, done, total, item))
            .setContentIntent(openPage(context))
            .setOngoing(true)
            .setOnlyAlertOnce(true)
            .setSilent(true)
        if (total > 0) {
            builder.setProgress(100, (done * 100 / total).coerceIn(0, 100), false)
        } else {
            builder.setProgress(0, 0, true)
        }
        return builder.build()
    }

    /** Indeterminate progress for a preparation phase (e.g. the Rime dictionary sync). */
    fun phase(context: Context, text: String): Notification {
        ensureChannel(context)
        return NotificationCompat.Builder(context, CHANNEL_ID)
            .setSmallIcon(android.R.drawable.stat_sys_upload)
            .setContentTitle(context.getString(R.string.webdav_notify_progress_title))
            .setContentText(text)
            .setContentIntent(openPage(context))
            .setOngoing(true)
            .setOnlyAlertOnce(true)
            .setSilent(true)
            .setProgress(0, 0, true)
            .build()
    }

    fun showResult(context: Context, title: String, text: String) {
        ensureChannel(context)
        runCatching {
            val manager = context.getSystemService(NotificationManager::class.java) ?: return
            val notification = NotificationCompat.Builder(context, CHANNEL_ID)
                .setSmallIcon(android.R.drawable.stat_notify_sync)
                .setContentTitle(title)
                .setContentText(text)
                .setStyle(NotificationCompat.BigTextStyle().bigText(text))
                .setContentIntent(openPage(context))
                .setAutoCancel(true)
                .build()
            manager.notify(RESULT_NOTIFICATION_ID, notification)
        }
    }

    private fun openPage(context: Context): PendingIntent = PendingIntent.getActivity(
        context,
        RESULT_NOTIFICATION_ID,
        Intent(context, WebDavSyncActivity::class.java)
            .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_CLEAR_TOP),
        PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
    )
}
