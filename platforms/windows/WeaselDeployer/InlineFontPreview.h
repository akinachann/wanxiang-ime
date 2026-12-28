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
#include "FontOrder.h"

// Embedded preview uses DirectWrite fallback ranges, sizes and style attributes,
// rather than the settings-center chrome font. No modal or preview popup.
namespace weasel::font_preview {
using Microsoft::WRL::ComPtr;
inline constexpr wchar_t kCandidateSample[] =
    L"聪明的输入法懂我心意  Hello world  \U0001F389 \U0001F60A";
inline ComPtr<IDWriteFactory2> Factory() {
  ComPtr<IDWriteFactory2> factory;
  DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory2),
                      reinterpret_cast<IUnknown**>(factory.GetAddressOf()));
  return factory;
}
inline std::vector<std::wstring> InstalledFamilies(
    std::map<std::wstring, std::wstring>& english_names) {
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
    auto read = [&](UINT32 index) -> std::wstring {
      UINT32 length = 0;
      if (FAILED(names->GetStringLength(index, &length))) return {};
      std::wstring name(length + 1, L'\0');
      if (FAILED(names->GetString(index, name.data(), length + 1))) return {};
      name.resize(length);
      return name;
    };
    UINT32 index = 0;
    BOOL found = FALSE;
    if (FAILED(names->FindLocaleName(locale, &index, &found)) || !found) index = 0;
    auto name = read(index);
    if (name.empty() || name.find_first_of(L",:") != std::wstring::npos) continue;
    // The scheme uses English family names even on Chinese Windows.
    UINT32 en = 0;
    if (SUCCEEDED(names->FindLocaleName(L"en-us", &en, &found)) && found && en != index) {
      auto alias = read(en);
      if (!alias.empty() && alias != name) english_names[name] = std::move(alias);
    }
    result.push_back(std::move(name));
  }
  std::sort(result.begin(), result.end());
  result.erase(std::unique(result.begin(), result.end()), result.end());
  return result;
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
  draw(kCandidateSample, fonts.font_face, fonts.font_point, 0, height*.58f, ink);
  draw(L"1 · 2 · 3", fonts.label_font_face, fonts.label_font_point, height*.58f, height*.79f, muted);
  draw(L"cong ming de shu ru fa", fonts.comment_font_face, fonts.comment_font_point,
       height*.79f, height, muted);
  return SUCCEEDED(target->EndDraw());
}
}  // namespace weasel::font_preview
