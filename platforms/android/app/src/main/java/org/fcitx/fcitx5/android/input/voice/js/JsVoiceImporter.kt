/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.voice.js

import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.TimeoutCancellationException
import kotlinx.serialization.json.JsonPrimitive

/** 一次导入识别的结果。失败原因用枚举而不是字符串，界面据此给出可翻译的说明。 */
internal sealed interface JsVoiceImportResult {

    data class Success(
        val meta: JsVoicePluginMeta,
        val fieldCount: Int,
        /** 已有同名导入插件，保存会覆盖它（设置与密钥保留）。 */
        val replacesExisting: Boolean,
    ) : JsVoiceImportResult

    data class Failure(
        val reason: Reason,
        /** 具体细节（脚本抛错信息、非法 id、被拒域名等），拼进提示里。 */
        val detail: String = "",
    ) : JsVoiceImportResult {
        enum class Reason {
            TOO_LARGE,
            LOAD_FAILED,
            NO_PLUGIN,
            NO_APP_FEATURE,
            INVALID_ID,
            RESERVED_ID,
            TARGET_MISMATCH,
            INCOMPATIBLE_TARGET,
        }
    }
}

/**
 * 导入策略：**不依赖 Android、不依赖 JS 引擎**的纯判定。
 *
 * 抽出来的理由和 [JsVoiceInvoker] 一样：单测必须能直接喂一份 meta 就验证「什么算合格插件」，
 * 而不是每次去起一个 QuickJS。
 */
internal object JsVoiceImportPolicy {

    fun validate(
        meta: JsVoicePluginMeta,
        builtInIds: Set<String>,
        target: JsVoiceProviders.Spec? = null,
    ): JsVoiceImportResult.Failure.Reason? {
        if (!JsVoicePluginMeta.isValidId(meta.id)) {
            return JsVoiceImportResult.Failure.Reason.INVALID_ID
        }
        if (target != null && meta.providerId != target.id) {
            return JsVoiceImportResult.Failure.Reason.TARGET_MISMATCH
        }
        if (target == null && meta.providerId in builtInIds) {
            return JsVoiceImportResult.Failure.Reason.RESERVED_ID
        }
        val protectedTarget = target?.takeIf { it.builtIn || it.overridesBuiltIn }
        if (protectedTarget != null &&
            protectedTarget.apps.any { oldApp -> meta.apps.none { it.id == oldApp.id } }) {
            return JsVoiceImportResult.Failure.Reason.INCOMPATIBLE_TARGET
        }
        if (meta.apps.isEmpty()) return JsVoiceImportResult.Failure.Reason.NO_APP_FEATURE
        return null
    }
}

internal object JsVoiceImporter {

    suspend fun inspect(
        script: String,
        locale: String,
        builtInIds: Set<String>,
        importedIds: Set<String> = emptySet(),
        targetPluginId: String? = null,
        targetSpec: JsVoiceProviders.Spec? = null,
        existingImportedSpecs: Map<String, JsVoiceProviders.Spec> = emptyMap(),
    ): JsVoiceImportResult {
        val size = script.toByteArray(Charsets.UTF_8).size
        if (size > JsVoicePluginMeta.MAX_SCRIPT_BYTES) {
            return JsVoiceImportResult.Failure(
                JsVoiceImportResult.Failure.Reason.TOO_LARGE,
                size.toString(),
            )
        }
        val js = JsVoiceRuntime.create()
        return try {
            JsVoiceStubNatives.install(js, locale)
            runCatching { JsVoiceRuntime.initialize(js, JsVoicePrelude.SOURCE + "\n" + script) }
                .getOrElse { error ->
                    if (error is CancellationException && error !is TimeoutCancellationException) throw error
                    return JsVoiceImportResult.Failure(
                        JsVoiceImportResult.Failure.Reason.LOAD_FAILED,
                        error.message.orEmpty(),
                    )
                }
            val meta = JsVoicePluginMeta.parse(js.evaluate<String>("__meta()"))
                ?: return JsVoiceImportResult.Failure(JsVoiceImportResult.Failure.Reason.NO_PLUGIN)
            if (meta.id.isBlank()) {
                return JsVoiceImportResult.Failure(JsVoiceImportResult.Failure.Reason.NO_PLUGIN)
            }
            val target = if (targetPluginId != null) {
                if (meta.providerId != targetPluginId) {
                    return JsVoiceImportResult.Failure(JsVoiceImportResult.Failure.Reason.TARGET_MISMATCH, meta.providerId)
                }
                // A bundled ID is governed by its APK contract even while a custom replacement
                // is active. Otherwise apps added only by custom v1 would become mandatory and
                // custom v2 could never remove them again.
                (targetSpec ?: JsVoiceProviders.builtInSpecOf(targetPluginId)
                    ?: JsVoiceProviders.specOf(targetPluginId))?.takeIf { it.id == targetPluginId }
                    ?: return JsVoiceImportResult.Failure(JsVoiceImportResult.Failure.Reason.INCOMPATIBLE_TARGET)
            } else if (meta.id in importedIds && meta.providerId !in builtInIds) {
                existingImportedSpecs[meta.providerId]
            } else {
                null
            }
            JsVoiceImportPolicy.validate(meta, builtInIds, target)?.let { reason ->
                val detail = if (reason == JsVoiceImportResult.Failure.Reason.INVALID_ID) meta.id
                    else meta.rejectedHosts.joinToString(", ")
                return JsVoiceImportResult.Failure(reason, detail)
            }
            // 字段数只是给用户看的「这个插件要填几项」；解析失败不算导入失败——
            // 设置页打不开字段是插件自己的问题，不该拦住导入。
            val fieldCount = runCatching {
                JsVoiceFields.parse(js.evaluate<String>("__describe(" + JsonPrimitive(locale) + ")")).size
            }.getOrElse { if (it is CancellationException) throw it else 0 }
            JsVoiceImportResult.Success(
                meta = meta,
                fieldCount = fieldCount,
                replacesExisting = target != null || meta.id in importedIds,
            )
        } catch (error: Exception) {
            if (error is CancellationException && error !is TimeoutCancellationException) throw error
            JsVoiceImportResult.Failure(JsVoiceImportResult.Failure.Reason.LOAD_FAILED, error.message.orEmpty())
        } finally {
            runCatching { js.close() }
        }
    }
}
