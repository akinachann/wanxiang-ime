/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.ui.common

import android.view.View
import android.os.Looper
import android.widget.FrameLayout
import android.widget.BaseAdapter
import android.widget.TextView
import android.view.ViewGroup
import org.robolectric.Shadows.shadowOf
import android.widget.Button
import android.widget.CheckedTextView
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.junit.Assert.*
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [Config.OLDEST_SDK], qualifiers = "zh-rCN-w360dp-h640dp-mdpi",
    application = FcitxApplication::class, shadows = [EditorApplicationShadow::class])
class SettingsChoicesTest {
    class Host : SettingsUiActivity()

    @Test fun openingStartsWithFirstOptionAndOnlyMarksTheCurrentChoice() {
        val controller = Robolectric.buildActivity(Host::class.java).setup().visible()
        val host = controller.get()
        val anchor = Button(host)
        host.setContentView(anchor)
        shadowOf(Looper.getMainLooper()).idle()
        assertTrue("Popup anchor must be attached", anchor.isAttachedToWindow)
        anchor.measure(View.MeasureSpec.makeMeasureSpec(320, View.MeasureSpec.EXACTLY),
            View.MeasureSpec.makeMeasureSpec(48, View.MeasureSpec.EXACTLY))
        anchor.layout(0, 0, 320, 48)
        val labels = listOf("全拼", "自然码", "小鹤双拼", "微软双拼", "智能ABC")
        var selected = -1
        try {
            repeat(2) {
                val popup = requireNotNull(showSettingsChoices(host, labels, 1) { selected = it })
                try {
                    shadowOf(Looper.getMainLooper()).idle()
                    val list = requireNotNull(popup.listView)
                    val adapter = list.adapter
                    assertEquals(labels.size, adapter.count)
                    assertEquals(ViewGroup.LayoutParams.MATCH_PARENT, popup.window!!.attributes.width)
                    assertEquals(ViewGroup.LayoutParams.MATCH_PARENT, popup.window!!.attributes.height)
                    assertNotNull(popup.findViewById<View>(R.id.settings_editor_back))
                    assertEquals(0, list.firstVisiblePosition)
                    labels.forEachIndexed { index, label ->
                        val row = adapter.getView(index, null, list) as CheckedTextView
                        assertEquals(label, row.text.toString())
                        assertEquals(index == 1, row.isChecked)
                    }
                    if (it == 1) {
                        list.performItemClick(null, 0, adapter.getItemId(0))
                        assertEquals(0, selected)
                    }
                } finally {
                    popup.dismiss()
                }
            }
        } finally {
            controller.pause().stop().destroy()
        }
    }

    @Test fun longLabelsKeepAllEntriesAndAllowWrapping() {
        val controller = Robolectric.buildActivity(Host::class.java).setup().visible()
        val host = controller.get()
        val anchor = Button(host)
        host.setContentView(anchor)
        shadowOf(Looper.getMainLooper()).idle()
        assertTrue("Popup anchor must be attached", anchor.isAttachedToWindow)
        try {
            val labels = List(30) { "很长的输入方案名称".repeat(8) + it }
            val popup = requireNotNull(showSettingsChoices(host, labels, 29) {})
            try {
                shadowOf(Looper.getMainLooper()).idle()
                val list = requireNotNull(popup.listView)
                assertEquals(30, list.adapter.count)
                assertEquals(0, list.firstVisiblePosition)
                val last = list.adapter.getView(29, null, list) as CheckedTextView
                assertEquals(labels.last(), last.text.toString())
                assertTrue(last.isChecked)
                assertNull(last.ellipsize)
                assertTrue(last.maxLines > 1)
            } finally {
                popup.dismiss()
            }
        } finally {
            controller.pause().stop().destroy()
        }
    }

    @Test fun settingsChoiceRevealsAnOffscreenCheckedItem() {
        val controller = Robolectric.buildActivity(Host::class.java).setup().visible()
        val labels = List(30) { "选项 $it" }
        try {
            val dialog = requireNotNull(showSettingsChoices(controller.get(), labels,
                selected = labels.lastIndex, revealSelected = true) {})
            try {
                val list = requireNotNull(dialog.listView)
                val width = View.MeasureSpec.makeMeasureSpec(300, View.MeasureSpec.EXACTLY)
                val height = View.MeasureSpec.makeMeasureSpec(240, View.MeasureSpec.EXACTLY)
                shadowOf(Looper.getMainLooper()).idle()
                repeat(2) {
                    list.measure(width, height)
                    list.layout(0, 0, 300, 240)
                    shadowOf(Looper.getMainLooper()).idle()
                }
                assertEquals(labels.lastIndex, list.checkedItemPosition)
                assertTrue(labels.lastIndex in list.firstVisiblePosition..list.lastVisiblePosition)
            } finally {
                dialog.dismiss()
            }
        } finally {
            controller.pause().stop().destroy()
        }
    }

    @Test fun editorPageSharesRowsAndStartsAtFirstEvenWhenLastIsChecked() {
        val controller = Robolectric.buildActivity(Host::class.java).setup().visible()
        val host = controller.get()
        val labels = Array(30) { "方案 $it" }
        var chosen = -1
        var confirmed = -1
        val dialog = SettingsChoiceDialogBuilder(host)
            .setTitle("方案")
            .setSettingsChoices(labels, labels.lastIndex) { _, index -> chosen = index }
            .setPositiveButton(android.R.string.ok) { _, _ -> confirmed = chosen }
            .setNegativeButton(android.R.string.cancel, null).create()
        try {
            val initialWidth = dialog.window!!.attributes.width
            assertEquals(ViewGroup.LayoutParams.MATCH_PARENT, initialWidth)
            dialog.show()
            shadowOf(Looper.getMainLooper()).idle()
            assertEquals(initialWidth, dialog.window!!.attributes.width)
            val list = requireNotNull(dialog.listView)
            assertEquals(0, list.firstVisiblePosition)
            assertEquals(labels.lastIndex, list.checkedItemPosition)
            assertEquals(labels.size, list.adapter.count)
            assertTrue(list.adapter is SettingsChoiceAdapter)
            list.performItemClick(null, 0, 0)
            assertEquals(0, chosen)
            assertEquals(-1, confirmed)
            assertTrue(dialog.isShowing)
            val first = list.adapter.getView(0, null, list) as CheckedTextView
            assertTrue(first.isChecked)
            dialog.getButton(android.content.DialogInterface.BUTTON_POSITIVE).performClick()
            shadowOf(Looper.getMainLooper()).idle()
            assertEquals(0, confirmed)
        } finally {
            dialog.dismiss()
            controller.pause().stop().destroy()
        }
    }

    @Test fun backCancelsMultiSelectWithoutCommittingAndActionsShareOneRow() {
        val controller = Robolectric.buildActivity(Host::class.java).setup().visible()
        var saved = false
        var cancelled = false
        val page = SettingsEditorPageBuilder(controller.get())
            .setTitle("方案")
            .setMultiChoiceItems(arrayOf("中文", "英文"), booleanArrayOf(true, false)) { _, _, _ -> }
            .setNeutralButton("恢复默认", null)
            .setNegativeButton("放弃更改", null)
            .setPositiveButton("保存设置") { _, _ -> saved = true }
            .setOnCancelListener { cancelled = true }
            .show()
        try {
            shadowOf(Looper.getMainLooper()).idle()
            val root = requireNotNull(page.findViewById<View>(R.id.settings_editor_page))
            root.measure(View.MeasureSpec.makeMeasureSpec(320, View.MeasureSpec.EXACTLY),
                View.MeasureSpec.makeMeasureSpec(600, View.MeasureSpec.EXACTLY))
            root.layout(0, 0, 320, 600)
            val actions = listOf(android.content.DialogInterface.BUTTON_NEUTRAL,
                android.content.DialogInterface.BUTTON_NEGATIVE, android.content.DialogInterface.BUTTON_POSITIVE)
                .map { page.getButton(it) }
            assertTrue(actions.all { it.width > 0 && it.top == actions.first().top })
            assertTrue(actions.zipWithNext().all { (left, right) -> left.right <= right.left })
            assertTrue(page.listView.isItemChecked(0))
            requireNotNull(page.findViewById<View>(R.id.settings_editor_back)).performClick()
            shadowOf(Looper.getMainLooper()).idle()
            assertTrue(cancelled)
            assertFalse(saved)
            assertFalse(page.isShowing)
        } finally {
            page.dismiss()
            controller.pause().stop().destroy()
        }
    }

    @Test fun formHasRoomForTheFieldAndTheImeSwitcherStaysCompact() {
        val controller = Robolectric.buildActivity(Host::class.java).setup().visible()
        val host = controller.get()
        val field = android.widget.EditText(host)
        val editor = SettingsEditorPageBuilder(host).setTitle("编辑").setView(field)
            .setPositiveButton(android.R.string.ok, null).show()
        try {
            shadowOf(Looper.getMainLooper()).idle()
            assertTrue(field.isAttachedToWindow)
            assertEquals(ViewGroup.LayoutParams.MATCH_PARENT, editor.window!!.attributes.height)
            editor.dismiss()
            val switcher = ImeChoiceDialogBuilder(host, ChoiceWidth(220, 340))
                .setSettingsChoices(arrayOf("中文", "英文"), 1) { _, _ -> }.show()
            try {
                assertTrue(switcher.window!!.attributes.width in 1..340)
                assertEquals(ViewGroup.LayoutParams.WRAP_CONTENT, switcher.window!!.attributes.height)
                assertNull(switcher.findViewById<View>(R.id.settings_editor_page))
            } finally { switcher.dismiss() }
        } finally {
            editor.dismiss()
            controller.pause().stop().destroy()
        }
    }

    @Test fun widthPolicySupportsFixedBoundsAndNarrowWindows() {
        val controller = Robolectric.buildActivity(Host::class.java).setup().visible()
        val host = controller.get()
        try {
            val adapter = SettingsChoiceAdapter(host, listOf("全拼", "自然码"), 1)
            val density = host.resources.displayMetrics.density
            fun dp(n: Int) = (n * density + 0.5f).toInt()
            assertEquals(dp(192), measureChoiceWidth(host, adapter, dp(320), ChoiceWidth.fixed(192)))
            assertEquals(dp(120), measureChoiceWidth(host, adapter, dp(120), ChoiceWidth.fixed(192)))
            val measured = measureChoiceWidth(host, adapter, dp(320), ChoiceWidth(160, 220))
            assertTrue(measured in dp(160)..dp(220))
        } finally { controller.pause().stop().destroy() }
    }

    @Test fun recycledColorPreviewRowsUseSharedSelectionAndDoNotLeakSwatches() {
        val controller = Robolectric.buildActivity(Host::class.java).setup().visible()
        val host = controller.get()
        try {
            val adapter = SettingsChoiceAdapter(host, listOf("绿", "默认"), 0,
                listOf(android.graphics.Color.GREEN, null))
            val parent = FrameLayout(host)
            val row = adapter.getView(0, null, parent) as CheckedTextView
            assertTrue(row.isChecked)
            assertNotNull(row.compoundDrawablesRelative[0])
            val recycled = adapter.getView(1, row, parent) as CheckedTextView
            assertSame(row, recycled)
            assertFalse(recycled.isChecked)
            assertNull(recycled.compoundDrawablesRelative[0])
        } finally { controller.pause().stop().destroy() }
    }

    @Test fun measuringRecycledDetachedTextRowsAssignsLayoutParamsBeforeRebinding() {
        val controller = Robolectric.buildActivity(Host::class.java).setup().visible()
        val host = controller.get()
        try {
            var reused = false
            val labels = listOf("全拼", "自然码", "小鹤双拼", "很长的输入方案名称".repeat(8))
            val adapter = object : BaseAdapter() {
                override fun getCount() = labels.size
                override fun getItem(position: Int) = labels[position]
                override fun getItemId(position: Int) = position.toLong()
                override fun getView(position: Int, convertView: View?, parent: ViewGroup): View {
                    if (convertView != null) {
                        assertNotNull("A measured row must have layout parameters before reuse", convertView.layoutParams)
                        reused = true
                    }
                    return (convertView as? TextView ?: TextView(host)).apply {
                        text = labels[position]
                    }
                }
            }
            val density = host.resources.displayMetrics.density
            val max = (280 * density + 0.5f).toInt()
            val width = measureChoiceWidth(host, adapter, max, ChoiceWidth())
            assertTrue(reused)
            assertTrue(width in 1..max)
        } finally { controller.pause().stop().destroy() }
    }

}
