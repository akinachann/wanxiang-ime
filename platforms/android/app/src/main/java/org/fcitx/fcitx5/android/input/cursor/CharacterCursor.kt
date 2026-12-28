/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 * SPDX-FileCopyrightText: Copyright 2026 Fcitx5 for Android Contributors
 */
package org.fcitx.fcitx5.android.input.cursor

import android.icu.text.BreakIterator
import android.view.inputmethod.InputConnection
import java.util.Locale
import kotlin.math.abs

/**
 * 光标附近的一段编辑器文本，用于按字形簇（而非 UTF-16 单位）计算光标目标，
 * 避免把 emoji、ZWJ 组合表情、国旗或组合附加符拆开。
 *
 * @param base [text] 首字符在编辑器中的 UTF-16 位置
 */
internal class CharacterCursor(private val text: String, private val base: Int) {

    /**
     * 从 [position] 移动 [offset] 个完整字符，返回编辑器中的 UTF-16 位置，到达文本边界即停住。
     * [position] 不在这段文本内时返回 null。
     */
    fun move(position: Int, offset: Int): Int? {
        val origin = position - base
        if (origin !in 0..text.length) return null
        if (offset == 0) return position
        val iterator = BreakIterator.getCharacterInstance(Locale.ROOT)
        iterator.setText(text)
        var local = origin
        for (step in 0 until abs(offset)) {
            // 开头和结尾要先判断：following / preceding 在文本边界外的行为不值得依赖
            if (local == if (offset < 0) 0 else text.length) break
            local = if (offset < 0) iterator.preceding(local) else iterator.following(local)
        }
        return base + local
    }

    companion object {
        // 单个组合表情通常不超过 16 个 UTF-16 单位，按两倍留余量，并多读一段上下文
        // 供国旗（区域指示符两两成对）等依赖前文的断字规则使用
        private const val CONTEXT_LENGTH = 128
        private const val LENGTH_PER_CHARACTER = 32
        private const val MAX_CHARACTERS = 1024

        /**
         * 读取选区 [start], [end] 附近的文本，[characters] 为单次移动的最大字符数。
         * 编辑器不提供文本，或读到的内容与选区明显不符时返回 null。
         */
        fun read(ic: InputConnection, start: Int, end: Int, characters: Int): CharacterCursor? {
            val length = CONTEXT_LENGTH +
                LENGTH_PER_CHARACTER * characters.coerceIn(0, MAX_CHARACTERS)
            val before = ic.getTextBeforeCursor(length, 0) ?: return null
            // 光标不在开头却读到空文本，说明编辑器并未真正提供内容
            if (before.length > start || before.isEmpty() && start > 0) return null
            val selected = if (start == end) "" else ic.getSelectedText(0) ?: return null
            if (selected.length != end - start) return null
            val after = ic.getTextAfterCursor(length, 0) ?: return null
            return CharacterCursor("$before$selected$after", start - before.length)
        }
    }
}
