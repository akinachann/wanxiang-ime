/* SPDX-License-Identifier: GPL-3.0-or-later */
import AppKit

struct FrontendSettings: Equatable {
  struct Number: Identifiable {
    let id: String
    let name: String
    let defaultValue: Double
    let limits: ClosedRange<Double>
    let step: Double

    init(_ id: String, _ name: String, _ defaultValue: Double, _ limits: ClosedRange<Double>, step: Double = 1) {
      self.id = id
      self.name = name
      self.defaultValue = defaultValue
      self.limits = limits
      self.step = step
    }
  }

  struct FontRole: Identifiable {
    let id: String
    let name: String
    var face: String { "style/\(id)font_face" }
    var weight: String { "style/\(id)font_weight" }
    var italic: String { "style/\(id)font_italic" }
    var keys: [String] { [face, points, weight, italic] }
    var points: String { "style/\(id)font_point" }
  }

  static let fonts = [
    FontRole(id: "", name: "候选文字"),
    FontRole(id: "label_", name: "候选序号"),
    FontRole(id: "comment_", name: "注释文字"),
    FontRole(id: "preedit_", name: "预编辑文字"),
  ]

  static let geometry = [
    Number("style/corner_radius", "窗口圆角", 7, 0...60),
    Number("style/hilited_corner_radius", "高亮圆角", 0, 0...60),
    Number("style/border_width", "水平边距", -2, -12...40),
    Number("style/border_height", "垂直边距", -2, -12...40),
    Number("style/line_spacing", "候选行距", 5, 0...40),
    Number("style/spacing", "编码与候选间距", 8, 0...40),
    Number("style/base_offset", "文字基线偏移", 0, -20...20),
    Number("style/shadow_size", "高亮阴影", 0, 0...30),
    Number("style/alpha", "窗口不透明度", 1, 0.2...1, step: 0.05),
  ]

  static let maxLength = Number("style/candidate_abbreviate_length", "长候选最多显示的字数（0 不限制）", 0, 0...100)
  static let layoutKeys = [
    "style/candidate_list_layout", "style/text_orientation", "style/show_paging", "style/memorize_size",
    "style/fullscreen", "style/vertical_text_left_to_right", "style/vertical_text_with_wrap",
    "style/preedit_type", "style/vertical_auto_reverse", "style/align_type", "style/candidate_format", maxLength.id,
  ]
  static let windowKeys = geometry.map(\.id) + ["style/translucency", "style/mutual_exclusive"]
  static let candidateKeys = layoutKeys + windowKeys + fonts.flatMap(\.keys)
  private static let personalKeys = Set(candidateKeys + ["style/inline_preedit", "style/inline_candidate"])

  // A theme may set a font or layout. Explicit edits must survive a theme switch.
  static func personalKey(_ path: String) -> String {
    personalKeys.contains(path) ? "personal_" + path : path
  }

  static let chord = Number("chord_duration", "并击等待（秒）", 0.1, 0...1, step: 0.05)
  static let timeout = Number("style/status_message_duration", "提示时间（秒）", 1.2, 0.1...10, step: 0.1)

  private static let defaults: [String: RimePreferences.AppearanceValue] = {
    var values: [String: RimePreferences.AppearanceValue] = [
      "style/color_scheme": .text("native"),
      "style/color_scheme_dark": .text(""),
      "style/candidate_list_layout": .text("stacked"),
      "style/text_orientation": .text("horizontal"),
      "style/inline_preedit": .flag(true),
      "style/inline_candidate": .flag(false),
      "style/show_paging": .flag(false),
      "style/memorize_size": .flag(true),
      "style/translucency": .flag(false),
      "style/mutual_exclusive": .flag(false),
      "style/hover_highlight": .flag(true),
      "style/paging_on_scroll": .flag(true),
      "style/hover_type": .text("semi_hilite"),
      "style/scroll_behavior": .text("page"),
      "style/inline_candidate_anchor": .text("preedit_start"),
      "style/fullscreen": .flag(false),
      "style/vertical_text_left_to_right": .flag(false),
      "style/vertical_text_with_wrap": .flag(true),
      "style/preedit_type": .text("composition"),
      "style/ascii_tip_follow_cursor": .flag(false),
      "allow_schema_status_options": .flag(false),
      "style/align_type": .text("center"),
      "style/vertical_auto_reverse": .flag(false),
      "status_options": .text(""),
      "style/candidate_format": .text("[label]. [candidate] [comment]"),
      "style/status_message_type": .text("mix"),
      "style/font_face": .text("Avenir"),
      "keyboard_layout": .text("last"),
      "status_icon/show": .flag(true),
      "show_notifications_when": .text("appropriate"),
      "global_ascii": .flag(false),
    ]
    for option in geometry + [chord, timeout, maxLength] {
      values[option.id] = .number(option.defaultValue)
    }
    for role in fonts {
      if !role.id.isEmpty { values[role.face] = .text("") }
      values[role.weight] = .text("default")
      values[role.italic] = .flag(false)
      values[role.points] = .number(role.id.isEmpty ? 16 : 0)
    }
    return values
  }()

  private(set) var values: [String: RimePreferences.AppearanceValue]

  private var presets: [String: [String: RimePreferences.AppearanceValue]] = [:]

  init(_ config: SquirrelConfig? = nil) {
    values = Self.defaults
    guard let config else { return }
    typealias Value = RimePreferences.AppearanceValue
    func read(_ path: String, as fallback: Value) -> Value? {
      switch fallback {
      case .text: return config.getString(path).map(Value.text)
      case .flag: return config.getBool(path).map(Value.flag)
      case .number:
        guard let value = config.getDouble(path), value.isFinite else { return nil }
        return .number(Double(value))
      case .unset: return nil
      }
    }
    values["style/hover_type"] = .text(config.hoverType)
    values["style/scroll_behavior"] = .text(config.scrollBehavior)
    for (path, fallback) in Self.defaults {
      if let value = read(path, as: fallback) { values[path] = value }
      if Self.personalKeys.contains(path) {
        let key = Self.personalKey(path)
        values[key] = read(key, as: fallback)
      }
    }
    for scheme in config.colorSchemes() where scheme.id != "native" {
      for path in Self.personalKeys {
        let key = "preset_color_schemes/\(scheme.id)/" + String(path.dropFirst("style/".count))
        if let value = read(key, as: Self.defaults[path]!) {
          presets[scheme.id, default: [:]][path] = value
        }
      }
    }
    for app in config.applicationIDs() {
      for (option, enabled) in config.getAppOptions(app) {
        values["app_options/\(app)/\(option)"] = .flag(enabled)
      }
    }
  }

  var applicationIDs: [String] {
    let apps = values.keys.compactMap { path -> String? in
      let components = path.split(separator: "/")
      return components.count == 3 && components[0] == "app_options" ? String(components[1]) : nil
    }
    return Set(apps).sorted()
  }

  func applicationFlag(_ app: String, _ option: String) -> Bool? {
    if case .flag(let enabled) = values["app_options/\(app)/\(option)"] { return enabled }
    return nil
  }

  mutating func setApplicationFlag(_ enabled: Bool?, app: String, option: String) {
    guard !app.isEmpty, !app.contains("/"), !option.isEmpty, !option.contains("/") else { return }
    values["app_options/\(app)/\(option)"] = enabled.map { .flag($0) }
  }

  mutating func apply(_ value: RimePreferences.AppearanceValue, at path: String) {
    values[path] = value == .unset ? nil : value
  }

  func customOptions(for app: String) -> [String] {
    let prefix = "app_options/\(app)/"
    return values.keys.filter { $0.hasPrefix(prefix) }
      .map { String($0.dropFirst(prefix.count)) }.filter(Self.validOption).sorted()
  }

  static func validOption(_ name: String) -> Bool {
    let reserved = ["ascii_mode", "ascii_punct", "full_shape", "no_inline", "inline",
                    "vim_mode", "force_marked_text_for_direct_commit"]
    return !reserved.contains(name) && validSwitchName(name)
  }

  static func validSwitchName(_ name: String) -> Bool {
    name != "always" && name.first?.isLetter == true && name.utf8.count <= 128 &&
      name.allSatisfy { $0.isASCII && ($0.isLetter || $0.isNumber || $0 == "_" || $0 == "-") }
  }

  static func parseStatusOptions(_ value: String) -> Set<String> {
    Set(value.split { $0 == "," || $0 == "，" || $0.isWhitespace }.map(String.init))
  }

  @MainActor var statusOptions: Set<String> {
    get { Self.parseStatusOptions(self[text: "status_options"]) }
    set { self[text: "status_options"] = newValue.sorted().joined(separator: ", ") }
  }

  @MainActor private func resolved(_ key: String) -> RimePreferences.AppearanceValue? {
    guard Self.personalKeys.contains(key) else { return values[key] }
    if let custom = values[Self.personalKey(key)] { return custom }
    let dark = NSApp?.effectiveAppearance.bestMatch(from: [.darkAqua, .aqua]) == .darkAqua
    let darkID = self[text: "style/color_scheme_dark"]
    let id = dark && !darkID.isEmpty ? darkID : self[text: "style/color_scheme"]
    return presets[id]?[key] ?? values[key]
  }

  func hasOverride(_ keys: [String]) -> Bool {
    keys.contains { Self.personalKeys.contains($0) && values[Self.personalKey($0)] != nil }
  }

  mutating func reset(_ keys: [String]) {
    for key in keys where Self.personalKeys.contains(key) { values.removeValue(forKey: Self.personalKey(key)) }
  }

  @MainActor subscript(text key: String) -> String {
    get { if case .text(let value) = resolved(key) { return value }; return "" }
    set { values[Self.personalKey(key)] = .text(newValue) }
  }

  @MainActor subscript(flag key: String) -> Bool {
    get { if case .flag(let value) = resolved(key) { return value }; return false }
    set { values[Self.personalKey(key)] = .flag(newValue) }
  }

  @MainActor subscript(number key: String) -> Double {
    get { if case .number(let value) = resolved(key) { return value }; return 0 }
    set { values[Self.personalKey(key)] = .number(newValue) }
  }

  func changes(from original: Self) -> [(String, RimePreferences.AppearanceValue)] {
    Set(values.keys).union(original.values.keys).sorted().compactMap { key in
      guard values[key] != original.values[key] else { return nil }
      return (key, values[key] ?? .unset)
    }
  }

  @MainActor func preview(over config: SquirrelConfig?, from original: Self, scheme: String, dark: Bool,
               colors: [String: RimePreferences.AppearanceValue] = [:]) -> SquirrelTheme {
    let theme = SquirrelTheme()
    var overrides = Dictionary(uniqueKeysWithValues: changes(from: original))
    let previewScheme = scheme == "native" && !colors.isEmpty ? "wanxiang_theme_preview" : scheme
    for (key, value) in colors { overrides["preset_color_schemes/\(previewScheme)/\(key)"] = value }
    overrides["style/color_scheme"] = .text(previewScheme)
    overrides["style/color_scheme_dark"] = .text(previewScheme)
    theme.load(config: SquirrelConfig(base: config, overrides: overrides), dark: dark)
    return theme
  }
}
