/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.ui.main.settings.behavior

import android.content.Intent
import android.graphics.Typeface
import android.os.Bundle
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import android.widget.Toast
import androidx.core.view.ViewCompat
import androidx.core.view.isVisible
import androidx.lifecycle.lifecycleScope
import com.google.android.material.appbar.MaterialToolbar
import com.google.android.material.button.MaterialButton
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import org.fcitx.fcitx5.android.ui.common.SettingsEditorPageBuilder
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import kotlinx.serialization.json.jsonObject
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.input.config.*
import org.fcitx.fcitx5.android.ui.common.SettingsUiActivity
import org.fcitx.fcitx5.android.ui.common.WrappingActionRow
import org.fcitx.fcitx5.android.ui.common.showSettingsChoices
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorUi
import org.fcitx.fcitx5.android.utils.settingsColor
import splitties.dimensions.dp
import timber.log.Timber

/** The library manages resources; the editor never applies them implicitly. */
class TextKeyboardLayoutProfileManagerActivity : SettingsUiActivity() {
    private lateinit var list: LinearLayout
    private lateinit var bottomActions: WrappingActionRow
    private var catalog: KeyboardLayoutCatalog? = null
    private var legacyProfiles = emptyList<String>()
    private var busy = false
    private val expandedGroups = mutableSetOf<String>()

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        savedInstanceState?.getStringArrayList(STATE_EXPANDED_GROUPS)?.let(expandedGroups::addAll)
        val root = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        val toolbar = MaterialToolbar(this)
        root.addView(toolbar)
        setContentView(root)
        setSupportActionBar(toolbar)
        supportActionBar?.setTitle(R.string.keyboard_library_title)
        supportActionBar?.setDisplayHomeAsUpEnabled(true)
        list = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(16), dp(8), dp(16), dp(16))
        }
        root.addView(ScrollView(this).apply { addView(list) },
            LinearLayout.LayoutParams(-1, 0, 1f))
        bottomActions = WrappingActionRow(this).apply {
            setPaddingRelative(dp(16), dp(4), dp(16), dp(8))
            visibility = View.GONE
        }
        root.addView(bottomActions, LinearLayout.LayoutParams(-1, -2))
    }

    override fun onSupportNavigateUp(): Boolean { finish(); return true }

    override fun onSaveInstanceState(outState: Bundle) {
        super.onSaveInstanceState(outState)
        outState.putStringArrayList(STATE_EXPANDED_GROUPS, ArrayList(expandedGroups))
    }

    override fun onResume() {
        super.onResume()
        reload()
    }

    private fun reload() = work { KeyboardLibraryStore.read() }

    private fun work(successMessage: Int = 0, operation: () -> KeyboardLayoutCatalog) {
        if (busy) return
        busy = true
        list.isEnabled = false
        lifecycleScope.launch {
            try {
                val (updatedCatalog, profiles) = withContext(Dispatchers.IO) {
                    val updated = operation()
                    val availableProfiles = UserConfigFiles.listTextKeyboardLayoutProfiles()
                        .filter { UserConfigFiles.textKeyboardLayoutJson(it)?.isFile == true }
                    updated to availableProfiles
                }
                catalog = updatedCatalog
                legacyProfiles = profiles
                if (successMessage != 0 && !isDestroyed) toast(successMessage)
            } catch (c: CancellationException) { throw c }
            catch (e: Exception) {
                Timber.e(e, "Keyboard library operation failed")
                toast(R.string.keyboard_library_error)
            } finally {
                busy = false
                list.isEnabled = true
                if (!isDestroyed) render()
            }
        }
    }

    private fun toast(id: Int) = Toast.makeText(this, id, Toast.LENGTH_SHORT).show()

    private fun sectionTitle(label: Int) = TextView(this).apply {
        setText(label)
        setTextAppearance(com.google.android.material.R.style.TextAppearance_Material3_TitleMedium)
        textSize = 18f
        setTypeface(typeface, Typeface.BOLD)
        setTextColor(settingsColor(com.google.android.material.R.attr.colorOnSurface))
        setPaddingRelative(dp(12), dp(8), dp(12), dp(4))
        ViewCompat.setAccessibilityHeading(this, true)
    }

    private fun actionButton(label: Int, action: () -> Unit) =
        MaterialButton(this, null, com.google.android.material.R.attr.materialButtonOutlinedStyle).apply {
            setText(label)
            isAllCaps = false
            minimumHeight = dp(48)
            setPaddingRelative(dp(12), paddingTop, dp(12), paddingBottom)
            setOnClickListener { if (!busy) action() }
        }

    private fun render() {
        list.removeAllViews()
        val data = catalog ?: return
        val layouts = data.layouts.values.sortedWith(compareBy({ it.role.ordinal }, { it.name }, { it.alias }))
        val groups = layouts.filter { it.isGroup }
        expandedGroups.retainAll(groups.map { it.id }.toSet())

        val groupSection = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            addView(sectionTitle(R.string.keyboard_library_groups))
            for (main in groups) {
                addView(groupCard(data, layouts, main), LinearLayout.LayoutParams(-1, -2).apply {
                    topMargin = dp(4)
                })
            }
        }
        list.addView(groupSection)
        list.addView(LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            addView(sectionTitle(R.string.keyboard_library_layouts))
            layouts.forEach { addView(keyboardRow(it)) }
        }, LinearLayout.LayoutParams(-1, -2).apply {
            topMargin = dp(12)
        })
        bottomActions.apply {
            removeAllViews()
            addView(actionButton(R.string.keyboard_library_new_group) {
                chooseCreationSource(layouts, asGroup = true)
            })
            addView(actionButton(R.string.keyboard_library_new_layout) {
                chooseCreationSource(layouts, asGroup = false)
            })
            if (legacyProfiles.isNotEmpty()) {
                addView(actionButton(R.string.keyboard_library_import_legacy) { importLegacy(legacyProfiles) })
            }
            isVisible = true
        }
    }

    private fun keyboardRow(layout: KeyboardLayoutDefinition) = LinearLayout(this).apply {
        orientation = LinearLayout.HORIZONTAL
        gravity = Gravity.CENTER_VERTICAL
        minimumHeight = dp(72)
        setPaddingRelative(dp(12), dp(10), dp(12), dp(10))
        val value = android.util.TypedValue()
        if (theme.resolveAttribute(android.R.attr.selectableItemBackground, value, true))
            setBackgroundResource(value.resourceId)
        isFocusable = true
        setOnClickListener { if (!busy) openEditor(layout.id, false) }
        setOnLongClickListener {
            if (!busy) layoutActions(layout)
            true
        }
        addView(LinearLayout(context).apply {
            orientation = LinearLayout.VERTICAL
            addView(TextView(context).apply {
                text = layout.name
                textSize = 16f
            })
            addView(TextView(context).apply {
                setText(EditorUi.keyboardRoleLabel(layout.role))
                textSize = 13f
                alpha = 0.7f
                setPaddingRelative(0, dp(3), 0, 0)
            })
        }, LinearLayout.LayoutParams(0, -2, 1f))
        addView(TextView(context).apply {
            text = layout.alias
            textSize = 13f
            alpha = 0.7f
            maxLines = 1
            maxWidth = dp(120)
            ellipsize = android.text.TextUtils.TruncateAt.END
            gravity = Gravity.END
        })
    }

    private fun groupCard(
        data: KeyboardLayoutCatalog,
        layouts: List<KeyboardLayoutDefinition>,
        group: KeyboardLayoutDefinition,
    ): View {
        val tree = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        val members = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPaddingRelative(dp(28), 0, dp(12), dp(12))
        }
        val toggle = EditorUi.settingRow(this, R.string.keyboard_library_groups) {}.apply {
            text = displayName(group)
        }
        fun updateExpanded() {
            val expanded = group.id in expandedGroups
            if (expanded && members.childCount == 0) {
                val main = data.mainFor(group)
                val companions = data.companionsFor(group)
                for (role in listOf(KeyboardRole.CHINESE, KeyboardRole.ENGLISH, KeyboardRole.NUMBER, KeyboardRole.SYMBOL)) {
                    val currentId = if (role == KeyboardRole.CHINESE) main.id else companions.layoutId(role)
                    val current = data.layouts[currentId]
                    addGroupMember(members, role, memberName(data, currentId), current) {
                        chooseGroupMember(data, layouts, group.id, role, currentId)
                    }
                }
            }
            members.isVisible = expanded
            toggle.setIconResource(if (expanded) R.drawable.ic_baseline_expand_less_24
                else R.drawable.ic_baseline_expand_more_24)
            ViewCompat.setStateDescription(toggle, getString(if (expanded) R.string.layout_editor_settings_expanded
                else R.string.layout_editor_settings_collapsed))
        }
        toggle.setOnClickListener {
            if (!busy) {
                if (!expandedGroups.add(group.id)) expandedGroups.remove(group.id)
                updateExpanded()
            }
        }
        tree.addView(toggle, LinearLayout.LayoutParams(-1, -2))
        tree.addView(members, LinearLayout.LayoutParams(-1, -2))
        updateExpanded()
        return EditorUi.card(this, tree).apply { radius = dp(20).toFloat() }
    }

    private fun addGroupMember(
        members: LinearLayout, role: KeyboardRole, name: String, editable: KeyboardLayoutDefinition?,
        onReplace: () -> Unit,
    ) {
        val roleLabel = getString(EditorUi.keyboardRoleLabel(role))
        val replace = EditorUi.button(this, R.string.keyboard_library_change_member) {
            if (!busy) onReplace()
        }.apply {
            minWidth = 0
            minimumWidth = 0
            setPaddingRelative(dp(8), paddingTop, dp(8), paddingBottom)
            contentDescription = getString(R.string.keyboard_library_change_named_member, roleLabel, name)
        }
        val labels = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            addView(TextView(context).apply {
                text = roleLabel
                textSize = 13f
                setTextColor(context.settingsColor(com.google.android.material.R.attr.colorOnSurfaceVariant))
            })
            addView(TextView(context).apply {
                text = name
                textSize = 16f
                setPaddingRelative(0, dp(3), 0, dp(3))
            })
        }
        members.addView(LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setPaddingRelative(0, dp(4), 0, dp(4))
            addView(labels, LinearLayout.LayoutParams(0, -2, 1f))
            addView(replace, LinearLayout.LayoutParams(-2, -2))
            if (editable != null) {
                addView(EditorUi.icon(context, R.drawable.ic_baseline_edit_24, R.string.text_keyboard_layout_manage_edit) {
                    if (!busy) openEditor(editable.id, false)
                }.apply {
                    contentDescription = getString(R.string.keyboard_library_edit_named, displayName(editable))
                })
            }
        })
    }

    private fun memberName(data: KeyboardLayoutCatalog, id: String): String =
        data.layouts[id]?.let(::displayName) ?: getString(
            if (id == BuiltinLayoutCatalog.SYMBOL_PICKER_ID) R.string.keyboard_library_default_symbol_picker
            else R.string.default_
        )

    private fun chooseGroupMember(
        data: KeyboardLayoutCatalog,
        layouts: List<KeyboardLayoutDefinition>,
        groupId: String,
        role: KeyboardRole,
        currentId: String,
    ) {
        val defaultId = if (role == KeyboardRole.CHINESE) groupId else BuiltinLayoutCatalog.defaultId(role)
        val ids = listOf(defaultId) + layouts.filter { it.role == role && it.id != defaultId }.map { it.id }
        val current = data.layouts[currentId]
        val labels = ids.map { id ->
            val name = memberName(data, id)
            if (id == defaultId) getString(R.string.rime_schema_keyboard_default, name) else name
        }
        val createLabel = getString(if (current == null) R.string.keyboard_library_new_and_bind
            else R.string.keyboard_library_copy_and_bind)
        val title = getString(R.string.keyboard_library_change_member_title, getString(EditorUi.keyboardRoleLabel(role)))
        showSettingsChoices(this, labels + createLabel, ids.indexOf(currentId), title = title, revealSelected = true) { index ->
            when (val selected = ids.getOrNull(index)) {
                null -> if (current == null) openBlankEditor(role = role, bindToGroup = groupId)
                    else openEditor(current.id, copy = true, bindToGroup = groupId)
                currentId -> Unit
                else -> work(R.string.keyboard_library_group_saved) {
                    KeyboardLibraryStore.bindGroupMember(groupId, role, selected)
                }
            }
        }
    }

    private fun displayName(layout: KeyboardLayoutDefinition) =
        if (layout.alias.isBlank()) layout.name else "${layout.name} · ${layout.alias}"

    private fun layoutActions(layout: KeyboardLayoutDefinition) {
        val actions = mutableListOf<Pair<String, () -> Unit>>()
        actions += getString(R.string.text_keyboard_layout_manage_edit) to { openEditor(layout.id, false) }
        actions += getString(R.string.keyboard_library_copy) to { openEditor(layout.id, true) }
        if (!layout.id.startsWith("builtin-")) actions += getString(R.string.keyboard_library_delete) to {
            MaterialAlertDialogBuilder(this).setTitle(R.string.keyboard_library_delete)
                .setMessage(layout.name).setNegativeButton(android.R.string.cancel, null)
                .setPositiveButton(android.R.string.ok) { _, _ ->
                    work { KeyboardLibraryStore.deleteLayout(layout.id) }
                }.show()
        }
        showSettingsChoices(this, actions.map { it.first }, selected = -1, title = layout.name) { index ->
            actions[index].second()
        }
    }

    private fun chooseCreationSource(layouts: List<KeyboardLayoutDefinition>, asGroup: Boolean) {
        val templates = if (asGroup) {
            layouts.filter { it.role == KeyboardRole.CHINESE }.sortedBy { it.isGroup }
        } else layouts
        val choices = listOf(getString(R.string.keyboard_library_create_blank)) + templates.map {
            val name = displayName(it)
            if (!asGroup || it.isGroup) getString(R.string.keyboard_library_copy_named, name) else name
        }
        val title = if (asGroup) R.string.keyboard_library_new_group else R.string.keyboard_library_new_layout
        showSettingsChoices(this, choices, selected = -1, title = getString(title)) { index ->
            val template = templates.getOrNull(index - 1)
            when {
                template == null -> openBlankEditor(asGroup = asGroup)
                !asGroup || template.isGroup -> openEditor(template.id, copy = true, asGroup = asGroup)
                else -> {
                    expandedGroups.add(template.id)
                    work(R.string.keyboard_library_group_saved) {
                        KeyboardLibraryStore.updateCompanions(template.id) { it ?: KeyboardCompanions() }
                    }
                }
            }
        }
    }

    private fun openBlankEditor(
        asGroup: Boolean = false,
        role: KeyboardRole = KeyboardRole.CHINESE,
        bindToGroup: String? = null,
    ) {
        startActivity(Intent(this, TextKeyboardLayoutEditorActivity::class.java).apply {
            putExtra(TextKeyboardLayoutEditorActivity.EXTRA_LIBRARY_BLANK, true)
            putExtra(TextKeyboardLayoutEditorActivity.EXTRA_LIBRARY_CREATE_GROUP, asGroup)
            putExtra(TextKeyboardLayoutEditorActivity.EXTRA_LIBRARY_ROLE, role.name)
            putExtra(TextKeyboardLayoutEditorActivity.EXTRA_LIBRARY_BIND_TO_GROUP, bindToGroup)
        })
    }

    private fun openEditor(id: String, copy: Boolean, asGroup: Boolean = false, bindToGroup: String? = null) {
        startActivity(Intent(this, TextKeyboardLayoutEditorActivity::class.java).apply {
            putExtra(TextKeyboardLayoutEditorActivity.EXTRA_LIBRARY_LAYOUT_ID, id)
            putExtra(TextKeyboardLayoutEditorActivity.EXTRA_LIBRARY_COPY, copy)
            putExtra(TextKeyboardLayoutEditorActivity.EXTRA_LIBRARY_CREATE_GROUP, asGroup)
            putExtra(TextKeyboardLayoutEditorActivity.EXTRA_LIBRARY_BIND_TO_GROUP, bindToGroup)
        })
    }

    private fun importLegacy(profiles: List<String>) {
        SettingsEditorPageBuilder(this).setTitle(R.string.keyboard_library_import_legacy)
            .setItems(profiles.toTypedArray()) { _, index ->
                val name = profiles[index]
                work {
                    val file = requireNotNull(UserConfigFiles.textKeyboardLayoutJson(name))
                    val root = UserJsonConfigStore.parser.parseToJsonElement(
                        UserJsonConfigStore.stripLineComments(file.readText())).jsonObject
                    KeyboardLibraryStore.importLegacy(name, root)
                }
            }.show()
    }

    private companion object {
        const val STATE_EXPANDED_GROUPS = "expanded_keyboard_groups"
    }
}
