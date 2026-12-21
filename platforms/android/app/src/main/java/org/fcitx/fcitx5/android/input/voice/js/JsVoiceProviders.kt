/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.voice.js

import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.utils.appContext
import java.io.File
import java.util.Locale

/** Source catalogue shared by JS tools, their settings, and callable services. */
internal object JsVoiceProviders {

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
        val source: Source,
        val builtIn: Boolean,
        /** 界面展示的来源：内置是 asset 名，导入是用户选中的文件名。 */
        val originName: String,
        val apps: List<JsPluginApp> = emptyList(),
        val overridesBuiltIn: Boolean = false,
    )

    private val lock = Any()
    private var cached: List<Spec>? = null
    private var cachedById: Map<String, Spec> = emptyMap()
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

    private fun importedSpecs(): List<Spec> = JsVoicePluginStore.list().filter { it.meta.apps.isNotEmpty() }.map { record ->
        Spec(
            id = record.meta.providerId,
            label = record.meta.displayName,
            version = record.meta.version,
            hosts = record.meta.hosts.toSet(),
            source = Source.Imported(JsVoicePluginStore.scriptFile(record.meta.id)),
            builtIn = false,
            originName = record.sourceName,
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
            source = Source.Asset("bundled/js-apps/$scriptName"),
            builtIn = true,
            originName = scriptName,
            apps = meta.apps.map { app ->
                asset.appLabelRes?.let { app.copy(label = appContext.getString(it)) } ?: app
            },
        )
    }

    private fun buildSpecs(): List<Spec> {
        val bundled = builtInAppSpecs()
        val imported = importedSpecs()
        val replacements = imported.filter { it.overridesBuiltIn }.associateBy(Spec::id)
        val bundledIds = bundled.map(Spec::id).toSet()
        return bundled.map { replacements[it.id] ?: it } + imported.filter { it.id !in bundledIds }
    }

    fun all(): List<Spec> = synchronized(lock) { cached ?: buildSpecs().also { cached = it; cachedById = it.associateBy(Spec::id) } }

    fun builtInIds(): Set<String> = (builtInAppSpecs()).map { it.id }.toSet()

    fun builtInSpecOf(pluginId: String): Spec? =
        (builtInAppSpecs()).firstOrNull { it.id == pluginId }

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

    @Synchronized
    fun reload() {
        synchronized(lock) { cached = null }
        JsVoiceServices.invalidate()
        JsApps.onPluginsChanged()
    }
}
