/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.data.webdav

import android.content.Context
import androidx.work.Constraints
import androidx.work.ExistingPeriodicWorkPolicy
import androidx.work.ExistingWorkPolicy
import androidx.work.NetworkType
import androidx.work.OneTimeWorkRequestBuilder
import androidx.work.PeriodicWorkRequestBuilder
import androidx.work.WorkManager
import androidx.work.workDataOf
import java.util.TimeZone
import java.util.concurrent.TimeUnit

/** Registers (or cancels) the periodic WebDAV sync job. */
object WebDavSyncScheduler {
    const val WORK_NAME = "webdav-sync-periodic"
    const val MANUAL_WORK_NAME = "webdav-sync-manual"

    fun apply(context: Context, schedule: WebDavSchedule) {
        val manager = WorkManager.getInstance(context.applicationContext)
        val preferences = WebDavSyncPreferences(context.applicationContext)
        if (!schedule.enabled) {
            manager.cancelUniqueWork(WORK_NAME)
            preferences.nextSyncAt = 0L
            return
        }
        val daily = schedule.mode == WebDavSchedule.Mode.DAILY
        val request = PeriodicWorkRequestBuilder<WebDavSyncWorker>(
            if (daily) 1L else schedule.normalizedIntervalMinutes.toLong(),
            if (daily) TimeUnit.DAYS else TimeUnit.MINUTES
        )
            .setInitialDelay(
                if (daily) {
                    WebDavSchedule.dailyInitialDelayMillis(
                        System.currentTimeMillis(),
                        schedule.hour,
                        schedule.minute,
                        TimeZone.getDefault()
                    )
                } else {
                    schedule.normalizedIntervalMinutes.toLong() * 60_000L
                },
                TimeUnit.MILLISECONDS
            )
            .setConstraints(
                Constraints.Builder().setRequiredNetworkType(NetworkType.CONNECTED).build()
            )
            .build()
        manager.enqueueUniquePeriodicWork(
            WORK_NAME,
            ExistingPeriodicWorkPolicy.CANCEL_AND_REENQUEUE,
            request
        )
        val now = System.currentTimeMillis()
        preferences.nextSyncAt = if (daily) {
            now + WebDavSchedule.dailyInitialDelayMillis(
                now, schedule.hour, schedule.minute, TimeZone.getDefault()
            )
        } else {
            now + schedule.normalizedIntervalMinutes.toLong() * 60_000L
        }
    }

    /** One-shot sync started from the settings page; keeps running after the page is closed. */
    fun enqueueManual(context: Context) {
        val request = OneTimeWorkRequestBuilder<WebDavSyncWorker>()
            .setInputData(workDataOf(WebDavSyncWorker.MANUAL to true))
            .setConstraints(
                Constraints.Builder().setRequiredNetworkType(NetworkType.CONNECTED).build()
            )
            .build()
        WorkManager.getInstance(context.applicationContext)
            .enqueueUniqueWork(MANUAL_WORK_NAME, ExistingWorkPolicy.REPLACE, request)
    }

    fun manualWorkFlow(context: Context) =
        WorkManager.getInstance(context.applicationContext)
            .getWorkInfosForUniqueWorkFlow(MANUAL_WORK_NAME)

    fun periodicWorkFlow(context: Context) =
        WorkManager.getInstance(context.applicationContext)
            .getWorkInfosForUniqueWorkFlow(WORK_NAME)
}
