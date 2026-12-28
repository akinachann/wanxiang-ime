/* SPDX-License-Identifier: GPL-3.0-or-later */
import AppKit
import SwiftUI
import UniformTypeIdentifiers

struct PreferencesView: View {
  enum Page: String {
    case colors = "配色"
    case candidate = "候选样式"
    case general = "通用设置"
    case schemes = "输入方案"
    case applications = "应用偏好"
    case resources = "固定词库"
    case data = "用户词管理"
    case updates = "万象更新"
    case maintenance = "数据管理"
    case about = "关于"

    var icon: String {
      switch self {
      case .colors: return "palette"
      case .candidate, .general: return "sliders"
      case .schemes: return "keyboard"
      case .applications: return "layers"
      case .data, .resources, .maintenance: return "folder"
      case .updates: return "layers"
      case .about: return "info"
      }
    }
  }

  @ObservedObject var model: SettingsWindow
  @Environment(\.colorScheme) private var colorScheme
  @State private var page: Page = .schemes
  private var visiblePage: Page {
    guard let guide = model.guide else { return page }
    return guide == .theme ? .colors : .schemes
  }

  @State private var targetID = ""
  @State private var assetID = ""
  @State private var themeExpanded = true
  @State private var dictionariesExpanded = true
  @State private var dark = false
  @State private var themeEditor: CandidateThemeDraft?
  @State private var pendingRemoval: Scheme?
  @State private var chosenApp = ""
  @State private var runningApps = false
  @State private var newOption = ""
  @State private var newStatusOption = ""
  @State private var chosenDictionary = ""
  @State private var browsingFont: FrontendSettings.FontRole?

  private var chrome: WanxiangSettingsColors { WanxiangGetSettingsColors(colorScheme == .dark) }
  private func gray(_ value: UInt8) -> Color { settingsGray(value) }

  var body: some View {
    VStack(spacing: 0) {
      header
      Rectangle().fill(gray(chrome.separator)).frame(height: 1)
      HStack(spacing: 0) {
        if model.guide != nil {
          guideSidebar
        } else {
          sidebar
        }
        Rectangle().fill(gray(chrome.border)).frame(width: 1)
        ScrollView {
          VStack(alignment: .leading, spacing: 14) {
            Text(model.guide?.rawValue ?? visiblePage.rawValue).font(.system(size: 22, weight: .semibold))
            switch visiblePage {
            case .colors: colorsPage
            case .candidate: candidatePage
            case .general: generalPage
            case .schemes:
              if model.guide == .deployment {
                card { ProgressView("正在部署所选方案…").progressViewStyle(.linear) }
              } else {
                schemePage
              }
            case .applications: applicationsPage
            case .resources: resourcePage
            case .data: dataPage
            case .updates: updatesPage
            case .maintenance: maintenancePage
            case .about: aboutPage
            }
          }
          .frame(maxWidth: .infinity, alignment: .leading)
          .padding(24)
        }
        .id(model.guide?.rawValue ?? visiblePage.rawValue)
        .background(gray(chrome.canvas))
      }
      Rectangle().fill(gray(chrome.separator)).frame(height: 1)
      footer
    }
    .foregroundStyle(gray(chrome.ink))
    .tint(gray(chrome.accent))
    .background(gray(chrome.surface))
    .sheet(item: $themeEditor) { draft in CandidateThemeEditor(model: model, draft: draft) }
    .sheet(isPresented: $runningApps) { RunningApplicationPicker(selected: $chosenApp) }
    .sheet(item: $browsingFont) { role in
      SettingsFontPicker(selected: string(role.face))
    }
    .alert("删除主题", isPresented: Binding(get: { pendingRemoval != nil }, set: { if !$0 { pendingRemoval = nil } }),
           presenting: pendingRemoval) { theme in
      Button("删除", role: .destructive) { model.remove(theme: theme) }
      Button("取消", role: .cancel) {}
    } message: { theme in
      Text("删除「\(theme.name)」后，正在使用该主题的浅色或深色配色将恢复默认。")
    }
  }

  private var header: some View {
    HStack(spacing: 12) {
      Image("SettingsBrand").renderingMode(.template).resizable().scaledToFit()
        .frame(width: 32, height: 32).accessibilityHidden(true)
      Text(model.guide == nil ? "万象拼音 · 设置" : "万象拼音 · 设置向导").font(.system(size: 18, weight: .semibold))
      Spacer()
      Text(WanxiangApp.version).font(.caption).foregroundStyle(gray(chrome.muted))
    }
    .foregroundStyle(gray(chrome.heading))
    .padding(.horizontal, 18)
    .frame(height: 58)
    .background(gray(chrome.header))
  }

  private var guideSidebar: some View {
    VStack(alignment: .leading, spacing: 8) {
      ForEach(Array(SettingsWindow.GuideStep.allCases.enumerated()), id: \.offset) { item in
        HStack {
          Text("\(item.offset + 1)").monospacedDigit().frame(width: 24)
          Text(item.element.rawValue)
          Spacer()
        }
        .padding(9)
        .background(model.guide == item.element ? gray(chrome.selection) : .clear,
                    in: RoundedRectangle(cornerRadius: 7))
      }
      Spacer()
    }
    .padding(12)
    .frame(width: 186)
    .background(gray(chrome.sidebar))
  }

  private var sidebar: some View {
    ScrollView {
      sidebarContent
    }
    .frame(width: 186)
    .background(gray(chrome.sidebar))
  }

  private var sidebarContent: some View {
    VStack(alignment: .leading, spacing: 4) {
      navRow("主题", icon: "palette", selected: page == .colors || page == .candidate,
             disclosure: themeExpanded ? "chevron-down" : "chevron-right") {
        if page != .colors && page != .candidate {
          page = .colors
          themeExpanded = true
        } else {
          themeExpanded.toggle()
        }
      }
      if themeExpanded {
        navigation(.colors).padding(.leading, 20)
        navigation(.candidate).padding(.leading, 20)
      }
      navigation(.general)
      navigation(.schemes)
      navigation(.applications)
      navRow("词库管理", icon: "folder", selected: page == .resources || page == .data,
             disclosure: dictionariesExpanded ? "chevron-down" : "chevron-right") {
        dictionariesExpanded.toggle()
      }
      if dictionariesExpanded {
        navigation(.resources).padding(.leading, 20)
        navigation(.data).padding(.leading, 20)
      }
      navigation(.updates)
      navigation(.maintenance)
      navigation(.about)
      Spacer(minLength: 0)
    }
    .padding(12)
    .frame(width: 186)
    .frame(maxHeight: .infinity)
    .background(gray(chrome.sidebar))
  }

  private func navigation(_ target: Page) -> some View {
    navRow(target.rawValue, icon: target.icon, selected: page == target) { page = target }
  }

  private func navRow(_ title: String, icon: String, selected: Bool, disclosure: String? = nil,
                      action: @escaping () -> Void) -> some View {
    Button(action: action) {
      HStack(spacing: 9) {
        Capsule().fill(selected ? gray(chrome.accent) : .clear).frame(width: 3, height: 17)
        iconView(icon, size: 17)
        Text(title).font(.system(size: 14, weight: selected ? .semibold : .regular))
        Spacer(minLength: 0)
        if let disclosure { iconView(disclosure, size: 12) }
      }
      .padding(.horizontal, 8)
      .frame(height: 37)
      .background(selected ? gray(chrome.selection) : .clear, in: RoundedRectangle(cornerRadius: 7))
      .contentShape(Rectangle())
    }
    .buttonStyle(.plain)
    .accessibilityAddTraits(selected ? .isSelected : [])
  }

  private func iconView(_ name: String, size: CGFloat) -> some View {
    Image("Settings-\(name)").renderingMode(.template).resizable().scaledToFit()
      .frame(width: size, height: size)
      .accessibilityHidden(true)
  }

  private var footer: some View {
    HStack(spacing: 8) {
      if model.busy { ProgressView().controlSize(.small) }
      Text(model.message).font(.callout).foregroundStyle(gray(chrome.muted)).lineLimit(2)
      Spacer()
      if let guide = model.guide {
        Button("退出向导") { page = visiblePage; model.finishGuide() }.disabled(model.busy)
        if guide == .theme || guide == .runtime {
          Button("上一步", action: model.previousStep).disabled(model.busy)
        }
        Button(guide == .runtime ? "完成" : guide == .selection ? "部署并继续" : "下一步") {
          page = .schemes
          model.nextStep()
        }
        .buttonStyle(SettingsPrimaryButton(palette: chrome))
        .disabled(model.busy || guide == .deployment || (guide == .selection && model.enabled.isEmpty))
      } else {
        if page == .schemes {
          Button("取消修改", action: model.discardSchemes).disabled(model.busy || !model.schemesDirty)
          Button("部署", action: model.saveSchemes)
            .buttonStyle(SettingsPrimaryButton(palette: chrome))
            .disabled(model.busy || model.enabled.isEmpty || model.available.isEmpty)
        } else if page == .colors || page == .candidate || page == .general || page == .applications {
          Button("取消修改", action: model.discardFrontend).disabled(model.busy || !model.appearanceDirty)
          Button("应用", action: model.saveFrontend)
            .buttonStyle(SettingsPrimaryButton(palette: chrome))
            .disabled(model.busy || !model.appearanceDirty)
        }
        Button("关闭") { NSApp.keyWindow?.close() }
      }
    }
    .padding(.horizontal, 20)
    .frame(height: 62)
    .background(gray(chrome.surface))
  }

  private func card<Content: View>(_ title: String? = nil, @ViewBuilder content: () -> Content) -> some View {
    VStack(alignment: .leading, spacing: 11) {
      if let title { Text(title).font(.system(size: 14, weight: .semibold)) }
      content()
    }
    .padding(15)
    .frame(maxWidth: .infinity, alignment: .leading)
    .background(gray(chrome.surface), in: RoundedRectangle(cornerRadius: 9))
    .overlay(RoundedRectangle(cornerRadius: 9).strokeBorder(gray(chrome.border)))
  }

  private var themeKey: String { dark ? "style/color_scheme_dark" : "style/color_scheme" }
  private var chosenTheme: String {
    let choice = model.frontend[text: themeKey]
    return choice.isEmpty ? model.frontend[text: "style/color_scheme"] : choice
  }

  private var colorsPage: some View {
    Group {
      card {
        HStack {
          Picker("配色模式", selection: $dark) {
            Text("浅色").tag(false)
            Text("深色").tag(true)
          }.pickerStyle(.segmented).frame(maxWidth: 290)
          Spacer()
          Button("新建主题") {
            let base = model.themes.first { $0.id == chosenTheme } ?? Scheme(id: "native", name: "系统配色")
            themeEditor = model.themeDraft(base, dark: dark, copy: true)
          }.disabled(model.busy)
        }
        if dark {
          Toggle("深色跟随浅色", isOn: Binding(
            get: { model.frontend[text: themeKey].isEmpty },
            set: { model.frontend[text: themeKey] = $0 ? "" : model.frontend[text: "style/color_scheme"] }
          )).toggleStyle(.checkbox)
        }
        CandidatePreview(theme: model.preview(scheme: chosenTheme, dark: dark))
      }
      themeGroup("内置主题", models: model.themes.filter { !$0.id.hasPrefix(CandidateThemeDraft.prefix) })
      themeGroup("个人主题", models: model.themes.filter { $0.id.hasPrefix(CandidateThemeDraft.prefix) })
    }
  }

  private func themeGroup(_ title: String, models: [Scheme]) -> some View {
    VStack(alignment: .leading, spacing: 9) {
      Text(title).font(.system(size: 15, weight: .semibold))
      if models.isEmpty {
        Text("暂无个人主题").font(.callout).foregroundStyle(gray(chrome.muted))
      } else {
        LazyVGrid(columns: [GridItem(.adaptive(minimum: 170), spacing: 10)], spacing: 10) {
          ForEach(models) { theme in
            let current = chosenTheme == theme.id
            card {
              HStack {
                Button {
                  model.frontend[text: themeKey] = theme.id
                } label: {
                  Label(theme.name, systemImage: current ? "largecircle.fill.circle" : "circle")
                }
                .buttonStyle(.plain)
                .lineLimit(1)
                Spacer(minLength: 0)
              }
              HStack {
                if theme.id.hasPrefix(CandidateThemeDraft.prefix) {
                  Button("编辑") { themeEditor = model.themeDraft(theme, dark: dark, copy: false) }
                  Button("删除") { pendingRemoval = theme }
                } else {
                  Button("另存为") { themeEditor = model.themeDraft(theme, dark: dark, copy: true) }
                }
              }.controlSize(.small)
            }
          }
        }.disabled(model.busy)
      }
    }
  }

  private func string(_ key: String) -> Binding<String> {
    Binding(get: { model.frontend[text: key] }, set: { model.frontend[text: key] = $0 })
  }

  private func toggle(_ title: String, _ key: String) -> some View {
    HStack {
      Toggle(title, isOn: Binding(get: { model.frontend[flag: key] }, set: { model.frontend[flag: key] = $0 }))
        .toggleStyle(.checkbox)
      resetButton(key, title)
    }
  }

  @ViewBuilder private func resetButton(_ key: String, _ title: String) -> some View {
    if FrontendSettings.personalKey(key) != key {
      Button { model.frontend.reset([key]) } label: { Image(systemName: "arrow.counterclockwise") }
        .buttonStyle(.borderless).help("跟随主题").accessibilityLabel("让\(title)跟随主题")
        .disabled(!model.frontend.hasOverride([key]))
    }
  }

  private func number(_ option: FrontendSettings.Number) -> some View {
    HStack {
      Text(option.name)
      Spacer()
      if option.id == "style/alpha" {
        Text(model.frontend[number: option.id].formatted(.percent.precision(.fractionLength(0))))
          .monospacedDigit()
      } else {
        Text(model.frontend[number: option.id].formatted(.number.precision(.fractionLength(0...2))))
          .monospacedDigit()
      }
      Stepper(value: Binding(get: { model.frontend[number: option.id] }, set: { model.frontend[number: option.id] = $0 }),
              in: option.limits, step: option.step) { Text(option.name) }
        .labelsHidden()
      resetButton(option.id, option.name)
    }
  }

  private func restore(_ title: String, _ keys: [String]) -> some View {
    Button(title) { model.frontend.reset(keys) }
      .controlSize(.small).disabled(!model.frontend.hasOverride(keys))
  }

  private func fontEditor(_ role: FrontendSettings.FontRole) -> some View {
    VStack(alignment: .leading, spacing: 8) {
      HStack {
        TextField(role.name, text: string(role.face), prompt: Text("字体名，以逗号分隔备用字体"))
        Button("选择字体") { browsingFont = role }.accessibilityLabel("选择\(role.name)字体")
        restore("跟随主题", role.keys)
      }
      HStack {
        Picker("字重", selection: string(role.weight)) {
          Text("字体默认").tag("default")
          Text("细体").tag("light")
          Text("常规").tag("regular")
          Text("中等").tag("medium")
          Text("半粗").tag("semibold")
          Text("粗体").tag("bold")
          Text("特粗").tag("heavy")
        }.frame(maxWidth: 165)
        toggle("斜体", role.italic)
        number(.init(role.points, "字号", role.id.isEmpty ? 16 : 0, (role.id.isEmpty ? 4.0 : 0)...144))
      }
    }
  }

  private var candidateFormat: some View {
    let format = string("style/candidate_format")
    return VStack(alignment: .leading, spacing: 6) {
      HStack {
        TextField("候选格式", text: format)
        Menu("预设") {
          Button("1. 万象") { format.wrappedValue = "[label]. [candidate] [comment]" }
          Button("1 万象") { format.wrappedValue = "[label] [candidate] [comment]" }
          Button("[1] 万象") { format.wrappedValue = "[[label]] [candidate] [comment]" }
          Button("1、万象") { format.wrappedValue = "[label]、[candidate] [comment]" }
          Button("1) 万象") { format.wrappedValue = "[label]) [candidate] [comment]" }
          Button("(1) 万象") { format.wrappedValue = "([label]) [candidate] [comment]" }
          Button("不显示序号") { format.wrappedValue = "[candidate] [comment]" }
          Button("仅候选") { format.wrappedValue = "[candidate]" }
        }.fixedSize()
      }
      Text("[label] 序号　[candidate] 候选　[comment] 注释")
        .font(.caption).foregroundStyle(.secondary)
    }
  }

  private var candidatePage: some View {
    Group {
      card("候选预览") {
        let previewDark = colorScheme == .dark
        let light = model.frontend[text: "style/color_scheme"]
        let selected = model.frontend[text: "style/color_scheme_dark"]
        CandidatePreview(theme: model.preview(scheme: previewDark && !selected.isEmpty ? selected : light, dark: previewDark))
        restore("全部候选样式跟随主题", FrontendSettings.candidateKeys)
      }
      card("候选布局") {
        Picker("候选排列", selection: string("style/candidate_list_layout")) {
          Text("横排").tag("linear")
          Text("竖排").tag("stacked")
        }
        Picker("文字方向", selection: string("style/text_orientation")) {
          Text("横写").tag("horizontal")
          Text("竖写").tag("vertical")
        }
        if model.frontend[text: "style/text_orientation"] == "vertical" {
          toggle("文字竖排时从左向右排列", "style/vertical_text_left_to_right")
            .disabled(model.frontend[text: "style/candidate_list_layout"] == "linear")
          toggle("竖排自动换行", "style/vertical_text_with_wrap")
        }
        toggle("居中放大候选窗口", "style/fullscreen")
        Picker("序号和注释对齐", selection: string("style/align_type")) {
          Text("顶部").tag("top")
          Text("居中").tag("center")
          Text("底部").tag("bottom")
        }.disabled(model.frontend[text: "style/text_orientation"] == "vertical")
        toggle("竖排窗口移到光标上方时，首选靠近光标", "style/vertical_auto_reverse")
          .disabled(model.frontend[text: "style/candidate_list_layout"] != "stacked" ||
                    model.frontend[text: "style/text_orientation"] == "vertical")
        toggle("保持候选窗口尺寸", "style/memorize_size")
        toggle("显示翻页箭头", "style/show_paging")
        Picker("非行内预编辑", selection: string("style/preedit_type")) {
          Text("编码").tag("composition")
          Text("预览当前候选").tag("preview")
          Text("编码与整页候选").tag("preview_all")
        }
        number(FrontendSettings.maxLength)
        candidateFormat
        restore("布局跟随主题", FrontendSettings.layoutKeys)
      }
      card("字体与字号") {
        ForEach(FrontendSettings.fonts) { role in
          if !role.id.isEmpty { Divider() }
          fontEditor(role)
        }
        Text("序号、注释和预编辑字号填 0 时跟随候选字号。")
          .font(.caption).foregroundStyle(gray(chrome.muted))
      }
      card("窗口参数") {
        ForEach(FrontendSettings.geometry) { number($0) }
        toggle("使用毛玻璃背景", "style/translucency")
        toggle("候选背景颜色不叠加", "style/mutual_exclusive")
        restore("窗口参数跟随主题", FrontendSettings.windowKeys)
      }
    }
    .disabled(model.busy)
  }

  private var notificationChoices: some View {
    let selected = model.frontend.statusOptions
    let known = Set(model.statusChoices.map(\.id))
    let extra = selected.subtracting(known).sorted().map { Scheme(id: $0, name: $0) }
    return VStack(alignment: .leading, spacing: 8) {
      Picker("提示项目", selection: Binding(
        get: { !selected.isEmpty },
        set: { custom in
          model.frontend.statusOptions = custom ? Set(RimePreferences.commonStatusChoices.map(\.id)) : []
        }
      )) {
        Text("全部").tag(false)
        Text("自定义").tag(true)
      }
      if !selected.isEmpty {
        LazyVGrid(columns: [GridItem(.adaptive(minimum: 180), alignment: .leading)], alignment: .leading, spacing: 8) {
          ForEach(model.statusChoices + extra) { item in
            Toggle(item.name, isOn: Binding(
              get: { selected.contains(item.id) },
              set: { on in
                if on { model.frontend.statusOptions.insert(item.id) }
                else { model.frontend.statusOptions.remove(item.id) }
              }
            )).toggleStyle(.checkbox)
              .disabled(selected.count == 1 && selected.contains(item.id))
              .help(item.id)
          }
        }
        HStack {
          TextField("其他方案开关", text: $newStatusOption)
          Button("添加") {
            model.frontend.statusOptions.insert(newStatusOption)
            newStatusOption = ""
          }.disabled(!FrontendSettings.validSwitchName(newStatusOption) || selected.contains(newStatusOption))
        }
      }
    }
    .onAppear { model.loadStatusChoices() }
    .onChange(of: model.busy) { busy in if !busy { model.loadStatusChoices() } }
  }

  private var generalPage: some View {
    Group {
      card("输入行为") {
        let layout = model.frontend[text: "keyboard_layout"]
        Picker("默认键盘布局", selection: Binding(
          get: { ["", "last", "default"].contains(layout) ? (layout.isEmpty ? "last" : layout) : "custom" },
          set: { model.frontend[text: "keyboard_layout"] = $0 == "custom" ? "com.apple.keylayout.US" : $0 }
        )) {
          Text("沿用系统当前布局").tag("last")
          Text("ABC").tag("default")
          Text("指定 macOS 键盘布局").tag("custom")
        }
        if !["", "last", "default"].contains(layout) {
          TextField("键盘布局标识", text: string("keyboard_layout"))
        }
        toggle("在窗口间共享中英状态", "global_ascii")
        toggle("在输入框内显示编码", "style/inline_preedit")
        toggle("在输入框内显示当前候选", "style/inline_candidate")
        restore("行内设置跟随主题", ["style/inline_preedit", "style/inline_candidate"])
        Picker("行内候选窗对齐", selection: string("style/inline_candidate_anchor")) {
          Text("自动（换行后跟随光标）").tag("auto")
          Text("编码起点").tag("preedit_start")
          Text("跟随光标").tag("caret")
        }
        number(FrontendSettings.chord)
      }
      card("候选窗口交互") {
        Picker("滚轮操作", selection: string("style/scroll_behavior")) {
          Text("翻页").tag("page")
          Text("逐项移动").tag("candidate")
          Text("关闭").tag("none")
        }
        Picker("鼠标悬停", selection: string("style/hover_type")) {
          Text("仅高亮").tag("semi_hilite")
          Text("移到该候选，按空格确认").tag("hilite")
          Text("关闭").tag("none")
        }
      }
      card("状态提示") {
        Picker("输入状态提示", selection: string("show_notifications_when")) {
          Text("适时").tag("appropriate")
          Text("总是").tag("always")
          Text("关闭").tag("never")
        }
        Picker("提示文字", selection: string("style/status_message_type")) {
          Text("优先简短标签").tag("mix")
          Text("简短").tag("short")
          Text("完整").tag("long")
        }
        if model.frontend[text: "show_notifications_when"] != "never" {
          notificationChoices
        }
        toggle("允许方案单独指定提示项目", "allow_schema_status_options")
        toggle("在鼠标指针处显示提示", "style/ascii_tip_follow_cursor")
        number(FrontendSettings.timeout)
        toggle("在菜单栏显示中英状态", "status_icon/show")
      }
    }
    .disabled(model.busy)
  }

  private var schemePage: some View {
    Group {
      HStack {
        Button("打开方案目录", action: model.showData)
        Button("导入方案", action: model.importScheme).disabled(model.busy)
        if let progress = model.modelDownload {
          ProgressView(progress).progressViewStyle(.linear).frame(width: 100)
        } else {
          Button("下载语法模型", action: model.downloadModel).disabled(model.busy)
        }
        Button("刷新列表", action: model.reload).disabled(model.busy)
        Spacer()
      }
      Text(model.guide == .selection ? "勾选要使用的输入方案，再选择首选方案。" :
             model.guide == .runtime ? "按方案分别调整输入选项，修改即时生效。" :
             "勾选方案后点击部署。展开已部署的方案，可即时调整该方案的设置。")
        .font(.callout).foregroundStyle(gray(chrome.muted))
      if model.available.isEmpty {
        Text(model.busy ? "正在部署输入方案…" : "未发现可用方案").foregroundStyle(gray(chrome.muted))
      }
      ForEach(orderedSchemes.filter { model.guide != .runtime || model.enabled.contains($0.id) }) { schema in
        let enabled = model.enabled.contains(schema.id)
        card {
          HStack {
            Toggle(schema.name, isOn: Binding(
              get: { model.enabled.contains(schema.id) },
              set: { model.setEnabled(schema.id, $0) }
            )).toggleStyle(.checkbox).disabled(model.busy || (enabled && model.enabled.count == 1))
            Spacer()
            if model.enabled.first == schema.id {
              Text("首选方案").font(.caption).foregroundStyle(gray(chrome.muted))
            } else if enabled {
              Button("设为首选") { model.makeFirst(schema.id) }.disabled(model.busy)
            }
          }
          .disabled(model.guide == .runtime)
          Text(schema.id).font(.caption).foregroundStyle(gray(chrome.muted))
          if enabled && model.deployed.contains(schema.id) && model.guide != .selection {
            DisclosureGroup("更多设置", isExpanded: schemeExpansion(schema.id)) {
              if let settings = model.options[schema.id] {
                if settings.isEmpty {
                  Text("此方案没有运行时选项").foregroundStyle(gray(chrome.muted))
                }
                ForEach(settings) { setting in
                  runtimeRow(setting, schema: schema.id)
                }
              } else if model.expanded.contains(schema.id) {
                HStack {
                  Text("无法读取此方案的运行时设置").foregroundStyle(gray(chrome.muted))
                  Button("重试") { model.loadOptions(schema.id) }
                }
              }
            }
            .disabled(model.busy)
          } else if enabled && !model.deployed.contains(schema.id) {
            Text("部署后可设置此方案的运行时选项").font(.caption).foregroundStyle(gray(chrome.muted))
          }
        }
      }
    }
  }

  private var orderedSchemes: [Scheme] {
    model.enabled.compactMap { id in model.available.first { $0.id == id } } +
      model.available.filter { !model.enabled.contains($0.id) }
  }

  private func schemeExpansion(_ id: String) -> Binding<Bool> {
    Binding(get: { model.expanded.contains(id) }, set: { model.expand(id, $0) })
  }

  @ViewBuilder private func runtimeRow(_ setting: RuntimeSetting, schema: String) -> some View {
    Group {
      if setting.mode == kRimeSettingBoolean {
        Toggle(setting.label, isOn: Binding(
          get: { setting.selected.contains("true") },
          set: { model.apply(setting, values: [$0 ? "true" : "false"], to: schema) }
        )).toggleStyle(.checkbox)
      } else if setting.mode == kRimeSettingMultiple {
        VStack(alignment: .leading, spacing: 6) {
          Text(setting.label).font(.callout.weight(.medium))
          LazyVGrid(columns: [GridItem(.adaptive(minimum: 110), alignment: .leading)], alignment: .leading) {
            ForEach(setting.choices) { choice in
              Toggle(choice.label, isOn: Binding(
                get: { choice.selected },
                set: { on in
                  let current = setting.selected.filter { $0 != choice.id }
                  model.apply(setting, values: on ? current + [choice.id] : current, to: schema)
                }
              )).toggleStyle(.checkbox)
            }
          }
        }
      } else if let current = setting.selected.first ?? setting.choices.first?.id {
        Picker(setting.label, selection: Binding(get: { current }, set: {
          model.apply(setting, values: [$0], to: schema)
        })) {
          ForEach(setting.choices) { Text($0.label).tag($0.id) }
        }
      }
    }
    .padding(.vertical, 5)
    .disabled(model.busy || setting.fixed)
    .accessibilityIdentifier("runtime.\(schema).\(setting.id)")
    if setting.fixed {
      Text("方案固定").font(.caption).foregroundStyle(gray(chrome.muted))
    }
  }

  private var applicationsPage: some View {
    let configured = model.frontend.applicationIDs
    let apps = chosenApp.isEmpty || configured.contains(chosenApp) ? configured : (configured + [chosenApp]).sorted()
    let selected = apps.contains(chosenApp) ? chosenApp : (apps.first ?? "")
    return Group {
      card {
        HStack {
          Picker("应用", selection: Binding(get: { selected }, set: { chosenApp = $0 })) {
            if apps.isEmpty { Text("请选择应用").tag("") }
            ForEach(apps, id: \.self) { app in Text(app).tag(app) }
          }.disabled(apps.isEmpty)
          Button("运行中的应用…") { runningApps = true }
          Button("浏览…", action: chooseApplication)
        }
      }
      if !selected.isEmpty {
        card {
          applicationFlag("初始中英状态", app: selected, option: "ascii_mode", on: "英文", off: "中文")
          applicationFlag("初始标点", app: selected, option: "ascii_punct", on: "英文", off: "中文")
          applicationFlag("初始字宽", app: selected, option: "full_shape", on: "全角", off: "半角")
          applicationInline(selected)
          applicationFlag("退出 Vim 插入模式时切换到英文", app: selected, option: "vim_mode")
          applicationFlag("直接上屏前建立标记文本", app: selected, option: "force_marked_text_for_direct_commit")
        }
        card("其他方案开关") {
          let options = model.frontend.customOptions(for: selected)
          ForEach(options, id: \.self) { option in
            applicationFlag(option, app: selected, option: option)
          }
          HStack {
            TextField("开关名称", text: $newOption, prompt: Text("例如 simplification"))
            Button("添加") {
              model.frontend.setApplicationFlag(true, app: selected, option: newOption)
              newOption = ""
            }.disabled(!FrontendSettings.validOption(newOption) || options.contains(newOption))
          }
          Text("填写方案中已有的布尔开关名。恢复默认会移除本应用的覆盖。")
            .font(.caption).foregroundStyle(.secondary)
        }
      }
    }
    .disabled(model.busy)
    .onChange(of: selected) { _ in newOption = "" }
  }

  private func chooseApplication() {
    let panel = NSOpenPanel()
    panel.directoryURL = URL(fileURLWithPath: "/Applications", isDirectory: true)
    panel.allowedContentTypes = [.applicationBundle]
    panel.treatsFilePackagesAsDirectories = false
    guard panel.runModal() == .OK, let url = panel.url, let app = Bundle(url: url)?.bundleIdentifier,
          !app.isEmpty, !app.contains("/") else { return }
    chosenApp = app
  }

  private func applicationInline(_ app: String) -> some View {
    Picker("行内预编辑", selection: Binding(
      get: {
        if model.frontend.applicationFlag(app, "no_inline") == true { return 0 }
        return model.frontend.applicationFlag(app, "inline") == true ? 1 : -1
      },
      set: { value in
        model.frontend.setApplicationFlag(value < 0 ? nil : value == 0, app: app, option: "no_inline")
        model.frontend.setApplicationFlag(value < 0 ? nil : value == 1, app: app, option: "inline")
      }
    )) {
      Text("恢复默认").tag(-1)
      Text("启用").tag(1)
      Text("关闭").tag(0)
    }
  }

  private func applicationFlag(_ title: String, app: String, option: String,
                               on: String = "启用", off: String = "关闭") -> some View {
    Picker(title, selection: Binding(
      get: { model.frontend.applicationFlag(app, option).map { $0 ? 1 : 0 } ?? -1 },
      set: { value in model.frontend.setApplicationFlag(value < 0 ? nil : value == 1, app: app, option: option) }
    )) {
      Text("恢复默认").tag(-1)
      Text(on).tag(1)
      Text(off).tag(0)
    }
  }

  private var resourcePage: some View {
    let catalog = model.resources
    let target = catalog.targets.first { $0.id == targetID } ?? catalog.targets.first
    let asset = catalog.assets.first { $0.id == assetID } ?? catalog.assets.first
    let bindings = catalog.bindings.filter { $0.kind == target?.kind && $0.symbol == target?.symbol }
    return VStack(alignment: .leading, spacing: 14) {
      card("方案与挂载位置") {
        if let target {
          HStack {
            Picker("挂载到", selection: Binding(get: { target.id }, set: { targetID = $0 })) {
              ForEach(catalog.targets) { Text($0.displayName).tag($0.id) }
            }
            Button("导入并挂载") { model.resource("import", target: target) }
          }
          if !target.warning.isEmpty { Text(target.warning).foregroundStyle(.orange) }
          Text(target.kind == "AUXILIARY"
               ? "辅助码每次挂载一份。停用或移除后使用方案原有的辅助码。"
               : "同名资源由方案共用。取消勾选可暂时停用，移除挂载后仍保留文件。")
            .font(.callout).foregroundStyle(gray(chrome.muted))
          ForEach(bindings) { item in
            HStack {
              Toggle(item.file, isOn: Binding(get: { item.enabled }, set: { on in
                model.resource(on ? "enable" : "disable", target: target, file: item.file)
              })).toggleStyle(.checkbox)
              Spacer()
              Button("重新导入") { model.resource("replace", target: target, file: item.file) }
              Button("移除挂载") { model.resource("remove", target: target, file: item.file) }
            }
          }
        } else { Text("请先启用并部署含词库资源的方案。") }
      }
      card("已导入的资源") {
        if let asset {
          HStack {
            Picker("文件", selection: Binding(get: { asset.id }, set: { assetID = $0 })) {
              ForEach(catalog.assets) { Text($0.file).tag($0.id) }
            }
            Button("挂载") { model.resource("attach", target: target, file: asset.file) }
              .disabled(asset.kind != target?.kind || bindings.contains { $0.file == asset.file })
            Button("删除文件", role: .destructive) {
              model.resource("delete", target: nil, file: asset.file, kind: asset.kind)
            }.disabled(catalog.bindings.contains { $0.kind == asset.kind && $0.file == asset.file })
          }
          Text("删除文件前，请先移除所有挂载，包括已停用的挂载。").font(.callout)
        } else { Text("暂无导入的文件") }
      }
    }.disabled(model.busy).onAppear { model.readResources() }
      .onChange(of: model.busy) { busy in if !busy { model.readResources() } }
  }

  private var dataPage: some View {
    let name = model.dictionaries.contains(chosenDictionary) ? chosenDictionary : (model.dictionaries.first ?? "")
    return Group {
      card("用户词管理") {
        if name.isEmpty {
          Text("暂无本地用户词典").foregroundStyle(gray(chrome.muted))
        } else {
          Picker("用户词典", selection: Binding(get: { name }, set: { chosenDictionary = $0 })) {
            ForEach(model.dictionaries, id: \.self) { Text($0).tag($0) }
          }
          HStack {
            ForEach(DictionaryAction.allCases, id: \.self) { action in
              Button(action.rawValue) { model.manage(action, name: name) }
            }
          }
          Text("备份写入同步目录。恢复和导入会合并同名快照，操作期间输入会短暂停止。")
            .font(.callout).foregroundStyle(gray(chrome.muted))
        }
      }
      .disabled(model.busy)
      .onAppear { model.reloadDictionaries() }
      card("用户数据") {
        if let directory = model.syncDirectory {
          LabeledContent("同步目录", value: directory.path).textSelection(.enabled)
        }
        Button("打开用户目录", action: model.showData)
        LabeledContent("同步 ID", value: model.syncID).textSelection(.enabled)
        HStack {
          Button("修改同步目录") { model.editSyncLocation(changeID: false) }
          Button("修改同步 ID") { model.editSyncLocation(changeID: true) }
          Button("同步用户数据", action: model.sync)
        }.disabled(model.busy)
      }
      card("WebDAV") {
        WebDavEditor(model: model).disabled(model.busy)
      }
    }
  }

  private func pathRow(_ url: URL) -> some View {
    HStack {
      Text(url.path).textSelection(.enabled).font(.callout)
      Spacer()
      Button("复制路径") {
        NSPasteboard.general.clearContents()
        NSPasteboard.general.setString(url.path, forType: .string)
      }
    }
  }

  private var maintenancePage: some View {
    Group {
      card("用户数据目录") {
        if let current = RimePreferences.userDirectory {
          pathRow(current)
          let next = model.nextDirectory ?? WanxiangApp.defaultUserDir.path
          if next != current.path {
            Text("下次启动时使用 \(next)").font(.callout).textSelection(.enabled)
          }
        }
        HStack {
          Button("更改目录") { model.chooseDirectory(reset: false) }
          Button("恢复默认目录") { model.chooseDirectory(reset: true) }
          Button("打开文件夹", action: model.showData)
        }.disabled(model.busy || model.modelDownload != nil)
        Text("重启输入法后生效，原有文件不会自动迁移。").font(.caption).foregroundStyle(.secondary)
      }
      card("维护") {
        HStack {
          Button("重新部署", action: model.redeploy).disabled(model.busy)
          Button("打开日志目录", action: model.showLogs)
        }
      }
    }
  }

  private var updatesPage: some View {
    card("语法模型（DLM）") {
      if let file = model.modelFile { pathRow(file) }
      if let size = model.modelBytes {
        LabeledContent("用户模型", value: ByteCountFormatter.string(fromByteCount: size, countStyle: .file))
      } else {
        Text("用户目录中尚无语法模型").foregroundStyle(.secondary)
      }
      if let progress = model.modelDownload {
        ProgressView(progress).progressViewStyle(.linear)
      } else {
        Button(model.modelBytes == nil ? "下载语法模型" : "更新语法模型", action: model.downloadModel)
          .disabled(model.busy)
      }
      Text("下载可在后台继续。中断后重新下载会从有效断点继续，完成校验后在输入空闲时自动部署。")
        .font(.caption).foregroundStyle(.secondary)
      Link("查看模型发布页", destination: URL(string: "https://github.com/amzxyz/rime-wanxiang-data/releases/tag/LTS")!)
    }.onAppear { model.reloadDictionaries() }
  }

  private var aboutPage: some View {
    card(WanxiangApp.name) {
      LabeledContent("版本", value: WanxiangApp.version)
      Button("打开设置向导", action: model.startGuide).disabled(model.busy)
      Link("正式版本", destination: WanxiangApp.releases)
      Link("macOS 测试包", destination: WanxiangApp.builds)
      Link("鼠须管上游", destination: URL(string: "https://github.com/rime/squirrel")!)
    }
  }
}

func settingsGray(_ value: UInt8) -> Color {
  let channel = Double(value) / 255
  return Color(.sRGB, red: channel, green: channel, blue: channel, opacity: 1)
}

struct SettingsPrimaryButton: ButtonStyle {
  let palette: WanxiangSettingsColors
  @Environment(\.isEnabled) private var enabled

  func makeBody(configuration: Configuration) -> some View {
    let shade = configuration.isPressed ? palette.accent_pressed : palette.accent
    configuration.label
      .foregroundStyle(settingsGray(palette.on_accent))
      .padding(.horizontal, 16)
      .padding(.vertical, 7)
      .background(settingsGray(shade), in: RoundedRectangle(cornerRadius: 5))
      .opacity(enabled ? 1 : 0.4)
  }
}

private struct WebDavEditor: View {
  @ObservedObject var model: SettingsWindow

  var body: some View {
    VStack(alignment: .leading, spacing: 10) {
      Toggle("同步时使用 WebDAV", isOn: $model.remote.enabled)
      HStack {
        Picker("服务器", selection: $model.remote.scheme) {
          Text("https").tag("https")
          Text("http").tag("http")
        }.fixedSize()
        TextField("example.com", text: $model.remote.host)
      }
      LabeledContent("端口") {
        TextField("5006", value: $model.remote.port, format: .number.grouping(.never)).frame(width: 96)
      }
      LabeledContent("远端相对目录") { TextField("home/rime-sync", text: $model.remote.folder) }
      LabeledContent("账号") { TextField("用户名", text: $model.remote.account) }
      LabeledContent("密码") {
        SecureField("留空沿用已保存的密码", text: Binding(
          get: { model.remote.password ?? "" }, set: { model.remote.password = $0 }))
      }
      HStack {
        Button("测试连接") { model.saveRemote(test: true) }
        Button("保存") { model.saveRemote() }
        Button("立即同步") { model.saveRemote(now: true) }.disabled(!model.remote.enabled)
      }
      HStack {
        Picker("定时同步", selection: Binding(get: { model.remote.mode }, set: {
          model.remote.mode = $0
          model.remote.minutes = $0 == 2 ? 540 : $0 == 1 ? 60 : 0
        })) {
          Text("关闭").tag(0)
          Text("按间隔").tag(1)
          Text("每天").tag(2)
        }
        if model.remote.mode == 1 {
          TextField("分钟", value: $model.remote.minutes, format: .number.grouping(.never)).frame(width: 70)
          Text("分钟")
        } else if model.remote.mode == 2 {
          DatePicker("", selection: Binding(get: {
            let day = Calendar.current.startOfDay(for: Date())
            return Calendar.current.date(bySettingHour: model.remote.minutes / 60,
              minute: model.remote.minutes % 60, second: 0, of: day) ?? day
          }, set: {
            let parts = Calendar.current.dateComponents([.hour, .minute], from: $0)
            model.remote.minutes = (parts.hour ?? 0) * 60 + (parts.minute ?? 0)
          }), displayedComponents: .hourAndMinute).labelsHidden()
        }
      }.disabled(!model.remote.enabled)
    }
  }
}
