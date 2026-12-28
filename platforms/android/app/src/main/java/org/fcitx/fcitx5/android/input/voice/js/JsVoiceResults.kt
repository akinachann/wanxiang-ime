/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.voice.js

import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.launch
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.booleanOrNull
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.contentOrNull
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive
import kotlinx.serialization.json.put
import org.fcitx.fcitx5.android.common.ipc.VoiceInputIpc
import org.fcitx.fcitx5.android.input.voice.VoiceInputEvents
import java.util.concurrent.atomic.AtomicReference

/** One producer (the ASR runtime). Only translated sessions need a separate ordered consumer. */
internal class JsVoiceResults(
    private val scope: CoroutineScope,
    private val callback: VoiceInputEvents,
    private val callService: suspend (String, String, String, String) -> String,
) {
    private companion object {
        // At most 4 MiB of queued UTF-16 text, independently of the PCM budget.
        const val MAX_RESULT_CHARS = 64 * 1024
    }

    private val deliveries = Channel<suspend () -> Unit>(32)
    private var worker: Job? = null
    private var preview = AtomicReference<String?>()

    suspend fun handle(actions: List<JsonObject>): Boolean {
        var ended = false
        for (action in actions) {
            if (action.flag("ready")) callback.onReady()
            if (action.flag("recordingLimit")) callback.onRecordingLimit()
            action.text("partial")?.let { partial(it) }
            action.text("final")?.let { segment(it, action["translation"] as? JsonObject) }
            action.text("error")?.let {
                callback.onError(VoiceInputIpc.ErrorCodes.UNKNOWN, it)
                return true
            }
            if (action.flag("ended")) ended = true
        }
        if (ended) {
            deliveries.close()
            worker?.join()
            callback.onSessionEnded()
        }
        return ended
    }

    private fun partial(text: String) {
        if (worker == null) return callback.onPartialResult(text)
        // While a translation is pending, only retain the latest preview of the next sentence.
        require(text.length <= MAX_RESULT_CHARS) { "Voice preview too large" }
        val slot = preview
        if (slot.getAndSet(text) == null) enqueue {
            slot.getAndSet(null)?.let(callback::onPartialResult)
        }
    }

    private fun segment(text: String, translation: JsonObject?) {
        if (worker == null && translation == null) return callback.onSegmentFinal(text)
        require(text.length + (translation?.toString()?.length ?: 0) <= MAX_RESULT_CHARS) {
            "Voice result too large"
        }
        if (worker == null) worker = scope.launch {
            for (deliver in deliveries) deliver()
        }
        preview = AtomicReference()
        enqueue {
            val result = if (translation == null) text else translate(text, translation)
            currentCoroutineContext().ensureActive()
            callback.onSegmentFinal(result)
        }
    }

    private fun enqueue(deliver: suspend () -> Unit) {
        check(deliveries.trySend(deliver).isSuccess) { "Too many pending voice results" }
    }

    private suspend fun translate(text: String, request: JsonObject): String {
        val input = buildJsonObject {
            put("text", text)
            put("targetLanguage", request.text("targetLanguage"))
        }
        return try {
            val raw = callService(request.text("provider").orEmpty(), "text.translate", "1", input.toString())
            Json.parseToJsonElement(raw).jsonObject.text("translatedText")?.trim()
                ?.takeIf { it.isNotEmpty() } ?: error("Empty translation result")
        } catch (error: Exception) {
            currentCoroutineContext().ensureActive()
            if (request.flag("fallback")) return text
            throw IllegalStateException(request.text("error").orEmpty().replace("%1", error.message.orEmpty()), error)
        }
    }

    private fun JsonObject.text(key: String) = this[key]?.jsonPrimitive?.contentOrNull
    private fun JsonObject.flag(key: String) = this[key]?.jsonPrimitive?.booleanOrNull == true
}
