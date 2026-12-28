/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.voice

import android.content.Context
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.input.voice.js.JsVoiceProviders

/**
 * 设置页的首选列表与键盘内的选择弹窗必须给出同一份 ID。
 *
 * 只列「离线语音 / 外部 AIDL 语音服务（plugin:）」两类：离线语音是默认后端，
 * 不再提供「系统默认」项，也不列出系统里的第三方语音输入法（那是独立 IME）。
 */
internal object VoiceInputChoices {
    /** Id of the bundled offline engine entry. */
    const val OFFLINE_ID = "offline"

    /** 说点啥服务自报的名称里固定含有该标记，用于归一显示名，与包名/是否 Pro 无关。 */
    private const val SAY_SOMETHING_MARK = "说点啥"

    data class Entry(val id: String, val label: String, val source: String)

    fun list(context: Context): List<Entry> {
        val plugins = VoiceInputProviderManager.listProviders(context).map {
            Entry(
                it.id,
                pluginLabel(context, it.label.toString()),
                context.getString(
                    if (JsVoiceProviders.specOf(it.id) != null) R.string.voice_engine_javascript
                    else R.string.voice_engine_aidl,
                ),
            )
        }
        return listOf(
            Entry(OFFLINE_ID, context.getString(R.string.voice_engine_offline), context.getString(R.string.voice_engine_offline)),
        ) + plugins
    }

    /** 只按服务自报名称判断，不看包名：开源版/付费版/是否 Pro 走同一条分支。 */
    private fun pluginLabel(context: Context, serviceLabel: String): String =
        if (serviceLabel.contains(SAY_SOMETHING_MARK)) {
            context.getString(R.string.voice_engine_say_something_aidl)
        } else {
            serviceLabel
        }
}
