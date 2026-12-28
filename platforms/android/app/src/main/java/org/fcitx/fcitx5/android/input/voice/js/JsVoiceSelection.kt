/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.voice.js

import kotlinx.coroutines.CancellationException
import org.fcitx.fcitx5.android.input.voice.VoiceInputProviderManager
import java.util.Locale

/** Absence of a selection always means local recognition, including upgrades from older pickers. */
internal object JsVoiceSelection {
    private const val SELECTED = "voice:selected"
    private fun savedKey(id: String) = "voice:saved:$id"
    private fun prefs() = JsVoiceSettingsStore.prefs()

    fun selected(): JsVoiceProviders.Spec? {
        val id = prefs().getString(SELECTED, null) ?: return null
        return JsVoiceProviders.specOf(id)?.takeIf { it.hasVoice &&
            prefs().contains(savedKey(id)) && JsVoiceHostPermissions.isApproved(id, it.hosts) }
    }

    suspend fun serviceCatalog(id: String, fields: List<JsVoiceField>, values: Map<String, String>) =
        if (fields.any { it.kind == JsVoiceField.KIND_SERVICE_SELECT && JsVoiceFields.isVisible(it, values) })
            JsVoiceServices.catalog(Locale.getDefault().toLanguageTag(), excludePluginId = id)
        else emptyList()

    /** Only saved, authorized services with a valid configuration belong in the picker. */
    suspend fun available(): List<JsVoiceProviders.Spec> = JsVoiceProviders.all().filter { ready(it) }

    /** Description runs with stub bindings only, without microphone or network privileges. */
    suspend fun ready(spec: JsVoiceProviders.Spec): Boolean {
        if (!spec.hasVoice || !prefs().contains(savedKey(spec.id))) return false
        return try {
            val fields = JsVoiceScript.describe(authorizedScript(spec), Locale.getDefault().toLanguageTag(), strict = true)
            val values = JsVoiceFields.currentValues(fields, JsVoiceSettingsStore.values(spec.id))
            val catalog = serviceCatalog(spec.id, fields, values)
            JsVoiceFields.invalidVoiceField(spec.id, fields, values, spec.hosts, catalog) {
                JsVoiceSettingsStore.hasSecret(spec.id, it)
            } == null
        } catch (e: CancellationException) {
            throw e
        } catch (_: Exception) {
            false
        }
    }

    fun authorizedScript(spec: JsVoiceProviders.Spec): String {
        val script = JsVoiceProviders.readScript(spec)
        check(spec.hasVoice && script.isNotBlank() &&
            JsVoiceHostPermissions.isApproved(spec.id, spec.hosts) &&
            prefs().getString(savedKey(spec.id), null) == JsVoicePluginStore.digest(script.toByteArray()))
        return script
    }

    suspend fun select(spec: JsVoiceProviders.Spec?): Boolean {
        if (spec != null && !ready(spec)) return false
        return synchronized(JsVoicePluginStore) {
            if (spec != null && runCatching { authorizedScript(spec) }.isFailure) return@synchronized false
            val previous = prefs().getString(SELECTED, null)
            val saved = commit(mapOf(SELECTED to spec?.id))
            if (saved && previous != null && previous != spec?.id) VoiceInputProviderManager.invalidateProvider(previous)
            saved
        }
    }

    /** Only called after confirmation of the exact plugin and host list in its settings screen. */
    fun save(
        spec: JsVoiceProviders.Spec,
        digest: String,
        fields: List<JsVoiceField>,
        values: Map<String, String>,
        secrets: Map<String, String>,
        catalog: List<JsServiceDescriptor>,
    ): Boolean {
        val id = spec.id
        if (!spec.hasVoice || spec.hosts.isEmpty() || JsVoiceProviders.specOf(id) !== spec) return false
        if (JsVoiceFields.invalidVoiceField(id, fields, values, spec.hosts, catalog) { key ->
                secrets[key]?.isNotBlank() ?: JsVoiceSettingsStore.hasSecret(id, key)
            } != null) return false
        val changes = mutableMapOf<String, String?>()
        for ((key, value) in secrets) {
            changes[JsVoiceSettingsStore.secretKey(id, key)] =
                if (value.isBlank()) null else JsVoiceSecretCrypto.encrypt(value) ?: return false
        }
        for ((key, value) in values) {
            if (JsVoiceFields.writable(fields, key)) changes[JsVoiceSettingsStore.valueKey(id, key)] = value
        }
        changes[savedKey(id)] = digest
        // Serialize against replacement/deletion, including an import completed while a dialog was open.
        return synchronized(JsVoicePluginStore) {
            val rawId = id.removePrefix(JsVoicePluginMeta.PROVIDER_ID_PREFIX)
            val record = JsVoicePluginStore.recordOf(rawId)
            if (spec.builtIn && record?.overridesBuiltIn == true) return@synchronized false
            if (!spec.builtIn && (record == null || record.overridesBuiltIn != spec.overridesBuiltIn ||
                    JsVoicePluginStore.scriptFile(rawId) != (spec.source as JsVoiceProviders.Source.Imported).file))
                return@synchronized false
            val script = JsVoiceProviders.readScript(spec)
            if (script.isBlank() || digest != JsVoicePluginStore.digest(script.toByteArray())) return@synchronized false
            val previous = JsVoiceHostPermissions.approvedHosts(id)
            try {
                JsVoiceHostPermissions.approve(id, previous + spec.hosts)
                if (commit(changes)) return@synchronized true
            } catch (_: Exception) {
                // A failed commit can still update the in-memory copy of SharedPreferences.
            }
            if (previous.isEmpty()) JsVoiceHostPermissions.revoke(id) else JsVoiceHostPermissions.approve(id, previous)
            false
        }
    }

    fun invalidate(id: String): Unit = synchronized(JsVoicePluginStore) {
        val changes = mutableMapOf<String, String?>()
        if (prefs().contains(savedKey(id))) changes[savedKey(id)] = null
        if (prefs().getString(SELECTED, null) == id) changes[SELECTED] = null
        if (changes.isNotEmpty()) {
            VoiceInputProviderManager.invalidateProvider(id)
            check(commit(changes))
        }
    }

    private fun commit(changes: Map<String, String?>): Boolean {
        val store = prefs()
        val old = changes.keys.associateWith { store.getString(it, null) }
        fun write(entries: Map<String, String?>) = store.edit().apply {
            for ((key, value) in entries) putString(key, value)
        }.commit()
        if (write(changes)) return true
        write(old)
        return false
    }
}
