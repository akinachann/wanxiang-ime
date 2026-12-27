/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 * SPDX-FileCopyrightText: Copyright 2026 Fcitx5 for Android Contributors
 */
package org.fcitx.fcitx5.android.input.picker

import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.data.prefs.ManagedPreferenceEnum

/** The category position applies to symbols, Emoji and kaomoji. */
enum class SymbolPanelStyle(override val stringRes: Int) : ManagedPreferenceEnum {
    Sidebar(R.string.symbol_panel_style_sidebar),
    BottomBar(R.string.symbol_panel_style_bottom_bar);
}
