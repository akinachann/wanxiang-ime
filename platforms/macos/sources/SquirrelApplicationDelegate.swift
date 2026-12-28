//
//  SquirrelApplicationDelegate.swift
//  Squirrel
//
//  Created by Leo Liu on 5/6/24.
//

import UserNotifications
import AppKit
import InputMethodKit

final class SquirrelApplicationDelegate: NSObject, NSApplicationDelegate {
  static let rimeWikiURL = URL(string: "https://github.com/rime/home/wiki")!
  static let notificationIdentifier = "org.wanxiang.inputmethod.Wanxiang.status"

  let rimeAPI: RimeApi_stdbool = rime_get_api_stdbool().pointee
  var config: SquirrelConfig?
  var panel: SquirrelPanel?
  private var notificationPolicy = "appropriate"
  private var statusOptions = Set<String>()
  // The candidate panel is shared by all application input controllers.
  private(set) var panelSchema: String?
  private var globalAscii = false
  private var sharedAscii: Bool?
  private(set) var focusedSession: RimeSessionId = 0
  private var focusedSessionSharesAscii = false
  var showStatusIcon: Bool = true
  var statusItem: NSStatusItem?
  private var settingsWindow: SettingsWindow?
  private var knownSessions = Set<RimeSessionId>()
  private var initialized = false
  private let dictionaryJobs = DispatchGroup()
  private(set) var managingDictionary = false
  private var syncTimer: Timer?
  private enum SyncPhase { case idle, exporting, transferring, merging }
  private var syncPhase: SyncPhase = .idle
  private var syncMessage = ""
  var synchronizing: Bool { syncPhase != .idle }
  private(set) var appearanceRevision = 0

  func trackSession(_ id: RimeSessionId) {
    if id != 0 { knownSessions.insert(id) }
  }

  func forgetSession(_ id: RimeSessionId) {
    endFocus(id)
    knownSessions.remove(id)
  }

  func focus(_ session: RimeSessionId, sharesAscii: Bool) {
    guard session != 0 else { return }
    if focusedSession == session {
      guard sharesAscii != focusedSessionSharesAscii else { return }
    } else {
      endFocus(focusedSession)
      focusedSession = session
      if panel != nil, let id = RimePreferences.schemaID(of: session) {
        loadSettings(for: id)
      }
    }
    focusedSessionSharesAscii = sharesAscii
    if globalAscii, sharesAscii, let sharedAscii {
      rimeAPI.set_option(session, "ascii_mode", sharedAscii)
    }
  }

  func endFocus(_ session: RimeSessionId) {
    guard session != 0, session == focusedSession else { return }
    if globalAscii && focusedSessionSharesAscii && rimeAPI.find_session(session) {
      sharedAscii = rimeAPI.get_option(session, "ascii_mode")
    }
    focusedSession = 0
    focusedSessionSharesAscii = false
  }

  func refreshCandidateDisplay(sessions: [RimeSessionId]? = nil) {
    if focusedSession != 0 {
      panel?.inputController?.refreshCandidateDisplay(focusedSession: focusedSession, sessions: sessions)
    }
  }

  func sessions(for schema: String) -> [RimeSessionId] {
    knownSessions = knownSessions.filter { rimeAPI.find_session($0) }
    return knownSessions.sorted {
      if $0 == focusedSession { return $1 != focusedSession }
      if $1 == focusedSession { return false }
      return $0 < $1
    }.filter { RimePreferences.schemaID(of: $0) == schema }
  }

  @MainActor @objc func showPreferences() {
    if settingsWindow == nil { settingsWindow = SettingsWindow(owner: self) }
    settingsWindow?.show()
  }

  @MainActor func runtimeDidChange(session: RimeSessionId) {
    guard initialized, !rimeAPI.is_maintenance_mode() else { return }
    settingsWindow?.runtimeDidChange(session: session)
  }

  @MainActor func finishMaintenance(success: Bool) {
    guard initialized, !managingDictionary else { return }
    rimeAPI.join_maintenance_thread()
    _ = rimeAPI.deploy_config_file("squirrel.yaml", "config_version")
    loadSettings()
    if syncPhase == .exporting && success, let user = RimePreferences.userDirectory?.path {
      syncPhase = .transferring
      settingsWindow?.message = "正在同步 WebDAV…"
      DispatchQueue.global(qos: .utility).async {
        let result = Result { try DesktopData.transfer(user) }
        DispatchQueue.main.async { [weak self] in
          guard let self, self.initialized, self.syncPhase == .transferring else { return }
          switch result {
          case .success(let counts):
            self.syncMessage = "同步完成，上传 \(counts.0) 份，下载 \(counts.1) 份"
            if counts.1 > 0 {
              self.syncPhase = .merging
              self.mergeWhenIdle()
            } else { self.finishSync(self.syncMessage) }
          case .failure(let error): self.finishSync(error.localizedDescription)
          }
        }
      }
    } else if synchronizing {
      finishSync(success ? syncMessage : "同步失败，请检查输入法日志。")
    } else {
      settingsWindow?.maintenanceFinished(success: success)
    }
  }

  func applicationWillFinishLaunching(_ notification: Notification) {
    panel = SquirrelPanel(position: .zero)
    refreshStatusItem()
    addObservers()
  }

  func applicationWillTerminate(_ notification: Notification) {
    // swiftlint:disable:next notification_center_detachment
    NotificationCenter.default.removeObserver(self)
    DistributedNotificationCenter.default().removeObserver(self)
    panel?.hide()
    if let item = statusItem {
      NSStatusBar.system.removeStatusItem(item)
      statusItem = nil
    }
  }

  func updateStatusIcon(asciiMode: Bool, schemaLabel: String?) {
    DispatchQueue.main.async { [weak self] in
      self?.applyStatusIcon(asciiMode: asciiMode, schemaLabel: schemaLabel)
    }
  }

  @MainActor private func releaseSessions() {
    panel?.hide()
    endFocus(focusedSession)
    knownSessions.removeAll()
    rimeAPI.cleanup_all_sessions()
    rimeAPI.release_prewarm()
  }

  @MainActor func runDictionaryJob(_ action: DictionaryAction, name: String, file: URL?,
                                   completion: @escaping @MainActor (Bool) -> Void) -> Bool {
    guard initialized, !synchronizing, !managingDictionary, !rimeAPI.is_maintenance_mode() else { return false }
    managingDictionary = true
    releaseSessions()
    DispatchQueue.global(qos: .userInitiated).async(group: dictionaryJobs) {
      let ok = UserDictionary.perform(action, name: name, file: file)
      DispatchQueue.main.async {
        self.managingDictionary = false
        completion(ok)
      }
    }
    return true
  }

  @MainActor func deploy() {
    guard initialized, !synchronizing, !managingDictionary, !rimeAPI.is_maintenance_mode() else { return }
    config?.close()
    releaseSessions()
    if !rimeAPI.start_maintenance(true) {
      finishMaintenance(success: false)
    }
  }

  @MainActor func runResourceJob(_ request: String, completion: @escaping @MainActor (String) -> Void) -> Bool {
    guard initialized, !synchronizing, !managingDictionary, !rimeAPI.is_maintenance_mode(),
          let user = RimePreferences.userDirectory?.path else { return false }
    managingDictionary = true
    releaseSessions()
    DispatchQueue.global(qos: .userInitiated).async(group: dictionaryJobs) {
      let result = Result { try DesktopData.apply(user, request: request) }
      DispatchQueue.main.async {
        self.managingDictionary = false
        guard self.initialized else { return }
        switch result {
        case .success: completion("词库已更新")
        case .failure(let error): completion(error.localizedDescription)
        }
      }
    }
    return true
  }

  var canDeployModel: Bool {
    initialized && !synchronizing && !managingDictionary && !rimeAPI.is_maintenance_mode() && !composing
  }

  private var composing: Bool {
    guard focusedSession != 0, rimeAPI.find_session(focusedSession),
          let input = rimeAPI.get_input(focusedSession) else { return false }
    return input.pointee != 0
  }

  func reloadSchedule(retry: Bool = false) {
    syncTimer?.invalidate()
    syncTimer = nil
    guard initialized, let user = RimePreferences.userDirectory?.path else { return }
    let now = Int64(Date().timeIntervalSince1970)
    let next = WXNextSync(user, now)
    guard next > now else { return }
    syncTimer = Timer.scheduledTimer(withTimeInterval: retry ? 60 : TimeInterval(next - now),
                                    repeats: false) { [weak self] _ in
      DispatchQueue.main.async { [weak self] in
        guard let self, self.initialized else { return }
        let deferSync = self.managingDictionary || self.synchronizing ||
          self.rimeAPI.is_maintenance_mode() || self.composing
        if !deferSync { _ = self.syncUserData() }
        self.reloadSchedule(retry: deferSync)
      }
    }
  }

  @MainActor @discardableResult func syncUserData() -> Bool {
    guard initialized, !synchronizing, !managingDictionary, !rimeAPI.is_maintenance_mode(),
          let path = RimePreferences.userDirectory?.path else { return false }
    do {
      if try DesktopData.options(path).enabled { syncPhase = .exporting }
    } catch {
      settingsWindow?.message = error.localizedDescription
      return false
    }
    releaseSessions()
    guard rimeAPI.sync_user_data() else { syncPhase = .idle; return false }
    settingsWindow?.reload()
    return true
  }

  @MainActor private func mergeWhenIdle() {
    guard initialized, syncPhase == .merging else { return }
    if composing || rimeAPI.is_maintenance_mode() {
      DispatchQueue.main.asyncAfter(deadline: .now() + 2) { [weak self] in self?.mergeWhenIdle() }
      return
    }
    releaseSessions()
    if !rimeAPI.sync_user_data() { finishSync("已下载快照，请稍后重新同步以合并。") }
  }

  @MainActor private func finishSync(_ text: String) {
    syncPhase = .idle
    settingsWindow?.message = text
    settingsWindow?.reload()
  }

  func openLogFolder() {
    NSWorkspace.shared.open(WanxiangApp.logDir)
  }

  func openRimeFolder() {
    NSWorkspace.shared.open(WanxiangApp.userDir)
  }

  func checkForUpdates() {
    NSWorkspace.shared.open(WanxiangApp.releases)
  }

  func openWiki() {
    NSWorkspace.shared.open(Self.rimeWikiURL)
  }

  static func showMessage(msgText: String?) {
    let center = UNUserNotificationCenter.current()
    center.requestAuthorization(options: [.alert, .provisional]) { _, error in
      if let error = error {
        print("User notification authorization error: \(error.localizedDescription)")
      }
    }
    center.getNotificationSettings { settings in
      if (settings.authorizationStatus == .authorized || settings.authorizationStatus == .provisional) && settings.alertSetting == .enabled {
        let content = UNMutableNotificationContent()
        content.title = WanxiangApp.name
        if let msgText = msgText {
          content.subtitle = msgText
        }
        content.interruptionLevel = .active
        let request = UNNotificationRequest(identifier: Self.notificationIdentifier, content: content, trigger: nil)
        center.add(request) { error in
          if let error = error {
            print("User notification request error: \(error.localizedDescription)")
          }
        }
      }
    }
  }

  func setupRime() throws {
    try WanxiangApp.setUpRime(user: WanxiangApp.userDir, logs: WanxiangApp.logDir)
    // swiftlint:disable identifier_name
    let notification_handler: @convention(c) (UnsafeMutableRawPointer?, RimeSessionId, UnsafePointer<CChar>?, UnsafePointer<CChar>?) -> Void = notificationHandler
    let context_object = Unmanaged.passUnretained(self).toOpaque()
    // swiftlint:enable identifier_name
    rimeAPI.set_notification_handler(notification_handler, context_object)

  }

  func startRime(fullCheck: Bool) {
    WanxiangInitialize(rime_get_api_stdbool())
    initialized = true
    reloadSchedule()
    if !rimeAPI.start_maintenance(fullCheck) {
      _ = rimeAPI.deploy_config_file("squirrel.yaml", "config_version")
    }
  }

  func shutdownRime() {
    guard initialized else { return }
    initialized = false
    syncTimer?.invalidate()
    syncTimer = nil
    syncPhase = .idle
    dictionaryJobs.wait()
    config?.close()
    rimeAPI.finalize()
  }

  func loadSettings() {
    panelSchema = nil
    appearanceRevision &+= 1
    config = SquirrelConfig()
    if !config!.openBaseConfig() {
      return
    }

    notificationPolicy = config!.getString("show_notifications_when") ?? "appropriate"
    loadStatusOptions(config)
    let currentGlobalAscii = config!.getBool("global_ascii") ?? false
    if globalAscii != currentGlobalAscii { sharedAscii = nil }
    globalAscii = currentGlobalAscii
    showStatusIcon = config!.getBool("status_icon/show") ?? true
    refreshStatusItem()
    if let panel = panel, let config = self.config {
      panel.load(config: config, forDarkMode: false)
      panel.load(config: config, forDarkMode: true)
    }
  }

  private func loadStatusOptions(_ source: SquirrelConfig?) {
    statusOptions = FrontendSettings.parseStatusOptions(source?.getString("status_options") ?? "")
  }

  func loadSettings(for schemaID: String) {
    guard panelSchema != schemaID, let panel, let config, config.isOpen else { return }
    let schema = SquirrelConfig()
    let opened = !schemaID.isEmpty && !schemaID.hasPrefix(".") &&
      schema.open(schemaID: schemaID, baseConfig: config)
    let useSchemaStatus = opened && config.getBool("allow_schema_status_options") == true
    loadStatusOptions(useSchemaStatus ? schema : config)
    let source = opened && schema.has(section: "style") ? schema : config
    panel.load(config: source, forDarkMode: false)
    panel.load(config: source, forDarkMode: true)
    panelSchema = schemaID
    schema.close()
  }

  func addObservers() {
    let center = NSWorkspace.shared.notificationCenter
    center.addObserver(forName: NSWorkspace.willPowerOffNotification, object: nil, queue: nil, using: workspaceWillPowerOff)

    let notifCenter = DistributedNotificationCenter.default()
    notifCenter.addObserver(self, selector: #selector(reloadRequested(_:)), name: WanxiangApp.reloadNotification,
                            object: nil, suspensionBehavior: .deliverImmediately)
    notifCenter.addObserver(self, selector: #selector(syncRequested(_:)), name: WanxiangApp.syncNotification,
                            object: nil, suspensionBehavior: .deliverImmediately)
    notifCenter.addObserver(self, selector: #selector(settingsRequested(_:)), name: WanxiangApp.preferencesNotification,
                            object: nil, suspensionBehavior: .deliverImmediately)
    // Suspension behavior matters: the default coalescing holds notifications
    // back while the process is inactive, which is exactly the state Squirrel
    // enters when the user switches away — the icon would fail to hide until
    // the next activation. Deliver immediately instead.
    notifCenter.addObserver(self, selector: #selector(inputSourceChanged(_:)),
                            name: .init(kTISNotifySelectedKeyboardInputSourceChanged as String),
                            object: nil, suspensionBehavior: .deliverImmediately)
  }

  func applicationShouldTerminate(_ sender: NSApplication) -> NSApplication.TerminateReply {
    print("Squirrel is quitting.")
    rimeAPI.cleanup_all_sessions()
    return .terminateNow
  }

}

extension RimeStringSlice {
  /// Bridge the slice's pointer + length to a Swift String, honoring `.length`.
  /// librime clips `.length` to the first Unicode character for abbreviated labels
  /// when no explicit `abbrev:` field is defined, so reading past `.length` (e.g. with
  /// `String(cString:)`) would incorrectly return the full `states:` value.
  var asString: String? {
    guard let ptr = str else { return nil }
    let data = Data(bytes: UnsafeRawPointer(ptr), count: Int(length))
    return String(data: data, encoding: .utf8)
  }
}

// swiftlint:disable:next cyclomatic_complexity
private func notificationHandler(contextObject: UnsafeMutableRawPointer?, sessionId: RimeSessionId, messageTypeC: UnsafePointer<CChar>?, messageValueC: UnsafePointer<CChar>?) {
  guard let contextObject else { return }
  let delegate = Unmanaged<SquirrelApplicationDelegate>.fromOpaque(contextObject).takeUnretainedValue()

  let messageType = messageTypeC.map { String(cString: $0) }
  let messageValue = messageValueC.map { String(cString: $0) }

  if messageType == "setting" {
    DispatchQueue.main.async { delegate.runtimeDidChange(session: sessionId) }
    return
  }
  if messageType == "deploy" {
    switch messageValue {
    case "start":
      SquirrelApplicationDelegate.showMessage(msgText: NSLocalizedString("deploy_start", comment: ""))
    case "success":
      SquirrelApplicationDelegate.showMessage(msgText: NSLocalizedString("deploy_success", comment: ""))
    case "failure":
      SquirrelApplicationDelegate.showMessage(msgText: NSLocalizedString("deploy_failure", comment: ""))
    default:
      break
    }
    if messageValue == "success" || messageValue == "failure" {
      let success = messageValue == "success"
      DispatchQueue.main.async { delegate.finishMaintenance(success: success) }
    }
    return
  } else if messageType == "option" {
    let state = messageValue?.first != "!"
    let optionName: String?
    if state {
      optionName = messageValue
    } else if let value = messageValue {
      optionName = String(value[value.index(after: value.startIndex)...])
    } else {
      optionName = nil
    }
    if let optionName = optionName {
      optionName.withCString { name in
        func shortLabel() -> String? {
          let stateLabelShort = delegate.rimeAPI.get_state_label_abbreviated(sessionId, name, state, true)
          return stateLabelShort.asString
        }
        func longLabel() -> String? {
          let stateLabelLong = delegate.rimeAPI.get_state_label_abbreviated(sessionId, name, state, false)
          return stateLabelLong.asString
        }
        if optionName == "ascii_mode", sessionId == delegate.focusedSession {
          delegate.updateStatusIcon(asciiMode: state, schemaLabel: shortLabel())
        }
        if delegate.allowsStatus(sessionId, option: optionName) {
          delegate.showStatusMessage(msgTextLong: longLabel(), msgTextShort: shortLabel())
        }
      }
    }
    return
  } else if messageType == "property", let messageValue = messageValue,
            let eqIndex = messageValue.firstIndex(of: "="), messageValue.first == "_" {
    let key = String(messageValue[..<eqIndex])
    let value = String(messageValue[messageValue.index(after: eqIndex)...])
    Task.detached { @MainActor in
      do {
        try delegate.panel?.inputController?.handleReservedProperty(key: key, value: value, for: sessionId)
      } catch {
        print("Error processing handleReservedProperty: \(error)")
      }
    }
    return
  }

  if messageType == "schema", delegate.allowsStatus(sessionId, option: "schema"), let messageValue,
     let schemaName = try? /^[^\/]*\/(.*)$/.firstMatch(in: messageValue)?.output.1 {
    delegate.showStatusMessage(msgTextLong: String(schemaName), msgTextShort: String(schemaName))
  }
}

private extension SquirrelApplicationDelegate {
  func allowsStatus(_ session: RimeSessionId, option: String) -> Bool {
    guard statusOptions.isEmpty || statusOptions.contains(option) else { return false }
    guard session == focusedSession, notificationPolicy != "never" else { return false }
    return notificationPolicy == "always" || (rimeAPI.get_input(session)?.pointee ?? 0) == 0
  }

  func showStatusMessage(msgTextLong: String?, msgTextShort: String?) {
    if !(msgTextLong ?? "").isEmpty || !(msgTextShort ?? "").isEmpty {
      panel?.updateStatus(long: msgTextLong ?? "", short: msgTextShort ?? "", deferWhileTyping: notificationPolicy == "always")
    }
  }

  func refreshStatusItem() {
    if showStatusIcon {
      if statusItem == nil {
        setupStatusItem()
      }
    } else if let item = statusItem {
      NSStatusBar.system.removeStatusItem(item)
      statusItem = nil
    }
  }

  func setupStatusItem() {
    let item = NSStatusBar.system.statusItem(withLength: NSStatusItem.variableLength)
    if let button = item.button {
      button.font = NSFont.systemFont(ofSize: NSFont.systemFontSize, weight: .semibold)
      button.toolTip = WanxiangApp.name
    }
    item.button?.target = self
    item.button?.action = #selector(showPreferences)
    statusItem = item
    applyStatusIcon(asciiMode: false, schemaLabel: nil)
    updateStatusItemVisibility()
  }

  @objc func inputSourceChanged(_: Notification) {
    DispatchQueue.main.async { [weak self] in
      self?.updateStatusItemVisibility()
      self?.finalizeStrandedComposition()
    }
  }

  func updateStatusItemVisibility() {
    guard let statusItem = statusItem else { return }
    let currentInputSourceID = SquirrelInstaller.currentInputSourceID() ?? ""
    statusItem.isVisible = WanxiangApp.isInputSource(currentInputSourceID)
  }

  // macOS 26 does not call deactivateServer when the input source is switched
  // away by another process via TISSelectInputSource() (e.g. macism, Input
  // Source Pro): the pending composition is stranded and the candidate panel
  // is left orphaned on screen (#1140). The input-source-changed notification
  // is still delivered, so finalize the composition here as a fallback.
  // Switching via the menu bar calls deactivateServer first, making this a
  // no-op.
  func finalizeStrandedComposition() {
    let currentInputSourceID = SquirrelInstaller.currentInputSourceID() ?? ""
    guard !WanxiangApp.isInputSource(currentInputSourceID) else { return }
    if let inputController = panel?.inputController {
      inputController.deactivateServer(inputController.client())
    }
  }

  func applyStatusIcon(asciiMode: Bool, schemaLabel: String?) {
    guard let button = statusItem?.button else { return }
    if let schemaLabel = schemaLabel, !schemaLabel.isEmpty {
      button.title = schemaLabel
    } else {
      button.title = asciiMode ? "Ａ" : "中"
    }
  }

  func workspaceWillPowerOff(_: Notification) {
    print("Finalizing before logging out.")
    self.shutdownRime()
  }

  @objc func reloadRequested(_: Notification) {
    DispatchQueue.main.async { [weak self] in self?.deploy() }
  }

  @objc func syncRequested(_: Notification) {
    DispatchQueue.main.async { [weak self] in self?.syncUserData() }
  }

  @objc func settingsRequested(_: Notification) {
    DispatchQueue.main.async { [weak self] in self?.showPreferences() }
  }
}

extension NSApplication {
  var squirrelAppDelegate: SquirrelApplicationDelegate {
    self.delegate as! SquirrelApplicationDelegate
  }
}
