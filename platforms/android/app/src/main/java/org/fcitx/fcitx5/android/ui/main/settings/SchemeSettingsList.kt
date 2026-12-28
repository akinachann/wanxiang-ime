/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.ui.main.settings

import android.content.Context
import android.content.res.ColorStateList
import android.graphics.Color
import android.text.TextUtils
import android.view.Gravity
import android.view.View
import android.view.ViewGroup.LayoutParams.MATCH_PARENT
import android.view.ViewGroup.LayoutParams.WRAP_CONTENT
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.ProgressBar
import android.widget.TextView
import org.fcitx.fcitx5.android.ui.common.SettingsEditorPageBuilder
import org.fcitx.fcitx5.android.ui.common.settingsRowRipple
import org.fcitx.fcitx5.android.ui.common.settingsSectionShape
import org.fcitx.fcitx5.android.ui.common.showSettingsChoices
import androidx.core.view.ViewCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.isVisible
import androidx.core.widget.NestedScrollView
import com.google.android.material.checkbox.MaterialCheckBox
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.core.RimeRuntimeSetting
import org.fcitx.fcitx5.android.core.RimeRuntimeSettingMode
import org.fcitx.fcitx5.android.utils.settingsColor

private fun RimeRuntimeSetting.summary(): String? =
    values.filter { it.selected }.joinToString("、") { it.label }.ifEmpty { null }

internal fun RimeRuntimeSetting.selectedValues(checked: BooleanArray): List<String> =
    values.filterIndexed { index, _ -> checked[index] }.map { it.value }

// Keep the engine-defined values and schema ownership. Only prioritize the
// familiar settings in the same order as desktop; do not synthesize defaults.
internal fun List<RimeRuntimeSetting>.inSchemeDisplayOrder(): List<RimeRuntimeSetting> =
    sortedBy {
        when (it.group) {
            "input_types" -> 0
            "page_size" -> 1
            "aux_types" -> 2
            "fuzzy_types" -> 3
            else -> 4
        }
    }

internal data class MultiItem(
    val selected: Boolean,
    val id: String,
    val label: String,
    val runtimeSettings: List<RimeRuntimeSetting> = emptyList(),
    val current: Boolean = false,
    val failed: Boolean = false,
    val runtimeSettingsLoaded: Boolean = runtimeSettings.isNotEmpty(),
    val keyboardBindingAvailable: Boolean = false,
) {
    val canExpand get() = !failed &&
        (runtimeSettings.isNotEmpty() || (selected && (!runtimeSettingsLoaded || keyboardBindingAvailable)))
}

/** Expansion is UI state, separate from the persisted enabled scheme list. */
internal class SchemeExpansionState(
    items: List<MultiItem>, restored: Set<String>? = null,
) {
    private val expandable = items.filter { it.canExpand }.map { it.id }.toSet()
    val expanded = (restored ?: emptySet()).intersect(expandable).toMutableSet()

    fun toggle(id: String) {
        if (id in expandable && !expanded.remove(id)) expanded.add(id)
    }

    fun onEnabled(id: String, enabled: Boolean) {
        if (enabled && id in expandable) expanded.add(id) else expanded.remove(id)
    }
}

/** The scheme-specific presentation; generic multiselect pages keep their original adapter. */
internal class SchemeSettingsList(
    private val context: Context,
    items: List<MultiItem>,
    private val minimum: Int,
    restoredSchemes: Set<String>?,
    private val onSelectionChanged: () -> Unit,
    private val onMinimumReached: () -> Unit,
    private val onSettingChanged: (RimeRuntimeSetting, List<String>) -> Unit,
    private val onLoadSettings: (MultiItem) -> Unit,
    private val onChooseKeyboard: ((MultiItem, (String) -> Unit) -> Unit)? = null,
    private val keyboardSummary: (MultiItem) -> String = { "" },
) {
    private val models = items.associateBy { it.id }.toMutableMap()
    val entries get() = models.values.toList()
    private val expansion = SchemeExpansionState(items, restoredSchemes)
    val expandedSchemes get() = expansion.expanded.toSet()
    private val pending = mutableSetOf<Pair<String, String>>()
    private val rows = mutableMapOf<Pair<String, String>, SettingRow>()
    private val schemeRows = mutableListOf<SchemeRow>()
    private val pendingLoads = mutableSetOf<String>()
    private val failedLoads = mutableSetOf<String>()
    private var deploying = false

    private fun loadSettings(id: String) {
        val item = models.getValue(id)
        if (deploying || !item.canExpand || item.runtimeSettingsLoaded ||
            !pendingLoads.add(id)) return
        failedLoads.remove(id)
        schemeRows.firstOrNull { it.id == id }?.refresh()
        onLoadSettings(item)
    }

    fun loadExpanded() {
        expandedSchemes.forEach(::loadSettings)
    }

    fun finishLoading(id: String, settings: List<RimeRuntimeSetting>?) {
        pendingLoads.remove(id)
        val item = models[id] ?: return
        if (settings != null) {
            models[id] = item.copy(runtimeSettings = settings, runtimeSettingsLoaded = true)
            if (settings.isEmpty() && !item.keyboardBindingAvailable) expansion.expanded.remove(id)
            schemeRows.firstOrNull { it.id == id }?.buildSettings(settings)
        } else {
            failedLoads.add(id)
        }
        schemeRows.firstOrNull { it.id == id }?.refresh()
    }

    fun refreshKeyboardSummaries() {
        schemeRows.forEach { it.refreshKeyboardSummary() }
    }

    fun setDeploying(value: Boolean) {
        deploying = value
        schemeRows.forEach { it.refresh() }
        rows.values.forEach { it.update(null) }
    }
    private fun dp(n: Int) = (n * context.resources.displayMetrics.density + 0.5f).toInt()
    private fun color(attr: Int) = context.settingsColor(attr)
    private val onSurfaceColor = color(com.google.android.material.R.attr.colorOnSurface)
    private val secondary = color(com.google.android.material.R.attr.colorOnSurfaceVariant)
    private val primary = color(androidx.appcompat.R.attr.colorPrimary)
    private val surface = color(com.google.android.material.R.attr.colorSurface)
    private val section = color(com.google.android.material.R.attr.colorSurfaceContainerLow)
    private val currentSection = color(com.google.android.material.R.attr.colorSurfaceContainerHigh)
    private val content = column().apply { setPaddingRelative(dp(16), dp(8), dp(16), dp(16)) }
    val root = NestedScrollView(context).apply {
        isFillViewport = true
        clipToPadding = false
        setBackgroundColor(surface)
        addView(content, android.widget.FrameLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT))
        ViewCompat.setOnApplyWindowInsetsListener(this) { _, insets ->
            val bottom = insets.getInsets(WindowInsetsCompat.Type.navigationBars()).bottom
            setPadding(0, 0, 0, bottom)
            insets
        }
    }

    init {
        for (item in items) {
            val row = SchemeRow(item).also { schemeRows.add(it) }
            content.addView(row.card, LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply {
                bottomMargin = dp(8)
            })
        }
    }

    private fun column() = LinearLayout(context).apply { orientation = LinearLayout.VERTICAL }
    private fun line() = LinearLayout(context).apply {
        orientation = LinearLayout.HORIZONTAL
        gravity = Gravity.CENTER_VERTICAL
    }
    private fun label(value: String, size: Float, tint: Int = onSurfaceColor) = TextView(context).apply {
        text = value
        textSize = size
        setTextColor(tint)
    }
    private fun View.clickSurface(action: () -> Unit) {
        background = settingsRowRipple(onSurfaceColor, null, settingsSectionShape(Color.WHITE, dp(8).toFloat()))
        isFocusable = true
        setOnClickListener { action() }
    }
    private fun rowIcon(expandable: Boolean = false) = ImageView(context).apply {
        setImageResource(if (expandable) R.drawable.ic_baseline_expand_more_24 else R.drawable.ic_settings_chevron)
        imageTintList = ColorStateList.valueOf(secondary)
        importantForAccessibility = View.IMPORTANT_FOR_ACCESSIBILITY_NO
    }

    private inner class SchemeRow(initial: MultiItem) {
        val id = initial.id
        private val body = column().apply { setPaddingRelative(dp(48), 0, dp(4), dp(4)) }
        private val bindingSummary = label("", 14f, secondary)
        private val bindingRow = line().apply {
            minimumHeight = dp(52)
            addView(label(context.getString(R.string.rime_schema_keyboard), 15f),
                LinearLayout.LayoutParams(0, WRAP_CONTENT, 1f))
            addView(bindingSummary.apply { gravity = Gravity.END; maxLines = 2 },
                LinearLayout.LayoutParams(0, WRAP_CONTENT, 1f))
            addView(rowIcon(), LinearLayout.LayoutParams(dp(24), dp(24)))
            clickSurface {
                val item = models.getValue(this@SchemeRow.id)
                if (!deploying && item.selected && !item.failed)
                    onChooseKeyboard?.invoke(item) { bindingSummary.text = it }
            }
        }
        private val retry = label(context.getString(R.string.rime_runtime_settings_retry), 14f, primary).apply {
            minimumHeight = dp(48)
            gravity = Gravity.CENTER_VERTICAL
            clickSurface { loadSettings(this@SchemeRow.id) }
        }
        private val arrow = rowIcon(expandable = true)
        private val loading = ProgressBar(context, null, android.R.attr.progressBarStyleSmall).apply {
            isVisible = false
            isIndeterminate = true
        }
        private val header = line().apply {
            minimumHeight = dp(56)
            setPaddingRelative(0, dp(3), dp(4), dp(3))
        }
        private val title = line().apply { minimumHeight = dp(52) }
        private val check = MaterialCheckBox(context).apply {
            isChecked = initial.selected
            contentDescription = initial.label
        }
        val card = column().apply {
            background = settingsSectionShape(if (initial.current) currentSection else section, dp(20).toFloat())
            setPaddingRelative(dp(4), 0, dp(8), 0)
        }

        init {
            val names = column().apply {
                addView(label(initial.label, 16f).apply { setTypeface(typeface, android.graphics.Typeface.BOLD) })
                if (initial.current) addView(label(context.getString(R.string.rime_schema_current), 13f, primary))
            }
            title.addView(names, LinearLayout.LayoutParams(0, WRAP_CONTENT, 1f))
            if (initial.failed) {
                title.alpha = 0.5f
                title.addView(label("!", 18f, secondary).apply {
                    contentDescription = context.getString(R.string.rime_scheme_deploy_failed)
                    setPaddingRelative(dp(8), 0, dp(8), 0)
                })
            }
            title.addView(arrow, LinearLayout.LayoutParams(dp(20), dp(20)))
            title.addView(loading, LinearLayout.LayoutParams(dp(20), dp(20)))
            title.clickSurface {
                if (!deploying && models.getValue(id).canExpand) {
                    expansion.toggle(id)
                    refresh()
                    if (id in expansion.expanded) loadSettings(id)
                }
            }
            header.addView(check, LinearLayout.LayoutParams(dp(48), dp(48)))
            header.addView(title, LinearLayout.LayoutParams(0, WRAP_CONTENT, 1f))
            card.addView(header)
            card.addView(body)
            buildSettings(initial.runtimeSettings)
            check.setOnClickListener {
                val item = models.getValue(id)
                val enabled = check.isChecked
                if (deploying || (enabled && item.failed)) {
                    check.isChecked = item.selected
                } else if (!enabled && entries.count { it.selected && !it.failed } <= minimum && !item.failed) {
                    check.isChecked = true
                    onMinimumReached()
                } else if (enabled != item.selected) {
                    models[id] = item.copy(selected = enabled)
                    expansion.onEnabled(id, enabled)
                    onSelectionChanged()
                }
                refresh()
            }
            refresh()
        }

        fun buildSettings(settings: List<RimeRuntimeSetting>) {
            body.removeAllViews()
            rows.keys.removeAll { it.first == id }
            val ordered = settings.inSchemeDisplayOrder()
            val insertAt = ordered.indexOfFirst { it.group == "input_types" }.let { if (it < 0) 0 else it + 1 }
            ordered.forEachIndexed { index, setting ->
                if (index == insertAt && initialBindingAvailable()) body.addView(bindingRow)
                val row = SettingRow(id, setting)
                rows[id to setting.group] = row
                body.addView(row.root)
            }
            if (insertAt == ordered.size && initialBindingAvailable()) body.addView(bindingRow)
            body.addView(retry)
            refreshKeyboardSummary()
        }

        fun refreshKeyboardSummary() {
            if (initialBindingAvailable()) bindingSummary.text = keyboardSummary(models.getValue(id))
        }

        private fun initialBindingAvailable() = models.getValue(id).keyboardBindingAvailable

        fun refresh() {
            val item = models.getValue(id)
            check.isEnabled = !deploying && (!item.failed || item.selected)
            check.alpha = if (item.failed) 0.5f else 1f
            val expandable = item.canExpand
            title.isEnabled = !deploying && expandable
            title.isClickable = title.isEnabled
            title.isFocusable = title.isEnabled
            val expanded = expandable && id in expansion.expanded
            val busy = id in pendingLoads
            retry.isVisible = id in failedLoads
            retry.isEnabled = !deploying && !busy
            body.isVisible = expanded &&
                (item.runtimeSettings.isNotEmpty() || item.keyboardBindingAvailable || retry.isVisible)
            bindingRow.isEnabled = !deploying && item.selected && !item.failed
            bindingRow.isClickable = bindingRow.isEnabled
            loading.isVisible = expanded && busy
            arrow.isVisible = expandable && !(expanded && busy)
            arrow.rotation = if (expanded) 180f else 0f
            ViewCompat.setStateDescription(title, if (expandable) context.getString(
                if (expanded) R.string.rime_settings_expanded else R.string.rime_settings_collapsed
            ) else null)
        }
    }

    private inner class SettingRow(private val schema: String, initial: RimeRuntimeSetting) {
        private var setting = initial
        private val key = schema to initial.group
        private val header = line().apply { minimumHeight = dp(52) }
        private val textColumn = column()
        private val name = label(initial.label, 15f)
        private val summary = label("", 14f, secondary).apply {
            gravity = Gravity.END
            maxLines = 2
            ellipsize = TextUtils.TruncateAt.END
        }
        private val arrow = rowIcon()
        private val progress = ProgressBar(context, null, android.R.attr.progressBarStyleSmall).apply {
            isVisible = false
            isIndeterminate = true
        }
        val root = column()

        init {
            val stacked = context.resources.configuration.fontScale > 1.2f ||
                context.resources.configuration.screenWidthDp < 360
            textColumn.orientation = if (stacked) LinearLayout.VERTICAL else LinearLayout.HORIZONTAL
            textColumn.gravity = Gravity.CENTER_VERTICAL
            summary.gravity = if (stacked) Gravity.START else Gravity.END
            if (stacked) {
                summary.maxLines = Int.MAX_VALUE
                summary.ellipsize = null
            }
            textColumn.addView(name, LinearLayout.LayoutParams(if (stacked) MATCH_PARENT else 0,
                WRAP_CONTENT, if (stacked) 0f else 1f).apply { if (!stacked) marginEnd = dp(12) })
            textColumn.addView(summary, LinearLayout.LayoutParams(if (stacked) MATCH_PARENT else 0,
                WRAP_CONTENT, if (stacked) 0f else 1f))
            header.addView(textColumn, LinearLayout.LayoutParams(0, WRAP_CONTENT, 1f))
            header.addView(arrow, LinearLayout.LayoutParams(dp(24), dp(24)))
            header.addView(progress, LinearLayout.LayoutParams(dp(20), dp(20)))
            root.addView(header)
            header.clickSurface {
                if (!setting.fixed && key !in pending) showChoices()
            }
            refresh()
        }

        private fun showChoices() {
            val original = setting
            if (original.mode == RimeRuntimeSettingMode.Multiple) {
                // Keep the draft on the page. Commit once, in schema order, against the
                // same runtime settings that supplied the labels (including an empty set).
                val checked = BooleanArray(original.values.size) { original.values[it].selected }
                SettingsEditorPageBuilder(context)
                    .setTitle(original.label)
                    .setMultiChoiceItems(original.values.map { it.label }.toTypedArray(), checked) { _, i, on ->
                        checked[i] = on
                    }
                    .setPositiveButton(android.R.string.ok) { _, _ ->
                        if (header.isAttachedToWindow && setting == original) submit(original.selectedValues(checked))
                    }
                    .show()
                return
            }
            showSettingsChoices(context, setting.values.map { it.label },
                setting.values.indexOfFirst { it.selected },
                title = setting.label, revealSelected = true) { index ->
                if (header.isAttachedToWindow && setting == original) {
                    original.values.getOrNull(index)?.let { submit(listOf(it.value)) }
                }
            }
        }

        private fun submit(values: List<String>) {
            if (deploying || models.getValue(schema).failed ||
                setting.fixed || values == setting.selected || !pending.add(key)) return
            refresh()
            onSettingChanged(setting, values)
        }

        fun update(value: RimeRuntimeSetting?) {
            if (value != null) setting = value
            refresh()
        }

        private fun refresh() {
            val busy = key in pending
            val editable = !deploying && !models.getValue(schema).failed && !setting.fixed && !busy
            val selected = if (setting.mode == RimeRuntimeSettingMode.Multiple && setting.selected.size > 3) {
                context.getString(R.string.rime_settings_selected_count, setting.selected.size)
            } else setting.summary() ?: context.getString(R.string.none)
            summary.text = if (setting.fixed) {
                context.getString(R.string.rime_setting_fixed_value, selected)
            } else selected
            header.isEnabled = editable
            header.isClickable = editable
            header.isFocusable = editable
            arrow.isVisible = editable
            progress.isVisible = busy
        }
    }

    fun finishSetting(schema: String, group: String, updated: RimeRuntimeSetting?) {
        pending.remove(schema to group)
        if (updated != null) {
            val item = models.getValue(schema)
            models[schema] = item.copy(runtimeSettings = item.runtimeSettings.map {
                if (it.group == group) updated else it
            })
        }
        rows[schema to group]?.update(updated)
    }
}
