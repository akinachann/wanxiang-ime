/* SPDX-License-Identifier: GPL-3.0-or-later */
import Foundation

struct Scheme: Identifiable {
  let id: String
  let name: String
}

struct RuntimeSetting: Identifiable {
  let schemaID: String
  struct Choice: Identifiable {
    let id: String
    let label: String
    let selected: Bool
  }

  let id: String
  let label: String
  let fixed: Bool
  let mode: RimeSettingMode
  let choices: [Choice]
  var selected: [String] { choices.filter(\.selected).map(\.id) }
}

enum RimePreferences {
  private static let api = rime_get_api_stdbool()

  private static func withStrings(
    _ values: [String], _ body: (UnsafeMutablePointer<UnsafePointer<CChar>?>?, Int) -> Bool
  ) -> Bool {
    let owned = values.map { strdup($0) }
    defer { owned.forEach { free($0) } }
    guard owned.allSatisfy({ $0 != nil }) else { return false }
    var pointers = owned.map { $0.map { UnsafePointer($0) } }
    return pointers.withUnsafeMutableBufferPointer { body($0.baseAddress, $0.count) }
  }

  static var userDirectory: URL? {
    var path = [CChar](repeating: 0, count: 8192)
    api!.pointee.get_user_data_dir_s(&path, path.count)
    let directory = String(cString: path)
    return directory.hasPrefix("/") ? URL(fileURLWithPath: directory, isDirectory: true) : nil
  }

  static func schemas() -> (available: [Scheme], enabled: [String], deployed: Set<String>)? {
    guard !api!.pointee.is_maintenance_mode(),
          let levers = WanxiangLevers(api)?.pointee,
          let settings = levers.switcher_settings_init() else { return nil }
    defer { levers.custom_settings_destroy(settings) }
    // Levers still discovers sources when default.custom.yaml has never been created.
    _ = levers.load_settings(settings)

    var all = RimeSchemaList()
    var enabled = RimeSchemaList()
    defer {
      levers.schema_list_destroy(&all)
      levers.schema_list_destroy(&enabled)
    }
    _ = levers.get_available_schema_list(settings, &all)
    _ = levers.get_selected_schema_list(settings, &enabled)

    func read(_ list: RimeSchemaList) -> [Scheme] {
      UnsafeBufferPointer(start: list.list, count: list.size).compactMap { item in
        guard let id = item.schema_id else { return nil }
        return Scheme(id: String(cString: id), name: String(cString: item.name ?? id))
      }
    }
    let rime = api!.pointee
    var deployed = RimeSchemaList()
    defer { rime.free_schema_list(&deployed) }
    _ = rime.get_schema_list(&deployed)
    let available = read(all)
    let ids = Set(available.map(\.id))
    var seen = Set<String>()
    let selected = read(enabled).map(\.id).filter { ids.contains($0) && seen.insert($0).inserted }
    return (available, selected, Set(read(deployed).map(\.id)).intersection(ids))
  }

  static let commonStatusChoices = [
    Scheme(id: "schema", name: "输入方案切换"), Scheme(id: "ascii_mode", name: "中英文切换"),
    Scheme(id: "ascii_punct", name: "中英文标点"), Scheme(id: "full_shape", name: "全角 / 半角"),
  ]

  /// Read the same switch names and group labels as the Windows settings page.
  static func statusChoices(for schemas: [String]) -> [Scheme] {
    let rime = api!.pointee
    var choices = commonStatusChoices
    guard !rime.is_maintenance_mode() else { return choices }
    var seen = Set(choices.map(\.id))
    func add(_ id: String, label: String) {
      guard choices.count < 512, FrontendSettings.validSwitchName(id), seen.insert(id).inserted else { return }
      choices.append(Scheme(id: id, name: label.isEmpty ? id : label))
    }
    for id in schemas {
      var config = RimeConfig()
      guard rime.schema_open(id, &config) else { continue }
      defer { _ = rime.config_close(&config) }
      func text(_ path: String) -> String {
        rime.config_get_cstring(&config, path).map { String(cString: $0) } ?? ""
      }
      for index in 0..<min(512, rime.config_list_size(&config, "switches")) {
        let path = "switches/@\(index)"
        let name = text(path + "/name")
        if !name.isEmpty {
          let off = text(path + "/states/@0")
          let on = text(path + "/states/@1")
          add(name, label: off.isEmpty || on.isEmpty ? name : off + " / " + on)
        }
        for option in 0..<min(512, rime.config_list_size(&config, path + "/options")) {
          add(text(path + "/options/@\(option)"), label: text(path + "/states/@\(option)"))
        }
        if choices.count >= 512 { return choices }
      }
    }
    return choices
  }

  static func saveSchemas(_ enabled: [String]) -> Bool {
    guard !enabled.isEmpty, Set(enabled).count == enabled.count,
          let catalog = schemas(), Set(enabled).isSubset(of: Set(catalog.available.map(\.id))),
          let levers = WanxiangLevers(api)?.pointee,
          let settings = levers.switcher_settings_init() else { return false }
    defer { levers.custom_settings_destroy(settings) }
    let rime = api!.pointee
    guard let file = userDirectory?.appendingPathComponent("default.custom.yaml") else { return false }
    guard levers.load_settings(settings) || !FileManager.default.fileExists(atPath: file.path),
          withStrings(enabled, { levers.select_schemas(settings, $0, Int32($1)) }),
          levers.save_settings(settings) else { return false }

    // Levers may report success even when the filesystem rejected the write.
    var patch = RimeConfig()
    guard rime.user_config_open("default.custom", &patch) else { return false }
    defer { _ = rime.config_close(&patch) }
    guard rime.config_list_size(&patch, "patch/schema_list") == enabled.count else { return false }
    // Like the Linux scheme selector, avoid a same-second no-op deployment.
    var compiled = RimeConfig()
    if rime.config_open("default", &compiled) {
      defer { _ = rime.config_close(&compiled) }
      var recorded: Int32 = 0
      if rime.config_get_int(&compiled, "__build_info/timestamps/default.custom", &recorded) {
        do {
          guard let stamp = try file.resourceValues(forKeys: [.contentModificationDateKey]).contentModificationDate
          else { return false }
          if Int(stamp.timeIntervalSince1970) == Int(recorded) {
            try FileManager.default.setAttributes([.modificationDate: stamp.addingTimeInterval(1)], ofItemAtPath: file.path)
          }
        } catch { return false }
      }
    }
    return enabled.enumerated().allSatisfy { index, id in
      guard let value = rime.config_get_cstring(&patch, "patch/schema_list/@\(index)/schema") else { return false }
      return String(cString: value) == id
    }
  }

  static func schemaID(of session: RimeSessionId) -> String? {
    let rime = api!.pointee
    var name = [CChar](repeating: 0, count: 512)
    return rime.get_current_schema(session, &name, name.count - 1) ? String(cString: name) : nil
  }

  // An empty list is a valid schema. nil indicates that an entire read must be retried.
  static func settings(schema: String, session: RimeSessionId = 0) -> [RuntimeSetting]? {
    let rime = api!.pointee
    guard !rime.is_maintenance_mode(), WanxiangHasRuntimeSettings(api),
          session == 0 || schemaID(of: session) == schema else { return nil }

    // Keep parsed configs alive for the whole query as the Windows settings page does.
    var config = RimeConfig()
    var user = RimeConfig()
    guard rime.schema_open(schema, &config) else { return nil }
    _ = rime.user_config_open("user", &user)
    defer {
      _ = rime.config_close(&config)
      if user.ptr != nil { _ = rime.config_close(&user) }
    }

    var groups = RimeStringList()
    guard let actual = rime.config_get_cstring(&config, "schema/schema_id"), String(cString: actual) == schema,
          rime.get_settings(schema, &groups) else { return nil }
    defer { rime.free_string_list(&groups) }
    let result: [RuntimeSetting] = UnsafeBufferPointer(start: groups.list, count: groups.size)
      .compactMap { key in
        guard let key else { return nil }
        return readSetting(schema: schema, group: String(cString: key), session: session)
      }
    guard result.count == groups.size else { return nil }
    let priority = ["input_types", "page_size", "aux_types", "fuzzy_types"]
    return result.enumerated().sorted { lhs, rhs in
      let left = priority.firstIndex(of: lhs.element.id) ?? priority.count
      let right = priority.firstIndex(of: rhs.element.id) ?? priority.count
      return left == right ? lhs.offset < rhs.offset : left < right
    }.map(\.element)
  }

  private static func readSetting(schema: String, group: String, session: RimeSessionId) -> RuntimeSetting? {
    let rime = api!.pointee
    let capacity = 2048
    var label = [CChar](repeating: 0, count: capacity)
    var fixed = false
    var mode = kRimeSettingSingle
    var choices: UnsafeMutablePointer<RimeSettingValue>?
    var count = 0
    guard rime.get_setting_info(schema, group, &label, capacity, &fixed),
          rime.get_setting(session, schema, group, &mode, &choices, &count) else { return nil }
    defer { rime.free_setting_values(choices, count) }
    let values = UnsafeBufferPointer(start: choices, count: count).compactMap { value -> RuntimeSetting.Choice? in
      guard let key = value.value else { return nil }
      return .init(id: String(cString: key), label: String(cString: value.label ?? key), selected: value.selected)
    }
    return RuntimeSetting(schemaID: schema, id: group, label: String(cString: label), fixed: fixed, mode: mode, choices: values)
  }

  static func select(schema: String, group: String, values: [String], sessions: [RimeSessionId]) -> Bool {
    guard WanxiangHasRuntimeSettings(api) else { return false }
    let rime = api!.pointee
    guard !rime.is_maintenance_mode(),
          sessions.allSatisfy({ schemaID(of: $0) == schema }) else { return false }

    func apply(_ session: RimeSessionId, _ selection: [String]) -> Bool {
      withStrings(selection) { items, count in
        rime.select_setting(session, schema, group, items.map { UnsafePointer($0) }, count)
      }
    }

    let targets: [RimeSessionId] = sessions.isEmpty ? [0] : sessions
    guard targets.count > 1 else { return apply(targets[0], values) }
    // As on Linux, restore sessions already updated if a later session rejects the change.
    guard let stored = readSetting(schema: schema, group: group, session: 0)?.selected else { return false }
    let previous = targets.compactMap { readSetting(schema: schema, group: group, session: $0)?.selected }
    guard previous.count == targets.count else { return false }
    for (index, session) in targets.enumerated() {
      if apply(session, values) { continue }
      for restored in 0..<index {
        if !apply(targets[restored], previous[restored]) {
          NSLog("Could not restore a session setting for %@/%@", schema, group)
        }
      }
      if index > 0 && !apply(0, stored) {
        NSLog("Could not restore the saved setting for %@/%@", schema, group)
      }
      return false
    }
    return true
  }

  enum AppearanceValue: Equatable {
    case text(String)
    case flag(Bool)
    case number(Double)
    case unset
  }

  enum ThemeChange {
    case save(CandidateThemeDraft)
    case remove(String)
  }

  static func saveAppearance(_ changes: [(String, AppearanceValue)], theme: ThemeChange? = nil) -> Bool {
    guard !changes.isEmpty || theme != nil else { return true }
    let rime = api!.pointee
    guard !rime.is_maintenance_mode(), let levers = WanxiangLevers(api)?.pointee,
          let settings = levers.custom_settings_init("squirrel", WanxiangApp.id) else { return false }
    defer { levers.custom_settings_destroy(settings) }
    let capacity = 8192
    var path = [CChar](repeating: 0, count: capacity)
    rime.get_staging_dir_s(&path, capacity)
    let staged = String(cString: path)
    guard let file = userDirectory?.appendingPathComponent("squirrel.custom.yaml"),
          !staged.isEmpty else { return false }
    let compiled = URL(fileURLWithPath: staged).appendingPathComponent("squirrel.yaml")
    let manager = FileManager.default
    let exists = manager.fileExists(atPath: file.path)
    let compiledExists = manager.fileExists(atPath: compiled.path)
    let previous = try? Data(contentsOf: file)
    let previousCompiled = try? Data(contentsOf: compiled)
    guard (!exists || previous != nil), (!compiledExists || previousCompiled != nil),
          levers.load_settings(settings) || !exists else { return false }

    if let theme {
      switch theme {
      case .save(let draft):
        guard draft.id.hasPrefix(CandidateThemeDraft.prefix),
              writeTheme(draft, api: rime, levers: levers, settings: settings) else { return false }
      case .remove(let id):
        guard id.hasPrefix(CandidateThemeDraft.prefix),
              levers.customize_item(settings, "preset_color_schemes/\(id)", nil) else { return false }
      }
    }

    for (key, value) in changes {
      let changed: Bool
      switch value {
      case .text(let text): changed = levers.customize_string(settings, key, text)
      case .flag(let on): changed = levers.customize_bool(settings, key, on)
      case .number(let number):
        changed = number.isFinite && levers.customize_double(settings, key, number)
      case .unset:
        changed = levers.customize_item(settings, key, nil)
      }
      guard changed else { return false }
    }
    guard levers.save_settings(settings) else { return false }
    guard let saved = try? Data(contentsOf: file), saved != previous else { return false }
    do {
      if try deployAppearance(rime, file: file, saved: saved, compiled: compiled,
                              previous: previousCompiled, changes: changes, theme: theme) {
        return true
      }
    } catch {
      NSLog("Could not deploy the macOS configuration: %@", String(describing: error))
    }

    // An external editor may have written a newer source while deployment ran.
    if (try? Data(contentsOf: file)) == saved {
      do {
        if let previous { try previous.write(to: file, options: .atomic) }
        else { try manager.removeItem(at: file) }
        if (try? Data(contentsOf: compiled)) != previousCompiled {
          if let previousCompiled { try previousCompiled.write(to: compiled, options: .atomic) }
          else if manager.fileExists(atPath: compiled.path) { try manager.removeItem(at: compiled) }
        }
      } catch {
        NSLog("Could not restore the previous macOS configuration: %@", String(describing: error))
      }
    }
    return false
  }

  private static func deployAppearance(_ rime: RimeApi_stdbool, file: URL, saved: Data, compiled: URL,
                                       previous: Data?, changes: [(String, AppearanceValue)], theme: ThemeChange?) throws -> Bool {
    guard rime.deploy_config_file("squirrel.yaml", "config_version") else { return false }
    var actual = try Data(contentsOf: compiled)
    if actual == previous {
      // Like the Windows settings writer, handle librime's one-second timestamp checks.
      // Unchanged output means the compiler skipped the save. Advance one tick and retry.
      guard try Data(contentsOf: file) == saved,
            let stamp = try file.resourceValues(forKeys: [.contentModificationDateKey]).contentModificationDate else {
        return false
      }
      try FileManager.default.setAttributes([.modificationDate: stamp.addingTimeInterval(1)], ofItemAtPath: file.path)
      guard rime.deploy_config_file("squirrel.yaml", "config_version") else { return false }
      actual = try Data(contentsOf: compiled)
    }
    guard actual != previous, let yaml = String(data: actual, encoding: .utf8) else { return false }

    // Loading the compiled file directly avoids the shared, possibly pinned config cache.
    var config = RimeConfig()
    defer { if config.ptr != nil { _ = rime.config_close(&config) } }
    guard rime.config_load_string(&config, yaml) else { return false }
    func matches(_ path: String, _ value: AppearanceValue) -> Bool {
      switch value {
      case .text(let expected):
        return rime.config_get_cstring(&config, path).map { String(cString: $0) } == expected
      case .flag(let expected):
        var actual = false
        return rime.config_get_bool(&config, path, &actual) && actual == expected
      case .number(let expected):
        var actual: Double = 0
        guard rime.config_get_double(&config, path, &actual) else { return false }
        // Levers currently serializes doubles through ConfigValue::SetDouble.
        return actual == expected || actual == Double(String(format: "%.6f", expected))
      case .unset:
        // Removing a customization restores that key's bundled value if it has one.
        return true
      }
    }
    guard changes.allSatisfy({ matches($0.0, $0.1) }) else { return false }
    switch theme {
    case .save(let draft):
      let prefix = "preset_color_schemes/\(draft.id)"
      return matches("\(prefix)/name", .text(draft.name.trimmingCharacters(in: .whitespacesAndNewlines))) &&
        draft.colors.allSatisfy { matches("\(prefix)/\($0.key)", $0.value) }
    case .remove(let id):
      var iterator = RimeConfigIterator()
      if rime.config_begin_map(&iterator, &config, "preset_color_schemes/\(id)") {
        rime.config_end(&iterator)
        return false
      }
      return true
    case nil:
      return true
    }
  }

  private static func writeTheme(_ draft: CandidateThemeDraft, api: RimeApi_stdbool,
                                 levers: RimeLeversApi_stdbool, settings: OpaquePointer) -> Bool {
    var base = RimeConfig()
    var theme = RimeConfig()
    defer {
      if base.ptr != nil { _ = api.config_close(&base) }
      if theme.ptr != nil { _ = api.config_close(&theme) }
    }
    guard api.config_open("squirrel", &base), api.config_init(&theme) else { return false }

    // Copy untouched preset fields, including fonts and options the color editor does not expose.
    var iterator = RimeConfigIterator()
    if api.config_begin_map(&iterator, &base, "preset_color_schemes/\(draft.source)") {
      defer { api.config_end(&iterator) }
      while api.config_next(&iterator) {
        guard let key = iterator.key, let path = iterator.path else { continue }
        var item = RimeConfig()
        defer { if item.ptr != nil { _ = api.config_close(&item) } }
        guard api.config_get_item(&base, path, &item), api.config_set_item(&theme, key, &item) else { return false }
      }
    }
    let name = draft.name.trimmingCharacters(in: .whitespacesAndNewlines)
    guard !name.isEmpty, api.config_set_string(&theme, "name", name) else { return false }
    for (key, color) in draft.colors {
      guard case .text(let value) = color, api.config_set_string(&theme, key, value) else { return false }
    }
    return levers.customize_item(settings, "preset_color_schemes/\(draft.id)", &theme)
  }
}
