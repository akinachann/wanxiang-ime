/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.voice

import android.app.Application
import android.content.ComponentName
import android.content.Context
import android.content.ContextWrapper
import android.content.Intent
import android.content.ServiceConnection
import android.content.pm.ApplicationInfo
import android.content.pm.PackageInfo
import android.content.pm.ServiceInfo
import android.os.Binder
import android.os.IBinder
import android.os.Looper
import android.os.Parcel
import org.fcitx.fcitx5.android.common.ipc.IVoiceInputCallback
import org.junit.After
import org.junit.Assert.*
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import org.robolectric.annotation.LooperMode
import java.util.concurrent.Executor
import java.util.concurrent.LinkedBlockingQueue
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicReference

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [28], application = Application::class)
@LooperMode(LooperMode.Mode.PAUSED)
class AsrkbVoiceInputProviderTest {
    private val component = ComponentName("com.brycewg.asrkb.pro", "com.brycewg.asrkb.api.ExternalSpeechService")
    private val freeComponent = ComponentName("com.brycewg.asrkb", "com.brycewg.asrkb.api.ExternalSpeechService")
    private class Worker : Executor {
        private val tasks = LinkedBlockingQueue<Runnable>()
        override fun execute(command: Runnable) { tasks.add(command) }
        fun awaitTaskCount(count: Int): Boolean {
            val deadline = System.currentTimeMillis() + 5_000
            while (tasks.size < count && System.currentTimeMillis() < deadline) {
                Thread.sleep(10)
            }
            return tasks.size >= count
        }
        fun isEmpty(): Boolean = tasks.isEmpty()
        fun runNext() {
            val task = tasks.poll(5, TimeUnit.SECONDS) ?: throw AssertionError("Binder task was not queued")
            val failure = AtomicReference<Throwable?>()
            Thread {
                try { task.run() } catch (error: Throwable) { failure.set(error) }
            }.apply { start(); join(5_000); assertFalse("Binder worker stuck", isAlive) }
            failure.get()?.let { throw AssertionError(it) }
        }
    }
    private class BindContext : ContextWrapper(RuntimeEnvironment.getApplication()) {
        val connections = mutableListOf<ServiceConnection>()
        var unbinds = 0
        var accepts = true
        override fun bindService(intent: Intent, connection: ServiceConnection, flags: Int): Boolean {
            connections.add(connection)
            return accepts
        }
        override fun unbindService(connection: ServiceConnection) { unbinds++ }
    }
    private class Results : IVoiceInputCallback.Stub() {
        val events = mutableListOf<String>()
        override fun onReady() { events.add("ready") }
        override fun onVolumeLevel(rms: Int) { events.add("volume:$rms") }
        override fun onPartialResult(text: String?) { events.add("partial:$text") }
        override fun onSegmentFinal(text: String?) { events.add("final:$text") }
        override fun onSessionEnded() { events.add("ended") }
        override fun onError(code: Int, message: String?) { events.add("error:$message") }
    }
    private class Remote : Binder() {
        val calls = mutableListOf<String>()
        val callbacks = mutableListOf<IBinder>()
        var onStart: ((IBinder, Int) -> Unit)? = null
        var onPcm: (() -> Unit)? = null
        var nextId = 1
        var returnCode: Int? = null
        override fun onTransact(code: Int, data: Parcel, reply: Parcel?, flags: Int): Boolean {
            data.enforceInterface("com.brycewg.asrkb.aidl.IExternalSpeechService")
            when (code - FIRST_CALL_TRANSACTION) {
                6 -> {
                    assertEquals(0, data.readInt())
                    val callback = data.readStrongBinder()!!
                    callbacks.add(callback)
                    val id = nextId++
                    calls.add("start:$id")
                    onStart?.invoke(callback, id)
                    reply!!.writeNoException()
                    reply.writeInt(returnCode ?: id)
                }
                2 -> { calls.add("cancel:${data.readInt()}"); reply!!.writeNoException() }
                7 -> {
                    val id = data.readInt()
                    val pcm = data.createByteArray()!!
                    assertEquals(16_000, data.readInt())
                    assertEquals(1, data.readInt())
                    calls.add("pcm:$id:${pcm.joinToString()}")
                    onPcm?.invoke()
                    reply!!.writeNoException()
                }
                8 -> { calls.add("finish:${data.readInt()}"); reply!!.writeNoException() }
                else -> return false
            }
            return true
        }
    }
    private lateinit var context: BindContext
    private lateinit var worker: Worker
    private lateinit var provider: AsrkbVoiceInputProvider.Provider
    private lateinit var remote: Remote
    private lateinit var results: Results
    @Before fun setup() {
        VoiceInputProviderRegistry.clear()
        context = BindContext(); worker = Worker(); remote = Remote(); results = Results()
        provider = AsrkbVoiceInputProvider.Provider(context, component, worker)
    }
    @After fun tearDown() {
        VoiceInputProviderRegistry.clear()
    }

    private fun installService(component: ComponentName) {
        val applicationInfo = ApplicationInfo().apply {
            packageName = component.packageName
            enabled = true
            flags = ApplicationInfo.FLAG_INSTALLED
        }
        val serviceInfo = ServiceInfo().apply {
            packageName = component.packageName
            name = component.className
            this.applicationInfo = applicationInfo
            enabled = true
            exported = true
        }
        shadowOf(context.packageManager).installPackage(PackageInfo().apply {
            packageName = component.packageName
            this.applicationInfo = applicationInfo
            services = arrayOf(serviceInfo)
        })
    }

    @Test fun installRegistersBothEditionsAndCleansUpRemovedPackages() {
        installService(component)
        installService(freeComponent)
        AsrkbVoiceInputProvider.install(context)

        val pro = VoiceInputProviderRegistry.get(AsrkbVoiceInputProvider.ID)
        val free = VoiceInputProviderRegistry.get(AsrkbVoiceInputProvider.FREE_ID)
        assertEquals("说点啥 Pro", pro?.label)
        assertEquals(component.packageName, pro?.packageName)
        assertEquals("说点啥", free?.label)
        assertEquals(freeComponent.packageName, free?.packageName)

        AsrkbVoiceInputProvider.install(context)
        assertSame(pro?.provider, VoiceInputProviderRegistry.get(AsrkbVoiceInputProvider.ID)?.provider)
        assertSame(free?.provider, VoiceInputProviderRegistry.get(AsrkbVoiceInputProvider.FREE_ID)?.provider)

        shadowOf(context.packageManager).removePackage(component.packageName)
        AsrkbVoiceInputProvider.install(context)
        assertNull(VoiceInputProviderRegistry.get(AsrkbVoiceInputProvider.ID))
        assertNotNull(VoiceInputProviderRegistry.get(AsrkbVoiceInputProvider.FREE_ID))

        shadowOf(context.packageManager).removePackage(freeComponent.packageName)
        AsrkbVoiceInputProvider.install(context)
        assertNull(VoiceInputProviderRegistry.get(AsrkbVoiceInputProvider.ID))
        assertNull(VoiceInputProviderRegistry.get(AsrkbVoiceInputProvider.FREE_ID))
    }

    @Test fun legacySayWhatKeyboardSelectionMigratesToPcmProvider() {
        assertEquals(
            AsrkbVoiceInputProvider.ID,
            AsrkbVoiceInputProvider.migrateLegacySelection(
                ComponentName("com.brycewg.asrkb.pro", "com.brycewg.asrkb.ime.AsrKeyboardService")
                    .flattenToString(),
            ),
        )
        assertEquals(
            AsrkbVoiceInputProvider.FREE_ID,
            AsrkbVoiceInputProvider.migrateLegacySelection(
                ComponentName("com.brycewg.asrkb", "com.brycewg.asrkb.ime.AsrKeyboardService")
                    .flattenToString(),
            ),
        )
        assertEquals(
            AsrkbVoiceInputProvider.FREE_ID,
            AsrkbVoiceInputProvider.migrateLegacySelection("com.brycewg.asrkb/.ime.AsrKeyboardService"),
        )
        assertEquals(
            AsrkbVoiceInputProvider.ID,
            AsrkbVoiceInputProvider.migrateLegacySelection("com.brycewg.asrkb.pro/.ime.AsrKeyboardService"),
        )
    }

    @Test fun legacyBuiltInIdMovesToFreeEditionOnlyWhenProIsUnavailable() {
        val freeOnly = setOf(freeComponent.packageName)
        val both = setOf(component.packageName, freeComponent.packageName)
        assertEquals(
            AsrkbVoiceInputProvider.FREE_ID,
            AsrkbVoiceInputProvider.migrateLegacySelection(AsrkbVoiceInputProvider.ID, freeOnly),
        )
        assertEquals(
            AsrkbVoiceInputProvider.ID,
            AsrkbVoiceInputProvider.migrateLegacySelection(AsrkbVoiceInputProvider.ID, both),
        )
        assertEquals(
            AsrkbVoiceInputProvider.ID,
            AsrkbVoiceInputProvider.migrateLegacySelection(AsrkbVoiceInputProvider.ID, setOf(component.packageName)),
        )
        assertEquals(
            AsrkbVoiceInputProvider.ID,
            AsrkbVoiceInputProvider.migrateLegacySelection(AsrkbVoiceInputProvider.ID, emptySet()),
        )
    }

    @Test fun legacyImeMigrationDoesNotUseBuiltInAvailabilityFallback() {
        val freeOnly = setOf(freeComponent.packageName)
        val legacyPro = ComponentName(
            "com.brycewg.asrkb.pro",
            "com.brycewg.asrkb.ime.AsrKeyboardService",
        ).flattenToString()
        val legacyFree = ComponentName(
            "com.brycewg.asrkb",
            "com.brycewg.asrkb.ime.AsrKeyboardService",
        ).flattenToString()
        assertEquals(
            AsrkbVoiceInputProvider.ID,
            AsrkbVoiceInputProvider.migrateLegacySelection(legacyPro, freeOnly),
        )
        assertEquals(
            AsrkbVoiceInputProvider.ID,
            AsrkbVoiceInputProvider.migrateLegacySelection(
                "com.brycewg.asrkb.pro/.ime.AsrKeyboardService",
                freeOnly,
            ),
        )
        assertEquals(
            AsrkbVoiceInputProvider.FREE_ID,
            AsrkbVoiceInputProvider.migrateLegacySelection(legacyFree, setOf(component.packageName)),
        )
    }

    @Test fun legacyMigrationLeavesOtherVoiceSelectionsAlone() {
        assertEquals(
            "plugin:com.example.voice/.VoiceService",
            AsrkbVoiceInputProvider.migrateLegacySelection("plugin:com.example.voice/.VoiceService"),
        )
    }
    @Test fun legacyRecognitionNormalizesShortAndFullComponentNames() {
        assertTrue(AsrkbVoiceInputProvider.isLegacyIme("com.brycewg.asrkb/.ime.AsrKeyboardService"))
        assertTrue(AsrkbVoiceInputProvider.isLegacyIme(
            "com.brycewg.asrkb/com.brycewg.asrkb.ime.AsrKeyboardService"
        ))
        assertFalse(AsrkbVoiceInputProvider.isLegacyIme("com.brycewg.asrkb/.api.AsrRecognitionService"))
        assertFalse(AsrkbVoiceInputProvider.isLegacyIme("com.example.voice/.ime.AsrKeyboardService"))
        assertFalse(AsrkbVoiceInputProvider.isLegacyIme("builtin:asrkb-speech"))
    }
    private fun idle() = shadowOf(Looper.getMainLooper()).idle()
    private fun connect(results: Results = this.results) {
        provider.startSession(results)
        idle()
        context.connections.last().onServiceConnected(component, remote)
        idle()
    }
    private fun ready() { connect(); worker.runNext(); idle() }
    private fun callback(binder: IBinder, offset: Int, id: Int = 1, write: (Parcel) -> Unit) {
        val data = Parcel.obtain(); val reply = Parcel.obtain()
        try {
            data.writeInterfaceToken("com.brycewg.asrkb.aidl.ISpeechCallback")
            data.writeInt(id); write(data)
            assertTrue(binder.transact(IBinder.FIRST_CALL_TRANSACTION + offset, data, reply, 0))
            reply.readException()
        } finally { reply.recycle(); data.recycle() }
    }
    private fun state(binder: IBinder, value: Int, id: Int = 1) = callback(binder, 0, id) {
        it.writeInt(value); it.writeString("state")
    }
    @Test fun synchronousEarlyCallbacksAreAcknowledgedAndOrdered() {
        remote.onStart = { binder, id ->
            callback(binder, 1, id) { it.writeString("draft") }
            callback(binder, 2, id) { it.writeString("final") }
            state(binder, 0, id)
        }
        ready()
        assertEquals(listOf("ready", "partial:draft", "final:final", "ended"), results.events)
        assertEquals(1, context.unbinds)
    }
    @Test fun translationErrorThenIdleReportsErrorInsteadOfSuccessfulEnd() {
        ready()
        val binder = remote.callbacks.single()
        callback(binder, 1) { it.writeString("untranslated") }
        callback(binder, 3) { it.writeInt(500); it.writeString("translation_failed") }
        state(binder, 0); idle()
        assertEquals(
            listOf("ready", "partial:untranslated", "error:The speech service reported an error (code 500)."),
            results.events,
        )
        assertEquals(1, context.unbinds)
    }
    @Test fun recoverableErrorClearsOnlyOnFinalResult() {
        ready()
        val binder = remote.callbacks.single()
        callback(binder, 3) { it.writeInt(500); it.writeString("retry") }
        callback(binder, 2) { it.writeString("recovered") }
        state(binder, 0); idle()
        assertEquals(listOf("ready", "final:recovered", "ended"), results.events)
    }
    @Test fun finishBeforeRemoteReadyIsSentOnceAndPreventsFurtherAudio() {
        connect()
        provider.endStream(); provider.endStream(); idle()
        worker.runNext(); idle()
        worker.runNext(); idle()
        provider.feedAudio(byteArrayOf(1, 2), 0, 2, 0)
        assertEquals(listOf("start:1", "finish:1"), remote.calls)
        assertTrue(worker.isEmpty())
    }
    @Test fun lateStartAfterCancellationIsCancelledAndCannotDeliverText() {
        connect()
        provider.cancelSession(); idle()
        worker.runNext(); idle()
        callback(remote.callbacks.single(), 2) { it.writeString("stale") }; idle()
        assertTrue(results.events.isEmpty())
        assertEquals(listOf("start:1", "cancel:1"), remote.calls)
    }
    @Test fun oldCallbacksCannotReachNewSessionAndCancelPrecedesStart() {
        ready()
        val oldBinder = remote.callbacks.single()
        provider.stopSession(); idle()
        val second = Results()
        connect(second)
        worker.runNext(); worker.runNext(); idle()
        callback(oldBinder, 2) { it.writeString("old editor") }; idle()
        assertEquals(listOf("start:1", "cancel:1", "start:2"), remote.calls)
        assertEquals(listOf("ready"), second.events)
        assertEquals(listOf("ready"), results.events)
    }
    @Test fun failedBindReportsOneErrorWithoutUnbinding() {
        context.accepts = false
        provider.startSession(results); idle()
        assertEquals(0, context.unbinds)
        assertEquals(1, results.events.count { it.startsWith("error:") })
        assertTrue(worker.isEmpty())
    }
    @Test fun failedStartAndDisconnectAreTerminalOnce() {
        remote.returnCode = -1
        ready()
        context.connections.single().onServiceDisconnected(component); idle()
        assertEquals(1, results.events.count { it.startsWith("error:") })
        assertFalse(results.events.contains("ready"))
        assertEquals(1, context.unbinds)
    }
    @Test fun audioSliceAndFinishAreSerializedWithExpectedPcmFormat() {
        ready()
        val feedFailure = AtomicReference<Throwable?>()
        val feed = Thread {
            try { provider.feedAudio(byteArrayOf(9, 1, 2, 9), 1, 2, 0) }
            catch (error: Throwable) { feedFailure.set(error) }
        }
        feed.start()
        assertTrue("PCM call was not queued", worker.awaitTaskCount(1))
        provider.feedAudio(byteArrayOf(1), Int.MAX_VALUE, 2, 0)
        provider.endStream(); idle(); worker.runNext(); idle()
        feed.join(5_000)
        assertFalse("feedAudio did not return", feed.isAlive)
        feedFailure.get()?.let { throw AssertionError(it) }
        worker.runNext()
        assertEquals(listOf("start:1", "pcm:1:1, 2", "finish:1"), remote.calls)
    }
}
