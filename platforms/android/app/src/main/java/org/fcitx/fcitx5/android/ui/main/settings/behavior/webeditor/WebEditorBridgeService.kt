/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.ui.main.settings.behavior.webeditor

import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.Build
import android.os.IBinder
import androidx.core.app.NotificationCompat
import androidx.core.content.ContextCompat

/**
 * Keeps the app out of the cached-process freezer while the local web-editor bridge runs.
 *
 * A phone browser sends the app to the background; once frozen it can no longer answer the
 * HTTP requests, so the editor page hangs with a timeout. A foreground service keeps the
 * process active until the bridge is stopped (the dialog's 停止 button, this notification's
 * 停止 action, or the bridge's auto-stop timer).
 */
class WebEditorBridgeService : Service() {
    override fun onBind(intent: Intent?): IBinder? = null

    override fun onCreate() {
        super.onCreate()
        val manager = getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager
        manager.createNotificationChannel(
            NotificationChannel(CHANNEL_ID, "网页编辑器", NotificationManager.IMPORTANCE_LOW).apply {
                description = "网页编辑器局域网服务运行中"
                setShowBadge(false)
            }
        )
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        if (intent?.action == ACTION_STOP) {
            ImeWebEditorBridgeServer.stop()
            stopSelf()
            return START_NOT_STICKY
        }
        runCatching { startForegroundCompat() }
            .onFailure { stopSelf() }
        return START_NOT_STICKY
    }

    private fun startForegroundCompat() {
        val launch = packageManager.getLaunchIntentForPackage(packageName)?.apply {
            addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_CLEAR_TOP)
        }
        val contentIntent = PendingIntent.getActivity(
            this, 0, launch ?: Intent(),
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
        )
        val stopIntent = PendingIntent.getService(
            this, 1,
            Intent(this, WebEditorBridgeService::class.java).setAction(ACTION_STOP),
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
        )
        val notification = NotificationCompat.Builder(this, CHANNEL_ID)
            .setSmallIcon(android.R.drawable.stat_notify_sync)
            .setContentTitle("网页编辑器运行中")
            .setContentText("点按返回应用查看配对码或停止服务")
            .setOngoing(true)
            .setOnlyAlertOnce(true)
            .setPriority(NotificationCompat.PRIORITY_LOW)
            .setContentIntent(contentIntent)
            .addAction(0, "停止", stopIntent)
            .build()
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE) {
            startForeground(NOTIFICATION_ID, notification, ServiceInfo.FOREGROUND_SERVICE_TYPE_SPECIAL_USE)
        } else {
            startForeground(NOTIFICATION_ID, notification)
        }
    }

    companion object {
        private const val CHANNEL_ID = "web_editor_bridge"
        private const val NOTIFICATION_ID = 0x57454245
        const val ACTION_STOP = "org.fcitx.fcitx5.android.action.STOP_WEB_EDITOR_BRIDGE"

        fun start(context: Context) {
            ContextCompat.startForegroundService(context, Intent(context, WebEditorBridgeService::class.java))
        }

        fun stop(context: Context) {
            context.stopService(Intent(context, WebEditorBridgeService::class.java))
        }
    }
}
