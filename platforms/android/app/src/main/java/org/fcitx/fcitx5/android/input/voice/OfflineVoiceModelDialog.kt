/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.voice

import android.content.Context
import android.content.DialogInterface
import android.text.format.Formatter
import android.widget.Toast
import androidx.appcompat.app.AlertDialog
import androidx.core.content.ContextCompat
import androidx.lifecycle.DefaultLifecycleObserver
import androidx.lifecycle.LifecycleOwner
import androidx.lifecycle.lifecycleScope
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.launch
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.data.prefs.SettingsUiPreferences
import org.fcitx.fcitx5.android.input.FcitxInputMethodService
import org.fcitx.fcitx5.android.ui.main.settings.voice.VoiceInputPermissionActivity
import org.fcitx.fcitx5.android.ui.main.update.DownloadSpaceException
import timber.log.Timber

internal object OfflineVoiceModelDialog {
    fun summary(context: Context): String {
        if (!OfflineVoiceModel.isUnlocked(context)) return context.getString(R.string.offline_voice_unlock_required)
        val mode = OfflineVoiceModel.selected()
        return if (OfflineVoiceModel.installed(context, mode) != null) context.getString(
            R.string.offline_voice_model_installed, Formatter.formatFileSize(context, mode.installedBytes),
        ) else context.getString(
            R.string.offline_voice_model_available, Formatter.formatFileSize(context, mode.asset.sizeBytes),
        )
    }

    fun show(service: FcitxInputMethodService, mode: OfflineVoiceMode) {
        showDownload(
            context = service,
            scope = service.lifecycleScope,
            mode = mode,
            onInstalled = { onModelInstalled(service) },
            show = service::showDialog,
        )
    }

    fun showFromSettings(context: Context, owner: LifecycleOwner) {
        if (!OfflineVoiceModel.isUnlocked(context)) return
        val mode = OfflineVoiceModel.selected()
        if (OfflineVoiceModel.installed(context, mode) == null) {
            showDownload(context, owner.lifecycleScope, mode, onInstalled = { onModelInstalled(context) }) { dialog, cancel ->
                showSettingsDialog(owner, dialog, cancel)
            }
            return
        }

        val dialog = builder(context)
            .setTitle(R.string.offline_voice_model_remove_title)
            .setMessage(context.getString(
                R.string.offline_voice_model_remove_message,
                Formatter.formatFileSize(context, mode.installedBytes),
            ))
            .setPositiveButton(R.string.offline_voice_model_remove, null)
            .setNegativeButton(android.R.string.cancel, null)
            .create()
        val cancel = dialog.runOnConfirm(owner.lifecycleScope) {
            try {
                if (OfflineVoiceInputBackend.removeModel(context.applicationContext, mode)) {
                    true
                } else {
                    dialog.setMessage(context.getString(R.string.offline_voice_model_in_use))
                    false
                }
            } catch (cancelled: CancellationException) {
                throw cancelled
            } catch (error: Exception) {
                Timber.w(error, "Removing offline voice model")
                dialog.setMessage(context.getString(R.string.offline_voice_model_remove_failed))
                false
            }
        }
        showSettingsDialog(owner, dialog, cancel)
    }

    private fun onModelInstalled(context: Context) {
        Toast.makeText(context, R.string.offline_voice_download_done, Toast.LENGTH_SHORT).show()
        if (!VoiceInputPermissionActivity.requestIfNeeded(context) && context is FcitxInputMethodService) {
            context.prepareVoiceInput()
        }
    }

    private fun showDownload(
        context: Context,
        scope: CoroutineScope,
        mode: OfflineVoiceMode,
        onInstalled: () -> Unit,
        show: (AlertDialog, () -> Unit) -> Unit,
    ) {
        val dialog = builder(context)
            .setTitle(mode.stringRes)
            .setMessage(context.getString(
                R.string.offline_voice_download_message,
                Formatter.formatFileSize(context, mode.asset.sizeBytes),
            ))
            .setPositiveButton(R.string.offline_voice_download, null)
            .setNegativeButton(android.R.string.cancel, null)
            .create()
        val main = ContextCompat.getMainExecutor(context)
        val cancel = dialog.runOnConfirm(scope) {
            dialog.setMessage(context.getString(R.string.offline_voice_download_progress, 0))
            try {
                OfflineVoiceModel.install(context.applicationContext, mode) { percent ->
                    main.execute {
                        if (dialog.isShowing) {
                            val message = if (percent == 100) context.getString(R.string.offline_voice_unpacking)
                            else context.getString(R.string.offline_voice_download_progress, percent)
                            dialog.setMessage(message)
                        }
                    }
                }
                if (dialog.isShowing) onInstalled()
                true
            } catch (cancelled: CancellationException) {
                throw cancelled
            } catch (error: Exception) {
                Timber.w(error, "Downloading offline voice model")
                dialog.setMessage(context.getString(
                    if (error is DownloadSpaceException) R.string.offline_voice_storage
                    else R.string.offline_voice_download_failed,
                ))
                false
            }
        }
        show(dialog, cancel)
    }

    private fun builder(context: Context) = MaterialAlertDialogBuilder(
        SettingsUiPreferences.themedContext(context, SettingsUiPreferences.read(context)),
    )

    private fun AlertDialog.runOnConfirm(scope: CoroutineScope, action: suspend () -> Boolean): () -> Unit {
        var job: Job? = null
        setOnShowListener {
            val button = getButton(DialogInterface.BUTTON_POSITIVE)
            button.setOnClickListener {
                button.isEnabled = false
                job = scope.launch {
                    if (action()) dismiss() else button.isEnabled = true
                }
            }
        }
        return { job?.cancel() }
    }

    private fun showSettingsDialog(owner: LifecycleOwner, dialog: AlertDialog, cancel: () -> Unit) {
        val observer = object : DefaultLifecycleObserver {
            override fun onDestroy(owner: LifecycleOwner) = dialog.dismiss()
        }
        dialog.setOnDismissListener {
            cancel()
            owner.lifecycle.removeObserver(observer)
        }
        owner.lifecycle.addObserver(observer)
        dialog.show()
    }
}
