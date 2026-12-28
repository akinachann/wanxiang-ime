/* SPDX-License-Identifier: GPL-3.0-or-later */
import AppKit
import SwiftUI

/// Runs the installed app's own symbols, dylibs and scheme in a fresh temporary data directory.
@MainActor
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
    let mobile = Set([9, 14, 17, 18].map { "wanxiang_\($0)key" })
    try require(manager?.available.contains { mobile.contains($0.id) } == false, "no mobile keyboard schemes")
    try require(!RimePreferences.saveSchemas([]) && !RimePreferences.saveSchemas(["wanxiang", "wanxiang"]) &&
                !RimePreferences.saveSchemas(["missing"]), "reject invalid scheme lists")
    try checkImport(in: user)
    try checkBrand()
    try checkSchemes(rime)
    try checkSettingsWindow(rime)
    try checkDictionaries(rime, user: user)
    try checkDesktopData(rime, user: user)
    try checkAppearance()
    try checkPersonalStyle()
    for ids in [["wanxiang"], ["wanxiang_english", "wanxiang"]] {
      try require(RimePreferences.saveSchemas(ids) && rime.deploy() && RimePreferences.schemas()?.enabled == ids,
                  "redeploy exact enabled list after consecutive changes")
    }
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

    let groups = RimePreferences.settings(schema: "wanxiang", session: session) ?? []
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
      let selection = RimePreferences.settings(schema: "wanxiang", session: id) ?? []
      try require(selection.contains { $0.id == ways.id && $0.selected == [natural.id] },
                  "runtime input method in each live session and saved configuration")
      try require(selection.contains { $0.id == correction.id && $0.selected == [alternateCorrection] },
                  "runtime boolean in each live session and saved configuration")
      try require(selection.contains { $0.id == fuzzy.id && $0.selected == [fuzzyChoice.id] },
                  "runtime multiple selection in each live session and saved configuration")
    }

    try require(RimePreferences.select(schema: "wanxiang", group: fuzzy.id, values: [], sessions: sessions),
                "clear the multi-select group")
    try require(RimePreferences.settings(schema: "wanxiang")?.contains { $0.id == fuzzy.id && $0.selected.isEmpty } == true,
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
    try expect("hello", for: "hello", in: english, using: rime)
    try require(!RimePreferences.select(schema: "wanxiang", group: correction.id, values: [alternateCorrection],
                                       sessions: [english]), "reject applying a setting to a different active schema")
    print("PASS: full pinyin, Natural Code, two live sessions, persisted single/multiple/boolean settings and separate English schema")
  }

  private static func checkSettingsWindow(_ rime: RimeApi_stdbool) throws {
    _ = NSApplication.shared
    let owner = SquirrelApplicationDelegate()
    owner.config = SquirrelConfig()
    try require(owner.config?.openBaseConfig() == true, "load preferences for the settings window")
    owner.panel = SquirrelPanel(position: .zero)
    defer { owner.config?.close() }
    let model = SettingsWindow(owner: owner)
    let chinese = "wanxiang"
    let english = "wanxiang_english"
    let session = rime.create_session()
    defer { _ = rime.destroy_session(session) }
    try require(session != 0 && rime.select_schema(session, english), "live English session")
    owner.trackSession(session)
    let other = rime.create_session()
    defer { _ = rime.destroy_session(other) }
    try require(other != 0 && rime.select_schema(other, chinese), "second client with a different schema")
    for (id, schema) in [(session, english), (other, chinese), (session, english)] {
      owner.focus(id, sharesAscii: true)
      try require(owner.panelSchema == schema, "shared panel follows the focused input session")
    }
    model.reload()
    try require(model.options.isEmpty, "no settings fetched for collapsed cards")
    model.loadStatusChoices()
    let names = model.statusChoices.map(\.id)
    try require(Set(names).count == names.count && names.contains("ascii_mode") && names.contains("emoji") &&
                names.contains("tone_display"), "status picker reads boolean and grouped scheme switches")
    model.expand(chinese, true)
    model.expand(english, true)
    let englishKeys = Set((model.options[english] ?? []).map(\.id))
    guard let englishSize = model.options[english]?.first(where: { $0.id == "page_size" }),
          let chineseSize = model.options[chinese]?.first(where: { $0.id == "page_size" }),
          let alternate = englishSize.choices.first(where: { !$0.selected }) else {
      throw Failure(message: "missing scheme-specific candidate counts")
    }
    try require(englishKeys.contains("english_user_dict_mode") && !englishKeys.contains("input_types") &&
                model.options[chinese]?.contains { $0.id == "input_types" } == true,
                "English and Pinyin expose their own runtime groups")
    try require(RimePreferences.settings(schema: chinese, session: session) == nil, "reject foreign session on read")
    model.apply(englishSize, values: [alternate.id], to: chinese)
    model.apply(englishSize, values: [alternate.id], to: english)
    model.reload()
    try require(model.options[english]?.first { $0.id == "page_size" }?.selected == [alternate.id] &&
                RimePreferences.settings(schema: english)?.first { $0.id == "page_size" }?.selected == [alternate.id] &&
                model.options[chinese]?.first { $0.id == "page_size" }?.selected == chineseSize.selected,
                "same key independently stored for Chinese and English")
    model.expand(chinese, false)
    try require(model.options[chinese] == nil && model.options[english] != nil, "collapse releases just its own controls")
    let host = NSHostingView(rootView: PreferencesView(model: model))
    for size in [NSSize(width: 710, height: 510), NSSize(width: 920, height: 640)] {
      host.setFrameSize(size)
      host.layoutSubtreeIfNeeded()
      try require(host.bounds.width > 0 && host.bounds.height > 0, "settings layout at \(size)")
    }
    model.setEnabled(english, false)
    model.expand(english, true)
    model.reload()
    try require(model.enabled == [chinese] && model.options[english] == nil && !model.expanded.contains(english),
                "refresh preserves unsaved selection and removes disabled controls")
    model.discardSchemes()
    model.makeFirst(chinese)
    try require(model.enabled.first == chinese && model.schemesDirty, "change preferred scheme")
    model.discardSchemes()
    try require(model.enabled.first == english && !model.schemesDirty, "restore original order")
    model.startGuide()
    try require(model.guide == .selection, "start guide without changing the current selection")
    model.nextStep()
    try require(model.guide == .theme, "reuse deployed schemes without redeploying")
    model.nextStep()
    try require(model.guide == .runtime && model.expanded == Set(model.enabled) &&
                Set(model.options.keys) == Set(model.enabled), "guide expands the enabled schemes only")
    model.previousStep()
    try require(model.guide == .theme, "return from runtime settings to theme selection")
    print("PASS: settings window expansion, draft selection, ordering and per-scheme runtime values")
  }

  private static func checkDictionaries(_ rime: RimeApi_stdbool, user: URL) throws {
    rime.cleanup_all_sessions()
    rime.release_prewarm()
    guard let directory = RimePreferences.userDirectory, let sync = UserDictionary.syncDirectory else {
      throw Failure(message: "missing user or sync directory")
    }
    try require(directory.standardizedFileURL.path == user.standardizedFileURL.path &&
                sync.pathComponents.starts(with: directory.pathComponents), "isolated dictionary paths")
    try require(UserDictionary.names(in: directory).contains("zc"), "discover the learned Pinyin dictionary")
    let export = directory.appendingPathComponent("zc.userdb.tsv")
    try require(UserDictionary.perform(.exportFile, name: "zc", file: export) &&
                !UserDictionary.perform(.exportFile, name: "zc", file: export), "export never overwrites")
    try require(UserDictionary.perform(.importFile, name: "zc", file: export) &&
                !UserDictionary.perform(.restore, name: "zc", file: export), "external files require import")
    try require(UserDictionary.perform(.backup, name: "zc", file: nil), "create local backup")
    var device = [CChar](repeating: 0, count: 8192)
    rime.get_user_data_sync_dir(&device, device.count)
    let file = URL(fileURLWithPath: String(cString: device)).appendingPathComponent("zc.userdb.tsv")
    try require(UserDictionary.perform(.restore, name: "zc", file: file), "restore backup from sync directory")
    let next = rime.create_session()
    defer { _ = rime.destroy_session(next) }
    try require(next != 0 && rime.select_schema(next, "wanxiang"), "start typing after dictionary maintenance")
    try expect("你好", for: "nihk", in: next, using: rime)
    print("PASS: discover, export, import, backup, restore and resume typing")
  }

  private static func checkDesktopData(_ rime: RimeApi_stdbool, user: URL) throws {
    rime.cleanup_all_sessions()
    rime.release_prewarm()
    let path = user.path
    let library = try DesktopData.library(path)
    for type in ["DICTIONARY", "REWRITE", "AUXILIARY"] {
      try require(library.targets.contains { $0.scheme == "wanxiang" && $0.kind == type },
                  "discover resource type " + type)
    }
    let settings = try DesktopData.options(path)
    try require(!settings.enabled && WXNextSync(path, 1) == 0, "no implicit WebDAV or timers")
    guard let dir = UserDictionary.syncDirectory, let rawID = rime.get_user_id() else {
      throw Failure(message: "missing device sync location")
    }
    let id = String(cString: rawID)
    try DesktopData.relocate(path, to: dir.path, id: "desktop-check")
    let liveID = rime.get_user_id().map { String(cString: $0) }
    try DesktopData.relocate(path, to: dir.path, id: id)
    try require(liveID == "desktop-check", "live sync ID")
    let other = user.appendingPathComponent("alternate-sync")
    try FileManager.default.createDirectory(at: other, withIntermediateDirectories: true)
    try DesktopData.relocate(path, to: other.path, id: id)
    try require(UserDictionary.syncDirectory?.path == other.path, "live sync directory")
    try DesktopData.relocate(path, to: dir.path, id: id)
    print("PASS: installed resource catalog and sync identity")
  }

  private static func checkImport(in root: URL) throws {
    let files = FileManager.default
    let source = root.appendingPathComponent("test-source")
    let target = root.appendingPathComponent("test-target")
    try files.createDirectory(at: source, withIntermediateDirectories: true)
    try files.createDirectory(at: target, withIntermediateDirectories: true)
    for name in ["sample.schema.yaml", "user.yaml", "default.custom.yaml", "en.userdb.tsv"] {
      try Data(name.utf8).write(to: source.appendingPathComponent(name))
    }
    try files.createSymbolicLink(at: source.appendingPathComponent("alias.lua"),
                                 withDestinationURL: source.appendingPathComponent("user.yaml"))
    let count = try SchemeImport.copy(from: source, to: target)
    let repeatCount = try SchemeImport.copy(from: source, to: target)
    let copied = try files.contentsOfDirectory(atPath: target.path)
    try require(count == 1 && repeatCount == 0 && copied == ["sample.schema.yaml"],
                "scheme import excludes links, device state and snapshots and preserves existing files")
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
    style.close()
    print("PASS: candidate settings, independent fonts, dark-mode preview configuration and create/reload/edit/delete personal theme")
  }

  private static func checkPersonalStyle() throws {
    let style = SquirrelConfig()
    try require(style.openBaseConfig(), "read style before personal edits")
    let original = FrontendSettings(style)
    var edited = original
    edited[text: "style/color_scheme"] = "clean_white"
    edited[text: "style/color_scheme_dark"] = "clean_white"
    edited[text: "style/candidate_list_layout"] = "stacked"
    edited[text: "style/candidate_format"] = "[label]. [candidate] [comment]"
    edited[number: "style/font_point"] = 23
    edited[number: FrontendSettings.maxLength.id] = 2
    edited[flag: "style/vertical_auto_reverse"] = true
    edited[text: "style/hover_type"] = "hilite"
    edited[text: "style/scroll_behavior"] = "candidate"
    edited.statusOptions = ["schema", "ascii_mode"]
    let app = "org.wanxiang.verify"
    edited.setApplicationFlag(false, app: app, option: "simplification")
    edited.setApplicationFlag(true, app: app, option: "bad/path")
    try require(edited.applicationFlag(app, "bad/path") == nil && !FrontendSettings.validOption("no_inline"),
                "reject nested or reserved custom application options")
    style.close()
    try require(RimePreferences.saveAppearance(edited.changes(from: original)) && style.openBaseConfig(),
                "save and reopen personal style")
    let theme = SquirrelTheme()
    theme.load(config: style, dark: false)
    try require(!theme.linear && theme.font.pointSize == 23 && theme.autoReverse &&
                theme.hoverType == "hilite" && theme.scrollBehavior == "candidate" &&
                theme.displayCandidate("👩‍💻万象") == "👩‍💻万…" && theme.displayCandidate("万象") == "万象",
                "personal values take precedence over preset font and layout without splitting emoji")
    let sample = SquirrelView(frame: NSRect(x: 0, y: 0, width: 500, height: 180))
    sample.lightTheme = theme
    sample.darkTheme = theme
    sample.render(preedit: "", selection: .empty, candidates: ["万象拼音", "你好", "测试"],
                  comments: ["", "", ""], labels: ["1", "2", "3"], highlighted: 0,
                  reversed: true, page: 0, lastPage: true, size: sample.bounds.size)
    try require(sample.hilightedIndex == 2 && sample.candidateRanges.count == 3 &&
                sample.textView.string.hasPrefix("3. 测试") && sample.textView.string.contains("1. 万象…") &&
                SquirrelView.candidateIndex(0, count: 3, reversed: true) == 2 &&
                SquirrelView.candidateIndex(0, count: 3, reversed: false) == 0,
                "reversed preview keeps selection numbers and maps clicked rows to engine indices")
    let saved = FrontendSettings(style)
    try require(saved.statusOptions == ["schema", "ascii_mode"], "persist selected status options")
    var restored = saved
    restored.reset(FrontendSettings.candidateKeys)
    let preview = restored.preview(over: style, from: saved, scheme: "clean_white", dark: false)
    try require(preview.linear && preview.font.pointSize == 16, "preview follows the preset after reset")
    style.close()
    try require(RimePreferences.saveAppearance(restored.changes(from: saved)) && style.openBaseConfig(),
                "persist reset of personal layout")
    let resolved = SquirrelTheme()
    resolved.load(config: style, dark: true)
    try require(resolved.linear && resolved.font.pointSize == 16 && style.getDouble("personal_style/font_point") == nil &&
                style.getAppOptions(app)["simplification"] == false && style.getAppOptions(app)["no_inline"] == true,
                "reset follows theme without losing app options")
    style.close()
    print("PASS: guide, shared candidate rendering, per-application options and personal style reset")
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
