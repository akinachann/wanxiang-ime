/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.voice

import android.content.Context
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
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.common.ipc.VoiceInputIpc
import org.fcitx.fcitx5.android.utils.appContext
import timber.log.Timber
import java.io.File
import java.io.IOException
import java.util.concurrent.atomic.AtomicReference

/** Native recognizer and streams are owned by one worker. The IME owns recording and its PCM queue. */
internal object OfflineVoiceInputBackend : VoiceInputBackend {
    const val ID = "offline:x-asr"
    private const val SAMPLE_RATE = VoiceInputAudioCapture.DEFAULT_SAMPLE_RATE
    private const val IDLE_RELEASE_MS = 60_000L

    private val worker = Dispatchers.Default.limitedParallelism(1)
    private val scope = CoroutineScope(SupervisorJob() + worker)
    private val current = AtomicReference<Session?>(null)
    private var recognizer: OnlineRecognizer? = null
    private var idleRelease: Job? = null
    private val tailPadding = FloatArray(SAMPLE_RATE * OfflineVoiceModel.TAIL_PADDING_MS / 1000)

    private class Session(val callback: VoiceInputEvents) {
        var stream: OnlineStream? = null
        var samples = FloatArray(SAMPLE_RATE / 10)
        var partial = ""
        var receivedAudio = false
    }

    /** Run on the same serial worker as startSession/removeModel. Never open a stream or recorder. */
    suspend fun prewarm() = withContext(worker) {
        if (current.get() != null) return@withContext
        if (recognizer == null) {
            val dir = OfflineVoiceModel.installed(appContext) ?: return@withContext
            recognizer = createRecognizer(dir)
        }
        // A hold arriving during native initialization reuses the same recognizer. If the
        // keyboard closed during loading the idle timer still owns the native allocation.
        releaseWhenIdle()
    }

    override fun startSession(callback: VoiceInputEvents) {
        val session = Session(callback)
        val previous = current.getAndSet(session)
        scope.launch {
            previous?.closeStream()
            if (current.get() !== session) return@launch
            idleRelease?.cancel()
            runSession(session) {
                val dir = checkNotNull(OfflineVoiceModel.installed(appContext))
                val engine = recognizer ?: createRecognizer(dir).also { recognizer = it }
                if (current.get() === session) {
                    session.stream = engine.createStream()
                    session.callback.onReady()
                }
            }
        }
    }

    override suspend fun feedAudio(pcm: ByteArray, offset: Int, len: Int, ptsMs: Long) {
        val session = current.get() ?: return
        withContext(worker) {
            if (current.get() !== session) return@withContext
            val stream = session.stream ?: return@withContext
            runSession(session) {
                val engine = checkNotNull(recognizer)
                val count = len / 2
                if (session.samples.size != count) session.samples = FloatArray(count)
                var byteIndex = offset
                for (index in 0 until count) {
                    val sample = (pcm[byteIndex + 1].toInt() shl 8) or (pcm[byteIndex].toInt() and 0xff)
                    session.samples[index] = sample / 32768f
                    byteIndex += 2
                }
                stream.acceptWaveform(session.samples, SAMPLE_RATE)
                session.receivedAudio = true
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
            if (current.get() !== session) return@launch
            runSession(session) {
                val engine = checkNotNull(recognizer)
                val stream = checkNotNull(session.stream)
                val text = if (session.receivedAudio) {
                    // Flush the encoder lookahead so the last words can be decoded.
                    stream.acceptWaveform(tailPadding, SAMPLE_RATE)
                    stream.inputFinished()
                    decodeReady(engine, stream, session)
                    if (current.get() !== session) return@runSession
                    engine.getResult(stream).text.trim()
                } else ""
                session.closeStream()
                if (current.compareAndSet(session, null)) {
                    releaseWhenIdle()
                    session.callback.onSegmentFinal(text)
                    session.callback.onSessionEnded()
                }
            }
        }
    }

    override fun stopSession() {
        val session = current.getAndSet(null) ?: return
        scope.launch {
            session.closeStream()
            releaseWhenIdle()
        }
    }

    suspend fun removeModel(context: Context): Boolean = withContext(worker) {
        OfflineVoiceModel.remove(context) {
            if (current.get() != null) {
                false
            } else {
                idleRelease?.cancel()
                idleRelease = null
                releaseRecognizer()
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
        runCatching { session.closeStream() }.onFailure { Timber.w(it, "Closing offline speech stream") }
        releaseWhenIdle()
        session.callback.onError(VoiceInputIpc.ErrorCodes.UNKNOWN, appContext.getString(R.string.offline_voice_recognition_failed))
    }

    private fun Session.closeStream() {
        stream?.release()
        stream = null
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

    private fun createRecognizer(dir: File) = OnlineRecognizer(
        config = OnlineRecognizerConfig(
            modelConfig = OnlineModelConfig(
                transducer = OnlineTransducerModelConfig(
                    encoder = File(dir, OfflineVoiceModel.ENCODER).path,
                    decoder = File(dir, OfflineVoiceModel.DECODER).path,
                    joiner = File(dir, OfflineVoiceModel.JOINER).path,
                ),
                tokens = File(dir, OfflineVoiceModel.TOKENS).path,
                numThreads = 2,
            ),
            enableEndpoint = false,
            ruleFsts = numberRulesPath(),
        ),
    )
}
