/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 * SPDX-FileCopyrightText: Copyright 2021-2023 Fcitx5 for Android Contributors
 */
package org.fcitx.fcitx5.android.core

import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.flow.StateFlow
import org.fcitx.fcitx5.android.data.RimeUserDictionaryOperation
import org.fcitx.fcitx5.android.data.RimeUserDictionaryState

internal class RimeUserDataSyncDeferred : Exception()

/** Client API for the Rime backend. Native operations run on the engine owner. */
interface FcitxAPI {

    enum class AddonDep {
        Required,
        Optional
    }

    /**
     * Subscribe this flow to receive event sent from fcitx
     */
    val eventFlow: SharedFlow<FcitxEvent<*>>

    /** Published only after deployment, workspace activation or startup, not sync or input events. */
    val schemeConfigurationRevision: StateFlow<Long>? get() = null

    /** True during startup or maintenance until the editor can use a Rime binding again. */
    val deploymentInputFallback: StateFlow<Boolean>? get() = null

    /** Synchronous invalidation prevents queued results reaching a different editor. */
    fun invalidateInputSession(): Long = 0
    val inputSession: Long get() = 0
    val candidateActionContext: CandidateActionContext get() = CandidateActionContext(inputSession, 0)
    val candidateTabActionContext: CandidateTabActionContext get() = CandidateTabActionContext(inputSession, 0)
    val acceptsInput: Boolean get() = true
    suspend fun startInputSession(generation: Long, program: String) {}

    val isReady: Boolean

    val inputMethodEntryCached: InputMethodEntry

    /** Enabled schemes in Rime order. The selected ID is in [inputMethodEntryCached]. */
    val rimeSchemasCached: List<RimeSchema>

    suspend fun selectRimeSchema(schemaId: String, expectedInputSession: Long): Boolean

    suspend fun readRimeRuntimeSettings(schemaId: String): List<RimeRuntimeSetting>

    /** Save and read back the changed setting on the engine owner. */
    suspend fun saveRimeRuntimeSetting(
        target: RimeRuntimeSettingTarget,
        values: List<String>,
    ): RimeRuntimeSetting

    val statusAreaActionsCached: Array<Action>

    val clientPreeditCached: FormattedText

    val inputPanelCached: FcitxEvent.InputPanelEvent.Data

    /** A visible preedit frame has presented this transient hint; stale IDs are ignored. */
    suspend fun statusHintPresented(hintId: Long, frameUptimeMillis: Long) {}

    fun setLogRule(verbose: Boolean)

    fun getAddonReverseDependencies(addon: String): List<Pair<String, AddonDep>>

    fun translate(str: String, domain: String = "fcitx5"): String

    suspend fun save()

    /**
     * Return the sync root used by the active Rime deployment. This is owned by librime because
     * `installation.yaml` may override the default location.
     */
    suspend fun userDataSyncDirectory(): String? = null

    /**
     * Run Rime's user-dictionary sync and return the exact root it wrote to.
     * An idle-only request defers before changing an active input session.
     */
    suspend fun synchronizeUserDataAndGetDirectory(whenIdle: Boolean = false): String? = null

    suspend fun userDictionaryState(): RimeUserDictionaryState? = null

    suspend fun userDictionaryOperation(
        state: RimeUserDictionaryState,
        operation: RimeUserDictionaryOperation,
        dictionary: String,
        snapshot: String = ""
    ): Int = error("User dictionaries are unavailable")

    suspend fun changeUserDictionarySyncId(
        state: RimeUserDictionaryState,
        replacement: String
    ): Unit = error("User dictionaries are unavailable")

    /**
     * Save the input method profile and non-Rime addon state.
     *
     * Settings activity uses this so leaving settings does not trigger Rime's
     * user-data synchronization. Full [save] remains available for backup and
     * export paths that explicitly request Rime user-data synchronization.
     */
    suspend fun saveNonRimeState()

    /** Redeploy the active Rime working directory; never used for frontend-only settings. */
    suspend fun redeployRime()

    suspend fun sendKey(key: String, states: UInt = 0u, code: Int = 0, up: Boolean = false, timestamp: Int = -1)

    suspend fun sendKey(c: Char, states: UInt = 0u, code: Int = 0, up: Boolean = false, timestamp: Int = -1)

    suspend fun sendKey(sym: Int, states: UInt = 0u, code: Int = 0, up: Boolean = false, timestamp: Int = -1)

    suspend fun sendKey(sym: KeySym, states: KeyStates, code: Int = 0, up: Boolean = false, timestamp: Int = -1)

    suspend fun select(idx: Int): Boolean
    suspend fun selectGlobal(idx: Int): Boolean = select(idx)
    suspend fun selectCandidateIfCurrent(idx: Int, global: Boolean, expected: CandidateActionContext): Boolean {
        if (idx < 0 || candidateActionContext != expected) return false
        return if (global) selectGlobal(idx) else select(idx)
    }
    suspend fun triggerGlobalCandidateAction(idx: Int, actionIdx: Int) = triggerCandidateAction(idx, actionIdx)
    suspend fun isEmpty(): Boolean
    suspend fun reset()
    /** [position] counts Unicode code points in the displayed client preedit. */
    suspend fun moveCursor(position: Int)
    suspend fun moveCursorIfCurrent(position: Int, expectedSession: Long, expectedPreedit: String): Boolean {
        if (inputSession != expectedSession || clientPreeditCached.toString() != expectedPreedit) return false
        moveCursor(position)
        return true
    }

    suspend fun enabledIme(): Array<InputMethodEntry>

    suspend fun toggleIme()
    suspend fun activateIme(ime: String)

    suspend fun currentIme(): InputMethodEntry

    suspend fun getGlobalConfig(): RawConfig

    suspend fun setGlobalConfig(config: RawConfig)

    suspend fun getAddonConfig(addon: String): RawConfig

    suspend fun setAddonConfig(addon: String, config: RawConfig)

    suspend fun getAddonSubConfig(addon: String, path: String): RawConfig

    suspend fun setAddonSubConfig(addon: String, path: String, config: RawConfig = RawConfig())

    suspend fun getImConfig(key: String): RawConfig

    suspend fun setImConfig(key: String, config: RawConfig)

    suspend fun addons(): Array<AddonInfo>
    suspend fun setAddonState(name: Array<String>, state: BooleanArray)

    suspend fun focus(focus: Boolean = true)
    suspend fun focusOutIn()
    suspend fun activate(uid: Int, pkgName: String)
    suspend fun deactivate(uid: Int)
    suspend fun setCapFlags(flags: CapabilityFlags)

    suspend fun statusArea(): Array<Action>

    suspend fun activateAction(id: Int)

    /**
     * Toggle one Rime engine option in the current input session.
     *
     * This does not change a scheme's deployment configuration or custom patch.
     * Returns false when no session is active or the engine rejects the option.
     */
    suspend fun setRimeOption(name: String, enabled: Boolean): Boolean = false
    suspend fun supportsSchemaSwitchSelection(): Boolean = false

    suspend fun getCandidates(offset: Int, limit: Int): Array<CandidateWord>

    suspend fun getCandidateActions(
        idx: Int, global: Boolean, expected: CandidateActionContext
    ): Array<CandidateAction>
    suspend fun triggerCandidateAction(idx: Int, actionIdx: Int)

    suspend fun triggerCandidateActionIfCurrent(
        idx: Int, actionIdx: Int, global: Boolean, expected: CandidateActionContext
    ): Boolean {
        if (idx < 0 || candidateActionContext != expected) return false
        if (global) triggerGlobalCandidateAction(idx, actionIdx) else triggerCandidateAction(idx, actionIdx)
        return true
    }

    suspend fun setCandidatePagingMode(mode: Int)
    suspend fun offsetCandidatePage(delta: Int)

    suspend fun triggerCandidateListTabAction(id: Int)

    suspend fun triggerCandidateListTabActionIfCurrent(target: CandidateTabActionTarget): Boolean {
        if (target.id < 0 || candidateTabActionContext != target.context) return false
        triggerCandidateListTabAction(target.id)
        return true
    }

}
