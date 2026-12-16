#include <WanxiangThemeDocument.h>
#include <cassert>
#include <iostream>

int main() {
  namespace theme = weasel::theme;
  auto root = theme::Parse(R"(
patch:
  style/color_scheme: dark
  preset_color_schemes/dark/name: Dark
  preset_color_schemes/darkness/name: Other
  preset_color_schemes/+:
    third:
      name: Third
  app_options/example.exe/full_shape: true
)");
  assert(theme::OwnsTheme(root, "dark"));
  assert(theme::OwnsTheme(root, "third"));
  assert(!theme::OwnsTheme(root, "missing"));
  assert(!theme::OwnsTheme(theme::Parse(""), "missing"));
  YAML::Node draft(YAML::NodeType::Map);
  draft["name"] = "New";
  draft["wanxiang_custom"] = true;
  draft["back_color"] = theme::ColorHex(0x00234567);
  draft["style"]["font_point"] = 18;
  theme::Store(root, "new_theme", draft);
  auto saved = theme::Parse(YAML::Dump(root));
  const auto patch = theme::Member(saved, "patch");
  const auto created = theme::Member(patch, "preset_color_schemes/new_theme");
  assert(created["style"]["font_point"].as<int>() == 18);
  assert(created["back_color"].as<std::string>() == "0x00234567");
  assert(patch["preset_color_schemes/dark/name"].as<std::string>() == "Dark");
  assert(patch["app_options/example.exe/full_shape"].as<bool>());
  assert(theme::OwnsTheme(saved, "new_theme"));
  auto code = theme::Parse(theme::Code("new_theme", draft));
  assert(theme::OwnsTheme(code, "new_theme"));
  assert(!theme::OwnsTheme(code, "dark"));
  theme::RemoveOwnPatch(saved, "new_theme");
  assert(!theme::OwnsTheme(saved, "new_theme"));
  theme::RemoveOwnPatch(saved, "dark");
  assert(theme::OwnsTheme(saved, "darkness"));
  assert(theme::OwnsTheme(saved, "third"));
  theme::RemoveOwnPatch(saved, "third");
  assert(!theme::OwnsTheme(saved, "third"));
  assert(theme::Member(theme::Member(saved, "patch"), "style/color_scheme").as<std::string>() == "dark");
  assert(!theme::ValidId("a/b") && !theme::ValidId("") && !theme::ValidId("a + b"));
  assert(theme::ValidId("a-b_1"));
  bool rejected = false;
  try { theme::Parse("patch: invalid"); } catch (...) { rejected = true; }
  assert(rejected);
  // RimeSeeMe's root ID and independent style section.
  const auto web = theme::Import(R"(
example:
  name: Example
  author: Tester
  color_format: argb
  back_color: 0xFF123456
  text_color: 0xFF000000
style:
  font_face: Microsoft YaHei
  font_point: 18
  horizontal: true
  layout:
    hilite_padding: 5
    corner_radius: 9
)");
  assert(web.id == "example");
  assert(web.theme["name"].as<std::string>() == "Example");
  assert(web.theme["color_format"].as<std::string>() == "argb");
  assert(web.style["font_point"].as<int>() == 18);
  assert(web.style["layout"]["hilite_padding"].as<int>() == 5);
  // The native exported code round-trips including private style values.
  const auto roundtrip = theme::Import(theme::Code("new_theme", draft));
  assert(roundtrip.id == "new_theme");
  assert(roundtrip.style["font_point"].as<int>() == 18);
  assert(roundtrip.theme["back_color"].as<std::string>() == "0x00234567");
  const auto flat = theme::Import(R"(
patch:
  preset_color_schemes/+:
    other:
      name: Other
      back_color: 0xFFFFFF
      style:
        layout:
          corner_radius: 4
  style/font_point: 22
  style/layout/corner_radius: 10
  style/layout/margin_x: 11
  app_options/example.exe/full_shape: true
)");
  assert(flat.id == "other");
  assert(flat.style["font_point"].as<int>() == 22);
  assert(flat.style["layout"]["corner_radius"].as<int>() == 4);
  assert(flat.style["layout"]["margin_x"].as<int>() == 11);
  assert(!theme::Member(flat.style, "app_options").IsDefined());
  const auto bare = theme::Import("name: Bare\nback_color: 0x00000000\n");
  assert(bare.id.empty() && bare.theme["name"].as<std::string>() == "Bare");
  for (const std::string invalid : {
        "patch: invalid", "style: {font_point: 18}",
        "preset_color_schemes: {a: {back_color: 0xFFFFFF}, b: {back_color: 0x000000}}",
        "id: bad/id\nback_color: 0xFFFFFF",
        "x: {back_color: 0xFFFFFF, style: invalid}"}) {
    bool rejected_import = false;
    try { theme::Import(invalid); } catch (...) { rejected_import = true; }
    assert(rejected_import);
  }
  std::cout << "Verified independent theme creation, copy, removal, color alpha and unrelated custom settings\n";
}
