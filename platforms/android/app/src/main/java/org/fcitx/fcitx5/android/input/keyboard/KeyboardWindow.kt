/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 * SPDX-FileCopyrightText: Copyright 2021-2023 Fcitx5 for Android Contributors
 */
package org.fcitx.fcitx5.android.input.keyboard

import android.text.InputType
import android.os.SystemClock
import android.util.Log
import android.view.View
import android.view.inputmethod.EditorInfo
import android.widget.FrameLayout
import androidx.transition.Fade
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.core.CapabilityFlag
import org.fcitx.fcitx5.android.core.CapabilityFlags
import org.fcitx.fcitx5.android.core.AuxBarAction
import org.fcitx.fcitx5.android.core.FcitxEvent
import org.fcitx.fcitx5.android.core.InputMethodEntry
import org.fcitx.fcitx5.android.core.toAuxBarAction
import org.fcitx.fcitx5.android.daemon.FcitxDaemon
import org.fcitx.fcitx5.android.data.prefs.AppPrefs
import org.fcitx.fcitx5.android.data.prefs.ManagedPreference
import org.fcitx.fcitx5.android.input.EditorSessionTracker
import org.fcitx.fcitx5.android.input.bar.KawaiiBarComponent
import org.fcitx.fcitx5.android.input.broadcast.InputBroadcastReceiver
import org.fcitx.fcitx5.android.input.broadcast.ReturnKeyDrawableComponent
import org.fcitx.fcitx5.android.data.theme.IconThemeManager
import org.fcitx.fcitx5.android.input.dependency.fcitx
import org.fcitx.fcitx5.android.input.dependency.inputMethodService
import org.fcitx.fcitx5.android.input.dependency.theme
import org.fcitx.fcitx5.android.input.font.FontProviders
import org.fcitx.fcitx5.android.input.InputViewTaskDispatcher
import org.fcitx.fcitx5.android.input.dependency.inputView
import org.fcitx.fcitx5.android.input.picker.PickerWindow
import org.fcitx.fcitx5.android.input.popup.PopupActionListener
import org.fcitx.fcitx5.android.input.popup.PopupComponent
import org.fcitx.fcitx5.android.input.wm.EssentialWindow
import org.fcitx.fcitx5.android.input.wm.InputWindow
import org.fcitx.fcitx5.android.input.wm.InputWindowManager
import org.fcitx.fcitx5.android.utils.LogTag
import org.fcitx.fcitx5.android.utils.Logx
import org.mechdancer.dependency.manager.must
import splitties.views.dsl.core.add
import splitties.views.dsl.core.frameLayout
import splitties.views.dsl.core.lParams
import splitties.views.dsl.core.matchParent

class KeyboardWindow : InputWindow.SimpleInputWindow<KeyboardWindow>(KeyboardWindow::class), EssentialWindow,
    InputBroadcastReceiver, NumericLayoutFallbackListener {

    private val service by manager.inputMethodService()
    private val fcitx by manager.fcitx()
    private val theme by manager.theme()
    private val commonKeyActionListener: CommonKeyActionListener by manager.must()
    private val windowManager: InputWindowManager by manager.must()
    private val popup: PopupComponent by manager.must()
    private val bar: KawaiiBarComponent by manager.must()
    private val returnKeyDrawable: ReturnKeyDrawableComponent by manager.must()
    private val owningInputView by manager.inputView()
    private val viewTasks by lazy {
        val ownerService = service
        InputViewTaskDispatcher(ownerService, owningInputView) { ownerService.inputView }
    }

    private var appliedIconThemeGeneration = IconThemeManager.iconThemeGeneration

    private val iconThemeListener = IconThemeManager.OnIconThemeChangeListener {
        refreshIconThemeIfNeeded()
    }

    private fun refreshIconThemeIfNeeded() {
        val generation = IconThemeManager.iconThemeGeneration
        if (!::keyboardView.isInitialized || generation == appliedIconThemeGeneration) return
        returnKeyDrawable.onIconThemeChanged()
        refreshCurrentKeyboard()
        // refreshCurrentKeyboard() 会复用未变的行，行里的 KeyView 仍带着上一套图标的位图；
        // 尺寸没变时 applyLayout() 会提前返回，所以这里显式让复用行重新解析一次槽位。
        // 刷新全部实例：ASCII/中文的行缓存在同一个 TextKeyboard 里，隐藏的数字键盘也是独立实例。
        keyboards.values.forEach { it.refreshIconTheme() }
        // refreshIconTheme() 又会把回车键按构造时的默认槽位重画，覆盖掉上面刚装好的
        // 搜索／发送／完成等动作图标；最后再交还一次当前动作的覆盖图。
        reapplyReturnKeyDrawable()
        appliedIconThemeGeneration = generation
    }

    init {
        TextKeyboard.setNumericLayoutFallbackTarget(this)
    }

    override fun onNumericLayoutOverrideInvalidated() {
        if (currentKeyboardName == TextKeyboard.Name) {
            if (takeCompanionSymbolLayer() != null) applyEffectiveTextLayer()
            switchLayout(NumberKeyboard.Name, remember = false, inheritTextHeight = false)
        }
    }

    companion object : EssentialWindow.Key {
        private const val MAX_LAYER_HISTORY = 8
    }

    override val key: EssentialWindow.Key
        get() = KeyboardWindow

    override fun enterAnimation(lastWindow: InputWindow) =
        if (lastWindow is PickerWindow) null else Fade(Fade.IN)

    override fun exitAnimation(nextWindow: InputWindow) =
        super.exitAnimation(nextWindow).takeIf {
            // disable animation switching between picker
            nextWindow !is PickerWindow
        }

    private lateinit var keyboardView: FrameLayout
    private var currentTextScale = 1.0f

    private val keyboards = hashMapOf<String, BaseKeyboard>()

    private fun getOrCreateKeyboard(name: String): BaseKeyboard? {
        keyboards[name]?.let { return it }
        val keyboard = when (name) {
            // Seed the instance with the current input method so its first layout pass already
            // resolves the custom layout instead of building the default one twice.
            TextKeyboard.Name -> TextKeyboard(context, theme, TextKeyboard.ime)
            NumberKeyboard.Name -> NumberKeyboard(context, theme)
            else -> return null
        }
        // Existing keyboard instances receive scale changes through setTextScale(); apply the
        // current value once here for a newly created instance instead of on every re-attach.
        if (currentTextScale != 1.0f) keyboard.setTextScale(currentTextScale)
        keyboard.captureSpaceEditor = service.editorSession::capture
        keyboards[name] = keyboard
        return keyboard
    }

    /**
     * Mirror the real keyboard's input method into [TextKeyboard.ime]. Each keyboard resolves
     * its own layout from its instance state, so this companion field exists only for
     * window-level state that must follow the real input method (keyboard height overrides,
     * layer targets, the base entry of preview IMEs).
     */
    private fun syncCurrentInputMethod(ime: InputMethodEntry) {
        TextKeyboard.ime = ime
    }

    /** Whether the text keyboard's own last layout pass resolved an aux bar config. */
    private fun textKeyboardHasAuxBarConfig(): Boolean =
        (keyboards[TextKeyboard.Name] as? TextKeyboard)?.resolvedAuxBarConfig != null

    private var currentKeyboardName = ""
    private var lastSymbolType: String by AppPrefs.getInstance().internal.lastSymbolLayout
    private var preeditEmpty = true
    private var candidateEmpty = true
    private var composingState = false
    private var lastAuxActions = emptyList<AuxBarAction>()

    /** Most recent input panel data received via [onInputPanelUpdate]. */
    private var lastPanelData = FcitxEvent.InputPanelEvent.Data()
    private val codeChoiceDisplayPreference = AppPrefs.getInstance().codeChoices.display
    private var codeChoiceDisplay = codeChoiceDisplayPreference.getValue()
    private val codeChoiceDisplayListener = ManagedPreference.OnChangeListener<CodeChoiceDisplay> { _, display ->
        if (codeChoiceDisplay != display) {
            codeChoiceDisplay = display
            refreshAuxBar()
        }
    }
    private var latchedLayerKey: String? = null
    private var oneShotLayerKey: String? = null
    private var companionSymbolLayer: CompanionSymbolLayer? = null
    private val layerHistory = ArrayDeque<String>()
    private var noConfigAuxBarFallbackActive = false
    private var fontRefreshPending = false
    private var lastRefreshedFontGeneration = -1L
    private var companionHeightPercentOverride: Int? = null
    private var companionHeightPxOverride: Int? = null
    private val inputLifecycleTracker = KeyboardInputLifecycleTracker()

    private data class CompanionSymbolLayer(
        val layoutKey: String,
        val originKeyboardName: String,
        val originForcedLayoutKey: String?,
        val originOneShotLayerKey: String?,
        val editor: EditorSessionTracker.Token,
    )

    /**
     * Keyboard layout state captured when a voice input session starts, restored when it
     * ends. Voice input commits text straight through the InputConnection, bypassing
     * fcitx's preedit/candidate events, and some editors react to that commit by
     * re-running an input restart that can leave the keyboard on a stale numeric
     * layer/override. Restoring the pre-voice layout gives the same reset a chat-window
     * switch would otherwise trigger.
     */
    private var voiceLayoutSnapshot: VoiceLayoutSnapshot? = null

    private data class VoiceLayoutSnapshot(
        val editor: EditorSessionTracker.Token,
        val currentKeyboardName: String,
        val latchedLayerKey: String?,
        val oneShotLayerKey: String?,
        val layerHistory: List<String>,
        val numericOverride: NumericLayoutOverrideController.Snapshot
    )

    internal val currentKeyboard: BaseKeyboard? get() = keyboards[currentKeyboardName]

    /**
     * Whether a numeric layout is on screen: either the built-in number keyboard, or the text
     * keyboard rendering a numeric override (session or manual) resolved from the
     * keyboard group. Callers must have an attached layout, since an empty
     * [currentKeyboardName] cannot tell the two apart.
     */
    private fun numericLayoutShowing(): Boolean =
        currentKeyboardName == NumberKeyboard.Name ||
            (companionSymbolLayer == null && TextKeyboard.isNumericLayoutShowing())

    private fun clearCompanionKeyboardHeightOverride() {
        companionHeightPercentOverride = null
        companionHeightPxOverride = null
    }

    fun usesCompanionKeyboardHeightOverride(): Boolean {
        return currentKeyboardName != TextKeyboard.Name
    }

    private fun updateCompositionState() {
        val composing = !preeditEmpty || !candidateEmpty
        if (composingState == composing) return
        composingState = composing
        currentKeyboard?.onCompositionStateChanged(composing)
        service.inputView?.requestBlurRefresh(retryFrames = 2, hierarchyChanged = true)
    }

    private fun reapplyReturnKeyDrawable() {
        currentKeyboard?.onReturnDrawableUpdate(returnKeyDrawable.resourceId)
        currentKeyboard?.onReturnDrawableOverride(returnKeyDrawable.iconThemeDrawable)
    }

    /**
     * Refresh all keyboard layouts.
     * Call this when split keyboard settings (gap, threshold, enabled) change.
     */
    fun refreshAllKeyboards() {
        // A layout profile switch can invalidate the numeric-input override resolved at the
        // last onStartInput. Drop it first so the refresh below does not render the stale
        // (or now-different) layout, and fall back to the built-in number keyboard.
        TextKeyboard.handleLayoutSourceChanged()
        layerHistory.removeAll { TextKeyboard.resolveLayerTargetKey(it) == null }
        val latched = latchedLayerKey?.takeIf { TextKeyboard.resolveLayerTargetKey(it) != null }
        val oneShot = oneShotLayerKey?.takeIf { TextKeyboard.resolveLayerTargetKey(it) != null }
        if (latched != latchedLayerKey || oneShot != oneShotLayerKey) {
            latchedLayerKey = latched
            oneShotLayerKey = oneShot
            applyEffectiveTextLayer()
        }
        val symbolLayer = companionSymbolLayer
        if (symbolLayer != null && TextKeyboard.resolveSymbolLayoutKey() != symbolLayer.layoutKey) {
            returnFromCompanionSymbolLayout()
        }
        keyboards.values.forEach { it.refreshStyle() }
        reapplyReturnKeyDrawable()
        if (windowManager.isAttached(this)) notifyBarLayoutChanged()
    }

    /**
     * Refresh only the currently visible keyboard layout.
     * Lightweight alternative to [refreshAllKeyboards] used e.g. after toggling
     * floating mode to force alt-text layout recalculation.
     */
    fun refreshCurrentKeyboard() {
        currentKeyboard?.refreshStyle()
        reapplyReturnKeyDrawable()
        if (windowManager.isAttached(this)) notifyBarLayoutChanged()
    }

    /**
     * Check and apply font refresh if needed.
     * Call this when keyboard is about to show.
     */
    fun checkAndApplyFontRefresh() {
        if (FontProviders.checkAndClearRefreshFlag()) {
            // Keep the visible keyboard intact until the new font cache is ready. Rebuilding
            // immediately would force cache-miss lookups onto the first input frame.
            keyboards.values.forEach { it.clearReusableRowsCache() }
            preloadFontsForKeyboard()
        }
    }

    private fun preloadFontsForKeyboard() {
        // Resolve ownership while this window still belongs to its dependency scope.
        val tasks = viewTasks
        FontProviders.preloadFontsAsync {
            tasks.post {
                // The completion may also fire for reloads that produced identical font
                // data (e.g. retry ticks while a configured font file is still missing).
                // Gate on the served-data revision so rows are rebuilt exactly once per
                // real font change; a stale callback can no longer drop the refresh (the
                // old token was invalidated by onStartInput running right after
                // checkAndApplyFontRefresh, which silently killed this path).
                val generation = FontProviders.fontGeneration
                if (generation == lastRefreshedFontGeneration) return@post
                lastRefreshedFontGeneration = generation
                fontRefreshPending = true
                applyPendingFontRefresh()
            }
        }
    }

    private fun applyPendingFontRefresh() {
        if (!fontRefreshPending || !::keyboardView.isInitialized || !keyboardView.isAttachedToWindow) return
        fontRefreshPending = false
        refreshCurrentKeyboard()
    }

    private val keyActionListener = KeyActionListener { it, source ->
        when (it) {
            is KeyAction.LayoutSwitchAction -> switchLayout(it.act, fromUserKey = true)
            is KeyAction.LayerSwitchAction -> handleLayerSwitchAction(it)
            is KeyAction.AuxBarTrigger -> {
                it.target?.let(service::postCandidateTabAction)
            }
            KeyAction.MacroConsumedAction -> consumeOneShotLayerIfNeeded(it)
            is KeyAction.VoiceInputHoldStart, is KeyAction.VoiceInputHoldEnd ->
                commonKeyActionListener.listener.onKeyAction(it, source)
            else -> {
                commonKeyActionListener.listener.onKeyAction(it, source)
                consumeOneShotLayerIfNeeded(it)
            }
        }
    }

    private val popupActionListener: PopupActionListener by lazy {
        popup.listener
    }

    // This will be called EXACTLY ONCE
    override fun onCreateView(): View {
        val startedAt = SystemClock.elapsedRealtime()
        // Make the current IME available before TextKeyboard's constructor builds its layout,
        // avoiding an initial default layout followed by an immediate custom-layout rebuild.
        val currentIme = keyboardEntry(fcitx.runImmediately { inputMethodEntryCached })
        inputLifecycleTracker.resetInputMethod(currentIme)
        syncCurrentInputMethod(currentIme)
        keyboardView = context.frameLayout(R.id.keyboard_view)
        attachLayout(TextKeyboard.Name)
        preloadFontsForKeyboard()
        Logx.i(LogTag.ColdStart, "KeyboardWindow.onCreateView duration=${SystemClock.elapsedRealtime() - startedAt}ms")
        return keyboardView
    }

    private fun detachCurrentLayout() {
        currentKeyboard?.also {
            it.onDetach()
            keyboardView.removeView(it)
            it.keyActionListener = null
            it.popupActionListener = null
        }
    }

    private fun attachLayout(target: String) {
        currentKeyboardName = target
        // onCreateView seeds the entry; subsequent changes are applied from IMChangeEvent.
        val attachIme = checkNotNull(TextKeyboard.ime)
        // Seed the panel snapshot once per attach (low frequency, unlike onCandidateUpdate)
        // so aux actions are correct even before the first InputPanelEvent arrives.
        lastPanelData = fcitx.runImmediately { inputPanelCached }
        lastAuxActions = parseAuxActions(lastPanelData)
        getOrCreateKeyboard(target)?.let {
            it.keyActionListener = keyActionListener
            it.popupActionListener = popupActionListener
            it.auxBarListener = { scrollable, pinned ->
                service.inputView?.updateAuxBar(
                    (scrollable + pinned).filter { a -> !a.isSeparator }, keyActionListener
                )
            }
            keyboardView.apply { add(it, lParams(matchParent, matchParent)) }
            it.onAttach()
            it.onReturnDrawableUpdate(returnKeyDrawable.resourceId)
            it.onReturnDrawableOverride(returnKeyDrawable.iconThemeDrawable)
            it.onInputMethodUpdate(attachIme)
            applyAuxActions(lastAuxActions)
            updateCompositionState()
        }
    }

    fun switchLayout(
        to: String,
        remember: Boolean = true,
        inheritTextHeight: Boolean = true,
        notifyHeightChange: Boolean = true,
        fromUserKey: Boolean = false,
        restartKeepingLayout: Boolean = false
    ) {
        val requestedTarget = to.ifEmpty { lastSymbolType }
        val pickerKey = when (requestedTarget) {
            TextKeyboard.Name, NumberKeyboard.Name -> null
            else -> PickerWindow.Key.ofName(requestedTarget) ?: PickerWindow.Key.Symbol
        }
        if (!restartKeepingLayout && pickerKey == PickerWindow.Key.Symbol && openCompanionSymbolLayout()) {
            if (remember) lastSymbolType = PickerWindow.Key.Symbol.name
            return
        }
        if (!restartKeepingLayout && fromUserKey && requestedTarget == TextKeyboard.Name &&
            returnFromCompanionSymbolLayout()
        ) return
        var target = requestedTarget
        // A restart re-affirming the layout the user is already looking at must not run either
        // branch below: activateManualNumericLayout would newly latch a manual override the user
        // never asked for, and the "ABC"-key path would release the one they did ask for.
        if (!restartKeepingLayout) {
            // The built-in NumberKeyboard is short-circuited by the configured numeric layout
            // no matter how it is reached: a numeric editor via onStartInput, a manual
            // LayoutSwitchKey, the symbol picker numpad button, or a preset/macro key targeting
            // the Number keyboard. In a numeric editor session the override is sticky; a manual
            // switch from a text session is remembered so switching back to Text restores the
            // normal text keyboard.
            if (target == NumberKeyboard.Name) {
                if (takeCompanionSymbolLayer() != null) applyEffectiveTextLayer()
                val override = TextKeyboard.resolveNumericLayoutKey()
                // Read before activateManualNumericLayout() flips the state below.
                val wasManualShowing = TextKeyboard.isManualNumericLayoutShowing()
                if (override != null && TextKeyboard.activateManualNumericLayout(override, userRequested = fromUserKey)) {
                    // A user key jumping to the (overridden) number pad is a latching layer
                    // change just like "layer to": remember the layer the user is leaving so
                    // BACK can undo this jump. A re-affirming press while the manual numeric
                    // layout already shows records nothing; entering from the unlatched base
                    // layer records nothing either, and BACK falls back through the manual
                    // slot itself (see handleLayerSwitchAction).
                    if (fromUserKey && !wasManualShowing) {
                        val previous = oneShotLayerKey ?: latchedLayerKey
                        if (previous != null && layerHistory.lastOrNull() != previous) {
                            layerHistory.addLast(previous)
                            if (layerHistory.size > MAX_LAYER_HISTORY) {
                                layerHistory.removeFirst()
                            }
                        }
                    }
                    target = TextKeyboard.Name
                }
            } else if (target == TextKeyboard.Name && fromUserKey) {
                // An explicit user key targeting the text keyboard (e.g. an "ABC"-style
                // LayoutSwitchKey) resets latched/one-shot layers so the normal text keyboard
                // shows again even when a MacroKey layer switch is currently latched, and
                // releases any numeric override for the rest of the session.
                clearLayerSelection()
                applyEffectiveTextLayer()
                if (TextKeyboard.isNumericLayoutActive()) {
                    TextKeyboard.dismissNumericLayoutOverride()
                } else {
                    TextKeyboard.releaseManualNumericLayout()
                }
            }
        }
        // Note: an internal Text -> Text switch (layer relayout, one-shot consumption,
        // onStartInput) must NOT release the manual numeric layout here: the layer latch
        // was applied moments before via applyEffectiveTextLayer and releasing would
        // clobber it back to the session fallback.
        viewTasks.post {
            if (target == TextKeyboard.Name || target == NumberKeyboard.Name) {
                // A same-editor restart must not touch the companion height captured when the
                // number pad was opened; re-capturing or clearing it would resize the visible
                // keyboard on every committed character.
                if (!restartKeepingLayout) {
                    if (target == TextKeyboard.Name) {
                        clearCompanionKeyboardHeightOverride()
                    } else if (inheritTextHeight) {
                        prepareCompanionKeyboardHeightPercentOverride()
                    } else {
                        clearCompanionKeyboardHeightOverride()
                    }
                }
                if (target != TextKeyboard.Name) {
                    noConfigAuxBarFallbackActive = false
                }
                // A request for the built-in Number keyboard may be redirected to the text
                // keyboard by the numeric layout override. Remember the requested target so
                // the "?123" key still returns to the same (overridden) number keyboard.
                val rememberTarget = if (target == TextKeyboard.Name) requestedTarget else target
                if (remember && rememberTarget != TextKeyboard.Name) {
                    lastSymbolType = rememberTarget
                }
                if (target == currentKeyboardName) {
                    if (target == TextKeyboard.Name) {
                        TextKeyboard.ime?.let { currentKeyboard?.onInputMethodUpdate(it) }
                        updateCompositionState()
                    }
                    if (windowManager.isAttached(this)) notifyBarLayoutChanged()
                    applyAuxActions(lastAuxActions)
                    if (notifyHeightChange) {
                        service.inputView?.onKeyboardHeightSourceChanged()
                    }
                    return@post
                }
                detachCurrentLayout()
                attachLayout(target)
                if (notifyHeightChange) {
                    service.inputView?.onKeyboardHeightSourceChanged()
                }
                if (windowManager.isAttached(this)) {
                    notifyBarLayoutChanged()
                }
            } else if (pickerKey != null) {
                if (remember) {
                    lastSymbolType = pickerKey.name
                }
                if (inheritTextHeight) {
                    prepareCompanionKeyboardHeightPercentOverride()
                } else {
                    clearCompanionKeyboardHeightOverride()
                }
                windowManager.attachWindow(pickerKey)
            }
        }
    }

    private fun effectiveTextLayerKey(): String? =
        oneShotLayerKey ?: companionSymbolLayer?.layoutKey ?: latchedLayerKey

    private fun applyEffectiveTextLayer() = TextKeyboard.setForcedLayoutKey(effectiveTextLayerKey())

    private fun clearLayerSelection() {
        companionSymbolLayer = null
        latchedLayerKey = null
        oneShotLayerKey = null
        layerHistory.clear()
        noConfigAuxBarFallbackActive = false
    }

    private fun clearAllLayerOverrides(deferRefresh: Boolean = false) {
        clearLayerSelection()
        TextKeyboard.clearForcedLayoutKey(deferRefresh)
    }

    private fun parseAuxActions(panel: FcitxEvent.InputPanelEvent.Data): List<AuxBarAction> {
        return if (panel.auxBarActions.isNotEmpty()) {
            panel.auxBarActions.toList()
        } else {
            val showOriginal = codeChoiceDisplay == CodeChoiceDisplay.Original
            panel.tabs.map { it.toAuxBarAction(showOriginal) }
        }
    }

    private fun refreshAuxBar() {
        lastAuxActions = parseAuxActions(lastPanelData)
        applyAuxActions(lastAuxActions)
    }

    private fun applyAuxActions(actions: List<AuxBarAction>) {
        val current = currentKeyboard
        current?.updateAuxBarActions(actions)
        current?.updatePinyinSelector(lastPanelData, FcitxDaemon.currentInputSession)
        val fallbackToPreedit = noConfigAuxBarFallbackActive &&
            currentKeyboardName == TextKeyboard.Name &&
            current?.auxBarPosition() == null
        if (fallbackToPreedit) {
            service.inputView?.updateAuxBar(actions.filter { a -> !a.isSeparator }, keyActionListener)
            return
        }
        if (current?.auxBarPosition() == null) {
            service.inputView?.clearAuxBar()
        }
    }

    private fun refreshNoConfigAuxBarFallback(previousHadAuxBarConfig: Boolean) {
        val currentHasAuxBarConfig = currentKeyboardName == TextKeyboard.Name &&
            textKeyboardHasAuxBarConfig()
        noConfigAuxBarFallbackActive = previousHadAuxBarConfig && !currentHasAuxBarConfig
    }

    private fun consumeOneShotLayerIfNeeded(action: KeyAction) {
        if (oneShotLayerKey == null) return
        if (action is KeyAction.LayoutSwitchAction || action is KeyAction.LayerSwitchAction) return
        if (action is MacroAction && !action.hasExecutableStep()) return
        val hadAuxBarConfig = textKeyboardHasAuxBarConfig()
        oneShotLayerKey = null
        applyEffectiveTextLayer()
        refreshNoConfigAuxBarFallback(hadAuxBarConfig)
        switchLayout(TextKeyboard.Name, remember = false)
    }

    private fun handleLayerSwitchAction(action: KeyAction.LayerSwitchAction) {
        // 目标是符号面板（Symbol / Emoji / Kaomoji）时走窗口切换，而不是文本层层切换：
        // 面板不是文本键盘的一层，塞进 TextKeyboard.resolveLayerTargetKey 只会解析失败
        // 并被当成「无此层」丢弃。仅 TO 模式有意义 —— OSL 是「用完即回」的一次性层，
        // 面板本身已经是独立窗口，没有可回退的层语义。
        if (action.mode == KeyAction.LayerSwitchMode.TO) {
            val pickerKey = PickerWindow.Key.ofName(action.target)
            if (pickerKey != null) {
                if (pickerKey == PickerWindow.Key.Symbol && openCompanionSymbolLayout()) return
                prepareCompanionKeyboardHeightPercentOverride()
                windowManager.attachWindow(pickerKey)
                return
            }
        }
        if (action.mode == KeyAction.LayerSwitchMode.BACK && returnFromCompanionSymbolLayout()) return
        val hadAuxBarConfig = textKeyboardHasAuxBarConfig()
        val heightBefore = TextKeyboard.currentLayoutHeightPercentOverride()
        if (action.mode == KeyAction.LayerSwitchMode.BACK) {
            latchedLayerKey = layerHistory.removeLastOrNull()
            oneShotLayerKey = null
            // Latching back to a remembered layer is an explicit departure from a manually
            // activated numeric layout; drop its memory so it cannot be resurrected later
            // (e.g. by the input restart an app runs when its send button clears the
            // editor).
            if (latchedLayerKey != null) {
                TextKeyboard.releaseManualNumericLayoutOnLayerSwitch(latchedLayerKey)
            } else {
                // Nothing recorded to pop, but a manually activated numeric layout ("?123")
                // may be on screen: BACK still means "leave it", so release the manual slot
                // and let the relayout below fall back to the base text keyboard. This is a
                // no-op when no manual override is showing — in particular a numeric
                // editor's session override keeps its BACK no-op behavior.
                TextKeyboard.releaseManualNumericLayout()
            }
            applyLayerOverridesAndRelayout(hadAuxBarConfig, heightBefore)
            return
        }
        val resolved = TextKeyboard.resolveLayerTargetKey(action.target)
        if (resolved == null) {
            if (action.mode == KeyAction.LayerSwitchMode.TO) {
                clearAllLayerOverrides()
                val heightAfter = TextKeyboard.currentLayoutHeightPercentOverride()
                if (heightBefore != heightAfter) {
                    service.inputView?.onKeyboardHeightSourceChanged()
                }
            }
            return
        }
        when (action.mode) {
            KeyAction.LayerSwitchMode.TO -> {
                takeCompanionSymbolLayer()
                val oldEffective = oneShotLayerKey ?: latchedLayerKey
                if (oldEffective != resolved) {
                    // remember the previous layer so BACK can undo this switch
                    oldEffective?.let { layerHistory.addLast(it) }
                    if (layerHistory.size > MAX_LAYER_HISTORY) {
                        layerHistory.removeFirst()
                    }
                }
                latchedLayerKey = resolved
                oneShotLayerKey = null
                // Latching to another layer is an explicit departure from a manually
                // activated numeric layout; drop its memory so it cannot be resurrected
                // later (e.g. by the input restart an app runs when its send button
                // clears the editor). One-shot peeks keep returning to the number pad.
                TextKeyboard.releaseManualNumericLayoutOnLayerSwitch(resolved)
            }
            KeyAction.LayerSwitchMode.OSL -> {
                oneShotLayerKey = resolved
            }
        }
        applyLayerOverridesAndRelayout(hadAuxBarConfig, heightBefore)
    }

    private fun openCompanionSymbolLayout(): Boolean {
        val layoutId = TextKeyboard.resolveSymbolLayoutKey() ?: return false
        val editor = service.editorSession.capture() ?: return false
        val existing = companionSymbolLayer?.takeIf { it.editor.isCurrent() }
        if (existing?.layoutKey == layoutId && oneShotLayerKey == null) return true
        val heightBefore = TextKeyboard.currentLayoutHeightPercentOverride()
        val hadAuxBarConfig = textKeyboardHasAuxBarConfig()
        companionSymbolLayer = existing?.copy(layoutKey = layoutId) ?: CompanionSymbolLayer(
            layoutId,
            currentKeyboardName.ifEmpty { TextKeyboard.Name },
            TextKeyboard.snapshotNumericLayoutOverride().forcedKey,
            oneShotLayerKey,
            editor,
        )
        oneShotLayerKey = null
        applyLayerOverridesAndRelayout(hadAuxBarConfig, heightBefore, preserveCompanionHeight = true)
        return true
    }

    /** Restore a paused one-shot layer without changing the underlying latched or numeric layout. */
    private fun takeCompanionSymbolLayer(): CompanionSymbolLayer? {
        val symbolLayer = companionSymbolLayer ?: return null
        companionSymbolLayer = null
        oneShotLayerKey = symbolLayer.originOneShotLayerKey?.takeIf { TextKeyboard.resolveLayerTargetKey(it) != null }
        return symbolLayer
    }

    internal fun isCompanionSymbolLayoutShowing(): Boolean = companionSymbolLayer?.editor?.isCurrent() == true

    internal fun returnFromCompanionSymbolLayout(): Boolean {
        val symbolLayer = companionSymbolLayer ?: return false
        if (!symbolLayer.editor.isCurrent()) {
            clearAllLayerOverrides()
            return false
        }
        val heightBefore = TextKeyboard.currentLayoutHeightPercentOverride()
        val hadAuxBarConfig = textKeyboardHasAuxBarConfig()
        takeCompanionSymbolLayer()
        applyLayerOverridesAndRelayout(
            hadAuxBarConfig,
            heightBefore,
            target = symbolLayer.originKeyboardName,
            preserveCompanionHeight = true,
            forcedLayoutKey = symbolLayer.originForcedLayoutKey?.let { TextKeyboard.resolveLayerTargetKey(it) },
        )
        return true
    }

    private fun applyLayerOverridesAndRelayout(
        hadAuxBarConfig: Boolean,
        heightBefore: Int?,
        target: String = TextKeyboard.Name,
        preserveCompanionHeight: Boolean = false,
        forcedLayoutKey: String? = effectiveTextLayerKey(),
    ) {
        TextKeyboard.setForcedLayoutKey(forcedLayoutKey)
        refreshNoConfigAuxBarFallback(hadAuxBarConfig)
        val heightAfter = TextKeyboard.currentLayoutHeightPercentOverride()
        switchLayout(
            target,
            remember = false,
            notifyHeightChange = heightBefore != heightAfter || (preserveCompanionHeight && target != currentKeyboardName),
            restartKeepingLayout = preserveCompanionHeight,
        )
    }

    fun switchLayer(mode: KeyAction.LayerSwitchMode, target: String) {
        handleLayerSwitchAction(KeyAction.LayerSwitchAction(mode, target))
    }

    fun consumeOneShotLayer() {
        consumeOneShotLayerIfNeeded(KeyAction.MacroConsumedAction)
    }

    /**
     * Remember the keyboard layout the user is looking at when a voice session begins.
     * No-op while a voice session is already active (e.g. provider auto-restart).
     */
    fun onVoiceInputStarted() {
        if (voiceLayoutSnapshot?.editor?.isCurrent() == true) return
        val editor = service.editorSession.capture() ?: return
        Logx.i(LogTag.VoiceKbd,
            "voice started snapshot name=$currentKeyboardName latched=$latchedLayerKey " +
                "oneShot=$oneShotLayerKey numeric=" + TextKeyboard.snapshotNumericLayoutOverride()
        )
        voiceLayoutSnapshot = VoiceLayoutSnapshot(
            editor = editor,
            currentKeyboardName = currentKeyboardName,
            latchedLayerKey = latchedLayerKey,
            oneShotLayerKey = oneShotLayerKey,
            layerHistory = layerHistory.toList(),
            numericOverride = TextKeyboard.snapshotNumericLayoutOverride()
        )
    }

    /**
     * Restore the layout captured by [onVoiceInputStarted] once the voice session ends.
     * Re-applies the same latched/one-shot layers and numeric override so the commit
     * cannot leave a text editor stuck on a numeric layout.
     */
    fun onVoiceInputFinished() {
        val snapshot = voiceLayoutSnapshot ?: return
        voiceLayoutSnapshot = null
        if (!snapshot.editor.isCurrent()) return
        Logx.i(LogTag.VoiceKbd,
            "voice finished restore name=${snapshot.currentKeyboardName} " +
                "latched=${snapshot.latchedLayerKey} oneShot=${snapshot.oneShotLayerKey} " +
                "numeric=${snapshot.numericOverride} currentName=$currentKeyboardName " +
                "currentLatched=$latchedLayerKey currentOneShot=$oneShotLayerKey " +
                "currentNumeric=" + TextKeyboard.snapshotNumericLayoutOverride()
        )
        latchedLayerKey = snapshot.latchedLayerKey
        oneShotLayerKey = snapshot.oneShotLayerKey
        layerHistory.clear()
        layerHistory.addAll(snapshot.layerHistory)
        TextKeyboard.restoreNumericLayoutOverride(snapshot.numericOverride)
        applyEffectiveTextLayer()
        if (currentKeyboardName != snapshot.currentKeyboardName) {
            switchLayout(snapshot.currentKeyboardName, remember = false, restartKeepingLayout = true)
        } else {
            currentKeyboard?.refreshStyle()
            notifyBarLayoutChanged()
        }
        Logx.i(LogTag.VoiceKbd,
            "voice finished afterRestore name=$currentKeyboardName latched=$latchedLayerKey " +
                "oneShot=$oneShotLayerKey numeric=" + TextKeyboard.snapshotNumericLayoutOverride()
        )
    }

    override fun onStartInput(info: EditorInfo, capFlags: CapabilityFlags, restarting: Boolean) {
        // Android can retain the keyboard across editor/window changes.
        refreshIconThemeIfNeeded()
        currentKeyboard?.updatePinyinSelector(null, FcitxDaemon.currentInputSession)
        preeditEmpty = true
        candidateEmpty = true
        // Let updateCompositionState notify the active keyboard as well. Resetting
        // composingState directly can leave compose-aware keys in their old view.
        val inputClass = info.inputType and InputType.TYPE_MASK_CLASS
        val isNumericClass = inputClass == InputType.TYPE_CLASS_NUMBER ||
            inputClass == InputType.TYPE_CLASS_PHONE
        val inputClassChanged = inputLifecycleTracker.isInputClassChanged(inputClass)
        inputLifecycleTracker.recordInputClass(inputClass)
        // 密码输入框（含数字 PIN）默认按「直录」处理：标记 passwordDefaultLayout，让 getLayout
        // 在「没有 forced 层时」固定走 default 回退链（ascii 直录那套），不沿用缓存的上一个
        // Rime 方案的九键/二十六键，并让空格键显示密码提示。用户允许在密码框中使用输入法后
        // （allow_ime_in_password_fields），密码框与普通文本框一致，按键交给 Rime、可切中文。
        // 数字密码框首屏仍由下面 numericLayoutKey 的 forced 覆盖显示自定义数字盘（forced
        // 优先级高于 passwordDefaultLayout）；切到主文字键盘后 forced 释放，落到这里的布局。
        val passwordLockdown = capFlags.has(CapabilityFlag.Password) &&
            !AppPrefs.getInstance().keyboard.allowImeInPasswordFields.getValue()
        TextKeyboard.setPasswordDefaultLayout(passwordLockdown)
        // A genuinely different editor supersedes a pending voice layout restore; a same-editor
        // restart does not, because the restart may have preserved a corrupted numeric layout
        // that the voice-session end still needs to roll back.
        if (voiceLayoutSnapshot != null && (inputClassChanged || voiceLayoutSnapshot?.editor?.isCurrent() != true)) {
            voiceLayoutSnapshot = null
        }
        // Some editors call restartInput after every committed character (Alipay's bank-card
        // field) while keeping TYPE_CLASS_TEXT. Re-applying EditorInfo there would undo a
        // hand-picked keyboard on every key press, so a selection that deviates from the
        // input class is kept until the editor or its input class actually changes.
        val symbolLayer = companionSymbolLayer
        val keepSymbolOrigin = restarting && !inputClassChanged && !passwordLockdown && when {
            symbolLayer != null -> symbolLayer.editor.isCurrent() &&
                symbolLayer.layoutKey == TextKeyboard.resolveSymbolLayoutKey()
            else -> (windowManager.currentWindowOrNull() as? PickerWindow)?.isSymbolPickerForCurrentEditor() == true
        }
        val keepManualLayout = shouldKeepCurrentLayoutOnStartInput(
            restarting = restarting,
            inputClassChanged = inputClassChanged,
            numericLayoutShowing = numericLayoutShowing(),
            numericLayoutExpected = isNumericClass
        )
        val keepLayoutRequested = currentKeyboardName.isNotEmpty() && (keepSymbolOrigin || keepManualLayout)
        // A restart keeping the same editor may still arrive after the keyboard group
        // changed. Re-resolve the override before honouring
        // the request: once it no longer resolves, EditorInfo must be re-applied so the editor
        // falls back to the built-in number keyboard instead of a stale custom layout.
        val overrideInvalidated = keepLayoutRequested && TextKeyboard.isNumericLayoutShowing() &&
            TextKeyboard.revalidateNumericLayoutOverride()
        val keepCurrentLayout = !passwordLockdown && keepLayoutRequested && !overrideInvalidated
        val preserveTemporaryLayers = keepSymbolOrigin && keepCurrentLayout
        if (!preserveTemporaryLayers) clearLayerSelection()
        // Read before clearForcedLayoutKey below, which can change the resolved height.
        val heightBefore =
            if (keepCurrentLayout) TextKeyboard.currentLayoutHeightPercentOverride() else null
        val targetLayout = if (keepCurrentLayout) {
            // Preserve the exact visible layout under a picker. Other restarts can fall back to
            // the numeric slot as before, without wiping a manually selected pad.
            if (!preserveTemporaryLayers) TextKeyboard.clearForcedLayoutKey()
            currentKeyboardName
        } else {
            // Numeric editors prefer the number layout selected by this keyboard group. PIN-style
            // numeric password fields are included; their candidate bar stays empty via the
            // Password capability flag, mirroring text password fields.
            val numericLayoutKey =
                if (isNumericClass) TextKeyboard.resolveNumericLayoutKey() else null
            TextKeyboard.setNumericLayoutKey(numericLayoutKey)
            when {
                numericLayoutKey != null -> TextKeyboard.Name
                isNumericClass -> NumberKeyboard.Name
                else -> TextKeyboard.Name
            }
        }
        // Both paths converge on switchLayout so a same-layout restart still refreshes the
        // aux bar. restartKeepingLayout tells it to leave the numeric override and the
        // companion height alone; the normal path would clear the height and resize the
        // visible keyboard on every committed character. The height-source notification is a
        // window relayout, so on a keep-layout restart it only fires when the resolved height
        // actually changed.
        val notifyHeightChange = !keepCurrentLayout ||
            heightBefore != TextKeyboard.currentLayoutHeightPercentOverride()
        switchLayout(
            targetLayout,
            remember = false,
            inheritTextHeight = false,
            notifyHeightChange = notifyHeightChange,
            restartKeepingLayout = keepCurrentLayout
        )
        updateCompositionState()
    }

    private fun keyboardEntry(ime: InputMethodEntry): InputMethodEntry =
        if (service.deploymentInputActive) ime.copy(subMode = TextKeyboard.DEPLOYMENT_INPUT_SUB_MODE) else ime

    override fun onImeUpdate(ime: InputMethodEntry) {
        val keyboardIme = keyboardEntry(ime)
        // Focus restarts deactivate/reactivate the same fcitx input method and can emit one
        // or more duplicate IMChangeEvents. Only a real input-method/sub-mode change is an
        // explicit user move away from a manually selected numeric layout. Releasing it for
        // a duplicate event would undo the restart preservation above on every key press.
        val attached = windowManager.isAttached(this)
        val heightBefore = if (attached) TextKeyboard.currentLayoutHeightPercentOverride() else null
        val rowHeightScaleBefore = if (attached) currentKeyboardHeightScaleFactor() else 1f
        val changed = inputLifecycleTracker.onInputMethodUpdate(keyboardIme)
        if (changed) {
            // Defer rebuilding until the new IME and cleared layer state are applied together.
            TextKeyboard.releaseManualNumericLayoutOnImeUpdate(deferRefresh = true)
            clearAllLayerOverrides(deferRefresh = true)
        }
        // Publish the new input method before resolving the height again: the comparison below
        // relies on currentLayoutHeightPercentOverride() seeing the updated entry.
        syncCurrentInputMethod(keyboardIme)
        if (changed) TextKeyboard.revalidateNumericLayoutOverride()
        currentKeyboard?.onInputMethodUpdate(keyboardIme)
        // Detached keyboards can prepare their next layout while a panel remains visible.
        // The window manager will size the container once when the keyboard is attached.
        if (!attached) return
        notifyBarLayoutChanged()
        val heightAfter = TextKeyboard.currentLayoutHeightPercentOverride()
        // Avoid the IME-window height update path when the resolved keyboard height did not
        // actually change. This runs on every input method/sub-mode update (e.g. pressing
        // shift to toggle language) and used to be an unconditional, expensive window relayout.
        if (heightBefore != heightAfter || rowHeightScaleBefore != currentKeyboardHeightScaleFactor()) {
            service.inputView?.onKeyboardHeightSourceChanged()
        }
    }

    override fun onReturnKeyDrawableUpdate(resourceId: Int) {
        currentKeyboard?.onReturnDrawableUpdate(resourceId)
        currentKeyboard?.onReturnDrawableOverride(returnKeyDrawable.iconThemeDrawable)
    }

    override fun onPreeditEmptyStateUpdate(empty: Boolean) {
        preeditEmpty = empty
        updateCompositionState()
    }

    override fun onInputPanelUpdate(data: FcitxEvent.InputPanelEvent.Data) {
        // Keep the raw panel data: onCandidateUpdate re-derives aux actions from it, and
        // must not block on the fcitx thread to fetch it.
        lastPanelData = data
        val auxActions = parseAuxActions(data)
        if (auxActions == lastAuxActions) {
            currentKeyboard?.updatePinyinSelector(data, FcitxDaemon.currentInputSession)
            return
        }
        lastAuxActions = auxActions
        applyAuxActions(auxActions)
    }

    override fun onCandidateUpdate(data: FcitxEvent.CandidateListEvent.Data) {
        candidateEmpty = data.candidates.isEmpty()
        updateCompositionState()
        // Use the panel snapshot broadcast to us rather than
        // `fcitx.runImmediately { inputPanelCached }`: runImmediately is runBlocking on the
        // fcitx single-thread dispatcher, and this callback fires on every keystroke, so it
        // stalled the main thread behind whatever fcitx was doing (dictionary lookups,
        // config reloads) — visible as typing lag and, on slow devices, an ANR.
        val auxActions = parseAuxActions(lastPanelData)
        if (auxActions != lastAuxActions) {
            lastAuxActions = auxActions
            applyAuxActions(auxActions)
        }
    }

    override fun onAttached() {
        codeChoiceDisplayPreference.registerOnChangeListener(codeChoiceDisplayListener)
        codeChoiceDisplay = codeChoiceDisplayPreference.getValue()
        IconThemeManager.addOnChangedListener(iconThemeListener)
        currentKeyboard?.let {
            it.keyActionListener = keyActionListener
            it.popupActionListener = popupActionListener
            it.auxBarListener = { scrollable, pinned ->
                service.inputView?.updateAuxBar(
                    (scrollable + pinned).filter { a -> !a.isSeparator }, keyActionListener
                )
            }
            it.onAttach()
        }
        // Picker/clipboard/etc. keep this essential window and its rows in memory.
        // Catch up with changes made while its icon-theme listener was detached.
        refreshIconThemeIfNeeded()
        applyPendingFontRefresh()
        viewTasks.post { applyPendingFontRefresh() }
        refreshAuxBar()
        notifyBarLayoutChanged()
        service.inputView?.requestBlurRefresh(retryFrames = 8)
    }

    override fun beforeAttached() {
        if (!usesCompanionKeyboardHeightOverride()) {
            clearCompanionKeyboardHeightOverride()
        }
    }

    override fun onDetached() {
        codeChoiceDisplayPreference.unregisterOnChangeListener(codeChoiceDisplayListener)
        IconThemeManager.removeOnChangedListener(iconThemeListener)
        currentKeyboard?.let {
            it.onDetach()
            it.keyActionListener = null
            it.popupActionListener = null
            it.auxBarListener = null
        }
        service.inputView?.clearAuxBar()
        popup.dismissAll()
    }

    // Call this when
    // 1) the keyboard window was newly attached
    // 2) currently keyboard window is attached and switchLayout was used
    private fun notifyBarLayoutChanged() {
        bar.onKeyboardLayoutSwitched(
            numericLayoutShowing(),
            currentKeyboard?.firstRowKeyDefs.orEmpty()
        )
    }

    fun updateBounds() {
        currentKeyboard?.updateBounds()
    }

    fun currentKeyBoundsInKeyboard(): List<android.graphics.Rect> {
        return currentKeyboard?.keyBoundsInKeyboard() ?: emptyList()
    }

    fun setTextScale(scale: Float) {
        currentTextScale = scale
        keyboards.values.forEach { it.setTextScale(scale) }
    }

    fun setHorizontalGapScale(scale: Float) {
        val target = scale.coerceIn(0.5f, 1f)
        currentKeyboard?.setHorizontalGapScale(target)
    }

    fun currentKeyboardHeightScaleFactor(): Float {
        return currentKeyboard?.keyboardHeightScaleFactor() ?: 1f
    }

    fun currentKeyboardHeightPercentOverride(): Int? {
        return currentKeyboard?.preferredKeyboardHeightPercentOverride()
            ?: companionHeightPercentOverride.takeIf { usesCompanionKeyboardHeightOverride() }
    }

    fun companionKeyboardHeightPercentOverride(): Int? = companionHeightPercentOverride

    fun companionKeyboardHeightPxOverride(): Int? = companionHeightPxOverride

    fun prepareCompanionKeyboardHeightPercentOverride() {
        service.inputView?.captureCurrentKeyboardHeightPxForCompanion()?.let {
            companionHeightPxOverride = it
        }
        companionHeightPercentOverride = service.inputView?.captureCurrentKeyboardHeightPercentForCompanion()
            ?: TextKeyboard.currentLayoutHeightPercentOverride()
            ?: currentKeyboard?.preferredKeyboardHeightPercentOverride()
            ?: companionHeightPercentOverride.takeIf { usesCompanionKeyboardHeightOverride() }
    }

    fun updateCurrentKeyboardHeightPercentOverride(percent: Int): Boolean {
        return if (currentKeyboard is TextKeyboard) {
            TextKeyboard.setCurrentLayoutHeightPercentOverride(percent)
        } else {
            false
        }
    }
}
