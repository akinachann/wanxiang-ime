/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.voice

import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.content.ServiceConnection
import android.content.pm.PackageManager
import android.os.Binder
import android.os.Bundle
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import android.os.Parcel
import android.os.RemoteException
import org.fcitx.fcitx5.android.common.ipc.IVoiceInputCallback
import org.fcitx.fcitx5.android.common.ipc.IVoiceInputProvider
import org.fcitx.fcitx5.android.common.ipc.VoiceInputIpc
import org.fcitx.fcitx5.android.data.prefs.AppPrefs
import org.fcitx.fcitx5.android.utils.appContext
import java.util.ArrayDeque
import java.util.concurrent.Executor
import java.util.concurrent.ExecutionException
import java.util.concurrent.Executors
import java.util.concurrent.FutureTask

/** Uses BiBi's public PCM Binder protocol; editor ownership stays in the host manager. */
internal object AsrkbVoiceInputProvider {
    const val ID = "builtin:asrkb-speech"
    const val FREE_ID = "builtin:asrkb-speech-free"
    const val FINISH_WATCHDOG_MS = 60_000L
    private const val PRO_PACKAGE = "com.brycewg.asrkb.pro"
    private const val FREE_PACKAGE = "com.brycewg.asrkb"
    private const val SERVICE_CLASS = "com.brycewg.asrkb.api.ExternalSpeechService"
    private const val LEGACY_IME_CLASS = "com.brycewg.asrkb.ime.AsrKeyboardService"
    private const val SERVICE_DESCRIPTOR = "com.brycewg.asrkb.aidl.IExternalSpeechService"
    private const val CALLBACK_DESCRIPTOR = "com.brycewg.asrkb.aidl.ISpeechCallback"
    private const val SAMPLE_RATE = 16_000
    private data class Installation(val id: String, val packageName: String, val label: String) {
        val component = ComponentName(packageName, SERVICE_CLASS)
    }
    private val installations = listOf(
        Installation(ID, PRO_PACKAGE, "说点啥 Pro"),
        Installation(FREE_ID, FREE_PACKAGE, "说点啥"),
    )
    internal data class Registration(
        val id: String,
        val label: String,
        val packageName: String,
        val provider: Provider,
    )

    // Registration and Provider session state are both owned by the main thread.
    private val registered = mutableMapOf<String, Registration>()
    private val legacyImeComponents = installations.flatMap { (id, packageName) ->
        listOf(
            ComponentName(packageName, LEGACY_IME_CLASS),
            ComponentName(packageName, "$packageName.ime.AsrKeyboardService"),
        )
    }
    private val io = Executors.newSingleThreadExecutor { task -> Thread(task, "asrkb-binder") }

    private fun available(context: Context, component: ComponentName): Boolean = try {
        val info = if (android.os.Build.VERSION.SDK_INT >= 33) {
            context.packageManager.getServiceInfo(component, PackageManager.ComponentInfoFlags.of(0))
        } else {
            @Suppress("DEPRECATION")
            context.packageManager.getServiceInfo(component, 0)
        }
        info.enabled && info.exported && info.applicationInfo.enabled
    } catch (_: PackageManager.NameNotFoundException) {
        false
    }

    fun install(context: Context = appContext) {
        val availableInstallations = installations.filter { available(context, it.component) }
        installations.forEach { installation ->
            val current = registered[installation.id]
            if (installation !in availableInstallations) {
                if (current != null) registered.remove(installation.id)
            } else if (current?.packageName != installation.packageName) {
                registered[installation.id] = Registration(
                    installation.id,
                    installation.label,
                    installation.packageName,
                    Provider(context.applicationContext, installation.component),
                )
            }
        }
        if (availableInstallations.isNotEmpty()) {
            migrateLegacySelection(availableInstallations.mapTo(mutableSetOf()) { it.packageName })
        }
    }

    internal fun isBuiltInId(id: String?): Boolean = id == ID || id == FREE_ID

    internal fun get(id: String): Registration? = registered[id]

    internal fun all(): List<Registration> = registered.values.toList()

    internal fun clearForTests() = registered.clear()

    internal fun isLegacyIme(selected: String): Boolean {
        val component = ComponentName.unflattenFromString(selected) ?: return false
        return legacyImeComponents.any {
            it.packageName == component.packageName && it.className == component.className
        }
    }

    internal fun migrateLegacySelection(selected: String): String {
        if (!isLegacyIme(selected)) return selected
        val component = ComponentName.unflattenFromString(selected)!!
        return if (component.packageName == FREE_PACKAGE) FREE_ID else ID
    }

    internal fun migrateLegacySelection(selected: String, availablePackages: Set<String>): String {
        val migrated = migrateLegacySelection(selected)
        return if (selected == ID && PRO_PACKAGE !in availablePackages && FREE_PACKAGE in availablePackages) {
            FREE_ID
        } else {
            migrated
        }
    }

    private fun migrateLegacySelection(availablePackages: Set<String>) {
        if (!AppPrefs.isInitialized()) return
        val preference = AppPrefs.getInstance().keyboard.preferredVoiceInput
        val selected = preference.getValue()
        val migrated = migrateLegacySelection(selected, availablePackages)
        if (migrated != selected) preference.setValue(migrated)
    }

    /** Mutable lifecycle state belongs to main; only the immutable audio target crosses threads. */
    internal class Provider(
        private val context: Context,
        private val component: ComponentName,
        private val worker: Executor = io,
    ) : IVoiceInputProvider.Stub() {
        private val main = Handler(Looper.getMainLooper())
        private val audioQueueLock = Any()
        private class Session(val callback: IVoiceInputCallback) {
            lateinit var connection: ServiceConnection
            var bound = false
            var binder: IBinder? = null
            var death: IBinder.DeathRecipient? = null
            var id: Int? = null
            var finishRequested = false
            var finishSent = false
            var pendingError: String? = null
            val pending = ArrayDeque<Pair<Int, () -> Unit>>()
        }
        private data class Target(val session: Session, val binder: IBinder, val id: Int)
        private var session: Session? = null
        @Volatile private var activeSession: Session? = null
        @Volatile private var audioTarget: Target? = null

        private fun onMain(action: () -> Unit) {
            if (Looper.myLooper() == main.looper) action() else main.post { action() }
        }

        override fun isAvailable() = available(context, component)
        override fun getPreferredConfig() = Bundle().apply {
            putInt(VoiceInputIpc.ConfigKeys.SAMPLE_RATE, SAMPLE_RATE)
            putInt(VoiceInputIpc.ConfigKeys.BITS_PER_SAMPLE, 16)
            putInt(VoiceInputIpc.ConfigKeys.CHANNELS, 1)
            putLong(VoiceInputIpc.ConfigKeys.SILENCE_MS, 3_000L)
        }
        override fun configure(params: Bundle?) = Unit

        override fun startSession(callback: IVoiceInputCallback?) {
            if (callback == null) return
            onMain {
                session?.let { close(it, cancel = true) }
                val current = Session(callback)
                session = current
                activeSession = current
                current.connection = object : ServiceConnection {
                    override fun onServiceConnected(name: ComponentName, binder: IBinder) = onMain {
                        if (session !== current || current.binder != null) return@onMain
                        current.binder = binder
                        val death = IBinder.DeathRecipient {
                            onMain { fail(current, "The speech service disconnected.") }
                        }
                        current.death = death
                        try {
                            binder.linkToDeath(death, 0)
                        } catch (_: RemoteException) {
                            fail(current, "The speech service disconnected.")
                            return@onMain
                        }
                        worker.execute { startRemote(current, binder) }
                    }
                    override fun onServiceDisconnected(name: ComponentName) =
                        onMain { fail(current, "The speech service disconnected.") }
                    override fun onBindingDied(name: ComponentName) =
                        onMain { fail(current, "The speech service binding is no longer valid.") }
                    override fun onNullBinding(name: ComponentName) =
                        onMain { fail(current, "The speech service returned no Binder.") }
                }
                current.bound = try {
                    context.bindService(Intent().setComponent(component).addFlags(Intent.FLAG_INCLUDE_STOPPED_PACKAGES),
                        current.connection, Context.BIND_AUTO_CREATE)
                } catch (_: RuntimeException) { false }
                if (!current.bound) {
                    fail(current, "Unable to connect to the speech service. Check that the app is installed and enabled.")
                }
            }
        }

        private fun startRemote(current: Session, binder: IBinder) {
            val id = try {
                transact(binder, 6, { data ->
                    data.writeInt(0) // Null SpeechConfig: retain the provider application's settings.
                    data.writeStrongBinder(SpeechCallback(current))
                }) { it.readInt() }
            } catch (_: Exception) {
                onMain { fail(current, "Unable to start a speech session. Check the external AIDL integration setting.") }
                return
            }
            // If cancel/new-start overtook this synchronous start transaction, cancel its
            // newly allocated remote session on this same serial worker before next start.
            if (activeSession !== current && id > 0) {
                runCatching { transact(binder, 2, { it.writeInt(id) }) {} }
                return
            }
            onMain {
                if (session !== current) {
                    if (id > 0) cancelRemote(binder, id)
                    return@onMain
                }
                if (id <= 0) {
                    fail(current, when (id) {
                        -2 -> "The speech service is handling another session."
                        -3 -> "The speech service rejected the session. Check that external AIDL integration is enabled."
                        -5 -> "This speech service version does not support PCM input."
                        else -> "The speech service could not start the session (error $id)."
                    })
                    return@onMain
                }
                current.id = id
                synchronized(audioQueueLock) { audioTarget = Target(current, binder, id) }
                deliver(current) { it.onReady() }
                while (session === current && current.pending.isNotEmpty()) {
                    val (eventId, action) = current.pending.removeFirst()
                    if (eventId == id) action()
                }
                if (session === current && current.finishRequested) finish(current)
            }
        }

        override fun feedAudio(pcm: ByteArray?, offset: Int, len: Int, ptsMs: Long) {
            if (pcm == null || offset < 0 || len <= 0 || offset > pcm.size || len > pcm.size - offset) return
            var targetSession: Session? = null
            try {
                val call = synchronized(audioQueueLock) {
                    val target = audioTarget ?: return
                    targetSession = target.session
                    val frame = pcm.copyOfRange(offset, offset + len)
                    // Queue under the same lock used by finish so an accepted frame cannot
                    // land behind finishPcm, even if the host's queue drain times out.
                    FutureTask<Unit> {
                        transact(target.binder, 7, {
                            it.writeInt(target.id); it.writeByteArray(frame); it.writeInt(SAMPLE_RATE); it.writeInt(1)
                        }) {}
                    }.also(worker::execute)
                }
                call.get()
            } catch (_: InterruptedException) {
                Thread.currentThread().interrupt()
                targetSession?.let { current ->
                    onMain { fail(current, "Sending audio to the speech service was interrupted.") }
                }
            } catch (_: ExecutionException) {
                targetSession?.let { current ->
                    onMain { fail(current, "Failed to send audio to the speech service.") }
                }
            } catch (_: RuntimeException) {
                targetSession?.let { current ->
                    onMain { fail(current, "Failed to send audio to the speech service.") }
                }
            }
        }

        override fun endStream() = onMain { session?.let { it.finishRequested = true; finish(it) } }
        private fun finish(current: Session) {
            val id = current.id ?: return // A finish during binding is sent after start returns.
            val binder = current.binder ?: return
            synchronized(audioQueueLock) {
                if (current.finishSent) return
                current.finishSent = true
                audioTarget = null
                worker.execute {
                    try { transact(binder, 8, { it.writeInt(id) }) {} }
                    catch (_: Exception) { onMain { fail(current, "Failed to finish the speech session.") } }
                }
            }
        }
        override fun cancelSession() = onMain { session?.let { close(it, cancel = true) } }
        override fun stopSession() = cancelSession()

        private fun cancelRemote(binder: IBinder, id: Int) = worker.execute {
            runCatching { transact(binder, 2, { it.writeInt(id) }) {} }
        }
        private fun close(current: Session, cancel: Boolean) {
            if (session !== current) return
            session = null // Invalidate before unbinding or calling outside the process.
            activeSession = null
            synchronized(audioQueueLock) { audioTarget = null }
            current.pending.clear()
            val binder = current.binder
            val id = current.id
            if (binder != null) {
                current.death?.let { runCatching { binder.unlinkToDeath(it, 0) } }
                if (cancel && id != null) cancelRemote(binder, id)
            }
            if (current.bound) runCatching { context.unbindService(current.connection) }
        }
        private fun deliver(current: Session, action: (IVoiceInputCallback) -> Unit) {
            if (session === current) runCatching { action(current.callback) }
        }
        private fun fail(current: Session, message: String) {
            if (session !== current) return
            close(current, cancel = true)
            runCatching { current.callback.onError(VoiceInputIpc.ErrorCodes.NOT_AVAILABLE, message) }
        }
        private fun event(current: Session, id: Int, action: () -> Unit) {
            // Callback AIDL is synchronous: acknowledge immediately and never reenter remote Binder.
            main.post {
                if (session !== current) return@post
                if (current.id == null) {
                    if (current.pending.size >= 128) fail(current, "Too many callbacks arrived while starting the speech session.")
                    else current.pending.addLast(id to action)
                } else if (current.id == id) action()
            }
        }

        private inner class SpeechCallback(private val current: Session) : Binder() {
            init { attachInterface(null, CALLBACK_DESCRIPTOR) }
            override fun onTransact(code: Int, data: Parcel, reply: Parcel?, flags: Int): Boolean {
                if (code == INTERFACE_TRANSACTION) { reply?.writeString(CALLBACK_DESCRIPTOR); return true }
                if (code !in IBinder.FIRST_CALL_TRANSACTION..(IBinder.FIRST_CALL_TRANSACTION + 4)) {
                    return super.onTransact(code, data, reply, flags)
                }
                data.enforceInterface(CALLBACK_DESCRIPTOR)
                val id = data.readInt()
                when (code - IBinder.FIRST_CALL_TRANSACTION) {
                    0 -> {
                        val state = data.readInt()
                        data.readString()
                        if (state == 0 || state == 3) event(current, id) {
                            val error = current.pendingError
                            if (state == 3 || error != null) {
                                fail(current, error ?: "The speech service reported a recognition failure.")
                            }
                            else {
                                close(current, cancel = false)
                                runCatching { current.callback.onSessionEnded() }
                            }
                        }
                    }
                    1 -> {
                        val text = data.readString()
                        event(current, id) { deliver(current) { it.onPartialResult(text.orEmpty()) } }
                    }
                    2 -> {
                        val text = data.readString()
                        event(current, id) {
                            current.pendingError = null
                            deliver(current) { it.onSegmentFinal(text.orEmpty()) }
                        }
                    }
                    3 -> {
                        val code = data.readInt()
                        data.readString()
                        event(current, id) {
                            current.pendingError = "The speech service reported an error (code $code)."
                        }
                    }
                    4 -> {
                        val amplitude = data.readFloat()
                        if (amplitude.isFinite()) event(current, id) {
                            deliver(current) { it.onVolumeLevel((amplitude.coerceIn(0f, 1f) * 32767).toInt()) }
                        }
                    }
                }
                reply?.writeNoException()
                return true
            }
        }

        private fun <T> transact(binder: IBinder, offset: Int, write: (Parcel) -> Unit, read: (Parcel) -> T): T {
            val data = Parcel.obtain()
            val reply = Parcel.obtain()
            try {
                data.writeInterfaceToken(SERVICE_DESCRIPTOR)
                write(data)
                if (!binder.transact(IBinder.FIRST_CALL_TRANSACTION + offset, data, reply, 0)) {
                    throw RemoteException("Unsupported speech transaction")
                }
                reply.readException()
                return read(reply)
            } finally { reply.recycle(); data.recycle() }
        }
    }
}
