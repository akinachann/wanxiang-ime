/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 * SPDX-FileCopyrightText: Copyright 2024-2025 Fcitx5 for Android Contributors
 */

package org.fcitx.fcitx5.android.input

import android.view.MotionEvent
import android.view.View
import android.view.inputmethod.EditorInfo
import org.fcitx.fcitx5.android.data.prefs.AppPrefs
import org.fcitx.fcitx5.android.input.candidates.floating.FloatingCandidatesMode
import org.fcitx.fcitx5.android.utils.isTypeNull

class InputDeviceManager(
    private val onChange: (Boolean) -> Unit,
    private val floatingModeProvider: () -> FloatingCandidatesMode
) {

    private var inputView: InputView? = null
    private var candidatesView: CandidatesView? = null

    private val prefersHorizontalCandidateBar: Boolean
        get() = AppPrefs.getInstance().candidates.physicalKeyboardHorizontalCandidateBar.getValue()

    val isPhysicalCandidateBarMode: Boolean
        get() = !isVirtualKeyboard && prefersHorizontalCandidateBar

    private fun setupInputViewEvents(isVirtual: Boolean) {
        val iv = inputView ?: return
        val floatingMode = floatingModeProvider()
        val useFloatingAlways = floatingMode == FloatingCandidatesMode.Always
        val useHorizontalCandidateBar = !isVirtual && prefersHorizontalCandidateBar

        // InputView should always handle Fcitx events to broadcast to components like HorizontalCandidateComponent
        // For "Always" floating mode, CandidatesView also handles events for floating candidate window
        iv.setPhysicalCandidateBarMode(useHorizontalCandidateBar)
        iv.handleEvents = isVirtual || useHorizontalCandidateBar
        iv.visibility = if (isVirtual || useHorizontalCandidateBar) View.VISIBLE else View.GONE

        // Hide preedit in InputView only when CandidatesView is responsible for floating preedit.
        // Physical-keyboard horizontal candidate bar still uses InputView preedit.
        iv.setPreeditVisibility(!(useFloatingAlways && isVirtual))
    }

    private fun setupCandidatesViewEvents(isVirtual: Boolean) {
        val cv = candidatesView ?: return
        val floatingMode = floatingModeProvider()
        val useFloatingAlways = floatingMode == FloatingCandidatesMode.Always
        if (!isVirtual && prefersHorizontalCandidateBar) {
            cv.handleEvents = false
            cv.visibility = View.GONE
            return
        }

        // When using "Always" floating mode, CandidatesView should handle events for both virtual and physical keyboard
        cv.handleEvents = !isVirtual || useFloatingAlways

        // Control visibility based on mode
        when (floatingMode) {
            FloatingCandidatesMode.SystemDefault -> {
                // System default: use system's built-in candidate window
                // CandidatesView is hidden, system handles candidate display
                cv.visibility = View.GONE
            }
            FloatingCandidatesMode.Disabled -> {
                cv.visibility = if (isVirtual) View.GONE else cv.visibility
            }
            FloatingCandidatesMode.InputDevice -> {
                cv.visibility = if (isVirtual) View.GONE else cv.visibility
            }
            FloatingCandidatesMode.Always -> {
                // Keep visible for both virtual and physical keyboard
                // Actual visibility is controlled by content
                cv.visibility = View.VISIBLE
            }
        }
    }

    private fun setupViewEvents(isVirtual: Boolean) {
        setupInputViewEvents(isVirtual)
        setupCandidatesViewEvents(isVirtual)
    }

    var isVirtualKeyboard = true
        private set(value) {
            if (field == value) {
                return
            }
            field = value
            setupViewEvents(value)
            // fire change AFTER updating InputView(s),
            // make the view(s) ready for incoming events during `onChange`
            onChange(value)
        }

    /**
     * Called when floating candidates mode changes.
     * Re-configures InputView and CandidatesView based on the new mode.
     */
    fun onFloatingModeChanged() {
        setupInputViewEvents(isVirtualKeyboard)
        setupCandidatesViewEvents(isVirtualKeyboard)
    }

    fun onPhysicalKeyboardHorizontalCandidateBarChanged() {
        setupViewEvents(isVirtualKeyboard)
    }

    fun forceVirtualKeyboardForKawaiiBarAction() {
        if (!startedInputView) return
        isVirtualKeyboard = true
    }

    fun setInputView(inputView: InputView) {
        this.inputView = inputView
        setupInputViewEvents(this.isVirtualKeyboard)
    }

    fun setCandidatesView(candidatesView: CandidatesView) {
        this.candidatesView = candidatesView
        setupCandidatesViewEvents(this.isVirtualKeyboard)
    }

    private var startedInputView = false
    private var isNullInputType = true
    private var hasEditorInputMode = false

    fun notifyOnStartInput(attribute: EditorInfo, restarting: Boolean) {
        isNullInputType = attribute.isTypeNull()
        if (!restarting) hasEditorInputMode = false
    }

    /**
     * @return should use virtual keyboard
     */
    fun evaluateOnStartInputView(
        info: EditorInfo,
        systemShowsKeyboard: () -> Boolean
    ): Boolean {
        startedInputView = true
        isNullInputType = info.isTypeNull()
        val mode = floatingModeProvider()
        val useHorizontalBar = prefersHorizontalCandidateBar
        // Android can ask to show the view again for the same editor, including after a send.
        // Keep the keyboard mode already chosen for that editor.
        val keepEditorInputMode = useHorizontalBar && hasEditorInputMode
        hasEditorInputMode = true
        isVirtualKeyboard = when {
            keepEditorInputMode -> isVirtualKeyboard
            useHorizontalBar || mode == FloatingCandidatesMode.SystemDefault -> systemShowsKeyboard()
            mode == FloatingCandidatesMode.InputDevice -> isVirtualKeyboard
            else -> true
        }
        return isVirtualKeyboard
    }

    /**
     * @return should force show input views on hardware key down
     */
    fun evaluateOnKeyDown(hasCharacter: Boolean): Boolean {
        if (!hasCharacter || (!startedInputView && isNullInputType)) return false
        hasEditorInputMode = true
        isVirtualKeyboard = floatingModeProvider() == FloatingCandidatesMode.Disabled &&
            !prefersHorizontalCandidateBar
        return !startedInputView
    }

    fun evaluateOnViewClicked(systemShowsKeyboard: () -> Boolean) {
        if (!startedInputView) return
        isVirtualKeyboard = floatingModeProvider() != FloatingCandidatesMode.SystemDefault ||
            systemShowsKeyboard()
    }

    fun evaluateOnUpdateEditorToolType(toolType: Int, systemShowsKeyboard: () -> Boolean) {
        val touchedEditor = toolType == MotionEvent.TOOL_TYPE_FINGER ||
            toolType == MotionEvent.TOOL_TYPE_STYLUS
        // Keep the hardware bar through non-touch editor tool updates.
        if (!startedInputView && !(touchedEditor && prefersHorizontalCandidateBar)) return
        if (isPhysicalCandidateBarMode && !touchedEditor) return
        if (touchedEditor) hasEditorInputMode = true
        isVirtualKeyboard = when (floatingModeProvider()) {
            FloatingCandidatesMode.SystemDefault -> systemShowsKeyboard()
            FloatingCandidatesMode.InputDevice -> touchedEditor || isVirtualKeyboard
            else -> true
        }
    }

    /**
     * Should be called when input method switched **by user**
     * @return should force show inputView for [CandidatesView] when input method switched by user
     */
    fun evaluateOnInputMethodSwitch(): Boolean {
        return !isVirtualKeyboard && !startedInputView
    }

    /**
     * Should be called whenever active input method changes,
     * eg. focus in/out, editor capability flag changes, user presses the shortcut, and so on...
     * @return should update status icon for this change
     */
    fun evaluateOnInputMethodActivate(): Boolean {
        return startedInputView && !isVirtualKeyboard
    }

    fun onFinishInputView() {
        startedInputView = false
    }
}
