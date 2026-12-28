/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 * SPDX-FileCopyrightText: Copyright 2021-2026 Fcitx5 for Android Contributors
 */
package org.fcitx.fcitx5.android.input.picker

import androidx.core.content.ContextCompat
import androidx.transition.Transition
import org.fcitx.fcitx5.android.input.EditorSessionTracker
import org.fcitx.fcitx5.android.input.dependency.context
import org.fcitx.fcitx5.android.input.dependency.inputMethodService
import org.fcitx.fcitx5.android.input.dependency.theme
import org.fcitx.fcitx5.android.input.keyboard.CommonKeyActionListener
import org.fcitx.fcitx5.android.input.keyboard.KeyAction
import org.fcitx.fcitx5.android.input.keyboard.KeyActionListener
import org.fcitx.fcitx5.android.input.keyboard.KeyboardWindow
import org.fcitx.fcitx5.android.input.popup.PopupActionListener
import org.fcitx.fcitx5.android.input.popup.PopupComponent
import org.fcitx.fcitx5.android.input.wm.EssentialWindow
import org.fcitx.fcitx5.android.input.wm.InputWindow
import org.fcitx.fcitx5.android.input.wm.InputWindowManager
import org.mechdancer.dependency.manager.must

/** The picker takes the keyboard and toolbar space and supplies its own controls. */
class PickerWindow(
    override val key: Key,
    private val catalogType: SymbolCatalogType,
    private val columns: Int,
    private val textSize: Float,
    private val policy: PickerPolicy = DefaultPickerPolicy()
) : InputWindow.SimpleInputWindow<PickerWindow>(PickerWindow::class), EssentialWindow {

    enum class Key : EssentialWindow.Key {
        Symbol,
        Emoji,
        Kaomoji;

        companion object {
            /**
             * 颜文字面板的旧名。
             *
             * 2026-09-28 之前这个枚举叫 `Emoticon`，该名字**已经写进用户数据**：
             * 布局按键的 `subLabel`、宏的切层 `target`、`lastPickerType` 偏好。
             * 改名后必须继续能解析，否则存量用户的按键会变成「无效目标」而静默失效。
             */
            private const val LEGACY_KAOMOJI = "Emoticon"

            /**
             * 把布局文件 / 宏里保存的目标名解析成面板 [Key]。
             *
             * 命名沿用枚举名（`Symbol` / `Emoji` / `Kaomoji`），大小写不敏感；
             * 旧名 `Emoticon` 作为别名一并接受（见 [LEGACY_KAOMOJI]）。
             *
             * 返回 null 表示该目标不是符号面板，调用方应继续按文本层处理。
             */
            fun ofName(raw: String?): Key? {
                if (raw.isNullOrBlank()) return null
                val trimmed = raw.trim()
                if (trimmed.equals(LEGACY_KAOMOJI, ignoreCase = true)) return Kaomoji
                return entries.firstOrNull { it.name.equals(trimmed, ignoreCase = true) }
            }

            /**
             * 三个面板的层目标名，供宏编辑器的「切层目标」候选列表使用。
             *
             * 这几个名字同时是 [KeyAction.LayoutSwitchAction] 与
             * [KeyAction.LayerSwitchAction] 的合法目标（见 [KeyboardWindow.switchLayout]
             * 和 `handleLayerSwitchAction` 的 picker 路由），因此布局编辑器与宏编辑器
             * 共用同一份定义，避免两处漂移。
             */
            val layerTargetNames: List<String> = entries.map { it.name }
        }
    }

    private val theme by manager.theme()
    private val service by manager.inputMethodService()
    private val windowManager: InputWindowManager by manager.must()
    private val commonKeyActionListener: CommonKeyActionListener by manager.must()
    private val popup: PopupComponent by manager.must()

    private lateinit var pickerLayout: PickerLayout
    private var editor: EditorSessionTracker.Token? = null
    private var awaitingOneShot = false

    internal fun isForCurrentEditor(): Boolean = editor?.isCurrent() == true

    override fun enterAnimation(lastWindow: InputWindow): Transition? = null

    override fun exitAnimation(nextWindow: InputWindow): Transition? = null

    private val keyActionListener = KeyActionListener { it, source ->
        when (it) {
            KeyAction.ClosePickerAction -> {
                if (windowManager.isAttached(this)) windowManager.attachWindow(KeyboardWindow)
            }

            is KeyAction.LayoutSwitchAction -> {
                // Switch to NumberKeyboard before attaching KeyboardWindow
                (windowManager.getEssentialWindow(KeyboardWindow) as KeyboardWindow)
                    .switchLayout(it.act, fromUserKey = true)
                // The real switchLayout (detachCurrentLayout and attachLayout) in KeyboardWindow is postponed,
                // so we have to postpone attachWindow as well
                ContextCompat.getMainExecutor(context).execute {
                    windowManager.attachWindow(KeyboardWindow)
                }
            }

            is KeyAction.PickerSwitchAction -> {
                // 交给 CommonKeyActionListener：它还会调用
                // KeyboardWindow.prepareCompanionKeyboardHeightPercentOverride()，
                // 保证面板沿用主键盘的高度；自己 attach 会漏掉这一步导致高度跳变。
                commonKeyActionListener.listener.onKeyAction(it, source)
            }

            else -> {
                commonKeyActionListener.listener.onKeyAction(it, source)
            }
        }
    }

    private val popupActionListener: PopupActionListener by lazy {
        PopupActionListener { popup.listener.onPopupAction(it) }
    }

    private fun showExpressionPicker(target: Key) {
        if (editor?.isCurrent() == true && windowManager.isAttached(this)) {
            val locked = pickerLayout.symbolPanel.isLocked
            val next = windowManager.getEssentialWindow(target) as PickerWindow
            windowManager.attachWindow(next)
            next.pickerLayout.symbolPanel.isLocked = locked
        }
    }

    private fun commitItem(text: String, onAccepted: () -> Unit) {
        val openedEditor = editor ?: return
        if (awaitingOneShot) return
        val closeAfterCommit = !pickerLayout.symbolPanel.isLocked
        awaitingOneShot = closeAfterCommit
        commonKeyActionListener.commitPickerText(text, openedEditor) { accepted ->
            if (accepted) onAccepted()
            if (editor === openedEditor) {
                awaitingOneShot = false
                if (accepted && closeAfterCommit && !pickerLayout.symbolPanel.isLocked &&
                    windowManager.isAttached(this)
                ) {
                    windowManager.attachWindow(KeyboardWindow)
                }
            }
        }
    }

    override fun onCreateView() = PickerLayout(
        context,
        theme,
        key,
        catalogType,
        columns,
        textSize,
        policy,
        keyActionListener,
        popupActionListener,
        onCommitText = ::commitItem,
        onSwitchExpression = ::showExpressionPicker
    ).apply {
        pickerLayout = this
    }

    override fun onAttached() {
        editor = service.editorSession.capture()
        awaitingOneShot = false
        pickerLayout.symbolPanel.apply {
            isLocked = false
            // 重建同时会按当前字体配置重新绑定可见项
            attach()
            refresh()
            scrollToSelectedGroup()
        }
    }

    override fun onDetached() {
        editor = null
        pickerLayout.symbolPanel.detach()
        popup.dismissAll()
    }
}
