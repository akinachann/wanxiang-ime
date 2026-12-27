/* SPDX-License-Identifier: GPL-3.0-or-later */
import AppKit

/// Runs the installed app's own symbols, dylibs and scheme in a fresh temporary data directory.
enum InstallationCheck {
  struct Failure: Error { let message: String }

  static func run() throws {
    let fm = FileManager.default
    let user = fm.temporaryDirectory.appendingPathComponent("wanxiang-smoke-\(UUID().uuidString)", isDirectory: true)
    defer { try? fm.removeItem(at: user) }
    try WanxiangApp.setUpRime(user: user, logs: user.appendingPathComponent("log"))

    let api = rime_get_api_stdbool()!
    let rime = api.pointee
    WanxiangInitialize(api)
    defer { rime.finalize() }
    try require(WanxiangLevers(api) != nil && WanxiangHasRuntimeSettings(api), "EVO settings API")
    for plugin in ["lua", "octagram", "predict"] {
      try require(rime.find_module(plugin) != nil, "bundled \(plugin) module")
    }
    try require(rime.deploy(), "bundled scheme deployment")
    try require(rime.deploy_config_file("squirrel.yaml", "config_version"), "candidate style deployment")

    let manager = RimePreferences.schemas()
    try require(manager?.enabled.first == "wanxiang", "Wanxiang as the default scheme")
    try require(manager?.available.contains { $0.id == "wanxiang_english" } == true, "standalone English in scheme list")
    try checkBrand()
    try checkSchemes(rime)
    try checkAppearance()
    print("PASS: bundled EVO, Windows brand palette, scheme-scoped settings, scheme order, candidate behavior and personal themes")
  }

  private static func checkSchemes(_ rime: RimeApi_stdbool) throws {
    let session = rime.create_session()
    let other = rime.create_session()
    try require(session != 0 && other != 0 && session != other, "two Rime sessions")
    defer {
      _ = rime.destroy_session(session)
      _ = rime.destroy_session(other)
    }
    let sessions = [session, other]
    for id in sessions {
      try require(rime.select_schema(id, "wanxiang"), "select Wanxiang")
      try expect("你好", for: "nihao", in: id, using: rime)
    }

    let groups = RimePreferences.settings(schema: "wanxiang", session: session)
    guard let ways = groups.first(where: { $0.id == "input_types" }),
          let natural = ways.choices.first(where: { $0.label == "自然码" }),
          let correction = groups.first(where: { $0.id == "enable_correction" && $0.mode == kRimeSettingBoolean }),
          let fuzzy = groups.first(where: { $0.id == "fuzzy_types" && $0.mode == kRimeSettingMultiple }),
          let fuzzyChoice = fuzzy.choices.first else {
      throw Failure(message: "read single, multiple and boolean settings; groups: \(groups.map(\.id))")
    }

    try require(RimePreferences.select(schema: "wanxiang", group: ways.id, values: [natural.id], sessions: sessions),
                "apply Natural Code to two live sessions")
    let alternateCorrection = correction.selected.contains("true") ? "false" : "true"
    try require(RimePreferences.select(schema: "wanxiang", group: correction.id, values: [alternateCorrection], sessions: sessions),
                "apply boolean correction to two live sessions")
    try require(RimePreferences.select(schema: "wanxiang", group: fuzzy.id, values: [fuzzyChoice.id], sessions: sessions),
                "select one item in the fuzzy group")
    for id in sessions + [0] {
      let selection = RimePreferences.settings(schema: "wanxiang", session: id)
      try require(selection.contains { $0.id == ways.id && $0.selected == [natural.id] },
                  "runtime input method in each live session and saved configuration")
      try require(selection.contains { $0.id == correction.id && $0.selected == [alternateCorrection] },
                  "runtime boolean in each live session and saved configuration")
      try require(selection.contains { $0.id == fuzzy.id && $0.selected == [fuzzyChoice.id] },
                  "runtime multiple selection in each live session and saved configuration")
    }

    try require(RimePreferences.select(schema: "wanxiang", group: fuzzy.id, values: [], sessions: sessions),
                "clear the multi-select group")
    try require(RimePreferences.settings(schema: "wanxiang").contains { $0.id == fuzzy.id && $0.selected.isEmpty },
                "saved multi-select group is empty")
    for id in sessions {
      try expect("你好", for: "nihk", in: id, using: rime)
    }

    try require(RimePreferences.saveSchemas(["wanxiang_english", "wanxiang"]), "save scheme order")
    rime.cleanup_all_sessions()
    try require(rime.deploy(), "deploy enabled schemes and default order")
    try require(RimePreferences.schemas()?.enabled == ["wanxiang_english", "wanxiang"], "read saved scheme order")
    let english = rime.create_session()
    try require(english != 0 && rime.select_schema(english, "wanxiang_english"), "enabled English can be selected")
    defer { _ = rime.destroy_session(english) }
    try require(!RimePreferences.select(schema: "wanxiang", group: correction.id, values: [alternateCorrection],
                                       sessions: [english]), "reject applying a setting to a different active schema")
    print("PASS: full pinyin, Natural Code, two live sessions, persisted single/multiple/boolean settings and separate English schema")
  }

  private static func checkBrand() throws {
    let light = WanxiangGetSettingsColors(false)
    let dark = WanxiangGetSettingsColors(true)
    try require(light.header == 255 && light.sidebar == 244 && dark.header == 32 && dark.ink > dark.surface,
                "shared Windows light/dark settings palette")
    for image in ["SettingsBrand", "Settings-palette", "Settings-sliders", "Settings-keyboard", "Settings-folder",
                  "Settings-info", "Settings-layers", "Settings-chevron-down", "Settings-chevron-right"] {
      guard let url = Bundle.main.url(forResource: image, withExtension: "png"),
            let icon = NSImage(contentsOf: url), icon.size.width > 0 else {
        throw Failure(message: "read packaged settings artwork \(image)")
      }
    }
  }

  private static func checkAppearance() throws {
    let changes: [(String, RimePreferences.AppearanceValue)] = [
      ("style/candidate_list_layout", .text("linear")),
      ("style/text_orientation", .text("horizontal")),
      ("style/inline_candidate", .flag(true)),
      ("style/show_paging", .flag(true)),
      ("style/hover_highlight", .flag(false)),
      ("style/paging_on_scroll", .flag(false)),
      ("style/status_message_duration", .number(1.75)),
      ("style/font_point", .number(20)),
      ("style/label_font_point", .number(14)),
      ("style/comment_font_point", .number(15)),
      ("style/preedit_font_point", .number(16)),
      ("keyboard_layout", .text("default")),
      ("global_ascii", .flag(true)),
      ("show_notifications_when", .text("never")),
      ("app_options/org.wanxiang.verify/no_inline", .flag(true)),
      ("app_options/org.wanxiang.verify/ascii_mode", .flag(false)),
    ]
    try require(RimePreferences.saveAppearance(changes), "save candidate and general settings")
    let style = SquirrelConfig()
    try require(style.openBaseConfig(), "open compiled macOS preferences")
    let loaded = FrontendSettings(style)
    try require(changes.allSatisfy { loaded.values[$0.0] == $0.1 }, "round trip all edited front-end settings")
    let theme = SquirrelTheme()
    theme.load(config: style, dark: false)
    try require(theme.linear && !theme.vertical && theme.inlineCandidate && theme.showPaging &&
                !theme.hoverHighlight && !theme.pagingOnScroll && theme.statusDuration == 1.75,
                "candidate renderer consumes the saved layout and interaction settings")
    try require(theme.font.pointSize == 20 && theme.labelFont.pointSize == 14 &&
                theme.commentFont.pointSize == 15 && theme.preeditFont.pointSize == 16, "independent renderer font sizes")
    try require(style.getAppOptions("org.wanxiang.verify") == ["no_inline": true, "ascii_mode": false],
                "application preferences resolve through the live IMK configuration reader")
    try require(style.getAppOptions("com.apple.Terminal")["no_inline"] == true, "built-in application preferences survive")
    var updated = loaded
    updated.setApplicationFlag(nil, app: "org.wanxiang.verify", option: "ascii_mode")
    style.close()
    try require(RimePreferences.saveAppearance(updated.changes(from: loaded)), "return an application setting to global")
    try require(style.openBaseConfig() && style.getAppOptions("org.wanxiang.verify") == ["no_inline": true],
                "removing one application override preserves the others")
    style.close()

    try require(RimePreferences.saveAppearance([("chord_duration", .number(0.1 + 0.2))]), "save fractional keyboard duration")
    try require(style.openBaseConfig() && style.getDouble("chord_duration") == 0.3, "compiled fractional value is readable")
    style.close()

    var draft = CandidateThemeDraft(theme: Scheme(id: "aqua", name: "Aqua"), dark: true, copy: true)
    draft.name = "CI 深色"
    draft.colors[ThemeColor.background.rawValue] = .text("0xff302010")
    let path = "preset_color_schemes/\(draft.id)"
    try require(RimePreferences.saveAppearance([("style/color_scheme_dark", .text(draft.id))], theme: .save(draft)),
                "copy a built-in palette and select it for dark mode")
    try require(style.openBaseConfig(), "open compiled theme configuration")
    try require(style.getString("style/color_scheme_dark") == draft.id, "saved theme is the active dark theme")
    try require(style.getString("\(path)/name") == draft.name &&
                style.colorSchemes().contains { $0.id == draft.id && $0.name == draft.name }, "personal theme reloads")
    try require(style.getString("\(path)/candidate_text_color") == style.getString("preset_color_schemes/aqua/candidate_text_color"),
                "copy retains untouched theme colors")
    let dark = SquirrelTheme()
    dark.load(config: style, dark: true)
    try require(!dark.native && abs(dark.backgroundColor.redComponent - CGFloat(16.0 / 255)) < 0.001,
                "candidate renderer consumes the new dark theme")
    let light = SquirrelTheme()
    light.load(config: style, dark: false)
    try require(light.native, "dark theme edit leaves the light theme effective")
    style.close()

    var edit = CandidateThemeDraft(theme: Scheme(id: draft.id, name: draft.name), dark: true, copy: false)
    edit.name = "CI 编辑"
    edit.colors[ThemeColor.candidate.rawValue] = .text("0xff777777")
    try require(RimePreferences.saveAppearance([], theme: .save(edit)), "edit an existing personal theme")
    try require(style.openBaseConfig() && style.getString("\(path)/candidate_text_color") == "0xff777777" &&
                style.getString("\(path)/back_color") == "0xff302010", "editing changes only selected theme fields")
    style.close()

    try require(RimePreferences.saveAppearance([("style/color_scheme_dark", .text(""))], theme: .remove(draft.id)),
                "remove selected personal theme and restore dark-mode fallback")
    try require(style.openBaseConfig() && !style.colorSchemes().contains { $0.id == draft.id } &&
                style.getString("style/color_scheme_dark") == "" && style.getBool("global_ascii") == true,
                "personal theme is gone and unrelated settings survive")
    let fallback = SquirrelTheme()
    fallback.load(config: style, dark: true)
    try require(fallback.native, "dark renderer follows the light theme")
    print("PASS: candidate settings, independent fonts, dark-mode preview configuration and create/reload/edit/delete personal theme")
  }

  private static func expect(_ text: String, for input: String, in session: RimeSessionId, using rime: RimeApi_stdbool) throws {
    rime.clear_composition(session)
    for key in input.utf8 {
      try require(rime.process_key(session, Int32(key), 0), "accept '\(input)'")
    }
    var context = RimeContext_stdbool.rimeStructInit()
    try require(rime.get_context(session, &context), "read candidates for '\(input)'")
    defer { _ = rime.free_context(&context) }
    let candidates = UnsafeBufferPointer(start: context.menu.candidates, count: Int(context.menu.num_candidates))
    try require(candidates.contains { $0.text.map { String(cString: $0) } == text }, "'\(text)' for '\(input)'")
  }

  private static func require(_ ok: @autoclosure () -> Bool, _ message: String) throws {
    if !ok() { throw Failure(message: message) }
  }
}
