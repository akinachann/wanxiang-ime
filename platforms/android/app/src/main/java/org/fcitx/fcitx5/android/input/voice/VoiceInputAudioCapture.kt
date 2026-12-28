/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 * SPDX-FileCopyrightText: Copyright 2026 Fcitx5 for Android Contributors
 */
package org.fcitx.fcitx5.android.input.voice

import android.Manifest
import android.content.Context
import android.content.pm.PackageManager
import android.media.AudioFormat
import android.media.AudioRecord
import android.media.MediaRecorder
import android.os.SystemClock
import androidx.core.content.ContextCompat
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.utils.LogTag
import org.fcitx.fcitx5.android.utils.Logx
import timber.log.Timber
import kotlin.concurrent.thread

// Mic capture shared by the IME's voice backends.
// onPcm is invoked on the recording thread. Implementations must not block.
class VoiceInputAudioCapture(
    private val context: Context,
    private val config: Config = Config(),
    private val onPcm: (ByteArray, Int, Int, Long) -> Unit,
    private val onLevel: ((Int) -> Unit)? = null,
    private val onError: (String) -> Unit,
) {
    data class Config(
        val sampleRate: Int = DEFAULT_SAMPLE_RATE,
        val bitsPerSample: Int = DEFAULT_BITS_PER_SAMPLE,
        val channels: Int = DEFAULT_CHANNELS,
    )

    companion object {
        const val DEFAULT_SAMPLE_RATE = 16000
        const val DEFAULT_BITS_PER_SAMPLE = 16
        const val DEFAULT_CHANNELS = 1

        /** How long [stop] waits for the recording thread to observe `running = false`. */
        private const val WORKER_JOIN_TIMEOUT_MS = 300L

        fun hasPermission(context: Context): Boolean =
            ContextCompat.checkSelfPermission(context, Manifest.permission.RECORD_AUDIO) ==
                PackageManager.PERMISSION_GRANTED
    }

    @Volatile private var recorder: AudioRecord? = null
    @Volatile private var worker: Thread? = null
    @Volatile private var running = false

    fun start(): Boolean {
        if (!hasPermission(context)) {
            onError(context.getString(R.string.voice_error_no_permission))
            return false
        }
        val startedAt = SystemClock.elapsedRealtime()
        val chunkBytes = VoicePcmQueueBudget.packetBytes(config.sampleRate, config.bitsPerSample, config.channels)
        val minBuf = AudioRecord.getMinBufferSize(
            config.sampleRate,
            AudioFormat.CHANNEL_IN_MONO,
            AudioFormat.ENCODING_PCM_16BIT,
        )
        if (minBuf <= 0) {
            onError(context.getString(R.string.voice_error_audio_minbuf, minBuf))
            return false
        }
        val rec = try {
            AudioRecord(
                MediaRecorder.AudioSource.MIC,
                config.sampleRate,
                AudioFormat.CHANNEL_IN_MONO,
                AudioFormat.ENCODING_PCM_16BIT,
                maxOf(minBuf, chunkBytes) * 2,
            )
        } catch (e: RuntimeException) {
            onError(context.getString(R.string.voice_error_audio_construct, e.message))
            return false
        }
        if (rec.state != AudioRecord.STATE_INITIALIZED) {
            rec.release()
            onError(context.getString(R.string.voice_error_audio_not_init))
            return false
        }
        recorder = rec
        running = true
        try {
            rec.startRecording()
            check(rec.recordingState == AudioRecord.RECORDSTATE_RECORDING)
        } catch (e: RuntimeException) {
            rec.release(); recorder = null; running = false
            onError(context.getString(R.string.voice_error_audio_start_failed, e.message))
            return false
        }

        // 100 ms chunks ⇒ low latency for partials, modest binder pressure.
        val buf = ByteArray(chunkBytes)
        val recordingAt = SystemClock.elapsedRealtime()

        worker = thread(name = "voice-input-capture", isDaemon = true) {
            var lastLevelLogAt = 0L
            var firstPacket = true
            try {
                while (running) {
                    val read = rec.read(buf, 0, chunkBytes)
                    // stop() may interrupt a blocking read. A real read failure must end the session.
                    if (!running) break
                    if (read < 0) {
                        Timber.w("AudioRecord.read failed code=%d first=%b", read, firstPacket)
                        onError(context.getString(R.string.voice_error_failed))
                        break
                    }
                    if (read == 0) continue
                    val now = SystemClock.elapsedRealtime()
                    if (firstPacket) {
                        firstPacket = false
                        Logx.i(LogTag.Voice, "first microphone packet after ${now - startedAt}ms")
                    }
                    val pts = now - recordingAt
                    onPcm(buf, 0, read, pts)
                    val rms = rmsOf(buf, read)
                    if (pts - lastLevelLogAt >= 1000L) {
                        lastLevelLogAt = pts
                        Logx.i(LogTag.Voice, "capture level rms=$rms read=$read pts=$pts")
                    }
                    onLevel?.invoke(rms)
                }
            } catch (e: Exception) {
                if (running) {
                    Timber.w(e, "Voice capture failed")
                    onError(context.getString(R.string.voice_error_failed))
                }
            }
        }
        Timber.i("VoiceInputAudioCapture started: config=$config minBuf=$minBuf chunkBytes=$chunkBytes")
        return true
    }

    fun stop() {
        running = false
        val rec = recorder
        recorder = null
        try { rec?.stop() } catch (t: Throwable) { Timber.w(t, "AudioRecord.stop() failed") }
        try { rec?.release() } catch (t: Throwable) { Timber.w(t, "AudioRecord.release() failed") }
        val thread = worker
        if (thread != null) {
            try {
                thread.join(WORKER_JOIN_TIMEOUT_MS)
            } catch (t: InterruptedException) {
                Timber.w(t, "Interrupted while joining capture thread")
                Thread.currentThread().interrupt()
            }
            if (thread.isAlive) {
                // A late read is still bound to this capture's queue and cannot enter a new recording.
                Timber.w("Capture thread still alive after ${WORKER_JOIN_TIMEOUT_MS}ms join")
            } else {
                worker = null
            }
        }
    }

    private fun rmsOf(buf: ByteArray, len: Int): Int {
        if (len < 2) return 0
        val count = len / 2
        var sumSq = 0.0
        var i = 0
        while (i < len - 1) {
            val lo = buf[i].toInt() and 0xff
            val hi = buf[i + 1].toInt()
            val s = (hi shl 8) or lo
            sumSq += (s * s).toDouble()
            i += 2
        }
        return Math.sqrt(sumSq / count).toInt().coerceIn(0, 32767)
    }
}
