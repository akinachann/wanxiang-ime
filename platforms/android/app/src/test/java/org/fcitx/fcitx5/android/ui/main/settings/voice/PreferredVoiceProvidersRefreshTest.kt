/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.ui.main.settings.voice

import android.content.ComponentName
import android.content.Intent
import android.content.pm.ApplicationInfo
import android.content.pm.ResolveInfo
import android.content.pm.ServiceInfo
import org.fcitx.fcitx5.android.BuildConfig
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.common.ipc.VoiceInputIpc
import org.fcitx.fcitx5.android.data.prefs.ManagedPreferenceUi
import org.fcitx.fcitx5.android.input.voice.AsrkbVoiceInputProvider
import org.fcitx.fcitx5.android.input.voice.VoiceInputProviderManager
import org.fcitx.fcitx5.android.ui.common.SettingsUiActivity
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.android.controller.ActivityController
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [28], application = FcitxApplication::class, shadows = [EditorApplicationShadow::class])
class PreferredVoiceProvidersRefreshTest {
    private class HostActivity : SettingsUiActivity()
    private lateinit var controller: ActivityController<HostActivity>
    private val action = BuildConfig.APPLICATION_ID + VoiceInputIpc.SERVICE_ACTION_SUFFIX
    private val first = ComponentName("com.example.voice.one", "com.example.voice.one.VoiceService")
    private val second = ComponentName("com.example.voice.two", "com.example.voice.two.VoiceService")

    @Before fun setUp() {
        AsrkbVoiceInputProvider.clearForTests()
        controller = Robolectric.buildActivity(HostActivity::class.java).setup()
    }

    @After fun tearDown() {
        AsrkbVoiceInputProvider.clearForTests()
        controller.pause().stop().destroy()
    }

    private fun installProvider(component: ComponentName, label: String) {
        val applicationInfo = ApplicationInfo().apply {
            packageName = component.packageName
            enabled = true
            flags = ApplicationInfo.FLAG_INSTALLED
        }
        val serviceInfo = ServiceInfo().apply {
            packageName = component.packageName
            name = component.className
            this.applicationInfo = applicationInfo
            nonLocalizedLabel = label
            enabled = true
            exported = true
        }
        shadowOf(controller.get().packageManager).addResolveInfoForIntent(
            Intent(action),
            ResolveInfo().apply { this.serviceInfo = serviceInfo },
        )
    }

    private fun id(component: ComponentName) =
        VoiceInputProviderManager.ID_PREFIX + component.flattenToShortString()

    @Test fun existingPreferenceRefreshesNewAidlServicesWithoutLosingSelection() {
        installProvider(first, "First AIDL")
        val preference = ManagedPreferenceUi.VoiceInputList(
            R.string.preferred_voice_input,
            "preferred_voice_input",
            "",
        ).createUi(controller.get())
        preference.value = id(first)
        assertTrue(preference.entryValues.any { it == id(first) })
        assertFalse(preference.entryValues.any { it == id(second) })

        installProvider(second, "Second AIDL")
        assertFalse(preference.entryValues.any { it == id(second) })
        ManagedPreferenceUi.VoiceInputList.refreshEntries(preference)

        val added = preference.entryValues.indexOfFirst { it == id(second) }
        assertTrue(added >= 0)
        assertEquals("Second AIDL", preference.entries[added].toString())
        assertEquals(id(first), preference.value)
    }
}
