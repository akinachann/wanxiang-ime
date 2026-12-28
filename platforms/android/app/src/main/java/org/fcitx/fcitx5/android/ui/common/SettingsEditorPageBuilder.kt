/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.ui.common

import android.content.Context
import android.content.DialogInterface
import android.view.View
import android.view.ViewGroup.LayoutParams.MATCH_PARENT
import android.view.ViewGroup.LayoutParams.WRAP_CONTENT
import android.widget.AbsListView
import android.widget.FrameLayout
import android.widget.ScrollView
import androidx.appcompat.app.AlertDialog
import androidx.core.graphics.ColorUtils
import androidx.core.view.ViewCompat
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.widget.NestedScrollView
import androidx.recyclerview.widget.RecyclerView
import com.google.android.material.R as MaterialR
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.utils.settingsColor

/**
 * A settings detail surface. Keep the PreferenceDialogFragment saved state, list adapters,
 * validation and button callbacks, including the distinction between confirm and back.
 * Destructive prompts and keyboard-attached windows keep their normal dialog themes.
 */
internal open class SettingsEditorPageBuilder(context: Context) :
    AlertDialog.Builder(context, R.style.ThemeOverlay_FcitxSettings_EditorPage) {

    init {
        setTitle(R.string.select)
    }

    // Back is the cancellation action. Keep explicit negative callbacks and alternative actions.
    override fun setNegativeButton(textId: Int, listener: DialogInterface.OnClickListener?): AlertDialog.Builder =
        if (textId == android.R.string.cancel && listener == null) this
        else super.setNegativeButton(textId, listener)

    /** A compound editor that already owns its scrollable area and fixed controls. */
    fun setPageBody(view: View): SettingsEditorPageBuilder {
        super.setView(view)
        return this
    }

    override fun setView(view: View?): AlertDialog.Builder {
        if (view == null || view is RecyclerView || view is AbsListView ||
            view is ScrollView || view is NestedScrollView) return super.setView(view)
        val form = FrameLayout(context).apply {
            setBackgroundResource(R.drawable.settings_editor_group)
            val padding = (resources.displayMetrics.density * 8).toInt()
            setPadding(padding, padding, padding, padding)
            addView(view, MATCH_PARENT, WRAP_CONTENT)
        }
        return super.setView(NestedScrollView(context).apply { addView(form, MATCH_PARENT, WRAP_CONTENT) })
    }

    override fun create(): AlertDialog = super.create().also { page ->
        page.create()
        val window = page.window ?: return@also
        WindowCompat.setDecorFitsSystemWindows(window, false)
        window.setLayout(MATCH_PARENT, MATCH_PARENT)
        val root = requireNotNull(page.findViewById<View>(R.id.settings_editor_page))
        val light = ColorUtils.calculateLuminance(context.settingsColor(MaterialR.attr.colorSurface)) > 0.5
        WindowCompat.getInsetsController(window, root).apply {
            isAppearanceLightStatusBars = light
            isAppearanceLightNavigationBars = light
        }
        ViewCompat.setOnApplyWindowInsetsListener(root) { view, insets ->
            val safe = insets.getInsets(WindowInsetsCompat.Type.systemBars() or
                WindowInsetsCompat.Type.displayCutout() or WindowInsetsCompat.Type.ime())
            view.setPadding(safe.left, safe.top, safe.right, safe.bottom)
            insets
        }
        page.listView?.apply {
            layoutParams = layoutParams.apply { height = WRAP_CONTENT }
            setBackgroundResource(R.drawable.settings_editor_group)
            clipToOutline = true
            val inset = (resources.displayMetrics.density * 4).toInt()
            setPadding(inset, inset, inset, inset)
            clipToPadding = false
        }
        page.findViewById<View>(R.id.settings_editor_back)?.setOnClickListener { page.cancel() }
    }
}
