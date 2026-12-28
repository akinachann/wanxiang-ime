/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.ui.main

import android.content.Intent
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.LayerDrawable
import android.os.Looper
import android.os.UserManager
import android.view.Gravity
import android.view.View
import android.widget.FrameLayout
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.TextView
import androidx.appcompat.app.AlertDialog
import androidx.appcompat.view.menu.MenuItemImpl
import androidx.coordinatorlayout.widget.CoordinatorLayout
import androidx.navigation.fragment.FragmentNavigator
import androidx.navigation.fragment.NavHostFragment
import androidx.navigation.fragment.findNavController
import androidx.preference.ListPreference
import androidx.preference.Preference
import androidx.preference.PreferenceFragmentCompat
import androidx.preference.PreferenceGroup
import androidx.preference.PreferenceViewHolder
import androidx.preference.SwitchPreferenceCompat
import com.google.android.material.appbar.MaterialToolbar
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.awaitCancellation
import org.fcitx.fcitx5.android.BuildConfig
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.core.FcitxAPI
import org.fcitx.fcitx5.android.core.DirectRimeConfig
import org.fcitx.fcitx5.android.core.RawConfig
import org.fcitx.fcitx5.android.daemon.FcitxConnection
import org.fcitx.fcitx5.android.data.prefs.AppPrefs
import org.fcitx.fcitx5.android.input.keyboard.CodeChoiceDisplay
import org.fcitx.fcitx5.android.input.voice.OfflineVoiceMode
import org.fcitx.fcitx5.android.input.voice.OfflineVoiceModelDialog
import org.fcitx.fcitx5.android.testing.FcitxDaemonTestDelegate
import org.fcitx.fcitx5.android.testing.FcitxDaemonTestShadow
import org.fcitx.fcitx5.android.ui.main.settings.behavior.AdvancedSettingsFragment
import org.fcitx.fcitx5.android.ui.main.settings.behavior.CodeChoiceSettingsFragment
import org.fcitx.fcitx5.android.ui.main.settings.behavior.KeyboardGroupFragment
import org.fcitx.fcitx5.android.ui.main.settings.behavior.RimeSchemeUpdatesFragment
import org.fcitx.fcitx5.android.ui.main.settings.behavior.SymbolCatalogFragment
import org.fcitx.fcitx5.android.ui.main.settings.behavior.SymbolSettingsFragment
import org.fcitx.fcitx5.android.ui.main.settings.group.SettingsGroupAction
import org.fcitx.fcitx5.android.ui.main.settings.group.SettingsGroupFragment
import org.fcitx.fcitx5.android.ui.main.settings.group.SettingsGroupSpecs
import org.fcitx.fcitx5.android.ui.main.settings.im.InputMethodConfigFragment
import org.fcitx.fcitx5.android.ui.main.settings.im.RimeResourceImportsActivity
import org.fcitx.fcitx5.android.ui.main.settings.im.RimeEngineManagerActivity
import org.fcitx.fcitx5.android.ui.main.settings.im.RimeUserDictionariesActivity
import org.fcitx.fcitx5.android.ui.main.settings.behavior.webdav.WebDavSyncActivity
import org.fcitx.fcitx5.android.ui.main.settings.voice.JsVoicePluginsActivity
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.fcitx.fcitx5.android.ui.main.settings.search.SettingsSearchIndex
import org.fcitx.fcitx5.android.ui.main.settings.SettingsRoute
import org.fcitx.fcitx5.android.ui.main.update.ReleaseInfo
import org.fcitx.fcitx5.android.ui.main.update.UpdateCheckActivity
import org.fcitx.fcitx5.android.utils.Const
import org.junit.Assert.*
import org.junit.After
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RuntimeEnvironment
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import org.robolectric.shadows.ShadowDialog
import java.lang.reflect.Proxy

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [Config.OLDEST_SDK, 35], application = FcitxApplication::class,
    shadows = [EditorApplicationShadow::class, FcitxDaemonTestShadow::class])
class SettingsEntryNavigationTest {
    @Before fun prepareDaemon() { FcitxDaemonTestShadow.install(SettingsNavigationDaemonDelegate()) }
    @After fun resetDaemon() { FcitxDaemonTestShadow.reset() }

    private fun page(block: (MainActivity, () -> PreferenceFragmentCompat) -> Unit) {
        // STARTED is enough to navigate; The home screen's foreground release check is outside this test.
        val controller = Robolectric.buildActivity(MainActivity::class.java, Intent()).create().start().visible()
        try {
            val activity = controller.get()
            val nav = activity.supportFragmentManager.findFragmentById(R.id.nav_host_fragment) as NavHostFragment
            fun current(): PreferenceFragmentCompat {
                nav.childFragmentManager.executePendingTransactions()
                return nav.childFragmentManager.primaryNavigationFragment as PreferenceFragmentCompat
            }
            block(activity, ::current)
        } finally { controller.stop().destroy() }
    }

    private fun PreferenceGroup.entries(): List<Preference> = (0 until preferenceCount).map(::getPreference)
    private fun PreferenceGroup.find(title: CharSequence): Preference = entries().firstOrNull { it.title == title }
        ?: entries().filterIsInstance<PreferenceGroup>().firstNotNullOfOrNull { group ->
            runCatching { group.find(title) }.getOrNull()
        } ?: error("Missing preference: $title")

    @Test fun catalogsOpenAsSeparatePagesAndReturnToTheirParent() = page { activity, current ->
        val home = current().preferenceScreen
        val entry = home.find(activity.getString(R.string.emoji_and_symbols))
        assertTrue(entry.icon is android.graphics.drawable.LayerDrawable)
        entry.performClick()
        val parent = current() as SymbolSettingsFragment
        for (title in listOf(R.string.symbol_catalog_symbols_title, R.string.symbol_catalog_emoji_title,
            R.string.symbol_catalog_kaomoji_title)) {
            val link = parent.preferenceScreen.find(activity.getString(title))
            assertEquals(R.layout.preference_settings_navigation, link.widgetLayoutResource)
            link.performClick()
            val child = current() as SymbolCatalogFragment
            assertEquals(activity.getString(title), child.requireView().findViewById<MaterialToolbar>(R.id.toolbar).title)
            val list = child.preferenceScreen
            assertTrue(list.find(activity.getString(R.string.export)).isSelectable)
            assertTrue(list.find(activity.getString(R.string.symbol_catalog_import)).isSelectable)
            assertTrue(list.find(activity.getString(R.string.symbol_catalog_builtin)).isSelectable)
            activity.onSupportNavigateUp()
            assertSame(parent, current())
        }
    }

    @Test fun homeHasOnlyTheKeyboardTestActionAndAboutIsTheLastMoreEntry() = page { activity, current ->
        val home = current() as MainFragment
        val menu = home.requireView().findViewById<MaterialToolbar>(R.id.toolbar).menu
        assertEquals(1, menu.size())
        val testInput = menu.getItem(0)
        assertEquals(R.id.keyboard_test_entry, testInput.itemId)
        assertTrue(testInput.isVisible && testInput.isEnabled)
        assertTrue((testInput as MenuItemImpl).requiresActionButton())
        val more = home.preferenceScreen.find(activity.getString(R.string.settings_home_category_more)) as PreferenceGroup
        assertEquals(activity.getString(R.string.about), more.entries().last().title)
        assertFalse(more.entries().any { it.title == activity.getString(R.string.faq) || it.title == activity.getString(R.string.developer) })
    }

    @Test fun rimeMaintenanceFloatsOnTheSettingsHomeAndRunsTheExistingActions() {
        val pending = CompletableDeferred<Unit>()
        val daemon = SettingsNavigationDaemonDelegate(pending)
        FcitxDaemonTestShadow.install(daemon)
        page { activity, current ->
            val home = current()
            val root = home.requireView()
            val actions = root.findViewById<View>(R.id.settings_home_rime_actions)
            val deploy = root.findViewById<LinearLayout>(R.id.settings_rime_redeploy)
            val sync = root.findViewById<LinearLayout>(R.id.settings_rime_sync)
            val deployCircle = root.findViewById<FrameLayout>(R.id.settings_rime_redeploy_circle)
            val syncCircle = root.findViewById<FrameLayout>(R.id.settings_rime_sync_circle)
            val deployIcon = root.findViewById<ImageView>(R.id.settings_rime_redeploy_icon)
            val syncIcon = root.findViewById<ImageView>(R.id.settings_rime_sync_icon)
            val deployLabel = root.findViewById<TextView>(R.id.settings_rime_redeploy_label)
            val syncLabel = root.findViewById<TextView>(R.id.settings_rime_sync_label)
            val palette = SettingsHomeRimeActionStyle.resolve(activity)
            val deployLayers = deployCircle.background as LayerDrawable
            val syncLayers = syncCircle.background as LayerDrawable

            assertEquals(Gravity.BOTTOM or Gravity.END, (actions.layoutParams as CoordinatorLayout.LayoutParams).gravity)
            assertEquals(LinearLayout.VERTICAL, deploy.orientation)
            assertEquals(LinearLayout.VERTICAL, sync.orientation)
            assertEquals(0, deploy.indexOfChild(deployCircle))
            assertEquals(1, deploy.indexOfChild(deployLabel))
            assertEquals(0, sync.indexOfChild(syncCircle))
            assertEquals(1, sync.indexOfChild(syncLabel))
            val circleSize = activity.resources.getDimensionPixelSize(R.dimen.settings_home_rime_action_diameter)
            val iconSize = activity.resources.getDimensionPixelSize(R.dimen.settings_home_rime_action_icon_size)
            for (circle in listOf(deployCircle, syncCircle)) {
                assertEquals(circleSize, circle.layoutParams.width)
                assertEquals(circleSize, circle.layoutParams.height)
            }
            for (icon in listOf(deployIcon, syncIcon)) {
                assertEquals(iconSize, icon.layoutParams.width)
                assertEquals(iconSize, icon.layoutParams.height)
            }
            assertEquals(sync.minimumWidth, deploy.minimumWidth)
            assertTrue(deploy.minimumWidth >= circleSize)
            assertEquals(syncLabel.textSize, deployLabel.textSize, 0f)
            assertEquals(3, deployLayers.numberOfLayers)
            assertEquals(3, syncLayers.numberOfLayers)
            assertEquals(GradientDrawable.OVAL, (deployLayers.getDrawable(0) as GradientDrawable).shape)
            assertEquals(GradientDrawable.OVAL, (syncLayers.getDrawable(0) as GradientDrawable).shape)
            assertEquals(palette.onPrimary, deployIcon.imageTintList?.defaultColor)
            assertEquals(palette.primary, syncIcon.imageTintList?.defaultColor)
            assertEquals(palette.primary, deployLabel.currentTextColor)
            assertEquals(palette.syncLabel, syncLabel.currentTextColor)
            assertEquals(activity.getString(R.string.settings_home_action_deploy), deployLabel.text.toString())
            assertEquals(activity.getString(R.string.settings_home_action_sync), syncLabel.text.toString())
            assertEquals(activity.getString(R.string.settings_home_action_deploy), deploy.contentDescription.toString())
            assertEquals(activity.getString(R.string.settings_home_action_sync), sync.contentDescription.toString())
            assertTrue(deploy.isClickable)
            assertTrue(sync.isClickable)

            val indexed = SettingsSearchIndex.entries(activity)
            assertEquals(deploy.id, indexed.single { it.titleRes == R.string.reload_config }.homeActionId)
            assertEquals(sync.id, indexed.single { it.titleRes == R.string.rime_sync_user_dictionary }.homeActionId)

            deploy.performClick()
            shadowOf(Looper.getMainLooper()).idle()
            assertEquals(listOf("rime" to "deploy"), daemon.maintenanceCalls)
            assertFalse(deploy.isEnabled)
            assertFalse(sync.isEnabled)

            sync.performClick()
            shadowOf(Looper.getMainLooper()).idle()
            assertEquals(listOf("rime" to "deploy"), daemon.maintenanceCalls)

            pending.complete(Unit)
            shadowOf(Looper.getMainLooper()).idle()
            assertTrue(sync.isEnabled)
            sync.performClick()
            shadowOf(Looper.getMainLooper()).idle()
            assertEquals(listOf("rime" to "deploy", "rime" to "sync"), daemon.maintenanceCalls)

            val engineGroup = home.preferenceScreen.find(
                activity.getString(R.string.settings_home_category_rime_engine),
            ) as PreferenceGroup
            engineGroup.entries().single { it.title == activity.getString(R.string.settings_rime_section_data) }.performClick()
            val engineSettings = current() as InputMethodConfigFragment
            assertEquals("rime", engineSettings.args.uniqueName)
            assertEquals(activity.getString(R.string.settings_rime_section_data), engineSettings.getPageTitle())
            assertNull(engineSettings.requireView().findViewById<View>(R.id.settings_home_rime_actions))
        }
    }

    @Test fun onlyAnAndroidUpdateAddsAClickableShortcutAfterTheHomeVersion() = page { activity, current ->
        val home = current()
        val about = home.preferenceScreen.find(activity.getString(R.string.about)) as SettingsHomeAboutPreference
        val row = activity.layoutInflater.inflate(about.layoutResource, FrameLayout(activity), false)
        val holder = PreferenceViewHolder.createInstanceForTests(row)
        val line = row.findViewById<TextView>(android.R.id.summary)
        val version = activity.getString(R.string.settings_home_about_version, BuildConfig.VERSION_NAME)
        fun release(androidVersion: String) = ReleaseInfo(
            "v99.0.0", "v99.0.0", "<!-- wanxiang-ime-android-last-changed: $androidVersion -->", emptyList()
        )

        about.showRelease(release("v0.0.1"))
        about.onBindViewHolder(holder)
        assertEquals(version, line.text.toString())
        assertFalse(line.isClickable)

        about.showRelease(release("v99.0.0"))
        about.onBindViewHolder(holder)
        assertEquals("$version " + activity.getString(R.string.update_new_version_badge), line.text.toString())
        assertTrue(line.performClick())
        assertEquals(UpdateCheckActivity::class.java.name, shadowOf(activity).nextStartedActivity.component?.className)

        about.showRelease(release("v0.0.1"))
        about.onBindViewHolder(holder)
        assertEquals(version, line.text.toString())
        assertFalse(line.isClickable)
        assertFalse(line.isFocusable)
        assertFalse(line.performClick())

        about.showRelease(release("v99.0.0"))
        about.performClick()
        assertTrue(current() is AboutFragment)
    }

    @Test fun aboutOpensFromHomeAndFaqFollowsTheGuideAndOpensItsUrl() = page { activity, current ->
        val home = current()
        val aboutEntry = home.preferenceScreen.find(activity.getString(R.string.about))
        assertEquals(activity.getString(R.string.settings_home_about_version, BuildConfig.VERSION_NAME),
            aboutEntry.summary.toString())
        aboutEntry.performClick()
        val about = current() as AboutFragment
        val entries = about.preferenceScreen.entries()
        val guide = entries.indexOfFirst { it.title == activity.getString(R.string.direct_rime_about_guide) }
        val faq = entries[guide + 1]
        assertEquals(activity.getString(R.string.faq), faq.title)
        faq.performClick()
        val intent = shadowOf(activity).nextStartedActivity
        assertEquals(Intent.ACTION_VIEW, intent.action)
        assertEquals(Const.faqUrl, intent.data.toString())
        val indexed = SettingsSearchIndex.entries(activity).single { it.titleRes == R.string.faq }
        assertEquals(SettingsRoute.About, indexed.route)
        assertEquals(listOf(R.string.about), indexed.pathRes)
    }

    @Test fun voiceServiceAndOfflineModelOpenFromHomeAndJsToolsRemainInConvenience() = page { activity, current ->
        shadowOf(activity.getSystemService(UserManager::class.java)).setUserUnlocked(true)
        current().preferenceScreen.find(activity.getString(R.string.settings_group_convenience)).performClick()
        val convenience = current() as SettingsGroupFragment
        convenience.preferenceScreen.find(activity.getString(R.string.js_voice_plugins_title)).performClick()
        val shortcut = shadowOf(activity).nextStartedActivity
        assertEquals(JsVoicePluginsActivity::class.java.name, shortcut.component?.className)
        assertTrue(convenience.findNavController().popBackStack())
        val voiceTitle = activity.getString(R.string.keyboard_category_voice)
        val inputGroup = requireNotNull(SettingsGroupSpecs.find(SettingsGroupSpecs.ID_INPUT))
        assertTrue(inputGroup.entries(activity).any { it.title == R.string.keyboard_category_voice })
        current().preferenceScreen.find(voiceTitle).performClick()
        val voice = current() as KeyboardGroupFragment
        val showVoiceButton = AppPrefs.getInstance().keyboard.showVoiceInputButton
        assertEquals("show_voice_input_button", showVoiceButton.key)
        assertFalse(showVoiceButton.defaultValue)
        val entries = voice.preferenceScreen.entries()
        // Fork keeps the preferred AIDL provider and the JS tools entry next to upstream's voice settings.
        assertEquals(
            setOf(
                showVoiceButton.key,
                KeyboardGroupFragment.VOICE_SERVICE_KEY,
                "preferred_voice_input",
                OfflineVoiceMode.PREFERENCE_KEY,
                KeyboardGroupFragment.OFFLINE_VOICE_MODEL_KEY,
                "tool_js_voice_plugins",
            ),
            entries.map { it.key }.toSet(),
        )
        val toggle = entries.single { it.key == showVoiceButton.key } as SwitchPreferenceCompat
        assertEquals(activity.getString(R.string.show_voice_input_button), toggle.title)
        val previouslyChecked = toggle.isChecked
        try {
            toggle.performClick()
            assertEquals(!previouslyChecked, showVoiceButton.getValue())
        } finally {
            toggle.isChecked = previouslyChecked
        }
        val service = entries.single { it.key == KeyboardGroupFragment.VOICE_SERVICE_KEY }
        assertEquals(activity.getString(R.string.voice_service_title), service.title)
        assertEquals(activity.getString(R.string.offline_voice_model_title), service.summary)
        val preferred = entries.single { it.key == "preferred_voice_input" }
        assertEquals(activity.getString(R.string.preferred_voice_input), preferred.title)
        val model = entries.single { it.key == KeyboardGroupFragment.OFFLINE_VOICE_MODEL_KEY }
        assertEquals(KeyboardGroupFragment.OFFLINE_VOICE_MODEL_KEY, model.key)
        assertEquals(activity.getString(R.string.offline_voice_model_title), model.title)
        val selection = entries.single { it.key == OfflineVoiceMode.PREFERENCE_KEY } as ListPreference
        val modePref = AppPrefs.getInstance().keyboard.offlineVoiceMode
        assertEquals(activity.getString(R.string.offline_voice_mode_title), selection.title)
        assertEquals(OfflineVoiceMode.STREAMING, modePref.defaultValue)
        assertEquals(listOf(OfflineVoiceMode.STREAMING.name, OfflineVoiceMode.UTTERANCE.name),
            selection.entryValues.map { it.toString() })
        val previousMode = modePref.getValue()
        try {
            selection.value = OfflineVoiceMode.UTTERANCE.name
            shadowOf(Looper.getMainLooper()).idle()
            assertEquals(OfflineVoiceMode.UTTERANCE, modePref.getValue())
            assertEquals(OfflineVoiceModelDialog.summary(activity), model.summary)
        } finally {
            selection.value = previousMode.name
        }
        val voiceTools = entries.single { it.key == "tool_js_voice_plugins" }
        assertEquals(activity.getString(R.string.js_voice_plugins_title), voiceTools.title)
        model.performClick()
        val dialog = ShadowDialog.getLatestDialog() as AlertDialog
        try {
            assertEquals(activity.getString(R.string.offline_voice_download),
                dialog.getButton(AlertDialog.BUTTON_POSITIVE).text.toString())
        } finally {
            dialog.dismiss()
        }

        val index = SettingsSearchIndex.entries(activity)
        assertNull(AppPrefs.getInstance().keyboard.managedPreferences["space_long_press_behavior"])
        assertFalse(index.any { it.preferenceKey == "space_long_press_behavior" })
        val toolsEntries = index.filter { it.titleRes == R.string.js_voice_plugins_title }
        assertEquals(2, toolsEntries.size)
        val tools = toolsEntries.single {
            it.pathRes == listOf(
                R.string.settings_search_group_android,
                R.string.settings_group_convenience,
            )
        }
        assertEquals(JsVoicePluginsActivity::class.java, tools.activityClass)
        val voiceToolsEntry = toolsEntries.single {
            it.route == SettingsRoute.KeyboardGroup(KeyboardGroupFragment.GROUP_VOICE)
        }
        assertEquals(voiceTools.key, voiceToolsEntry.preferenceKey)
        val modelEntry = index.single { it.titleRes == R.string.offline_voice_model_title }
        assertEquals(SettingsRoute.KeyboardGroup(KeyboardGroupFragment.GROUP_VOICE), modelEntry.route)
        assertEquals(model.key, modelEntry.preferenceKey)
        val modeEntry = index.single { it.titleRes == R.string.offline_voice_mode_title }
        assertEquals(modelEntry.route, modeEntry.route)
        assertEquals(modelEntry.pathRes, modeEntry.pathRes)
        assertEquals(selection.key, modeEntry.preferenceKey)
        val buttonEntry = index.single { it.titleRes == R.string.show_voice_input_button }
        assertEquals(modelEntry.route, buttonEntry.route)
        assertEquals(showVoiceButton.key, buttonEntry.preferenceKey)
        val serviceEntry = index.single { it.titleRes == R.string.voice_service_title }
        assertEquals(modelEntry.route, serviceEntry.route)
        assertEquals(KeyboardGroupFragment.VOICE_SERVICE_KEY, serviceEntry.preferenceKey)
        val voiceEntry = index.single { it.titleRes == R.string.keyboard_category_voice }
        assertEquals(voiceEntry.route, modelEntry.route)
        assertEquals(listOf(R.string.settings_search_group_android), voiceEntry.pathRes)
        assertEquals(voiceEntry.pathRes + R.string.keyboard_category_voice, modelEntry.pathRes)
    }

    @Test fun codeSelectorOpensFromTheThirdInputEntryWithDictionaryCodesByDefault() = page { activity, current ->
        current().preferenceScreen.find(activity.getString(R.string.settings_group_input)).performClick()
        val input = current() as SettingsGroupFragment
        val title = activity.getString(R.string.code_choice_settings)
        assertEquals(title, input.preferenceScreen.entries()[2].title)

        val group = requireNotNull(SettingsGroupSpecs.find(SettingsGroupSpecs.ID_INPUT))
        assertEquals(SettingsGroupAction.Route(SettingsRoute.CodeChoices), group.entries(activity)[2].action)
        val destinations = input.findNavController().graph.filterIsInstance<FragmentNavigator.Destination>()
        val selector = destinations.single { it.className == CodeChoiceSettingsFragment::class.java.name }
        assertEquals(title, selector.label)

        val displayKey = AppPrefs.getInstance().codeChoices.display.key
        assertEquals("code_choice_display", displayKey)
        assertFalse(displayKey in KeyboardGroupFragment.KEYS_BY_GROUP.getValue(KeyboardGroupFragment.GROUP_CANDIDATE))

        val indexed = SettingsSearchIndex.entries(activity).single { it.titleRes == R.string.code_choice_display }
        assertEquals(SettingsRoute.CodeChoices, indexed.route)
        assertEquals(R.string.code_choice_settings, indexed.pathRes.last())
        assertEquals(displayKey, indexed.preferenceKey)

        input.preferenceScreen.entries()[2].performClick()
        val settings = current() as CodeChoiceSettingsFragment
        val toolbar = settings.requireView().findViewById<MaterialToolbar>(R.id.toolbar)
        assertEquals(title, toolbar.title)
        val display = requireNotNull(settings.findPreference<ListPreference>(displayKey))
        assertEquals(CodeChoiceDisplay.Converted.name, display.value)
        assertEquals(activity.getString(R.string.code_choice_display_converted), display.entry)
    }

    @Test fun preeditAndPasswordOptionsLiveInInputGroupAndRetainTheirStorage() {
        val daemon = SettingsNavigationDaemonDelegate(preeditMode = "ComposingText")
        FcitxDaemonTestShadow.install(daemon)
        page { activity, current ->
            current().preferenceScreen.find(activity.getString(R.string.settings_group_input)).performClick()
            val input = current() as SettingsGroupFragment
            shadowOf(Looper.getMainLooper()).idle()
            val preedit = requireNotNull(input.findPreference<ListPreference>("PreeditMode"))
            assertEquals(activity.getString(R.string.rime_preedit_display), preedit.title)
            assertEquals(listOf("No", "ComposingText", "CommitPreview"), preedit.entryValues.map { it.toString() })
            assertEquals("ComposingText", preedit.value)
            assertFalse(preedit.isPersistent)
            assertTrue(preedit.isEnabled)
            preedit.callChangeListener("CommitPreview")
            shadowOf(Looper.getMainLooper()).idle()
            assertEquals("CommitPreview", daemon.preeditMode)
            assertEquals("CommitPreview", preedit.value)
            val pref = AppPrefs.getInstance().keyboard.allowImeInPasswordFields
            val password = requireNotNull(input.findPreference<SwitchPreferenceCompat>(pref.key))
            assertEquals(pref.getValue(), password.isChecked)
            assertEquals(activity.getString(R.string.allow_ime_in_password_fields), password.title)
            val index = SettingsSearchIndex.entries(activity)
            for ((title, key) in listOf(R.string.rime_preedit_display to "PreeditMode",
                R.string.allow_ime_in_password_fields to pref.key)) {
                val entry = index.single { it.titleRes == title }
                assertEquals(SettingsRoute.SettingsGroup(SettingsGroupSpecs.ID_INPUT), entry.route)
                assertEquals(listOf(R.string.settings_search_group_android, R.string.settings_group_input), entry.pathRes)
                assertEquals(key, entry.preferenceKey)
            }
        }
    }

    @Test fun dataManagementContainsOnlyTheExistingDataEntries() {
        FcitxDaemonTestShadow.install(SettingsNavigationDaemonDelegate(preeditMode = "No"))
        page { activity, current ->
            current().preferenceScreen.find(activity.getString(R.string.settings_rime_section_data)).performClick()
            val data = current() as InputMethodConfigFragment
            shadowOf(Looper.getMainLooper()).idle()
            assertEquals(listOf("UserDataDir", "DataDirManager", "ImportProfile", "CleanDeployAction"),
                data.preferenceScreen.entries().map { it.key })
            assertEquals(activity.getString(R.string.settings_rime_section_data), data.getPageTitle())
            assertNull(data.findPreference<Preference>("PreeditMode"))
            assertNull(data.findPreference<Preference>("allow_ime_in_password_fields"))
        }
    }

    @Test fun developerOpensFromAdvanced() = page { activity, current ->
        current().preferenceScreen.find(activity.getString(R.string.settings_group_advanced)).performClick()
        val advanced = current() as AdvancedSettingsFragment
        advanced.preferenceScreen.find(activity.getString(R.string.developer)).performClick()
        assertTrue(current() is DeveloperFragment)
    }

    @Test fun bundledRestorePrecedesWanxiangAndCustomUpdatesInTheSameGroup() = page { activity, current ->
        val rimeEngine = current().preferenceScreen.find(activity.getString(R.string.settings_home_category_rime_engine)) as PreferenceGroup
        assertEquals(
            listOf(
                activity.getString(R.string.rime_schema_selector_title),
                activity.getString(R.string.rime_resource_imports),
                activity.getString(R.string.user_dictionaries),
                activity.getString(R.string.settings_rime_section_data),
                activity.getString(R.string.wanxiang_group),
                activity.getString(R.string.rime_engine_variants_title)
            ),
            rimeEngine.entries().map { it.title }
        )
        val schemes = rimeEngine.find(activity.getString(R.string.rime_schema_selector_title))
        assertNotNull(schemes.icon)
        assertEquals(activity.getString(R.string.settings_home_input_schemes_summary), schemes.summary)
        val indexedSchemes = SettingsSearchIndex.entries(activity).single {
            it.titleRes == R.string.rime_schema_selector_title
        }
        assertEquals(SettingsRoute.MultiSelect(activity.getString(R.string.rime_schema_selector_title),
            "rime", "schema-selector", "Items", 1), indexedSchemes.route)
        val dictionaries = rimeEngine.find(activity.getString(R.string.rime_resource_imports))
        assertNotNull(dictionaries.icon)
        assertEquals(activity.getString(R.string.rime_resource_imports_summary), dictionaries.summary)
        val indexedDictionaries = SettingsSearchIndex.entries(activity).single {
            it.titleRes == R.string.rime_resource_imports
        }
        assertEquals(RimeResourceImportsActivity::class.java, indexedDictionaries.activityClass)
        assertEquals(indexedSchemes.pathRes, indexedDictionaries.pathRes)
        dictionaries.performClick()
        assertEquals(RimeResourceImportsActivity::class.java.name,
            shadowOf(activity).nextStartedActivity.component?.className)
        val data = rimeEngine.find(activity.getString(R.string.settings_rime_section_data))
        assertNotNull(data.icon)
        val search = SettingsSearchIndex.entries(activity)
        val userDictionaries = search.single { it.titleRes == R.string.user_dictionaries }
        assertEquals(indexedSchemes.pathRes, userDictionaries.pathRes)
        assertEquals(RimeUserDictionariesActivity::class.java, userDictionaries.activityClass)
        val webDav = search.single { it.titleRes == R.string.webdav_sync_title }
        assertEquals(userDictionaries.pathRes + R.string.user_dictionaries, webDav.pathRes)
        assertEquals(WebDavSyncActivity::class.java, webDav.activityClass)
        rimeEngine.find(activity.getString(R.string.user_dictionaries)).performClick()
        assertEquals(RimeUserDictionariesActivity::class.java.name,
            shadowOf(activity).nextStartedActivity.component?.className)
        val indexedData = search.single { it.titleRes == R.string.settings_rime_section_data }
        assertEquals(SettingsRoute.InputMethodConfig(activity.getString(R.string.settings_rime_section_data), "rime"), indexedData.route)
        assertEquals(indexedSchemes.pathRes, indexedData.pathRes)
        assertFalse(search.any { it.titleRes == R.string.rime_settings })
        val variants = search.single { it.titleRes == R.string.rime_engine_variants_title }
        assertEquals(indexedSchemes.pathRes, variants.pathRes)
        assertEquals(RimeEngineManagerActivity::class.java, variants.activityClass)
        rimeEngine.find(activity.getString(R.string.rime_engine_variants_title)).performClick()
        assertEquals(RimeEngineManagerActivity::class.java.name,
            shadowOf(activity).nextStartedActivity.component?.className)
        rimeEngine.find(activity.getString(R.string.wanxiang_group)).performClick()
        val group = current() as RimeSchemeUpdatesFragment
        val bundledAvailable = org.fcitx.fcitx5.android.data.BundledWanxiang.available(activity)
        val expectedTitles = buildList {
            if (bundledAvailable) add(activity.getString(R.string.bundled_wanxiang_restore))
            add(activity.getString(R.string.wanxiang_update))
            add(activity.getString(R.string.scheme_update_title))
        }
        assertEquals(expectedTitles, group.preferenceScreen.entries().map { it.title })

        val searchEntries = SettingsSearchIndex.entries(activity)
        if (bundledAvailable) {
            val bundled = searchEntries.single { it.titleRes == R.string.bundled_wanxiang_restore }
            assertEquals(SettingsRoute.RimeSchemeUpdates, bundled.route)
            group.preferenceScreen.entries()[0].performClick()
            val restoreIntent = shadowOf(activity).nextStartedActivity
            assertEquals(org.fcitx.fcitx5.android.ui.main.settings.im.RimeImportActivity::class.java.name,
                restoreIntent.component?.className)
            assertTrue(restoreIntent.getBooleanExtra(
                org.fcitx.fcitx5.android.ui.main.settings.im.RimeImportActivity.EXTRA_BUNDLED_WANXIANG, false))
        } else {
            assertTrue(searchEntries.none { it.titleRes == R.string.bundled_wanxiang_restore })
        }

        val wanxiangIndex = if (bundledAvailable) 1 else 0
        val wanxiang = searchEntries.single { it.titleRes == R.string.wanxiang_update }
        assertEquals(org.fcitx.fcitx5.android.ui.main.wanxiang.WanxiangUpdateActivity::class.java, wanxiang.activityClass)
        group.preferenceScreen.entries()[wanxiangIndex].performClick()
        assertEquals(org.fcitx.fcitx5.android.ui.main.wanxiang.WanxiangUpdateActivity::class.java.name,
            shadowOf(activity).nextStartedActivity.component?.className)

        val custom = searchEntries.single { it.titleRes == R.string.scheme_update_title }
        assertEquals(org.fcitx.fcitx5.android.ui.main.rimeupdate.RimeSchemeUpdateActivity::class.java, custom.activityClass)
        group.preferenceScreen.entries()[wanxiangIndex + 1].performClick()
        assertEquals(org.fcitx.fcitx5.android.ui.main.rimeupdate.RimeSchemeUpdateActivity::class.java.name,
            shadowOf(activity).nextStartedActivity.component?.className)
        assertTrue(searchEntries.none { it.titleRes == R.string.wanxiang_model_download })
    }

    @Test fun inputStatisticsIsLastInConvenienceAndSearchUsesThatBreadcrumb() = page { activity, current ->
        current().preferenceScreen.find(activity.getString(R.string.settings_group_convenience)).performClick()
        val convenience = current()
        assertEquals(activity.getString(R.string.stats_title), convenience.preferenceScreen.entries().last().title)
        convenience.preferenceScreen.find(activity.getString(R.string.stats_title)).performClick()
        assertEquals(org.fcitx.fcitx5.android.ui.main.stats.InputStatsActivity::class.java.name,
            shadowOf(activity).nextStartedActivity.component?.className)
        assertTrue(convenience.findNavController().popBackStack())
        current().preferenceScreen.find(activity.getString(R.string.settings_group_input)).performClick()
        assertTrue(runCatching { current().preferenceScreen.find(activity.getString(R.string.stats_title)) }.isFailure)
        val indexed = SettingsSearchIndex.entries(activity).single { it.titleRes == R.string.stats_title }
        assertEquals(listOf(R.string.settings_search_group_android, R.string.settings_group_convenience), indexed.pathRes)
        assertEquals(org.fcitx.fcitx5.android.ui.main.stats.InputStatsActivity::class.java, indexed.activityClass)
    }
}

/** Navigation and entry placement do not require starting a native input engine. */
private class SettingsNavigationDaemonDelegate(
    private val maintenanceCompletion: CompletableDeferred<Unit>? = null,
    var preeditMode: String? = null,
) : FcitxDaemonTestDelegate {
    val maintenanceCalls = mutableListOf<Pair<String, String>>()
    private val maintenanceApi = Proxy.newProxyInstance(
        FcitxAPI::class.java.classLoader, arrayOf(FcitxAPI::class.java)
    ) { _, method, args ->
        check(method.name == "setAddonSubConfig") { "Unexpected engine call: ${method.name}" }
        maintenanceCalls += (args[0] as String) to (args[1] as String)
        Unit
    } as FcitxAPI

    private val settingsApi = Proxy.newProxyInstance(
        FcitxAPI::class.java.classLoader, arrayOf(FcitxAPI::class.java)
    ) { _, method, args ->
        when (method.name) {
            "getImConfig" -> DirectRimeConfig(RuntimeEnvironment.getApplication()).describe().apply {
                this["cfg"]["PreeditMode"].value = requireNotNull(preeditMode)
            }
            "setImConfig" -> {
                preeditMode = (args[1] as RawConfig)["PreeditMode"].value
                Unit
            }
            else -> error("Unexpected settings call: ${method.name}")
        }
    } as FcitxAPI

    override fun connect(name: String): FcitxConnection = object : FcitxConnection {
        override fun <T> runImmediately(block: suspend FcitxAPI.() -> T): T = error("Unexpected engine read")
        override suspend fun <T> runOnReady(block: suspend FcitxAPI.() -> T): T {
            if (!name.startsWith("settings-addon-action-")) {
                if (preeditMode == null) awaitCancellation()
                return block(settingsApi)
            }
            val result = block(maintenanceApi)
            maintenanceCompletion?.await()
            return result
        }
        override fun runIfReady(block: suspend FcitxAPI.() -> Unit) {}
        override val lifecycleScope = CoroutineScope(Dispatchers.Unconfined)
    }
    override fun disconnect(name: String) {}
}
