/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 * SPDX-FileCopyrightText: Copyright 2026 Fcitx5 for Android Contributors
 */
package org.fcitx.fcitx5.android.input.keyboard

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * 空格键 KeyDef 的结构约束。
 *
 * 划动留在 BaseKeyboard 的空格视图绑定里，避免通用 Swipe 覆盖横向移动光标的阈值。
 * 长按固定走语音入口，布局仍可自定义点按和划动。
 *
 * 这是纯数据断言，不依赖 Android 运行时。
 */
class SpaceKeyDefTest {

    private val swipeAction = MacroAction(listOf(MacroStep.Tap(listOf(KeyRef.Fcitx("Left")))))

    @Test
    fun spaceKeyBehavesAsTapAndLongPressOnly() {
        val key = SpaceKey()
        assertTrue("轻点仍需上屏空格", key.behaviors.any { it is KeyDef.Behavior.Press })
        assertTrue("长按行为由 SpaceLongPressAction 分发", key.behaviors.any { it is KeyDef.Behavior.LongPress })
        assertEquals(2, key.behaviors.size)
    }

    @Test
    fun spaceKeyNeverRegistersSwipeBehavior() {
        val plain = SpaceKey()
        val withSwipe = SpaceKey(swipe = swipeAction, swipeLabel = "←")
        assertTrue(
            "划动必须留在设置驱动的手势监听器里，不能注册 Behavior.Swipe",
            plain.behaviors.none { it is KeyDef.Behavior.Swipe } &&
                withSwipe.behaviors.none { it is KeyDef.Behavior.Swipe }
        )
    }

    @Test
    fun spaceKeyNeverRegistersRepeatBehavior() {
        val plain = SpaceKey()
        val withSwipe = SpaceKey(swipe = swipeAction, swipeLabel = "←")
        assertTrue(
            "长按空格用于语音，不重复输入空格",
            plain.behaviors.none { it is KeyDef.Behavior.Repeat } &&
                withSwipe.behaviors.none { it is KeyDef.Behavior.Repeat }
        )
    }

    /** 划动标签非空时改用 AltText 外观，键面才会显示划动提示。 */
    @Test
    fun swipeLabelSwitchesToAltTextAppearance() {
        assertTrue(SpaceKey().appearance is KeyDef.Appearance.Text)
        val labelled = SpaceKey(swipe = swipeAction, swipeLabel = "←").appearance
        assertTrue(labelled is KeyDef.Appearance.AltText)
        assertEquals("←", (labelled as KeyDef.Appearance.AltText).altText)
    }

    @Test fun bothSpaceKeysKeepTheVoiceHoldWhenLoadingAnOlderLayout() {
        for (key in listOf(SpaceKey(), MiniSpaceKey())) {
            key.applyLayoutMacros(tap = swipeAction, up = swipeAction, down = null, long = swipeAction)
            assertEquals(KeyAction.SpaceLongPressAction,
                key.behaviors.filterIsInstance<KeyDef.Behavior.LongPress>().single().action)
            assertEquals(swipeAction, key.behaviors.filterIsInstance<KeyDef.Behavior.Press>().single().action)
            assertEquals(swipeAction, key.layoutMacros?.swipeUp)
        }
    }
}
