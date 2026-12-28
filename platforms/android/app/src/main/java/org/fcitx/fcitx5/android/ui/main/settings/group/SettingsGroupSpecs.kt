/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 * SPDX-FileCopyrightText: Copyright 2026 Fcitx5 for Android Contributors
 */

package org.fcitx.fcitx5.android.ui.main.settings.group

import android.app.Activity
import android.content.Context
import androidx.annotation.DrawableRes
import androidx.annotation.StringRes
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.ui.main.settings.SettingsRoute
import org.fcitx.fcitx5.android.ui.main.settings.behavior.KeyboardGroupFragment
import org.fcitx.fcitx5.android.ui.main.settings.voice.JsVoicePluginsActivity

/** 分组内一条目的跳转目标。 */
sealed interface SettingsGroupAction {
    data class Route(val route: SettingsRoute) : SettingsGroupAction
    data class Launch(val activityClass: Class<out Activity>) : SettingsGroupAction
}

/** 分组内一条设置入口。 */
data class SettingsGroupEntry(
    @StringRes val title: Int,
    @DrawableRes val icon: Int,
    @StringRes val summary: Int? = null,
    val action: SettingsGroupAction,
    @StringRes val sectionTitle: Int? = null,
    val singleLineSummary: Boolean = false
) {
    companion object {
        fun route(
            @StringRes title: Int,
            @DrawableRes icon: Int,
            route: SettingsRoute,
            @StringRes summary: Int? = null,
            @StringRes sectionTitle: Int? = null,
            singleLineSummary: Boolean = false
        ) = SettingsGroupEntry(title, icon, summary, SettingsGroupAction.Route(route), sectionTitle,
            singleLineSummary)

        fun activity(
            @StringRes title: Int,
            @DrawableRes icon: Int,
            activityClass: Class<out Activity>,
            @StringRes summary: Int? = null,
            @StringRes sectionTitle: Int? = null,
            singleLineSummary: Boolean = false
        ) = SettingsGroupEntry(title, icon, summary, SettingsGroupAction.Launch(activityClass),
            sectionTitle, singleLineSummary)
    }
}

/**
 * 设置首页的一级分组。
 *
 * 设计说明：分组页用**一张规格表 + 一个通用 Fragment** 实现，而不是为每个分组
 * 各写一个 Fragment——通用入口按规格表渲染；输入与候选的原生选项和密码框开关
 * 直接追加在同一页，不再额外增加一级设置页面。
 *
 * 分组成立的标准是「用户想调某样东西时会怎么找」，而不是「代码里存在哪个类」。
 * 注意「键盘」一组没有出现在这里：它直接复用既有的 VirtualKeyboard 页
 * （那边已是五个子分组的列表），另建一个分组页只会产生两个重复入口。
 */
data class SettingsGroupSpec(
    val id: String,
    @StringRes val title: Int,
    @StringRes val summary: Int,
    @DrawableRes val icon: Int,
    /** 条目在页面上的显示顺序。需要 Context 是因为 rime 配置页的标题要参与路由参数。 */
    val entries: (Context) -> List<SettingsGroupEntry>
)

object SettingsGroupSpecs {

    const val ID_INPUT = "input"
    const val ID_CONVENIENCE = "convenience"

    private val all: List<SettingsGroupSpec> = listOf(
        SettingsGroupSpec(
            id = ID_INPUT,
            title = R.string.settings_group_input,
            summary = R.string.settings_group_input_summary,
            icon = R.drawable.ic_status_rime,
            entries = {
                listOf(
                    // 候选栏样式与候选窗口同属「候选」族，两处都留在本组；
                    // 键盘页不再重复挂这一项（同一目标两条路径会让用户怀疑哪个是真的）。
                    SettingsGroupEntry.route(
                        R.string.keyboard_category_candidate,
                        R.drawable.ic_baseline_list_alt_24,
                        SettingsRoute.KeyboardGroup(KeyboardGroupFragment.GROUP_CANDIDATE)
                    ),
                    SettingsGroupEntry.route(
                        R.string.candidates_window,
                        R.drawable.ic_baseline_tune_24,
                        SettingsRoute.CandidatesWindow
                    ),
                    SettingsGroupEntry.route(
                        R.string.code_choice_settings,
                        R.drawable.ic_baseline_filter_list_24,
                        SettingsRoute.CodeChoices
                    ),
                    SettingsGroupEntry.route(
                        R.string.keyboard_category_voice,
                        R.drawable.ic_baseline_keyboard_voice_24,
                        SettingsRoute.KeyboardGroup(KeyboardGroupFragment.GROUP_VOICE)
                    )
                )
            }
        ),

        SettingsGroupSpec(
            id = ID_CONVENIENCE,
            title = R.string.settings_group_convenience,
            summary = R.string.settings_group_convenience_summary,
            icon = R.drawable.ic_clipboard,
            entries = {
                listOf(
                    SettingsGroupEntry.route(
                        R.string.clipboard,
                        R.drawable.ic_clipboard,
                        SettingsRoute.Clipboard
                    ),
                    SettingsGroupEntry.route(
                        R.string.text_editing,
                        R.drawable.ic_cursor_move,
                        SettingsRoute.TextEditing
                    ),
                    SettingsGroupEntry.activity(
                        R.string.js_voice_plugins_title,
                        R.drawable.ic_baseline_extension_24,
                        JsVoicePluginsActivity::class.java,
                        R.string.js_voice_plugins_summary
                    ),
                    SettingsGroupEntry.activity(
                        R.string.stats_title,
                        R.drawable.ic_baseline_list_alt_24,
                        org.fcitx.fcitx5.android.ui.main.stats.InputStatsActivity::class.java,
                        R.string.stats_summary
                    )
                )
            }
        )
    )

    fun find(id: String): SettingsGroupSpec? = all.firstOrNull { it.id == id }
}
