#include "stdafx.h"
#include "UIStyleSettingsDialog.h"
#include "UIStyleSettings.h"
#include "Configurator.h"
#include "FontSettingDialog.h"
#include <WeaselUtility.h>
#include <WeaselStyleColor.h>
#include <WanxiangAppearance.h>
#include <WanxiangThemeDocument.h>
#include <commdlg.h>

namespace {
struct NamedColor { const char* key; const wchar_t* label; };
constexpr NamedColor kColors[] = {
    {"back_color", L"窗口 · 背景"}, {"border_color", L"窗口 · 边框"},
    {"shadow_color", L"窗口 · 阴影"}, {"text_color", L"编码 · 文字"},
    {"hilited_text_color", L"编码 · 高亮文字"}, {"hilited_back_color", L"编码 · 高亮背景"},
    {"hilited_shadow_color", L"编码 · 高亮阴影"},
    {"prevpage_color", L"编码 · 上一页"}, {"nextpage_color", L"编码 · 下一页"},
    {"hilited_mark_color", L"选中 · 标记"}, {"hilited_label_color", L"选中 · 序号"},
    {"hilited_candidate_text_color", L"选中 · 文字"}, {"hilited_comment_text_color", L"选中 · 注释"},
    {"hilited_candidate_back_color", L"选中 · 背景"}, {"hilited_candidate_border_color", L"选中 · 边框"},
    {"hilited_candidate_shadow_color", L"选中 · 阴影"}, {"label_color", L"候选 · 序号"},
    {"candidate_text_color", L"候选 · 文字"}, {"comment_text_color", L"候选 · 注释"},
    {"candidate_back_color", L"候选 · 背景"}, {"candidate_border_color", L"候选 · 边框"},
    {"candidate_shadow_color", L"候选 · 阴影"}
};
std::wstring ColorLabel(const std::string& key) {
  for (auto& color : kColors) if (key == color.key) return color.label;
  return u8tow(key);
}


void PaintEditorRow(HDC dc, const RECT& rect, bool selected) {
  const COLORREF native_background = GetSysColor(COLOR_WINDOW);
  const bool dark = GetRValue(native_background) + GetGValue(native_background) +
                        GetBValue(native_background) < 3 * 128;
  const bool high_contrast = weasel::ChromeHighContrast();
  const auto palette = weasel::NativeSettingsPalette(dark, high_contrast);
  HBRUSH brush = CreateSolidBrush(selected ? palette.selection : palette.surface);
  if (brush) {
    FillRect(dc, &rect, brush);
    DeleteObject(brush);
  }
  SetBkMode(dc, TRANSPARENT);
  SetTextColor(dc, selected ? palette.selected_text : palette.ink);
}

// The regular Windows multiline editor handles copy/paste and undo. Add
// select-all for older EDIT implementations, without intercepting IME input.
LRESULT CALLBACK ThemeCodeEditProc(HWND hwnd, UINT message, WPARAM wparam,
                                    LPARAM lparam, UINT_PTR id, DWORD_PTR) {
  if (message == WM_KEYDOWN && wparam == 'A' &&
      (GetKeyState(VK_CONTROL) & 0x8000) && !(GetKeyState(VK_MENU) & 0x8000)) {
    SendMessageW(hwnd, EM_SETSEL, 0, -1);
    return 0;
  }
  if (message == WM_NCDESTROY) RemoveWindowSubclass(hwnd, ThemeCodeEditProc, id);
  return DefSubclassProc(hwnd, message, wparam, lparam);
}

std::wstring EditLineEndings(const std::wstring& text) {
  std::wstring result;
  result.reserve(text.size() + text.size() / 30);
  for (size_t i = 0; i < text.size(); ++i) {
    if (text[i] == L'\n' && (i == 0 || text[i - 1] != L'\r')) result += L'\r';
    result += text[i];
  }
  return result;
}

void DrawColorSwatch(HDC hdc, const RECT& rc, int color) {
  const int alpha = (color >> 24) & 0xFF;
  const int red = color & 0xFF;
  const int green = (color >> 8) & 0xFF;
  const int blue = (color >> 16) & 0xFF;

  const int dpi = GetDeviceCaps(hdc, LOGPIXELSY);
  const int cell = MulDiv(4, dpi, 96);
  if (cell <= 0)
    return;

  auto blend = [alpha, red, green, blue](COLORREF base) -> COLORREF {
    const int br = GetRValue(base);
    const int bg = GetGValue(base);
    const int bb = GetBValue(base);
    const int out_r = (red * alpha + br * (255 - alpha)) / 255;
    const int out_g = (green * alpha + bg * (255 - alpha)) / 255;
    const int out_b = (blue * alpha + bb * (255 - alpha)) / 255;
    return RGB(out_r, out_g, out_b);
  };

  const COLORREF light = RGB(255, 255, 255);
  const COLORREF dark = RGB(198, 198, 198);

  int row = 0;
  for (LONG y = rc.top; y < rc.bottom; y += cell) {
    int col = 0;
    for (LONG x = rc.left; x < rc.right; x += cell) {
      const COLORREF base = ((row + col) % 2 == 0) ? light : dark;
      RECT cell_rc = {x, y, (x + cell < rc.right) ? x + cell : rc.right,
                      (y + cell < rc.bottom) ? y + cell : rc.bottom};
      HBRUSH brush = CreateSolidBrush(blend(base));
      FillRect(hdc, &cell_rc, brush);
      DeleteObject(brush);
      ++col;
    }
    ++row;
  }

  HGDIOBJ old_pen = SelectObject(hdc, GetStockObject(BLACK_PEN));
  HGDIOBJ old_brush = SelectObject(hdc, GetStockObject(NULL_BRUSH));
  Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
  SelectObject(hdc, old_pen);
  SelectObject(hdc, old_brush);
}

}  // namespace

LRESULT UIStyleSettingsDialog::OnMeasureItem(UINT,
                                             WPARAM,
                                             LPARAM lParam,
                                             BOOL& bHandled) {
  MEASUREITEMSTRUCT* mis = reinterpret_cast<MEASUREITEMSTRUCT*>(lParam);
  if (!mis || (mis->CtlID != IDC_COLOR_LIST && mis->CtlID != IDC_STYLE_LIST))
    return 0;
  HDC hdc = ::GetDC(m_hWnd);
  const int dpi = ::GetDeviceCaps(hdc, LOGPIXELSY);
  ::ReleaseDC(m_hWnd, hdc);
  mis->itemHeight = MulDiv(20, dpi, 96);
  bHandled = TRUE;
  return TRUE;
}

LRESULT UIStyleSettingsDialog::OnDrawItem(UINT,
                                          WPARAM,
                                          LPARAM lParam,
                                          BOOL& bHandled) {
  DRAWITEMSTRUCT* dis = reinterpret_cast<DRAWITEMSTRUCT*>(lParam);
  if (!dis)
    return 0;

  if (dis->CtlID == IDC_STYLE_LIST) {
    const auto& keys = weasel::GetStyleKeys();
    if (dis->itemID == (UINT)-1 ||
        dis->itemID >= static_cast<UINT>(keys.size()))
      return 0;

    HDC hdc = dis->hDC;
    const RECT& rc = dis->rcItem;
    const bool selected = (dis->itemState & ODS_SELECTED) != 0;
    PaintEditorRow(hdc, rc, selected);

    const weasel::StyleKeyInfo& info = keys[dis->itemID];
    const auto value = current_style_values_.find(info.key);
    const auto current = value == current_style_values_.end() ? std::string() : value->second;
    const auto baseline = original_style_values_.find(info.key);
    const bool modified = (baseline != original_style_values_.end() &&
                           baseline->second != current);

    std::wstring label = u8tow(weasel::Localize(info.label));
    std::wstring detail = u8tow(std::string(info.key) + ": " + current);
    if (modified)
      detail += L" +";

    const int dpi = GetDeviceCaps(hdc, LOGPIXELSY);
    const int pad = MulDiv(6, dpi, 96);
    const int split = rc.left + MulDiv(120, dpi, 96);

    RECT label_rc = rc;
    label_rc.left += pad;
    label_rc.right = split;
    if (label_rc.right > label_rc.left)
      DrawText(hdc, label.c_str(), static_cast<int>(label.size()), &label_rc,
               DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    RECT detail_rc = rc;
    detail_rc.left = split;
    detail_rc.right -= pad;
    if (detail_rc.right > detail_rc.left)
      DrawText(hdc, detail.c_str(), static_cast<int>(detail.size()), &detail_rc,
               DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX |
                   DT_END_ELLIPSIS);


    bHandled = TRUE;
    return TRUE;
  }

  if (dis->CtlID != IDC_COLOR_LIST)
    return 0;
  if (dis->itemID == (UINT)-1 ||
      dis->itemID >= static_cast<UINT>(color_settings_.size()))
    return 0;

  HDC hdc = dis->hDC;
  const RECT& rc = dis->rcItem;
  const bool selected = (dis->itemState & ODS_SELECTED) != 0;

  PaintEditorRow(hdc, rc, selected);

  const ColorSettingInfo& item = color_settings_[dis->itemID];
  std::wstring text = ColorLabel(item.key);
  if (!item.defined)
    text += L" *";

  const int dpi = GetDeviceCaps(hdc, LOGPIXELSY);
  const int swatch = MulDiv(16, dpi, 96);
  const int pad = MulDiv(4, dpi, 96);

  RECT text_rc = rc;
  text_rc.left += pad;
  text_rc.right -= swatch + pad * 2;
  if (text_rc.right > text_rc.left)
    DrawText(hdc, text.c_str(), static_cast<int>(text.size()), &text_rc,
             DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

  RECT swatch_rc = {rc.right - swatch - pad,
                    rc.top + (rc.bottom - rc.top - swatch) / 2, rc.right - pad,
                    rc.top + (rc.bottom - rc.top + swatch) / 2};
  int color = 0;
  if (preview_ui_) {
    if (const int* resolved =
            weasel::GetStyleColorField(preview_ui_->style(), item.key))
      color = *resolved;
  }
  DrawColorSwatch(hdc, swatch_rc, color);



  bHandled = TRUE;
  return TRUE;
}

UIStyleSettingsDialog::UIStyleSettingsDialog(UIStyleSettings* settings,
    const std::string& source, bool create)
    : settings_(settings), source_(source), create_(create) {}

UIStyleSettingsDialog::~UIStyleSettingsDialog() {
  if (preview_ui_)
    preview_ui_->Destroy(true);
}

std::string UIStyleSettingsDialog::FreshId() const {
  for (unsigned int i = 1;; ++i) {
    auto id = "wanxiang_custom_" + std::to_string(i);
    if (std::none_of(preset_.begin(), preset_.end(), [&](const ColorSchemeInfo& item) {
          return item.color_scheme_id == id;
        })) return id;
  }
}

void UIStyleSettingsDialog::Populate() {
  settings_->GetPresetColorSchemes(&preset_);
  auto found = std::find_if(preset_.begin(), preset_.end(), [&](const ColorSchemeInfo& item) {
    return item.color_scheme_id == source_;
  });
  if (found != preset_.end()) source_custom_ = found->custom;
  settings_->SelectColorScheme(source_);
  settings_->InitFontSettings();
  SetWindowText(create_ ? L"新建主题" : L"编辑主题");
  SetDlgItemText(IDC_THEME_ID, u8tow(create_ ? FreshId() : source_).c_str());
  SetDlgItemText(IDC_THEME_NAME, create_ ? L"新主题" :
      found == preset_.end() ? u8tow(source_).c_str() : u8tow(found->name).c_str());
  SetDlgItemText(IDC_THEME_AUTHOR, found == preset_.end() || create_ ? L"" : u8tow(found->author).c_str());
  ::EnableWindow(GetDlgItem(IDC_THEME_SAVE_AS), !create_);
  format_.AddString(L"BGR / ABGR");
  format_.AddString(L"RGB / ARGB");
  format_.SetCurSel(0);
  for (int i = 1; i <= 10; ++i) count_.AddString(std::to_wstring(i).c_str());
  count_.SetCurSel(4);
  PopulateColorSettings();
  PopulateStyleKeys();
  UpdatePreview();
}

LRESULT UIStyleSettingsDialog::OnInitDialog(UINT, WPARAM, LPARAM, BOOL&) {
  code_edit_.Attach(GetDlgItem(IDC_THEME_CODE_TEXT));
  code_edit_.LimitText(256 * 1024);
  SetWindowSubclass(code_edit_, ThemeCodeEditProc, 1, 0);
  code_edit_.ShowWindow(SW_HIDE);
  ::ShowWindow(GetDlgItem(IDC_THEME_CODE_LABEL), SW_HIDE);
  format_.Attach(GetDlgItem(IDC_THEME_FORMAT));
  count_.Attach(GetDlgItem(IDC_THEME_COUNT));
  color_list_.Attach(GetDlgItem(IDC_COLOR_LIST));
  color_value_.Attach(GetDlgItem(IDC_COLOR_VALUE));
  set_color_.Attach(GetDlgItem(IDC_SET_COLOR));
  style_list_.Attach(GetDlgItem(IDC_STYLE_LIST));
  style_value_combo_.Attach(GetDlgItem(IDC_STYLE_VALUE_COMBO));
  style_value_edit_.Attach(GetDlgItem(IDC_STYLE_VALUE_EDIT));
  set_style_.Attach(GetDlgItem(IDC_SET_STYLE));
  preview_context_.preedit = weasel::Text(L"wan xiang pin yin\u2038");
  weasel::TextAttribute preedit_attribute(0, 18, weasel::HIGHLIGHTED);
  preedit_attribute.range.cursor = 18;
  preview_context_.preedit.attributes.push_back(preedit_attribute);
  preview_context_.cinfo.currentPage = 0;
  preview_context_.cinfo.totalPages = 2;
  preview_context_.cinfo.is_last_page = false;
  preview_context_.cinfo.highlighted = 0;
  SetCandidateCount(5);
  preview_status_.composing = true;
  preview_status_.schema_name = L"万象拼音";
  preview_status_.schema_id = L"wanxiang";
  preview_ui_ = std::make_unique<weasel::UI>();
  weasel::UIStyle initial_style;
  if (settings_->LoadPreviewStyle(&initial_style)) {
    initial_style.client_caps |= weasel::INLINE_PREEDIT_CAPABLE;
    preview_ui_->style() = initial_style;
  }
  if (!preview_ui_->Create(m_hWnd, true))
    preview_ui_.reset();

  Populate();
  SetPreviewMode(true);

  InitCtrlRects();
  CenterWindow();
  BringWindowToTop();
  return TRUE;
}

LRESULT UIStyleSettingsDialog::OnWindowPosChanged(UINT,
                                                  WPARAM wParam,
                                                  LPARAM lParam,
                                                  BOOL&) {
  LRESULT result = ::DefWindowProc(m_hWnd, WM_WINDOWPOSCHANGED, wParam, lParam);
  if (preview_mode_ && preview_ui_)
    preview_ui_->RepositionPreview();
  return result;
}

LRESULT UIStyleSettingsDialog::OnClose(UINT, WPARAM, LPARAM, BOOL&) {
  EndDialog(IDCANCEL);
  return 0;
}

std::string UIStyleSettingsDialog::ReadText(int control) const {
  CString value;
  CEdit(GetDlgItem(control)).GetWindowText(value);
  return wtou8(std::wstring(value.GetString()));
}

bool UIStyleSettingsDialog::CommitVisualEdits() {
  if (!CommitColor()) return false;
  const auto* style_key = SelectedStyleKey();
  if (style_key && (style_key->type == weasel::StyleValueType::Int ||
                    style_key->type == weasel::StyleValueType::Str)) {
    if (!ApplyStyleValue(*style_key, ReadText(IDC_STYLE_VALUE_EDIT))) {
      MessageBox(L"当前布局参数无效。", L"主题", MB_ICONWARNING);
      return false;
    }
  }
  return true;
}

void UIStyleSettingsDialog::SetPreviewMode(bool preview) {
  preview_mode_ = preview;
  const int visual[] = {
      IDC_THEME_COLOR_LABEL, IDC_THEME_FORMAT_LABEL, IDC_THEME_STYLE_LABEL,
      IDC_THEME_COUNT_LABEL, IDC_THEME_FORMAT, IDC_THEME_COUNT, IDC_COLOR_LIST,
      IDC_COLOR_VALUE, IDC_SET_COLOR, IDC_THEME_PICK_COLOR, IDC_STYLE_LIST,
      IDC_STYLE_VALUE_COMBO, IDC_STYLE_VALUE_EDIT, IDC_SET_STYLE
  };
  for (int id : visual) ::ShowWindow(GetDlgItem(id), preview ? SW_SHOW : SW_HIDE);
  ::ShowWindow(GetDlgItem(IDC_THEME_CODE_LABEL), preview ? SW_HIDE : SW_SHOW);
  code_edit_.ShowWindow(preview ? SW_HIDE : SW_SHOW);
  for (int id : {IDC_THEME_ID, IDC_THEME_NAME, IDC_THEME_AUTHOR})
    ::EnableWindow(GetDlgItem(id), preview);
  // The checkbox remains accessible in both modes. Keep the font button
  // in the same position, but disable it while the text is authoritative.
  ::EnableWindow(GetDlgItem(IDC_SELECT_FONT), preview);
  CheckDlgButton(IDC_THEME_PREVIEW, preview ? BST_CHECKED : BST_UNCHECKED);
  if (preview) {
    UpdateStyleValue();
    UpdateColorValue();
    UpdatePreview();
    color_list_.Invalidate(FALSE);
    RefreshStyleList();
  } else if (preview_ui_) {
    preview_ui_->Hide();
  }
}

bool UIStyleSettingsDialog::ShowCode() {
  if (!CommitVisualEdits()) return false;
  const auto id = ReadText(IDC_THEME_ID);
  const auto name = ReadText(IDC_THEME_NAME);
  if (!weasel::theme::ValidId(id) || name.empty()) {
    MessageBox(L"请先填写有效的主题 ID 和名称。", L"主题", MB_ICONWARNING);
    return false;
  }
  const auto code = settings_->ThemeCode(id, name, ReadText(IDC_THEME_AUTHOR),
                                         create_ || source_custom_ || id != source_);
  if (code.empty()) {
    MessageBox(L"生成主题代码失败。", L"主题", MB_ICONWARNING);
    return false;
  }
  const auto text = EditLineEndings(u8tow(code));
  code_edit_.SetWindowText(text.c_str());
  // Read the actual edit-control value so CRLF normalization doesn't cause an
  // unchanged round-trip to be mistaken for a newly pasted theme.
  CString current;
  code_edit_.GetWindowText(current);
  code_snapshot_ = current.GetString();
  SetPreviewMode(false);
  code_edit_.SetFocus();
  code_edit_.SetSel(0, -1);
  return true;
}

bool UIStyleSettingsDialog::LoadCodeDraft() {
  CString value;
  code_edit_.GetWindowText(value);
  const std::wstring code(value.GetString());
  if (code == code_snapshot_) return true;
  ColorSchemeInfo imported;
  std::string error;
  if (!settings_->ImportTheme(wtou8(code), rgb_, &imported, &error)) {
    const auto message = L"无法载入主题代码，原有编辑内容没有修改。请检查单套主题的 YAML。\n\n" + u8tow(error);
    MessageBox(message.c_str(), L"主题代码", MB_ICONWARNING);
    code_edit_.SetFocus();
    return false;
  }
  // Keep edits attached to their original card. A new theme can use the
  // pasted ID only if that ID isn't already present.
  if (create_) {
    auto id = imported.color_scheme_id;
    if (id.empty() || std::any_of(preset_.begin(), preset_.end(), [&](const ColorSchemeInfo& theme) {
          return theme.color_scheme_id == id;
        })) id = FreshId();
    SetDlgItemText(IDC_THEME_ID, u8tow(id).c_str());
  } else {
    SetDlgItemText(IDC_THEME_ID, u8tow(source_).c_str());
  }
  if (!imported.name.empty())
    SetDlgItemText(IDC_THEME_NAME, u8tow(imported.name).c_str());
  else if (!imported.color_scheme_id.empty())
    SetDlgItemText(IDC_THEME_NAME, u8tow(imported.color_scheme_id).c_str());
  SetDlgItemText(IDC_THEME_AUTHOR, u8tow(imported.author).c_str());
  PopulateColorSettings();
  PopulateStyleKeys();
  code_snapshot_ = code;
  // PopulateStyleKeys may show its input controls; keep the text view exclusive.
  SetPreviewMode(preview_mode_);
  SetWindowText(L"编辑主题（已载入，未保存）");
  return true;
}

LRESULT UIStyleSettingsDialog::OnTogglePreview(WORD, WORD, HWND, BOOL&) {
  if (preview_mode_) {
    ShowCode();
  } else if (LoadCodeDraft()) {
    SetPreviewMode(true);
    ::SetFocus(GetDlgItem(IDC_THEME_PREVIEW));
  }
  // BS_AUTOCHECKBOX changes the checkmark before sending BN_CLICKED.
  // A failed validation must restore the actual current mode.
  CheckDlgButton(IDC_THEME_PREVIEW, preview_mode_ ? BST_CHECKED : BST_UNCHECKED);
  return 0;
}

bool UIStyleSettingsDialog::Finish(bool save_as) {
  // Saving works directly in either mode, including unparsed text edits.
  if (preview_mode_ ? !CommitVisualEdits() : !LoadCodeDraft()) return false;
  auto id = ReadText(IDC_THEME_ID);
  auto name = ReadText(IDC_THEME_NAME);
  auto author = ReadText(IDC_THEME_AUTHOR);
  const bool is_new = create_ || save_as;
  if (save_as && id == source_) {
    id = FreshId();
    name += wtou8(L"（副本）");
  }
  if (!is_new && id != source_) {
    MessageBox(L"修改主题 ID 请使用另存为。", L"主题", MB_ICONWARNING);
    return false;
  }
  if (!weasel::theme::ValidId(id) || name.empty()) {
    MessageBox(L"请填写名称，ID 只能使用英文字母、数字、下划线和连字符（最多 64 个）。",
               L"主题", MB_ICONWARNING);
    return false;
  }
  if (is_new && std::any_of(preset_.begin(), preset_.end(), [&](const ColorSchemeInfo& item) {
        return item.color_scheme_id == id;
      })) {
    MessageBox(L"这个主题 ID 已存在，请换一个。", L"主题", MB_ICONWARNING);
    return false;
  }
  auto code = settings_->ThemeCode(id, name, author, is_new || source_custom_);
  if (code.empty()) {
    MessageBox(L"生成主题配置失败。", L"主题", MB_ICONWARNING);
    return false;
  }
  saved_id = std::move(id);
  saved_code = std::move(code);
  created = is_new;
  EndDialog(IDOK);
  return true;
}

LRESULT UIStyleSettingsDialog::OnOK(WORD, WORD, HWND, BOOL&) {
  Finish(false); return 0;
}
LRESULT UIStyleSettingsDialog::OnCancel(WORD, WORD, HWND, BOOL&) {
  EndDialog(IDCANCEL); return 0;
}
LRESULT UIStyleSettingsDialog::OnSaveAs(WORD, WORD, HWND, BOOL&) {
  Finish(true); return 0;
}


LRESULT UIStyleSettingsDialog::OnSelectFont(WORD, WORD, HWND, BOOL&) {
  FontSettingDialog dialog(settings_, m_hWnd);
  if (dialog.ShowDialog() == IDOK) {
    settings_->SetFontFace("style/font_face", wtou8(dialog.m_font_face));
    settings_->SetFontFace("style/label_font_face",
                           wtou8(dialog.m_label_font_face));
    settings_->SetFontFace("style/comment_font_face",
                           wtou8(dialog.m_comment_font_face));
    settings_->SetFontPoint("style/font_point", dialog.m_font_point);
    settings_->SetFontPoint("style/label_font_point",
                            dialog.m_label_font_point);
    settings_->SetFontPoint("style/comment_font_point",
                            dialog.m_comment_font_point);
    UpdatePreview();
  }
  return 0;
}

LRESULT UIStyleSettingsDialog::OnColorSettingSelChange(WORD, WORD, HWND, BOOL&) {
  UpdateColorValue();
  return 0;
}

bool UIStyleSettingsDialog::CommitColor() {
  int index = color_list_.GetCurSel();
  if (index < 0 || index >= (int)color_settings_.size()) return true;
  CString value;
  color_value_.GetWindowText(value);
  unsigned int parsed;
  if (!weasel::ParseColorValue(wtou8(std::wstring(value.GetString())),
      rgb_ ? weasel::COLOR_ARGB : weasel::COLOR_ABGR, &parsed)) {
    MessageBox(L"请输入有效的十六进制颜色值，例如 0xFF336699。", L"颜色", MB_ICONWARNING);
    return false;
  }
  auto& item = color_settings_[index];
  auto hex = weasel::theme::ColorHex(parsed);
  if (item.value != hex && !settings_->SetColorSetting(source_, item.key, hex)) return false;
  item.value = hex;
  return true;
}

LRESULT UIStyleSettingsDialog::OnSetColor(WORD, WORD, HWND, BOOL&) {
  if (CommitColor()) { UpdateColorValue(); UpdatePreview(); color_list_.Invalidate(FALSE); }
  return 0;
}

LRESULT UIStyleSettingsDialog::OnPickColor(WORD, WORD, HWND, BOOL&) {
  int index = color_list_.GetCurSel();
  if (index < 0 || index >= (int)color_settings_.size() || !CommitColor()) return 0;
  auto& item = color_settings_[index];
  unsigned int old = 0;
  weasel::ParseColorValue(item.value, weasel::COLOR_ABGR, &old);
  COLORREF colors[16] = {};
  CHOOSECOLORW choose = {sizeof(choose)};
  choose.hwndOwner = m_hWnd;
  choose.rgbResult = old & 0xffffff;
  choose.lpCustColors = colors;
  choose.Flags = CC_RGBINIT | CC_FULLOPEN;
  if (ChooseColorW(&choose)) {
    auto value = weasel::theme::ColorHex((old & 0xff000000) | choose.rgbResult);
    if (settings_->SetColorSetting(source_, item.key, value)) {
      item.value = value;
      UpdateColorValue(); UpdatePreview(); color_list_.Invalidate(FALSE);
    }
  }
  return 0;
}

LRESULT UIStyleSettingsDialog::OnFormatChange(WORD, WORD, HWND, BOOL&) {
  if (!CommitColor()) { format_.SetCurSel(rgb_ ? 1 : 0); return 0; }
  rgb_ = format_.GetCurSel() == 1;
  UpdateColorValue(); UpdatePreview(); color_list_.Invalidate(FALSE);
  return 0;
}

void UIStyleSettingsDialog::SetCandidateCount(int count) {
  static const wchar_t* words[] = {L"万象拼音", L"万象", L"拼音", L"万向", L"玩笑",
      L"万相", L"万象更新", L"万众", L"万物", L"万事"};
  auto& c = preview_context_.cinfo;
  c.labels.clear(); c.candies.clear(); c.comments.clear();
  for (int i = 0; i < count && i < 10; ++i) {
    c.labels.emplace_back(std::to_wstring((i + 1) % 10));
    c.candies.emplace_back(words[i]);
    c.comments.emplace_back(i == 0 ? L"wan xiang pin yin" : L"wan xiang");
  }
}
LRESULT UIStyleSettingsDialog::OnCountChange(WORD, WORD, HWND, BOOL&) {
  SetCandidateCount(count_.GetCurSel() + 1);
  UpdatePreview();
  return 0;
}

void UIStyleSettingsDialog::PopulateColorSettings() {
  color_list_.ResetContent();
  color_settings_.clear();
  std::vector<ColorSettingInfo> values;
  if (!settings_->GetColorSettings(source_, &values)) return;
  for (const auto& named : kColors) {
    auto found = std::find_if(values.begin(), values.end(), [&](const auto& item) {
      return item.key == named.key;
    });
    if (found == values.end()) continue;
    color_settings_.push_back(*found);
    color_list_.AddString(named.label);
  }
  if (!color_settings_.empty()) color_list_.SetCurSel(0);
  UpdateColorValue();
}

void UIStyleSettingsDialog::UpdateColorValue() {
  int index = color_list_.GetCurSel();
  if (index >= 0 && index < (int)color_settings_.size()) {
    unsigned int color = 0;
    weasel::ParseColorValue(color_settings_[index].value, weasel::COLOR_ABGR, &color);
    if (rgb_) color = weasel::ARGB2ABGR(color);
    color_value_.SetWindowText(u8tow(weasel::theme::ColorHex(color)).c_str());
    set_color_.EnableWindow(TRUE);
  } else {
    color_value_.SetWindowText(L"");
    set_color_.EnableWindow(FALSE);
  }
}

void UIStyleSettingsDialog::UpdatePreview() {
  if (!preview_mode_ || !preview_ui_)
    return;
  weasel::UIStyle style;
  if (!settings_->LoadPreviewStyle(&style))
    return;
  // The real frontend advertises inline-preedit support per session.
  style.client_caps |= weasel::INLINE_PREEDIT_CAPABLE;
  preview_ui_->style() = style;
  preview_ui_->Update(preview_context_, preview_status_);
  preview_ui_->Refresh();
  // Layout-affecting keys (layout/type, margins, spacing, min/max size, ...)
  // change the preview's content size, so re-center it above the dialog.
  preview_ui_->RepositionPreview();
  preview_ui_->Show();
}

const weasel::StyleKeyInfo* UIStyleSettingsDialog::SelectedStyleKey() const {
  const int index = style_list_.GetCurSel();
  const auto& keys = weasel::GetStyleKeys();
  if (index < 0 || index >= static_cast<int>(keys.size()))
    return nullptr;
  return &keys[index];
}

void UIStyleSettingsDialog::PopulateStyleKeys() {
  style_list_.ResetContent();
  original_style_values_.clear();
  current_style_values_.clear();
  const auto& keys = weasel::GetStyleKeys();
  for (const auto& key : keys) {
    std::string original;
    if (settings_->GetStyleValue(key, &original)) {
      original_style_values_[key.key] = original;
      current_style_values_[key.key] = original;
    }
    style_list_.AddString(u8tow(weasel::Localize(key.label)).c_str());
  }
  if (!keys.empty()) {
    style_list_.SetCurSel(0);
    UpdateStyleValue();
  }
}

void UIStyleSettingsDialog::RefreshStyleList() {
  // Owner-draw reads cached values, never resolves the engine config during paint.
  style_list_.Invalidate(FALSE);
}

bool UIStyleSettingsDialog::ApplyStyleValue(const weasel::StyleKeyInfo& info,
                                            const std::string& value) {
  const auto baseline = original_style_values_.find(info.key);
  const bool restored =
      baseline != original_style_values_.end() && baseline->second == value;
  const bool ok = restored ? settings_->UnsetStyleValue(info.key)
                           : settings_->SetStyleValue(info, value);
  if (ok) {
    current_style_values_[info.key] = value;
    RefreshStyleList();
    UpdatePreview();
  }
  return ok;
}

void UIStyleSettingsDialog::UpdateStyleValue() {
  const weasel::StyleKeyInfo* info = SelectedStyleKey();
  if (!info) {
    style_value_combo_.ShowWindow(SW_HIDE);
    style_value_edit_.ShowWindow(SW_HIDE);
    set_style_.EnableWindow(FALSE);
    return;
  }

  std::string current;
  settings_->GetStyleValue(*info, &current);

  if (info->type == weasel::StyleValueType::Int ||
      info->type == weasel::StyleValueType::Str) {
    style_value_combo_.ShowWindow(SW_HIDE);
    set_style_.ShowWindow(SW_SHOW);
    set_style_.EnableWindow(TRUE);
    style_value_edit_.ShowWindow(SW_SHOW);
    style_value_edit_.SetWindowText(u8tow(current).c_str());
    return;
  }

  // Bool / Enum / Theme use a read-only dropdown.
  style_value_edit_.ShowWindow(SW_HIDE);
  set_style_.ShowWindow(SW_HIDE);
  style_value_combo_.ShowWindow(SW_SHOW);
  style_value_combo_.ResetContent();

  int select = -1;
  if (info->type == weasel::StyleValueType::Boolean) {
    style_value_combo_.AddString(L"true");
    style_value_combo_.AddString(L"false");
    select = (current == "true") ? 0 : 1;
  } else {  // Enum
    for (size_t i = 0; i < info->choice_count; ++i) {
      style_value_combo_.AddString(
          u8tow(weasel::Localize(info->choices[i].label)).c_str());
      if (info->choices[i].value == current)
        select = static_cast<int>(i);
    }
  }
  style_value_combo_.SetCurSel(select < 0 ? 0 : select);
}

LRESULT UIStyleSettingsDialog::OnStyleListSelChange(WORD, WORD, HWND, BOOL&) {
  UpdateStyleValue();
  return 0;
}

LRESULT UIStyleSettingsDialog::OnStyleValueSelChange(WORD, WORD, HWND, BOOL&) {
  const weasel::StyleKeyInfo* info = SelectedStyleKey();
  if (!info)
    return 0;
  const int index = style_value_combo_.GetCurSel();
  if (index < 0)
    return 0;

  std::string value;
  if (info->type == weasel::StyleValueType::Boolean) {
    value = (index == 0) ? "true" : "false";
  } else {  // Enum
    if (index >= static_cast<int>(info->choice_count))
      return 0;
    value = info->choices[index].value;
  }
  ApplyStyleValue(*info, value);
  return 0;
}

LRESULT UIStyleSettingsDialog::OnSetStyle(WORD, WORD, HWND, BOOL&) {
  const weasel::StyleKeyInfo* info = SelectedStyleKey();
  if (!info || (info->type != weasel::StyleValueType::Int &&
                info->type != weasel::StyleValueType::Str))
    return 0;
  CString value;
  style_value_edit_.GetWindowText(value);
  const std::string value_u8 = wtou8(std::wstring(value.GetString()));
  if (!ApplyStyleValue(*info, value_u8)) {
    MessageBox(L"输入的值无效。", L"样式设置", MB_ICONWARNING | MB_OK);
  }
  return 0;
}
