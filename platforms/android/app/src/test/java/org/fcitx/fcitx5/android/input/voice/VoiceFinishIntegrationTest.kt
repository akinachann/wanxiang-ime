package org.fcitx.fcitx5.android.input.voice

import android.os.Bundle
import android.os.Looper
import android.text.Selection
import android.view.View
import android.view.inputmethod.BaseInputConnection
import androidx.lifecycle.lifecycleScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.cancel
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.common.ipc.IVoiceInputCallback
import org.fcitx.fcitx5.android.common.ipc.IVoiceInputProvider
import org.fcitx.fcitx5.android.input.EditorSessionTracker
import org.fcitx.fcitx5.android.input.FcitxInputMethodService
import org.fcitx.fcitx5.android.input.StatisticsInputConnectionShadow
import org.fcitx.fcitx5.android.input.cursor.CursorTracker
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.junit.Assert.*
import org.junit.Before
import org.junit.After
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import org.robolectric.util.ReflectionHelpers
import java.util.concurrent.TimeUnit

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [Config.OLDEST_SDK], application = FcitxApplication::class, shadows = [EditorApplicationShadow::class, StatisticsInputConnectionShadow::class])
class VoiceFinishIntegrationTest {
    private class Provider : IVoiceInputProvider.Stub() {
        var ends = 0
        override fun isAvailable() = true
        override fun getPreferredConfig() = Bundle()
        override fun configure(params: Bundle?) {}
        override fun startSession(callback: IVoiceInputCallback?) {}
        override fun feedAudio(pcm: ByteArray?, offset: Int, len: Int, ptsMs: Long) {}
        override fun endStream() { ends++ }
        override fun cancelSession() {}
        override fun stopSession() {}
    }
    private val callback = object : VoiceInputEvents {
        override fun onReady() {}
        override fun onVolumeLevel(rms: Int) {}
        override fun onPartialResult(text: String?) {}
        override fun onSegmentFinal(text: String?) {}
        override fun onSessionEnded() {}
        override fun onError(code: Int, message: String?) {}
    }
    private lateinit var service: FcitxInputMethodService
    private val manager = VoiceInputProviderManager
    private val fields = listOf("activeProvider", "activeCallback", "activeEditorSession", "sessionGeneration",
        "sessionActive", "voiceSessionTerminalized", "finishing", "floatingFallbackActive",
        "activeAudioFeedQueue", "activeAudioFeedJob", "activeCapture", "finishWatchdogJob",
        "sessionReady", "voiceHoldPress", "startedFromToolbar", "offlineHoldTailJob")
    private lateinit var saved: Map<String, Any?>
    private val feed = Job()
    private val queue = VoicePcmQueue(offline = true)
    private val packets = queue.startFeed()
    private val original = Provider()

    @Before fun setUp() {
        service = Robolectric.buildService(FcitxInputMethodService::class.java).get()
        service.editorSession.start(EditorSessionTracker.Editor("app", 1, 1, 0), false)
        saved = fields.associateWith { ReflectionHelpers.getField<Any?>(manager, it) }
        val state = mapOf("activeProvider" to AidlVoiceInputBackend(original), "activeCallback" to callback,
            "activeEditorSession" to service.editorSession.capture(), "sessionGeneration" to 10,
            "sessionActive" to true, "voiceSessionTerminalized" to false, "finishing" to false,
            "floatingFallbackActive" to false, "activeAudioFeedQueue" to queue,
            "activeAudioFeedJob" to feed, "activeCapture" to null, "finishWatchdogJob" to null,
            "voiceHoldPress" to null, "startedFromToolbar" to false, "offlineHoldTailJob" to null)
        state.forEach { (name, value) -> ReflectionHelpers.setField(manager, name, value) }
    }

    @After fun tearDown() {
        StatisticsInputConnectionShadow.connection = null
        ReflectionHelpers.getField<Job?>(manager, "finishWatchdogJob")?.cancel()
        ReflectionHelpers.getField<Job?>(manager, "offlineHoldTailJob")?.cancel()
        service.lifecycleScope.cancel()
        feed.cancel(); queue.discard()
        saved.forEach { (name, value) -> ReflectionHelpers.setField(manager, name, value) }
    }

    private fun beginFinish() {
        manager.finish(service)
        shadowOf(Looper.getMainLooper()).idle()
        assertTrue(packets.tryReceive().isClosed)
        assertEquals(0, original.ends)
    }

    private fun previewVoice(): BaseInputConnection {
        val ic = BaseInputConnection(View(RuntimeEnvironment.getApplication()), true)
        StatisticsInputConnectionShadow.connection = ic
        ReflectionHelpers.setField(manager, "startedFromToolbar", true)
        ReflectionHelpers.getField<CursorTracker>(service, "selection").resetTo(1)
        val text = checkNotNull(ic.editable)
        text.append("左右")
        Selection.setSelection(text, 1)
        service.setVoiceComposingText("你好")
        service.onUpdateSelection(1, 1, 3, 3, 1, 3)
        assertTrue(manager.canFinishToolbarVoice)
        assertEquals("左你好右", text.toString())
        return ic
    }

    @Test fun movingOutsideVoicePreviewKeepsItOnceAndRejectsLateResults() {
        val ic = previewVoice()
        val pending = mutableListOf<() -> Unit>()
        val late = SessionBoundVoiceCallback({ pending.add(it) }, manager::isActive,
            object : VoiceInputEvents by callback {
                override fun onPartialResult(text: String?) = service.setVoiceComposingText(text.orEmpty())
                override fun onSegmentFinal(text: String?) { service.commitText(text.orEmpty()) }
            })
        late.onPartialResult("你好世界")
        late.onSegmentFinal("你好世界")
        ic.setSelection(0, 0)
        service.onUpdateSelection(3, 3, 0, 0, 1, 3)
        assertFalse(manager.isActive())
        pending.forEach { it() }
        assertEquals("左你好右", ic.editable.toString())
        assertEquals(0, Selection.getSelectionStart(ic.editable))
        assertEquals(-1, BaseInputConnection.getComposingSpanStart(checkNotNull(ic.editable)))
    }

    @Test fun selectingInsidePreviewDuringFinishPreservesTheSelection() {
        val ic = previewVoice()
        manager.finishToolbarVoiceInput(service)
        ic.setSelection(1, 2)
        service.onUpdateSelection(3, 3, 1, 2, 1, 3)
        assertFalse(manager.isActive())
        assertEquals("左你好右", ic.editable.toString())
        assertEquals(1, Selection.getSelectionStart(ic.editable))
        assertEquals(2, Selection.getSelectionEnd(ic.editable))
    }

    @Test fun predictedVoiceUpdatesRemainEditableUntilTheFinal() {
        val ic = previewVoice()
        service.setVoiceComposingText("你好世界")
        service.onUpdateSelection(3, 3, 5, 5, 1, 5)
        assertTrue(manager.canFinishToolbarVoice)
        service.commitText("你好世界！")
        assertEquals("左你好世界！右", ic.editable.toString())
    }

    @Test fun actualDrainCompletionDoesNotEndTheNewProvider() {
        beginFinish()
        val replacement = Provider()
        ReflectionHelpers.setField(manager, "activeProvider", AidlVoiceInputBackend(replacement))
        ReflectionHelpers.setField(manager, "sessionGeneration", 11)
        feed.complete()
        shadowOf(Looper.getMainLooper()).idle()
        assertEquals(0, replacement.ends)
        assertEquals(0, original.ends)
        assertNull(ReflectionHelpers.getField<Job?>(manager, "finishWatchdogJob"))
    }

    @Test fun editorChangeDuringDrainPreventsEndStreamAndWatchdog() {
        beginFinish()
        service.editorSession.start(EditorSessionTracker.Editor("app", 2, 1, 0), false)
        feed.complete()
        shadowOf(Looper.getMainLooper()).idle()
        assertEquals(0, original.ends)
        assertNull(ReflectionHelpers.getField<Job?>(manager, "finishWatchdogJob"))
    }

    @Test fun unchangedSessionFinishesAfterItsAudioDrains() {
        beginFinish()
        feed.complete()
        shadowOf(Looper.getMainLooper()).idle()
        assertEquals(1, original.ends)
        assertNotNull(ReflectionHelpers.getField<Job?>(manager, "finishWatchdogJob"))
    }

    @Test fun pluginProvidersUseTheStandardFinishWatchdog() {
        assertEquals(3_000L, manager.finishWatchdogBudget(AidlVoiceInputBackend(original), "plugin:example.VoiceService"))
    }

    @Test fun offlineBacklogCanDrainPastTheOldThreeSecondDeadline() {
        ReflectionHelpers.setField(manager, "activeProvider", OfflineVoiceInputBackend)
        ReflectionHelpers.setField(manager, "sessionReady", true)
        val packet = ByteArray(3200)
        repeat(50) { assertTrue(queue.offer(packet, 0, packet.size, it * 100L)) }
        manager.finish(service)
        val looper = shadowOf(Looper.getMainLooper())
        looper.idleFor(4, TimeUnit.SECONDS)
        assertNull(ReflectionHelpers.getField<Job?>(manager, "finishWatchdogJob"))
        feed.complete()
        looper.idle()
        assertNotNull(ReflectionHelpers.getField<Job?>(manager, "finishWatchdogJob"))
    }

    @Test fun repeatedFinishOnlyEndsTheStreamOnce() {
        beginFinish()
        manager.finish(service)
        feed.complete()
        shadowOf(Looper.getMainLooper()).idle()
        assertEquals(1, original.ends)
    }

    @Test fun stoppingFromTheToolbarDrainsTheRecordingOnlyOnce() {
        ReflectionHelpers.setField(manager, "startedFromToolbar", true)
        manager.cancelVoiceHold(service)
        assertTrue(manager.canFinishToolbarVoice)
        manager.finishToolbarVoiceInput(service)
        manager.finishToolbarVoiceInput(service)
        shadowOf(Looper.getMainLooper()).idle()
        assertFalse(manager.canFinishToolbarVoice)
        assertEquals(R.string.voice_status_recognizing, manager.toolbarVoiceStatusRes)
        assertTrue(packets.tryReceive().isClosed)
        assertEquals(0, original.ends)
        feed.complete()
        shadowOf(Looper.getMainLooper()).idle()
        assertEquals(1, original.ends)
        manager.stop(service)
        assertNull(manager.toolbarVoiceStatusRes)
    }

    @Test fun onlyThePressThatStartedRecordingCanFinishWhileTheModelLoads() {
        val press = Any()
        val capture = attachRunningCapture()
        ReflectionHelpers.setField(manager, "voiceHoldPress", press)
        ReflectionHelpers.setField(manager, "activeProvider", OfflineVoiceInputBackend)
        ReflectionHelpers.setField(manager, "sessionReady", false)
        assertTrue(queue.offer(byteArrayOf(42), 0, 1, 100L))
        manager.finishToolbarVoiceInput(service)
        manager.endVoiceHold(service, Any(), cancelled = false)
        assertFalse(ReflectionHelpers.getField<Boolean>(manager, "finishing"))
        manager.endVoiceHold(service, press, cancelled = false)
        val looper = shadowOf(Looper.getMainLooper())
        looper.idle()
        assertTrue(ReflectionHelpers.getField<Boolean>(capture, "running"))
        assertFalse(ReflectionHelpers.getField<Boolean>(manager, "finishing"))

        looper.idleFor(260, TimeUnit.MILLISECONDS)
        assertFalse(ReflectionHelpers.getField<Boolean>(capture, "running"))
        assertTrue(ReflectionHelpers.getField<Boolean>(manager, "finishing"))
        assertNull(ReflectionHelpers.getField<Any?>(manager, "voiceHoldPress"))
        assertEquals(100L, packets.tryReceive().getOrThrow().ptsMs)
        assertTrue(packets.tryReceive().isClosed)
        assertNull(ReflectionHelpers.getField<Job?>(manager, "finishWatchdogJob"))
    }

    @Test fun cancellingTheOwningPressDiscardsTheStream() {
        val press = Any()
        ReflectionHelpers.setField(manager, "voiceHoldPress", press)
        manager.endVoiceHold(service, press, cancelled = true)
        shadowOf(Looper.getMainLooper()).idle()
        assertFalse(manager.isActive())
        assertTrue(packets.tryReceive().isClosed)
        assertEquals(0, original.ends)
        assertNull(ReflectionHelpers.getField<Any?>(manager, "voiceHoldPress"))
    }

    private fun attachRunningCapture(): VoiceInputAudioCapture {
        val capture = VoiceInputAudioCapture(service, onPcm = { _, _, _, _ -> }, onError = { fail(it) })
        ReflectionHelpers.setField(capture, "running", true)
        ReflectionHelpers.setField(manager, "activeCapture", capture)
        return capture
    }

    @Test fun offlineHoldKeepsRecordingUntilItsReleaseTailExpires() {
        val press = Any()
        val capture = attachRunningCapture()
        ReflectionHelpers.setField(manager, "voiceHoldPress", press)
        ReflectionHelpers.setField(manager, "activeProvider", OfflineVoiceInputBackend)
        ReflectionHelpers.setField(manager, "sessionReady", true)

        manager.endVoiceHold(service, press, cancelled = false)
        val looper = shadowOf(Looper.getMainLooper())
        looper.idleFor(259, TimeUnit.MILLISECONDS)
        assertTrue(ReflectionHelpers.getField<Boolean>(capture, "running"))
        assertFalse(packets.tryReceive().isClosed)

        looper.idleFor(1, TimeUnit.MILLISECONDS)
        assertFalse(ReflectionHelpers.getField<Boolean>(capture, "running"))
        assertTrue(packets.tryReceive().isClosed)
        assertNull(ReflectionHelpers.getField<Job?>(manager, "offlineHoldTailJob"))
    }

    @Test fun replacingTheInputViewCancelsAnOfflineReleaseTail() {
        val press = Any()
        val capture = attachRunningCapture()
        ReflectionHelpers.setField(manager, "voiceHoldPress", press)
        ReflectionHelpers.setField(manager, "activeProvider", OfflineVoiceInputBackend)
        ReflectionHelpers.setField(manager, "sessionReady", true)

        manager.endVoiceHold(service, press, cancelled = false)
        val looper = shadowOf(Looper.getMainLooper())
        looper.idle()
        assertTrue(ReflectionHelpers.getField<Boolean>(capture, "running"))
        val tail = ReflectionHelpers.getField<Job>(manager, "offlineHoldTailJob")
        manager.cancelVoiceHold(service)

        assertFalse(ReflectionHelpers.getField<Boolean>(capture, "running"))
        assertTrue(tail.isCancelled)
        looper.idleFor(260, TimeUnit.MILLISECONDS)
        assertFalse(manager.isActive())
        assertFalse(ReflectionHelpers.getField<Boolean>(manager, "finishing"))
    }

    @Test fun showingTheSameEditorTwiceDoesNotRestartPendingWarmup() {
        service.prepareVoiceInput()
        val first = ReflectionHelpers.getField<Job>(service, "voiceWarmup")
        service.prepareVoiceInput()
        assertSame(first, ReflectionHelpers.getField<Job>(service, "voiceWarmup"))
        assertTrue(first.isActive)
    }

    @Test fun hidingKeyboardCancelsPendingWarmupAndStopsCaptureEvenBeforeReady() {
        val capture = attachRunningCapture()
        ReflectionHelpers.setField(manager, "sessionReady", false)
        ReflectionHelpers.setField(manager, "voiceHoldPress", Any())
        service.prepareVoiceInput()
        val job = ReflectionHelpers.getField<Job>(service, "voiceWarmup")
        ReflectionHelpers.callInstanceMethod<Unit>(service, "finishVoiceInput")
        ReflectionHelpers.callInstanceMethod<Unit>(service, "finishVoiceInput")
        shadowOf(Looper.getMainLooper()).idle()
        assertTrue(job.isCancelled)
        assertFalse(ReflectionHelpers.getField<Boolean>(capture, "running"))
        assertNull(ReflectionHelpers.getField<Any?>(manager, "activeCapture"))
        assertNull(ReflectionHelpers.getField<Any?>(manager, "voiceHoldPress"))
        assertFalse(manager.isActive())
        assertEquals(0, original.ends)
    }

    @Test fun staleFinishAfterTheSessionEndsDoesNotStartFinishingAgain() {
        ReflectionHelpers.setField(manager, "activeCallback", null)
        ReflectionHelpers.setField(manager, "sessionActive", false)
        assertFalse(manager.isActive())
        manager.finish(service)
        shadowOf(Looper.getMainLooper()).idle()
        assertFalse(ReflectionHelpers.getField<Boolean>(manager, "finishing"))
        assertEquals(0, original.ends)
        assertNull(ReflectionHelpers.getField<Job?>(manager, "finishWatchdogJob"))
    }
}
