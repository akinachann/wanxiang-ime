/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.voice

import org.junit.Assert.*
import org.junit.Test

class VoicePcmQueueTest {
    private val buffer = ByteArray(3_200)

    private fun send(queue: VoicePcmQueue, n: Int): Boolean {
        buffer[0] = n.toByte()
        return queue.offer(buffer, 0, buffer.size, n * 100L)
    }

    @Test fun newAudioCannotOvertakeFiveSecondsOfColdStartAudio() {
        val queue = VoicePcmQueue(offline = true)
        for (n in 1..50) assertTrue(send(queue, n))
        val packets = queue.startFeed()
        // Capture wins the first scheduling turn after ready.
        assertTrue(send(queue, 51))
        assertTrue(send(queue, 52))
        queue.finish()
        assertEquals(5_200L, queue.pendingAudioMs)
        for (n in 1..52) {
            val packet = packets.tryReceive().getOrThrow()
            assertEquals(n * 100L, packet.ptsMs)
            assertEquals(n.toByte(), packet.pcm[0])
            queue.metrics.onFed(10L)
        }
        assertTrue(packets.tryReceive().isClosed)
        assertEquals(0L, queue.pendingAudioMs)
    }

    @Test fun releaseBeforeReadyPreservesAllAudioAndClosesAfterTheLastPacket() {
        val queue = VoicePcmQueue(offline = true)
        val count = (OfflineVoiceInputBackend.READY_TIMEOUT_MS / VoicePcmQueueBudget.PACKET_DURATION_MS).toInt()
        for (n in 1..count) assertTrue(send(queue, n))
        queue.finish()
        val packets = queue.startFeed()
        assertEquals(OfflineVoiceInputBackend.READY_TIMEOUT_MS, queue.pendingAudioMs)
        for (n in 1..count) {
            val packet = packets.tryReceive().getOrThrow()
            assertEquals(n * 100L, packet.ptsMs)
            assertEquals(n.toByte(), packet.pcm[0])
            queue.metrics.onFed(1)
        }
        assertEquals(0L, queue.pendingAudioMs)
        assertTrue(packets.tryReceive().isClosed)
    }

    @Test fun overloadDoesNotEvictTheFirstPacket() {
        val queue = VoicePcmQueue(offline = true)
        repeat(queue.capacity) { assertTrue(send(queue, it)) }
        assertFalse(send(queue, queue.capacity))
        assertEquals(0L, queue.startFeed().tryReceive().getOrThrow().ptsMs)
        queue.discard()
    }

    @Test fun cancellationDropsQueuedPacketsEvenAfterRelease() {
        val queue = VoicePcmQueue(offline = true)
        assertTrue(send(queue, 1))
        queue.finish()
        queue.discard()
        assertTrue(queue.startFeed().tryReceive().isClosed)
    }

    @Test fun remoteProvidersRollOnlyUntilReady() {
        val queue = VoicePcmQueue(offline = false)
        for (n in 1..51) assertTrue(send(queue, n))
        val packets = queue.startFeed()
        assertFalse(send(queue, 52))
        queue.finish()
        for (n in 21..51) assertEquals(n * 100L, packets.tryReceive().getOrThrow().ptsMs)
        assertTrue(packets.tryReceive().isClosed)
    }
}
