/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.dialog

import android.app.Activity
import android.view.ContextThemeWrapper
import android.widget.CheckedTextView
import android.widget.FrameLayout
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.ui.common.SettingsChoiceAdapter
import org.fcitx.fcitx5.android.ui.common.SettingsChoiceDialogBuilder
import org.fcitx.fcitx5.android.ui.common.setSettingsChoices
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.junit.Assert.*
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [Config.OLDEST_SDK], application = FcitxApplication::class, shadows = [EditorApplicationShadow::class])
class SchemaMenuChoicesTest {
    private fun fixture(block: (android.content.Context) -> Unit) {
        val controller = Robolectric.buildActivity(Activity::class.java)
        controller.get().setTheme(R.style.Theme_FcitxSettings_Base_Light)
        controller.setup()
        try {
            block(ContextThemeWrapper(controller.get(), R.style.Theme_FcitxSettings_Base_Light))
        } finally { controller.pause().stop().destroy() }
    }

    @Test fun initialSelectionMatchesTheEnabledSchemaOrRemainsUnset() = fixture { context ->
        for (selected in listOf(-1, 7)) {
            val adapter = SettingsChoiceAdapter(context, List(10) { "schema $it" }, selected)
            val parent = FrameLayout(context)
            for (index in 0 until adapter.count) {
                val row = adapter.getView(index, null, parent) as CheckedTextView
                assertEquals(index == selected, row.isChecked)
                assertTrue(row.maxLines > 1)
            }
        }
    }

    @Test fun lastEntryClickUsesItsEngineActionId() = fixture { context ->
        var selected: Int? = null
        val entries = List(30) { "schema $it" to (900 + it * 13) }
        val dialog = SettingsChoiceDialogBuilder(context)
            .setSettingsChoices(entries.map { it.first }.toTypedArray(), entries.lastIndex) { d, index ->
                selected = entries[index].second
                d.dismiss()
            }.show()
        try {
            shadowOf(android.os.Looper.getMainLooper()).idle()
            val list = requireNotNull(dialog.listView)
            assertEquals(30, list.adapter.count)
            assertEquals(0, list.firstVisiblePosition)
            assertEquals(entries.lastIndex, list.checkedItemPosition)
            list.performItemClick(null, entries.lastIndex, entries.lastIndex.toLong())
            assertEquals(entries.last().second, selected)
        } finally { dialog.dismiss() }
    }

    @Test fun anEmptyMenuDoesNotSelectAnImplicitSchema() = fixture { context ->
        val adapter = SettingsChoiceAdapter(context, emptyList(), -1)
        assertEquals(0, adapter.count)
        assertEquals(-1, adapter.selected)
    }
}
