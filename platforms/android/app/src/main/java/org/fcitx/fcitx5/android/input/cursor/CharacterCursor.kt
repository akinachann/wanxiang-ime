/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 * SPDX-FileCopyrightText: Copyright 2026 Fcitx5 for Android Contributors
 */
package org.fcitx.fcitx5.android.input.cursor

import android.icu.text.BreakIterator
import android.os.Build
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

    private val iterator = BreakIterator.getCharacterInstance(Locale.ROOT).also { it.setText(text) }

    /**
     * 从 [position] 移动 [offset] 个完整字符，返回编辑器中的 UTF-16 位置，到达文本边界即停住。
     * [position] 不在这段文本内时返回 null。
     */
    fun move(position: Int, offset: Int): Int? {
        val origin = position - base
        if (origin !in 0..text.length) return null
        if (offset == 0) return position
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
        private const val MAX_WINDOW = 1024

        /** 仅在编辑器提供可信坐标时按字形簇移动，否则沿用原有的 UTF-16 偏移。 */
        fun read(
            ic: InputConnection, start: Int, end: Int, offsetStart: Int, offsetEnd: Int = 0
        ): CharacterCursor? {
            val steps = maxOf(abs(offsetStart), abs(offsetEnd)).coerceIn(0, MAX_WINDOW)
            val length = (CONTEXT_LENGTH + LENGTH_PER_CHARACTER * steps).coerceAtMost(MAX_WINDOW)
            return try {
                // 扩选时只读取移动方向的文字。getSelectedText 和 getSurroundingText
                // 都可能带回整个选区，不能让长按拖动反复传输大段文本。
                if (start < end && offsetStart < 0 && offsetEnd == 0) {
                    val before = ic.getTextBeforeCursor(length, 0) ?: return null
                    if (before.length != minOf(start, length)) return null
                    return CharacterCursor(before.toString(), start - before.length)
                }
                if (start < end && offsetStart == 0 && offsetEnd > 0) {
                    val after = ic.getTextAfterCursor(length, 0) ?: return null
                    return CharacterCursor(after.toString(), end)
                }
                if (end - start > MAX_WINDOW) return null
                // Android 12 起一次取得文本和绝对起点。快速连续移动时，编辑器
                // 可能尚未应用上一次 setSelection，不能把旧文本锚定在预测位置。
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                    val window = ic.getSurroundingText(length, length, 0)
                    if (window != null && window.offset >= 0 && window.text.isNotEmpty()) {
                        return CharacterCursor(window.text.toString(), window.offset)
                    }
                }
                val before = ic.getTextBeforeCursor(length, 0) ?: return null
                if (before.length != minOf(start, length)) return null
                val selected = if (start == end) "" else ic.getSelectedText(0) ?: return null
                if (selected.length != end - start) return null
                val after = ic.getTextAfterCursor(length, 0) ?: return null
                if (before.isEmpty() && selected.isEmpty() && after.isEmpty()) return null
                CharacterCursor("$before$selected$after", start - before.length)
            } catch (_: RuntimeException) {
                // 编辑器已切换或不支持读取文本，仍允许相对移动。
                null
            }
        }
    }
}
