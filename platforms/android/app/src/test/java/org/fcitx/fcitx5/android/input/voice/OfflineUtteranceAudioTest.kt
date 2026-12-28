/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.voice

import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class OfflineUtteranceAudioTest {
    @Test fun limitsTheUtteranceOnceAndKeepsTheCapturedSamplesInOrder() {
        val audio = OfflineUtteranceAudio(limitBytes = 6)
        assertFalse(audio.append(byteArrayOf(1, 2, 0, -128), 2, 2))
        assertTrue(audio.append(byteArrayOf(0, 0, 0, 64, 0, 32), 0, 6))
        assertFalse(audio.append(byteArrayOf(0, 32), 0, 2))
        assertArrayEquals(floatArrayOf(-1f, 0f, 0.5f), audio.waveform(), 0f)
    }
}
