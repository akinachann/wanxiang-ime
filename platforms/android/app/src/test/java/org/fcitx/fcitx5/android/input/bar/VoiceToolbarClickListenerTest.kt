/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.bar

import android.view.View
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.input.action.ButtonAction
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.junit.Assert.assertNull
import org.junit.Assert.assertSame
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

/**
 * "voice_input" is a Fork-only toolbar button without a [ButtonAction] (upstream removed it in
 * v0.1.32). KawaiiBarComponent rebinds every configured button on each buttons-config reload;
 * that pass used to clear the click listener of such an id, which left the voice button dead
 * while its long-press picker still worked.
 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [28], application = FcitxApplication::class, shadows = [EditorApplicationShadow::class])
class VoiceToolbarClickListenerTest {

    private val forkOnly = mapOf("voice_input" to View.OnClickListener { })

    @Test fun forkOnlyVoiceButtonKeepsItsClickListenerWhenRebound() {
        assertNull(ButtonAction.fromId("voice_input"))
        val listener = KawaiiBarComponent.resolveToolbarClickListener(
            ButtonAction.fromId("voice_input"), "voice_input", forkOnly
        ) { error("voice_input has no ButtonAction") }
        assertSame(forkOnly["voice_input"], listener)
    }

    @Test fun builtinActionsKeepTheirDefaultClickListener() {
        val action = ButtonAction.allConfigurableActions.first()
        val default = View.OnClickListener { }
        val listener = KawaiiBarComponent.resolveToolbarClickListener(action, action.id, forkOnly) { default }
        assertSame(default, listener)
    }

    @Test fun unknownIdsStillLoseTheirClickListener() {
        val listener = KawaiiBarComponent.resolveToolbarClickListener(
            ButtonAction.fromId("custom_1"), "custom_1", forkOnly
        ) { error("custom_1 has no ButtonAction") }
        assertNull(listener)
    }
}
