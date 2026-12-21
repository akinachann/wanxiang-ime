/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.data.webdav

import android.content.Context

/** Persisted WebDAV destination; the password is encrypted with [WebDavSecretStore]. */
class WebDavSyncPreferences(context: Context) {
    private val prefs = context.getSharedPreferences(PREF_NAME, Context.MODE_PRIVATE)

    fun load(): WebDavConfig? {
        val baseUrl = prefs.getString(KEY_BASE_URL, "").orEmpty()
        if (baseUrl.isBlank()) return null
        val stored = prefs.getString(KEY_PASSWORD, "").orEmpty()
        val password = if (stored.isBlank()) "" else WebDavSecretStore.decrypt(stored).orEmpty()
        return WebDavConfig(
            baseUrl = baseUrl,
            remoteDir = prefs.getString(KEY_REMOTE_DIR, "").orEmpty(),
            username = prefs.getString(KEY_USERNAME, "").orEmpty(),
            password = password
        )
    }

    fun save(config: WebDavConfig) {
        prefs.edit()
            .putString(KEY_BASE_URL, config.baseUrl.trim())
            .putString(KEY_REMOTE_DIR, config.remoteDir.trim())
            .putString(KEY_USERNAME, config.username.trim())
            .putString(
                KEY_PASSWORD,
                if (config.password.isEmpty()) "" else WebDavSecretStore.encrypt(config.password)
            )
            .apply()
    }

    fun loadSchedule(): WebDavSchedule = WebDavSchedule(
        enabled = prefs.getBoolean(KEY_SCHEDULE_ENABLED, false),
        mode = runCatching {
            WebDavSchedule.Mode.valueOf(
                prefs.getString(KEY_SCHEDULE_MODE, WebDavSchedule.Mode.INTERVAL.name)
                    ?: WebDavSchedule.Mode.INTERVAL.name
            )
        }.getOrDefault(WebDavSchedule.Mode.INTERVAL),
        intervalMinutes = prefs.getInt(KEY_SCHEDULE_INTERVAL, WebDavSchedule.DEFAULT_INTERVAL_MINUTES),
        hour = prefs.getInt(KEY_SCHEDULE_HOUR, WebDavSchedule.DEFAULT_HOUR),
        minute = prefs.getInt(KEY_SCHEDULE_MINUTE, 0)
    )

    fun saveSchedule(schedule: WebDavSchedule) {
        prefs.edit()
            .putBoolean(KEY_SCHEDULE_ENABLED, schedule.enabled)
            .putString(KEY_SCHEDULE_MODE, schedule.mode.name)
            .putInt(KEY_SCHEDULE_INTERVAL, schedule.normalizedIntervalMinutes)
            .putInt(KEY_SCHEDULE_HOUR, schedule.hour)
            .putInt(KEY_SCHEDULE_MINUTE, schedule.minute)
            .apply()
    }

    var lastSyncAt: Long
        get() = prefs.getLong(KEY_LAST_SYNC, 0L)
        set(value) {
            prefs.edit().putLong(KEY_LAST_SYNC, value).apply()
        }

    /** Whether a finished background run posts a result notification. */
    var notifyOnResult: Boolean
        get() = prefs.getBoolean(KEY_NOTIFY_RESULT, true)
        set(value) {
            prefs.edit().putBoolean(KEY_NOTIFY_RESULT, value).apply()
        }

    /** Estimated time of the next background run, `0` when no schedule is queued. */
    var nextSyncAt: Long
        get() = prefs.getLong(KEY_NEXT_SYNC, 0L)
        set(value) {
            prefs.edit().putLong(KEY_NEXT_SYNC, value).apply()
        }

    companion object {
        private const val PREF_NAME = "webdav_sync"
        private const val KEY_BASE_URL = "base_url"
        private const val KEY_REMOTE_DIR = "remote_dir"
        private const val KEY_USERNAME = "username"
        private const val KEY_PASSWORD = "password"
        private const val KEY_LAST_SYNC = "last_sync_at"
        private const val KEY_SCHEDULE_ENABLED = "schedule_enabled"
        private const val KEY_SCHEDULE_MODE = "schedule_mode"
        private const val KEY_SCHEDULE_INTERVAL = "schedule_interval_minutes"
        private const val KEY_SCHEDULE_HOUR = "schedule_hour"
        private const val KEY_SCHEDULE_MINUTE = "schedule_minute"
        private const val KEY_NEXT_SYNC = "next_sync_at"
        private const val KEY_NOTIFY_RESULT = "notify_on_result"
    }
}
