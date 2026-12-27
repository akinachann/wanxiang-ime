/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 * SPDX-FileCopyrightText: Copyright 2021-2026 Fcitx5 for Android Contributors
 */
package org.fcitx.fcitx5.android.input.picker

import android.annotation.SuppressLint
import android.content.Context
import android.content.res.Configuration
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Rect
import android.graphics.drawable.Drawable
import android.graphics.drawable.DrawableWrapper
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.InsetDrawable
import android.graphics.drawable.StateListDrawable
import android.text.TextPaint
import android.text.TextUtils
import android.util.TypedValue
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.Space
import android.widget.TextView
import androidx.annotation.ColorInt
import androidx.annotation.DrawableRes
import androidx.annotation.StringRes
import androidx.constraintlayout.widget.ConstraintLayout
import androidx.core.view.children
import androidx.core.view.updateLayoutParams
import androidx.recyclerview.widget.GridLayoutManager
import androidx.recyclerview.widget.LinearLayoutManager
import androidx.recyclerview.widget.RecyclerView
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.core.FcitxKeyMapping
import org.fcitx.fcitx5.android.core.KeySym
import org.fcitx.fcitx5.android.data.RecentlyUsed
import org.fcitx.fcitx5.android.data.prefs.AppPrefs
import org.fcitx.fcitx5.android.data.theme.IconThemeManager
import org.fcitx.fcitx5.android.data.theme.Theme
import org.fcitx.fcitx5.android.data.theme.ThemeManager
import org.fcitx.fcitx5.android.input.AutoScaleTextView
import org.fcitx.fcitx5.android.input.bar.ui.TitleUi
import org.fcitx.fcitx5.android.input.bar.ui.ToolButton
import org.fcitx.fcitx5.android.input.font.FontProviders
import org.fcitx.fcitx5.android.input.keyboard.CustomGestureView
import org.fcitx.fcitx5.android.input.keyboard.CustomGestureView.GestureType
import org.fcitx.fcitx5.android.input.keyboard.CustomGestureView.OnGestureListener
import org.fcitx.fcitx5.android.input.keyboard.KeyAction
import org.fcitx.fcitx5.android.input.keyboard.KeyAction.SymAction
import org.fcitx.fcitx5.android.input.keyboard.KeyActionListener
import org.fcitx.fcitx5.android.input.keyboard.KeyDef
import org.fcitx.fcitx5.android.input.keyboard.KeyView
import org.fcitx.fcitx5.android.input.keyboard.TextKeyView
import org.fcitx.fcitx5.android.input.keyboard.borderedKeyBackgroundDrawable
import org.fcitx.fcitx5.android.input.keyboard.insetRadiusDrawable
import org.fcitx.fcitx5.android.input.keyboard.shadowedKeyBackgroundDrawable
import org.fcitx.fcitx5.android.input.popup.PopupAction
import org.fcitx.fcitx5.android.input.popup.PopupActionListener
import org.fcitx.fcitx5.android.utils.alpha
import org.fcitx.fcitx5.android.utils.rippleDrawable
import splitties.dimensions.dp
import splitties.views.dsl.core.Ui

/** Shared continuous grid with category anchors and a fixed row of controls. */
@SuppressLint("ViewConstructor")
class SymbolPanelUi(
    override val ctx: Context,
    private val theme: Theme,
    private val catalogType: SymbolCatalogType,
    private val columns: Int,
    private val textSize: Float,
    private val policy: PickerPolicy,
    private val keyActionListener: KeyActionListener,
    private val popupActionListener: PopupActionListener,
    private val onCommitText: (String, () -> Unit) -> Unit
) : Ui {

    private companion object {
        /** [SymbolPanelStyle.Sidebar]：左栏宽度与行高，对齐 Foxy 的 `b(84)` 与 `b(40)`。 */
        const val SIDEBAR_WIDTH_DP = 88
        const val SIDEBAR_ITEM_HEIGHT_DP = 40
        const val SIDEBAR_PADDING_DP = 6
        const val UTILITY_ROW_HEIGHT_DP = 48

        /** [SymbolPanelStyle.BottomBar]：底栏高度、两端功能键宽度、分组标签最小宽度与内边距。 */
        const val UTILITY_KEY_WIDTH_DP = 56
        const val TAB_MIN_WIDTH_DP = 48
        const val TAB_PADDING_H_DP = 12
        const val GRID_ITEM_HEIGHT_DP = 40
        const val GRID_ITEM_MIN_WIDTH_DP = 40
        const val SECTION_HEIGHT_DP = 28
        const val EXPRESSION_PADDING_DP = 4
        const val ITEM = 0
        const val RECENT_SYMBOL = 1
        const val SECTION = 2
        const val END_SPACER = 3
        const val WIDTH_MARK_SIZE_SP = 9f

        /** Recent history holds about ten normal rows. */
        const val RECENT_ROWS = 10

        /** 分组标签文字大小。 */
        const val TAB_TEXT_SIZE = 13f

        val DigitRange = '0'.code..'9'.code
        val FullWidthDigitRange = '０'.code..'９'.code
    }

    private val symbolPrefs = AppPrefs.getInstance().symbols
    private val stylePref = symbolPrefs.symbolPanelStyle
    private val recentPickerFrequency by symbolPrefs.recentPickerFrequency
    private val iconThemeChangeListener = IconThemeManager.OnIconThemeChangeListener {
        refreshThemedIcons()
    }
    private var listeningForIconTheme = false

    /** 当前已生效的风格；[applyStyle] 里从偏好重读。 */
    private var style: SymbolPanelStyle = stylePref.getValue()

    /**
     * 当前生效的 catalog。**不缓存在本地**：用户可能在设置里切换自备 catalog，
     * 故每次 [rebuild] 都重新取（[SymbolCatalogs] 内部按「种类 + 所选文件」缓存）。
     */
    private var catalog: SymbolCatalog = SymbolCatalog(emptyList(), multiLine = false)

    private val recentlyUsed = RecentlyUsed(
        catalogType.recentKey, columns * RECENT_ROWS,
        trackFrequency = true
    )

    private var groups: List<SymbolGroup> = emptyList()
    private var selectedIndex = 0
    private var filteredGroups: List<SymbolGroup> = emptyList()
    private var filterKey: Any? = null
    private var fontGeneration = -1L
    private var appearanceConfiguration: Configuration? = null
    private var hasRecent = false
    var isLocked = false
        internal set(value) {
            field = value
            updateLockKey()
        }
    private var lockKey: ToolButton? = null
    private var backButton: ToolButton? = null
    private var deleteButton: ToolButton? = null
    private var gridColumns = columns
    private var gridWidth = 0
    private var gridHeight = 0
    private var endSpace = 0
    private val itemHeight = ctx.dp(GRID_ITEM_HEIGHT_DP)
    private val sectionHeight = ctx.dp(SECTION_HEIGHT_DP)
    private val expressionPadding = ctx.dp(EXPRESSION_PADDING_DP)
    private val widths = HashMap<String, Int>()
    private var entries = emptyList<GridEntry>()
    private var sectionStarts = IntArray(0)

    private val keyAppearance = KeyDef.Appearance.Text(
        displayText = "",
        textSize = textSize,
        variant = KeyDef.Appearance.Variant.Normal,
        border = KeyDef.Appearance.Border.Default
    )

    private data class GridEntry(val group: Int, val type: Int, val text: String, val minWidth: Int = 0)

    private val spans = object : GridLayoutManager.SpanSizeLookup() {
        override fun getSpanSize(position: Int): Int {
            val entry = entries.getOrNull(position) ?: return gridColumns
            return if (entry.type == SECTION || entry.minWidth > gridWidth / gridColumns) gridColumns else 1
        }
    }.apply {
        isSpanIndexCacheEnabled = true
        isSpanGroupIndexCacheEnabled = true
    }

    private val gridAdapter = object : RecyclerView.Adapter<RecyclerView.ViewHolder>() {
        override fun getItemCount() = if (entries.isEmpty()) 0 else entries.size + 1

        override fun getItemViewType(position: Int) = entries.getOrNull(position)?.type ?: END_SPACER

        override fun onCreateViewHolder(parent: ViewGroup, viewType: Int): RecyclerView.ViewHolder {
            return when (viewType) {
                SECTION -> object : RecyclerView.ViewHolder(TextView(ctx).apply {
                    gravity = Gravity.CENTER_VERTICAL
                    maxLines = 1
                    ellipsize = TextUtils.TruncateAt.END
                    textSize = 12f
                    setTextColor(theme.keyTextColor.alpha(0.68f))
                    setPaddingRelative(ctx.dp(8), 0, ctx.dp(8), 0)
                    isAccessibilityHeading = true
                    layoutParams = RecyclerView.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, sectionHeight)
                }) {}
                END_SPACER -> object : RecyclerView.ViewHolder(Space(ctx).apply {
                    importantForAccessibility = View.IMPORTANT_FOR_ACCESSIBILITY_NO
                    layoutParams = RecyclerView.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, endSpace)
                }) {}
                else -> makeGridCell(viewType == RECENT_SYMBOL).apply {
                    view.layoutParams = RecyclerView.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, itemHeight)
                }
            }
        }

        override fun onBindViewHolder(holder: RecyclerView.ViewHolder, position: Int) {
            when (holder) {
                is GridCell -> {
                    val entry = entries[position]
                    holder.bind(entry.text, isRecent = hasRecent && entry.group == 0)
                }
                else -> {
                    val label = holder.itemView as? TextView
                    if (label != null) {
                        label.text = entries[position].text
                    } else {
                        holder.itemView.updateLayoutParams { height = endSpace }
                    }
                }
            }
        }

        override fun onViewDetachedFromWindow(holder: RecyclerView.ViewHolder) {
            (holder as? GridCell)?.view?.cancelGestures()
        }
    }

    private fun inlineExpression(text: String) = text.replace('\n', ' ').replace('\r', ' ')

    private fun rebuildEntries() {
        val measurePaint = if (catalogType == SymbolCatalogType.Kaomoji) TextPaint(Paint.ANTI_ALIAS_FLAG).apply {
            typeface = FontProviders.resolveTypeface("key_main_font")
            textSize = TypedValue.applyDimension(
                TypedValue.COMPLEX_UNIT_SP, FontProviders.getFontSize("key_main_font", this@SymbolPanelUi.textSize),
                ctx.resources.displayMetrics
            )
        } else null
        sectionStarts = IntArray(groups.size)
        entries = buildList {
            groups.forEachIndexed { index, group ->
                sectionStarts[index] = size
                add(GridEntry(index, SECTION, group.name))
                val type = if (catalogType == SymbolCatalogType.Symbols && hasRecent && index == 0) RECENT_SYMBOL else ITEM
                for (symbol in group.symbols) {
                    val width = if (measurePaint != null) widths.getOrPut(symbol) {
                        AutoScaleTextView.measureTextWidth(inlineExpression(symbol), measurePaint) + expressionPadding * 2
                    } else 0
                    add(GridEntry(index, type, symbol, width))
                }
            }
        }
        updateEndSpace()
    }

    private fun updateEndSpace() {
        spans.invalidateSpanIndexCache()
        spans.invalidateSpanGroupIndexCache()
        endSpace = if (entries.isEmpty()) 0 else {
            // Allow the last section's heading to align with the top even when it is short.
            val lastHeader = spans.getSpanGroupIndex(sectionStarts.last(), gridColumns)
            val lastRow = spans.getSpanGroupIndex(entries.lastIndex, gridColumns)
            (gridHeight - sectionHeight - (lastRow - lastHeader) * itemHeight).coerceAtLeast(0)
        }
    }

    private fun makeGridCell(showWidth: Boolean): GridCell {
        if (catalogType == SymbolCatalogType.Symbols) {
            val view = if (showWidth) RecentSymbolKey(ctx, theme, keyAppearance)
                else TextKeyView(ctx, theme, keyAppearance)
            return GridCell(view, view.mainText)
        }
        val label = AutoScaleTextView(ctx).apply {
            gravity = Gravity.CENTER
            scaleMode = AutoScaleTextView.Mode.Proportional
            textDirection = View.TEXT_DIRECTION_FIRST_STRONG_LTR
            setPadding(expressionPadding, 0, expressionPadding, 0)
            maxLines = 1
            setTextColor(theme.keyTextColor)
        }
        val view = CustomGestureView(ctx).apply {
            background = rippleDrawable(theme.keyPressHighlightColor)
            addView(label, FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.CENTER))
        }
        return GridCell(view, label)
    }

    private class RecentSymbolKey(ctx: Context, theme: Theme, def: KeyDef.Appearance.Text) :
        TextKeyView(ctx, theme, def) {
        private val widthMark = TextView(ctx).apply {
            id = View.generateViewId()
            includeFontPadding = false
            isClickable = false
            isFocusable = false
            importantForAccessibility = View.IMPORTANT_FOR_ACCESSIBILITY_NO
            setSingleLine(true)
            setTextSize(TypedValue.COMPLEX_UNIT_SP, WIDTH_MARK_SIZE_SP)
            setTextColor(resolveAltTextColor(theme.altKeyTextColor))
        }

        init {
            val params = ConstraintLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT
            ).apply {
                leftToLeft = ConstraintLayout.LayoutParams.PARENT_ID
                bottomToBottom = ConstraintLayout.LayoutParams.PARENT_ID
                leftMargin = cornerLabelHorizontalSafeInset
                bottomMargin = cornerLabelTopSafeInset
            }
            appearanceView.addView(widthMark, params)
        }

        override fun updateTheme(newTheme: Theme) {
            super.updateTheme(newTheme)
            widthMark.setTextColor(resolveAltTextColor(newTheme.altKeyTextColor))
        }

        fun bindWidth(text: String) {
            val width = SymbolWidth.of(text)
            widthMark.setText(width.mark)
            contentDescription = context.getString(
                R.string.symbol_panel_width_key, text, context.getString(width.description)
            )
        }
    }

    private inner class GridCell(val view: CustomGestureView, private val label: AutoScaleTextView) :
        RecyclerView.ViewHolder(view) {
        private var raw: String? = null
        private var commitValue: String? = null

        init {
            view.id = View.generateViewId()
            view.swipeEnabled = true
            view.onGestureListener = OnGestureListener { _, event ->
                when (event.type) {
                    GestureType.Move -> onPopupChangeFocus(view.id, event.x, event.y)
                    GestureType.Up -> if (event.cancelled) {
                        popupActionListener.onPopupAction(PopupAction.DismissAction(view.id))
                        false
                    } else onPopupTrigger(view.id)
                    else -> false
                }
            }
            view.setOnClickListener { commitValue?.let(::commitText) }
            view.setOnLongClickListener {
                raw?.let(policy::popup)?.let { popup ->
                    view.requestDisallowInterceptTouchEvent(true)
                    popupActionListener.onPopupAction(
                        PopupAction.DismissAllAction(exceptViewId = heldPopupKeyId(view.id))
                    )
                    popupActionListener.onPopupAction(PopupAction.ShowKeyboardAction(view.id, popup, popupBounds()))
                }
                // Keep Move/Up available to the skin tone popup.
                false
            }
        }

        fun bind(raw: String, isRecent: Boolean) {
            val text = if (isRecent) raw else policy.transform(raw)
            if (this.raw != raw || commitValue != text) view.cancelGestures()
            this.raw = raw
            commitValue = text
            label.text = if (catalogType == SymbolCatalogType.Kaomoji) inlineExpression(text) else text
            (view as? RecentSymbolKey)?.bindWidth(text)
            label.setTextSize(TypedValue.COMPLEX_UNIT_SP, FontProviders.getFontSize("key_main_font", textSize))
            label.setFontTypeFace("key_main_font")
        }

        private fun popupBounds(): Rect {
            if (view is KeyView) {
                view.updateBounds()
                return view.bounds
            }
            val location = IntArray(2).also(view::getLocationInWindow)
            return Rect(location[0], location[1], location[0] + view.width, location[1] + view.height)
        }
    }

    private val sidebarAdapter = object : RecyclerView.Adapter<SidebarHolder>() {

        override fun getItemCount() = groups.size

        override fun onCreateViewHolder(parent: ViewGroup, viewType: Int): SidebarHolder {
            val label = TextView(ctx).apply {
                gravity = Gravity.CENTER
                setTextSize(TypedValue.COMPLEX_UNIT_SP, TAB_TEXT_SIZE)
                layoutParams = if (style == SymbolPanelStyle.Sidebar) {
                    maxLines = 2
                    ellipsize = TextUtils.TruncateAt.END
                    minimumHeight = ctx.dp(SIDEBAR_ITEM_HEIGHT_DP)
                    val h = ctx.dp(SIDEBAR_PADDING_DP)
                    val v = ctx.dp(4)
                    setPadding(h, v, h, v)
                    RecyclerView.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT
                    )
                } else {
                    // 横向分组栏：宽度随文字、最小 48dp 便于点按，撑满底栏高度
                    maxLines = 1
                    minimumWidth = ctx.dp(TAB_MIN_WIDTH_DP)
                    val h = ctx.dp(TAB_PADDING_H_DP)
                    setPadding(h, 0, h, 0)
                    RecyclerView.LayoutParams(
                        ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.MATCH_PARENT
                    )
                }
                isClickable = true
                isFocusable = true
                contentDescription = null
            }
            return SidebarHolder(label)
        }

        override fun onBindViewHolder(holder: SidebarHolder, position: Int) {
            holder.bind(position)
        }
    }

    private inner class SidebarHolder(private val label: TextView) :
        RecyclerView.ViewHolder(label) {

        fun bind(position: Int) {
            val active = position == selectedIndex
            label.text = groups[position].name
            label.contentDescription = groups[position].name
            label.isSelected = active
            label.setTextColor(
                if (active) theme.genericActiveForegroundColor else theme.keyTextColor.alpha(0.65f)
            )
            label.background = tabFill(active)
            label.setOnClickListener {
                val index = bindingAdapterPosition
                if (index != RecyclerView.NO_POSITION) selectGroup(index)
            }
        }
    }

    internal lateinit var sidebarRecycler: RecyclerView
        private set
    internal lateinit var gridRecycler: RecyclerView
        private set

    /** 与风格无关的外壳：切换风格时只替换它的子视图。 */
    private val rootContainer = FrameLayout(ctx).apply {
        setBackgroundColor(theme.keyboardColor)
    }

    override val root: View get() = rootContainer

    /** Keyboard styling for the symbol category labels. */
    internal val tabCornerRadiusPx: Float
        get() = ctx.dp(ThemeManager.prefs.keyRadius.getValue().toFloat())

    /** 和按键一样的边距（px）：横向 [KeyView] 的按键间距，纵向同理，横屏取横屏那组。 */
    internal fun tabKeyMargins(): Pair<Int, Int> {
        val prefs = ThemeManager.prefs
        val landscape =
            ctx.resources.configuration.orientation == Configuration.ORIENTATION_LANDSCAPE
        val h = if (landscape) prefs.keyHorizontalMarginLandscape.getValue()
        else prefs.keyHorizontalMargin.getValue()
        val v = if (landscape) prefs.keyVerticalMarginLandscape.getValue()
        else prefs.keyVerticalMargin.getValue()
        return ctx.dp(h) to ctx.dp(v)
    }

    internal fun tabKeyBackground(@ColorInt bkgColor: Int): Drawable {
        val radius = tabCornerRadiusPx
        val (hMargin, vMargin) = tabKeyMargins()
        val shadowWidth = ctx.dp(1)
        return if (ThemeManager.prefs.keyBorderStroke.getValue()) {
            borderedKeyBackgroundDrawable(
                bkgColor, theme.keyShadowColor, radius, shadowWidth, hMargin, vMargin
            )
        } else {
            shadowedKeyBackgroundDrawable(
                bkgColor, theme.keyShadowColor, radius, shadowWidth, hMargin, vMargin
            )
        }
    }

    /** 按压/涟漪的形状：与按键高亮 mask 一致（同样缩进按键边距的圆角块）。 */
    private fun tabHighlightMask(@ColorInt color: Int): Drawable {
        val (hMargin, vMargin) = tabKeyMargins()
        return insetRadiusDrawable(hMargin, vMargin, tabCornerRadiusPx, color)
    }

    /**
     * 分组标签的背景：选中态是按键样式的底色块，未选中态只保留按压 / 涟漪反馈。
     *
     * 两种状态都套一层 [NoBackgroundPaddingDrawable]——按键几何的底色块是从格子四边缩进的
     * 层叠 drawable，它会把内缩量报成自己的 padding，而 `View` 会拿背景的 padding 顶掉自己
     * 的内边距，于是标签在「选中 / 未选中」之间切换时格子宽度会变（选中后变窄、文字被挤出
     * 高亮），包一层后格子尺寸只由 [SidebarHolder] 创建时设的内边距决定，切换状态不再抖动。
     */
    internal fun tabFill(active: Boolean): Drawable {
        if (catalogType != SymbolCatalogType.Symbols) {
            val fill = if (active) insetRadiusDrawable(ctx.dp(4), ctx.dp(4), ctx.dp(10f), theme.genericActiveBackgroundColor)
                else rippleDrawable(theme.keyPressHighlightColor)
            return NoBackgroundPaddingDrawable(fill)
        }
        val fill = when {
            active -> tabKeyBackground(theme.genericActiveBackgroundColor)
            // 涟漪用同形状的 mask 裁切，否则按下时涟漪会溢出到按键边距以外
            ThemeManager.prefs.keyRippleEffect.getValue() ->
                rippleDrawable(theme.keyPressHighlightColor, tabHighlightMask(Color.WHITE))

            else -> StateListDrawable().apply {
                addState(
                    intArrayOf(android.R.attr.state_pressed),
                    tabHighlightMask(theme.keyPressHighlightColor)
                )
            }
        }
        return NoBackgroundPaddingDrawable(fill)
    }

    init {
        applyStyle()
        rebuild()
    }

    fun attach() {
        if (!listeningForIconTheme) {
            IconThemeManager.addOnChangedListener(iconThemeChangeListener)
            listeningForIconTheme = true
        }
        // Cached panels may have missed a theme change while detached.
        refreshThemedIcons()
    }

    fun detach() {
        gridRecycler.children.filterIsInstance<CustomGestureView>().forEach { it.cancelGestures() }
        deleteButton?.cancelGestures()
        if (!listeningForIconTheme) return
        IconThemeManager.removeOnChangedListener(iconThemeChangeListener)
        listeningForIconTheme = false
    }

    private fun refreshThemedIcons() {
        backButton?.setIconFromTheme(TitleUi.SLOT_BACK, R.drawable.ic_baseline_arrow_back_24)
        deleteButton?.setIconFromTheme("keys.backspace", R.drawable.ic_baseline_backspace_24)
    }

    private fun buildSidebarRecycler() = RecyclerView(ctx).apply {
        id = View.generateViewId()
        layoutManager = if (style == SymbolPanelStyle.BottomBar) {
            // 横向排列，分组较多时可左右拖动
            LinearLayoutManager(ctx, LinearLayoutManager.HORIZONTAL, false)
        } else {
            LinearLayoutManager(ctx)
        }
        adapter = sidebarAdapter
        itemAnimator = null
        overScrollMode = View.OVER_SCROLL_NEVER
    }

    private val gridLayout get() = gridRecycler.layoutManager as GridLayoutManager

    private fun buildGridRecycler() = RecyclerView(ctx).apply {
        id = View.generateViewId()
        layoutManager = GridLayoutManager(ctx, gridColumns).apply { spanSizeLookup = spans }
        adapter = gridAdapter
        itemAnimator = null
        overScrollMode = View.OVER_SCROLL_NEVER
        addOnScrollListener(object : RecyclerView.OnScrollListener() {
            override fun onScrolled(recyclerView: RecyclerView, dx: Int, dy: Int) {
                val first = gridLayout.findFirstVisibleItemPosition()
                val group = entries.getOrNull(first)?.group ?: return
                highlightGroup(group)
            }

            override fun onScrollStateChanged(recyclerView: RecyclerView, newState: Int) {
                if (newState == RecyclerView.SCROLL_STATE_IDLE && hasRecent && selectedIndex == 0) {
                    // Refresh the recent order after scrolling stops, outside RecyclerView's callback.
                    recyclerView.post {
                        if (recyclerView === gridRecycler && recyclerView.isAttachedToWindow &&
                            recyclerView.scrollState == RecyclerView.SCROLL_STATE_IDLE && selectedIndex == 0
                        ) updateGroups()
                    }
                }
            }
        })
    }

    private fun gridViewport() = object : FrameLayout(ctx) {
        override fun onMeasure(widthMeasureSpec: Int, heightMeasureSpec: Int) {
            val width = MeasureSpec.getSize(widthMeasureSpec)
            val height = MeasureSpec.getSize(heightMeasureSpec)
            if (width > 0 && (width != gridWidth || height != gridHeight)) {
                gridWidth = width
                gridHeight = height
                gridColumns = if (catalogType == SymbolCatalogType.Kaomoji) 2
                    else (width / ctx.dp(GRID_ITEM_MIN_WIDTH_DP)).coerceIn(1, columns)
                gridLayout.spanCount = gridColumns
                updateEndSpace()
                gridAdapter.notifyDataSetChanged()
            }
            super.onMeasure(widthMeasureSpec, heightMeasureSpec)
        }
    }.apply {
        addView(gridRecycler, FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT))
    }

    private fun dispatchAction(action: KeyAction) =
        keyActionListener.onKeyAction(action, KeyActionListener.Source.Keyboard)

    private fun actionButton(@DrawableRes icon: Int, @StringRes label: Int, onClick: () -> Unit) =
        ToolButton(ctx, icon, theme).apply {
            contentDescription = ctx.getString(label)
            setOnClickListener { onClick() }
        }

    private fun backToKeyboardKey() = actionButton(R.drawable.ic_baseline_arrow_back_24, R.string.back_to_keyboard) {
        dispatchAction(KeyAction.ClosePickerAction)
    }.apply {
        backButton = this
        setIconFromTheme(TitleUi.SLOT_BACK, R.drawable.ic_baseline_arrow_back_24)
    }

    private fun createLockKey() = ToolButton(ctx, R.drawable.ic_picker_lock_open_24, theme).apply {
        lockKey = this
        updateLockKey()
        setOnClickListener { isLocked = !isLocked }
    }

    private fun updateLockKey() {
        lockKey?.apply {
            setIcon(if (isLocked) R.drawable.ic_settings_line_lock else R.drawable.ic_picker_lock_open_24)
            setActive(isLocked)
            isSelected = isLocked
            contentDescription = ctx.getString(
                if (isLocked) R.string.picker_unlock_panel else R.string.picker_lock_panel
            )
        }
    }

    private fun backspaceControl() = FrameLayout(ctx).apply {
        val delete = SymAction(KeySym(FcitxKeyMapping.FcitxKey_BackSpace))
        val button = actionButton(R.drawable.ic_baseline_backspace_24, R.string.backspace) {
            dispatchAction(delete)
        }.apply {
            repeatEnabled = true
            onRepeatListener = { dispatchAction(delete) }
            setIconFromTheme("keys.backspace", R.drawable.ic_baseline_backspace_24)
        }
        deleteButton = button
        background = InsetDrawable(GradientDrawable().apply {
            setColor(theme.keyTextColor.alpha(0.08f))
            cornerRadius = ctx.dp(16f)
        }, ctx.dp(3), ctx.dp(4), ctx.dp(3), ctx.dp(4))
        setPadding(0, 0, 0, 0)
        addView(button, FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT))
    }

    private fun buildContents() = LinearLayout(ctx).apply {
        orientation = LinearLayout.VERTICAL
        val sidebar = style == SymbolPanelStyle.Sidebar
        val viewport = gridViewport()
        val body = if (sidebar) LinearLayout(ctx).apply {
            orientation = LinearLayout.HORIZONTAL
            addView(sidebarRecycler, LinearLayout.LayoutParams(ctx.dp(SIDEBAR_WIDTH_DP), ViewGroup.LayoutParams.MATCH_PARENT))
            addView(viewport, LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 1f))
        } else viewport
        addView(body, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f))

        val footer = LinearLayout(ctx).apply {
            orientation = LinearLayout.HORIZONTAL
            val actionWidth = if (sidebar) SIDEBAR_WIDTH_DP / 2 else 48
            addView(backToKeyboardKey(), LinearLayout.LayoutParams(ctx.dp(actionWidth), ViewGroup.LayoutParams.MATCH_PARENT))
            addView(createLockKey(), LinearLayout.LayoutParams(ctx.dp(actionWidth), ViewGroup.LayoutParams.MATCH_PARENT))
            val center = if (sidebar) Space(ctx) else sidebarRecycler
            addView(center, LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 1f))
            addView(backspaceControl(), LinearLayout.LayoutParams(ctx.dp(UTILITY_KEY_WIDTH_DP), ViewGroup.LayoutParams.MATCH_PARENT))
        }
        addView(footer, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ctx.dp(UTILITY_ROW_HEIGHT_DP)))
    }

    /**
     * 按当前偏好重建视图结构。
     *
     * 视图对象整体换新（而不是只改布局参数）：分组标签在两种风格下的外层布局参数
     * 差别太大（`MATCH_PARENT × 40dp` 对 `WRAP_CONTENT × MATCH_PARENT`），
     * 复用旧 holder 反而要逐项修补，且回收池里的陈旧布局会漏改。
     */
    private fun applyStyle() {
        style = stylePref.getValue()
        if (::gridRecycler.isInitialized) gridRecycler.adapter = null
        if (::sidebarRecycler.isInitialized) sidebarRecycler.adapter = null
        lockKey = null
        rootContainer.removeAllViews()
        sidebarRecycler = buildSidebarRecycler()
        gridRecycler = buildGridRecycler()
        rootContainer.addView(
            buildContents(),
            FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT
            )
        )
        if (groups.isNotEmpty()) scrollToSelectedGroup()
    }

    /**
     * 重新构建分组列表（语言、过滤偏好、所选 catalog 或最近使用变化后调用）。
     */
    fun rebuild() {
        val nextCatalog = SymbolCatalogs.get(catalogType)
        val nextKey = policy.invalidateKey()
        val nextFont = FontProviders.fontGeneration
        val configuration = ctx.resources.configuration
        val appearanceChanged = nextFont != fontGeneration || appearanceConfiguration != configuration
        val filterChanged = catalog !== nextCatalog || filterKey != nextKey || appearanceChanged
        if (filterChanged) {
            catalog = nextCatalog
            filterKey = nextKey
            filteredGroups = catalog.groups.mapNotNull { group ->
                val filtered = group.symbols.filter(policy::filter)
                if (filtered.isEmpty()) null else SymbolGroup(group.name, filtered)
            }
        }
        if (filterChanged) widths.clear()
        updateGroups(forceRefresh = filterChanged)
        fontGeneration = nextFont
        appearanceConfiguration = Configuration(configuration)
    }

    private fun updateGroups(forceRefresh: Boolean = false) {
        val recent = recentlyUsed.items(rankByFrequency = recentPickerFrequency).filter(policy::filter)
        val nextHasRecent = recent.isNotEmpty()
        val nextGroups = if (!nextHasRecent) filteredGroups else
            listOf(SymbolGroup(ctx.getString(R.string.symbol_panel_recent), recent)) + filteredGroups
        if (!forceRefresh && groups == nextGroups && hasRecent == nextHasRecent) return

        val first = gridLayout.findFirstVisibleItemPosition()
        val anchor = entries.getOrNull(first)?.takeIf { it.group == selectedIndex }
        val offset = if (anchor != null) gridLayout.findViewByPosition(first)?.top ?: 0 else 0
        val relativePosition = if (anchor != null) first - sectionStarts[anchor.group] else 0
        val tabsChanged = hasRecent != nextHasRecent || groups.size != nextGroups.size ||
            groups.indices.any { groups[it].name != nextGroups[it].name }
        // Inserting Recent at the start must leave the active category under the user's finger.
        val oldCatalogIndex = selectedIndex - if (hasRecent) 1 else 0
        selectedIndex = (if (groups.isEmpty()) 0 else oldCatalogIndex + if (nextHasRecent) 1 else 0)
            .coerceIn(0, (nextGroups.size - 1).coerceAtLeast(0))
        groups = nextGroups
        hasRecent = nextHasRecent
        rebuildEntries()
        if (tabsChanged) sidebarAdapter.notifyDataSetChanged()
        gridAdapter.notifyDataSetChanged()
        groups.getOrNull(selectedIndex)?.let { group ->
            val position = sectionStarts[selectedIndex] + relativePosition.coerceAtMost(group.symbols.size)
            gridLayout.scrollToPositionWithOffset(position, offset)
        }
    }

    /** Refresh recents each time; filter the catalog only when its inputs change. */
    fun refresh() {
        if (style != stylePref.getValue()) applyStyle()
        rebuild()
    }

    private fun highlightGroup(index: Int) {
        if (selectedIndex == index) return
        val previous = selectedIndex
        selectedIndex = index
        sidebarAdapter.notifyItemChanged(previous)
        sidebarAdapter.notifyItemChanged(index)
        val sidebar = sidebarRecycler.layoutManager as LinearLayoutManager
        val visible = sidebar.findFirstCompletelyVisibleItemPosition()..sidebar.findLastCompletelyVisibleItemPosition()
        if (index !in visible) sidebar.scrollToPosition(index)
    }

    private fun selectGroup(index: Int) {
        if (hasRecent && index == 0) updateGroups()
        val position = sectionStarts.getOrNull(index) ?: return
        gridRecycler.stopScroll()
        highlightGroup(index)
        gridLayout.scrollToPositionWithOffset(position, 0)
    }

    fun scrollToSelectedGroup() {
        sectionStarts.getOrNull(selectedIndex)?.let { gridLayout.scrollToPositionWithOffset(it, 0) }
        sidebarRecycler.scrollToPosition(selectedIndex)
    }

    private fun commitText(text: String) = onCommitText(text) { insertRecent(text) }

    private fun insertRecent(text: String) {
        // 单个数字（半角/全角）不进"最近使用"，否则面板一打开就被数字占满
        if (text.length == 1) {
            val code = text[0].code
            if (code in DigitRange || code in FullWidthDigitRange) return
        }
        recentlyUsed.insert(text)
        // Show the first Recent tab immediately. Reorder its keys on entry, so repeated taps
        // on an already visible key still enter the same symbol.
        if (!hasRecent) updateGroups()
    }

    private fun onPopupChangeFocus(viewId: Int, x: Float, y: Float): Boolean {
        val changeFocusAction = PopupAction.ChangeFocusAction(viewId, x, y)
        popupActionListener.onPopupAction(changeFocusAction)
        return changeFocusAction.outResult
    }

    private fun onPopupTrigger(viewId: Int): Boolean {
        val triggerAction = PopupAction.TriggerAction(viewId)
        popupActionListener.onPopupAction(triggerAction)
        val action = triggerAction.outAction
        // 浮层可能没有可触发的键（初始焦点落在补位格上），松手也必须收起，
        // 不能像修复前那样一直盖在面板上
        popupActionListener.onPopupAction(PopupAction.DismissAction(viewId))
        when (action) {
            is KeyAction.CommitAction -> commitText(action.text)
            is KeyAction.FcitxKeyAction -> commitText(action.act)
            null -> Unit
            else -> keyActionListener.onKeyAction(action, KeyActionListener.Source.Popup)
        }
        return action != null
    }

    private fun heldPopupKeyId(viewId: Int): Int? = gridRecycler.children
        .firstOrNull { it is CustomGestureView && it.id != viewId && it.isPressed }?.id

    /**
     * 屏蔽背景自带 padding 的包装层，见 [tabFill]。
     *
     * 层叠 drawable（[shadowedKeyBackgroundDrawable] / [borderedKeyBackgroundDrawable] /
     * [RippleDrawable] / [InsetDrawable]）都会把内缩量报成 padding，`View.setBackground`
     * 会采用它；恒返回「没有 padding」后，标签的内边距就只由代码里 `setPadding` 决定，
     * 选中 / 未选中切换不会再改变格子宽度。
     */
    internal class NoBackgroundPaddingDrawable(inner: Drawable) : DrawableWrapper(inner) {
        override fun getPadding(padding: Rect): Boolean = false
    }
}
