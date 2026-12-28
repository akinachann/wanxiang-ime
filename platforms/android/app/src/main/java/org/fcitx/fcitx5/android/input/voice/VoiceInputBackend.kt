/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.voice

import android.os.Bundle
import org.fcitx.fcitx5.android.common.ipc.IVoiceInputCallback
import org.fcitx.fcitx5.android.common.ipc.IVoiceInputProvider

internal interface VoiceInputEvents {
    fun onReady()
    fun onVolumeLevel(rms: Int)
    fun onRecordingLimit() = Unit
    fun onPartialResult(text: String?)
    fun onSegmentFinal(text: String?)
    fun onSessionEnded()
    fun onError(code: Int, message: String?)
}

internal interface VoiceInputBackend {
    val preferredConfig: Bundle? get() = null
    fun configure(params: Bundle) = Unit
    fun startSession(callback: VoiceInputEvents)
    suspend fun feedAudio(pcm: ByteArray, offset: Int, len: Int, ptsMs: Long)
    fun endStream()
    fun stopSession()
}

internal class AidlVoiceInputBackend(private val provider: IVoiceInputProvider) : VoiceInputBackend {
    override val preferredConfig: Bundle? get() = provider.preferredConfig

    override fun configure(params: Bundle) = provider.configure(params)

    override fun startSession(callback: VoiceInputEvents) {
        provider.startSession(object : IVoiceInputCallback.Stub() {
            override fun onReady() = callback.onReady()
            override fun onVolumeLevel(rms: Int) = callback.onVolumeLevel(rms)
            override fun onPartialResult(text: String?) = callback.onPartialResult(text)
            override fun onSegmentFinal(text: String?) = callback.onSegmentFinal(text)
            override fun onSessionEnded() = callback.onSessionEnded()
            override fun onError(code: Int, message: String?) = callback.onError(code, message)
        })
    }

    override suspend fun feedAudio(pcm: ByteArray, offset: Int, len: Int, ptsMs: Long) =
        provider.feedAudio(pcm, offset, len, ptsMs)

    override fun endStream() = provider.endStream()

    override fun stopSession() = provider.stopSession()
}
