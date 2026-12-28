/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 * SPDX-FileCopyrightText: 2021-2023 Fcitx5 for Android Contributors
 */
package org.fcitx.fcitx5.android.input.config

import kotlinx.serialization.SerialName
import kotlinx.serialization.Serializable
import org.fcitx.fcitx5.android.input.keyboard.MacroStep

/**
 * Represents a configurable button on Kawaii Bar or Status Area.
 */
@Serializable
data class ConfigurableButton(
    /**
     * Unique identifier for the button action.
     * Examples: "undo", "redo", "cursor_move", "floating_toggle", "clipboard", "theme_toggle",
     *           "language_switch", "theme", "input_method_options", "reload_config", "virtual_keyboard", "one_handed_keyboard"
     */
    @SerialName("id")
    val id: String,
    
    /**
     * Optional: Icon resource name (without extension) to use for this button.
     * Prefix with "file:" to load from file path.
     * If null, uses default icon for the action.
     * Examples: "ic_baseline_undo_24", "ic_clipboard", "file:my_icon.png"
     */
    @SerialName("icon")
    val icon: String? = null,

    /**
     * Legacy field retained when reading/writing older button configs. Schema-cycle globe
     * buttons no longer have an ASCII-specific icon; this value is preserved but ignored.
     * Same format as [icon]: resource name, or "file:" prefixed path.
     */
    @SerialName("iconAscii")
    val iconAscii: String? = null,
    
    /**
     * Optional: Custom label for accessibility/content description.
     * If null, uses default label for the action.
     */
    @SerialName("label")
    val label: String? = null,

    /**
     * Optional: Custom text/emoji to display on the button instead of icon.
     * When non-null, takes priority over icon drawable.
     * Examples: "✂️", "Aa", "剪"
     */
    @SerialName("text")
    val text: String? = null,
    
    /**
     * Optional: Long press action, if different from short press.
     * For buttons that support different long-press behavior.
     * Examples: "floating_menu" (for floating_toggle long press)
     */
    @SerialName("longPressAction")
    val longPressAction: String? = null,

    /**
     * Optional: Macro steps for user-defined buttons.
     * When non-null and non-empty, executes these steps instead of looking up [ButtonAction.fromId].
     */
    @SerialName("macroSteps")
    val macroSteps: List<MacroStep>? = null
)

/**
 * Unified configuration for both Kawaii Bar and Status Area buttons layout.
 * Stored in a single JSON file for easier management.
 */
@Serializable
data class ButtonsLayoutConfig(
    /**
     * List of buttons to display on Kawaii Bar, in order.
     * Maximum 6 buttons recommended for visual balance.
     * The Status Area is opened by the fixed left-side button and should not be added here.
     */
    @SerialName("kawaiiBarButtons")
    val kawaiiBarButtons: List<ConfigurableButton>,

    /**
     * List of buttons to display in Status Area, in order.
     * Displayed in a 4-column grid layout.
     * Redundant legacy entries are removed when displaying this list.
     */
    @SerialName("statusAreaButtons")
    val statusAreaButtons: List<ConfigurableButton>,

    /**
     * Configuration for the Status Area button.
     * Always present on the left side of the idle bar and opens additional settings.
     * Supports custom icon, text, and label.
     */
    @SerialName("toolbarToggleButton")
    val toolbarToggleButton: ConfigurableButton = ConfigurableButton("toolbar_toggle"),

    /**
     * Configuration for the hide keyboard button.
     * Always present on the right side of the idle bar.
     * Supports custom icon, text, and label.
     */
    @SerialName("hideKeyboardButton")
    val hideKeyboardButton: ConfigurableButton = ConfigurableButton("hide_keyboard"),

    /** Version of the launcher defaults stored in this layout. */
    val statusAreaVersion: Int = 0
) {
    companion object {
        const val STATUS_AREA_VERSION = 2

        /**
         * Default unified button configuration.
         */
        fun default(): ButtonsLayoutConfig = ButtonsLayoutConfig(
            kawaiiBarButtons = listOf(
                ConfigurableButton("emoji"),
                ConfigurableButton("undo"),
                ConfigurableButton("redo"),
                ConfigurableButton("cursor_move"),
                ConfigurableButton("floating_toggle"),
                ConfigurableButton("clipboard")
            ),
            statusAreaButtons = listOf(
                ConfigurableButton("theme_toggle"),
                ConfigurableButton("one_handed_keyboard"),
                ConfigurableButton("rime_sync"),
                ConfigurableButton("reload_config")
            ),
            statusAreaVersion = STATUS_AREA_VERSION
        )
    }
}

private val previousToolbarDefaults = listOf(
    "undo", "redo", "cursor_move", "floating_toggle", "clipboard", "theme_toggle"
).map { ConfigurableButton(it) }

/** Removed from the expanded menu, but their old action IDs remain executable by saved macros. */
internal val retiredStatusAreaButtonIds = setOf("input_method_options", "virtual_keyboard", "icon_theme")

private val previousStatusDefaults = listOf(
    "theme", "one_handed_keyboard", "rime_sync", "reload_config"
).map { ConfigurableButton(it) }

/** Update only untouched defaults from an older configuration. */
fun ButtonsLayoutConfig.displayedKawaiiBarButtons(): List<ConfigurableButton> {
    val buttons = kawaiiBarButtons.filterNot { it.id == "more" || it.id == "voice_input" }
    return if (statusAreaVersion < ButtonsLayoutConfig.STATUS_AREA_VERSION && buttons == previousToolbarDefaults) {
        ButtonsLayoutConfig.default().kawaiiBarButtons
    } else {
        buttons
    }
}

/**
 * Upgrade the default menu on read. User-added controls keep their order and presentation.
 */
fun ButtonsLayoutConfig.displayedStatusAreaButtons(): List<ConfigurableButton> {
    var buttons = statusAreaButtons.filterNot { it.id == "voice_input" || it.id in retiredStatusAreaButtonIds }
        .distinctBy { it.id }
    if (statusAreaVersion >= ButtonsLayoutConfig.STATUS_AREA_VERSION) return buttons

    // Version 0 stored its synchronization entry in the scheme menu.
    if (statusAreaVersion == 0 && (kawaiiBarButtons + buttons).none { it.id == "rime_sync" }) {
        val previousDefault = statusAreaButtons.filterNot { it.id == "input_method_options" }.map { it.id }
        if (previousDefault == listOf("theme", "icon_theme", "reload_config", "virtual_keyboard", "one_handed_keyboard") ||
            previousDefault == listOf("theme", "reload_config", "virtual_keyboard", "one_handed_keyboard")
        ) {
            val byId = buttons.associateBy { it.id }
            buttons = previousStatusDefaults.map { byId[it.id] ?: it }
        } else {
            val deployIndex = buttons.indexOfFirst { it.id == "reload_config" }
            buttons = buttons.toMutableList().apply {
                add(if (deployIndex >= 0) deployIndex else size, ConfigurableButton("rime_sync"))
            }
        }
    }
    return if (buttons == previousStatusDefaults) ButtonsLayoutConfig.default().statusAreaButtons else buttons
}

/**
 * Configuration for Kawaii Bar buttons layout.
 * @deprecated Use [ButtonsLayoutConfig] instead
 */
@Deprecated("Use ButtonsLayoutConfig instead", ReplaceWith("ButtonsLayoutConfig"))
@Serializable
data class KawaiiBarButtonsConfig(
    /**
     * List of buttons to display on Kawaii Bar, in order.
     * Maximum 6 buttons recommended for visual balance.
     */
    @SerialName("buttons")
    val buttons: List<ConfigurableButton>
) {
    companion object {
        /**
         * Default Kawaii Bar button configuration.
         * The Status Area is opened by the fixed left-side button and is not part of this default config.
         */
        @Deprecated("Use ButtonsLayoutConfig.default() instead")
        @Suppress("DEPRECATION")
        fun default(): KawaiiBarButtonsConfig = KawaiiBarButtonsConfig(
            buttons = listOf(
                ConfigurableButton("undo"),
                ConfigurableButton("redo"),
                ConfigurableButton("cursor_move"),
                ConfigurableButton("floating_toggle"),
                ConfigurableButton("clipboard")
            )
        )
    }
}

/**
 * Configuration for Status Area buttons layout.
 * @deprecated Use [ButtonsLayoutConfig] instead
 */
@Deprecated("Use ButtonsLayoutConfig instead", ReplaceWith("ButtonsLayoutConfig"))
@Serializable
data class StatusAreaButtonsConfig(
    /**
     * List of buttons to display in Status Area, in order.
     * Displayed in a 4-column grid layout.
     */
    @SerialName("buttons")
    val buttons: List<ConfigurableButton>
) {
    companion object {
        /**
         * Default Status Area button configuration.
         */
        @Deprecated("Use ButtonsLayoutConfig.default() instead")
        @Suppress("DEPRECATION")
        fun default(): StatusAreaButtonsConfig = StatusAreaButtonsConfig(
            buttons = ButtonsLayoutConfig.default().statusAreaButtons
        )
    }
}
