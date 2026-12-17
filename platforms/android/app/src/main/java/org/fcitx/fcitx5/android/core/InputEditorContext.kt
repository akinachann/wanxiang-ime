package org.fcitx.fcitx5.android.core

import kotlin.coroutines.AbstractCoroutineContextElement
import kotlin.coroutines.CoroutineContext

/** Bounded host-editor state captured for an existing input-key ticket. */
internal class InputEditorContext(
    val generation: Long,
    val id: Long,
    val before: String?,
    val after: String?,
    val selection: Selection,
) : AbstractCoroutineContextElement(Key) {
    enum class Selection { Unknown, Caret, Range }

    companion object Key : CoroutineContext.Key<InputEditorContext>
}
