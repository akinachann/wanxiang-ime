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

internal object OfflineVoiceModel {
    const val ENCODER = "encoder.int8.onnx"
    const val DECODER = "decoder.onnx"
    const val JOINER = "joiner.int8.onnx"
    const val TOKENS = "tokens.txt"

    private const val CHUNK_MS = 160
    const val TAIL_PADDING_MS = CHUNK_MS * 4
    private const val VERSION = "sherpa-onnx-x-asr-${CHUNK_MS}ms-streaming-zipformer-transducer-zh-en-punct-int8-2026-06-05"
    private const val PREVIOUS_VERSION = "sherpa-onnx-x-asr-480ms-streaming-zipformer-transducer-zh-en-punct-int8-2026-06-05"
    private const val ARCHIVE = "$VERSION.tar.bz2"
    private const val MIRROR = "https://cnb.cool/amzxyz/rime-wanxiang/-/releases/download/model/$ARCHIVE"
    private const val UPSTREAM = "https://github.com/k2-fsa/sherpa-onnx/releases/download/asr-models/$ARCHIVE"
    private val asset = ReleaseAsset(
        name = ARCHIVE,
        browserDownloadUrl = UPSTREAM,
        sizeBytes = 133_898_007,
        sha256 = "8a6fca056e1a342546edd78be4d50274e2c01898e7b8ae8fc336f6410319c399",
    )
    private val fileSizes = mapOf(
        ENCODER to 155_278_641L,
        DECODER to 11_309_084L,
        JOINER to 2_581_422L,
        TOKENS to 58_806L,
    )
    private val modelLock = Mutex()
    private val modelChanges = MutableSharedFlow<Unit>(extraBufferCapacity = 1, onBufferOverflow = BufferOverflow.DROP_OLDEST)
    val changes = modelChanges.asSharedFlow()
    val downloadBytes get() = asset.sizeBytes
    val installedBytes = fileSizes.values.sum()
    private val client by lazy { OkHttpClient.Builder().followSslRedirects(false).build() }

    fun isUnlocked(context: Context): Boolean =
        context.getSystemService(UserManager::class.java)?.isUserUnlocked == true

    private fun root(context: Context) = File(context.noBackupFilesDir, "offline-voice")

    private fun modelDirectory(context: Context) = File(root(context), VERSION)

    private fun isComplete(dir: File) = fileSizes.all { (name, size) ->
        File(dir, name).let { it.isFile && it.length() == size }
    }

    fun installed(context: Context): File? {
        if (!isUnlocked(context)) return null
        return modelDirectory(context).takeIf(::isComplete)
    }

    /** Called on the recognizer worker so unloading and removing files are serialized with model loading. */
    suspend fun remove(context: Context, releaseIfIdle: () -> Boolean): Boolean = modelLock.withLock {
        check(isUnlocked(context))
        if (!releaseIfIdle()) return@withLock false
        val directory = modelDirectory(context)
        try {
            if (directory.exists() && !directory.deleteRecursively()) {
                throw IOException("Cannot remove offline voice model")
            }
        } finally {
            modelChanges.tryEmit(Unit)
        }
        true
    }

    suspend fun install(context: Context, progress: (Int) -> Unit): Unit = withContext(Dispatchers.IO) {
        modelLock.withLock {
            check(isUnlocked(context))
            if (installed(context) != null) return@withLock
            val root = root(context)
            // One private checkpoint per source keeps their validators and partial bytes separate.
            val mirror = downloadFiles(root, MIRROR)
            val upstream = downloadFiles(root, UPSTREAM)
            val downloaded = try {
                download(mirror, MIRROR, progress)
                mirror
            } catch (error: DownloadSpaceException) {
                throw error
            } catch (_: IOException) {
                Timber.i("Offline voice mirror download failed, using upstream")
                download(upstream, UPSTREAM, progress)
                upstream
            }
            downloaded.locked {
                ensureActive()
                val stage = File(downloaded.directory, "unpacking")
                stage.deleteRecursively()
                check(stage.mkdir())
                try {
                    downloaded.requireSpace(installedBytes)
                    unpack(downloaded.part, stage) { ensureActive() }
                    ensureActive()
                    val destination = modelDirectory(context)
                    if (!isComplete(destination)) {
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
            if (!File(root, PREVIOUS_VERSION).deleteRecursively()) {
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

    private suspend fun download(files: DownloadFiles, url: String, progress: (Int) -> Unit) =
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

    private fun unpack(archive: File, stage: File, checkActive: () -> Unit) {
        val remaining = fileSizes.toMutableMap()
        val buffer = ByteArray(64 * 1024)
        archive.inputStream().buffered().use { raw ->
            TarArchiveInputStream(BZip2CompressorInputStream(raw)).use { tar ->
                while (remaining.isNotEmpty()) {
                    checkActive()
                    val entry = tar.nextEntry ?: break
                    val name = entry.name.substringAfter("$VERSION/", "")
                    val size = fileSizes[name] ?: continue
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
        if (!isComplete(stage)) throw IOException("Missing offline voice model files: ${remaining.keys}")
    }
}
