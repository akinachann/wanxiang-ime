/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.ui.main.settings.behavior.editor

import android.os.Looper
import android.view.View
import androidx.appcompat.app.AlertDialog
import androidx.appcompat.view.menu.MenuBuilder
import androidx.recyclerview.widget.RecyclerView
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonObject
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.input.config.ButtonsLayoutConfig
import org.fcitx.fcitx5.android.input.config.ConfigProvider
import org.fcitx.fcitx5.android.input.config.ConfigProviders
import org.fcitx.fcitx5.android.input.config.ConfigurableButton
import org.fcitx.fcitx5.android.input.voice.js.JsAppButtonBinding
import org.fcitx.fcitx5.android.input.voice.js.JsVoiceProviders
import org.fcitx.fcitx5.android.ui.main.settings.behavior.ButtonsCustomizerActivity
import org.fcitx.fcitx5.android.ui.main.settings.behavior.ButtonsCustomizerActivity.ListItem
import org.fcitx.fcitx5.android.ui.main.settings.behavior.ButtonsCustomizerActivity.Section
import org.junit.After
import org.junit.Assert.*
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.Shadows.shadowOf
import org.robolectric.android.controller.ActivityController
import org.robolectric.annotation.Config
import org.robolectric.shadows.ShadowDialog
import org.robolectric.util.ReflectionHelpers
import java.io.File

/** Go through the actual settings add controls, not only the runtime action registry. */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [Config.OLDEST_SDK, 35], qualifiers = "zh-rCN", application = FcitxApplication::class,
    shadows = [EditorApplicationShadow::class])
class ButtonsCustomizerAiButtonTest {
    private val translationButtonId = requireNotNull(
        JsAppButtonBinding.encode("js:youdao-free-translate", "youdao_translate")
    )
    private val translationLabel: String
        get() = JsVoiceProviders.specOf("js:youdao-free-translate")!!.apps.single().label
    private lateinit var original: ConfigProvider
    private lateinit var file: File
    private val controllers = mutableListOf<ActivityController<ButtonsCustomizerActivity>>()

    @Before fun setUp() {
        file = File(RuntimeEnvironment.getApplication().filesDir, "ai-toolbar-test/ButtonsLayout.json")
        file.parentFile!!.mkdirs()
        file.writeText(Json.encodeToString(ButtonsLayoutConfig.default()))
        original = ConfigProviders.provider
        ConfigProviders.provider = object : ConfigProvider {
            override fun textKeyboardLayoutFile(): File? = null
            override fun textKeyboardLayoutJson() = JsonObject(emptyMap())
            override fun popupPresetFile(): File? = null
            override fun fontsetFile(): File? = null
            override fun buttonsLayoutConfigFile() = file
            override fun writeFontsetPathMap(pathMap: Map<String, List<String>>): Result<File> =
                Result.failure(UnsupportedOperationException())
        }
    }

    @After fun tearDown() {
        controllers.forEach { controller ->
            ReflectionHelpers.getField<AlertDialog?>(controller.get(), "addButtonPopup")?.dismiss()
        }
        ShadowDialog.getLatestDialog()?.dismiss()
        controllers.reversed().forEach { it.pause().stop().destroy() }
        ConfigProviders.provider = original
    }

    private fun open() = Robolectric.buildActivity(ButtonsCustomizerActivity::class.java)
        .setup().visible().also { controllers += it }.get()

    private fun items(activity: ButtonsCustomizerActivity) =
        ReflectionHelpers.getField<List<ListItem>>(activity, "items")

    private fun layout(activity: ButtonsCustomizerActivity) {
        val root = activity.window.decorView
        root.measure(View.MeasureSpec.makeMeasureSpec(1080, View.MeasureSpec.EXACTLY),
            View.MeasureSpec.makeMeasureSpec(2400, View.MeasureSpec.EXACTLY))
        root.layout(0, 0, 1080, 2400)
        shadowOf(Looper.getMainLooper()).idle()
    }

    /** Inspect the actual shared popup retained by the activity for lifecycle cleanup. */
    private fun activePopup(activity: ButtonsCustomizerActivity): AlertDialog {
        shadowOf(Looper.getMainLooper()).idle()
        val popup = requireNotNull(ReflectionHelpers.getField<AlertDialog?>(activity, "addButtonPopup"))
        assertTrue("The shared + menu must be shown", popup.isShowing)
        return popup
    }

    private fun popupList(popup: AlertDialog) = requireNotNull(popup.listView)

    private fun popupItemIndex(popup: AlertDialog, title: CharSequence): Int {
        val adapter = popupList(popup).adapter
        return (0 until adapter.count).single {
            adapter.getItem(it).toString() == title.toString()
        }
    }

    private fun clickPopupItem(popup: AlertDialog, title: CharSequence) {
        val list = popupList(popup)
        val adapter = list.adapter
        val index = popupItemIndex(popup, title)
        assertTrue("Popup item should be clickable: $title",
            list.performItemClick(null, index, adapter.getItemId(index)))
        shadowOf(Looper.getMainLooper()).idle()
        assertFalse("The shared popup dismisses after selection", popup.isShowing)
    }

    private fun card(activity: ButtonsCustomizerActivity, predicate: (ListItem) -> Boolean): View {
        val position = items(activity).indexOfFirst(predicate)
        assertTrue("The settings page must expose the requested add control", position >= 0)
        val recycler = ReflectionHelpers.callInstanceMethod<RecyclerView>(activity, "getRecyclerView")
        recycler.scrollToPosition(position)
        layout(activity)
        val holder = recycler.findViewHolderForAdapterPosition(position)
        assertNotNull("The add control must be bound to an actual settings view", holder)
        return holder!!.itemView.also { assertTrue("The add control must be attached", it.isAttachedToWindow) }
    }

    private fun addFromPlus(section: Section, actionId: String = "ai_assistant",
        labelRes: Int = R.string.ai_assistant, expectedLabel: String = "AI 助手") {
        val activity = open()
        assertEquals(expectedLabel, activity.getString(labelRes))
        card(activity) {
            if (section == Section.KawaiiBar) it is ListItem.AddButtonPlaceholder
            else it is ListItem.StatusAreaAddButtonPlaceholder
        }.performClick()
        val menu = activePopup(activity)
        val actionIndex = popupItemIndex(menu, activity.getString(labelRes))
        assertTrue("$actionId must appear in the actual + menu", actionIndex >= 0)
        clickPopupItem(menu, activity.getString(labelRes))
        menu.dismiss()
        saveAndReopen(activity, section, actionId)
    }

    private fun chooseTranslation(activity: ButtonsCustomizerActivity) {
        val dialog = ShadowDialog.getLatestDialog() as AlertDialog
        assertEquals(
            activity.getString(R.string.js_tools_select_title),
            dialog.findViewById<android.widget.TextView>(androidx.appcompat.R.id.alertTitle)!!.text,
        )
        val index = (0 until dialog.listView.adapter.count).first {
            dialog.listView.adapter.getItem(it).toString().contains("js:youdao-free-translate")
        }
        dialog.listView.performItemClick(null, index, index.toLong())
    }

    private fun saveAndReopen(activity: ButtonsCustomizerActivity, section: Section,
        actionId: String = "ai_assistant", expectedLabel: String? = null) {
        val button = items(activity).filterIsInstance<ListItem.ButtonItem>()
            .single { it.button.id == actionId && it.section == section }.button
        if (expectedLabel == null) assertEquals(ConfigurableButton(actionId), button)
        else assertEquals(expectedLabel, button.label)
        assertFalse(items(activity).filterIsInstance<ListItem.AddButtonItem>().any { it.buttonDef.id == actionId })
        val menu = MenuBuilder(activity)
        activity.onCreateOptionsMenu(menu)
        assertTrue(activity.onOptionsItemSelected(menu.getItem(0)))
        val saved = Json.decodeFromString<ButtonsLayoutConfig>(file.readText())
        val target = if (section == Section.KawaiiBar) saved.kawaiiBarButtons else saved.statusAreaButtons
        assertEquals(1, target.count { it.id == actionId })
        val reopened = open()
        assertEquals(1, items(reopened).filterIsInstance<ListItem.ButtonItem>()
            .count { it.button.id == actionId && it.section == section })
    }

    @Test fun toolbarPlusOffersAiAndPersistsItAfterReopening() = addFromPlus(Section.KawaiiBar)

    @Test fun statusAreaPlusOffersAiAndPersistsItAfterReopening() = addFromPlus(Section.StatusArea)

    @Test fun toolbarPlusBindsAConcreteJsAppAndPersistsItAfterReopening() {
        val activity = open()
        card(activity) { it is ListItem.AddButtonPlaceholder }.performClick()
        val popup = activePopup(activity)
        clickPopupItem(popup, activity.getString(R.string.js_tools))
        chooseTranslation(activity)
        popup.dismiss()
        assertFalse(items(activity).filterIsInstance<ListItem.ButtonItem>().any { it.button.id == "js_tools" })
        saveAndReopen(activity, Section.KawaiiBar, translationButtonId, translationLabel)
    }

    @Test fun statusAreaPlusBindsAConcreteJsAppAndPersistsItAfterReopening() {
        val activity = open()
        card(activity) { it is ListItem.StatusAreaAddButtonPlaceholder }.performClick()
        val popup = activePopup(activity)
        clickPopupItem(popup, activity.getString(R.string.js_tools))
        chooseTranslation(activity)
        popup.dismiss()
        saveAndReopen(activity, Section.StatusArea, translationButtonId, translationLabel)
    }

    @Test fun availableAiCardLetsTheUserChooseTheToolbar() {
        val activity = open()
        card(activity) { it is ListItem.AddButtonItem && it.buttonDef.id == "ai_assistant" }.performClick()
        val dialog = ShadowDialog.getLatestDialog() as AlertDialog
        assertEquals(activity.getString(R.string.kawaii_bar_section), dialog.listView.adapter.getItem(0))
        dialog.listView.performItemClick(null, 0, 0)
        saveAndReopen(activity, Section.KawaiiBar)
    }

    @Test fun availableJsToolsCardLetsTheUserChooseTheStatusArea() {
        val activity = open()
        card(activity) { it is ListItem.AddButtonItem && it.buttonDef.id == "js_tools" }.performClick()
        chooseTranslation(activity)
        val sectionDialog = ShadowDialog.getLatestDialog() as AlertDialog
        assertEquals(activity.getString(R.string.status_area_section), sectionDialog.listView.adapter.getItem(1))
        sectionDialog.listView.performItemClick(null, 1, 1)
        assertFalse(items(activity).filterIsInstance<ListItem.ButtonItem>().any { it.button.id == "js_tools" })
        saveAndReopen(activity, Section.StatusArea, translationButtonId, translationLabel)
    }

    @Test fun oldGenericJsToolsButtonRebindsInPlaceAndKeepsItsVisualCustomization() {
        val old = ConfigurableButton(
            id = "js_tools",
            icon = "ic_baseline_language_24",
            text = "译",
        )
        file.writeText(Json.encodeToString(ButtonsLayoutConfig.default().copy(
            kawaiiBarButtons = listOf(old),
        )))
        val activity = open()
        card(activity) {
            it is ListItem.ButtonItem && it.button.id == "js_tools" && it.section == Section.KawaiiBar
        }.performClick()
        chooseTranslation(activity)

        val rebound = items(activity).filterIsInstance<ListItem.ButtonItem>()
            .single { it.button.id == translationButtonId }.button
        assertEquals("ic_baseline_language_24", rebound.icon)
        assertEquals("译", rebound.text)
        assertEquals(translationLabel, rebound.label)
        assertFalse(items(activity).filterIsInstance<ListItem.ButtonItem>().any { it.button.id == "js_tools" })
    }
}
