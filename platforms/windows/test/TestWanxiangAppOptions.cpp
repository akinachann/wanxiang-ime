#include <WanxiangAppOptions.h>
#include <cassert>
#include <iostream>

int main() {
  namespace app = weasel::app_options;
  namespace theme = weasel::theme;
  const auto compiled = theme::Parse(R"(
app_options:
  Code.exe:
    full_shape: true
    ascii_mode: false
    unknown_value: preserve
  code.exe:
    ascii_punct: true
    full_shape: false
  browser.exe:
    inline_preedit: true
  invalid:
    full_shape: true
)");
  auto before = app::ReadRules(compiled);
  assert(app::Get(before, "code.exe", "full_shape") == false);
  assert(app::Get(before, "code.exe", "ascii_punct") == true);
  auto after = before;
  app::Set(after, "CODE.EXE", "full_shape", std::nullopt);
  app::Set(after, "code.exe", "ascii_mode", true);
  app::Set(after, "code.exe", "vim_mode", false);
  app::Set(after, "new.exe", "inline_preedit", true);
  assert(!app::Get(after, "code.exe", "full_shape").has_value());
  assert(app::Get(after, "code.exe", "vim_mode").has_value());
  app::Set(after, "../bad.exe", "ascii_mode", true);
  app::Set(after, "new.exe", "bad/option", true);
  assert(!after.count("../bad.exe"));
  assert(!app::Get(after, "new.exe", "bad/option").has_value());
  const auto changes = app::Diff(before, after);
  assert(changes.size() == 2);
  auto custom = theme::Parse(R"(
customization: {generator: Existing}
patch:
  app_options:
    Code.exe: {unknown_value: manual, full_shape: true}
    browser.exe: {inline_preedit: true}
  app_options/+:
    code.exe: {ascii_punct: true}
    other.exe: {ascii_mode: true}
  app_options/Code.exe: {another_option: false}
  app_options/Code.exe/full_shape: true
  app_options/Code.exe/extra_flag: true
  app_options/browser.exe/ascii_punct: false
  style/color_scheme: dark
  wanxiang_font_override: {font_point: 24}
)");
  app::StoreChanges(custom, compiled, changes);
  const auto patch = theme::Member(theme::Parse(YAML::Dump(custom)), "patch");
  assert(!theme::Member(patch, "app_options/Code.exe/full_shape").IsDefined());
  assert(patch["app_options"]["browser.exe"]["inline_preedit"].as<bool>());
  assert(patch["app_options/+"]["other.exe"]["ascii_mode"].as<bool>());
  assert(!patch["app_options/browser.exe/ascii_punct"].as<bool>());
  assert(patch["style/color_scheme"].as<std::string>() == "dark");
  assert(patch["wanxiang_font_override"]["font_point"].as<int>() == 24);
  assert(custom["customization"]["generator"].as<std::string>() == "Existing");
  const auto exact = patch["app_options/Code.exe"];
  const auto lower = patch["app_options/code.exe"];
  assert(!theme::Member(exact, "full_shape").IsDefined());
  assert(!theme::Member(lower, "full_shape").IsDefined());
  assert(exact["ascii_mode"].as<bool>() && lower["ascii_mode"].as<bool>());
  assert(!exact["vim_mode"].as<bool>() && !lower["vim_mode"].as<bool>());
  assert(exact["unknown_value"].as<std::string>() == "manual");
  assert(!exact["another_option"].as<bool>() && exact["extra_flag"].as<bool>());
  assert(lower["ascii_punct"].as<bool>());
  YAML::Node built;
  built["app_options"]["Code.exe"] = YAML::Clone(exact);
  built["app_options"]["code.exe"] = YAML::Clone(lower);
  built["app_options"]["new.exe"] = YAML::Clone(patch["app_options/new.exe"]);
  assert(app::Matches(built, changes));
  built["app_options"]["Code.exe"]["full_shape"] = false;
  assert(!app::Matches(built, changes)); // false is not inherited
  auto empty = theme::Parse("patch: {}");
  app::Changes clear = {{"code.exe", {{"full_shape", std::nullopt}, {"ascii_mode", std::nullopt}}}};
  auto base = theme::Parse("app_options: {Code.exe: {full_shape: true, ascii_mode: false}}");
  app::StoreChanges(empty, base, clear);
  assert(empty["patch"]["app_options/Code.exe"].IsMap());
  assert(empty["patch"]["app_options/Code.exe"].size() == 0);
  std::cout << "Verified native app rule diff, case aliases, tri-state, manual patches and unrelated data\n";
}
