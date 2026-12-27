/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 * SPDX-FileCopyrightText: Copyright 2021-2026 Fcitx5 for Android Contributors
 */
package org.fcitx.fcitx5.android.ui.main

import android.content.Context
import android.content.Intent
import android.os.Bundle
import android.text.TextUtils
import android.view.View
import android.view.ViewGroup
import android.widget.TextView
import androidx.activity.OnBackPressedCallback
import androidx.annotation.DrawableRes
import androidx.annotation.StringRes
import androidx.coordinatorlayout.widget.CoordinatorLayout
import androidx.core.view.ViewCompat
import androidx.core.view.isVisible
import androidx.core.view.marginBottom
import androidx.fragment.app.activityViewModels
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.lifecycleScope
import androidx.lifecycle.repeatOnLifecycle
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.launch
import org.fcitx.fcitx5.android.core.FcitxLifecycle
import org.fcitx.fcitx5.android.data.BundledWanxiang
import org.fcitx.fcitx5.android.ui.main.settings.im.RimeImportActivity
import org.fcitx.fcitx5.android.ui.main.settings.im.RimeUserDictionariesActivity
import timber.log.Timber
import androidx.preference.Preference
import androidx.preference.PreferenceCategory
import androidx.preference.PreferenceGroup
import androidx.preference.PreferenceViewHolder
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.databinding.SettingsHomeRimeActionsBinding
import org.fcitx.fcitx5.android.ui.common.PaddingPreferenceFragment
import org.fcitx.fcitx5.android.ui.main.settings.SettingsRoute
import org.fcitx.fcitx5.android.ui.main.update.UpdateRepository
import org.fcitx.fcitx5.android.ui.main.settings.behavior.KeyboardGroupFragment
import org.fcitx.fcitx5.android.ui.main.settings.group.SettingsGroupSpecs
import org.fcitx.fcitx5.android.ui.main.settings.search.SettingsSearchEntry
import org.fcitx.fcitx5.android.ui.main.settings.search.SettingsSearchIndex
import org.fcitx.fcitx5.android.ui.main.settings.search.SettingsSearchPreference
import org.fcitx.fcitx5.android.utils.addCategory
import org.fcitx.fcitx5.android.utils.addPreference
import org.fcitx.fcitx5.android.utils.applyNavBarInsetsBottomPadding
import org.fcitx.fcitx5.android.utils.navigateWithAnim
import org.fcitx.fcitx5.android.utils.setup
import splitties.dimensions.dp

/**
 * 设置首页。
 *
 * 结构：顶部常驻搜索框与日常调整、按需进入两个分类。
 * 分组理由见 [SettingsGroupSpecs]。
 */
class MainFragment : PaddingPreferenceFragment() {

    private val viewModel: MainViewModel by activityViewModels()
    private var rimeActions: SettingsHomeRimeActionsBinding? = null

    /** 常驻列表首项的搜索输入框。 */
    private lateinit var searchPreference: SettingsSearchPreference
    private lateinit var bundledNotice: Preference
    private lateinit var about: SettingsHomeAboutPreference
    private var bundledIdentity: String? = null

    /**
     * 常规条目（含分类本身与其全部子项）。
     *
     * 搜索时逐条 `isVisible = false`，而**不是**增删 Preference：增删会触发整份
     * 列表重新绑定，正在输入的 EditText 有丢焦点、软键盘收起的风险。逐条改
     * 可见性则不改变列表结构，输入框的 ViewHolder 原样保留。
     *
     * 之所以连分类和子项一起收，是因为不依赖「隐藏 PreferenceGroup 会自动隐藏
     * 其子项」这一未在文档中承诺的行为。
     */
    private val normalPreferences = mutableListOf<Preference>()

    /** 有查询时显示的结果分类。 */
    private lateinit var resultCategory: PreferenceCategory

    /** 静态目录缓存，避免每敲一个字重建约 90 条 data class。 */
    private var searchEntries: List<SettingsSearchEntry> = emptyList()
    private val resultPreferences = mutableMapOf<SettingsSearchEntry, Preference>()

    /** 搜索状态下的返回键拦截，见 [setupSearchBackHandling]。 */
    private var searchBackCallback: OnBackPressedCallback? = null

    override fun onViewCreated(
        view: View, savedInstanceState: Bundle?
    ) {
        super.onViewCreated(view, savedInstanceState)
        setupSearchBackHandling()
        setupRimeActions(view)
        val app = requireContext().applicationContext
        viewLifecycleOwner.lifecycleScope.launch {
            viewLifecycleOwner.repeatOnLifecycle(Lifecycle.State.RESUMED) {
                try {
                    about.showRelease(UpdateRepository.fetchLatestRelease(app))
                } catch (e: CancellationException) {
                    throw e
                } catch (e: Exception) {
                    Timber.w(e, "Unable to check for an Android update")
                }
            }
        }
        val preparing = view.findViewById<View>(R.id.settings_preparing_data)
        val states = viewModel.fcitx.lifecycleState ?: return
        viewLifecycleOwner.lifecycleScope.launch {
            viewLifecycleOwner.repeatOnLifecycle(Lifecycle.State.RESUMED) {
                states.collectLatest { state ->
                    refreshRimeActions()
                    preparing?.visibility = if (state == FcitxLifecycle.State.STARTING) View.VISIBLE else View.GONE
                    bundledIdentity = null
                    refreshBundledNotice()
                    if (state != FcitxLifecycle.State.READY) return@collectLatest
                    try {
                        val result = viewModel.fcitx.runOnReady {
                            if (isReady) getAddonSubConfig("rime", "bundled-wanxiang-update") else null
                        }
                        bundledIdentity = result?.findByName("Identity")?.value?.takeIf { it.isNotBlank() }
                        refreshBundledNotice()
                    } catch (e: CancellationException) {
                        throw e
                    } catch (e: Exception) {
                        Timber.w(e, "Unable to compare bundled scheme resources")
                    }
                }
            }
        }
    }

    private fun setupRimeActions(view: View) {
        val page = view.findViewById<CoordinatorLayout>(R.id.settings_page) ?: return
        val actions = SettingsHomeRimeActionsBinding.inflate(layoutInflater, page, true)
        rimeActions = actions
        SettingsHomeRimeActionStyle.apply(requireContext(), actions)
        actions.root.isVisible = !searchPreference.hasQuery
        actions.settingsRimeRedeploy.setOnClickListener {
            viewModel.requestRimeMaintenance(requireContext(), MainViewModel.RimeMaintenance.Deploy)
        }
        actions.settingsRimeSync.setOnClickListener {
            viewModel.requestRimeMaintenance(requireContext(), MainViewModel.RimeMaintenance.Sync)
        }

        val list = listView
        list.applyNavBarInsetsBottomPadding {
            if (actions.root.isVisible) actions.root.height + actions.root.marginBottom + list.context.dp(8) else 0
        }
        actions.root.addOnLayoutChangeListener { _, _, top, _, bottom, _, oldTop, _, oldBottom ->
            if (bottom - top != oldBottom - oldTop) ViewCompat.requestApplyInsets(list)
        }
        ViewCompat.requestApplyInsets(list)
        viewModel.rimeMaintenanceInProgress.observe(viewLifecycleOwner) { refreshRimeActions() }
        refreshRimeActions()
    }

    private fun refreshRimeActions() {
        val actions = rimeActions ?: return
        val running = viewModel.rimeMaintenanceInProgress.value
        val enabled = viewModel.canRunRimeMaintenance
        val deploying = running == MainViewModel.RimeMaintenance.Deploy ||
            running == MainViewModel.RimeMaintenance.CleanDeploy
        val syncing = running == MainViewModel.RimeMaintenance.Sync
        val deployLabel = getString(
            if (deploying) R.string.settings_home_action_deploying else R.string.settings_home_action_deploy
        )
        val syncLabel = getString(
            if (syncing) R.string.settings_home_action_syncing else R.string.settings_home_action_sync
        )
        actions.settingsRimeRedeployLabel.text = deployLabel
        actions.settingsRimeSyncLabel.text = syncLabel
        actions.settingsRimeRedeploy.apply {
            isEnabled = enabled
            alpha = if (enabled || deploying) 1f else 0.38f
            contentDescription = deployLabel
        }
        actions.settingsRimeSync.apply {
            isEnabled = enabled
            alpha = if (enabled || syncing) 1f else 0.38f
            contentDescription = syncLabel
        }
    }

    private fun attachRimeActions() {
        val actions = rimeActions ?: return
        val page = view?.findViewById<CoordinatorLayout>(R.id.settings_page) ?: return
        if (actions.root.parent !== page) {
            (actions.root.parent as? ViewGroup)?.removeView(actions.root)
            page.addView(actions.root)
        }
        actions.root.isVisible = !searchPreference.hasQuery
        ViewCompat.requestApplyInsets(listView)
    }

    private fun detachRimeActions() {
        val root = rimeActions?.root ?: return
        root.isVisible = false
        (root.parent as? ViewGroup)?.removeView(root)
        view?.let { ViewCompat.requestApplyInsets(listView) }
    }

    override fun onDestroyView() {
        detachRimeActions()
        rimeActions = null
        super.onDestroyView()
    }

    private fun refreshBundledNotice() {
        if (::bundledNotice.isInitialized) {
            bundledNotice.isVisible = bundledIdentity != null && !searchPreference.hasQuery
        }
    }

    /**
     * 有搜索结果时，返回键先「退出搜索」而不是退出应用。
     *
     * 为什么需要：搜索结果**不是独立页面**，只是本页的另一视图状态（靠 `isVisible`
     * 逐条切换，见 [onSearchQueryChanged]）。因此导航返回栈里 `SettingsRoute.Index`
     * 之上空无一物，返回键会一路走到兜底分支——左上角箭头走 `moveTaskToBack(false)`
     * （看起来像退出），系统返回键走 Activity 默认的 `finish()`。
     *
     * ⚠️ **为什么不用 `addCallback(viewLifecycleOwner, ...)` 就了事**：那个重载会按
     * owner 的生命周期自动启停（进入 STARTED 即启用），而我们要的启用条件是**更窄**的
     * 「本页在前台 **且** 确有查询」。两者一旦不等价就会出问题：无查询时
     * `hasEnabledCallbacks()` 也会为真，`MainActivity` 的工具栏监听因此改走
     * `onBackPressed()`，把原本的「最小化」变成 `finish()`——一个用户没预料到的行为变化。
     *
     * 所以这里**显式**控制 enabled，只在 [syncSearchBackCallback] 一处收口：
     * 「RESUMED 且 hasQuery」。其余时刻回调保持 disabled，原有返回语义完整保留。
     */
    private fun setupSearchBackHandling() {
        val callback = object : OnBackPressedCallback(false) {
            override fun handleOnBackPressed() {
                // 清空输入框 → textWatcher → onQueryChanged → 复原常规列表。
                searchPreference.clearQuery()
            }
        }
        requireActivity().onBackPressedDispatcher.addCallback(viewLifecycleOwner, callback)
        searchBackCallback = callback
    }

    /** 回调只在「本页在前台且确有查询」时启用，见 [setupSearchBackHandling]。 */
    private fun syncSearchBackCallback() {
        searchBackCallback?.isEnabled = isResumed && searchPreference.hasQuery
    }

    override fun onResume() {
        super.onResume()
        attachRimeActions()
        syncSearchBackCallback()
    }

    override fun onPause() {
        // 悬浮操作只属于设置首页；离开首页时先从页面层级摘除。
        detachRimeActions()
        // 离开本页（进子页面或退到后台）立刻交还返回键。
        searchBackCallback?.isEnabled = false
        super.onPause()
    }

    private fun PreferenceCategory.addDestinationPreference(
        @StringRes title: Int,
        @DrawableRes icon: Int,
        route: SettingsRoute,
        @StringRes summary: Int? = null
    ): Preference = object : Preference(requireContext()) {
        override fun onBindViewHolder(holder: PreferenceViewHolder) {
            super.onBindViewHolder(holder)
            (holder.findViewById(android.R.id.summary) as? TextView)?.apply {
                maxLines = 2
                ellipsize = TextUtils.TruncateAt.END
            }
        }
    }.apply {
        setup(getString(title), summary?.let { getString(it) }, icon) {
            navigateWithAnim(route)
        }
        widgetLayoutResource = R.layout.preference_settings_navigation
    }.also {
        addPreference(it)
    }

    override fun onCreatePreferences(savedInstanceState: Bundle?, rootKey: String?) {
        searchEntries = SettingsSearchIndex.entries(requireContext())

        preferenceScreen = preferenceManager.createPreferenceScreen(requireContext()).apply {
            // 搜索框常驻第 0 项
            searchPreference = SettingsSearchPreference(context).apply {
                onQueryChanged = ::onSearchQueryChanged
            }
            addPreference(searchPreference)
            bundledNotice = object : Preference(context) {
                override fun onBindViewHolder(holder: PreferenceViewHolder) {
                    super.onBindViewHolder(holder)
                    requireNotNull(holder.findViewById(R.id.bundled_notice_update)).setOnClickListener {
                        startActivity(Intent(requireContext(), RimeImportActivity::class.java)
                            .putExtra(RimeImportActivity.EXTRA_BUNDLED_WANXIANG, true))
                    }
                    requireNotNull(holder.findViewById(R.id.bundled_notice_close)).setOnClickListener {
                        bundledIdentity?.let { BundledWanxiang.ignoreDifference(requireContext(), it) }
                        bundledIdentity = null
                        refreshBundledNotice()
                    }
                }
            }.apply {
                key = "bundled_scheme_notice"
                isPersistent = false
                isSelectable = false
                isVisible = false
                layoutResource = R.layout.preference_bundled_scheme_notice
            }
            addPreference(bundledNotice)

            // 中州韵引擎整块前置：引擎/方案/输入类型的切换是配置输入法的第一步，
            // 放在「日常调整」之后容易被当成日常项。
            addCategory(getString(R.string.settings_home_category_rime_engine)) {
                addDestinationPreference(
                    R.string.rime_schema_selector_title,
                    R.drawable.ic_settings_line_keyboard,
                    SettingsRoute.MultiSelect(getString(R.string.rime_schema_selector_title),
                        "rime", "schema-selector", "Items", 1),
                    R.string.settings_home_input_schemes_summary
                )
                addPreference(Preference(context).apply {
                    key = "rime_resource_imports"
                    isPersistent = false
                    setup(getString(R.string.rime_resource_imports), getString(R.string.rime_resource_imports_summary),
                        R.drawable.ic_settings_line_database) {
                        startActivity(Intent(requireContext(), org.fcitx.fcitx5.android.ui.main.settings.im.RimeResourceImportsActivity::class.java))
                    }
                    widgetLayoutResource = R.layout.preference_settings_navigation
                })
                addPreference(Preference(context).apply {
                    key = "rime_user_dictionaries"
                    isPersistent = false
                    setup(getString(R.string.user_dictionaries), getString(R.string.user_dictionaries_summary),
                        R.drawable.ic_settings_line_database) {
                        startActivity(Intent(requireContext(), RimeUserDictionariesActivity::class.java))
                    }
                    widgetLayoutResource = R.layout.preference_settings_navigation
                })
                addDestinationPreference(
                    R.string.settings_rime_section_data,
                    R.drawable.ic_settings_folder_manage,
                    SettingsRoute.InputMethodConfig(getString(R.string.settings_rime_section_data), "rime"),
                    R.string.rime_data_management_summary
                )
                addDestinationPreference(
                    R.string.wanxiang_group,
                    R.drawable.ic_baseline_sync_24,
                    SettingsRoute.RimeSchemeUpdates,
                    R.string.settings_home_rime_scheme_updates_summary
                )
                addPreference(Preference(context).apply {
                    key = "rime_engine_variants"
                    isPersistent = false
                    setup(getString(R.string.rime_engine_variants_title),
                        getString(R.string.rime_engine_variants_summary),
                        R.drawable.ic_baseline_code_24) {
                        startActivity(Intent(requireContext(), org.fcitx.fcitx5.android.ui.main.settings.im.RimeEngineManagerActivity::class.java))
                    }
                    widgetLayoutResource = R.layout.preference_settings_navigation
                })
            }

            addCategory(getString(R.string.settings_home_category_daily)) {
                addDestinationPreference(
                    R.string.settings_group_input,
                    R.drawable.ic_settings_line_list,
                    SettingsRoute.SettingsGroup(SettingsGroupSpecs.ID_INPUT),
                    R.string.settings_group_input_summary
                )
                addDestinationPreference(
                    R.string.keyboard_category_voice,
                    R.drawable.ic_baseline_keyboard_voice_24,
                    SettingsRoute.KeyboardGroup(KeyboardGroupFragment.GROUP_VOICE),
                    R.string.offline_voice_settings_summary
                )
                // 键盘直接复用既有的「虚拟键盘」页——那边已有独立的设置列表，
                // 再套一层分组页只会多一次点击、多一个重复入口。
                addDestinationPreference(
                    R.string.theme,
                    R.drawable.ic_baseline_palette_24,
                    SettingsRoute.Theme,
                    R.string.settings_group_appearance_summary
                )
                addDestinationPreference(
                    R.string.virtual_keyboard,
                    R.drawable.ic_baseline_keyboard_24,
                    SettingsRoute.VirtualKeyboard,
                    R.string.settings_group_keyboard_summary
                )
                addDestinationPreference(
                    R.string.keyboard_category_editors,
                    R.drawable.ic_baseline_edit_24,
                    SettingsRoute.KeyboardGroup(KeyboardGroupFragment.GROUP_EDITORS),
                    R.string.settings_group_keyboard_layout_summary
                )
                addDestinationPreference(
                    R.string.emoji_and_symbols,
                    R.drawable.ic_baseline_emoji_symbols_24,
                    SettingsRoute.Symbol
                )
                addDestinationPreference(
                    R.string.settings_group_convenience,
                    R.drawable.ic_clipboard,
                    SettingsRoute.SettingsGroup(SettingsGroupSpecs.ID_CONVENIENCE),
                    R.string.settings_group_convenience_summary
                )
            }

            addCategory(getString(R.string.settings_home_category_more)) {
                addDestinationPreference(
                    R.string.settings_ui_appearance,
                    R.drawable.ic_settings_line_sliders,
                    SettingsRoute.SettingsUiAppearance,
                    R.string.settings_ui_appearance_summary
                )
                // 数据与备份从「高级」拆出：导入导出是用户主动执行的独立任务，
                // 与「兼容性开关」这种一次性配置混在一页里互相干扰。
                addDestinationPreference(
                    R.string.settings_group_data,
                    R.drawable.ic_settings_line_database,
                    SettingsRoute.DataBackup,
                    R.string.settings_group_data_summary
                )
                addDestinationPreference(
                    R.string.settings_group_advanced,
                    R.drawable.ic_settings_line_sliders,
                    SettingsRoute.Advanced,
                    R.string.settings_group_advanced_summary
                )
                about = SettingsHomeAboutPreference(context) { navigateWithAnim(SettingsRoute.About) }
                addPreference(about)
            }

            // 结果分类：仅在有查询时可见，条目在每次查询时重建。
            resultCategory = PreferenceCategory(context).apply {
                isVisible = false
                isIconSpaceReserved = false
            }
            addPreference(resultCategory)

            normalPreferences.clear()
            collectNormalPreferences(this)
        }
    }

    /** 递归收集常规条目（跳过搜索框与结果分类）。 */
    private fun collectNormalPreferences(group: PreferenceGroup) {
        for (i in 0 until group.preferenceCount) {
            val pref = group.getPreference(i)
            if (pref === searchPreference || pref === resultCategory || pref === bundledNotice) continue
            normalPreferences += pref
            if (pref is PreferenceGroup) collectNormalPreferences(pref)
        }
    }

    /**
     * 查询变化：有查询则只显示结果分类，无查询则复原。
     */
    private fun onSearchQueryChanged(query: String) {
        if (!::resultCategory.isInitialized) return
        val ctx = requireContext()
        val searching = query.isNotBlank()

        // 有查询才让返回键拦截生效，见 [setupSearchBackHandling]。
        syncSearchBackCallback()
        rimeActions?.root?.let {
            it.isVisible = !searching
            ViewCompat.requestApplyInsets(listView)
        }

        normalPreferences.forEach { it.isVisible = !searching }
        refreshBundledNotice()
        resultCategory.isVisible = searching
        if (!searching) return

        val results = SettingsSearchIndex.filter(ctx, searchEntries, query)
        val wanted = results.toSet()
        resultPreferences.forEach { (entry, preference) ->
            if (entry !in wanted) resultCategory.removePreference(preference)
        }
        resultCategory.title = if (results.isEmpty()) {
            ctx.getString(R.string.settings_search_no_result)
        } else {
            ctx.getString(R.string.settings_search_result_count, results.size)
        }
        results.forEachIndexed { index, entry ->
            val preference = resultPreferences.getOrPut(entry) {
                buildResultPreference(ctx, searchEntries.indexOf(entry), entry)
            }
            preference.order = index
            if (preference.parent !== resultCategory) resultCategory.addPreference(preference)
        }
    }

    /**
     * 结果行：标题＝设置项名，摘要＝它所在的层级路径。
     *
     * key 用下标生成（同一设置项可能因别名命中多次），`isPersistent = false`
     * 避免把临时结果写进 SharedPreferences。
     */
    private fun buildResultPreference(
        ctx: Context,
        index: Int,
        entry: SettingsSearchEntry
    ): Preference = Preference(ctx).apply {
        key = "settings_search_result_$index"
        isPersistent = false
        isSingleLineTitle = false
        isIconSpaceReserved = false
        setTitle(entry.title(ctx))
        setSummary(entry.path(ctx))
        setOnPreferenceClickListener {
            launchEntry(entry)
            true
        }
    }

    /**
     * 跳到目标设置页。
     *
     * 查询保留，返回时仍停在结果列表，便于继续查看其它结果。
     *
     * 若条目带 [SettingsSearchEntry.preferenceKey]，先把键交给 [MainViewModel]，
     * 目标页建好列表后会自行滚到该项（见 `PreferenceScrollHelper`）。
     * **只对路由型目标这样做**：Activity 型目标（图标主题、字体设定等）不是
     * PreferenceFragment，没人会消费这个键，记下来只会污染下一次跳转。
     */
    private fun launchEntry(entry: SettingsSearchEntry) {
        entry.homeActionId?.let { id ->
            searchPreference.clearQuery()
            rimeActions?.root?.findViewById<View>(id)?.requestFocus()
            return
        }
        entry.activityClass?.let {
            startActivity(Intent(requireContext(), it))
            return
        }
        entry.route?.let { route ->
            entry.preferenceKey?.let { viewModel.requestPreferenceScroll(it) }
            navigateWithAnim(route)
        }
    }
}
