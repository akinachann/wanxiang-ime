/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.ui.main.settings.behavior

import android.os.Looper
import android.view.View
import android.view.ViewGroup
import android.widget.LinearLayout
import android.widget.TextView
import androidx.appcompat.app.AlertDialog
import androidx.core.view.descendants
import com.google.android.material.button.MaterialButton
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.R
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.jsonObject
import org.fcitx.fcitx5.android.core.DirectRimeInputMethodEntryCache
import org.fcitx.fcitx5.android.core.InputMethodEntry
import org.fcitx.fcitx5.android.data.prefs.AppPrefs
import org.fcitx.fcitx5.android.input.config.BuiltinLayoutCatalog
import org.fcitx.fcitx5.android.input.config.KeyboardCompanions
import org.fcitx.fcitx5.android.input.config.KeyboardLayoutDefinition
import org.fcitx.fcitx5.android.input.config.KeyboardLibraryStore
import org.fcitx.fcitx5.android.input.config.KeyboardRole
import org.fcitx.fcitx5.android.input.config.UserConfigFiles
import org.fcitx.fcitx5.android.input.keyboard.LanguageKey
import org.fcitx.fcitx5.android.input.keyboard.MacroKey
import org.fcitx.fcitx5.android.input.keyboard.TextKeyboard
import org.fcitx.fcitx5.android.input.keyboard.TextKeyboardLayoutState
import org.fcitx.fcitx5.android.ui.common.WrappingActionRow
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.junit.Assert.*
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.shadows.ShadowDialog
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode
import org.robolectric.util.ReflectionHelpers

@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = [35], qualifiers = "zh-rCN-w393dp-h851dp-mdpi", application = FcitxApplication::class,
    shadows = [EditorApplicationShadow::class])
class LayoutProfilePresentationTest {
    private fun awaitList(
        activity: TextKeyboardLayoutProfileManagerActivity, ready: (LinearLayout) -> Boolean = { it.childCount > 0 }
    ): LinearLayout {
        val list = ReflectionHelpers.getField<LinearLayout>(activity, "list")
        val deadline = System.nanoTime() + 10_000_000_000L
        while (!ready(list) && System.nanoTime() < deadline) {
            Thread.sleep(10); shadowOf(Looper.getMainLooper()).idle()
        }
        assertTrue(ready(list))
        return list
    }

    private fun bottomActions(activity: TextKeyboardLayoutProfileManagerActivity): WrappingActionRow =
        ReflectionHelpers.getField(activity, "bottomActions")

    @Test fun libraryShowsBoldSectionsAboveItsActionsAndExpandsGroupsInPlace() {
        val prefs = AppPrefs.getInstance().keyboard
        val bindings = prefs.schemaKeyboardBindings.getValue()
        val controller = Robolectric.buildActivity(TextKeyboardLayoutProfileManagerActivity::class.java).setup()
        try {
            val activity = controller.get()
            val list = awaitList(activity)
            assertEquals(2, list.childCount)
            val groups = list.getChildAt(0) as LinearLayout
            val keyboards = list.getChildAt(1) as LinearLayout
            val groupsTitle = groups.getChildAt(0) as TextView
            val keyboardsTitle = keyboards.getChildAt(0) as TextView
            assertEquals(activity.getString(R.string.keyboard_library_groups), groupsTitle.text.toString())
            assertEquals(activity.getString(R.string.keyboard_library_layouts), keyboardsTitle.text.toString())
            assertTrue(groupsTitle.typeface.isBold)
            assertTrue(keyboardsTitle.typeface.isBold)

            val actions = bottomActions(activity)
            val page = (list.parent as View).parent as LinearLayout
            assertSame(actions, page.getChildAt(page.childCount - 1))
            val buttons = actions.descendants.filterIsInstance<MaterialButton>().toList()
            assertEquals(listOf(activity.getString(R.string.keyboard_library_new_group),
                activity.getString(R.string.keyboard_library_new_layout)), buttons.map { it.text.toString() })
            assertTrue(buttons.all { it.strokeWidth > 0 })

            val toggle = groups.descendants.filterIsInstance<TextView>().single { it.text == "中文14键 · 万象" }
            val members = (toggle.parent as LinearLayout).getChildAt(1) as LinearLayout
            assertEquals(View.GONE, members.visibility)
            toggle.performClick()
            assertEquals(View.VISIBLE, members.visibility)
            assertTrue(members.paddingStart > 0)
            assertEquals(listOf("中文键盘", "英文键盘", "数字键盘", "符号键盘"),
                (0 until members.childCount).map {
                    val row = members.getChildAt(it) as LinearLayout
                    val fields = row.getChildAt(0) as LinearLayout
                    (fields.getChildAt(0) as TextView).text.toString()
                })
            assertTrue(members.descendants.filterIsInstance<TextView>().any { it.text == "内置符号面板" })
            val change = activity.getString(R.string.keyboard_library_change_member)
            val replaceButtons = members.descendants.filterIsInstance<MaterialButton>().filter { it.text == change }.toList()
            assertEquals(4, replaceButtons.size)
            assertFalse(ShadowDialog.getLatestDialog()?.isShowing == true)
            toggle.performClick()
            assertEquals(View.GONE, members.visibility)

            val labels = list.descendants.filterIsInstance<TextView>().map { it.text.toString() }.toList()
            assertTrue(labels.contains("万象"))
            for (name in listOf("中文26键", "中文9键", "中文14键", "中文17键", "中文18键", "英文26键", "数字键盘")) {
                assertTrue("Missing keyboard: $name", labels.contains(name))
            }
            val title = list.descendants.filterIsInstance<TextView>().first { it.text == "中文18键" }
            val column = title.parent as LinearLayout
            assertEquals("中文键盘", (column.getChildAt(1) as TextView).text.toString())
            val row = column.parent as LinearLayout
            assertEquals("万象", (row.getChildAt(1) as TextView).text.toString())
            assertTrue(labels.contains("英文键盘"))
            assertTrue(labels.contains("功能键盘"))
            assertEquals(bindings, prefs.schemaKeyboardBindings.getValue())
        } finally { controller.pause().stop().destroy() }
    }

    @Test fun newGroupPromotesAnIndependentKeyboardAndExpandsItInPlace() {
        val builtin = KeyboardLibraryStore.read().layouts.getValue(BuiltinLayoutCatalog.CHINESE_ID)
        val main = builtin.copy(id = KeyboardLibraryStore.newId(), name = "自定义主键盘", alias = "", companions = null)
        KeyboardLibraryStore.saveLayout(main)
        val controller = Robolectric.buildActivity(TextKeyboardLayoutProfileManagerActivity::class.java).setup()
        try {
            val activity = controller.get()
            val list = awaitList(activity)
            val groups = list.getChildAt(0) as LinearLayout
            assertFalse(groups.descendants.filterIsInstance<MaterialButton>().any { it.text == main.name })
            assertTrue(list.descendants.filterIsInstance<TextView>().any { it.text == main.name })
            bottomActions(activity).descendants.filterIsInstance<MaterialButton>().single {
                it.text == activity.getString(R.string.keyboard_library_new_group)
            }.performClick()

            val dialog = requireNotNull(ShadowDialog.getLatestDialog() as? AlertDialog)
            val options = requireNotNull(dialog.listView)
            val choices = options.adapter
            val position = (0 until choices.count).single { choices.getItem(it).toString() == main.name }
            options.performItemClick(null, position, choices.getItemId(position))
            awaitList(activity) { root ->
                (root.getChildAt(0) as? ViewGroup)?.descendants?.filterIsInstance<MaterialButton>()
                    ?.any { it.text == main.name } == true
            }
            val group = (list.getChildAt(0) as LinearLayout).descendants.filterIsInstance<MaterialButton>()
                .single { it.text == main.name }
            val members = (group.parent as LinearLayout).getChildAt(1)
            assertEquals(View.VISIBLE, members.visibility)
            val persisted = KeyboardLibraryStore.read().layouts.getValue(main.id)
            assertEquals(main.copy(companions = KeyboardCompanions()), persisted)
        } finally {
            controller.pause().stop().destroy()
            KeyboardLibraryStore.deleteLayout(main.id)
        }
    }

    @Test fun legacyImportAppearsOnlyWithAProfileAndImportsIt() {
        val profile = "旧布局-${KeyboardLibraryStore.newId()}"
        val file = requireNotNull(UserConfigFiles.textKeyboardLayoutJson(profile))
        val content = """{"legacy":[[{"type":"SpaceKey"}]]}"""
        file.parentFile?.mkdirs()
        file.writeText(content)
        val controller = Robolectric.buildActivity(TextKeyboardLayoutProfileManagerActivity::class.java).setup()
        try {
            val activity = controller.get()
            awaitList(activity)
            val buttons = bottomActions(activity).descendants.filterIsInstance<MaterialButton>().toList()
            assertEquals(listOf(
                R.string.keyboard_library_new_group,
                R.string.keyboard_library_new_layout,
                R.string.keyboard_library_import_legacy,
            ).map { activity.getString(it) }, buttons.map { it.text.toString() })
            buttons.last().performClick()

            val dialog = requireNotNull(ShadowDialog.getLatestDialog() as? AlertDialog)
            val options = requireNotNull(dialog.listView)
            val choices = options.adapter
            val position = (0 until choices.count).single { choices.getItem(it).toString() == profile }
            options.performItemClick(null, position, choices.getItemId(position))
            awaitList(activity) { root ->
                root.descendants.filterIsInstance<TextView>().any { it.text == profile }
            }
            assertEquals("legacy", KeyboardLibraryStore.read().layouts.values.single { it.alias == profile }.name)
            assertEquals(content, file.readText())
        } finally {
            controller.pause().stop().destroy()
            KeyboardLibraryStore.read().layouts.values.singleOrNull { it.alias == profile }
                ?.let { KeyboardLibraryStore.deleteLayout(it.id) }
            file.delete()
        }
    }

    @Test fun schemeBindingsSaveBuiltInAndImportedKeyboardsAndClearDeletedLayouts() {
        val prefs = AppPrefs.getInstance().keyboard.schemaKeyboardBindings
        val original = prefs.getValue()
        val legacy = Json.parseToJsonElement("""{"legacy":[[{"type":"SpaceKey"}]]}""").jsonObject
        val layouts = KeyboardLibraryStore.importLegacy("导入方案", legacy)
        val imported = layouts.layouts.values.single { it.alias == "导入方案" }
        try {
            KeyboardLibraryStore.bind("wanxiang_9key", BuiltinLayoutCatalog.CHINESE_ID)
            KeyboardLibraryStore.bind("wanxiang", imported.id)
            val saved = Json.decodeFromString<Map<String, String>>(prefs.getValue())
            assertEquals(BuiltinLayoutCatalog.CHINESE_ID, saved["wanxiang_9key"])
            assertEquals(imported.id, saved["wanxiang"])
            assertEquals(imported.id, layouts.resolve(KeyboardRole.CHINESE, "wanxiang", saved)?.id)

            KeyboardLibraryStore.deleteLayout(imported.id)
            assertEquals(saved - "wanxiang", Json.decodeFromString<Map<String, String>>(prefs.getValue()))
            KeyboardLibraryStore.bind("wanxiang_9key", null)
            assertFalse("wanxiang_9key" in Json.decodeFromString<Map<String, String>>(prefs.getValue()))
        } finally {
            if (imported.id in KeyboardLibraryStore.read().layouts) KeyboardLibraryStore.deleteLayout(imported.id)
            prefs.setValue(original)
        }
    }

    @Test fun keyboardActionsOnlyManageResources() {
        val controller = Robolectric.buildActivity(TextKeyboardLayoutProfileManagerActivity::class.java).setup()
        var dialog: AlertDialog? = null
        try {
            val activity = controller.get()
            val list = awaitList(activity)
            val label = list.descendants.filterIsInstance<TextView>().single { it.text == "中文9键" }
            ((label.parent as LinearLayout).parent as LinearLayout).performLongClick()
            val shown = requireNotNull(ShadowDialog.getLatestDialog() as? AlertDialog)
            dialog = shown
            val choices = requireNotNull(shown.listView).adapter
            val labels = (0 until choices.count).map { choices.getItem(it).toString() }
            assertFalse(labels.contains(activity.getString(R.string.keyboard_library_use_layout)))
            assertFalse(labels.contains(activity.getString(R.string.keyboard_library_use_associated)))
            assertTrue(labels.contains(activity.getString(R.string.text_keyboard_layout_manage_edit)))
            assertTrue(labels.contains(activity.getString(R.string.keyboard_library_copy)))
        } finally {
            dialog?.dismiss()
            controller.pause().stop().destroy()
        }
    }

    @Test fun symbolLayoutCanOnlyApplyThroughAGroupAndDeletionRestoresTheDefault() {
        val layout = KeyboardLibraryStore.read().layouts.getValue(BuiltinLayoutCatalog.CHINESE_ID)
        val mainId = KeyboardLibraryStore.newId()
        val symbolId = KeyboardLibraryStore.newId()
        val schema = "test-layout-group"
        val symbol = KeyboardLayoutDefinition(symbolId, "测试符号", KeyboardRole.SYMBOL, layout.content)
        KeyboardLibraryStore.saveLayout(symbol)
        try {
            assertThrows(IllegalArgumentException::class.java) {
                KeyboardLibraryStore.bind(schema, symbolId)
            }
            val main = layout.copy(id = mainId, companions = null)
            val standalone = KeyboardLibraryStore.saveLayout(main)
            assertFalse(standalone.layouts.getValue(mainId).isGroup)
            assertThrows(IllegalArgumentException::class.java) {
                KeyboardLibraryStore.bind(schema, mainId)
            }
            KeyboardLibraryStore.updateCompanions(mainId) { KeyboardCompanions() }
            val groupSaved = KeyboardLibraryStore.bindGroupMember(mainId, KeyboardRole.SYMBOL, symbolId)
            assertTrue(groupSaved.layouts.getValue(mainId).isGroup)
            assertEquals(main.content, groupSaved.layouts.getValue(mainId).content)
            val staleEdit = KeyboardLibraryStore.saveLayout(main.copy(name = "测试主键盘"), preserveCompanions = true)
            assertEquals(symbolId, staleEdit.layouts.getValue(mainId).companions?.symbolId)
            KeyboardLibraryStore.bind(schema, mainId)
            val bindings = KeyboardLibraryStore.bindings()
            assertEquals(symbolId, KeyboardLibraryStore.read().resolve(KeyboardRole.SYMBOL, schema, bindings)?.id)
            val updated = KeyboardLibraryStore.deleteLayout(symbolId)
            assertNull(updated.resolve(KeyboardRole.SYMBOL, schema, bindings))
            assertEquals(BuiltinLayoutCatalog.SYMBOL_PICKER_ID, updated.layouts.getValue(mainId).companions?.symbolId)
        } finally {
            KeyboardLibraryStore.deleteLayout(mainId)
            KeyboardLibraryStore.deleteLayout(symbolId)
        }
    }

    @Test fun groupPickerRebindsItsMainAndCanReturnToTheOriginalKeyboard() {
        val builtin = KeyboardLibraryStore.read().layouts.getValue(BuiltinLayoutCatalog.CHINESE_ID)
        val group = builtin.copy(id = KeyboardLibraryStore.newId(), name = "可更换主键盘的组", alias = "")
        val other = builtin.copy(id = KeyboardLibraryStore.newId(), name = "主键盘备选", alias = "", companions = null)
        val schema = "test-change-main"
        KeyboardLibraryStore.saveLayout(group)
        KeyboardLibraryStore.saveLayout(other)
        KeyboardLibraryStore.bind(schema, group.id)
        val controller = Robolectric.buildActivity(TextKeyboardLayoutProfileManagerActivity::class.java).setup()
        try {
            val activity = controller.get()
            val list = awaitList(activity)
            fun members(root: LinearLayout): LinearLayout {
                val title = (root.getChildAt(0) as LinearLayout).descendants.filterIsInstance<MaterialButton>()
                    .single { it.text == group.name }
                return (title.parent as LinearLayout).getChildAt(1) as LinearLayout
            }
            val title = (list.getChildAt(0) as LinearLayout).descendants.filterIsInstance<MaterialButton>()
                .single { it.text == group.name }
            title.performClick()
            fun choose(indexOf: (List<String>) -> Int) {
                val change = activity.getString(R.string.keyboard_library_change_member)
                (members(list).getChildAt(0) as LinearLayout).descendants.filterIsInstance<MaterialButton>()
                    .single { it.text == change }.performClick()
                val dialog = requireNotNull(ShadowDialog.getLatestDialog() as? AlertDialog)
                val options = requireNotNull(dialog.listView)
                val labels = (0 until options.adapter.count).map { options.adapter.getItem(it).toString() }
                val index = indexOf(labels)
                assertTrue(index in labels.indices)
                options.performItemClick(null, index, options.adapter.getItemId(index))
            }
            choose { it.indexOf(other.name) }
            awaitList(activity) { root -> members(root).descendants.filterIsInstance<TextView>().any { it.text == other.name } }
            val bindings = KeyboardLibraryStore.bindings()
            assertEquals(group.id, bindings[schema])
            assertEquals(other.id, KeyboardLibraryStore.read().resolve(KeyboardRole.CHINESE, schema, bindings)?.id)
            choose { 0 }
            awaitList(activity) { root -> members(root).descendants.filterIsInstance<TextView>().any { it.text == group.name } }
            assertNull(KeyboardLibraryStore.read().layouts.getValue(group.id).companions?.mainId)
        } finally {
            controller.pause().stop().destroy()
            KeyboardLibraryStore.deleteLayout(group.id)
            KeyboardLibraryStore.deleteLayout(other.id)
        }
    }

    @Test fun savedEnglishKeysSurviveRenderingTheDeploymentFallback() {
        val original = KeyboardLibraryStore.read().layouts.getValue(BuiltinLayoutCatalog.ENGLISH_ID)
        val customized = original.copy(content = Json.parseToJsonElement("""[[{"type":"LanguageKey"}]]"""))
        val english = DirectRimeInputMethodEntryCache().get(
            ascii = true, schema = "test-language-key", schemaName = "测试", displayName = "万象拼音"
        )
        val deploying = english.copy(subMode = TextKeyboard.DEPLOYMENT_INPUT_SUB_MODE)
        fun keys(ime: InputMethodEntry) = TextKeyboard.getLayout(TextKeyboardLayoutState(ime)).flatten()

        KeyboardLibraryStore.saveLayout(customized)
        try {
            assertTrue(keys(deploying).any { it is MacroKey && it.label == "/" })
            assertTrue(keys(english).singleOrNull() is LanguageKey)
            assertTrue(keys(deploying).any { it is MacroKey && it.label == "/" })
        } finally {
            KeyboardLibraryStore.saveLayout(original)
        }
    }

    @Test fun newlySavedKeyboardAndItsGroupBindingAreWrittenTogether() {
        val library = KeyboardLibraryStore.read()
        val group = library.layouts.getValue(BuiltinLayoutCatalog.CHINESE_ID)
            .copy(id = KeyboardLibraryStore.newId())
        val pad = library.layouts.getValue(BuiltinLayoutCatalog.NUMBER_ID)
            .copy(id = KeyboardLibraryStore.newId())
        KeyboardLibraryStore.saveLayout(group)
        try {
            assertThrows(IllegalArgumentException::class.java) {
                KeyboardLibraryStore.saveLayout(pad, bindToGroup = "unknown-group")
            }
            assertFalse(pad.id in KeyboardLibraryStore.read().layouts)
            val bound = KeyboardLibraryStore.saveLayout(pad, bindToGroup = group.id)
            assertEquals(pad.id, bound.layouts.getValue(group.id).companions?.numberId)
            assertThrows(IllegalArgumentException::class.java) {
                KeyboardLibraryStore.bindGroupMember(group.id, KeyboardRole.ENGLISH, pad.id)
            }
            assertEquals(pad.id, KeyboardLibraryStore.read().layouts.getValue(group.id).companions?.numberId)
        } finally {
            KeyboardLibraryStore.deleteLayout(group.id)
            KeyboardLibraryStore.deleteLayout(pad.id)
        }
    }
}
