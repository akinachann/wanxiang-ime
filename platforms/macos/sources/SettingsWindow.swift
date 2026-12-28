/* SPDX-License-Identifier: GPL-3.0-or-later */
import AppKit
import SwiftUI

@MainActor
final class SettingsWindow: ObservableObject {
  enum GuideStep: String, CaseIterable {
    case selection = "选择方案"
    case deployment = "部署方案"
    case theme = "选择配色"
    case runtime = "方案设置"
  }

  private static let didGuide = "WanxiangSetupCompleted"
  @Published private(set) var guide: GuideStep?
  @Published private(set) var available: [Scheme] = []
  @Published private(set) var applied: [String] = []
  @Published private(set) var deployed = Set<String>()
  @Published private(set) var enabled: [String] = []
  @Published private(set) var expanded = Set<String>()
  @Published private(set) var options: [String: [RuntimeSetting]] = [:]
  @Published private(set) var busy = false
  @Published private(set) var modelDownload: Progress?
  @Published private(set) var statusChoices = RimePreferences.commonStatusChoices
  @Published private(set) var themes: [Scheme] = []
  @Published private(set) var dictionaries: [String] = []
  @Published private(set) var syncDirectory: URL?
  @Published private(set) var nextDirectory = UserDefaults.standard.string(forKey: WanxiangApp.directoryKey)
  @Published private(set) var modelBytes: Int64?
  var modelFile: URL? { RimePreferences.userDirectory?.appendingPathComponent("wanxiang-lts-zh-hans.dlm") }
  @Published var message = ""
  @Published private(set) var syncID = ""
  @Published private(set) var resources = ResourceCatalog()
  @Published var remote = RemoteSettings()
  private var loadedRemote = false
  private var editingRemote = false
  private var resourceGeneration = 0
  @Published var frontend = FrontendSettings()

  private var importing = false
  private var savedFrontend = FrontendSettings()
  private var window: NSWindow?
  private unowned let owner: SquirrelApplicationDelegate

  init(owner: SquirrelApplicationDelegate) {
    self.owner = owner
  }

  func show() {
    reload()
    if window == nil {
      if !UserDefaults.standard.bool(forKey: Self.didGuide) { guide = .selection }
      let host = NSHostingController(rootView: PreferencesView(model: self))
      let created = NSWindow(contentViewController: host)
      created.title = "万象拼音 · 设置"
      created.setContentSize(NSSize(width: 920, height: 640))
      created.contentMinSize = NSSize(width: 710, height: 510)
      created.isReleasedWhenClosed = false
      created.center()
      window = created
    }
    window?.makeKeyAndOrderFront(nil)
    NSApp.activate(ignoringOtherApps: true)
  }

  func startGuide() {
    guard !busy, !schemesDirty, !appearanceDirty else {
      message = "请先处理未保存的修改"
      return
    }
    guide = .selection
    message = ""
  }

  func finishGuide() {
    guard !busy else { return }
    guide = nil
    UserDefaults.standard.set(true, forKey: Self.didGuide)
    message = "已退出向导"
  }

  func previousStep() {
    guard !busy else { return }
    switch guide {
    case .runtime: guide = .theme
    case .theme: guide = .selection
    default: return
    }
  }

  func nextStep() {
    guard !busy else { return }
    switch guide {
    case .selection:
      guard !enabled.isEmpty, !available.isEmpty else { return }
      if schemesDirty || !Set(enabled).isSubset(of: deployed) {
        saveSchemes()
      } else {
        guide = .theme
      }
    case .theme:
      saveFrontend()
      guard !appearanceDirty else { return }
      guide = .runtime
      for id in enabled { expand(id, true) }
    case .runtime:
      finishGuide()
      message = "设置完成"
    default: break
    }
  }

  func reload() {
    busy = importing || editingRemote || owner.synchronizing || owner.managingDictionary || owner.rimeAPI.is_maintenance_mode()
    guard !busy else { return }
    reloadDictionaries()
    guard let schemes = RimePreferences.schemas() else {
      available = []
      deployed = []
      options = [:]
      message = "无法读取输入方案，请刷新重试"
      return
    }
    let known = Set(schemes.available.map(\.id))
    enabled = schemesDirty ? enabled.filter { known.contains($0) } : schemes.enabled
    applied = schemes.enabled
    deployed = schemes.deployed
    available = schemes.available
    pruneOptions()
    for id in expanded { loadOptions(id) }
    reloadFrontend()
  }

  private func pruneOptions() {
    expanded.formIntersection(deployed.intersection(enabled))
    options = options.filter { expanded.contains($0.key) }
  }

  func setEnabled(_ id: String, _ on: Bool) {
    guard !busy, available.contains(where: { $0.id == id }), enabled.contains(id) != on else { return }
    if on {
      enabled.append(id)
    } else {
      guard enabled.count > 1 else { return }
      enabled.removeAll { $0 == id }
    }
    pruneOptions()
  }

  func makeFirst(_ id: String) {
    guard !busy, let index = enabled.firstIndex(of: id) else { return }
    enabled.remove(at: index)
    enabled.insert(id, at: 0)
  }

  func expand(_ id: String, _ open: Bool) {
    guard !busy, enabled.contains(id), deployed.contains(id) else { return }
    if open {
      expanded.insert(id)
      loadOptions(id)
    } else {
      expanded.remove(id)
      options[id] = nil
    }
  }

  func runtimeDidChange(session: RimeSessionId) {
    guard !busy, !expanded.isEmpty, let id = RimePreferences.schemaID(of: session),
          expanded.contains(id) else { return }
    loadOptions(id)
  }

  private func reloadFrontend() {
    let current = FrontendSettings(owner.config)
    var merged = current
    for (key, value) in frontend.changes(from: savedFrontend) {
      merged.apply(value, at: key)
    }
    savedFrontend = current
    frontend = merged
    themes = owner.config?.colorSchemes() ?? []
  }

  func loadStatusChoices() {
    guard !busy else { return }
    statusChoices = RimePreferences.statusChoices(for: applied.filter { deployed.contains($0) })
  }

  func loadOptions(_ id: String) {
    guard !busy, expanded.contains(id), enabled.contains(id), deployed.contains(id) else { return }
    options[id] = RimePreferences.settings(schema: id, session: owner.sessions(for: id).first ?? 0)
  }

  func apply(_ setting: RuntimeSetting, values: [String], to id: String) {
    guard !busy, setting.schemaID == id, expanded.contains(id), enabled.contains(id),
          deployed.contains(id), !setting.fixed else { return }
    let sessions = owner.sessions(for: id)
    let changed = RimePreferences.select(schema: id, group: setting.id, values: values, sessions: sessions)
    loadOptions(id)
    owner.refreshCandidateDisplay(sessions: sessions)
    message = changed ? "已应用 · 即时生效" : "内核未能保存设置，已重新读取选项"
  }

  func saveSchemes() {
    guard !busy, !enabled.isEmpty else { return }
    guard !schemesDirty || RimePreferences.saveSchemas(enabled) else {
      message = "未能保存输入方案"
      return
    }
    if guide == .selection { guide = .deployment }
    redeploy()
  }

  func redeploy() {
    guard !busy else { return }
    message = "正在部署…"
    owner.deploy()
    busy = owner.rimeAPI.is_maintenance_mode()
  }

  func maintenanceFinished(success: Bool) {
    message = success ? "操作完成" : "操作失败，详情见日志"
    let target = enabled
    reload()
    if guide == .deployment {
      let ready = success && !busy && applied == target && Set(target).isSubset(of: deployed)
      guide = ready ? .theme : .selection
      if !ready { message = "方案未全部部署，请检查选择后重试" }
    }
  }

  func sync() {
    guard !busy else { return }
    message = owner.syncUserData() ? "正在同步…" : "无法启动同步"
    busy = owner.synchronizing || owner.rimeAPI.is_maintenance_mode()
  }

  var appearanceDirty: Bool { frontend != savedFrontend }
  var schemesDirty: Bool { enabled != applied }
  func discardFrontend() { frontend = savedFrontend }
  func discardSchemes() {
    enabled = applied
    pruneOptions()
  }

  func saveFrontend() {
    guard !busy, appearanceDirty else { return }
    let format = frontend[text: "style/candidate_format"]
    if frontend.hasOverride(["style/candidate_format"]) && !format.contains("[candidate]") && !format.contains("%@") {
      message = "候选显示格式须包含 [candidate]"
      return
    }
    guard RimePreferences.saveAppearance(frontend.changes(from: savedFrontend)) else {
      message = "无法应用设置，请查看日志"
      return
    }
    // All changes in the macOS preference draft were saved in one patch.
    savedFrontend = frontend
    appearanceChanged("设置已应用")
  }

  func preview(scheme: String, dark: Bool, colors: [String: RimePreferences.AppearanceValue] = [:]) -> SquirrelTheme {
    frontend.preview(over: owner.config, from: savedFrontend, scheme: scheme, dark: dark, colors: colors)
  }

  func themeDraft(_ scheme: Scheme, dark: Bool, copy: Bool) -> CandidateThemeDraft {
    var draft = CandidateThemeDraft(theme: scheme, dark: dark, copy: copy)
    if copy && scheme.id == "native" {
      let theme = preview(scheme: scheme.id, dark: dark)
      NSAppearance(named: dark ? .darkAqua : .aqua)?.performAsCurrentDrawingAppearance {
        for field in ThemeColor.allCases {
          draft.colors[field.rawValue] = ThemeColor.encode(field.color(in: theme), in: .sRGB)
        }
      }
    }
    return draft
  }

  func colorSpace(for scheme: String) -> NSColorSpace {
    owner.config?.getString("preset_color_schemes/\(scheme)/color_space") == "display_p3" ? .displayP3 : .sRGB
  }

  func save(theme draft: CandidateThemeDraft) -> Bool {
    guard !busy else { return false }
    let key = draft.dark ? "style/color_scheme_dark" : "style/color_scheme"
    let changes: [(String, RimePreferences.AppearanceValue)] = draft.isExisting ? [] : [(key, .text(draft.id))]
    guard RimePreferences.saveAppearance(changes, theme: .save(draft)) else {
      message = "无法保存主题，请查看日志"
      return false
    }
    if !draft.isExisting {
      frontend[text: key] = draft.id
      savedFrontend[text: key] = draft.id
    }
    appearanceChanged("主题已保存")
    return true
  }

  func remove(theme: Scheme) {
    guard !busy, theme.id.hasPrefix(CandidateThemeDraft.prefix) else { return }
    let replacements = [("style/color_scheme", "native"), ("style/color_scheme_dark", "")]
    let changes: [(String, RimePreferences.AppearanceValue)] = replacements
      .filter { savedFrontend[text: $0.0] == theme.id }
      .map { ($0.0, .text($0.1)) }
    guard RimePreferences.saveAppearance(changes, theme: .remove(theme.id)) else {
      message = "无法删除主题，请查看日志"
      return
    }
    for (key, fallback) in replacements {
      if savedFrontend[text: key] == theme.id { savedFrontend[text: key] = fallback }
      if frontend[text: key] == theme.id { frontend[text: key] = fallback }
    }
    appearanceChanged("主题已删除")
  }

  private func appearanceChanged(_ status: String) {
    owner.loadSettings()
    owner.refreshCandidateDisplay()
    reloadFrontend()
    message = status
  }

  func reloadDictionaries() {
    guard !busy else { return }
    modelBytes = modelFile.flatMap { (try? $0.resourceValues(forKeys: [.fileSizeKey]))?.fileSize }.map { Int64($0) }
    dictionaries = RimePreferences.userDirectory.map { UserDictionary.names(in: $0) } ?? []
    syncDirectory = UserDictionary.syncDirectory
    if let id = owner.rimeAPI.get_user_id() { syncID = String(cString: id) }
    if !loadedRemote, let path = RimePreferences.userDirectory?.path {
      do {
        remote = try DesktopData.options(path)
        loadedRemote = true
      } catch { message = error.localizedDescription }
    }
  }

  func manage(_ action: DictionaryAction, name: String) {
    guard !busy, dictionaries.contains(name) else { return }
    let filename = name + ".userdb.tsv"
    var file: URL?
    if action != .backup {
      let panel = NSOpenPanel()
      let exporting = action == .exportFile
      panel.canChooseDirectories = exporting
      panel.canChooseFiles = !exporting
      panel.allowsMultipleSelection = false
      if action == .restore { panel.directoryURL = syncDirectory }
      panel.message = exporting ? "选择导出 \(filename) 的位置，已有文件不会被覆盖。" :
        "选择 \(filename)，确认后将合并到本机词典「\(name)」。"
      panel.prompt = exporting ? "导出" : "确认合并"
      guard panel.runModal() == .OK, let selection = panel.url, !busy else { return }
      file = exporting ? selection.appendingPathComponent(filename) : selection
      guard file?.lastPathComponent == filename else {
        message = "请选择与当前词典同名的 \(filename)。"
        return
      }
    }
    guard owner.runDictionaryJob(action, name: name, file: file, completion: { [weak self] ok in
      self?.message = ok ? "\(action.rawValue)完成" : "\(action.rawValue)失败，请检查文件与日志。"
      self?.reload()
    }) else {
      message = "输入法正在维护，请稍后重试。"
      return
    }
    busy = true
    message = "正在\(action.rawValue)用户词典…"
  }

  func downloadModel() {
    guard !busy, modelDownload == nil, let user = RimePreferences.userDirectory else { return }
    let confirm = NSAlert()
    confirm.messageText = "下载语法模型"
    confirm.informativeText = "下载官方 DLM 到用户目录，替换同名模型并自动部署？"
    confirm.addButton(withTitle: "下载")
    confirm.addButton(withTitle: "取消")
    guard confirm.runModal() == .alertFirstButtonReturn, !busy else { return }
    let progress = Progress(totalUnitCount: 100)
    modelDownload = progress
    message = "正在下载语法模型…"
    Task {
      defer { modelDownload = nil }
      do {
        try await Task.detached(priority: .utility) {
          try DesktopData.downloadModel(user.path, progress: progress)
        }.value
        message = "模型已下载，等待空闲后部署…"
        while busy || !owner.canDeployModel || NSApp.modalWindow != nil {
          try await Task.sleep(nanoseconds: 750_000_000)
        }
        redeploy()
      } catch { message = error.localizedDescription }
    }
  }

  func importScheme() {
    guard !busy else { return }
    let panel = NSOpenPanel()
    panel.canChooseDirectories = true
    panel.canChooseFiles = false
    panel.allowsMultipleSelection = false
    panel.message = "选择含 .schema.yaml 的可信方案目录。方案可能包含 Lua 脚本，已有文件保持原样。"
    panel.prompt = "导入方案"
    guard panel.runModal() == .OK, let folder = panel.url, let target = RimePreferences.userDirectory,
          !busy, !owner.rimeAPI.is_maintenance_mode() else { return }
    importing = true
    busy = true
    message = "正在导入方案…"
    Task {
      defer {
        importing = false
        reload()
      }
      do {
        let count = try await Task.detached(priority: .userInitiated) {
          try SchemeImport.copy(from: folder, to: target)
        }.value
        message = "已补充 \(count) 个文件，请勾选需要启用的方案。"
      } catch {
        message = "导入未完成，请检查方案目录、文件权限和符号链接。"
      }
    }
  }

  func editSyncLocation(changeID: Bool) {
    guard !busy, let user = RimePreferences.userDirectory, let syncDirectory else { return }
    var id = syncID
    var directory = syncDirectory
    if changeID {
      let dialog = NSAlert()
      dialog.messageText = "修改同步 ID"
      dialog.informativeText = "同时重命名当前设备的本地快照目录。每台设备应使用不同的 ID。"
      let input = NSTextField(string: id)
      input.frame = NSRect(x: 0, y: 0, width: 320, height: 24)
      dialog.accessoryView = input
      dialog.addButton(withTitle: "确定")
      dialog.addButton(withTitle: "取消")
      guard dialog.runModal() == .alertFirstButtonReturn else { return }
      id = input.stringValue.trimmingCharacters(in: .whitespacesAndNewlines)
    } else {
      let picker = NSOpenPanel()
      picker.message = "选择本地同步目录，原目录的数据不会移动。"
      picker.canChooseFiles = false
      picker.canChooseDirectories = true
      picker.canCreateDirectories = true
      picker.directoryURL = directory
      guard picker.runModal() == .OK, let url = picker.url else { return }
      directory = url
    }
    guard !busy, !owner.synchronizing, !owner.rimeAPI.is_maintenance_mode() else { return }
    do {
      try DesktopData.relocate(user.path, to: directory.path, id: id)
      reloadDictionaries()
      message = "同步设置已更新"
    } catch { message = error.localizedDescription }
  }

  func saveRemote(test: Bool = false, now: Bool = false) {
    guard !busy, let user = RimePreferences.userDirectory?.path else { return }
    let settings = remote
    editingRemote = true
    busy = true
    message = test ? "正在测试连接…" : "正在保存…"
    Task {
      let result = await Task.detached {
        Result { try DesktopData.configure(user, settings: settings, test: test) }
      }.value
      editingRemote = false
      reload()
      switch result {
      case .success:
        message = test ? "连接成功" : "WebDAV 设置已保存"
        if !test {
          remote.password = nil
          owner.reloadSchedule()
          if now { sync() }
        }
      case .failure(let error): message = error.localizedDescription
      }
    }
  }

  func readResources() {
    guard !busy, let path = RimePreferences.userDirectory?.path else { return }
    resourceGeneration += 1
    let generation = resourceGeneration
    Task {
      let result = await Task.detached { Result { try DesktopData.library(path) } }.value
      guard !busy, generation == resourceGeneration else { return }
      switch result {
      case .success(let value): resources = value
      case .failure(let error): resources = ResourceCatalog(); message = error.localizedDescription
      }
    }
  }

  func resource(_ op: String, target: ResourceCatalog.Target?, file: String = "", kind: String = "") {
    guard !busy, target != nil || op == "delete" else { return }
    var paths = [String]()
    let type = kind.isEmpty ? (target?.kind ?? "") : kind
    if op == "import" || op == "replace" {
      guard let target else { return }
      let panel = NSOpenPanel()
      panel.allowsMultipleSelection = op == "import" && type != "AUXILIARY"
      panel.message = "选择 \(target.suffix) 文件"
      guard panel.runModal() == .OK, !busy else { return }
      guard panel.urls.allSatisfy({ $0.lastPathComponent.hasSuffix(target.suffix) }),
            op != "replace" || panel.url?.lastPathComponent == file else {
        message = "请选择正确格式的文件，重新导入时文件名需相同。"
        return
      }
      paths = panel.urls.map(\.path)
      if panel.urls.contains(where: { url in resources.assets.contains { $0.kind == type && $0.file == url.lastPathComponent } }) {
        let confirm = NSAlert()
        confirm.messageText = "更新同名文件和引用它的所有挂载？"
        confirm.addButton(withTitle: "更新")
        confirm.addButton(withTitle: "取消")
        guard confirm.runModal() == .alertFirstButtonReturn else { return }
      }
    } else if op == "delete" {
      let confirm = NSAlert()
      confirm.messageText = "永久删除已导入的 \(file)？"
      confirm.addButton(withTitle: "删除")
      confirm.addButton(withTitle: "取消")
      guard confirm.runModal() == .alertFirstButtonReturn else { return }
    }
    let request: [String: Any] = ["action": op, "scheme": target?.scheme ?? "", "symbol": target?.symbol ?? "",
                                  "kind": type, "file": file, "paths": paths]
    guard !busy, let data = try? JSONSerialization.data(withJSONObject: request),
          owner.runResourceJob(String(decoding: data, as: UTF8.self), completion: { [weak self] text in
            self?.message = text
            self?.reload()
          }) else { message = "输入服务繁忙，请稍后重试"; return }
    busy = true
    message = "正在更新词库…"
  }

  func chooseDirectory(reset: Bool) {
    guard !busy, modelDownload == nil else { return }
    var next = WanxiangApp.defaultUserDir
    if !reset {
      let picker = NSOpenPanel()
      picker.canChooseDirectories = true
      picker.canChooseFiles = false
      picker.canCreateDirectories = true
      picker.allowsMultipleSelection = false
      picker.message = "请选择可信的用户目录，输入法会加载其中的方案和脚本。"
      guard picker.runModal() == .OK, let url = picker.url else { return }
      next = url.resolvingSymlinksInPath().standardizedFileURL
      guard WanxiangApp.validUserDir(next) else { message = "请选择可读写的用户目录"; return }
    }
    let confirm = NSAlert()
    confirm.messageText = "下次启动万象拼音时切换用户目录？"
    confirm.informativeText = "\(next.path)\n\n原目录和文件会保留。切换前请自行备份，程序不会搬移词典与方案。"
    confirm.addButton(withTitle: "确定")
    confirm.addButton(withTitle: "取消")
    guard confirm.runModal() == .alertFirstButtonReturn, !busy, modelDownload == nil else { return }
    nextDirectory = reset ? nil : next.path
    UserDefaults.standard.set(nextDirectory, forKey: WanxiangApp.directoryKey)
    message = "新目录将在下次启动万象拼音时生效"
  }

  func showData() { owner.openRimeFolder() }
  func showLogs() { owner.openLogFolder() }
}
