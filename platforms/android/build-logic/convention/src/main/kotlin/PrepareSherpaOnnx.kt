/* SPDX-License-Identifier: LGPL-2.1-or-later */
import org.gradle.api.DefaultTask
import org.gradle.api.file.RegularFileProperty
import org.gradle.api.provider.Property
import org.gradle.api.tasks.CacheableTask
import org.gradle.api.tasks.Input
import org.gradle.api.tasks.OutputFile
import org.gradle.api.tasks.TaskAction
import java.net.URI
import java.nio.file.Files
import java.nio.file.StandardCopyOption.ATOMIC_MOVE
import java.nio.file.StandardCopyOption.REPLACE_EXISTING

@CacheableTask
abstract class PrepareSherpaOnnx : DefaultTask() {
    @get:Input abstract val url: Property<String>
    @get:Input abstract val sha256: Property<String>
    @get:OutputFile abstract val archive: RegularFileProperty

    @TaskAction
    fun prepare() {
        val aar = archive.get().asFile
        if (aar.isFile && RimeSdkArchive.sha256(aar) == sha256.get()) return
        aar.parentFile.mkdirs()
        val temporary = Files.createTempFile(aar.parentFile.toPath(), "sherpa-onnx-", ".part")
        try {
            val connection = URI(url.get()).toURL().openConnection().apply {
                connectTimeout = 30_000
                readTimeout = 120_000
            }
            connection.getInputStream().buffered().use { input ->
                Files.newOutputStream(temporary).buffered().use { output -> input.copyTo(output) }
            }
            check(RimeSdkArchive.sha256(temporary.toFile()) == sha256.get()) {
                "Downloaded sherpa-onnx Android AAR checksum mismatch"
            }
            Files.move(temporary, aar.toPath(), ATOMIC_MOVE, REPLACE_EXISTING)
        } finally {
            Files.deleteIfExists(temporary)
        }
    }
}
