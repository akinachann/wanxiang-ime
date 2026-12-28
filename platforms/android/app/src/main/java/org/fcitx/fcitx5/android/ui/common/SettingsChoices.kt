/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.ui.common

import android.content.Context
import android.content.DialogInterface
import android.content.res.ColorStateList
import android.graphics.Color
import android.graphics.Rect
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.RippleDrawable
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.widget.AbsListView
import android.widget.BaseAdapter
import android.widget.CheckedTextView
import android.widget.ListAdapter
import android.widget.ListView
import android.widget.TextView
import androidx.appcompat.app.AlertDialog
import androidx.core.view.doOnLayout
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.utils.settingsColor

/** Width of the choice content in dp, excluding window/background insets. */
data class ChoiceWidth(val minDp: Int = 160, val maxDp: Int = 280) {
    init { require(minDp > 0 && maxDp >= minDp) }

    companion object {
        fun fixed(dp: Int) = ChoiceWidth(dp, dp)
    }
}

private fun Context.choiceDp(n: Int) = (n * resources.displayMetrics.density + 0.5f).toInt()

/** The same rows and selected-state treatment are used in the IME switcher and setting pages. */
internal class SettingsChoiceAdapter(
    private val context: Context,
    private val labels: List<CharSequence>,
    var selected: Int,
    private val swatches: List<Int?> = emptyList(),
) : BaseAdapter() {
    private fun dp(n: Int) = context.choiceDp(n)
    override fun getCount() = labels.size
    override fun getItem(position: Int) = labels[position]
    override fun getItemId(position: Int) = position.toLong()
    override fun getView(position: Int, convertView: View?, parent: ViewGroup): View {
        val row = convertView as? CheckedTextView ?: CheckedTextView(context).apply {
            minHeight = dp(58)
            gravity = Gravity.CENTER_VERTICAL
            textSize = 16f
            isSingleLine = false
            maxLines = Int.MAX_VALUE
            ellipsize = null
            setPaddingRelative(dp(18), dp(12), dp(18), dp(12))
            setCheckMarkDrawable(R.drawable.ic_baseline_check_24)
            checkMarkTintList = ColorStateList(
                arrayOf(intArrayOf(android.R.attr.state_checked), intArrayOf()),
                intArrayOf(context.settingsColor(com.google.android.material.R.attr.colorOnSecondaryContainer), Color.TRANSPARENT)
            )
            setTextColor(context.settingsColor(com.google.android.material.R.attr.colorOnSurface))
        }
        // A detached row can already have a TextView layout after width measurement.
        // Assign list layout parameters before rebinding text, just as ListView does.
        if (row.layoutParams == null) {
            row.layoutParams = AbsListView.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT)
        }
        val checked = position == selected
        row.text = labels[position]
        val swatch = swatches.getOrNull(position)?.let { color ->
            GradientDrawable().apply {
                cornerRadius = dp(4).toFloat()
                setColor(color)
                setStroke(dp(1), context.settingsColor(com.google.android.material.R.attr.colorOutlineVariant))
                setBounds(0, 0, dp(20), dp(20))
            }
        }
        row.compoundDrawablePadding = if (swatch != null) dp(8) else 0
        row.setCompoundDrawablesRelative(swatch, null, null, null)
        row.isChecked = checked
        val surface = GradientDrawable().apply {
            cornerRadius = dp(12).toFloat()
            setColor(if (checked) context.settingsColor(com.google.android.material.R.attr.colorSecondaryContainer)
                else Color.TRANSPARENT)
        }
        row.setTextColor(context.settingsColor(if (checked)
            com.google.android.material.R.attr.colorOnSecondaryContainer
            else com.google.android.material.R.attr.colorOnSurface))
        val mask = GradientDrawable().apply {
            cornerRadius = dp(12).toFloat()
            setColor(Color.WHITE)
        }
        row.background = RippleDrawable(ColorStateList.valueOf(
            context.settingsColor(androidx.appcompat.R.attr.colorControlHighlight)), surface, mask)
        return row
    }
}

/** Measure every label in declaration order, including padding, icons and checkmarks. */
internal fun measureChoiceWidth(
    context: Context, adapter: ListAdapter, available: Int, width: ChoiceWidth,
): Int {
    val maxWidth = minOf(context.choiceDp(width.maxDp), available.coerceAtLeast(1))
    if (width.minDp == width.maxDp) return maxWidth
    val parent = ListView(context)
    var measured = minOf(context.choiceDp(width.minDp), maxWidth)
    var recycled: View? = null
    var previousType = -1
    for (position in 0 until adapter.count) {
        val type = adapter.getItemViewType(position)
        val row = adapter.getView(position, recycled.takeIf { type >= 0 && type == previousType }, parent)
        // Other business adapters may also return newly constructed, unattached views.
        // Never recycle a measured view without layout parameters.
        if (row.layoutParams == null) {
            row.layoutParams = AbsListView.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT)
        }
        row.measure(View.MeasureSpec.makeMeasureSpec(maxWidth, View.MeasureSpec.AT_MOST),
            View.MeasureSpec.makeMeasureSpec(0, View.MeasureSpec.UNSPECIFIED))
        measured = maxOf(measured, row.measuredWidth).coerceAtMost(maxWidth)
        recycled = row
        previousType = type
    }
    return measured
}

internal fun availableChoiceWidth(view: View): Int {
    val frame = Rect().also(view::getWindowVisibleDisplayFrame)
    val screen = view.resources.displayMetrics.widthPixels
    return minOf(screen, frame.width().takeIf { it > 0 } ?: screen)
        .minus(view.context.choiceDp(24)).coerceAtLeast(1)
}

/** The IME scheme switcher stays attached to the keyboard, outside settings navigation. */
internal class ImeChoiceDialogBuilder(context: Context, private val width: ChoiceWidth) :
    MaterialAlertDialogBuilder(context) {
    override fun create(): AlertDialog = super.create().also { dialog ->
        dialog.create()
        val window = dialog.window ?: return@also
        window.setGravity(Gravity.CENTER)
        window.setWindowAnimations(R.style.SettingsChoiceWindowAnimation)
        val list = dialog.listView ?: return@also
        val adapter = list.adapter ?: return@also
        list.setPaddingRelative(dialog.context.choiceDp(8), dialog.context.choiceDp(6),
            dialog.context.choiceDp(8), dialog.context.choiceDp(10))
        list.clipToPadding = false
        val decor = window.decorView
        val padding = Rect().also { decor.background?.getPadding(it) }
        val insets = padding.left + padding.right
        val available = availableChoiceWidth(decor)
        val contentWidth = measureChoiceWidth(dialog.context, adapter, available - insets, width)
        val maxContent = minOf(dialog.context.choiceDp(width.maxDp), (available - insets).coerceAtLeast(1))
        val title = dialog.findViewById<TextView>(androidx.appcompat.R.id.alertTitle)
        val titleWidth = title?.let {
            (it.paint.measureText(it.text.toString()) + dialog.context.choiceDp(48)).toInt()
        } ?: 0
        window.setLayout((maxOf(contentWidth, titleWidth).coerceAtMost(maxContent) + insets)
            .coerceAtMost(available), ViewGroup.LayoutParams.WRAP_CONTENT)
        list.setSelectionFromTop(0, 0)
    }
}

internal class SettingsChoiceDialogBuilder(
    context: Context,
    private val revealSelected: Boolean = false,
) : SettingsEditorPageBuilder(context) {
    override fun create(): AlertDialog = super.create().also { dialog ->
        val list = dialog.listView ?: return@also
        val adapter = list.adapter ?: return@also
        list.setSelectionFromTop(0, 0)
        dialog.setOnShowListener {
            val selected = list.checkedItemPosition
            if (revealSelected && selected in 0 until adapter.count) {
                list.doOnLayout {
                    val option = list.getChildAt(selected - list.firstVisiblePosition)
                    if (option == null || option.top < list.paddingTop ||
                        option.bottom > list.height - list.paddingBottom) {
                        list.setSelectionFromTop(selected, list.height / 3)
                    }
                }
            } else {
                list.setSelectionFromTop(0, 0)
            }
        }
    }
}

/** Keep native dialog buttons and confirmation callbacks; only choice rendering is shared. */
internal fun AlertDialog.Builder.setSettingsChoices(
    labels: Array<out CharSequence>, selected: Int,
    swatches: List<Int?> = emptyList(),
    onSelected: (DialogInterface, Int) -> Unit,
): AlertDialog.Builder {
    require(swatches.isEmpty() || swatches.size == labels.size)
    val adapter = SettingsChoiceAdapter(context, labels.toList(), selected, swatches)
    return setSingleChoiceItems(adapter, selected) { dialog, position ->
        adapter.selected = position
        adapter.notifyDataSetChanged()
        onSelected(dialog, position)
    }
}

/** A native dialog message replaces its list; use a separate hint view when both are needed. */
internal fun AlertDialog.Builder.setChoiceHint(hint: CharSequence): AlertDialog.Builder =
    setView(TextView(context).apply {
        text = hint
        textSize = 14f
        setTextColor(context.settingsColor(com.google.android.material.R.attr.colorOnSurfaceVariant))
        setPadding(context.choiceDp(16), context.choiceDp(8), context.choiceDp(16), context.choiceDp(8))
    })

/** Open a setting as a full-size page. Keyboard-attached menus belong to input popup components. */
internal fun showSettingsChoices(
    context: Context, labels: List<String>, selected: Int,
    title: CharSequence? = null,
    revealSelected: Boolean = false,
    onSelected: (Int) -> Unit,
): AlertDialog? {
    if (labels.isEmpty()) return null
    return SettingsChoiceDialogBuilder(context, revealSelected).apply {
        if (title != null) setTitle(title)
        setSettingsChoices(labels.toTypedArray(), selected) { dialog, position ->
            dialog.dismiss()
            onSelected(position)
        }
    }.show()
}
