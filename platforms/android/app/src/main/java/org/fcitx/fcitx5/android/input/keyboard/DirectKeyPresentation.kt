/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.keyboard

import org.fcitx.fcitx5.android.core.DirectRimeInputMethodEntryCache
import org.fcitx.fcitx5.android.core.InputMethodEntry
import org.fcitx.fcitx5.android.core.KeyStates
import org.fcitx.fcitx5.android.core.editorUnicode
import java.text.Normalizer

/** Real non-Rime input and password direct input are literal; unknown previews stay Chinese. */
internal fun isDirectKeyboardInput(ime: InputMethodEntry?, password: Boolean, preview: Boolean = false): Boolean =
    password || ime?.subMode?.name == DirectRimeInputMethodEntryCache.LATIN_MODE_NAME ||
        (!preview && ime != null && ime.uniqueName != DirectRimeInputMethodEntryCache.IME_ID)

internal fun Char.isAsciiLetter(): Boolean = this in 'a'..'z' || this in 'A'..'Z'

internal fun String.isSinglePunctuationLabel(): Boolean =
    length == 1 && !this[0].isLetterOrDigit() && !this[0].isWhitespace()

/** A literal macro is never implicitly normalized, including single-character macros. */
internal fun KeyAction?.literalMacroText(direct: Boolean): String? = when (this) {
    is KeyAction.CommitAction -> text
    is MacroAction -> (steps.singleOrNull() as? MacroStep.Text)?.textFor(direct)
    else -> null
}

/** Only simple, printable, single-key actions have a reliable direct keycap. */
internal fun KeyAction?.directKeyText(): String? {
    val code = when (this) {
        is KeyAction.FcitxKeyAction -> act.takeIf { !up && states == KeyStates.Virtual }
        is KeyAction.SymAction -> return sym.editorUnicode.takeIf { it in 33..126 }?.toChar()?.toString()
        is MacroAction -> ((steps.singleOrNull() as? MacroStep.Tap)?.keys?.singleOrNull() as? KeyRef.Fcitx)?.code
        else -> null
    } ?: return null
    return MacroKey.keyDisplayText(code).takeIf { it.length == 1 && it[0] in '!'..'~' }
}

/**
 * A keycap belongs to the layout, not to its event. Only equivalent punctuation
 * (or an explicit normal/direct text pair) may change for direct input.
 */
internal fun directActionLabel(original: String, action: KeyAction?, direct: Boolean): String {
    if (!direct || !original.isSinglePunctuationLabel() || original[0].code < 128) return original
    val output = (action.literalMacroText(true) ?: action.directKeyText())
        ?.takeIf { it.isSinglePunctuationLabel() } ?: return original
    // directText is explicitly bound to the normal text, not to an unrelated custom label.
    if (action.literalMacroText(false) == original) return output
    // Validate the relationship to the bound output; never substitute an unbound character.
    val equivalent = when (original) {
        "。" -> output == "."
        "、" -> output == "\\"
        "×" -> output == "*"
        "÷" -> output == "/"
        else -> Normalizer.normalize(original, Normalizer.Form.NFKC) == output
    }
    return if (equivalent) output else original
}
