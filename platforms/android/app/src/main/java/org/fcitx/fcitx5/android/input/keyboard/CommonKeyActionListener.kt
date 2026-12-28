/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 * SPDX-FileCopyrightText: Copyright 2021-2024 Fcitx5 for Android Contributors
 */

package org.fcitx.fcitx5.android.input.keyboard
import androidx.core.content.ContextCompat
import androidx.lifecycle.lifecycleScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import org.fcitx.fcitx5.android.core.FcitxAPI
import org.fcitx.fcitx5.android.core.FcitxKeyMapping
import org.fcitx.fcitx5.android.data.prefs.AppPrefs
import org.fcitx.fcitx5.android.input.EditorSessionTracker
import org.fcitx.fcitx5.android.input.broadcast.PreeditEmptyStateComponent
import org.fcitx.fcitx5.android.input.candidates.horizontal.HorizontalCandidateComponent
import org.fcitx.fcitx5.android.input.dependency.inputMethodService
import org.fcitx.fcitx5.android.input.keyboard.CommonKeyActionListener.BackspaceSwipeState.Reset
import org.fcitx.fcitx5.android.input.keyboard.CommonKeyActionListener.BackspaceSwipeState.Selection
import org.fcitx.fcitx5.android.input.keyboard.CommonKeyActionListener.BackspaceSwipeState.Stopped
import org.fcitx.fcitx5.android.input.keyboard.KeyAction.CommitAction
import org.fcitx.fcitx5.android.input.keyboard.KeyAction.DeleteSelectionAction
import org.fcitx.fcitx5.android.input.keyboard.KeyAction.FcitxKeyAction
import org.fcitx.fcitx5.android.input.keyboard.KeyAction.LangSwitchAction
import org.fcitx.fcitx5.android.input.keyboard.KeyAction.MoveSelectionAction
import org.fcitx.fcitx5.android.input.keyboard.KeyAction.PickerSwitchAction
import org.fcitx.fcitx5.android.input.keyboard.KeyAction.ShowInputMethodPickerAction
import org.fcitx.fcitx5.android.input.keyboard.KeyAction.SymAction
import org.fcitx.fcitx5.android.input.keyboard.KeyAction.VoiceInputHoldEnd
import org.fcitx.fcitx5.android.input.keyboard.KeyAction.VoiceInputHoldStart
import org.fcitx.fcitx5.android.input.picker.PickerWindow
import org.fcitx.fcitx5.android.input.voice.VoiceInputProviderManager
import org.fcitx.fcitx5.android.utils.InputMethodUtil
import org.fcitx.fcitx5.android.input.wm.InputWindowManager
import org.mechdancer.dependency.Dependent
import org.fcitx.fcitx5.android.input.dependency.InputUniqueComponent
import org.mechdancer.dependency.manager.ManagedHandler
import org.mechdancer.dependency.manager.managedHandler
import org.mechdancer.dependency.manager.must

class CommonKeyActionListener :
    InputUniqueComponent<CommonKeyActionListener>(CommonKeyActionListener::class), Dependent, ManagedHandler by managedHandler() {

    enum class BackspaceSwipeState {
        Stopped, Selection, Reset
    }

    private val service by manager.inputMethodService()
    private val preeditState: PreeditEmptyStateComponent by manager.must()
    private val horizontalCandidate: HorizontalCandidateComponent by manager.must()
    private val windowManager: InputWindowManager by manager.must()

    private var lastPickerType by AppPrefs.getInstance().internal.lastPickerType

    private var backspaceSwipeState = Stopped

    // there should be a new fcitx API for this
    /**
     * Commit whatever is being composed before a key that inserts its own text.
     *
     * Only an *active composition* is committed. Two problems with keying off the candidate
     * list instead:
     * - it was read as `horizontalCandidate.adapter.total`, a RecyclerView adapter, from the
     *   fcitx dispatcher — a cross-thread read of state the main thread updates;
     * - in prediction mode the preedit is empty while candidates are still shown (predictions
     *   for the *previous* commit), so a symbol / quick phrase / unicode key selected one of
     *   them and inserted a word the user never typed.
     *
     * Both go away by asking only about the preedit, which this thread already has cached.
     */
    private suspend fun FcitxAPI.commitAndReset() {
        val composing = clientPreeditCached.isNotEmpty() || inputPanelCached.preedit.isNotEmpty()
        if (inputMethodEntryCached.languageCode.startsWith("zh")) {
            // Chinese: commit the composition by selecting the first candidate.
            if (composing) select(0)
        } else {
            // Other languages: commit preedit as-is
            service.finishComposing()
        }
        reset()
    }

    /** Picker acceptance drives recent history and the unlocked symbol panel's return. */
    internal fun commitPickerText(
        text: String,
        editor: EditorSessionTracker.Token,
        onResult: (Boolean) -> Unit
    ) {
        if (!editor.isCurrent()) {
            onResult(false)
            return
        }
        service.backspaceBoundaryGuard.onUserKeyAction()
        if (service.commitKeyboardTextDuringDeployment(text, onResult)) return

        var accepted = false
        service.postFcitxJob("picker-commit", Dispatchers.Main.immediate) {
            if (!editor.isCurrent()) return@postFcitxJob
            commitAndReset()
            accepted = editor.isCurrent() && service.requestKeyboardTextCommit(text)
        }.invokeOnCompletion {
            service.lifecycleScope.launch { onResult(accepted) }
        }
    }

    val listener by lazy {
        KeyActionListener { action, _ ->
            // 退格边界保护：任何"非退格按键"的用户动作都表示当前退格按住序列已经结束。
            // 关键来源是退格键抬起时键盘发出的 DeleteSelectionAction
            // （BaseKeyboard 的 BackspaceKey 手势 Up 分支），以及其它任何键、
            // 上屏宏、语言切换等动作。以下两类不算结束信号：
            // - 退格键自身的按下/重复（SymAction(FcitxKey_BackSpace)）——长按期间
            //   正是靠它们持续被吞；
            // - MoveSelectionAction：那是手指在键上横向滑动（可能正是同一个按着退格的
            //   手指在滑），属于按住过程中的移动，不是抬起。
            val keepsProtection = when (action) {
                is SymAction -> action.sym.sym == FcitxKeyMapping.FcitxKey_BackSpace
                is MoveSelectionAction -> true
                else -> false
            }
            if (!keepsProtection) {
                service.backspaceBoundaryGuard.onUserKeyAction()
            }
            when (action) {
                is FcitxKeyAction -> service.sendKeyboardKey(action.act, action.states, action.code, action.up)
                is SymAction -> service.sendKeyboardKey(action.sym, action.states)
                is CommitAction -> if (!service.commitKeyboardTextDuringDeployment(action.text)) {
                    service.postFcitxJob {
                        commitAndReset()
                        service.lifecycleScope.launch { service.commitText(action.text) }
                    }
                }
                is LangSwitchAction -> service.toggleKeyboardLanguage()
                is ShowInputMethodPickerAction -> InputMethodUtil.showPicker()
                is MoveSelectionAction -> {
                    when (backspaceSwipeState) {
                        Stopped -> {
                            backspaceSwipeState = if (
                                preeditState.isEmpty &&
                                // Predictions can remain after a panel edit was committed. They
                                // must not prevent selecting/deleting the local editor's text.
                                (service.jsAppInputConnection != null || horizontalCandidate.adapter.total <= 0)
                            ) {
                                service.applySelectionOffset(action.start, action.end)
                                Selection
                            } else {
                                Reset
                            }
                        }
                        Selection -> {
                            service.applySelectionOffset(action.start, action.end)
                        }
                        Reset -> {}
                    }
                }
                is DeleteSelectionAction -> {
                    when (backspaceSwipeState) {
                        Stopped -> {}
                        Selection -> service.deleteSelection()
                        Reset -> if (action.totalCnt < 0) { // swipe left
                            service.postFcitxJob { reset() }
                        }
                    }
                    backspaceSwipeState = Stopped
                }
                is PickerSwitchAction -> {
                    // update lastSymbolType only when specified explicitly
                    val key = action.key?.also { k -> lastPickerType = k.name }
                        // 用 ofName 而不是 valueOf：存量用户偏好里可能存着旧名
                        // Emoticon（颜文字面板改名前），valueOf 会抛异常并静默退回 Emoji。
                        ?: PickerWindow.Key.ofName(lastPickerType)
                        ?: PickerWindow.Key.Emoji
                    ContextCompat.getMainExecutor(service).execute {
                        (windowManager.getEssentialWindow(KeyboardWindow) as? KeyboardWindow)
                            ?.prepareCompanionKeyboardHeightPercentOverride()
                        windowManager.attachWindow(key)
                    }
                }
                is VoiceInputHoldStart ->
                    VoiceInputProviderManager.startVoiceHold(service, action.press)
                is VoiceInputHoldEnd ->
                    VoiceInputProviderManager.endVoiceHold(service, action.press, action.cancelled)
                else -> {}
            }
        }
    }
}
