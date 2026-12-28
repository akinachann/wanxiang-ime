/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.voice

import android.content.Context
import com.k2fsa.sherpa.onnx.OfflineModelConfig
import com.k2fsa.sherpa.onnx.OfflineRecognizer
import com.k2fsa.sherpa.onnx.OfflineRecognizerConfig
import com.k2fsa.sherpa.onnx.OfflineTransducerModelConfig
import com.k2fsa.sherpa.onnx.OnlineModelConfig
import com.k2fsa.sherpa.onnx.OnlineRecognizer
import com.k2fsa.sherpa.onnx.OnlineRecognizerConfig
import com.k2fsa.sherpa.onnx.OnlineStream
import com.k2fsa.sherpa.onnx.OnlineTransducerModelConfig
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.delay
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.common.ipc.VoiceInputIpc
import org.fcitx.fcitx5.android.utils.appContext
import timber.log.Timber
import java.io.ByteArrayOutputStream
import java.io.File
import java.io.IOException
import java.util.concurrent.atomic.AtomicReference

/** Native recognizer and streams are owned by one worker. The IME owns recording and its PCM queue. */
internal object OfflineVoiceInputBackend : VoiceInputBackend {
    const val ID = "offline:x-asr"
    // Native initialization can outlast a remote service bind on slow devices.
    // This also bounds the PCM retained while loading (under 1 MiB at 16 kHz mono).
    const val READY_TIMEOUT_MS = 30_000L
    const val UTTERANCE_LIMIT_MS = 30_000L
    private const val IDLE_RELEASE_MS = 60_000L
    private const val STREAM_TAIL_PADDING_MS = 960
    private val tailPadding = FloatArray(SAMPLE_RATE * STREAM_TAIL_PADDING_MS / 1000)

    private val worker = Dispatchers.Default.limitedParallelism(1)
    private val scope = CoroutineScope(SupervisorJob() + worker)
    private val current = AtomicReference<Session?>(null)
    private var loadedSession: Session? = null
    private var recognizer: Recognizer? = null
    private var idleRelease: Job? = null

    val isUtteranceActive: Boolean get() = current.get()?.mode == OfflineVoiceMode.UTTERANCE

    private sealed interface Recognizer {
        val mode: OfflineVoiceMode
        fun release()

        class Streaming(val engine: OnlineRecognizer) : Recognizer {
            override val mode = OfflineVoiceMode.STREAMING
            override fun release() = engine.release()
        }

        class Utterance(val engine: OfflineRecognizer) : Recognizer {
            override val mode = OfflineVoiceMode.UTTERANCE
            override fun release() = engine.release()
        }
    }

    private class Session(val mode: OfflineVoiceMode, val callback: VoiceInputEvents) {
        var stream: OnlineStream? = null
        val utterance = if (mode == OfflineVoiceMode.UTTERANCE) OfflineUtteranceAudio() else null
        var samples = FloatArray(0)
        var partial = ""
        var receivedAudio = false
    }

    /** Load once on the recognizer worker. A real recording takes priority over optional warmup. */
    suspend fun prewarm() = withContext(worker) {
        if (current.get() != null) return@withContext
        val mode = OfflineVoiceModel.selected()
        val cold = recognizer?.mode != mode
        try {
            val engine = recognizerFor(mode) ?: return@withContext
            if (cold && isActive && current.get() == null) {
                // Exercise lazy native initialization on a disposable stream, never the user's stream.
                prime(engine) { isActive && current.get() == null }
            }
        } finally {
            // Native loading may complete after the keyboard has been hidden.
            releaseWhenIdle()
        }
    }

    private inline fun prime(engine: Recognizer, stillIdle: () -> Boolean) {
        when (engine) {
            is Recognizer.Streaming -> {
                val stream = engine.engine.createStream()
                try {
                    stream.acceptWaveform(tailPadding, SAMPLE_RATE)
                    stream.inputFinished()
                    if (stillIdle() && engine.engine.isReady(stream)) engine.engine.decode(stream)
                } finally {
                    stream.release()
                }
            }
            is Recognizer.Utterance -> {
                val stream = engine.engine.createStream()
                try {
                    stream.acceptWaveform(tailPadding, SAMPLE_RATE)
                    if (stillIdle()) engine.engine.decode(stream)
                } finally {
                    stream.release()
                }
            }
        }
    }

    override fun startSession(callback: VoiceInputEvents) = startSession(OfflineVoiceModel.selected(), callback)

    fun startSession(mode: OfflineVoiceMode, callback: VoiceInputEvents) {
        val session = Session(mode, callback)
        current.set(session)
        scope.launch {
            if (current.get() !== session) return@launch
            closeSession(loadedSession)
            idleRelease?.cancel()
            runSession(session) {
                val engine = checkNotNull(recognizerFor(mode))
                if (current.get() === session) {
                    loadedSession = session
                    if (engine is Recognizer.Streaming) session.stream = engine.engine.createStream()
                    callback.onReady()
                } else {
                    releaseWhenIdle()
                }
            }
        }
    }

    override suspend fun feedAudio(pcm: ByteArray, offset: Int, len: Int, ptsMs: Long) {
        val session = current.get() ?: return
        val count = len / 2
        if (count == 0) return
        withContext(worker) {
            if (current.get() !== session || loadedSession !== session) return@withContext
            runSession(session) {
                session.receivedAudio = true
                val utterance = session.utterance
                if (utterance != null) {
                    if (utterance.append(pcm, offset, count * 2)) session.callback.onRecordingLimit()
                    return@runSession
                }

                val stream = checkNotNull(session.stream)
                val engine = (recognizer as Recognizer.Streaming).engine
                if (session.samples.size != count) session.samples = FloatArray(count)
                pcm16ToFloats(pcm, offset, session.samples)
                stream.acceptWaveform(session.samples, SAMPLE_RATE)
                if (decodeReady(engine, stream, session)) {
                    val text = engine.getResult(stream).text.trim()
                    if (text.isNotEmpty() && text != session.partial) {
                        session.partial = text
                        session.callback.onPartialResult(text)
                    }
                }
            }
        }
    }

    override fun endStream() {
        val session = current.get() ?: return
        scope.launch {
            if (current.get() !== session || loadedSession !== session) return@launch
            runSession(session) {
                val text = if (session.receivedAudio) finishRecognition(session) else ""
                closeSession(session)
                if (current.compareAndSet(session, null)) {
                    releaseWhenIdle()
                    session.callback.onSegmentFinal(text)
                    session.callback.onSessionEnded()
                }
            }
        }
    }

    private fun finishRecognition(session: Session): String = when (val engine = checkNotNull(recognizer)) {
        is Recognizer.Streaming -> {
            val stream = checkNotNull(session.stream)
            // Cover the encoder lookahead and decode the last buffered chunk.
            stream.acceptWaveform(tailPadding, SAMPLE_RATE)
            stream.inputFinished()
            decodeReady(engine.engine, stream, session)
            if (current.get() === session) engine.engine.getResult(stream).text.trim() else ""
        }

        is Recognizer.Utterance -> {
            val stream = engine.engine.createStream()
            try {
                // The native offline feature extractor finalizes the waveform on accept.
                stream.acceptWaveform(checkNotNull(session.utterance).waveform(), SAMPLE_RATE)
                if (current.get() === session) engine.engine.decode(stream)
                if (current.get() === session) engine.engine.getResult(stream).text.trim() else ""
            } finally {
                stream.release()
            }
        }
    }

    override fun stopSession() {
        val session = current.getAndSet(null) ?: return
        scope.launch {
            closeSession(session)
            releaseWhenIdle()
        }
    }

    suspend fun removeModel(context: Context, mode: OfflineVoiceMode): Boolean = withContext(worker) {
        OfflineVoiceModel.remove(context, mode) {
            if (current.get() != null) {
                false
            } else {
                if (recognizer?.mode == mode) {
                    idleRelease?.cancel()
                    idleRelease = null
                    releaseRecognizer()
                }
                true
            }
        }
    }

    private fun decodeReady(engine: OnlineRecognizer, stream: OnlineStream, session: Session): Boolean {
        var decoded = false
        while (current.get() === session && engine.isReady(stream)) {
            engine.decode(stream)
            decoded = true
        }
        return decoded && current.get() === session
    }

    private inline fun runSession(session: Session, action: () -> Unit) {
        try {
            action()
        } catch (cancelled: CancellationException) {
            throw cancelled
        } catch (failure: Exception) {
            reportFailure(session, failure)
        } catch (failure: LinkageError) {
            reportFailure(session, failure)
        }
    }

    private fun reportFailure(session: Session, failure: Throwable) {
        Timber.w(failure, "Offline speech recognition failed")
        if (!current.compareAndSet(session, null)) return
        runCatching { closeSession(session) }.onFailure { Timber.w(it, "Closing offline speech stream") }
        releaseWhenIdle()
        session.callback.onError(VoiceInputIpc.ErrorCodes.UNKNOWN, appContext.getString(R.string.offline_voice_recognition_failed))
    }

    private fun closeSession(session: Session?) {
        if (session == null || loadedSession !== session) return
        loadedSession = null
        val stream = session.stream
        session.stream = null
        stream?.release()
    }

    private fun releaseWhenIdle() {
        idleRelease?.cancel()
        if (current.get() != null || recognizer == null) return
        idleRelease = scope.launch {
            delay(IDLE_RELEASE_MS)
            if (current.get() == null) {
                releaseRecognizer()
            }
        }
    }

    private fun releaseRecognizer() {
        closeSession(loadedSession)
        val engine = recognizer
        recognizer = null
        engine?.release()
    }

    private fun numberRulesPath(): String {
        val rules = File(appContext.codeCacheDir, "offline-voice-number-itn.fst")
        if (rules.isFile) return rules.path

        return try {
            val pending = File.createTempFile("voice-number-itn-", ".fst", appContext.codeCacheDir)
            try {
                appContext.assets.open("offline-voice/number-itn.fst").use { input ->
                    pending.outputStream().use { output -> input.copyTo(output) }
                }
                if (!pending.renameTo(rules)) throw IOException("Cannot cache offline voice number rules")
                rules.path
            } finally {
                pending.delete()
            }
        } catch (error: IOException) {
            Timber.w(error, "Preparing offline voice number rules")
            ""
        }
    }

    private fun recognizerFor(mode: OfflineVoiceMode): Recognizer? {
        recognizer?.takeIf { it.mode == mode }?.let { return it }
        releaseRecognizer()
        val dir = OfflineVoiceModel.installed(appContext, mode) ?: return null
        val encoder = File(dir, mode.encoder).path
        val decoder = File(dir, mode.decoder).path
        val joiner = File(dir, mode.joiner).path
        val tokens = File(dir, OfflineVoiceModel.TOKENS).path
        val rules = numberRulesPath()
        return when (mode) {
            OfflineVoiceMode.STREAMING -> Recognizer.Streaming(OnlineRecognizer(
                config = OnlineRecognizerConfig(
                    modelConfig = OnlineModelConfig(
                        // X-ASR's streaming encoder is Zipformer2. Skip Sherpa's extra ONNX probe session.
                        modelType = "zipformer2",
                        transducer = OnlineTransducerModelConfig(encoder = encoder, decoder = decoder, joiner = joiner),
                        tokens = tokens,
                        numThreads = 2,
                    ),
                    enableEndpoint = false,
                    ruleFsts = rules,
                ),
            ))

            OfflineVoiceMode.UTTERANCE -> Recognizer.Utterance(OfflineRecognizer(
                config = OfflineRecognizerConfig(
                    modelConfig = OfflineModelConfig(
                        // The offline factory dispatches by recognizer family, not encoder architecture.
                        modelType = "transducer",
                        transducer = OfflineTransducerModelConfig(encoder = encoder, decoder = decoder, joiner = joiner),
                        tokens = tokens,
                        numThreads = 2,
                    ),
                    ruleFsts = rules,
                ),
            ))
        }.also { recognizer = it }
    }
}

private const val SAMPLE_RATE = VoiceInputAudioCapture.DEFAULT_SAMPLE_RATE

/** Bound the waveform passed to non-streaming inference. Kept as PCM16 until decode. */
internal class OfflineUtteranceAudio(
    private val limitBytes: Int = (SAMPLE_RATE * OfflineVoiceInputBackend.UTTERANCE_LIMIT_MS * 2 / 1000).toInt(),
) {
    private val pcm = ByteArrayOutputStream()

    /** Returns true once, when the recording reaches the whole-utterance limit. */
    fun append(bytes: ByteArray, offset: Int, length: Int): Boolean {
        val count = minOf(length, limitBytes - pcm.size())
        if (count == 0) return false
        pcm.write(bytes, offset, count)
        return pcm.size() == limitBytes
    }

    fun waveform(): FloatArray {
        val bytes = pcm.toByteArray()
        return FloatArray(bytes.size / 2).also { pcm16ToFloats(bytes, 0, it) }
    }
}

private fun pcm16ToFloats(pcm: ByteArray, offset: Int, samples: FloatArray) {
    var byteIndex = offset
    for (index in samples.indices) {
        val sample = (pcm[byteIndex + 1].toInt() shl 8) or (pcm[byteIndex].toInt() and 0xff)
        samples[index] = sample / 32768f
        byteIndex += 2
    }
}
