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
      "style/candidate_format": .text("[label]. [candidate] [comment]"),
      "style/status_message_type": .text("mix"),
      "style/font_face": .text("Avenir"),
      "keyboard_layout": .text("last"),
      "status_icon/show": .flag(true),
      "show_notifications_when": .text("appropriate"),
      "global_ascii": .flag(false),
    ]
    for option in geometry + [chord, timeout] {
      values[option.id] = .number(option.defaultValue)
    }
    for role in fonts {
      if !role.id.isEmpty { values[role.face] = .text("") }
      values[role.points] = .number(role.id.isEmpty ? 16 : 0)
    }
    return values
  }()

  private(set) var values: [String: RimePreferences.AppearanceValue]

  init(_ config: SquirrelConfig? = nil) {
    values = Self.defaults
    guard let config else { return }
    for (path, fallback) in Self.defaults {
      switch fallback {
      case .text:
        if let value = config.getString(path) { values[path] = .text(value) }
      case .flag:
        if let value = config.getBool(path) { values[path] = .flag(value) }
      case .number:
        if let value = config.getDouble(path), value.isFinite { values[path] = .number(Double(value)) }
      case .unset: break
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
    values["app_options/\(app)/\(option)"] = enabled.map { .flag($0) }
  }

  mutating func apply(_ value: RimePreferences.AppearanceValue, at path: String) {
    values[path] = value == .unset ? nil : value
  }

  subscript(text key: String) -> String {
    get { if case .text(let value) = values[key] { return value }; return "" }
    set { values[key] = .text(newValue) }
  }

  subscript(flag key: String) -> Bool {
    get { if case .flag(let value) = values[key] { return value }; return false }
    set { values[key] = .flag(newValue) }
  }

  subscript(number key: String) -> Double {
    get { if case .number(let value) = values[key] { return value }; return 0 }
    set { values[key] = .number(newValue) }
  }

  func changes(from original: Self) -> [(String, RimePreferences.AppearanceValue)] {
    Set(values.keys).union(original.values.keys).sorted().compactMap { key in
      guard values[key] != original.values[key] else { return nil }
      return (key, values[key] ?? .unset)
    }
  }

  func preview(over config: SquirrelConfig?, from original: Self, scheme: String, dark: Bool,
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
