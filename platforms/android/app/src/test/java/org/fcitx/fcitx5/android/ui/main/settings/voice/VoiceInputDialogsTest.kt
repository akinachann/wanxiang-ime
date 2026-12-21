/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.ui.main.settings.voice

import android.content.Context
import android.content.ComponentName
import android.content.pm.ApplicationInfo
import android.content.pm.PackageInfo
import android.content.pm.ServiceInfo
import android.content.res.Configuration
import android.os.Bundle
import android.widget.TextView
import android.widget.CheckedTextView
import android.graphics.Color
import android.os.Looper
import androidx.appcompat.app.AlertDialog
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.data.prefs.AppPrefs
import org.fcitx.fcitx5.android.data.prefs.SettingsUiPreferences
import com.google.android.material.color.MaterialColors
import org.fcitx.fcitx5.android.common.ipc.IVoiceInputCallback
import org.fcitx.fcitx5.android.common.ipc.IVoiceInputProvider
import org.fcitx.fcitx5.android.input.dialog.VoiceInputPickerDialog
import org.fcitx.fcitx5.android.input.voice.AsrkbVoiceInputProvider
import org.fcitx.fcitx5.android.input.voice.VoiceInputChoices
import org.fcitx.fcitx5.android.input.voice.VoiceInputProviderRegistry
import org.fcitx.fcitx5.android.input.voice.js.JsVoiceHostPermissions
import org.fcitx.fcitx5.android.input.voice.js.JsVoiceProviders
import org.fcitx.fcitx5.android.ui.common.SettingsUiActivity
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.junit.After
import org.junit.Assert.*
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
class VoiceInputDialogsTest {
    private class HostActivity : SettingsUiActivity()
    private class Provider : IVoiceInputProvider.Stub() {
        override fun isAvailable() = true
        override fun getPreferredConfig() = Bundle()
        override fun configure(params: Bundle?) {}
        override fun startSession(callback: IVoiceInputCallback?) {}
        override fun feedAudio(pcm: ByteArray?, offset: Int, len: Int, ptsMs: Long) {}
        override fun endStream() {}
        override fun cancelSession() {}
        override fun stopSession() {}
    }
    private lateinit var controller: ActivityController<HostActivity>

    @Before fun setUp() {
        controller = Robolectric.buildActivity(HostActivity::class.java).setup()
        JsVoiceHostPermissions.revoke(JsVoiceProviders.QWEN_ASR_ID)
        AppPrefs.getInstance().keyboard.preferredVoiceInput.setValue(JsVoiceProviders.QWEN_ASR_ID)
    }
    @After fun tearDown() {
        JsVoiceHostPermissions.revoke(JsVoiceProviders.QWEN_ASR_ID)
        VoiceInputProviderRegistry.unregister(AsrkbVoiceInputProvider.ID)
        VoiceInputProviderRegistry.unregister(AsrkbVoiceInputProvider.FREE_ID)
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

    @Test fun pickerPreservesBuiltInAndRegisteredPluginLabels() {
        val context = controller.get()
        val builtInChoices = VoiceInputChoices.list(context)
        JsVoiceProviders.all().filter { it.hasVoice }.forEach { spec ->
            assertEquals(spec.label, builtInChoices.single { it.id == spec.id }.label)
        }

        val id = "plugin://builtin-funasr"
        val label = "FunASR 内置引擎（离线）"
        VoiceInputProviderRegistry.register(
            VoiceInputProviderRegistry.Entry(id, label, context.packageName, Provider())
        )
        try {
            val choice = VoiceInputChoices.list(context).single { it.id == id }
            assertEquals(label, choice.label)
            assertEquals(context.getString(R.string.voice_engine_plugin), choice.source)
        } finally {
            VoiceInputProviderRegistry.unregister(id)
        }
    }

    @Test fun permissionDialogShowsEveryHostAndCancelApproveRevokeHaveDistinctEffects() {
        val spec = JsVoiceProviders.specOf(JsVoiceProviders.QWEN_ASR_ID)!!
        var changes = 0
        fun build() = JsVoiceHostPermissionDialog.build(controller.get(), spec) { changes++ }.apply { show() }
        val cancelled = build()
        val text = cancelled.findViewById<TextView>(android.R.id.message)!!.text.toString()
        spec.hosts.forEach { assertTrue(text, text.contains(it)) }
        cancelled.getButton(AlertDialog.BUTTON_NEGATIVE).performClick()
        shadowOf(Looper.getMainLooper()).idle()
        assertFalse(JsVoiceHostPermissions.isApproved(spec.id, spec.hosts))
        assertEquals(0, changes)

        val approved = build()
        approved.getButton(AlertDialog.BUTTON_POSITIVE).performClick()
        shadowOf(Looper.getMainLooper()).idle()
        assertTrue(JsVoiceHostPermissions.isApproved(spec.id, spec.hosts))
        assertEquals(1, changes)
        val revoke = build()
        revoke.getButton(AlertDialog.BUTTON_POSITIVE).performClick()
        shadowOf(Looper.getMainLooper()).idle()
        assertFalse(JsVoiceHostPermissions.isApproved(spec.id, spec.hosts))
        assertEquals(2, changes)
    }

    @Test fun permissionDialogRetainsTheHostWindowWhenOverridingItsTheme() {
        val original = SettingsUiPreferences.read(controller.get())
        val spec = JsVoiceProviders.specOf(JsVoiceProviders.QWEN_ASR_ID)!!
        try {
            for (mode in listOf(SettingsUiPreferences.MODE_LIGHT, SettingsUiPreferences.MODE_DARK)) {
                SettingsUiPreferences.save(controller.get(), original.copy(mode = mode,
                    palette = SettingsUiPreferences.PALETTE_BERRY, followKeyboardTheme = false))
                // Settings mode changes recreate the Activity so AppCompat applies that mode too.
                controller.recreate()
                val activity = controller.get()
                val host = androidx.appcompat.view.ContextThemeWrapper(activity, 0)
                val dialog = JsVoiceHostPermissionDialog.build(host, spec) {}
                // Robolectric's show() does not reject missing Activity tokens as a device does.
                // Losing the host's WindowManager here causes BadTokenException on real devices.
                assertSame(activity.getSystemService(Context.WINDOW_SERVICE),
                    dialog.context.getSystemService(Context.WINDOW_SERVICE))
                assertEquals(if (mode == SettingsUiPreferences.MODE_DARK) Configuration.UI_MODE_NIGHT_YES
                    else Configuration.UI_MODE_NIGHT_NO,
                    dialog.context.resources.configuration.uiMode and Configuration.UI_MODE_NIGHT_MASK)
                dialog.show()
                dialog.dismiss()
            }
        } finally { SettingsUiPreferences.save(controller.get(), original) }
    }

    @Test fun pickerChecksCurrentEnginePersistsSelectionAndCancelKeepsIt() {
        val context = controller.get()
        val choices = VoiceInputChoices.list(context)
        val targetIndex = choices.indexOfFirst { it.id == JsVoiceProviders.TENCENT_ASR_ID }
        assertTrue(targetIndex >= 0)
        var selected: String? = null
        val dialog = VoiceInputPickerDialog.build(context) { selected = it }.apply { show() }
        shadowOf(Looper.getMainLooper()).idle()
        assertEquals(0, dialog.listView.firstVisiblePosition)
        assertEquals(choices.indexOfFirst { it.id == JsVoiceProviders.QWEN_ASR_ID }, dialog.listView.checkedItemPosition)
        dialog.listView.performItemClick(null, targetIndex, targetIndex.toLong())
        assertEquals(JsVoiceProviders.TENCENT_ASR_ID, selected)
        assertEquals(JsVoiceProviders.TENCENT_ASR_ID, AppPrefs.getInstance().keyboard.preferredVoiceInput.getValue())

        val next = VoiceInputPickerDialog.build(context) { fail("Cancel must not select an engine") }.apply { show() }
        assertEquals(targetIndex, next.listView.checkedItemPosition)
        next.getButton(AlertDialog.BUTTON_NEGATIVE).performClick()
        shadowOf(Looper.getMainLooper()).idle()
        assertEquals(JsVoiceProviders.TENCENT_ASR_ID, AppPrefs.getInstance().keyboard.preferredVoiceInput.getValue())
    }

    @Test fun pickerCheckmarkFollowsSharedChoiceColorsInLightAndDarkMode() {
        val context = controller.get()
        val original = SettingsUiPreferences.read(context)
        try {
            for (mode in listOf(SettingsUiPreferences.MODE_LIGHT, SettingsUiPreferences.MODE_DARK)) {
                SettingsUiPreferences.save(context, original.copy(mode = mode,
                    palette = SettingsUiPreferences.PALETTE_BERRY, followKeyboardTheme = false))
                val dialog = VoiceInputPickerDialog.build(context) {}.apply { show() }
                try {
                    val row = dialog.listView.adapter.getView(0, null, dialog.listView) as CheckedTextView
                    val tint = requireNotNull(row.checkMarkTintList)
                    val unchecked = tint.getColorForState(intArrayOf(android.R.attr.state_enabled), Color.MAGENTA)
                    val checked = tint.getColorForState(intArrayOf(android.R.attr.state_enabled,
                        android.R.attr.state_checked), Color.MAGENTA)
                    assertEquals(mode, Color.TRANSPARENT, unchecked)
                    assertEquals(mode, MaterialColors.getColor(row, com.google.android.material.R.attr.colorOnSecondaryContainer), checked)
                    assertNotEquals(mode, Color.MAGENTA, unchecked)
                    assertNotEquals(mode, unchecked, checked)
                    // Recycled rows must keep the stateful tint, rather than one flat checked color.
                    val recycled = dialog.listView.adapter.getView(1, row, dialog.listView) as CheckedTextView
                    assertTrue(recycled.checkMarkTintList!!.isStateful)
                } finally { dialog.dismiss() }
            }
        } finally { SettingsUiPreferences.save(context, original) }
    }
}
