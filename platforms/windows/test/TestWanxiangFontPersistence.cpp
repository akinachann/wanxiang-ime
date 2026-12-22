#include <WanxiangThemePersistence.h>
#include <WanxiangAppOptions.h>
#include <WanxiangGeneralSettings.h>
#include <rime_levers_api.h>
#include "../WeaselDeployer/FontOrder.h"
#include <cassert>
#include <iostream>

namespace fs = std::filesystem;
namespace theme = weasel::theme;

// Exercise the same picker model used by the settings page, then persist its
// result through the real compiler and reload it below.
static std::string TestFontOrder() {
  namespace fp = weasel::font_preview;
  const std::wstring prefix = L"Segoe UI Emoji:23:23,Segoe UI Emoji:30:39,Cambria Math:2200:22ff,";
  const auto base = prefix + L"Microsoft YaHei,SimSun";
  auto order = fp::FontOrder::Read(base);
  assert(order && order->families.size() == 2 && order->families.front() == L"Microsoft YaHei");
  assert(order->Place(L"LXGW WenKai", 2) == 2);
  assert(order->Place(L"LXGW WenKai", 0) == 0);
  assert(order->Expression() == prefix + L"LXGW WenKai,Microsoft YaHei,SimSun");
  assert(order->Place(L"LXGW WenKai", 2) == 1);
  assert(order->Place(L"LXGW WenKai", 1) == 1);
  assert(order->Place(L"LXGW WenKai", 0) == 0);
  assert(order->families.size() == 3 && order->Remove(2));
  assert(order->Expression() == prefix + L"LXGW WenKai,Microsoft YaHei");
  assert(!order->Remove(-1) && order->Place(L"Invalid:name", 0) < 0);
  fp::Attributes attrs;
  std::vector<fp::Mapping> mappings;
  assert(fp::Parse(order->Expression(), attrs, mappings));
  auto first = [&](UINT32 cp) -> std::wstring {
    for (const auto& m : mappings)
      if (cp >= m.range.first && cp <= m.range.last) return m.family;
    return {};
  };
  assert(first(0x23) == L"Segoe UI Emoji" && first(0x31) == L"Segoe UI Emoji");
  assert(first(0x2211) == L"Cambria Math" && first(0x4e2d) == L"LXGW WenKai");
  auto comment = fp::FontOrder::Read(L"Cambria Math:2200:22ff:bold,Base,Other");
  assert(comment && comment->Place(L"Other", 0) == 0);
  assert(comment->Expression() == L"Cambria Math:2200:22ff:bold,Other,Base");
  auto label = fp::FontOrder::Read(L"Base:italic,Symbol::7f,Other");
  assert(label && label->Remove(0) && !label->Remove(0));
  assert(label->Expression() == L"Symbol::7f:italic,Other");
  auto only_range = fp::FontOrder::Read(L"Symbols:2200:22ff");
  assert(only_range && only_range->families.empty() && only_range->Place(L"New", 0) == 0);
  assert(only_range->Expression() == L"Symbols:2200:22ff,New");
  auto full = fp::FontOrder::Read(L"Base:0:10ffff,base,Other");
  assert(full && full->families.size() == 2);
  const auto broken = L"Chosen" + base.substr(base.find(L':'));
  assert(fp::LegacyChoice(broken, base) == L"Chosen");
  assert(fp::LegacyChoice(base, base).empty());
  assert(fp::LegacyChoice(broken + L",Custom", base).empty());
  assert(fp::LegacyChoice(L"X:2200:22ff,A", L"Cambria Math:2200:22ff,A") == L"X");
  const auto face = order->Expression();
  return std::string(face.begin(), face.end());
}

static YAML::Node Fonts(int point) {
  YAML::Node fonts(YAML::NodeType::Map);
  fonts["font_face"] = "Microsoft YaHei,Segoe UI";
  fonts["label_font_face"] = "";
  fonts["comment_font_face"] = "Consolas";
  fonts["font_point"] = point;
  fonts["label_font_point"] = 12;
  fonts["comment_font_point"] = 0;
  return fonts;
}

static void VerifyNative(RimeApi* api, int point) {
  RimeConfig config = {};
  assert(api->config_open("weasel", &config));
  int actual = -1;
  assert(api->config_get_int(&config, "style/font_point", &actual) && actual == 16);
  assert(api->config_get_int(&config, "preset_color_schemes/custom/style/font_point", &actual) &&
         actual == 18);
  Bool full_shape = False;
  assert(api->config_get_bool(&config, "app_options/example.exe/full_shape", &full_shape) &&
         full_shape);
  if (point) {
    assert(api->config_get_int(&config, "wanxiang_font_override/font_point", &actual) &&
           actual == point);
    const auto* face = api->config_get_cstring(&config, "wanxiang_font_override/font_face");
    assert(face && std::string(face) == "Microsoft YaHei,Segoe UI");
    const auto* label = api->config_get_cstring(&config, "wanxiang_font_override/label_font_face");
    assert(label && std::string(label).empty());
    assert(api->config_get_int(&config, "wanxiang_font_override/comment_font_point", &actual) &&
           actual == 0);
  } else {
    assert(!api->config_get_int(&config, "wanxiang_font_override/font_point", &actual));
  }
  api->config_close(&config);
}

int wmain(int argc, wchar_t** argv) {
  assert(argc == 2);
  const fs::path root(argv[1]);
  assert(!fs::exists(root));  // Never run against an existing user workspace.
  const auto shared = root / "shared";
  const auto user = root / "user";
  fs::create_directories(shared);
  fs::create_directories(user);
  const auto custom = user / "weasel.custom.yaml";
  const auto compiled = user / "build" / "weasel.yaml";
  assert(theme::SaveThemeFile(shared / "weasel.yaml", theme::Parse(R"(
config_version: '1'
style:
  font_face: Microsoft YaHei
  font_point: 16
  color_scheme: light
  color_scheme_dark: dark
preset_color_schemes:
  light: {name: Light, back_color: 0xFFFFFF}
  dark: {name: Dark, back_color: 0x000000}
app_options:
  Code.exe: {full_shape: true, ascii_mode: false}
  code.exe: {ascii_punct: true}
  empty.exe: {ascii_mode: true}
)")));
  const auto initial_custom = theme::Parse(R"(
customization: {generator: test}
patch:
  style/color_scheme_dark: dark
  app_options/example.exe/full_shape: true
  preset_color_schemes/custom:
    name: Custom
    back_color: 0x888888
    style: {font_point: 18}
  wanxiang_font_override/font_point: 99
  wanxiang_font_override_extra: keep
  "style/layout/margin_x": 10
)");

  auto* api = rime_get_api();
  assert(api);
  RIME_STRUCT(RimeTraits, traits);
  const auto shared_utf8 = shared.u8string();
  const auto user_utf8 = user.u8string();
  traits.shared_data_dir = shared_utf8.c_str();
  traits.user_data_dir = user_utf8.c_str();
  traits.prebuilt_data_dir = shared_utf8.c_str();
  traits.app_name = "rime.wanxiang-font-persistence-test";
  traits.log_dir = "";
  api->setup(&traits);
  api->deployer_initialize(nullptr);

  // Capture the actual compiler output without a custom file, so the
  // clean-install rollback test cannot accidentally compare against a
  // stale personalized build after multiple saves in the same second.
  assert(!fs::exists(custom));
  assert(api->deploy_config_file("weasel.yaml", "config_version"));
  const auto clean_compiled = theme::Parse(theme::ReadThemeFile(compiled));
  assert(theme::SaveThemeFile(custom, initial_custom));

  assert(theme::SaveAndDeployFontOverride(api, custom, compiled,
      theme::Parse(theme::ReadThemeFile(custom)), Fonts(24)));
  VerifyNative(api, 24);
  auto saved = theme::Parse(theme::ReadThemeFile(custom));
  auto patch = theme::Member(saved, "patch");
  assert(!theme::Member(patch, "wanxiang_font_override/font_point").IsDefined());
  assert(patch["wanxiang_font_override_extra"].as<std::string>() == "keep");
  assert(patch["style/layout/margin_x"].as<int>() == 10);
  assert(saved["customization"]["generator"].as<std::string>() == "Wanxiang::Settings");

  // Deterministically reproduce two saves with an identical source timestamp.
  const auto stamp = fs::last_write_time(custom);
  theme::StoreFontOverride(saved, Fonts(30));
  assert(theme::SaveNativeCustomization(api, custom, saved));
  fs::last_write_time(custom, stamp);
  assert(theme::FontOverrideMatches(theme::Parse(theme::ReadThemeFile(compiled)), Fonts(24)));
  assert(theme::DeployVerified(api, custom, compiled, [](const YAML::Node& out) {
    return theme::FontOverrideMatches(out, Fonts(30));
  }));
  VerifyNative(api, 30);

  // Real levers API: the native theme selector must preserve our map and
  // unrelated user patches when it loads and rewrites weasel.custom.yaml.
  auto* module = api->find_module("levers");
  assert(module);
  auto* levers = reinterpret_cast<RimeLeversApi*>(module->get_api());
  assert(levers);
  auto* settings = levers->custom_settings_init("weasel", "WanxiangFontPersistenceTest");
  assert(settings && levers->load_settings(settings));
  assert(levers->customize_string(settings, "style/color_scheme", "custom"));
  assert(levers->save_settings(settings));
  levers->custom_settings_destroy(settings);
  assert(theme::DeployVerified(api, custom, compiled, [](const YAML::Node& out) {
    const auto style = theme::Member(out, "style");
    return theme::FontOverrideMatches(out, Fonts(30)) &&
           theme::Member(style, "color_scheme").as<std::string>() == "custom";
  }));
  VerifyNative(api, 30);
  saved = theme::Parse(theme::ReadThemeFile(custom));
  patch = theme::Member(saved, "patch");
  assert(patch["wanxiang_font_override_extra"].as<std::string>() == "keep");
  assert(patch["style/layout/margin_x"].as<int>() == 10);
  assert(patch["style/color_scheme"].as<std::string>() == "custom");
  assert(patch["style/color_scheme_dark"].as<std::string>() == "dark");
  assert(patch["app_options/example.exe/full_shape"].as<bool>());

  // Restoring theme fonts removes only the independent font override.
  assert(theme::SaveAndDeployFontOverride(api, custom, compiled, saved, YAML::Node()));
  VerifyNative(api, 0);
  saved = theme::Parse(theme::ReadThemeFile(custom));
  patch = theme::Member(saved, "patch");
  assert(!theme::Member(patch, "wanxiang_font_override").IsDefined());
  assert(patch["preset_color_schemes/custom"]["style"]["font_point"].as<int>() == 18);
  assert(patch["style/color_scheme"].as<std::string>() == "custom");
  assert(patch["wanxiang_font_override_extra"].as<std::string>() == "keep");

  // A failed atomic replace must not modify another file or report success.
  const auto before = theme::ReadThemeFile(custom);
  assert(!theme::SaveThemeFile(user / "build", saved));  // destination is a directory
  assert(theme::ReadThemeFile(custom) == before);
  // Exercise the actual EVO compiler, including clearing a bundled option
  // through an empty per-app map instead of serializing a null leaf patch.
  namespace app = weasel::app_options;
  const auto app_config = theme::Parse(theme::ReadThemeFile(compiled));
  auto before_rules = app::ReadRules(app_config);
  auto after_rules = before_rules;
  app::Set(after_rules, "CODE.EXE", "full_shape", std::nullopt);
  app::Set(after_rules, "code.exe", "ascii_mode", true);
  app::Set(after_rules, "code.exe", "vim_mode", false);
  app::Set(after_rules, "browser.exe", "inline_preedit", true);
  app::Set(after_rules, "empty.exe", "ascii_mode", std::nullopt);
  const auto app_changes = app::Diff(before_rules, after_rules);
  auto app_custom = theme::Parse(theme::ReadThemeFile(custom));
  app::StoreChanges(app_custom, app_config, app_changes);
  assert(theme::SaveNativeCustomization(api, custom, app_custom));
  assert(theme::DeployVerified(api, custom, compiled, [&](const YAML::Node& out) {
    return app::Matches(out, app_changes);
  }));
  const auto verify_apps = [&] {
    RimeConfig config = {};
    assert(api->config_open("weasel", &config));
    Bool value = False;
    assert(!api->config_get_bool(&config, "app_options/Code.exe/full_shape", &value));
    assert(!api->config_get_bool(&config, "app_options/code.exe/full_shape", &value));
    assert(api->config_get_bool(&config, "app_options/Code.exe/ascii_mode", &value) && value);
    assert(api->config_get_bool(&config, "app_options/code.exe/ascii_punct", &value) && value);
    assert(api->config_get_bool(&config, "app_options/Code.exe/vim_mode", &value) && !value);
    assert(api->config_get_bool(&config, "app_options/browser.exe/inline_preedit", &value) && value);
    assert(!api->config_get_bool(&config, "app_options/empty.exe/ascii_mode", &value));
    assert(api->config_get_bool(&config, "app_options/example.exe/full_shape", &value) && value);
    api->config_close(&config);
  };
  verify_apps();
  settings = levers->custom_settings_init("weasel", "WanxiangAppPersistenceTest");
  assert(settings && levers->load_settings(settings));
  assert(levers->customize_string(settings, "style/color_scheme_dark", "light"));
  assert(levers->save_settings(settings));
  levers->custom_settings_destroy(settings);
  assert(theme::DeployVerified(api, custom, compiled, [&](const YAML::Node& out) {
    return app::Matches(out, app_changes) &&
           theme::Member(theme::Member(out, "style"), "color_scheme_dark").as<std::string>() == "light";
  }));
  verify_apps();
  VerifyNative(api, 0);
  // One staged settings transaction can change native global notification
  // options, independent behavior and the font group without touching themes
  // or application rules. Verify through the real EVO compiler and API.
  namespace general = weasel::general;
  auto base_config = theme::Parse(theme::ReadThemeFile(compiled));
  const auto prior = general::Read(base_config);
  auto common = prior;
  common.notifications = general::Notifications::Selected;
  common.options = {"ascii_mode", "schema"};
  common.duration = 750;
  common.global_ascii = true;
  common.force_notifications = true;
  common.overrides = {{"inline_preedit", "true"}, {"hover_type", "semi_hilite"},
                      {"paging_on_scroll", "false"}, {"candidate_abbreviate_length", "0"}};
  auto common_custom = theme::Parse(theme::ReadThemeFile(custom));
  general::Store(common_custom, base_config, prior, common);
  theme::StoreFontOverride(common_custom, Fonts(22));
  assert(theme::SaveNativeCustomization(api, custom, common_custom));
  const auto common_matches = [&](const YAML::Node& out) {
    return general::Matches(out, prior, common) && theme::FontOverrideMatches(out, Fonts(22)) &&
        app::Matches(out, app_changes);
  };
  assert(theme::DeployVerified(api, custom, compiled, common_matches));
  const auto verify_general = [&] {
    RimeConfig config = {};
    assert(api->config_open("weasel", &config));
    Bool value = False;
    int duration = -1;
    assert(api->config_get_bool(&config, "global_ascii", &value) && value);
    assert(api->config_get_bool(&config, "wanxiang_notifications_global", &value) && value);
    assert(api->config_get_int(&config, "show_notifications_time", &duration) && duration == 750);
    const auto* inline_value = api->config_get_cstring(&config, "wanxiang_behavior_override/inline_preedit");
    assert(inline_value && std::string(inline_value) == "true");
    const auto* hover = api->config_get_cstring(&config, "wanxiang_behavior_override/hover_type");
    assert(hover && std::string(hover) == "semi_hilite");
    assert(api->config_get_bool(&config, "wanxiang_behavior_override/paging_on_scroll", &value) && !value);
    RimeConfigIterator iter{};
    std::set<std::string> options;
    assert(api->config_begin_list(&iter, &config, "show_notifications"));
    while (api->config_next(&iter)) {
      const auto* option = api->config_get_cstring(&config, iter.path);
      if (option) options.insert(option);
    }
    api->config_end(&iter);
    assert(options == common.options);
    api->config_close(&config);
  };
  verify_general();
  VerifyNative(api, 22);
  settings = levers->custom_settings_init("weasel", "WanxiangGeneralPersistenceTest");
  assert(settings && levers->load_settings(settings));
  assert(levers->customize_string(settings, "style/color_scheme", "dark"));
  assert(levers->save_settings(settings));
  levers->custom_settings_destroy(settings);
  assert(theme::DeployVerified(api, custom, compiled, [&](const YAML::Node& out) {
    return common_matches(out) &&
      theme::Member(theme::Member(out, "style"), "color_scheme").as<std::string>() == "dark";
  }));
  verify_general();
  verify_apps();
  VerifyNative(api, 22);
  base_config = theme::Parse(theme::ReadThemeFile(compiled));
  auto restored = common;
  restored.notifications = general::Notifications::Off;
  restored.global_ascii = false;
  restored.force_notifications = false;
  restored.overrides.clear();
  common_custom = theme::Parse(theme::ReadThemeFile(custom));
  general::Store(common_custom, base_config, common, restored);
  theme::StoreFontOverride(common_custom, YAML::Node());
  assert(theme::SaveNativeCustomization(api, custom, common_custom));
  assert(theme::DeployVerified(api, custom, compiled, [&](const YAML::Node& out) {
    return general::Matches(out, common, restored) &&
        theme::FontOverrideMatches(out, YAML::Node()) && app::Matches(out, app_changes);
  }));
  VerifyNative(api, 0);
  verify_apps();
  // Partial personal settings must apply independently of colors and native
  // app rules, and clearing one field must not clear another.
  const auto appearance_base = theme::Parse(theme::ReadThemeFile(compiled));
  const auto old_fonts = theme::ReadFontOverrides(appearance_base);
  auto new_fonts = old_fonts;
  new_fonts["font_face"] = TestFontOrder();
  new_fonts["font_point"] = "19";
  new_fonts["label_font_point"] = "0";
  auto appearance_before = general::Read(appearance_base);
  auto appearance_after = appearance_before;
  appearance_after.overrides["layout_type"] = "horizontal";
  appearance_after.overrides["layout_align_type"] = "center";
  appearance_after.overrides["vertical_text_with_wrap"] = "true";
  appearance_after.overrides["antialias_mode"] = "grayscale";
  appearance_after.overrides["label_format"] = "[%s]";
  auto appearance_custom = theme::Parse(theme::ReadThemeFile(custom));
  theme::StoreFontChanges(appearance_custom, appearance_base, old_fonts, new_fonts);
  general::Store(appearance_custom, appearance_base, appearance_before, appearance_after);
  assert(theme::SaveNativeCustomization(api, custom, appearance_custom));
  const auto appearance_matches = [&](const YAML::Node& out) {
    return theme::FontChangesMatch(out, old_fonts, new_fonts) &&
           general::Matches(out, appearance_before, appearance_after) &&
           app::Matches(out, app_changes);
  };
  assert(theme::DeployVerified(api, custom, compiled, appearance_matches));
  settings = levers->custom_settings_init("weasel", "WanxiangAppearancePersistenceTest");
  assert(settings && levers->load_settings(settings));
  assert(levers->customize_string(settings, "style/color_scheme", "custom"));
  assert(levers->save_settings(settings));
  levers->custom_settings_destroy(settings);
  assert(theme::DeployVerified(api, custom, compiled, appearance_matches));
  RimeConfig appearance_config{};
  assert(api->config_open("weasel", &appearance_config));
  int point = -1;
  assert(api->config_get_int(&appearance_config, "wanxiang_font_override/font_point", &point) && point == 19);
  assert(api->config_get_int(&appearance_config, "wanxiang_font_override/label_font_point", &point) && point == 0);
  assert(!api->config_get_int(&appearance_config, "wanxiang_font_override/comment_font_point", &point));
  const auto* selected_face = api->config_get_cstring(&appearance_config, "wanxiang_font_override/font_face");
  assert(selected_face && new_fonts.at("font_face") == selected_face);
  const auto* layout = api->config_get_cstring(&appearance_config, "wanxiang_behavior_override/layout_type");
  assert(layout && std::string(layout) == "horizontal");
  api->config_close(&appearance_config);

  const auto changed_config = theme::Parse(theme::ReadThemeFile(compiled));
  auto reset_fonts = new_fonts;
  reset_fonts.erase("font_point");
  auto reset_appearance = appearance_after;
  reset_appearance.overrides.erase("layout_type");
  appearance_custom = theme::Parse(theme::ReadThemeFile(custom));
  theme::StoreFontChanges(appearance_custom, changed_config, new_fonts, reset_fonts);
  general::Store(appearance_custom, changed_config, appearance_after, reset_appearance);
  assert(theme::SaveNativeCustomization(api, custom, appearance_custom));
  assert(theme::DeployVerified(api, custom, compiled, [&](const YAML::Node& out) {
    return theme::FontChangesMatch(out, new_fonts, reset_fonts) &&
           theme::ReadFontOverrides(out) == reset_fonts &&
           general::Matches(out, appearance_after, reset_appearance) &&
           app::Matches(out, app_changes);
  }));
  // Reset every remaining personal override through native Levers. Verify
  // the group keys are absent both in the saved patch and compiled settings.
  const auto partial = theme::Parse(theme::ReadThemeFile(compiled));
  const weasel::font_settings::Values no_fonts;
  auto no_appearance = reset_appearance;
  no_appearance.overrides.clear();
  auto final_reset = theme::Parse(theme::ReadThemeFile(custom));
  theme::StoreFontChanges(final_reset, partial, reset_fonts, no_fonts);
  general::Store(final_reset, partial, reset_appearance, no_appearance);
  const auto no_groups = [](const YAML::Node& node) {
    return !theme::Member(node, "wanxiang_font_override").IsDefined() &&
           !theme::Member(node, "wanxiang_behavior_override").IsDefined();
  };
  assert(theme::SaveNativeCustomization(api, custom, final_reset));
  assert(no_groups(theme::Member(theme::Parse(theme::ReadThemeFile(custom)), "patch")));
  assert(theme::DeployVerified(api, custom, compiled, [&](const YAML::Node& out) {
    return no_groups(out) && app::Matches(out, app_changes);
  }));
  // Migrate previously emitted empty maps when the user applies a reset.
  auto legacy = theme::Parse(theme::ReadThemeFile(custom));
  legacy["patch"]["wanxiang_font_override"] = YAML::Node(YAML::NodeType::Map);
  legacy["patch"]["wanxiang_behavior_override"] = YAML::Node(YAML::NodeType::Map);
  assert(theme::SaveThemeFile(custom, legacy));  // old writer fixture
  assert(theme::DeployVerified(api, custom, compiled, [](const YAML::Node& out) {
    return theme::Member(out, "wanxiang_font_override").IsMap() &&
           theme::Member(out, "wanxiang_behavior_override").IsMap();
  }));
  assert(theme::PruneEmptyPersonalOverrides(legacy));
  assert(theme::SaveNativeCustomization(api, custom, legacy));
  assert(no_groups(theme::Member(theme::Parse(theme::ReadThemeFile(custom)), "patch")));
  assert(theme::DeployVerified(api, custom, compiled, [&](const YAML::Node& out) {
    return no_groups(out) && app::Matches(out, app_changes);
  }));
  verify_apps();

  // Real compiler rollback after a deliberately rejected setting verification.
  // Preserve exact original bytes, not a reserialized YAML approximation.
  const auto original_bytes = theme::ReadThemeFile(custom);
  // Levers' YAML emitter need not end with a newline. Appending '#' directly
  // would change the preceding scalar instead of adding a comment.
  const auto preserved_bytes = original_bytes + "\n# retain user comment\n";
  assert(theme::SameConfig(theme::Parse(original_bytes), theme::Parse(preserved_bytes)));
  assert(theme::WriteThemeBytes(custom, preserved_bytes));
  auto preserved = theme::Parse(theme::ReadThemeFile(compiled));
  bool rollback_failed = false;
  const auto force_change = [&] {
    auto draft = theme::Parse(theme::ReadThemeFile(custom));
    draft["patch"]["style/font_point"] = 47;
    assert(theme::SaveNativeCustomization(api, custom, draft));
    assert(theme::DeployVerified(api, custom, compiled, [](const YAML::Node& out) {
      const auto point = theme::Member(theme::Member(out, "style"), "font_point");
      return point.IsScalar() && point.Scalar() == "47";
    }));
    return false;  // e.g. a later verification or registry operation failed.
  };
  assert(!theme::WithCustomizationRollback(api, custom, compiled, force_change,
      [&] { rollback_failed = true; }));
  assert(theme::ReadThemeFile(custom) == preserved_bytes);
  assert(!rollback_failed);
  assert(theme::SameConfig(preserved, theme::Parse(theme::ReadThemeFile(compiled)), true));

  // A clean install must not gain a custom file after a failed operation.
  assert(theme::SaveThemeFile(custom, theme::Parse("patch: {}")));
  assert(theme::DeployVerified(api, custom, compiled, [&](const YAML::Node& out) {
    return theme::SameConfig(clean_compiled, out, true);
  }));
  assert(fs::remove(custom));
  preserved = theme::Parse(theme::ReadThemeFile(compiled));
  assert(theme::SameConfig(clean_compiled, preserved, true));
  rollback_failed = false;
  assert(!theme::WithCustomizationRollback(api, custom, compiled, force_change,
      [&] { rollback_failed = true; }));
  assert(!fs::exists(custom));
  assert(!rollback_failed);
  assert(theme::SameConfig(preserved, theme::Parse(theme::ReadThemeFile(compiled)), true));
  api->finalize();
  std::cout << "Verified actual EVO deploy/config readback, same-second save, "
               "native levers round-trip, reset and atomic write failure\n";
}

