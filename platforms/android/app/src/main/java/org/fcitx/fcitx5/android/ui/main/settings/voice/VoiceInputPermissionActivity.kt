/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.ui.main.settings.voice

import android.Manifest
import android.app.Activity
import android.content.Context
import android.content.Intent
import android.os.Bundle
import android.widget.Toast
import androidx.activity.ComponentActivity
import androidx.activity.result.contract.ActivityResultContracts
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.input.voice.VoiceInputAudioCapture

class VoiceInputPermissionActivity : ComponentActivity() {
    private val requestMicrophone = registerForActivityResult(ActivityResultContracts.RequestPermission()) { granted ->
        if (!granted) Toast.makeText(this, R.string.voice_error_no_permission, Toast.LENGTH_SHORT).show()
        finish()
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        if (VoiceInputAudioCapture.hasPermission(this)) {
            finish()
        } else if (savedInstanceState == null) {
            requestMicrophone.launch(Manifest.permission.RECORD_AUDIO)
        }
    }

    companion object {
        internal fun requestIfNeeded(context: Context): Boolean {
            if (VoiceInputAudioCapture.hasPermission(context)) return false
            context.startActivity(Intent(context, VoiceInputPermissionActivity::class.java).apply {
                if (context !is Activity) addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
            })
            return true
        }
    }
}
