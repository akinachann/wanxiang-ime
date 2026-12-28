/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 * SPDX-FileCopyrightText: Copyright 2021-2023 Fcitx5 for Android Contributors
 */
package org.fcitx.fcitx5.android.input.picker

import android.annotation.SuppressLint
import android.content.Context
import android.content.res.ColorStateList
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.LayerDrawable
import android.graphics.drawable.RippleDrawable
import android.text.TextUtils
import android.view.Gravity
import android.view.View
import android.widget.LinearLayout
import android.widget.TextView
import androidx.core.graphics.ColorUtils
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.data.theme.Theme
import org.fcitx.fcitx5.android.input.keyboard.KeyActionListener
import org.fcitx.fcitx5.android.input.popup.PopupActionListener
import splitties.dimensions.dp

/** Keep the keyboard palette but flatten transparent colors so the wallpaper cannot show through. */
internal fun Theme.pickerBackgroundColor(keyBorder: Boolean): Int {
    val base = ColorUtils.compositeColors(backgroundColor, if (isDark) Color.BLACK else Color.WHITE)
    return if (keyBorder) base else ColorUtils.compositeColors(keyboardColor, base)
}

/** The expression switcher sits above the same category and key layout used for symbols. */
@SuppressLint("ViewConstructor")
class PickerLayout(
    context: Context,
    theme: Theme,
    key: PickerWindow.Key,
    catalogType: SymbolCatalogType,
    columns: Int,
    textSize: Float,
    policy: PickerPolicy,
    keyActionListener: KeyActionListener,
    popupActionListener: PopupActionListener,
    onCommitText: (String, () -> Unit) -> Unit,
    onSwitchExpression: (PickerWindow.Key) -> Unit
) : LinearLayout(context) {

    val symbolPanel = SymbolPanelUi(
        ctx = context,
        theme = theme,
        catalogType = catalogType,
        columns = columns,
        textSize = textSize,
        policy = policy,
        keyActionListener = keyActionListener,
        popupActionListener = popupActionListener,
        onCommitText = onCommitText
    )

    init {
        orientation = VERTICAL
        if (key != PickerWindow.Key.Symbol) {
            addView(expressionSwitcher(theme, key, onSwitchExpression), LayoutParams(
                LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT
            ))
        }
        addView(symbolPanel.root, LayoutParams(LayoutParams.MATCH_PARENT, 0, 1f))
    }

    private fun expressionSwitcher(
        theme: Theme,
        current: PickerWindow.Key,
        onSwitch: (PickerWindow.Key) -> Unit
    ): View = LinearLayout(context).apply {
        orientation = HORIZONTAL
        gravity = Gravity.CENTER
        val tabs = listOf(
            PickerWindow.Key.Emoji to R.string.emoji_picker_tab_emoji,
            PickerWindow.Key.Kaomoji to R.string.emoji_picker_tab_kaomoji
        )
        for ((target, label) in tabs) {
            val active = target == current
            addView(TextView(context).apply {
                setText(label)
                textSize = 14f
                gravity = Gravity.CENTER
                minimumHeight = context.dp(44)
                minWidth = context.dp(72)
                setPadding(context.dp(12), 0, context.dp(12), 0)
                setSingleLine(true)
                ellipsize = TextUtils.TruncateAt.END
                isSelected = active
                isFocusable = true
                setTextColor(theme.keyTextColor)
                if (active) setTypeface(typeface, Typeface.BOLD)
                val indicator = if (active) LayerDrawable(arrayOf(GradientDrawable().apply {
                    setColor(theme.genericActiveBackgroundColor)
                    cornerRadius = context.dp(1f)
                })).apply {
                    setLayerSize(0, context.dp(18), context.dp(2))
                    setLayerGravity(0, Gravity.BOTTOM or Gravity.CENTER_HORIZONTAL)
                } else null
                background = RippleDrawable(
                    ColorStateList.valueOf(theme.keyPressHighlightColor), indicator,
                    GradientDrawable().apply {
                        setColor(Color.WHITE)
                        cornerRadius = context.dp(10f)
                    }
                )
                setOnClickListener { if (!active) onSwitch(target) }
            }, LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT))
        }
    }
}
