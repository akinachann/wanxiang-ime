/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 * SPDX-FileCopyrightText: Copyright 2026 Fcitx5 for Android Contributors
 */
package org.fcitx.fcitx5.android.ui.common

import android.content.res.ColorStateList
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.drawable.Drawable
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.RippleDrawable
import android.view.Gravity
import android.view.View
import android.view.ViewTreeObserver
import android.widget.LinearLayout
import android.widget.TextView
import androidx.core.graphics.ColorUtils
import androidx.preference.ListPreference
import androidx.preference.Preference
import androidx.preference.PreferenceCategory
import androidx.preference.PreferenceGroup
import androidx.preference.PreferenceViewHolder
import androidx.recyclerview.widget.RecyclerView
import androidx.recyclerview.widget.SimpleItemAnimator
import com.google.android.material.R as MaterialR
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.ui.main.settings.search.SettingsSearchPreference
import org.fcitx.fcitx5.android.utils.settingsColor
import java.util.WeakHashMap

/** Applies continuous section shapes to ordinary rows while keeping custom layouts independent. */
internal class SettingsPreferenceListStyle(
    private val recyclerView: RecyclerView,
    private val screen: () -> PreferenceGroup
) : RecyclerView.ItemDecoration(), RecyclerView.OnChildAttachStateChangeListener {

    private val context = recyclerView.context
    private val pageColor = context.settingsColor(MaterialR.attr.colorSurface)
    private val sectionColor = context.settingsColor(MaterialR.attr.colorSurfaceContainer).let {
        if (it == pageColor) context.settingsColor(MaterialR.attr.colorSurfaceContainerLow) else it
    }
    private val divider = Paint().apply {
        color = context.settingsColor(MaterialR.attr.colorOutlineVariant)
        strokeWidth = context.resources.displayMetrics.density.coerceAtLeast(1f) * 0.75f
    }
    private val searchColor = context.settingsColor(MaterialR.attr.colorSurfaceContainerHigh)
    private val foreground = context.settingsColor(MaterialR.attr.colorOnSurface)
    private var observedAdapter: RecyclerView.Adapter<*>? = null
    private var positionsDirty = true
    private val preferencesByPosition = mutableMapOf<Int, Preference>()

    private fun preferenceAt(position: Int): Preference? {
        if (positionsDirty) {
            preferencesByPosition.clear()
            val positions = recyclerView.adapter as? PreferenceGroup.PreferencePositionCallback
            if (positions != null) {
                fun visit(group: PreferenceGroup) {
                    for (index in 0 until group.preferenceCount) {
                        val preference = group.getPreference(index)
                        val adapterPosition = positions.getPreferenceAdapterPosition(preference)
                        if (adapterPosition >= 0) preferencesByPosition[adapterPosition] = preference
                        if (preference is PreferenceGroup) visit(preference)
                    }
                }
                visit(screen())
            }
            positionsDirty = false
        }
        return preferencesByPosition[position]
    }
    private val rowBackgrounds = WeakHashMap<View, Drawable?>()
    private var drawObserver: ViewTreeObserver? = null
    private val attachment = object : View.OnAttachStateChangeListener {
        override fun onViewAttachedToWindow(view: View) {
            drawObserver = view.viewTreeObserver.also { it.addOnPreDrawListener(beforeDraw) }
        }

        override fun onViewDetachedFromWindow(view: View) = removeDrawListener()
    }
    private val beforeDraw = ViewTreeObserver.OnPreDrawListener {
        if (recyclerView.adapter !== observedAdapter) {
            observeAdapter()
            refresh()
        }
        // Preference binding can replace a row's background without detaching its holder.
        // Restore only replaced backgrounds, so switches and custom controls keep their shape.
        for (index in 0 until recyclerView.childCount) {
            val row = recyclerView.getChildAt(index)
            if (!rowBackgrounds.containsKey(row) || row.background !== rowBackgrounds[row]) {
                styleRow(row)
            }
        }
        true
    }
    private var refreshScheduled = false
    private val refreshRows = Runnable {
        refreshScheduled = false
        observeAdapter()
        recyclerView.invalidateItemDecorations()
        for (index in 0 until recyclerView.childCount) styleRow(recyclerView.getChildAt(index))
    }

    private val adapterObserver = object : RecyclerView.AdapterDataObserver() {
        override fun onChanged() = refresh()

        override fun onItemRangeChanged(positionStart: Int, itemCount: Int) = refresh()

        override fun onItemRangeInserted(positionStart: Int, itemCount: Int) = refresh()

        override fun onItemRangeRemoved(positionStart: Int, itemCount: Int) = refresh()

        override fun onItemRangeMoved(fromPosition: Int, toPosition: Int, itemCount: Int) = refresh()
    }

    fun attach() {
        recyclerView.setBackgroundColor(pageColor)
        recyclerView.addItemDecoration(this)
        recyclerView.addOnChildAttachStateChangeListener(this)
        recyclerView.addOnAttachStateChangeListener(attachment)
        if (recyclerView.isAttachedToWindow) attachment.onViewAttachedToWindow(recyclerView)
        (recyclerView.itemAnimator as? SimpleItemAnimator)?.supportsChangeAnimations = false
        observeAdapter()
        refresh()
    }

    fun detach() {
        observedAdapter?.unregisterAdapterDataObserver(adapterObserver)
        observedAdapter = null
        recyclerView.removeCallbacks(refreshRows)
        refreshScheduled = false
        recyclerView.removeOnChildAttachStateChangeListener(this)
        recyclerView.removeOnAttachStateChangeListener(attachment)
        removeDrawListener()
        rowBackgrounds.clear()
        recyclerView.removeItemDecoration(this)
    }

    override fun getItemOffsets(
        outRect: android.graphics.Rect,
        view: View,
        parent: RecyclerView,
        state: RecyclerView.State
    ) {
        val adapter = parent.adapter ?: return
        val position = parent.getChildAdapterPosition(view)
        if (position == RecyclerView.NO_POSITION || position >= adapter.itemCount) return

        val preference = preferenceAt(position)
        val previous = preferenceAt(position - 1)
        outRect.left = dp(16f)
        outRect.right = dp(16f)
        outRect.top = dp(when {
            position == 0 -> 8f
            preference is PreferenceCategory -> 20f
            previous is PreferenceCategory -> 0f
            preference?.isSectionNeighbor(previous) == true -> 0f
            else -> 8f
        })
        outRect.bottom = dp(when {
            position == adapter.itemCount - 1 -> 16f
            preference is PreferenceCategory -> 8f
            else -> 0f
        })
    }

    override fun onDrawOver(canvas: Canvas, parent: RecyclerView, state: RecyclerView.State) {
        for (index in 0 until parent.childCount) {
            val row = parent.getChildAt(index)
            val position = parent.getChildAdapterPosition(row)
            if (position == RecyclerView.NO_POSITION ||
                preferenceAt(position)?.isSectionNeighbor(preferenceAt(position + 1)) != true) continue
            val text = row.findViewById<View>(R.id.settings_row_text) ?: continue
            val rtl = row.layoutDirection == View.LAYOUT_DIRECTION_RTL
            val y = row.y + row.height - divider.strokeWidth / 2
            canvas.drawLine(row.x + if (rtl) 0 else text.left, y,
                row.x + if (rtl) text.right else row.width, y, divider)
        }
    }

    override fun onChildViewAttachedToWindow(view: View) {
        styleRow(view)
    }

    override fun onChildViewDetachedFromWindow(view: View) {
        rowBackgrounds.remove(view)
    }

    private fun removeDrawListener() {
        drawObserver?.takeIf { it.isAlive }?.removeOnPreDrawListener(beforeDraw)
        drawObserver = null
    }

    private fun observeAdapter() {
        val adapter = recyclerView.adapter
        if (adapter === observedAdapter) return
        observedAdapter?.unregisterAdapterDataObserver(adapterObserver)
        observedAdapter = adapter
        positionsDirty = true
        adapter?.registerAdapterDataObserver(adapterObserver)
    }

    private fun refresh() {
        positionsDirty = true
        if (refreshScheduled) return
        refreshScheduled = true
        recyclerView.post(refreshRows)
    }

    private fun styleRow(view: View) {
        val adapter = recyclerView.adapter ?: return
        val position = recyclerView.getChildAdapterPosition(view)
        if (position == RecyclerView.NO_POSITION || position >= adapter.itemCount) return

        val preference = preferenceAt(position) ?: run {
            // Adapter replacement may leave the old position map visible for one frame.
            positionsDirty = true
            preferenceAt(position)
        } ?: return
        (recyclerView.getChildViewHolder(view) as? PreferenceViewHolder)?.apply {
            isDividerAllowedAbove = false
            isDividerAllowedBelow = false
        }
        if (preference is PreferenceCategory) {
            view.background = null
            rowBackgrounds[view] = null
            view.clipToOutline = false
            return
        }

        when {
            preference is SettingsSearchPreference -> {
                view.background = settingsSectionShape(searchColor, dp(12f).toFloat())
            }
            preference.isSectionRow -> {
                val top = dp(if (preference.isSectionNeighbor(preferenceAt(position - 1))) 0f else 18f).toFloat()
                val bottom = dp(if (preference.isSectionNeighbor(preferenceAt(position + 1))) 0f else 18f).toFloat()
                val shape = settingsSectionShape(sectionColor, top, bottom)
                view.background = if (preference.isSelectable) {
                    settingsRowRipple(foreground, shape, settingsSectionShape(Color.WHITE, top, bottom))
                } else {
                    shape
                }
                styleValue(view, preference is ListPreference)
            }
        }
        rowBackgrounds[view] = view.background
    }

    private fun styleValue(view: View, isEnum: Boolean) {
        val column = view.findViewById<LinearLayout>(R.id.settings_row_text) ?: return
        val title = column.findViewById<TextView>(android.R.id.title) ?: return
        val summary = column.findViewById<TextView>(android.R.id.summary) ?: return
        val config = context.resources.configuration
        val available = (recyclerView.width.takeIf { it > 0 }
            ?: context.resources.displayMetrics.widthPixels) - dp(108f) -
            if (view.findViewById<View>(android.R.id.icon)?.visibility == View.VISIBLE) dp(56f) else 0
        val textWidth = title.paint.measureText(title.text.toString()) +
            summary.paint.measureText(summary.text.toString()) + dp(12f)
        val inline = isEnum && config.fontScale <= 1.2f && config.screenWidthDp >= 360 &&
            !summary.text.isNullOrBlank() && textWidth <= available &&
            title.paint.measureText(title.text.toString()) <= (available - dp(12f)) / 1.85f &&
            summary.paint.measureText(summary.text.toString()) <= (available - dp(12f)) * 0.85f / 1.85f
        column.orientation = if (inline) LinearLayout.HORIZONTAL else LinearLayout.VERTICAL
        column.gravity = if (inline) Gravity.CENTER_VERTICAL else Gravity.START
        title.layoutParams = LinearLayout.LayoutParams(
            if (inline) 0 else LinearLayout.LayoutParams.MATCH_PARENT,
            LinearLayout.LayoutParams.WRAP_CONTENT, if (inline) 1f else 0f)
        summary.layoutParams = LinearLayout.LayoutParams(
            if (inline) 0 else LinearLayout.LayoutParams.MATCH_PARENT,
            LinearLayout.LayoutParams.WRAP_CONTENT, if (inline) 0.85f else 0f
        ).apply {
            if (inline) marginStart = dp(12f) else topMargin = dp(3f)
        }
        summary.gravity = if (inline) Gravity.END else Gravity.START
    }

    private val Preference.isSectionRow get() = layoutResource == R.layout.preference_settings_row

    private fun Preference.isSectionNeighbor(other: Preference?): Boolean =
        isSectionRow && other?.isSectionRow == true && parent === other.parent

    private fun dp(value: Float): Int =
        (value * context.resources.displayMetrics.density + 0.5f).toInt()
}

internal fun settingsSectionShape(color: Int, top: Float, bottom: Float = top) = GradientDrawable().apply {
    cornerRadii = floatArrayOf(top, top, top, top, bottom, bottom, bottom, bottom)
    setColor(color)
}

internal fun settingsRowRipple(onSurface: Int, surface: Drawable?, mask: Drawable) = RippleDrawable(
    ColorStateList.valueOf(ColorUtils.setAlphaComponent(onSurface, 24)), surface, mask
)
