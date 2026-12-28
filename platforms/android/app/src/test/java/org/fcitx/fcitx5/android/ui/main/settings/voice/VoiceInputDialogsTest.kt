/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.ui.main.settings.voice

import android.content.ComponentName
import android.content.ContextWrapper
import android.content.Intent
import android.content.pm.ApplicationInfo
import android.content.pm.ResolveInfo
import android.content.pm.ServiceInfo
import android.os.Looper
import android.os.UserManager
import androidx.appcompat.app.AlertDialog
import kotlinx.coroutines.runBlocking
import org.fcitx.fcitx5.android.BuildConfig
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.common.ipc.VoiceInputIpc
import org.fcitx.fcitx5.android.data.prefs.AppPrefs
import org.fcitx.fcitx5.android.input.dialog.VoiceInputPickerDialog
import org.fcitx.fcitx5.android.input.voice.OfflineVoiceMode
import org.fcitx.fcitx5.android.input.voice.OfflineVoiceModel
import org.fcitx.fcitx5.android.input.voice.VoiceInputChoices
import org.fcitx.fcitx5.android.input.voice.VoiceInputProviderManager
import org.fcitx.fcitx5.android.ui.common.SettingsUiActivity
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.junit.After
import org.junit.Assert.*
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.android.controller.ActivityController
import org.robolectric.annotation.Config
import java.io.File
import java.io.RandomAccessFile

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [Config.OLDEST_SDK], application = FcitxApplication::class, shadows = [EditorApplicationShadow::class])
class VoiceInputDialogsTest {
    private class HostActivity : SettingsUiActivity()
    private lateinit var controller: ActivityController<HostActivity>
    @get:Rule val temporary = TemporaryFolder()

    @Before fun setUp() {
        controller = Robolectric.buildActivity(HostActivity::class.java).setup()
        AppPrefs.getInstance().keyboard.preferredVoiceInput.setValue("")
    }
    @After fun tearDown() {
        AppPrefs.getInstance().keyboard.preferredVoiceInput.setValue("")
        controller.pause().stop().destroy()
    }

    private val action = BuildConfig.APPLICATION_ID + VoiceInputIpc.SERVICE_ACTION_SUFFIX

    /** Registers an external AIDL voice provider the same way a real plugin APK is discovered. */
    private fun installPluginService(packageName: String, label: String): String {
        val applicationInfo = ApplicationInfo().apply {
            this.packageName = packageName
            enabled = true
            flags = ApplicationInfo.FLAG_INSTALLED
        }
        val serviceInfo = ServiceInfo().apply {
            this.packageName = packageName
            name = "$packageName.VoiceService"
            this.applicationInfo = applicationInfo
            nonLocalizedLabel = label
            enabled = true
            exported = true
        }
        shadowOf(controller.get().packageManager).addResolveInfoForIntent(
            Intent(action),
            ResolveInfo().apply { this.serviceInfo = serviceInfo },
        )
        return VoiceInputProviderManager.ID_PREFIX +
            ComponentName(packageName, serviceInfo.name).flattenToShortString()
    }

    @Test fun choicesOfferOfflineAndDiscoveredAidlProviders() {
        val context = controller.get()
        val id = installPluginService("com.example.voice.one", "First AIDL")

        val choices = VoiceInputChoices.list(context)
        assertEquals(VoiceInputChoices.OFFLINE_ID, choices[0].id)
        assertEquals(context.getString(R.string.voice_engine_offline), choices[0].label)
        // 不再提供「系统默认」项，也不混入系统里的第三方语音输入法。
        assertEquals(2, choices.size)
        val plugin = choices.single { it.id == id }
        assertEquals("First AIDL", plugin.label)
        assertEquals(context.getString(R.string.voice_engine_aidl), plugin.source)
    }

    @Test fun saySomethingPluginLabelIgnoresPackageAndEdition() {
        val context = controller.get()
        // 包名故意不是 com.brycewg.asrkb：显示名只由服务自报名称决定，不按包名硬编码。
        val freeId = installPluginService("com.example.whatever", "说点啥联动")
        val proId = installPluginService("com.example.whatever.pro", "说点啥 Pro 联动")

        val choices = VoiceInputChoices.list(context)
        val expected = context.getString(R.string.voice_engine_say_something_aidl)
        assertEquals(expected, choices.single { it.id == freeId }.label)
        assertEquals(expected, choices.single { it.id == proId }.label)
    }

    @Test fun pickerChecksSelectionPersistsChoiceAndCancelKeepsIt() {
        val context = controller.get()
        val first = installPluginService("com.example.voice.one", "First AIDL")
        val second = installPluginService("com.example.voice.two", "Second AIDL")
        val preference = AppPrefs.getInstance().keyboard.preferredVoiceInput
        preference.setValue(second)
        val choices = VoiceInputChoices.list(context)
        val firstIndex = choices.indexOfFirst { it.id == first }
        assertTrue(firstIndex >= 0)

        val dialog = VoiceInputPickerDialog.build(context) {}.apply { show() }
        shadowOf(Looper.getMainLooper()).idle()
        assertEquals(choices.indexOfFirst { it.id == second }, dialog.listView.checkedItemPosition)
        dialog.listView.performItemClick(null, firstIndex, firstIndex.toLong())
        assertEquals(first, preference.getValue())

        val next = VoiceInputPickerDialog.build(context) {
            fail("Cancel must not select an engine")
        }.apply { show() }
        assertEquals(firstIndex, next.listView.checkedItemPosition)
        next.getButton(AlertDialog.BUTTON_NEGATIVE).performClick()
        shadowOf(Looper.getMainLooper()).idle()
        assertEquals(first, preference.getValue())
    }

    @Test fun modelRemovalRequiresReleaseAndKeepsOtherFiles() = runBlocking {
        val noBackup = temporary.newFolder()
        val context = object : ContextWrapper(controller.get()) {
            override fun getNoBackupFilesDir() = noBackup
        }
        shadowOf(context.getSystemService(UserManager::class.java)).setUserUnlocked(true)
        val root = File(noBackup, "offline-voice")
        val mode = OfflineVoiceMode.STREAMING
        val otherMode = OfflineVoiceMode.UTTERANCE
        val model = installedFixture(root, mode)
        val other = installedFixture(root, otherMode)

        assertEquals(model, OfflineVoiceModel.installed(context, mode))
        assertEquals(other, OfflineVoiceModel.installed(context, otherMode))
        assertFalse(OfflineVoiceModel.remove(context, mode) { false })
        assertEquals(model, OfflineVoiceModel.installed(context, mode))
        assertTrue(OfflineVoiceModel.remove(context, mode) {
            assertTrue(model.isDirectory)
            true
        })
        assertNull(OfflineVoiceModel.installed(context, mode))
        assertEquals(other, OfflineVoiceModel.installed(context, otherMode))
    }

    private fun installedFixture(root: File, mode: OfflineVoiceMode): File {
        val model = File(root, mode.directoryName).apply { mkdirs() }
        for ((name, bytes) in mode.files) {
            RandomAccessFile(File(model, name), "rw").use { it.setLength(bytes) }
        }
        return model
    }
}
