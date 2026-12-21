/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.ui.main.settings.behavior.webdav

import android.Manifest
import android.content.pm.PackageManager
import android.os.Build
import android.os.Bundle
import android.text.InputType
import android.view.Gravity
import android.view.View
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import androidx.activity.result.contract.ActivityResultContracts
import androidx.core.content.ContextCompat
import androidx.lifecycle.lifecycleScope
import com.google.android.material.appbar.MaterialToolbar as Toolbar
import com.google.android.material.button.MaterialButton
import com.google.android.material.button.MaterialButtonToggleGroup
import com.google.android.material.materialswitch.MaterialSwitch
import com.google.android.material.textfield.MaterialAutoCompleteTextView
import com.google.android.material.textfield.TextInputLayout
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.data.webdav.WebDavSchedule
import org.fcitx.fcitx5.android.data.webdav.WebDavSyncPreferences
import org.fcitx.fcitx5.android.data.webdav.WebDavSyncScheduler
import org.fcitx.fcitx5.android.ui.common.SettingsUiActivity
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorUi
import org.fcitx.fcitx5.android.utils.settingsColor

/**
 * Schedules for the WebDAV sync: every H h M min, or every day at H:M. Both modes share the same
 * hour / minute dropdowns, so switching the mode keeps the numbers the user just picked.
 */
class WebDavScheduleActivity : SettingsUiActivity() {
    private lateinit var enabledSwitch: MaterialSwitch
    private lateinit var notifySwitch: MaterialSwitch
    private lateinit var modeGroup: MaterialButtonToggleGroup
    private lateinit var hourInput: MaterialAutoCompleteTextView
    private lateinit var minuteInput: MaterialAutoCompleteTextView
    private lateinit var summary: TextView
    private lateinit var hint: TextView

    private val preferences by lazy { WebDavSyncPreferences(this) }
    private var rendering = false

    private val notificationPermission =
        registerForActivityResult(ActivityResultContracts.RequestPermission()) { }
    private var selectedHour = WebDavSchedule.DEFAULT_HOUR
    private var selectedMinute = 0

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        buildUi()
        render(preferences.loadSchedule())
    }

    override fun onSupportNavigateUp(): Boolean {
        onBackPressedDispatcher.onBackPressed()
        return true
    }

    private fun buildUi() {
        val root = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        val toolbar = Toolbar(this).apply {
            id = R.id.toolbar
            setTitle(R.string.webdav_sync_schedule_open)
            setNavigationIcon(R.drawable.ic_baseline_arrow_back_24)
            setNavigationContentDescription(androidx.appcompat.R.string.abc_action_bar_up_description)
        }
        root.addView(toolbar)

        val scroll = ScrollView(this)
        val page = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(16), dp(16), dp(16), dp(24))
        }
        scroll.addView(page)

        val card = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(20), dp(20), dp(20), dp(20))
        }
        card.addView(sectionTitle(R.string.webdav_sync_schedule_title))
        card.addView(
            TextView(this).apply {
                setText(R.string.webdav_sync_schedule_description)
                textSize = 14f
                setTextColor(settingsColor(com.google.android.material.R.attr.colorOnSurfaceVariant))
            },
            LinearLayout.LayoutParams(-1, -2).apply { topMargin = dp(6) }
        )

        enabledSwitch = MaterialSwitch(this).apply {
            setText(R.string.webdav_sync_schedule_enable)
            textSize = 16f
            minHeight = dp(48)
            setOnCheckedChangeListener { _, _ -> onChanged() }
        }
        card.addView(enabledSwitch, LinearLayout.LayoutParams(-1, -2).apply { topMargin = dp(16) })

        notifySwitch = MaterialSwitch(this).apply {
            setText(R.string.webdav_notify_switch)
            textSize = 14f
            minHeight = dp(48)
            setOnCheckedChangeListener { _, checked ->
                if (rendering) return@setOnCheckedChangeListener
                preferences.notifyOnResult = checked
                if (checked && needsNotificationPermission()) {
                    notificationPermission.launch(Manifest.permission.POST_NOTIFICATIONS)
                }
            }
        }
        card.addView(notifySwitch, LinearLayout.LayoutParams(-1, -2).apply { topMargin = dp(4) })

        modeGroup = MaterialButtonToggleGroup(this).apply {
            isSingleSelection = true
            isSelectionRequired = false
            addOnButtonCheckedListener { _, _, isChecked -> if (isChecked) onChanged() }
        }
        val intervalButton = MaterialButton(
            this, null, com.google.android.material.R.attr.materialButtonOutlinedStyle
        ).apply {
            id = View.generateViewId()
            setText(R.string.webdav_sync_schedule_interval)
            isAllCaps = false
            textSize = 14f
            isCheckable = true
            minHeight = dp(48)
        }
        val dailyButton = MaterialButton(
            this, null, com.google.android.material.R.attr.materialButtonOutlinedStyle
        ).apply {
            id = View.generateViewId()
            setText(R.string.webdav_sync_schedule_daily)
            isAllCaps = false
            textSize = 14f
            isCheckable = true
            minHeight = dp(48)
        }
        modeGroup.addView(intervalButton, LinearLayout.LayoutParams(0, -2, 1f))
        modeGroup.addView(dailyButton, LinearLayout.LayoutParams(0, -2, 1f))
        card.addView(
            modeGroup,
            LinearLayout.LayoutParams(-1, -2).apply { topMargin = dp(8) }
        )

        val row = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        val hourField = dropdown(R.string.webdav_sync_schedule_hour_label, HOURS.map(::formatNumber)) { index ->
            selectedHour = HOURS[index]
        }
        hourInput = hourField.second
        val minuteField = dropdown(
            R.string.webdav_sync_schedule_minute_label,
            MINUTES.map(::formatNumber)
        ) { index -> selectedMinute = MINUTES[index] }
        minuteInput = minuteField.second
        row.addView(
            hourField.first,
            LinearLayout.LayoutParams(0, -2, 1f).apply { marginEnd = dp(8) }
        )
        row.addView(
            minuteField.first,
            LinearLayout.LayoutParams(0, -2, 1f).apply { marginStart = dp(8) }
        )
        card.addView(row, LinearLayout.LayoutParams(-1, -2).apply { topMargin = dp(12) })

        summary = TextView(this).apply {
            textSize = 18f
            setTextColor(settingsColor(androidx.appcompat.R.attr.colorPrimary))
        }
        card.addView(
            summary,
            LinearLayout.LayoutParams(-1, -2).apply { topMargin = dp(20) }
        )

        page.addView(EditorUi.card(this, card), LinearLayout.LayoutParams(-1, -2))

        hint = TextView(this).apply {
            setText(R.string.webdav_sync_schedule_hint)
            textSize = 13f
            setTextColor(settingsColor(com.google.android.material.R.attr.colorOnSurfaceVariant))
        }
        page.addView(hint, LinearLayout.LayoutParams(-1, -2).apply { topMargin = dp(16) })

        root.addView(scroll, LinearLayout.LayoutParams(-1, 0, 1f))
        setContentView(root)
        setSupportActionBar(toolbar)
    }

    private fun dropdown(
        labelRes: Int,
        labels: List<String>,
        onSelected: (Int) -> Unit
    ): Pair<TextInputLayout, MaterialAutoCompleteTextView> {
        val layout = TextInputLayout(this).apply {
            boxBackgroundMode = TextInputLayout.BOX_BACKGROUND_OUTLINE
            hint = getString(labelRes)
            endIconMode = TextInputLayout.END_ICON_DROPDOWN_MENU
            setEndIconContentDescription(labelRes)
        }
        val field = MaterialAutoCompleteTextView(this).apply {
            inputType = InputType.TYPE_NULL
            isCursorVisible = false
            setSimpleItems(labels.toTypedArray())
            setOnClickListener { showDropDown() }
            setOnItemClickListener { _, _, position, _ ->
                onSelected(position.coerceIn(0, labels.lastIndex))
                onChanged()
            }
        }
        layout.addView(field, LinearLayout.LayoutParams(-1, -2))
        return layout to field
    }

    private fun render(schedule: WebDavSchedule) {
        rendering = true
        enabledSwitch.isChecked = schedule.enabled
        notifySwitch.isChecked = preferences.notifyOnResult
        val daily = schedule.mode == WebDavSchedule.Mode.DAILY
        modeGroup.check(if (daily) modeGroup.getChildAt(1).id else modeGroup.getChildAt(0).id)
        selectedHour = if (daily) schedule.hour else schedule.normalizedIntervalMinutes / 60
        selectedMinute = nearestMinute(
            if (daily) schedule.minute else schedule.normalizedIntervalMinutes % 60
        )
        hourInput.setText(formatNumber(selectedHour), false)
        minuteInput.setText(formatNumber(selectedMinute), false)
        updateControls()
        updateSummary()
        rendering = false
    }

    private fun onChanged() {
        if (rendering) return
        val schedule = currentSchedule()
        if (schedule != preferences.loadSchedule()) {
            preferences.saveSchedule(schedule)
            applySchedule()
        }
        updateControls()
        updateSummary()
    }

    private fun currentSchedule(): WebDavSchedule {
        val minutes = selectedHour * 60 + selectedMinute
        return WebDavSchedule(
            enabled = enabledSwitch.isChecked,
            mode = if (modeGroup.checkedButtonId == modeGroup.getChildAt(1).id) {
                WebDavSchedule.Mode.DAILY
            } else {
                WebDavSchedule.Mode.INTERVAL
            },
            intervalMinutes = minutes,
            hour = selectedHour,
            minute = selectedMinute
        )
    }

    private fun updateControls() {
        val enabled = enabledSwitch.isChecked
        modeGroup.getChildAt(0)?.isEnabled = enabled
        modeGroup.getChildAt(1)?.isEnabled = enabled
        hourInput.isEnabled = enabled
        minuteInput.isEnabled = enabled
    }

    private fun updateSummary() {
        summary.text = WebDavScheduleText.nextSync(this, currentSchedule(), preferences.nextSyncAt)
    }

    /** A schedule without a usable server URL stays stored but is not enqueued. */
    private fun applySchedule() {
        val schedule = preferences.loadSchedule()
        val config = preferences.load()
        val active = schedule.enabled && config != null && config.isValid()
        val effective = if (active) schedule else schedule.copy(enabled = false)
        lifecycleScope.launch {
            withContext(Dispatchers.IO) { WebDavSyncScheduler.apply(applicationContext, effective) }
            updateSummary()
        }
    }

    private fun needsNotificationPermission(): Boolean =
        Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU &&
            ContextCompat.checkSelfPermission(
                this,
                Manifest.permission.POST_NOTIFICATIONS
            ) != PackageManager.PERMISSION_GRANTED

    private fun sectionTitle(res: Int): TextView = TextView(this).apply {
        setText(res)
        textSize = 16f
        setPadding(0, 0, 0, 0)
        gravity = Gravity.START
        setTextColor(settingsColor(com.google.android.material.R.attr.colorOnSurface))
    }

    private fun nearestMinute(value: Int): Int {
        val index = (value.coerceIn(0, 59) + MINUTE_STEP / 2) / MINUTE_STEP
        return MINUTES[index.coerceIn(0, MINUTES.lastIndex)]
    }

    private fun formatNumber(value: Int): String = String.format(java.util.Locale.US, "%02d", value)

    private fun dp(value: Int): Int = (value * resources.displayMetrics.density).toInt()

    companion object {
        private const val MINUTE_STEP = 15
        private val HOURS = (0..23).toList()
        private val MINUTES = (0..59 step MINUTE_STEP).toList()
    }
}
