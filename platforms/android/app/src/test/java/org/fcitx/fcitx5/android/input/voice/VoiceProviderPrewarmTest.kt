/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.voice

import android.content.ComponentName
import android.content.Intent
import android.content.pm.ApplicationInfo
import android.content.pm.ResolveInfo
import android.content.pm.ServiceInfo
import android.os.Bundle
import android.os.UserManager
import androidx.lifecycle.lifecycleScope
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit
import kotlinx.coroutines.cancel
import org.fcitx.fcitx5.android.BuildConfig
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.common.ipc.IVoiceInputCallback
import org.fcitx.fcitx5.android.common.ipc.IVoiceInputProvider
import org.fcitx.fcitx5.android.common.ipc.VoiceInputIpc
import org.fcitx.fcitx5.android.data.prefs.AppPrefs
import org.fcitx.fcitx5.android.input.FcitxInputMethodService
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.android.controller.ServiceController
import org.robolectric.annotation.Config
import org.robolectric.util.ReflectionHelpers

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [28], application = FcitxApplication::class, shadows = [EditorApplicationShadow::class])
class VoiceProviderPrewarmTest {
    private class Provider : IVoiceInputProvider.Stub() {
        val availableCalled = CountDownLatch(1)
        override fun isAvailable(): Boolean {
            availableCalled.countDown()
            return true
        }
        override fun getPreferredConfig() = Bundle()
        override fun configure(params: Bundle?) {}
        override fun startSession(callback: IVoiceInputCallback?) {}
        override fun feedAudio(pcm: ByteArray?, offset: Int, len: Int, ptsMs: Long) {}
        override fun endStream() {}
        override fun cancelSession() {}
        override fun stopSession() {}
    }

    private lateinit var controller: ServiceController<FcitxInputMethodService>
    private lateinit var service: FcitxInputMethodService
    private val manager = VoiceInputProviderManager
    private val fields = listOf("keepAliveConnection", "keepAliveLastAttemptElapsed")
    private lateinit var saved: Map<String, Any?>
    private val component = ComponentName("com.example.voice", "com.example.voice.VoiceService")
    private val action = BuildConfig.APPLICATION_ID + VoiceInputIpc.SERVICE_ACTION_SUFFIX
    private var savedShowVoiceButton = false
    private var savedPreferredVoice = ""
    private var savedUserUnlocked = false

    @Before fun setUp() {
        saved = fields.associateWith { ReflectionHelpers.getField(manager, it) }
        ReflectionHelpers.setField(manager, "keepAliveConnection", null)
        controller = Robolectric.buildService(FcitxInputMethodService::class.java)
        service = controller.get()
        AppPrefs.getInstance().keyboard.let {
            savedShowVoiceButton = it.showVoiceInputButton.getValue()
            savedPreferredVoice = it.preferredVoiceInput.getValue()
        }
        savedUserUnlocked = service.getSystemService(UserManager::class.java).isUserUnlocked
        val applicationInfo = ApplicationInfo().apply {
            packageName = component.packageName
            enabled = true
            flags = ApplicationInfo.FLAG_INSTALLED
        }
        val serviceInfo = ServiceInfo().apply {
            packageName = component.packageName
            name = component.className
            this.applicationInfo = applicationInfo
            nonLocalizedLabel = "External voice"
            enabled = true
            exported = true
        }
        shadowOf(service.packageManager).addResolveInfoForIntent(
            Intent(action),
            ResolveInfo().apply { this.serviceInfo = serviceInfo },
        )
    }

    @After fun tearDown() {
        service.lifecycleScope.cancel()
        AppPrefs.getInstance().keyboard.let {
            it.showVoiceInputButton.setValue(savedShowVoiceButton)
            it.preferredVoiceInput.setValue(savedPreferredVoice)
        }
        shadowOf(service.getSystemService(UserManager::class.java)).setUserUnlocked(savedUserUnlocked)
        fields.forEach { name ->
            ReflectionHelpers.setField(manager, name, saved.getValue(name))
        }
    }

    @Test fun productionDefaultAllowsPrewarmDuringEarlyDeviceUptime() {
        val lastAttempt = ReflectionHelpers.getField<Long>(manager, "keepAliveLastAttemptElapsed")
        assertTrue(lastAttempt <= -10_000L)
    }

    @Test fun prewarmsOnlyExternalProviderAndThrottlesRepeatedKeyboardStarts() {
        val shadowApplication = shadowOf(service.application)
        val provider = Provider()
        shadowApplication.setComponentNameAndServiceForBindService(component, provider)
        shadowApplication.setBindServiceCallsOnServiceConnectedDirectly(true)

        manager.ensureProviderAvailable(service, OfflineVoiceInputBackend.ID)
        manager.ensureProviderAvailable(service, AsrkbVoiceInputProvider.ID)
        assertTrue(shadowApplication.boundServiceConnections.isEmpty())

        val id = VoiceInputProviderManager.ID_PREFIX + component.flattenToShortString()
        manager.ensureProviderAvailable(service, id)
        assertEquals(1, shadowApplication.boundServiceConnections.size)
        assertTrue(provider.availableCalled.await(2, TimeUnit.SECONDS))

        manager.ensureProviderAvailable(service, id)
        assertEquals(1, shadowApplication.boundServiceConnections.size)
    }

    @Test fun unexpectedDisconnectReleasesBindingForTimeoutAndNextPrewarm() {
        val shadowApplication = shadowOf(service.application)
        shadowApplication.setComponentNameAndServiceForBindService(component, Provider())
        shadowApplication.setBindServiceCallsOnServiceConnectedDirectly(true)
        val id = VoiceInputProviderManager.ID_PREFIX + component.flattenToShortString()

        manager.ensureProviderAvailable(service, id)
        val connection = shadowApplication.boundServiceConnections.single()
        connection.onServiceDisconnected(component)

        assertTrue(shadowApplication.boundServiceConnections.isEmpty())
        assertNull(ReflectionHelpers.getField(manager, "keepAliveConnection"))
    }

    @Test fun servicePrewarmRequiresUnlockAndVisibleToolbarEntry() {
        val shadowApplication = shadowOf(service.application)
        shadowApplication.setComponentNameAndServiceForBindService(component, Provider())
        shadowApplication.setBindServiceCallsOnServiceConnectedDirectly(true)
        val keyboard = AppPrefs.getInstance().keyboard
        keyboard.preferredVoiceInput.setValue(
            VoiceInputProviderManager.ID_PREFIX + component.flattenToShortString()
        )
        keyboard.showVoiceInputButton.setValue(false)
        val userManager = shadowOf(service.getSystemService(UserManager::class.java))

        userManager.setUserUnlocked(false)
        prewarmFromService()
        assertTrue(shadowApplication.boundServiceConnections.isEmpty())

        userManager.setUserUnlocked(true)
        prewarmFromService()
        assertTrue(shadowApplication.boundServiceConnections.isEmpty())

        keyboard.showVoiceInputButton.setValue(true)
        prewarmFromService()
        assertEquals(1, shadowApplication.boundServiceConnections.size)
    }

    private fun prewarmFromService() {
        ReflectionHelpers.callInstanceMethod<Unit>(service, "ensurePreferredVoiceInputProviderAvailable")
    }
}
