/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.voice.js

import okhttp3.OkHttpClient
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.utils.appContext
import java.io.File
import java.util.Locale
import java.util.concurrent.TimeUnit

/** Shared catalogue of voice services, text tools and imported overrides. */
internal object JsVoiceProviders {

    const val QWEN_ASR_ID = "js:qwen-asr"
    const val DOUBAO_ASR_ID = "js:doubao-asr"
    const val TENCENT_ASR_ID = "js:tencent-asr"

    /** 脚本正文的来源。内置读 asset，用户导入的读私有目录文件。 */
    internal sealed interface Source {
        class Asset(val path: String) : Source
        class Imported(val file: File) : Source
    }

    internal data class Spec(
        val id: String,
        val label: String,
        val version: String,
        val hosts: Set<String>,
        val sampleRate: Int,
        val source: Source,
        val builtIn: Boolean,
        /** 界面展示的来源：内置是 asset 名，导入是用户选中的文件名。 */
        val originName: String,
        val hasVoice: Boolean = false,
        val apps: List<JsPluginApp> = emptyList(),
        val overridesBuiltIn: Boolean = false,
    )

    private val lock = Any()
    private var cached: List<Spec>? = null
    private var cachedById: Map<String, Spec> = emptyMap()

    private val http: OkHttpClient by lazy {
        OkHttpClient.Builder()
            .followRedirects(false)
            .followSslRedirects(false)
            // flash 模式把整段音频 POST 上去等文本，默认 10s 读超时会在云端慢的时候先失败，
            // 而 Foxy 给 stop 回调的预算是 35s。
            .readTimeout(40, TimeUnit.SECONDS)
            .writeTimeout(20, TimeUnit.SECONDS)
            .build()
    }

    private data class BundledAppAsset(
        val baseName: String,
        val labelRes: Int? = null,
        val appLabelRes: Int? = null,
    )

    /** Explicit order keeps the default assistant stable and makes every shipped script auditable. */
    private val bundledAppAssets = listOf(
        BundledAppAsset("llm-assistant", R.string.ai_assistant, R.string.ai_assistant),
        BundledAppAsset(
            "youdao-free-translate",
            R.string.youdao_free_translate,
            R.string.youdao_free_translate,
        ),
        BundledAppAsset(
            "bilibili-translate",
            R.string.bilibili_translate,
            R.string.bilibili_translate,
        ),
    )

    private fun builtInSpecs(): List<Spec> = listOf(
        Spec(
            id = QWEN_ASR_ID,
            label = appContext.getString(R.string.js_voice_provider_qwen_asr),
            version = "1.8.0",
            hosts = setOf(
                "dashscope.aliyuncs.com",
                "maas.qianwenaiapi.com",
                "cn-beijing.maas.qianwenaiapi.com",
            ),
            sampleRate = 16000,
            hasVoice = true,
            source = Source.Asset("bundled/js-voice/qwen-asr.js"),
            builtIn = true,
            originName = "qwen-asr.js",
        ),
        Spec(
            id = DOUBAO_ASR_ID,
            label = appContext.getString(R.string.js_voice_provider_doubao_asr),
            version = "1.2.0",
            // 火山引擎语音识别只开这两个口子：bigmodel_async（流式）与 bigmodel_nostream（单次）。
            hosts = setOf("openspeech.bytedance.com"),
            sampleRate = 16000,
            hasVoice = true,
            source = Source.Asset("bundled/js-voice/doubao-asr.js"),
            builtIn = true,
            originName = "doubao-asr.js",
        ),
        Spec(
            id = TENCENT_ASR_ID,
            label = appContext.getString(R.string.js_voice_provider_tencent_asr),
            version = "1.2.0",
            hosts = setOf("asr.cloud.tencent.com"),
            sampleRate = 16000,
            hasVoice = true,
            source = Source.Asset("bundled/js-voice/tencent-asr.js"),
            builtIn = true,
            originName = "tencent-asr.js",
        ),
    )

    private fun importedSpecs(): List<Spec> = JsVoicePluginStore.list().filter {
        it.meta.voiceAsr != null || it.meta.apps.isNotEmpty()
    }.map { record ->
        Spec(
            id = record.meta.providerId,
            label = record.meta.displayName,
            version = record.meta.version,
            hosts = record.meta.hosts.toSet(),
            sampleRate = record.meta.sampleRate,
            source = Source.Imported(JsVoicePluginStore.scriptFile(record.meta.id)),
            builtIn = false,
            originName = record.sourceName,
            hasVoice = record.meta.voiceAsr != null,
            apps = record.meta.apps,
            overridesBuiltIn = record.overridesBuiltIn,
        )
    }

    // A previously imported plugin can become bundled. Its old file stays inactive unless the
    // user explicitly replaces the bundled source from that plugin's settings.
    private fun builtInAppSpecs(): List<Spec> = bundledAppAssets.map { asset ->
        val manifestPath = "bundled/js-apps/${asset.baseName}.json"
        val meta = appContext.assets.open(manifestPath).bufferedReader().use {
            requireNotNull(JsVoicePluginMeta.parse(it.readText())) {
                "Invalid bundled JS App manifest: $manifestPath"
            }
        }
        require(meta.id == asset.baseName) {
            "Bundled JS App ID ${meta.id} does not match asset ${asset.baseName}"
        }
        require(meta.apps.isNotEmpty()) { "Bundled JS App ${meta.id} has no apps" }
        val scriptName = "${asset.baseName}.js"
        Spec(
            id = meta.providerId,
            label = asset.labelRes?.let { appContext.getString(it) } ?: meta.displayName,
            version = meta.version,
            hosts = meta.hosts.toSet(),
            sampleRate = meta.sampleRate,
            source = Source.Asset("bundled/js-apps/$scriptName"),
            builtIn = true,
            originName = scriptName,
            hasVoice = meta.voiceAsr != null,
            apps = meta.apps.map { app ->
                asset.appLabelRes?.let { app.copy(label = appContext.getString(it)) } ?: app
            },
        )
    }

    private fun buildSpecs(): List<Spec> {
        val bundled = builtInSpecs() + builtInAppSpecs()
        val imported = importedSpecs()
        val replacements = imported.filter { it.overridesBuiltIn }.associateBy(Spec::id)
        val bundledIds = bundled.map(Spec::id).toSet()
        return bundled.map { replacements[it.id] ?: it } + imported.filter { it.id !in bundledIds }
    }

    fun all(): List<Spec> = synchronized(lock) { cached ?: buildSpecs().also { cached = it; cachedById = it.associateBy(Spec::id) } }

    fun builtInIds(): Set<String> = (builtInSpecs() + builtInAppSpecs()).map { it.id }.toSet()

    fun builtInSpecOf(pluginId: String): Spec? =
        (builtInSpecs() + builtInAppSpecs()).firstOrNull { it.id == pluginId }

    fun isBuiltInId(pluginId: String): Boolean = builtInSpecOf(pluginId) != null

    fun specOf(pluginId: String): Spec? = synchronized(lock) {
        all()
        cachedById[pluginId]
    }

    fun readScript(spec: Spec): String = when (val source = spec.source) {
        is Source.Asset -> appContext.assets.open(source.path).bufferedReader().use { it.readText() }
        is Source.Imported -> if (source.file.isFile) source.file.readText() else ""
    }

    /** 读取插件声明的设置项；设置页与会话共用这一份声明。 */
    suspend fun describe(pluginId: String, locale: String = Locale.getDefault().toLanguageTag()): List<JsVoiceField> {
        val spec = specOf(pluginId) ?: return emptyList()
        return JsVoiceScript.describe(readScript(spec), locale)
    }

    // Load the local runtime and the shared client once. Do not execute plugins, read keys,
    // resolve hosts, open sockets, or retain a live JavaScript context before a voice hold.
    private val voiceRuntimeReady by lazy {
        JsVoiceRuntime.create().close()
        http
        Unit
    }

    fun prewarm() {
        voiceRuntimeReady
    }

    fun backend(spec: Spec): JsVoiceInputProvider {
        require(spec.hasVoice)
        return JsVoiceInputProvider(
            pluginId = spec.id,
            scriptSource = { JsVoiceSelection.authorizedScript(spec) },
            declaredHosts = spec.hosts,
            declaredSampleRate = spec.sampleRate,
            locale = Locale.getDefault().toLanguageTag(),
            http = http,
        )
    }

    @Synchronized
    fun reload() {
        synchronized(lock) { cached = null; cachedById = emptyMap() }
        JsVoiceServices.invalidate()
        JsApps.onPluginsChanged()
    }
}
