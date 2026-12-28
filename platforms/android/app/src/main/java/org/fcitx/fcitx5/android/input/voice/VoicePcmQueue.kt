/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.voice

import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.channels.ReceiveChannel

/** A recording owns one FIFO, including audio captured before the recognizer is ready. */
internal class VoicePcmQueue(private val offline: Boolean) {
    companion object {
        private const val PROVIDER_BUFFER_MS = 3_000L
    }

    class Packet(val pcm: ByteArray, val ptsMs: Long)

    val metrics = VoicePcmQueueMetrics()
    val capacity = VoicePcmQueueBudget.capacityPackets(
        if (offline) OfflineVoiceInputBackend.READY_TIMEOUT_MS else PROVIDER_BUFFER_MS
    )
    private val packets = Channel<Packet>(capacity)
    private var feeding = false

    // Only producer and startFeed take this lock. Never hold it across recognition or a suspending send.
    @Synchronized
    fun offer(data: ByteArray, offset: Int, length: Int, ptsMs: Long): Boolean {
        val packet = Packet(data.copyOfRange(offset, offset + length), ptsMs)
        // Count before publishing so even an immediately resumed consumer sees the packet.
        metrics.onEnqueued(ptsMs)
        var result = packets.trySend(packet)
        if (result.isFailure && !result.isClosed && !offline && !feeding) {
            // Remote providers retain their rolling start window until the first ready callback.
            if (packets.tryReceive().isSuccess) metrics.onFedSkipped()
            result = packets.trySend(packet)
        }
        if (result.isFailure) metrics.onFedSkipped()
        return result.isSuccess || result.isClosed
    }

    @Synchronized
    fun startFeed(): ReceiveChannel<Packet> {
        check(!feeding)
        feeding = true
        return packets
    }

    /** At stop, allow real-time playback of the remaining PCM in addition to the normal grace period. */
    val pendingAudioMs: Long
        get() = if (offline) metrics.pending * VoicePcmQueueBudget.PACKET_DURATION_MS else 0L

    fun finish() = packets.close()
    fun discard() = packets.cancel()
}
