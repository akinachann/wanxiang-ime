#pragma once
#include <windows.h>
#include <d2d1_2.h>
#include <dwrite_2.h>
#include <wrl/client.h>
#include <algorithm>
#include <cwctype>
#include <map>
#include <string>
#include <vector>
#include <utility>
#include <cwchar>

// Embedded preview uses DirectWrite fallback ranges, sizes and style attributes,
// rather than the settings-center chrome font. No modal or preview popup.
namespace weasel::font_preview {
using Microsoft::WRL::ComPtr;
inline std::vector<std::wstring> Split(const std::wstring& text, wchar_t sep) {
  std::vector<std::wstring> parts;
  size_t start = 0;
  for (;;) {
    const auto end = text.find(sep, start);
    parts.push_back(text.substr(start, end == std::wstring::npos ? end : end - start));
    if (end == std::wstring::npos) return parts;
    start = end + 1;
  }
}
inline std::wstring Trim(const std::wstring& text) {
  const auto first = text.find_first_not_of(L" \t");
  if (first == std::wstring::npos) return {};
  return text.substr(first, text.find_last_not_of(L" \t") - first + 1);
}
inline std::wstring Primary(const std::wstring& face) {
  return Trim(face.substr(0, face.find_first_of(L",:")));
}
inline std::wstring ReplacePrimary(const std::wstring& face, const std::wstring& name) {
  const auto end = face.find_first_of(L",:");
  return name + (end == std::wstring::npos ? L"" : face.substr(end));
}
inline ComPtr<IDWriteFactory2> Factory() {
  ComPtr<IDWriteFactory2> factory;
  DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory2),
                      reinterpret_cast<IUnknown**>(factory.GetAddressOf()));
  return factory;
}
inline std::vector<std::wstring> InstalledFamilies() {
  std::vector<std::wstring> result;
  auto factory = Factory();
  ComPtr<IDWriteFontCollection> collection;
  if (!factory || FAILED(factory->GetSystemFontCollection(collection.GetAddressOf())))
    return result;
  wchar_t locale[LOCALE_NAME_MAX_LENGTH]{};
  GetUserDefaultLocaleName(locale, _countof(locale));
  for (UINT32 i = 0; i < collection->GetFontFamilyCount(); ++i) {
    ComPtr<IDWriteFontFamily> family;
    ComPtr<IDWriteLocalizedStrings> names;
    if (FAILED(collection->GetFontFamily(i, family.GetAddressOf())) ||
        FAILED(family->GetFamilyNames(names.GetAddressOf()))) continue;
    UINT32 index = 0, length = 0;
    BOOL found = FALSE;
    if (FAILED(names->FindLocaleName(locale, &index, &found)) || !found) index = 0;
    if (FAILED(names->GetStringLength(index, &length))) continue;
    std::wstring name(length + 1, L'\0');
    if (SUCCEEDED(names->GetString(index, name.data(), length + 1))) {
      name.resize(length);
      if (!name.empty()) result.push_back(std::move(name));
    }
  }
  std::sort(result.begin(), result.end());
  result.erase(std::unique(result.begin(), result.end()), result.end());
  return result;
}
inline bool Range(const std::wstring& s, UINT32 fallback, UINT32& value) {
  if (s.empty()) { value = fallback; return true; }
  if (s.size() > 6) return false;
  value = 0;
  for (wchar_t c : s) {
    if (c >= L'0' && c <= L'9') value = value * 16 + c - L'0';
    else if (c >= L'a' && c <= L'f') value = value * 16 + c - L'a' + 10;
    else if (c >= L'A' && c <= L'F') value = value * 16 + c - L'A' + 10;
    else return false;
  }
  return value <= 0x10ffff;
}
struct Attributes {
  DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_NORMAL;
  DWRITE_FONT_STYLE style = DWRITE_FONT_STYLE_NORMAL;
  DWRITE_FONT_STRETCH stretch = DWRITE_FONT_STRETCH_NORMAL;
};
inline bool Attribute(std::wstring s, Attributes& a) {
  s = Trim(s);
  for (auto& c : s) c = static_cast<wchar_t>(towlower(c));
  static const std::map<std::wstring, DWRITE_FONT_WEIGHT> weights{
    {L"thin", DWRITE_FONT_WEIGHT_THIN}, {L"extra_light", DWRITE_FONT_WEIGHT_EXTRA_LIGHT},
    {L"ultra_light", DWRITE_FONT_WEIGHT_EXTRA_LIGHT}, {L"light", DWRITE_FONT_WEIGHT_LIGHT},
    {L"semi_light", DWRITE_FONT_WEIGHT_SEMI_LIGHT}, {L"regular", DWRITE_FONT_WEIGHT_NORMAL},
    {L"medium", DWRITE_FONT_WEIGHT_MEDIUM}, {L"demi_bold", DWRITE_FONT_WEIGHT_DEMI_BOLD},
    {L"semi_bold", DWRITE_FONT_WEIGHT_SEMI_BOLD}, {L"bold", DWRITE_FONT_WEIGHT_BOLD},
    {L"extra_bold", DWRITE_FONT_WEIGHT_EXTRA_BOLD}, {L"ultra_bold", DWRITE_FONT_WEIGHT_EXTRA_BOLD},
    {L"black", DWRITE_FONT_WEIGHT_BLACK}, {L"heavy", DWRITE_FONT_WEIGHT_BLACK},
    {L"extra_black", DWRITE_FONT_WEIGHT_EXTRA_BLACK}, {L"ultra_black", DWRITE_FONT_WEIGHT_EXTRA_BLACK}};
  static const std::map<std::wstring, DWRITE_FONT_STRETCH> stretches{
    {L"ultra_condensed", DWRITE_FONT_STRETCH_ULTRA_CONDENSED},
    {L"extra_condensed", DWRITE_FONT_STRETCH_EXTRA_CONDENSED},
    {L"condensed", DWRITE_FONT_STRETCH_CONDENSED}, {L"semi_condensed", DWRITE_FONT_STRETCH_SEMI_CONDENSED},
    {L"normal_stretch", DWRITE_FONT_STRETCH_NORMAL}, {L"medium_stretch", DWRITE_FONT_STRETCH_NORMAL},
    {L"semi_expanded", DWRITE_FONT_STRETCH_SEMI_EXPANDED}, {L"expanded", DWRITE_FONT_STRETCH_EXPANDED},
    {L"extra_expanded", DWRITE_FONT_STRETCH_EXTRA_EXPANDED}, {L"ultra_expanded", DWRITE_FONT_STRETCH_ULTRA_EXPANDED}};
  if (s == L"italic") { a.style = DWRITE_FONT_STYLE_ITALIC; return true; }
  if (s == L"oblique") { a.style = DWRITE_FONT_STYLE_OBLIQUE; return true; }
  if (s == L"normal") { a.style = DWRITE_FONT_STYLE_NORMAL; return true; }
  if (s == L"undefined") { a.stretch = DWRITE_FONT_STRETCH_NORMAL; return true; }
  if (auto it = weights.find(s); it != weights.end()) { a.weight = it->second; return true; }
  if (auto it = stretches.find(s); it != stretches.end()) { a.stretch = it->second; return true; }
  return false;
}
inline std::wstring SetAttribute(const std::wstring& face, bool weight,
                                  const std::wstring& replacement) {
  const auto end = face.find(L',');
  const auto parts = Split(face.substr(0, end), L':');
  std::wstring next = parts.front();
  for (size_t i = 1; i < parts.size(); ++i) {
    auto token = Trim(parts[i]);
    for (auto& c : token) c = static_cast<wchar_t>(towlower(c));
    Attributes attrs;
    const bool known = Attribute(token, attrs);
    const bool is_style = token == L"italic" || token == L"oblique" || token == L"normal";
    const bool is_stretch = token.find(L"condensed") != std::wstring::npos ||
        token.find(L"expanded") != std::wstring::npos || token.find(L"stretch") != std::wstring::npos ||
        token == L"undefined";
    if (known && (weight ? !is_style && !is_stretch : is_style)) continue;
    next += L":" + parts[i];
  }
  if (!replacement.empty()) next += L":" + replacement;
  if (end != std::wstring::npos) next += face.substr(end);
  return next;
}
struct Mapping { std::wstring family; DWRITE_UNICODE_RANGE range; };
inline bool Parse(const std::wstring& face, Attributes& attrs, std::vector<Mapping>& mappings) {
  if (face.empty() || face.size() > 1024) return false;
  for (auto c : face) if (c < 32 || c == 127) return false;
  for (const auto& item : Split(face, L',')) {
    auto parts = Split(item, L':');
    for (auto& part : parts) part = Trim(part);
    if (parts[0].find_first_not_of(L" \t") == std::wstring::npos) return false;
    // Native font attributes apply to the primary family. Remaining tokens
    // specify Unicode fallback boundaries, including open-ended ranges.
    std::vector<std::wstring> ranges;
    for (size_t i = 1; i < parts.size(); ++i) {
      if (mappings.empty() && Attribute(parts[i], attrs)) continue;
      ranges.push_back(parts[i]);
    }
    if (ranges.size() > 2) return false;
    UINT32 first = 0, last = 0x10ffff;
    if ((!ranges.empty() && !Range(ranges[0], 0, first)) ||
        (ranges.size() == 2 && !Range(ranges[1], 0x10ffff, last)) || first > last)
      return false;
    mappings.push_back({parts[0], {first, last}});
  }
  return !mappings.empty();
}
inline bool Valid(const std::wstring& face) {
  Attributes a; std::vector<Mapping> m;
  return Parse(face, a, m);
}
inline ComPtr<IDWriteTextFormat1> Format(IDWriteFactory2* factory,
    const std::wstring& face, float size) {
  ComPtr<IDWriteTextFormat1> format;
  Attributes attrs;
  std::vector<Mapping> mappings;
  if (!Parse(face, attrs, mappings)) return format;
  ComPtr<IDWriteTextFormat> base;
  if (FAILED(factory->CreateTextFormat(L"_InvalidFontName_", nullptr, attrs.weight, attrs.style,
      attrs.stretch, size, L"", base.GetAddressOf())) || FAILED(base.As(&format))) return {};
  ComPtr<IDWriteFontFallbackBuilder> builder;
  ComPtr<IDWriteFontFallback> system, fallback;
  if (SUCCEEDED(factory->CreateFontFallbackBuilder(builder.GetAddressOf()))) {
    for (const auto& mapping : mappings) {
      const wchar_t* family = mapping.family.c_str();
      builder->AddMapping(&mapping.range, 1, &family, 1);
    }
    if (SUCCEEDED(factory->GetSystemFontFallback(system.GetAddressOf())))
      builder->AddMappings(system.Get());
    if (SUCCEEDED(builder->CreateFontFallback(fallback.GetAddressOf())))
      format->SetFontFallback(fallback.Get());
  }
  format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
  format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
  return format;
}
inline D2D1_COLOR_F Color(COLORREF c) {
  return D2D1::ColorF(GetRValue(c)/255.f, GetGValue(c)/255.f, GetBValue(c)/255.f);
}
// Draw directly into the owner-drawn settings control, not a separate window.
inline bool Draw(HDC dc, RECT rect, const weasel::UIStyle& fonts,
                 COLORREF background, COLORREF ink, COLORREF muted, float dpi) {
  auto write = Factory();
  ComPtr<ID2D1Factory> d2d;
  if (!write || FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d.GetAddressOf())))
    return false;
  ComPtr<ID2D1DCRenderTarget> target;
  const auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
      D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), dpi, dpi);
  if (FAILED(d2d->CreateDCRenderTarget(&props, target.GetAddressOf())) ||
      FAILED(target->BindDC(dc, &rect))) return false;
  ComPtr<ID2D1SolidColorBrush> brush;
  if (FAILED(target->CreateSolidColorBrush(Color(ink), brush.GetAddressOf()))) return false;
  const float width = (rect.right - rect.left) * 96.f / dpi;
  const float height = (rect.bottom - rect.top) * 96.f / dpi;
  // Retain relative sizes but shrink oversized samples to the available width.
  const auto draw = [&](const wchar_t* text, const std::wstring& face, int point,
                        float top, float bottom, COLORREF color) {
    if (point <= 0 || face.empty()) return;
    float size = point * 96.f / 72.f;
    size = (std::min)(size, (bottom-top)*0.8f);
    auto format = Format(write.Get(), face, size);
    if (!format) return;
    ComPtr<IDWriteTextLayout> layout;
    const UINT32 length = static_cast<UINT32>(wcslen(text));
    if (FAILED(write->CreateTextLayout(text, length, format.Get(), width, bottom-top,
                                      layout.GetAddressOf()))) return;
    DWRITE_TEXT_METRICS metrics{};
    if (SUCCEEDED(layout->GetMetrics(&metrics)) && metrics.width > width - 8.f) {
      size *= (width - 8.f) / metrics.width;
      format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
      format = Format(write.Get(), face, (std::max)(1.f, size));
      if (!format || FAILED(write->CreateTextLayout(text, length, format.Get(), width,
          bottom-top, layout.ReleaseAndGetAddressOf()))) return;
    }
    brush->SetColor(Color(color));
    target->DrawTextLayout(D2D1::Point2F(4.f, top), layout.Get(), brush.Get(),
                           D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
  };
  if (static_cast<unsigned>(fonts.antialias_mode) <= 3)
    target->SetTextAntialiasMode(static_cast<D2D1_TEXT_ANTIALIAS_MODE>(fonts.antialias_mode));
  target->BeginDraw();
  target->Clear(Color(background));
  draw(L"聪明的输入法懂我心意", fonts.font_face, fonts.font_point, 0, height*.58f, ink);
  draw(L"1 · 2 · 3", fonts.label_font_face, fonts.label_font_point, height*.58f, height*.79f, muted);
  draw(L"cong ming de shu ru fa", fonts.comment_font_face, fonts.comment_font_point,
       height*.79f, height, muted);
  return SUCCEEDED(target->EndDraw());
}
}  // namespace weasel::font_preview
