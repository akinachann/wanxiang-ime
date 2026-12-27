/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 * SPDX-FileCopyrightText: Copyright 2021-2026 Fcitx5 for Android Contributors
 */
package org.fcitx.fcitx5.android.input.picker

/** Symbols and Emoji use a grid. Kaomoji use two columns with full-width rows for long entries. */
fun symbolPicker(): PickerWindow = PickerWindow(
    key = PickerWindow.Key.Symbol,
    catalogType = SymbolCatalogType.Symbols,
    columns = 6,
    textSize = 18f
)

fun emojiPicker(): PickerWindow = PickerWindow(
    key = PickerWindow.Key.Emoji,
    catalogType = SymbolCatalogType.Emoji,
    columns = 6,
    textSize = 22f,
    policy = EmojiPickerPolicy()
)

fun kaomojiPicker(): PickerWindow = PickerWindow(
    key = PickerWindow.Key.Kaomoji,
    catalogType = SymbolCatalogType.Kaomoji,
    columns = 2,
    textSize = 15f
)
