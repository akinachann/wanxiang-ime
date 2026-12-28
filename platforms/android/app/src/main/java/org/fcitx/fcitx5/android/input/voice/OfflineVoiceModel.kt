/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.voice

import android.content.Context
import android.os.UserManager
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.channels.BufferOverflow
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.asSharedFlow
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import okhttp3.OkHttpClient
import org.apache.commons.compress.archivers.tar.TarArchiveInputStream
import org.apache.commons.compress.compressors.bzip2.BZip2CompressorInputStream
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.data.prefs.AppPrefs
import org.fcitx.fcitx5.android.data.prefs.ManagedPreferenceEnum
import org.fcitx.fcitx5.android.ui.main.update.DownloadFiles
import org.fcitx.fcitx5.android.ui.main.update.DownloadSpaceException
import org.fcitx.fcitx5.android.ui.main.update.InvalidAssetDownload
import org.fcitx.fcitx5.android.ui.main.update.ReleaseAsset
import org.fcitx.fcitx5.android.ui.main.update.ResumableAssetDownload
import timber.log.Timber
import java.io.File
import java.io.IOException
import java.nio.file.Files
import java.nio.file.StandardCopyOption.ATOMIC_MOVE
import java.util.UUID

internal enum class OfflineVoiceMode(
    override val stringRes: Int,
    val directoryName: String,
    downloadBytes: Long,
    sha256: String,
    val encoder: String,
    encoderBytes: Long,
    val decoder: String,
    val joiner: String,
) : ManagedPreferenceEnum {
    STREAMING(
        R.string.offline_voice_streaming,
        "sherpa-onnx-x-asr-480ms-streaming-zipformer-transducer-zh-en-punct-int8-2026-06-05",
        133_895_136,
        "fa5f63d618e5a01526e275a358bb7772e403f84808a4769fba52cffd8160bf74",
        "encoder.int8.onnx", 155_278_641, "decoder.onnx", "joiner.int8.onnx",
    ),
    UTTERANCE(
        R.string.offline_voice_utterance,
        "sherpa-onnx-x-asr-zipformer-transducer-zh-en-punct-int8-2026-06-03",
        136_396_739,
        "5d02c36d7b44e886b7c8f0d8e051f8713acab96c264bb6ef9e718be39a6a2224",
        "encoder-epoch-99-avg-1.int8.onnx", 161_015_713,
        "decoder-epoch-99-avg-1.onnx", "joiner-epoch-99-avg-1.int8.onnx",
    );

    val files = mapOf(
        encoder to encoderBytes,
        decoder to 11_309_084L,
        joiner to 2_581_422L,
        OfflineVoiceModel.TOKENS to 58_806L,
    )
    val installedBytes = files.values.sum()
    val mirrorUrl = "https://cnb.cool/amzxyz/rime-wanxiang/-/releases/download/model/$directoryName.tar.bz2"
    val asset = ReleaseAsset(
        name = "$directoryName.tar.bz2",
        browserDownloadUrl = "https://github.com/k2-fsa/sherpa-onnx/releases/download/asr-models/$directoryName.tar.bz2",
        sizeBytes = downloadBytes,
        sha256 = sha256,
    )

    companion object {
        const val PREFERENCE_KEY = "offline_voice_mode"
    }
}

internal object OfflineVoiceModel {
    const val TOKENS = "tokens.txt"
    private const val RETIRED_160_MS = "sherpa-onnx-x-asr-160ms-streaming-zipformer-transducer-zh-en-punct-int8-2026-06-05"
    private val modelLock = Mutex()
    private val modelChanges = MutableSharedFlow<Unit>(extraBufferCapacity = 1, onBufferOverflow = BufferOverflow.DROP_OLDEST)
    val changes = modelChanges.asSharedFlow()
    private val client by lazy { OkHttpClient.Builder().followSslRedirects(false).build() }

    fun selected() = AppPrefs.getInstance().keyboard.offlineVoiceMode.getValue()

    fun isUnlocked(context: Context): Boolean =
        context.getSystemService(UserManager::class.java)?.isUserUnlocked == true

    private fun root(context: Context) = File(context.noBackupFilesDir, "offline-voice")

    private fun modelDirectory(context: Context, mode: OfflineVoiceMode) = File(root(context), mode.directoryName)

    private fun isComplete(dir: File, mode: OfflineVoiceMode) = mode.files.all { (name, size) ->
        File(dir, name).let { it.isFile && it.length() == size }
    }

    fun installed(context: Context, mode: OfflineVoiceMode): File? {
        if (!isUnlocked(context)) return null
        return modelDirectory(context, mode).takeIf { isComplete(it, mode) }
    }

    /** Called on the recognizer worker so unloading and removing files are serialized with model loading. */
    suspend fun remove(
        context: Context,
        mode: OfflineVoiceMode,
        releaseIfIdle: () -> Boolean,
    ): Boolean = modelLock.withLock {
        check(isUnlocked(context))
        if (!releaseIfIdle()) return@withLock false
        val directory = modelDirectory(context, mode)
        try {
            if (directory.exists() && !directory.deleteRecursively()) {
                throw IOException("Cannot remove offline voice model")
            }
        } finally {
            modelChanges.tryEmit(Unit)
        }
        true
    }

    suspend fun install(
        context: Context,
        mode: OfflineVoiceMode,
        progress: (Int) -> Unit,
    ): Unit = withContext(Dispatchers.IO) {
        modelLock.withLock {
            check(isUnlocked(context))
            if (installed(context, mode) != null) return@withLock
            val root = root(context)
            val asset = mode.asset
            // One private checkpoint per source keeps their validators and partial bytes separate.
            val mirror = downloadFiles(root, mode.mirrorUrl)
            val upstream = downloadFiles(root, asset.browserDownloadUrl)
            val downloaded = try {
                download(mirror, mode.mirrorUrl, asset, progress)
                mirror
            } catch (error: DownloadSpaceException) {
                throw error
            } catch (_: IOException) {
                Timber.i("Offline voice mirror download failed, using upstream")
                download(upstream, asset.browserDownloadUrl, asset, progress)
                upstream
            }
            downloaded.locked {
                ensureActive()
                val stage = File(downloaded.directory, "unpacking")
                stage.deleteRecursively()
                check(stage.mkdir())
                try {
                    downloaded.requireSpace(mode.installedBytes)
                    unpack(downloaded.part, stage, mode) { ensureActive() }
                    ensureActive()
                    val destination = modelDirectory(context, mode)
                    if (!isComplete(destination, mode)) {
                        if (destination.exists() && !destination.deleteRecursively()) {
                            throw IOException("Cannot replace incomplete offline voice model")
                        }
                        Files.move(stage.toPath(), destination.toPath(), ATOMIC_MOVE)
                        modelChanges.tryEmit(Unit)
                    }
                    downloaded.removePrivateContent()
                } finally {
                    stage.deleteRecursively()
                }
            }
            if (!File(root, RETIRED_160_MS).deleteRecursively()) {
                Timber.w("Cleaning previous offline voice model failed")
            }
            runCatching {
                downloaded.removeEmptyDirectory()
                val unused = if (downloaded === mirror) upstream else mirror
                if (unused.directory.isDirectory) {
                    unused.tryLocked { unused.removePrivateContent() }
                    unused.removeEmptyDirectory()
                }
            }.onFailure { Timber.w(it, "Cleaning offline voice download staging") }
        }
    }

    private fun downloadFiles(root: File, url: String) =
        DownloadFiles(root, UUID.nameUUIDFromBytes(url.toByteArray(Charsets.UTF_8)))

    private suspend fun download(
        files: DownloadFiles,
        url: String,
        asset: ReleaseAsset,
        progress: (Int) -> Unit,
    ) =
        files.locked {
            try {
                ResumableAssetDownload.run(client, url, asset, files) {
                    progress((it.bytes * 100 / asset.sizeBytes).toInt().coerceIn(0, 100))
                }
            } catch (error: DownloadSpaceException) {
                throw error
            } catch (error: InvalidAssetDownload) {
                files.removePrivateContent()
                throw error
            }
        }

    private fun unpack(archive: File, stage: File, mode: OfflineVoiceMode, checkActive: () -> Unit) {
        val remaining = mode.files.toMutableMap()
        val prefix = mode.directoryName + "/"
        val buffer = ByteArray(64 * 1024)
        archive.inputStream().buffered().use { raw ->
            TarArchiveInputStream(BZip2CompressorInputStream(raw)).use { tar ->
                while (remaining.isNotEmpty()) {
                    checkActive()
                    val entry = tar.nextEntry ?: break
                    if (!entry.name.startsWith(prefix)) continue
                    val name = entry.name.removePrefix(prefix)
                    val size = mode.files[name] ?: continue
                    if (!entry.isFile || entry.size != size || remaining.remove(name) == null) {
                        throw IOException("Unexpected offline voice model file: $name")
                    }
                    File(stage, name).outputStream().use { output ->
                        while (true) {
                            checkActive()
                            val count = tar.read(buffer)
                            if (count < 0) break
                            output.write(buffer, 0, count)
                        }
                    }
                }
            }
        }
        if (!isComplete(stage, mode)) throw IOException("Missing offline voice model files: ${remaining.keys}")
    }
}
