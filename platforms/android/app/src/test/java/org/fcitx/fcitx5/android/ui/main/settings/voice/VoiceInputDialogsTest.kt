/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.ui.main.settings.voice

import android.content.ContextWrapper
import android.content.pm.ApplicationInfo
import android.content.pm.PackageInfo
import android.content.pm.ServiceInfo
import android.os.Looper
import android.os.UserManager
import androidx.appcompat.app.AlertDialog
import kotlinx.coroutines.runBlocking
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.data.prefs.AppPrefs
import org.fcitx.fcitx5.android.input.dialog.VoiceInputPickerDialog
import org.fcitx.fcitx5.android.input.voice.AsrkbVoiceInputProvider
import org.fcitx.fcitx5.android.input.voice.OfflineVoiceModel
import org.fcitx.fcitx5.android.input.voice.VoiceInputChoices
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

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [28], application = FcitxApplication::class, shadows = [EditorApplicationShadow::class])
class VoiceInputDialogsTest {
    private class HostActivity : SettingsUiActivity()
    private lateinit var controller: ActivityController<HostActivity>
    @get:Rule val temporary = TemporaryFolder()

    @Before fun setUp() {
        AsrkbVoiceInputProvider.clearForTests()
        controller = Robolectric.buildActivity(HostActivity::class.java).setup()
        AppPrefs.getInstance().keyboard.preferredVoiceInput.setValue("")
    }
    @After fun tearDown() {
        AppPrefs.getInstance().keyboard.preferredVoiceInput.setValue("")
        AsrkbVoiceInputProvider.clearForTests()
        controller.pause().stop().destroy()
    }

    private fun installAsrkbService(packageName: String) {
        val applicationInfo = ApplicationInfo().apply {
            this.packageName = packageName
            enabled = true
            flags = ApplicationInfo.FLAG_INSTALLED
        }
        val serviceInfo = ServiceInfo().apply {
            this.packageName = packageName
            name = "com.brycewg.asrkb.api.ExternalSpeechService"
            this.applicationInfo = applicationInfo
            enabled = true
            exported = true
        }
        shadowOf(controller.get().packageManager).installPackage(PackageInfo().apply {
            this.packageName = packageName
            this.applicationInfo = applicationInfo
            services = arrayOf(serviceInfo)
        })
    }

    @Test fun pickerListsBothAsrkbEditionsWithAidlLabels() {
        val context = controller.get()
        installAsrkbService("com.brycewg.asrkb.pro")
        installAsrkbService("com.brycewg.asrkb")

        val choices = VoiceInputChoices.list(context)
        mapOf(
            AsrkbVoiceInputProvider.ID to "说点啥 Pro",
            AsrkbVoiceInputProvider.FREE_ID to "说点啥",
        ).forEach { (id, label) ->
            val choice = choices.single { it.id == id }
            assertEquals(context.getString(R.string.voice_engine_asrkb_aidl_label, label), choice.label)
            assertEquals(context.getString(R.string.voice_engine_asrkb_aidl_source), choice.source)
        }
    }

    @Test fun pickerChecksSelectionPersistsChoiceAndCancelKeepsIt() {
        val context = controller.get()
        installAsrkbService("com.brycewg.asrkb.pro")
        installAsrkbService("com.brycewg.asrkb")
        val preference = AppPrefs.getInstance().keyboard.preferredVoiceInput
        preference.setValue(AsrkbVoiceInputProvider.FREE_ID)
        val choices = VoiceInputChoices.list(context)
        val proIndex = choices.indexOfFirst { it.id == AsrkbVoiceInputProvider.ID }
        assertTrue(proIndex >= 0)

        val dialog = VoiceInputPickerDialog.build(context) {}.apply { show() }
        shadowOf(Looper.getMainLooper()).idle()
        assertEquals(
            choices.indexOfFirst { it.id == AsrkbVoiceInputProvider.FREE_ID },
            dialog.listView.checkedItemPosition,
        )
        dialog.listView.performItemClick(null, proIndex, proIndex.toLong())
        assertEquals(AsrkbVoiceInputProvider.ID, preference.getValue())

        val next = VoiceInputPickerDialog.build(context) {
            fail("Cancel must not select an engine")
        }.apply { show() }
        assertEquals(proIndex, next.listView.checkedItemPosition)
        next.getButton(AlertDialog.BUTTON_NEGATIVE).performClick()
        shadowOf(Looper.getMainLooper()).idle()
        assertEquals(AsrkbVoiceInputProvider.ID, preference.getValue())
    }

    @Test fun modelRemovalRequiresReleaseAndKeepsOtherFiles() = runBlocking {
        val noBackup = temporary.newFolder()
        val context = object : ContextWrapper(controller.get()) {
            override fun getNoBackupFilesDir() = noBackup
        }
        shadowOf(context.getSystemService(UserManager::class.java)).setUserUnlocked(true)
        val root = File(noBackup, "offline-voice")
        val version = "sherpa-onnx-x-asr-480ms-streaming-zipformer-transducer-zh-en-punct-int8-2026-06-05"
        val model = File(root, version).apply { mkdirs() }
        val tokens = File(model, OfflineVoiceModel.TOKENS).apply { writeText("sample") }
        val other = File(root, "other-version").apply { writeText("keep") }

        assertFalse(OfflineVoiceModel.remove(context) { false })
        assertTrue(tokens.isFile)
        assertTrue(OfflineVoiceModel.remove(context) {
            assertTrue(tokens.isFile)
            true
        })
        assertFalse(model.exists())
        assertEquals("keep", other.readText())
    }
}
