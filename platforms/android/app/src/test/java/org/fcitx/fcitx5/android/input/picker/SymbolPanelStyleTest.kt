/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.picker

import android.app.Activity
import android.content.Context
import android.content.res.Configuration
import android.view.View
import android.view.ViewGroup
import android.widget.TextView
import android.graphics.Rect
import androidx.activity.ComponentActivity
import androidx.constraintlayout.widget.ConstraintLayout
import androidx.core.view.children
import androidx.core.view.descendants
import androidx.recyclerview.widget.GridLayoutManager
import androidx.recyclerview.widget.LinearLayoutManager
import androidx.recyclerview.widget.RecyclerView
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.data.RecentlyUsed
import org.fcitx.fcitx5.android.data.prefs.AppPrefs
import org.fcitx.fcitx5.android.data.theme.ThemeManager
import org.fcitx.fcitx5.android.input.bar.ui.ToolButton
import org.fcitx.fcitx5.android.input.keyboard.CustomGestureView
import org.fcitx.fcitx5.android.input.keyboard.KeyActionListener
import org.fcitx.fcitx5.android.input.keyboard.TextKeyView
import org.fcitx.fcitx5.android.input.popup.PopupActionListener
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertSame
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import splitties.dimensions.dp

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [Config.OLDEST_SDK], application = FcitxApplication::class, shadows = [EditorApplicationShadow::class])
class SymbolPanelStyleTest {

    private fun panel(activity: Activity, catalog: SymbolCatalogType = SymbolCatalogType.Symbols) = SymbolPanelUi(
        ctx = activity,
        theme = ThemeManager.DefaultTheme,
        catalogType = catalog,
        columns = if (catalog == SymbolCatalogType.Kaomoji) 2 else 6,
        textSize = 14f,
        policy = DefaultPickerPolicy(),
        keyActionListener = KeyActionListener { _, _ -> },
        popupActionListener = PopupActionListener { },
        onCommitText = { _, accept -> accept() }
    )

    @Test fun pickersStartUnlockedAndShareTheLockButtonBehavior() {
        val controller = Robolectric.buildActivity(ComponentActivity::class.java).setup()
        try {
            val activity = controller.get()
            for (catalog in SymbolCatalogType.entries) {
                val panel = panel(activity, catalog)
                val controls = (panel.root as ViewGroup).descendants.toList()
                val lock = controls.single { it.contentDescription == activity.getString(R.string.picker_lock_panel) }
                assertTrue(controls.any { it.contentDescription == activity.getString(R.string.backspace) })
                assertFalse(panel.isLocked)
                assertTrue(lock.performClick())
                assertTrue(panel.isLocked)
                assertTrue(lock.isSelected)
                assertEquals(activity.getString(R.string.picker_unlock_panel), lock.contentDescription)
                panel.isLocked = false
                assertFalse(panel.isLocked)
                assertFalse(lock.isSelected)
                assertEquals(activity.getString(R.string.picker_lock_panel), lock.contentDescription)
            }
        } finally {
            controller.pause().stop().destroy()
        }
    }

    @Test fun expressionTabsCanSwitchModesAndOnlyTheActiveTabIsSelected() {
        val controller = Robolectric.buildActivity(ComponentActivity::class.java).setup()
        try {
            val activity = controller.get()
            val selected = mutableListOf<PickerWindow.Key>()
            val panel = PickerLayout(
                activity, ThemeManager.DefaultTheme, PickerWindow.Key.Emoji, SymbolCatalogType.Emoji,
                6, 22f, DefaultPickerPolicy(), KeyActionListener { _, _ -> }, PopupActionListener {},
                onCommitText = { _, _ -> }, onSwitchExpression = { selected += it }
            )
            val labels = panel.descendants.filterIsInstance<TextView>().toList()
            val emoji = labels.single { it.text == activity.getString(R.string.emoji_picker_tab_emoji) }
            val kaomoji = labels.single { it.text == activity.getString(R.string.emoji_picker_tab_kaomoji) }
            assertTrue(emoji.isSelected)
            assertFalse(kaomoji.isSelected)
            assertTrue(kaomoji.performClick())
            assertEquals(listOf(PickerWindow.Key.Kaomoji), selected)
        } finally {
            controller.pause().stop().destroy()
        }
    }

    @Test fun sidebarCanWrapFiveCharacterLabelsAtLargerFontScale() {
        val controller = Robolectric.buildActivity(ComponentActivity::class.java).setup()
        val style = AppPrefs.getInstance().symbols.symbolPanelStyle
        val savedStyle = style.getValue()
        try {
            style.setValue(SymbolPanelStyle.Sidebar)
            val activity = controller.get()
            val configuration = Configuration(activity.resources.configuration).apply { fontScale = 1.6f }
            val context = activity.createConfigurationContext(configuration)
            val panel = SymbolPanelUi(
                context, ThemeManager.DefaultTheme, SymbolCatalogType.Symbols, 6, 18f,
                DefaultPickerPolicy(), KeyActionListener { _, _ -> }, PopupActionListener {},
                onCommitText = { _, _ -> }
            )
            val tabs = panel.sidebarRecycler
            val label = bindItem(tabs, 0) as TextView
            label.text = "数字与序号"
            val width = tabs.layoutParams.width
            label.measure(
                View.MeasureSpec.makeMeasureSpec(width, View.MeasureSpec.EXACTLY),
                View.MeasureSpec.makeMeasureSpec(0, View.MeasureSpec.UNSPECIFIED)
            )
            label.layout(0, 0, label.measuredWidth, label.measuredHeight)
            assertEquals(2, label.maxLines)
            val textLayout = requireNotNull(label.layout)
            assertTrue((0 until textLayout.lineCount).all { textLayout.getEllipsisCount(it) == 0 })
        } finally {
            style.setValue(savedStyle)
            controller.pause().stop().destroy()
        }
    }

    private fun visibleSymbolKeys(panel: SymbolPanelUi): List<TextKeyView> {
        layoutPicker(panel)
        return panel.gridRecycler.children.filterIsInstance<TextKeyView>().toList()
    }

    @Test fun scrollingAcrossSectionsKeepsOneFixedBackspaceAndUpdatesTheCategory() =
        withEmptyHistory(SymbolCatalogType.Symbols) {
            val controller = Robolectric.buildActivity(ComponentActivity::class.java).setup()
            try {
                val panel = panel(controller.get())
                layoutPicker(panel)
                val root = panel.root as ViewGroup
                val grid = panel.gridRecycler
                val backspaceDescription = panel.ctx.getString(R.string.backspace)
                val delete = root.descendants.filterIsInstance<ToolButton>()
                    .single { it.contentDescription == backspaceDescription }
                fun bounds(view: View): Rect = Rect(0, 0, view.width, view.height).also {
                    root.offsetDescendantRectToMyCoords(view, it)
                }
                val deleteBounds = bounds(delete)
                assertTrue(bounds(grid).bottom <= deleteBounds.top)

                val groups = SymbolCatalogs.get(SymbolCatalogType.Symbols).groups
                assertEquals(groups.sumOf { it.symbols.size + 1 } + 1, grid.adapter!!.itemCount)
                val nextHeader = groups.first().symbols.size + 1
                val manager = grid.layoutManager as GridLayoutManager
                manager.scrollToPositionWithOffset(nextHeader - 1, 0)
                layoutPicker(panel)
                grid.scrollBy(0, panel.ctx.dp(44))
                layoutPicker(panel)
                assertTrue(manager.findFirstVisibleItemPosition() >= nextHeader)
                val second = panel.sidebarRecycler.findViewHolderForAdapterPosition(1)?.itemView
                assertTrue(requireNotNull(second).isSelected)
                assertSame(delete, root.descendants.single { it.contentDescription == backspaceDescription })
                assertEquals(deleteBounds, bounds(delete))

                val third = categoryButton(panel, 2)
                assertTrue(third.performClick())
                layoutPicker(panel)
                val thirdHeader = nextHeader + groups[1].symbols.size + 1
                assertEquals(thirdHeader, manager.findFirstVisibleItemPosition())
                assertEquals(0, manager.findViewByPosition(thirdHeader)?.top)
                assertEquals(deleteBounds, bounds(delete))
            } finally {
                controller.pause().stop().destroy()
            }
        }

    @Test fun kaomojiUseTwoCellsForShortEntriesAndOneForWideEntries() =
        withEmptyHistory(SymbolCatalogType.Kaomoji) { key ->
            val controller = Robolectric.buildActivity(ComponentActivity::class.java).setup()
            try {
                val history = RecentlyUsed(key, 20)
                val wide = "(o_o)".repeat(50)
                listOf("^_^", "o_o", wide).asReversed().forEach(history::insert)
                val panel = SymbolPanelUi(
                    controller.get(), ThemeManager.DefaultTheme, SymbolCatalogType.Kaomoji, 2, 15f,
                    DefaultPickerPolicy(), KeyActionListener { _, _ -> }, PopupActionListener {},
                    onCommitText = { _, _ -> }
                )
                layoutPicker(panel)
                val grid = panel.gridRecycler
                val holderCells = (1..3).map {
                    requireNotNull(grid.findViewHolderForAdapterPosition(it)?.itemView) as CustomGestureView
                }
                val (first, second, long) = holderCells
                assertEquals(first.top, second.top)
                assertEquals(grid.width, first.width + second.width)
                assertTrue(first.bottom <= long.top)
                assertEquals(grid.width, long.width)
                val label = (long.getChildAt(0) as TextView)
                assertEquals(1, label.maxLines)
                assertEquals(wide, label.text.toString())
                assertTrue(grid.children.none { it is TextKeyView })
            } finally {
                controller.pause().stop().destroy()
            }
        }

    @Test fun unchangedRefreshDoesNotFilterTheCatalogAgain() {
        val activity = Robolectric.buildActivity(ComponentActivity::class.java).setup().get()
        var calls = 0
        var key = 0
        val policy = object : PickerPolicy by DefaultPickerPolicy() {
            override fun filter(raw: String): Boolean { calls++; return true }
            override fun invalidateKey(): Any = key
        }
        val panel = SymbolPanelUi(activity, ThemeManager.DefaultTheme, SymbolCatalogType.Emoji, 6, 14f,
            policy, KeyActionListener { _, _ -> }, PopupActionListener {}, onCommitText = { _, _ -> })
        val first = calls
        assertTrue(first > 1000)
        panel.refresh()
        assertEquals(first, calls)
        key++
        panel.refresh()
        assertEquals(first * 2, calls)
        SymbolCatalogs.invalidate()
        panel.refresh()
        assertEquals(first * 3, calls)
    }

    @Test fun builtInPunctuationGivesTheOrdinaryMarksTheirOwnGroups() {
        val context = FcitxApplication.getInstance()
        val text = context.assets.open(SymbolCatalogType.Symbols.assetPath).bufferedReader().use { it.readText() }
        val groups = SymbolCatalogs.parse(text, "zh").groups
        assertEquals(listOf("中文标点", "英文标点", "常用符号"), groups.take(3).map { it.name })
        assertEquals(listOf("，", "。", "、", "？", "！", "：", "；"), groups[0].symbols.take(7))
        assertEquals(listOf(".", ",", "?", "!", ":", ";"), groups[1].symbols.take(6))
        assertEquals(32, groups[1].symbols.size)
        assertTrue(groups[1].symbols.all { it.length == 1 && it[0].code in 33..126 && !it[0].isLetterOrDigit() })
        assertFalse("．" in groups[0].symbols)
        assertTrue("．" in groups.first { it.name == "排印标点" }.symbols)
        assertFalse(groups.any { group -> group.symbols.any { it.any { ch -> ch in '\u202a'..'\u202e' } } })
        assertTrue(groups.all { it.symbols.size == it.symbols.toSet().size })
    }

    private fun withEmptyHistory(catalog: SymbolCatalogType, block: (String) -> Unit) {
        val key = catalog.recentKey
        val countsKey = "$key.counts"
        val preferences = FcitxApplication.getInstance().directBootAwareContext
            .getSharedPreferences(RecentlyUsed.PREFERENCE_NAME, Context.MODE_PRIVATE)
        val history = preferences.getString(key, null)
        val counts = preferences.getString(countsKey, null)
        preferences.edit().remove(key).remove(countsKey).commit()
        try {
            block(key)
        } finally {
            preferences.edit().putString(key, history).putString(countsKey, counts).commit()
        }
    }

    @Test fun recentSymbolsShowWidthAtTheBottomLeftAndCommitTheOriginalPunctuation() = withEmptyHistory(SymbolCatalogType.Symbols) { key ->
        val controller = Robolectric.buildActivity(ComponentActivity::class.java).setup()
        try {
            val fixture = listOf(
                "." to SymbolWidth.Half, "。" to SymbolWidth.Full,
                ":" to SymbolWidth.Half, "：" to SymbolWidth.Full
            )
            val history = RecentlyUsed(key, 60)
            fixture.asReversed().forEach { (symbol, _) -> history.insert(symbol) }
            val activity = controller.get()
            val committed = mutableListOf<String>()
            val panel = SymbolPanelUi(
                activity, ThemeManager.DefaultTheme, SymbolCatalogType.Symbols, 6, 14f, DefaultPickerPolicy(),
                KeyActionListener { _, _ -> }, PopupActionListener {},
                onCommitText = { text, accept ->
                    committed += text
                    accept()
                }
            )
            val keys = visibleSymbolKeys(panel).filter { it.contentDescription != null }
            assertEquals(fixture.size, keys.size)
            for ((index, entry) in fixture.withIndex()) {
                val (symbol, width) = entry
                val view = keys[index]
                val description = activity.getString(R.string.symbol_panel_width_key, symbol, activity.getString(width.description))
                assertEquals(description, view.contentDescription.toString())
                val mark = view.descendants.filterIsInstance<TextView>().single {
                    it.text.toString() == activity.getString(width.mark)
                }
                val params = mark.layoutParams as ConstraintLayout.LayoutParams
                assertEquals(ConstraintLayout.LayoutParams.PARENT_ID, params.leftToLeft)
                assertEquals(ConstraintLayout.LayoutParams.PARENT_ID, params.bottomToBottom)
                view.performClick()
            }
            assertEquals(fixture.map { it.first }, committed)
            assertTrue(categoryButton(panel, 1).performClick())
            assertNull(visibleSymbolKeys(panel).first().contentDescription)
        } finally {
            controller.destroy()
        }
    }

    @Test fun recentSymbolsRefreshInTheSamePanelAndRankByClickCount() = withEmptyHistory(SymbolCatalogType.Symbols) { key ->
        val frequency = AppPrefs.getInstance().symbols.recentPickerFrequency
        assertTrue(frequency.defaultValue)
        val previousFrequency = frequency.getValue()
        val controller = Robolectric.buildActivity(ComponentActivity::class.java).setup()
        try {
            frequency.setValue(true)
            val panel = panel(controller.get())
            val tabs = panel.sidebarRecycler
            val catalogTabs = tabs.adapter!!.itemCount
            fun keyAt(index: Int) = visibleSymbolKeys(panel)[index]
            fun displayedSymbols() = visibleSymbolKeys(panel).map { it.mainText.text.toString() }
            fun displayedRecents() = visibleSymbolKeys(panel).filter { it.contentDescription != null }
                .map { it.mainText.text.toString() }
            val chineseItems = displayedSymbols()
            assertTrue(keyAt(1).performClick()) // 。
            assertEquals(catalogTabs + 1, tabs.adapter!!.itemCount)
            assertEquals(chineseItems, displayedSymbols().take(chineseItems.size))
            assertTrue(categoryButton(panel, 0).performClick())
            assertEquals(listOf("。"), displayedRecents())

            assertTrue(categoryButton(panel, 1).performClick())
            assertTrue(keyAt(1).performClick()) // 。
            assertTrue(keyAt(0).performClick()) // ，
            assertTrue(categoryButton(panel, 0).performClick())
            val periodFirst = listOf("。", "，")
            assertEquals(periodFirst, displayedRecents())
            assertEquals(periodFirst, RecentlyUsed(key, 60, trackFrequency = true).items())

            frequency.setValue(false)
            panel.refresh()
            assertEquals(listOf("，", "。"), displayedRecents())
            assertTrue(categoryButton(panel, 1).performClick())
            assertTrue(keyAt(2).performClick()) // 、
            assertTrue(categoryButton(panel, 0).performClick())
            assertEquals(listOf("、", "，", "。"), displayedRecents())

            frequency.setValue(true)
            panel.refresh()
            val ranked = listOf("。", "、", "，")
            assertEquals(ranked, displayedRecents())
            repeat(2) { assertTrue(keyAt(2).performClick()) }
            assertEquals(ranked, displayedRecents())
            assertTrue(categoryButton(panel, 1).performClick())
            assertTrue(categoryButton(panel, 0).performClick())
            assertEquals(listOf("，", "。", "、"), displayedRecents())
        } finally {
            frequency.setValue(previousFrequency)
            controller.destroy()
        }
    }

    @Test fun expressionRecentsTrackCountsAndCommitStoredText() {
        val controller = Robolectric.buildActivity(ComponentActivity::class.java).setup()
        val frequency = AppPrefs.getInstance().symbols.recentPickerFrequency
        val previousFrequency = frequency.getValue()
        try {
            val activity = controller.get()
            val fixtures = mapOf(
                SymbolCatalogType.Emoji to listOf("👍", "👋"),
                SymbolCatalogType.Kaomoji to listOf("(^_^)", "(^o^)")
            )
            for ((type, items) in fixtures) withEmptyHistory(type) { key ->
                val legacyHistory = RecentlyUsed(key, 12)
                items.forEach(legacyHistory::insert)
                val committed = mutableListOf<String>()
                val policy = object : PickerPolicy by DefaultPickerPolicy() {
                    override fun transform(raw: String) = "new-$raw"
                }
                frequency.setValue(false)
                val panel = SymbolPanelUi(
                    activity, ThemeManager.DefaultTheme, type, 6, 14f, policy,
                    KeyActionListener { _, _ -> }, PopupActionListener {},
                    onCommitText = { text, accept ->
                        committed += text
                        accept()
                    }
                )
                fun label(item: View) = (item as ViewGroup).descendants
                    .filterIsInstance<TextView>().single().text.toString()
                // The first grid item is the Recent section heading.
                fun recent(index: Int) = bindItem(panel.gridRecycler, 1 + index)
                assertEquals(items.reversed(), (0..1).map { label(recent(it)) })
                repeat(2) { assertTrue(recent(1).performClick()) }
                assertTrue(recent(0).performClick())
                assertEquals(listOf(items[0], items[0], items[1]), committed)
                assertEquals(items, RecentlyUsed(key, 12, trackFrequency = true).items())
                panel.refresh()
                assertEquals(items.reversed(), (0..1).map { label(recent(it)) })
                frequency.setValue(true)
                panel.refresh()
                assertEquals(items, (0..1).map { label(recent(it)) })
            }
        } finally {
            frequency.setValue(previousFrequency)
            controller.pause().stop().destroy()
        }
    }

    @Suppress("UNCHECKED_CAST")
    private fun bindItem(recycler: RecyclerView, position: Int): View {
        val adapter = recycler.adapter as RecyclerView.Adapter<RecyclerView.ViewHolder>
        val holder = adapter.createViewHolder(recycler, adapter.getItemViewType(position))
        adapter.bindViewHolder(holder, position)
        return holder.itemView
    }

    @Test
    fun defaultStyleIsSidebar() {
        assertEquals(
            SymbolPanelStyle.Sidebar,
            AppPrefs.getInstance().symbols.symbolPanelStyle.getValue()
        )
    }

    @Test
    fun sidebarStylePutsGroupColumnOnTheLeftAndBottomBarStylePutsItAtTheBottom() {
        val pref = AppPrefs.getInstance().symbols.symbolPanelStyle
        val previous = pref.getValue()
        val controller = Robolectric.buildActivity(ComponentActivity::class.java).setup()
        try {
            pref.setValue(SymbolPanelStyle.Sidebar)
            val panel = panel(controller.get())
            fun orientation() = (panel.sidebarRecycler.layoutManager as LinearLayoutManager).orientation
            fun firstSymbol() = visibleSymbolKeys(panel).first().mainText.text.toString()
            val first = firstSymbol()
            assertEquals(LinearLayoutManager.VERTICAL, orientation())

            pref.setValue(SymbolPanelStyle.BottomBar)
            panel.refresh()
            assertEquals(LinearLayoutManager.HORIZONTAL, orientation())
            assertEquals(first, firstSymbol())

            pref.setValue(SymbolPanelStyle.Sidebar)
            panel.refresh()
            assertEquals(LinearLayoutManager.VERTICAL, orientation())
            assertEquals(first, firstSymbol())
        } finally {
            pref.setValue(previous)
            controller.pause().stop().destroy()
        }
    }
}

internal fun layoutPicker(panel: SymbolPanelUi) {
    val width = panel.ctx.dp(360)
    val height = panel.ctx.dp(208)
    panel.root.measure(View.MeasureSpec.makeMeasureSpec(width, View.MeasureSpec.EXACTLY),
        View.MeasureSpec.makeMeasureSpec(height, View.MeasureSpec.EXACTLY))
    panel.root.layout(0, 0, width, height)
}

internal fun categoryButton(panel: SymbolPanelUi, position: Int): View {
    panel.sidebarRecycler.scrollToPosition(position)
    layoutPicker(panel)
    return requireNotNull(panel.sidebarRecycler.findViewHolderForAdapterPosition(position)?.itemView)
}
