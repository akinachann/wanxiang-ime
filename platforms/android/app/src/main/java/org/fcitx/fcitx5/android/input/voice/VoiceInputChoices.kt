/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.voice

import android.content.Context
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.input.voice.js.JsVoiceProviders
import org.fcitx.fcitx5.android.utils.InputMethodUtil

/** The settings list and toolbar picker must offer the same provider IDs. */
internal object VoiceInputChoices {
    data class Entry(val id: String, val label: String, val source: String)

    fun list(context: Context): List<Entry> {
        val plugins = VoiceInputProviderManager.listProviders(context).map {
            when (it.id) {
                AsrkbVoiceInputProvider.ID, AsrkbVoiceInputProvider.FREE_ID -> Entry(
                    it.id,
                    context.getString(R.string.voice_engine_asrkb_aidl_label, it.label),
                    context.getString(R.string.voice_engine_asrkb_aidl_source),
                )
                else -> Entry(it.id, it.label.toString(), context.getString(
                    if (JsVoiceProviders.specOf(it.id) != null) R.string.voice_engine_javascript else R.string.voice_engine_plugin,
                ))
            }
        }
        val hasAsrkbAidl = plugins.any { AsrkbVoiceInputProvider.isBuiltInId(it.id) }
        val system = InputMethodUtil.listVoiceInputMethods()
            .filterNot { (info, _) -> hasAsrkbAidl && AsrkbVoiceInputProvider.isLegacyIme(info.id) }
            .map { (info, _) ->
                Entry(info.id, info.loadLabel(context.packageManager).toString(), context.getString(R.string.voice_engine_system))
            }
        return listOf(Entry("", context.getString(R.string.system_default), context.getString(R.string.voice_engine_system))) +
            system + plugins
    }
}
