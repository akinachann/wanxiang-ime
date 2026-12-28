(function () {
  "use strict";
  const WEB_EDITOR_BUILD = "2026-11-21";
  console.info("[web-editor] app.js loaded", WEB_EDITOR_BUILD);

  // ── 站点亮/暗主题（借鉴 foxy-see-me）：在首次渲染前应用，避免闪色 ──
  // html 根元素挂 site-auto/site-light/site-dark（用户选择），
  // 同时挂 site-mode-light/site-mode-dark（解析后的实际模式，auto 跟随系统），
  // 供 CSS 对"实际为亮色"的场景写一套规则而不必重复媒体查询。
  const SITE_THEME_KEY = "f5a-editor-site-theme";
  const SITE_MODE_MEDIA = window.matchMedia ? window.matchMedia("(prefers-color-scheme: light)") : null;
  function effectiveSiteMode(mode) {
    if (mode === "light" || mode === "dark") return mode;
    return SITE_MODE_MEDIA && SITE_MODE_MEDIA.matches ? "light" : "dark";
  }
  function applySiteThemeClass(mode) {
    const root = document.documentElement;
    root.classList.remove("site-auto", "site-light", "site-dark");
    root.classList.add(mode === "light" || mode === "dark" ? `site-${mode}` : "site-auto");
    const effective = effectiveSiteMode(mode);
    root.classList.toggle("site-mode-light", effective === "light");
    root.classList.toggle("site-mode-dark", effective === "dark");
    document.querySelectorAll("img.icon-svg-preview").forEach((img) => {
      img.src = svgPreviewDataUrl(decodeURIComponent(img.dataset.svgSource));
    });
  }
  if (SITE_MODE_MEDIA) {
    const onSystemModeChange = () => {
      let saved = "auto";
      try { saved = localStorage.getItem(SITE_THEME_KEY) || "auto"; } catch (_) {}
      if (saved === "auto") applySiteThemeClass("auto");
    };
    if (SITE_MODE_MEDIA.addEventListener) SITE_MODE_MEDIA.addEventListener("change", onSystemModeChange);
    else if (SITE_MODE_MEDIA.addListener) SITE_MODE_MEDIA.addListener(onSystemModeChange);
  }
  try {
    const saved = localStorage.getItem(SITE_THEME_KEY);
    applySiteThemeClass(saved === "light" || saved === "dark" || saved === "auto" ? saved : "auto");
  } catch (_) {
    applySiteThemeClass("auto");
  }

  const MAGIC = "F5AQR1";
  const MAX_CHUNK_BYTES = 1024;
  const MAX_CHUNK_BYTES_OF_APP = 1500;
  const TRANSFER_TYPE_LAYOUT = "L";
  const TRANSFER_TYPE_THEME = "T";
  const TRANSFER_TYPE_POPUP = "P";
  const TRANSFER_TYPE_ICON_THEME = "I";
  const IME_API_BASE = resolveImeApiBase();
  const LONG_IMAGE_QR_SIZE = 768;
  const LONG_IMAGE_PAGE_PADDING = 24;
  const LONG_IMAGE_TEXT_SIZE = 22;
  const LONG_IMAGE_TEXT_GAP = 12;
  const LONG_IMAGE_PREVIEW_PADDING = 10;
  const LONG_IMAGE_PREVIEW_ROW_GAP = 8;
  const LONG_IMAGE_PREVIEW_KEYBOARD_MAX_WIDTH = 576;
  const LIVE_PREVIEW_KEYBOARD_MAX_WIDTH = 576;
  const LIVE_PREVIEW_SPLIT_MAX_WIDTH = 1228;
  // 未量测到输入法屏幕参数时的名义设备（1080x2280 / 2.75 / IME 30% / Kawaii Bar 40dp）。
  // 以前这里返回 null，预览按 360dp 宽与 20/9 比例自行推算，工具栏与按键的比例都偏了。
  const NOMINAL_PREVIEW_DEVICE = Object.freeze({
    screenWidthPx: 1080,
    screenHeightPx: 2280,
    density: 2.75,
    keyboardHeightPercent: 30,
    keyboardHeightPercentLandscape: 49,
    kawaiiBarHeightPx: 110
  });
  let layoutWorkspace = null;
  let layoutJsonDraft = null;
  const LAYOUT_JSON_DRAFT_KEY = "f5a-workspace-layout-json-v2";
  const DEFAULT_SUBMODE = "default";
  const LAYER_SUBMODE_PREFIX = "__layer__:";
  const META_KEY = "__meta__";
  // 分体布局变体条目：写在子布局 map 内的 "__variant__:split" 键，
  // 值为行数组或 {__meta__, default}；回退链 Split → [Split, Docked]
  const VARIANT_SUBMODE_PREFIX = "__variant__:";
  const SPLIT_VARIANT_KEY = "split";
  const HEIGHT_KEY = "keyboard_height_percent";
  // 横屏专用键盘高度（app 端 2026-07 起支持，与纵向高度同在 __meta__，10..90）
  const HEIGHT_KEY_LANDSCAPE = "keyboard_height_percent_landscape";
  const AUX_BAR_KEY = "aux_bar";
  const AUX_BAR_POSITIONS = ["top", "bottom", "left", "right", "above_preedit"];
  const PREVIEW_KEY_BORDER_ENABLED = false;

  function resolveImeApiBase() {
    const globalBase = typeof window.__F5A_IME_API_BASE__ === "string" ? window.__F5A_IME_API_BASE__.trim() : "";
    if (globalBase) return globalBase.replace(/\/+$/, "");
    const queryBase = new URLSearchParams(window.location.search || "").get("imeApi");
    if (queryBase && /^https?:\/\//i.test(queryBase)) return queryBase.replace(/\/+$/, "");
    if (window.location.protocol === "http:" || window.location.hostname === "localhost" || window.location.hostname === "127.0.0.1") {
      return window.location.origin.replace(/\/+$/, "");
    }
    return "";
  }

  const defaultLayout = {
    default: [
      [
        { type: "AlphabetKey", main: "Q", alt: "1", weight: 0.1 },
        { type: "AlphabetKey", main: "W", alt: "2", weight: 0.1 },
        { type: "AlphabetKey", main: "E", alt: "3", weight: 0.1 },
        { type: "AlphabetKey", main: "R", alt: "4", weight: 0.1 },
        { type: "AlphabetKey", main: "T", alt: "5", weight: 0.1 },
        { type: "AlphabetKey", main: "Y", alt: "6", weight: 0.1 },
        { type: "AlphabetKey", main: "U", alt: "7", weight: 0.1 },
        { type: "AlphabetKey", main: "I", alt: "8", weight: 0.1 },
        { type: "AlphabetKey", main: "O", alt: "9", weight: 0.1 },
        { type: "AlphabetKey", main: "P", alt: "0", weight: 0.1 }
      ],
      [
        { type: "AlphabetKey", main: "A", alt: "@", weight: 0.1 },
        { type: "AlphabetKey", main: "S", alt: "*", weight: 0.1 },
        { type: "AlphabetKey", main: "D", alt: "+", weight: 0.1 },
        { type: "AlphabetKey", main: "F", alt: "-", weight: 0.1 },
        { type: "AlphabetKey", main: "G", alt: "=", weight: 0.1 },
        { type: "AlphabetKey", main: "H", alt: "/", weight: 0.1 },
        { type: "AlphabetKey", main: "J", alt: "#", weight: 0.1 },
        { type: "AlphabetKey", main: "K", alt: "(", weight: 0.1 },
        { type: "AlphabetKey", main: "L", alt: ")", weight: 0.1 }
      ],
      [
        { type: "CapsKey", weight: 0.15 },
        { type: "AlphabetKey", main: "Z", alt: "'", weight: 0.1 },
        { type: "AlphabetKey", main: "X", alt: ":", weight: 0.1 },
        { type: "AlphabetKey", main: "C", alt: "\"", weight: 0.1 },
        { type: "AlphabetKey", main: "V", alt: "?", weight: 0.1 },
        { type: "AlphabetKey", main: "B", alt: "!", weight: 0.1 },
        { type: "AlphabetKey", main: "N", alt: "~", weight: 0.1 },
        { type: "AlphabetKey", main: "M", alt: "\\", weight: 0.1 },
        { type: "BackspaceKey", weight: 0.15 }
      ],
      [
        { type: "LayoutSwitchKey", label: "?123", subLabel: "", weight: 0.15 },
        { type: "CommaKey", weight: 0.1 },
        { type: "LanguageKey", weight: 0.1 },
        { type: "SpaceKey", weight: 0.4 },
        { type: "SymbolKey", label: ".", weight: 0.1 },
        { type: "ReturnKey", weight: 0.15 }
      ]
    ]
  };

  const keyTypes = [
    "AlphabetKey", "CapsKey", "LayoutSwitchKey", "CommaKey", "LanguageKey",
    "SpaceKey", "SymbolKey", "ReturnKey", "BackspaceKey", "MacroKey",
    "NumPadKey", "MiniSpaceKey", "PlaceholderKey"
  ];

  const keyTypeLabels = Object.freeze({
    AlphabetKey: "字母键（AlphabetKey）",
    CapsKey: "大写锁定键（CapsKey）",
    LayoutSwitchKey: "布局切换键（LayoutSwitchKey）",
    CommaKey: "逗号键（CommaKey）",
    LanguageKey: "语言切换键（LanguageKey）",
    SpaceKey: "空格键（SpaceKey）",
    SymbolKey: "符号键（SymbolKey）",
    ReturnKey: "回车键（ReturnKey）",
    BackspaceKey: "退格键（BackspaceKey）",
    MacroKey: "宏按键（MacroKey）",
    NumPadKey: "数字键盘键（NumPadKey）",
    MiniSpaceKey: "迷你空格键（MiniSpaceKey）",
    PlaceholderKey: "空白占位键（PlaceholderKey）"
  });

  function keyTypeLabel(type) {
    const name = String(type || "").trim();
    return keyTypeLabels[name] || (name ? `未知按键（${name}）` : "未知按键");
  }

  // NumPadKey 符号选项（label 为按键显示，sym 为保存到 JSON 的规范 Fcitx 键名），
  // 与万象拼音应用内编辑器（KeyboardEditorUiBuilder.NUMPAD_OPTIONS）一致。
  const numpadSymOptions = [
    { label: "0", sym: "KP_0" }, { label: "1", sym: "KP_1" }, { label: "2", sym: "KP_2" },
    { label: "3", sym: "KP_3" }, { label: "4", sym: "KP_4" }, { label: "5", sym: "KP_5" },
    { label: "6", sym: "KP_6" }, { label: "7", sym: "KP_7" }, { label: "8", sym: "KP_8" },
    { label: "9", sym: "KP_9" },
    { label: "+", sym: "KP_Add" }, { label: "-", sym: "KP_Subtract" },
    { label: "*", sym: "KP_Multiply" }, { label: "/", sym: "KP_Divide" },
    { label: ",", sym: "KP_Separator" }, { label: ".", sym: "KP_Decimal" },
    { label: "=", sym: "KP_Equal" }
  ];

  // 三个符号面板的层目标名，与 app 内 PickerWindow.Key.layerTargetNames 一致。
  // 它们是合法的「切层」目标（运行时由 KeyboardWindow 路由到对应窗口），
  // 但不是布局里的层，所以不会出现在 allEntryKeys() 里，必须显式并入候选与校验白名单。
  const pickerLayerTargets = ["Symbol", "Emoji", "Kaomoji"];
  // 颜文字面板改名前叫 Emoticon，该名字已写进存量用户的 subLabel / 宏 target。
  // app 侧 Key.ofName 仍接受它，编辑器也必须继续认，否则打开旧布局时下拉会显示成
  // 未知目标（value 不在选项里就回落成「默认」），看上去像配置丢了。
  const pickerLegacyLayerTargets = ["Emoticon"];
  const pickerLayerTargetLabels = {
    Symbol: "Symbol（符号面板）",
    Emoji: "Emoji（表情面板）",
    Kaomoji: "Kaomoji（颜文字面板）",
    Emoticon: "Kaomoji（颜文字面板）"
  };

  // LayoutSwitchKey 切换目标（存于 subLabel），与 app 内 SWITCH_TARGET_OPTIONS 一致。
  const switchTargetOptions = [
    { value: "", label: "默认（?123 符号面板）" },
    { value: "Text", label: "Text（文本键盘）" },
    { value: "Number", label: "Number（数字键盘）" },
    { value: "Symbol", label: "Symbol（符号面板）" },
    { value: "Emoji", label: "Emoji（表情面板）" },
    { value: "Kaomoji", label: "Kaomoji（颜文字面板）" }
  ];

  // 数字键盘 keysym 与规范键名双向表（与 app 的 SYM_CODE_TO_NAME / SYM_NAME_TO_CODE 一致）
  const numpadSymNameByCode = {};
  for (let i = 0; i <= 9; i++) numpadSymNameByCode[0xffb0 + i] = `KP_${i}`;
  numpadSymNameByCode[0xffab] = "KP_Add";
  numpadSymNameByCode[0xffad] = "KP_Subtract";
  numpadSymNameByCode[0xffaa] = "KP_Multiply";
  numpadSymNameByCode[0xffaf] = "KP_Divide";
  numpadSymNameByCode[0xffae] = "KP_Decimal";
  numpadSymNameByCode[0xffac] = "KP_Separator";
  numpadSymNameByCode[0xffbd] = "KP_Equal";
  numpadSymNameByCode[0xff8d] = "KP_Enter";
  const numpadSymCanonicalByName = Object.fromEntries(
    Object.entries(numpadSymNameByCode).map(([code, name]) => [name.toLowerCase(), name])
  );
  const numpadSymLabelByName = Object.fromEntries(
    numpadSymOptions.map((o) => [o.sym, o.label])
  );
  const numpadSymNameByLabel = Object.fromEntries(
    numpadSymOptions.map((o) => [o.label, o.sym])
  );

  /**
   * 将 sym 字段解析为规范键名（如 "KP_2"）。兼容：规范名、大小写不敏感名、
   * 十进制/十六进制 keysym、符号标签（"2"、"+"、","）。解析失败返回 null。
   */
  function resolveNumpadSymName(input) {
    if (input == null) return null;
    const s = String(input).trim();
    if (!s) return null;
    const canonical = numpadSymCanonicalByName[s.toLowerCase()];
    if (canonical) return canonical;
    if (numpadSymNameByLabel[s] != null) return numpadSymNameByLabel[s];
    if (/^\d+$/.test(s)) {
      const name = numpadSymNameByCode[Number.parseInt(s, 10)];
      if (name) return name;
    }
    if (/^0x[0-9a-f]+$/i.test(s)) {
      const name = numpadSymNameByCode[Number.parseInt(s.slice(2), 16)];
      if (name) return name;
    }
    if (/^#[0-9a-f]+$/i.test(s)) {
      const name = numpadSymNameByCode[Number.parseInt(s.slice(1), 16)];
      if (name) return name;
    }
    return null;
  }

  const keyColorFields = [
    { customKey: "textColor", monetKey: "textColorMonet", label: "文字颜色" },
    { customKey: "altTextColor", monetKey: "altTextColorMonet", label: "副文字颜色", supportedTypes: new Set(["AlphabetKey", "MacroKey"]) },
    { customKey: "backgroundColor", monetKey: "backgroundColorMonet", label: "背景颜色" },
    { customKey: "shadowColor", monetKey: "shadowColorMonet", label: "阴影颜色" }
  ];
  const themeColorTokens = [
    "backgroundColor", "barColor", "keyboardColor", "keyBackgroundColor", "keyTextColor",
    "candidateTextColor", "candidateLabelColor", "candidateCommentColor", "altKeyBackgroundColor",
    "altKeyTextColor", "accentKeyBackgroundColor", "accentKeyTextColor", "keyPressHighlightColor",
    "keyShadowColor", "popupBackgroundColor", "popupTextColor", "spaceBarColor", "dividerColor",
    "clipboardEntryColor", "genericActiveBackgroundColor", "genericActiveForegroundColor"
  ];
  const themeOptionalColorLabels = {
    keyAltTextColor: "普通键副文字", keyIconColor: "普通键图标",
    altKeyIconColor: "功能键图标", accentKeyIconColor: "强调键图标",
    spaceKeyTextColor: "空格键文字", spaceKeyIconColor: "空格键图标",
    backspaceKeyTextColor: "退格键文字", backspaceKeyIconColor: "退格键图标"
  };
  const themeBooleanFields = {
    candidateBarUsesNinePatch: ["候选栏使用点九", true],
    floatingCandidatesUseNinePatch: ["悬浮候选使用点九", true],
    standaloneBarBackground: ["工具栏独立背景", false],
    barUsesSurfaceImage: ["工具栏使用表面贴图", true]
  };
  const themeBindingFields = {
    boundKeyboardLayout: "绑定键盘布局", boundSoundSet: "绑定音效集",
    boundIconTheme: "绑定图标主题", boundFontSet: "绑定字体集"
  };
  const themeColorLabels = {
    backgroundColor: "页面底色",
    barColor: "工具栏颜色",
    keyboardColor: "键盘底色",
    keyBackgroundColor: "普通按键背景",
    keyTextColor: "普通按键文字",
    candidateTextColor: "候选文字",
    candidateLabelColor: "候选标签",
    candidateCommentColor: "候选注释",
    altKeyBackgroundColor: "功能键背景",
    altKeyTextColor: "功能键文字",
    accentKeyBackgroundColor: "强调键背景",
    accentKeyTextColor: "强调键文字",
    keyPressHighlightColor: "按压高亮",
    keyShadowColor: "按键边框/阴影",
    popupBackgroundColor: "弹出背景",
    popupTextColor: "弹出文字",
    spaceBarColor: "空格键背景",
    dividerColor: "分割线",
    clipboardEntryColor: "剪贴板项背景",
    genericActiveBackgroundColor: "激活态背景",
    genericActiveForegroundColor: "激活态文字"
  };
  const builtinThemePresets = [
    {
      name: "MaterialLight",
      colors: {
        backgroundColor: "#FFECEFF1", barColor: "#FFE4E7E9", keyboardColor: "#FFECEFF1", keyBackgroundColor: "#FFFBFBFC", keyTextColor: "#FF37474F",
        candidateTextColor: "#FF37474F", candidateLabelColor: "#FF37474F", candidateCommentColor: "#FF7A858A", altKeyBackgroundColor: "#FFDFE2E4", altKeyTextColor: "#FF7A858A",
        accentKeyBackgroundColor: "#FF5CB5AB", accentKeyTextColor: "#FFFFFFFF", keyPressHighlightColor: "#1F000000", keyShadowColor: "#FFC0C3C4", popupBackgroundColor: "#FFD9DBDD",
        popupTextColor: "#FF37474F", spaceBarColor: "#FFC9CED1", dividerColor: "#1F000000", clipboardEntryColor: "#FFFBFBFC", genericActiveBackgroundColor: "#FF80CBC4", genericActiveForegroundColor: "#FF37474F"
      }
    },
    {
      name: "MaterialDark",
      colors: {
        backgroundColor: "#FF263238", barColor: "#FF21272B", keyboardColor: "#FF263238", keyBackgroundColor: "#FF404A50", keyTextColor: "#FFD9DBDC",
        candidateTextColor: "#FFD9DBDC", candidateLabelColor: "#FFD9DBDC", candidateCommentColor: "#FFADB1B3", altKeyBackgroundColor: "#FF313C42", altKeyTextColor: "#FFADB1B3",
        accentKeyBackgroundColor: "#FF6EACA8", accentKeyTextColor: "#FFFFFFFF", keyPressHighlightColor: "#33FFFFFF", keyShadowColor: "#FF1F292E", popupBackgroundColor: "#FF3C474C",
        popupTextColor: "#FFFFFFFF", spaceBarColor: "#FF3B464C", dividerColor: "#1FFFFFFF", clipboardEntryColor: "#FF404A50", genericActiveBackgroundColor: "#FF4DB6AC", genericActiveForegroundColor: "#FFFFFFFF"
      }
    },
    {
      name: "PixelLight",
      colors: {
        backgroundColor: "#FFEEEEEE", barColor: "#FFEEEEEE", keyboardColor: "#FFFAFAFA", keyBackgroundColor: "#FFFFFFFF", keyTextColor: "#FF212121",
        candidateTextColor: "#FF212121", candidateLabelColor: "#FF212121", candidateCommentColor: "#FF6E6E6E", altKeyBackgroundColor: "#FFE1E1E1", altKeyTextColor: "#FF6E6E6E",
        accentKeyBackgroundColor: "#FF4285F4", accentKeyTextColor: "#FFFFFFFF", keyPressHighlightColor: "#1F000000", keyShadowColor: "#FFC2C2C2", popupBackgroundColor: "#FFEEEEEE",
        popupTextColor: "#FF212121", spaceBarColor: "#FFDBDBDB", dividerColor: "#1F000000", clipboardEntryColor: "#FFFFFFFF", genericActiveBackgroundColor: "#FF5E97F6", genericActiveForegroundColor: "#FFFFFFFF"
      }
    },
    {
      name: "PixelDark",
      colors: {
        backgroundColor: "#FF2D2D2D", barColor: "#FF373737", keyboardColor: "#FF2D2D2D", keyBackgroundColor: "#FF464646", keyTextColor: "#FFFAFAFA",
        candidateTextColor: "#FFFAFAFA", candidateLabelColor: "#FFFAFAFA", candidateCommentColor: "#FFACACAC", altKeyBackgroundColor: "#FF373737", altKeyTextColor: "#FFACACAC",
        accentKeyBackgroundColor: "#FF5E97F6", accentKeyTextColor: "#FFFFFFFF", keyPressHighlightColor: "#33FFFFFF", keyShadowColor: "#FF252525", popupBackgroundColor: "#FF373737",
        popupTextColor: "#FFFAFAFA", spaceBarColor: "#FF4A4A4A", dividerColor: "#1FFFFFFF", clipboardEntryColor: "#FF464646", genericActiveBackgroundColor: "#FF5E97F6", genericActiveForegroundColor: "#FFFAFAFA"
      }
    },
    {
      name: "NordLight",
      colors: {
        backgroundColor: "#FFD8DEE9", barColor: "#FFE5E9F0", keyboardColor: "#FFECEFF4", keyBackgroundColor: "#FFECEFF4", keyTextColor: "#FF2E3440",
        candidateTextColor: "#FF2E3440", candidateLabelColor: "#FF2E3440", candidateCommentColor: "#FF4C566A", altKeyBackgroundColor: "#FFE5E9F0", altKeyTextColor: "#FF434C5E",
        accentKeyBackgroundColor: "#FF5E81AC", accentKeyTextColor: "#FFECEFF4", keyPressHighlightColor: "#1F000000", keyShadowColor: "#1F000000", popupBackgroundColor: "#FFE5E9F0",
        popupTextColor: "#FF2E3440", spaceBarColor: "#FFD8DEE9", dividerColor: "#1F000000", clipboardEntryColor: "#FFECEFF4", genericActiveBackgroundColor: "#FF5E81AC", genericActiveForegroundColor: "#FFECEFF4"
      }
    },
    {
      name: "NordDark",
      colors: {
        backgroundColor: "#FF2E3440", barColor: "#FF434C5E", keyboardColor: "#FF2E3440", keyBackgroundColor: "#FF4C566A", keyTextColor: "#FFECEFF4",
        candidateTextColor: "#FFECEFF4", candidateLabelColor: "#FFECEFF4", candidateCommentColor: "#FFD8DEE9", altKeyBackgroundColor: "#FF3B4252", altKeyTextColor: "#FFD8DEE9",
        accentKeyBackgroundColor: "#FF88C0D0", accentKeyTextColor: "#FF2E3440", keyPressHighlightColor: "#33FFFFFF", keyShadowColor: "#FF434C5E", popupBackgroundColor: "#FF434C5E",
        popupTextColor: "#FFECEFF4", spaceBarColor: "#FF4C566A", dividerColor: "#1FFFFFFF", clipboardEntryColor: "#FF4C566A", genericActiveBackgroundColor: "#FF88C0D0", genericActiveForegroundColor: "#FF2E3440"
      }
    },
    {
      name: "DeepBlue",
      colors: {
        backgroundColor: "#FF1565C0", barColor: "#FF0D47A1", keyboardColor: "#FF1565C0", keyBackgroundColor: "#FF3F80CB", keyTextColor: "#FFFFFFFF",
        candidateTextColor: "#FFFFFFFF", candidateLabelColor: "#FFFFFFFF", candidateCommentColor: "#FFA9C6E7", altKeyBackgroundColor: "#FF2771C4", altKeyTextColor: "#FFA9C6E7",
        accentKeyBackgroundColor: "#FF2196F3", accentKeyTextColor: "#FFFFFFFF", keyPressHighlightColor: "#33FFFFFF", keyShadowColor: "#FF1255A1", popupBackgroundColor: "#FF0D47A1",
        popupTextColor: "#FFFFFFFF", spaceBarColor: "#FF7EAADC", dividerColor: "#1FFFFFFF", clipboardEntryColor: "#FF3F80CB", genericActiveBackgroundColor: "#FF094CEA", genericActiveForegroundColor: "#FFFFFFFF"
      }
    },
    {
      name: "Monokai",
      colors: {
        backgroundColor: "#FF272822", barColor: "#FF1F201B", keyboardColor: "#FF272822", keyBackgroundColor: "#FF33342C", keyTextColor: "#FFD6D6D6",
        candidateTextColor: "#FFD6D6D6", candidateLabelColor: "#FFD6D6D6", candidateCommentColor: "#FF797979", altKeyBackgroundColor: "#FF2D2E27", altKeyTextColor: "#FF797979",
        accentKeyBackgroundColor: "#FFB05279", accentKeyTextColor: "#FFD6D6D6", keyPressHighlightColor: "#33FFFFFF", keyShadowColor: "#FF171813", popupBackgroundColor: "#FF1F201B",
        popupTextColor: "#FFD6D6D6", spaceBarColor: "#FF373830", dividerColor: "#1FFFFFFF", clipboardEntryColor: "#FF33342C", genericActiveBackgroundColor: "#FFB05279", genericActiveForegroundColor: "#FFD6D6D6"
      }
    },
    {
      name: "AMOLEDBlack",
      colors: {
        backgroundColor: "#FF000000", barColor: "#FF373737", keyboardColor: "#FF000000", keyBackgroundColor: "#FF2E2E2E", keyTextColor: "#FFFFFFFF",
        candidateTextColor: "#FFFFFFFF", candidateLabelColor: "#FFFFFFFF", candidateCommentColor: "#FFA1A1A1", altKeyBackgroundColor: "#FF141414", altKeyTextColor: "#FFA1A1A1",
        accentKeyBackgroundColor: "#FF80CBC4", accentKeyTextColor: "#FFFFFFFF", keyPressHighlightColor: "#33FFFFFF", keyShadowColor: "#FF000000", popupBackgroundColor: "#FF373737",
        popupTextColor: "#FFFFFFFF", spaceBarColor: "#FF727272", dividerColor: "#1FFFFFFF", clipboardEntryColor: "#FF2E2E2E", genericActiveBackgroundColor: "#FF26A69A", genericActiveForegroundColor: "#FFFFFFFF"
      }
    }
  ];
  const defaultThemePresetName = "PixelDark";
  const defaultThemeColors = deepClone(
    builtinThemePresets.find((preset) => preset.name === defaultThemePresetName)?.colors || builtinThemePresets[0].colors
  );

  // ---- 输入法内置资源(app/src/main/assets/bundled/)----
  // 由 tests/gen-presets.cjs 从 app assets 生成,内嵌在 js/builtin-presets.js 与
  // js/symbol-data.js,data/ 下留同源 JSON。两份逐字段一致,由
  // `node tests/gen-presets.cjs --verify` 守住。
  const APP_THEME_PRESETS = Array.isArray(globalThis.F5A_BUILTIN_PRESETS?.themes)
    ? globalThis.F5A_BUILTIN_PRESETS.themes
    : [];
  const APP_ICON_THEME_PRESETS = Array.isArray(globalThis.F5A_BUILTIN_PRESETS?.iconThemes)
    ? globalThis.F5A_BUILTIN_PRESETS.iconThemes
    : [];
  const APP_SYMBOL_DATA = globalThis.F5A_SYMBOL_DATA && typeof globalThis.F5A_SYMBOL_DATA === "object"
    ? globalThis.F5A_SYMBOL_DATA
    : {};

  const monetResourceIds = buildMonetResourceIds();
  const macroStepTypes = ["tap", "shortcut", "edit", "app", "layer", "down", "up", "text"];
  const macroStepTypeLabels = {
    tap: "点击按键",
    shortcut: "快捷键",
    edit: "编辑操作",
    app: "应用动作",
    layer: "切层动作",
    down: "按下按键",
    up: "释放按键",
    text: "输入文本"
  };
  const macroEditActions = ["copy", "cut", "paste", "selectAll", "undo", "redo"];
  const macroEditActionLabels = {
    copy: "复制",
    cut: "剪切",
    paste: "粘贴",
    selectAll: "全选",
    undo: "撤销",
    redo: "重做"
  };
  // 切层模式与 app 的 KeyAction.LayerSwitchMode 一致：to=固定切换、osl=单次层、back=返回上一层
  const macroLayerModeLabels = { to: "切换到层", osl: "单次层", back: "返回上一层" };
  // 与输入法的 ButtonAction.allActions 一致：无 settings_plugin，
  // 新增 switch_input_method（系统输入法选择器）与 rime_schema_menu（Rime 方案菜单）
  const macroAppActions = [
    "theme", "theme_toggle", "icon_theme", "virtual_keyboard", "more",
    "browse_user_data_dir", "clipboard", "cursor_move", "floating_toggle",
    "language_switch", "reload_config", "one_handed_keyboard", "input_method_options",
    "undo", "redo",
    "split_keyboard", "ai_assistant", "js_tools", "random_theme",
    "settings_global_options", "settings_input_methods", "settings_candidates_window",
    "settings_clipboard", "settings_symbol", "settings_advanced",
    "settings_developer", "settings_about", "settings_license",
    "edit_text_keyboard_layout", "text_keyboard_layout_file_select", "edit_fontset",
    "switch_input_method", "rime_schema_menu"
  ];
  const macroAppActionLabels = {
    theme: "主题",
    theme_toggle: "亮/暗主题切换",
    icon_theme: "图标主题",
    virtual_keyboard: "虚拟键盘",
    more: "高级菜单",
    browse_user_data_dir: "浏览用户数据目录",
    clipboard: "剪贴板",
    cursor_move: "文本编辑",
    floating_toggle: "浮动键盘",
    language_switch: "语言切换",
    reload_config: "重载配置",
    one_handed_keyboard: "单手键盘",
    input_method_options: "输入法设置",
    undo: "撤销",
    redo: "重做",
    split_keyboard: "分体键盘",
    ai_assistant: "AI 助手",
    js_tools: "JS 工具",
    random_theme: "随机主题",
    settings_global_options: "全局选项",
    settings_input_methods: "输入法",
    settings_candidates_window: "候选窗口",
    settings_clipboard: "剪贴板",
    settings_symbol: "表情和符号",
    settings_advanced: "高级",
    settings_developer: "开发者",
    settings_about: "关于",
    settings_license: "许可",
    edit_text_keyboard_layout: "编辑文本键盘布局",
    text_keyboard_layout_file_select: "文本键盘布局文件",
    edit_fontset: "编辑字体集",
    switch_input_method: "切换系统输入法",
    rime_schema_menu: "Rime 方案菜单"
  };
  const macroModifierKeys = new Set([
    "Ctrl_L", "Ctrl_R", "Alt_L", "Alt_R", "Shift_L", "Shift_R",
    "Meta_L", "Meta_R", "Super_L", "Super_R", "Hyper_L", "Hyper_R",
    "Mode_switch", "ISO_Level3_Shift", "ISO_Level5_Shift"
  ]);
  const macroFcitxKeys = [
    "A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M",
    "N", "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z",
    "0", "1", "2", "3", "4", "5", "6", "7", "8", "9",
    "Ctrl_L", "Ctrl_R", "Shift_L", "Shift_R", "Alt_L", "Alt_R",
    "Meta_L", "Meta_R", "Super_L", "Super_R", "Hyper_L", "Hyper_R",
    "Enter", "Tab", "Escape", "Space", "Delete", "BackSpace",
    "Home", "End", "Page_Up", "Page_Down", "Left", "Right", "Up", "Down",
    "Insert", "Menu", "Print", "Scroll_Lock", "Pause", "Caps_Lock", "Num_Lock",
    "grave", "asciitilde", "minus", "underscore", "equal", "plus",
    "bracketleft", "braceleft", "bracketright", "braceright", "backslash", "bar",
    "semicolon", "colon", "apostrophe", "quotedbl", "comma", "less", "period",
    "greater", "slash", "question", "exclam", "at", "numbersign", "dollar",
    "percent", "asciicircum", "ampersand", "asterisk", "parenleft", "parenright",
    "Bracket_L", "Bracket_R", "Multiply", "Add", "Subtract", "Divide", "Separator",
    "KP_0", "KP_1", "KP_2", "KP_3", "KP_4", "KP_5", "KP_6", "KP_7", "KP_8", "KP_9",
    "KP_Enter", "KP_Space", "KP_Tab", "KP_Equal", "KP_Multiply", "KP_Add",
    "KP_Subtract", "KP_Divide", "KP_Decimal", "KP_Separator",
    "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12",
    "F13", "F14", "F15", "F16", "F17", "F18", "F19", "F20", "F21", "F22", "F23", "F24",
    "F25", "F26", "F27", "F28", "F29", "F30", "F31", "F32", "F33", "F34", "F35",
    "AudioMute", "AudioLowerVolume", "AudioRaiseVolume",
    "AudioPlay", "AudioStop", "AudioPrev", "AudioNext", "AudioRewind",
    "AudioForward", "AudioRepeat", "HomePage", "Mail", "Search", "WWW",
    "Favorites", "Calculator", "Calendar", "Contacts", "Memo", "Todo",
    "Back", "Forward", "Refresh", "Reload", "Stop", "ZoomIn", "ZoomOut",
    "XF86Copy", "XF86Cut", "XF86Paste", "XF86Select", "XF86Undo", "XF86Redo",
    "XF86Find", "Execute", "Help", "Setup", "Options", "Info", "Time",
    "Market", "Go", "Off", "Shop"
  ];

  // Fcitx key name -> output symbol hints, mirroring the input method's
  // MacroEditorActivity SYMBOL_KEY_MAP (lookup is case-insensitive).
  const fcitxKeySymbolMap = {
    exclam: "!", at: "@", numbersign: "#", dollar: "$", percent: "%",
    asciicircum: "^", ampersand: "&", asterisk: "*", parenleft: "(", parenright: ")",
    minus: "-", underscore: "_", equal: "=", plus: "+",
    bracketleft: "[", braceleft: "{", bracketright: "]", braceright: "}",
    backslash: "\\", bar: "|", semicolon: ";", colon: ":", apostrophe: "'",
    quotedbl: "\"", grave: "`", asciitilde: "~", comma: ",", less: "<",
    period: ".", greater: ">", slash: "/", question: "?",
    multiply: "*", add: "+", subtract: "-", divide: "÷", separator: ",",
    kp_multiply: "*", kp_add: "+", kp_subtract: "-", kp_divide: "÷",
    kp_decimal: ".", kp_equal: "=", kp_separator: ","
  };
  const fcitxKeyDisplayAlias = {
    bracket_l: "bracketleft",
    bracket_r: "bracketright",
    multiply: "asterisk",
    add: "plus",
    subtract: "minus",
    tilde: "asciitilde"
  };

  function fcitxKeySymbol(code) {
    const raw = String(code || "").trim();
    if (!raw) return null;
    const lower = raw.toLowerCase();
    const normalized = fcitxKeyDisplayAlias[lower] || lower;
    return fcitxKeySymbolMap[normalized] ?? fcitxKeySymbolMap[lower] ?? null;
  }

  // ── Icon Theme ──
  // Slot catalog mirrors IconTheme.kt ALL_SLOTS; checked against the App source.
  const iconThemeKeyboardSlots = [
    "keys.capslock.none", "keys.capslock.once", "keys.capslock.lock",
    "keys.backspace",
    "keys.return.default", "keys.return.go", "keys.return.search",
    "keys.return.send", "keys.return.next", "keys.return.previous", "keys.return.done",
    "keys.language", "keys.language_ascii", "keys.space", "keys.comma", "keys.period",
    "keys.semicolon", "keys.semicolon_alt", "keys.slash", "keys.left_bracket", "keys.right_bracket",
    "keys.numpad", "keys.emoji", "keys.symbols", "keys.unicode",
    "keys.pageup", "keys.pagedown",
    "keys.cursor_up", "keys.cursor_down", "keys.cursor_left", "keys.cursor_right",
    "keys.home", "keys.end"
  ];

  const iconThemeTextEditorSlots = [
    "text_editor.select_all", "text_editor.select", "text_editor.select_locked", "text_editor.cut", "text_editor.copy",
    "text_editor.paste", "text_editor.home", "text_editor.end", "text_editor.space", "text_editor.return",
    "text_editor.backspace", "text_editor.layout"
  ];

  const iconThemeLetterSlots = "abcdefghijklmnopqrstuvwxyz".split("").map((c) => `keys.letter.${c}`);

  const iconThemeNumpadSlots = [
    "keys.numpad.0", "keys.numpad.1", "keys.numpad.2", "keys.numpad.3", "keys.numpad.4",
    "keys.numpad.5", "keys.numpad.6", "keys.numpad.7", "keys.numpad.8", "keys.numpad.9",
    "keys.numpad.add", "keys.numpad.subtract", "keys.numpad.multiply", "keys.numpad.divide",
    "keys.numpad.equal", "keys.numpad.decimal", "keys.numpad.at", "keys.numpad.percent",
    "keys.numpad.space", "keys.numpad.layout"
  ];

  const iconThemeToolbarSlots = [
    "toolbar.undo", "toolbar.redo", "toolbar.cursor_move",
    "toolbar.floating_toggle", "toolbar.floating_toggle_active", "toolbar.split_keyboard", "toolbar.split_keyboard_active", "toolbar.clipboard",
    "toolbar.ai_assistant", "toolbar.js_tools", "toolbar.js_app.youdao_translate", "toolbar.js_app.bilibili_translate",
    "toolbar.voice_input", "toolbar.voice_input_active", "toolbar.more",
    "toolbar.language_switch", "toolbar.language_switch_ascii",
    "toolbar.theme", "toolbar.theme_toggle", "toolbar.random_theme", "toolbar.icon_theme",
    "toolbar.input_method_options", "toolbar.switch_input_method", "toolbar.rime_schema_menu",
    "toolbar.reload_config", "toolbar.virtual_keyboard", "toolbar.one_handed_keyboard", "toolbar.one_handed_keyboard_active",
    "toolbar.browse_user_data", "toolbar.settings_global",
    "toolbar.settings_ime", "toolbar.edit_layout", "toolbar.edit_fontset"
  ];

  const iconThemeSystemSlots = [
    "system.toolbar_toggle", "system.hide_keyboard", "system.voice_input",
    "system.back", "system.editor_info", "system.settings",
    "system.clipboard_delete", "system.clipboard_search"
  ];

  const iconThemeKeySlots = [...iconThemeKeyboardSlots, ...iconThemeTextEditorSlots];
  const iconThemeSlotsAll = [
    ...iconThemeKeySlots, ...iconThemeLetterSlots, ...iconThemeNumpadSlots,
    ...iconThemeToolbarSlots, ...iconThemeSystemSlots
  ];

  const iconThemeSlotSections = [
    { title: "键盘功能键 (仅支持 SVG)", slots: iconThemeKeyboardSlots },
    { title: "文本编辑栏 (仅支持 SVG)", slots: iconThemeTextEditorSlots },
    { title: "字母键 (仅支持 SVG)", slots: iconThemeLetterSlots },
    { title: "数字键盘 (仅支持 SVG)", slots: iconThemeNumpadSlots },
    { title: "工具栏按钮 (支持文本/Emoji/SVG/PNG)", slots: iconThemeToolbarSlots },
    { title: "系统按钮 (支持文本/Emoji/SVG/PNG)", slots: iconThemeSystemSlots }
  ];

  const iconThemeNumpadGlyphs = {
    add: "+", subtract: "−", multiply: "×", divide: "÷", equal: "=",
    decimal: ".", at: "@", percent: "%", space: "空格", layout: "布局键"
  };

  function iconThemeSlotToDisplayName(slot) {
    const letter = /^keys\.letter\.([a-z])$/.exec(slot);
    if (letter) return `字母 ${letter[1].toUpperCase()}`;
    const numpad = /^keys\.numpad\.(.+)$/.exec(slot);
    if (numpad) return `数字 ${iconThemeNumpadGlyphs[numpad[1]] || numpad[1]}`;
    return slot
      .replace(/^(keys|text_editor|toolbar|system)\./, "")
      .replace(/\./g, " / ")
      .replace(/_/g, " ")
      .split(" ")
      .map((w) => w.charAt(0).toUpperCase() + w.slice(1))
      .join(" ");
  }

  function iconThemeSlotSupportsText(slot) {
    return slot.startsWith("toolbar.") || slot.startsWith("system.");
  }

  function isIconThemeSvgOnlySlot(slot) {
    return slot.startsWith("keys.") || slot.startsWith("text_editor.");
  }

  function normalizeIconThemeMetadata(raw = {}) {
    const scale = (camel, snake, fallback) => {
      const value = raw[camel] !== undefined ? raw[camel] : raw[snake];
      return value == null ? fallback : Number.isFinite(Number(value)) ? Number(value) : fallback;
    };
    const disabled = raw.disabledCategories ?? raw.disabled_categories;
    const known = new Set(["id", "name", "author", "version", "builtin", "sourceLabel", "thumbnailSvg", "thumbnail_svg", "icons",
      "file", "toolbarIconScale", "toolbar_icon_scale", "keyIconScale", "key_icon_scale", "spaceIconScale", "space_icon_scale",
      "disabledCategories", "disabled_categories", "iconThemeExtra", "imeIconMetadataIncomplete"]);
    const extra = { ...(raw.iconThemeExtra || {}) };
    Object.keys(raw).forEach(key => { if (!known.has(key)) extra[key] = deepClone(raw[key]); });
    return {
      toolbarIconScale: scale("toolbarIconScale", "toolbar_icon_scale", 1),
      keyIconScale: scale("keyIconScale", "key_icon_scale", 1),
      spaceIconScale: scale("spaceIconScale", "space_icon_scale", null),
      disabledCategories: Array.isArray(disabled) ? [...new Set(disabled.filter(value => typeof value === "string"))] : [],
      iconThemeExtra: extra
    };
  }

  function serializeIconThemeMetadata(theme, fileFormat = false) {
    const meta = normalizeIconThemeMetadata(theme);
    return fileFormat ? {
      ...meta.iconThemeExtra, toolbar_icon_scale: meta.toolbarIconScale, key_icon_scale: meta.keyIconScale,
      space_icon_scale: meta.spaceIconScale, disabled_categories: meta.disabledCategories
    } : {
      ...meta.iconThemeExtra, toolbarIconScale: meta.toolbarIconScale, keyIconScale: meta.keyIconScale,
      spaceIconScale: meta.spaceIconScale, disabledCategories: meta.disabledCategories
    };
  }

  function iconThemeCategoryForSlot(slot) {
    if (slot.startsWith("keys.letter.")) return "letters";
    if (slot.startsWith("toolbar.")) return "toolbar";
    if (slot.startsWith("system.")) return "system";
    return "function_keys";
  }

  function iconThemeScaleForSlot(slot, theme = currentIconThemeEntry()) {
    const meta = normalizeIconThemeMetadata(theme || {});
    const scale = slot === "keys.space" ? meta.spaceIconScale ?? meta.keyIconScale
      : slot.startsWith("keys.") || slot.startsWith("text_editor.") ? meta.keyIconScale : meta.toolbarIconScale;
    return Math.min(2, Math.max(0.25, scale));
  }

  function createDefaultIconTheme(name = "Default") {
    return {
      id: "builtin-default",
      name: name,
      author: "",
      version: 1,
      builtin: true,
      thumbnailSvg: null,
      icons: {}
    };
  }

  const state = {
    layout: deepClone(defaultLayout),
    initialLayout: deepClone(defaultLayout),
    popupEntries: {},
    popupEditorSchema: "default",
    popupEditorShifted: false,
    initialPopupEntries: {},
    initialThemeCatalogSignature: "",
    initialThemeAppSyncSignature: "",
    initialSymbolsSignature: "",
    themeCatalog: createBuiltinThemeCatalog(),
    selectedThemeId: `builtin-${defaultThemePresetName}`,
    activeTab: "tab-layout",
    themeListFilter: "",
    themeSourceFilter: "all",
    randomTheme: null,
    iconThemeListFilter: "",
    iconThemeSlotFilter: "",
    selectedBase: "default",
    selectedSubmode: DEFAULT_SUBMODE,
    // 分体布局编辑态：勾选「分体键盘布局」后，行编辑/预览/保存都作用于当前条目的
    // __variant__:split（输入法的 LayoutVariant.Split）
    editingSplit: false,
     previewSplit: false,
     previewComposing: false,
  previewShift: false,
    // 键盘顶部工具栏预览（对照输入法的 KawaiiBar）。默认显示；
    // 状态区是 toolbar_toggle 升起的独立窗口，默认关闭。
    previewKbToolbar: true,
    previewKbToolbarStatus: false,
    previewKbToolbarExtra: "",
    previewOrientation: "auto",
    previewSymbolStyle: "sidebar",
    previewSymbolQuery: "",
    suppressLayoutJsonInput: false,
    wasmReady: false,
    wasmInitPromise: null,
    qr: { chunks: [], index: 0, transferId: "", layoutSignature: "" },
    themeQr: { chunks: [], index: 0, transferId: "", themeSignature: "" },
    iconThemeQr: { chunks: [], index: 0, transferId: "" },
    qrImportRunning: false,
    themeImportRunning: false,
    popupImportRunning: false,
    iconThemeImportRunning: false,
    imeBridgeConnected: false,
    imeLayoutId: "",
    layoutUppercaseLetters: false,
    initialLayoutUppercaseLetters: false,
    themeAssetUrlByPath: new Map(),
    draftAssetIdByUrl: new Map(),
    draftAssetById: new Map(),
    themeImageMetaByUrl: new Map(),
    dragKey: null,
    dragRow: null,
    dragRowNode: null,
    dragRowPointerId: null,
    layoutJsonEditor: null,
    layoutJsonEditorLoading: false,
    themeJsonEditor: null,
    themeJsonEditorLoading: false,
    popupJsonEditor: null,
    popupJsonEditorLoading: false,
    suppressThemeJsonInput: false,
    suppressPopupJsonInput: false,
    layoutKeyJsonEditor: null,
    layoutKeyJsonEditorLoading: false,
    codeMirrorModulesPromise: null,
    lastJsonCardHeight: 0,
    lastThemeJsonCardHeight: 0,
    lastPopupJsonCardHeight: 0,
    lastIconThemeJsonCardHeight: 0,
    lastSymbolJsonCardHeight: 0,
    layoutHeightObserver: null,
    themeHeightObserver: null,
    popupHeightObserver: null,
    iconThemeHeightObserver: null,
    composeNestedContext: null,
    macroStepDrag: null,
    macroStepDragPointerId: null,
    macroStepDragNode: null,
    macroStepDragHoldTimer: null,
    macroStepDragActive: false,
    macroStepDragStartX: 0,
    macroStepDragStartY: 0,
    macroEventEditor: { eventName: "tap", steps: [] },
    popupQr: { chunks: [], index: 0, transferId: "", popupSignature: "" },
    popupCandidateDrag: null,
    popupCandidateDragMoved: false,
    popupPointerDragNode: null,
    popupPointerDragSource: null,
    layoutChipClickSuppressedUntil: 0,
    layoutChipNativeClickSuppressedUntil: 0,
    layoutKeyDialogTouchOpenUntil: 0,
    layoutKeyDialogConsumeNextClick: false,
    keyPointerDragPointerId: null,
    keyPointerDragHoldTimer: null,
    keyPointerDragActive: false,
    keyPointerDragStartX: 0,
    keyPointerDragStartY: 0,
    keyPointerDragNode: null,
    keyPointerDragSource: null,
    popupChipClickSuppressedUntil: 0,
    popupChipNativeClickSuppressedUntil: 0,
    popupPointerDragPointerId: null,
    popupPointerDragHoldTimer: null,
    popupPointerDragActive: false,
    popupPointerDragStartX: 0,
    popupPointerDragStartY: 0,
    popupConsumeNextNativeClick: false,
    themeAppSync: {
      borderEnabled: true,
      borderOutline: false,
      gboardStyle: false,
      // 与 ThemePrefs 竖屏默认一致：水平边距 2dp、垂直边距 3dp、圆角 12dp。
      keyHGap: 2,
      keyVGap: 3,
      keyRadius: 12,
      punctPos: 'bottom',
      moveMainTextForAltLabel: true,
      altLabelOnSide: false,
      altLabelSide: "right",
      showKeyAltLabels: true,
      // 分体键盘预览参数（中缝宽度对应 app 的 split_keyboard_gap_percent；
      // 对齐开关对应 split_keyboard_align_halves，默认开）。variant 布局本体走布局 JSON。
      splitGapPercent: 20,
      splitAlignHalves: true,
      previewMetrics: null
    },
    themeCrop: {
      imageWidth: 0,
      imageHeight: 0,
      scaleX: 1,
      scaleY: 1,
      rectPx: null,
      dragMode: "",
      pointerId: null,
      startX: 0,
      startY: 0,
      startRect: null
    },
    iconThemeCatalog: createBuiltinIconThemeCatalog(),
    selectedIconThemeId: "builtin-default",
    initialIconThemeCatalogSignature: "",
  };

  const keyDialogState = { rowIndex: -1, keyIndex: -1, draft: null, auxBarMode: false, auxBarKeyIndex: -1 };
  const gradientDialogState = { anchors: [] };
  let rowSettingsSession = null;
  let swipeMenuSession = null;
  const crcTable = buildCrc32Table();

  function el(id) {
    return document.getElementById(id);
  }

  function deepClone(v) {
    return JSON.parse(JSON.stringify(v));
  }

  function prettyJson(v) {
    return JSON.stringify(v, null, 2);
  }

  function currentLayoutSignature() {
    try {
      return JSON.stringify(normalizeLayoutObject(deepClone(state.layout)));
    } catch (_) {
      return "";
    }
  }

  function currentThemeSignature() {
    try {
      return JSON.stringify(serializeCurrentTheme());
    } catch (_) {
      return "";
    }
  }

  function currentPopupSignature() {
    try {
      return JSON.stringify(serializePopupEntries());
    } catch (_) {
      return "";
    }
  }

  function layoutHasChanges() {
    try {
      return currentLayoutSignature() !== JSON.stringify(normalizeLayoutObject(deepClone(state.initialLayout)));
    } catch (_) {
      return true;
    }
  }

  function themeCatalogSignature(themeCatalog = state.themeCatalog, selectedThemeId = state.selectedThemeId) {
    try {
      const normalized = (Array.isArray(themeCatalog) ? themeCatalog : []).map((theme) => ({
        id: String(theme?.id || ""),
        name: String(theme?.name || ""),
        builtin: !!theme?.builtin,
        isDark: !!theme?.isDark,
        colors: normalizeThemeColors(theme?.colors || {}),
        themeFields: theme?.themeFields || {},
        themeArchive: theme?.themeArchive || null,
        backgroundImage: String(theme?.backgroundImage || ""),
        backgroundImageObject: stripDraftBackgroundObject(theme?.backgroundImageObject)
      }));
      return JSON.stringify({ selectedThemeId: String(selectedThemeId || ""), themes: normalized });
    } catch (_) {
      return "";
    }
  }

  function themeHasChanges() {
    return themeCatalogSignature() !== state.initialThemeCatalogSignature;
  }

  function themeAppSyncHasChanges() {
    try {
      return JSON.stringify(state.themeAppSync) !== state.initialThemeAppSyncSignature;
    } catch (_) {
      return true;
    }
  }

  function hasUnsavedChanges() {
    const symbols = window.F5aSymbolPanel?.snapshot?.();
    const symbolChanges = symbols && JSON.stringify({ profiles: symbols.profiles, jsonDrafts: symbols.jsonDrafts }) !== state.initialSymbolsSignature;
    return layoutHasChanges() || popupHasChanges() || themeHasChanges() || themeAppSyncHasChanges() || iconThemeHasChanges() || !!symbolChanges;
  }

  function setupBeforeUnloadGuard() {
    window.addEventListener("beforeunload", (event) => {
      if (!hasUnsavedChanges()) return;
      event.preventDefault();
      event.returnValue = "";
    });
  }

  function normalizeThemeColors(raw) {
    const out = { ...raw };
    themeColorTokens.forEach((token) => {
      const source = raw && Object.prototype.hasOwnProperty.call(raw, token) ? raw[token] : defaultThemeColors[token];
      const normalized = normalizeColorValue(source);
      out[token] = normalized == null ? normalizeColorValue(defaultThemeColors[token]) : normalized;
    });
    // 水波纹颜色是可选 token（app 端 Theme.Custom.waterRippleColor: Int?），
    // 未设置（null）时由 app 按阴影色/键盘底色对比度自动计算
    out.waterRippleColor = normalizeColorValue(raw?.waterRippleColor);
    Object.keys(themeOptionalColorLabels).forEach((token) => {
      if (Object.prototype.hasOwnProperty.call(raw || {}, token)) {
        const normalized = normalizeColorValue(raw[token]);
        if (raw[token] != null && normalized == null) throw new Error(token + " 颜色格式无效");
        out[token] = normalized;
      }
    });
    return out;
  }

  function normalizeColorValue(value) {
    if (value == null) return null;
    try {
      if (typeof value === "number") return toSignedInt32(value >>> 0);
      const parsed = parseColorValue(String(value).trim());
      return parsed == null ? null : toSignedInt32(parsed >>> 0);
    } catch (_) {
      return null;
    }
  }

  function toArgbHex(color) {
    const u = (Number(color) || 0) >>> 0;
    return `#${u.toString(16).toUpperCase().padStart(8, "0")}`;
  }

  function argbToCss(color) {
    const u = (Number(color) || 0) >>> 0;
    const a = ((u >>> 24) & 0xff) / 255;
    const r = (u >>> 16) & 0xff;
    const g = (u >>> 8) & 0xff;
    const b = u & 0xff;
    return `rgba(${r}, ${g}, ${b}, ${Math.round(a * 1000) / 1000})`;
  }

  function isLightThemeColor(color) {
    const u = (Number(color) || 0) >>> 0;
    const r = (u >>> 16) & 0xff;
    const g = (u >>> 8) & 0xff;
    const b = u & 0xff;
    const luma = 0.299 * r + 0.587 * g + 0.114 * b;
    return luma >= 160;
  }

  function contrastTextForBackground(color) {
    return isLightThemeColor(color) ? "rgba(0, 0, 0, 0.92)" : "rgba(255, 255, 255, 0.94)";
  }

  function contrastBackgroundForForeground(color) {
    return isLightThemeColor(color) ? "rgba(0, 0, 0, 0.88)" : "rgba(255, 255, 255, 0.92)";
  }

  function resolveThemeTokenColor(token) {
    const fallbacks = {
      keyAltTextColor: "altKeyTextColor", keyIconColor: "keyTextColor",
      altKeyIconColor: "altKeyTextColor", accentKeyIconColor: "accentKeyTextColor",
      spaceKeyTextColor: "keyTextColor", spaceKeyIconColor: "keyIconColor",
      backspaceKeyTextColor: "altKeyTextColor", backspaceKeyIconColor: "altKeyIconColor"
    };
    if (!themeColorTokens.includes(token) && !Object.hasOwn(fallbacks, token)) return normalizeColorValue(defaultThemeColors.backgroundColor) ?? 0;
    const value = normalizeColorValue(currentThemeEntry()?.colors?.[token]);
    if (value != null) return value;
    if (fallbacks[token]) return resolveThemeTokenColor(fallbacks[token]);
    return normalizeColorValue(defaultThemeColors[token]) ?? 0;
  }

  // 水波纹颜色：theme.colors.waterRippleColor 为 null 时按 app 的
  // CustomThemeActivity.computeWaterRippleColor 公式回退——
  // 以 keyShadowColor 对 keyboardColor（强制不透明）的对比度决定与强调键背景的混合比例
  function resolveThemeRippleColor(colors = currentThemeEntry()?.colors) {
    const set = normalizeColorValue(colors?.waterRippleColor);
    if (set != null) return set;
    return computeWaterRippleFallback(colors);
  }

  function computeWaterRippleFallback(colors) {
    const shadow = normalizeColorValue(colors?.keyShadowColor);
    const keyboard = normalizeColorValue(colors?.keyboardColor);
    const accent = normalizeColorValue(colors?.accentKeyBackgroundColor);
    if (shadow == null || keyboard == null || accent == null) return null;
    const background = (keyboard >>> 0) | 0xff000000;
    let foreground = shadow >>> 0;
    if (((foreground >>> 24) & 0xff) !== 255) {
      // 与 androidx ColorUtils.calculateContrast 一致：前景非不透明时先合成到底色上
      foreground = compositeArgbOver(foreground, background);
    }
    const contrast = srgbContrastRatio(foreground, background);
    return blendArgb(shadow, accent, contrast < 1.35 ? 0.72 : 0.28);
  }

  function compositeArgbOver(foreground, background) {
    const alpha = ((foreground >>> 24) & 0xff) / 255;
    const inverse = 1 - alpha;
    const channel = (shift) =>
      Math.round(((foreground >>> shift) & 0xff) * alpha + ((background >>> shift) & 0xff) * inverse);
    return (0xff000000 | (channel(16) << 16) | (channel(8) << 8) | channel(0)) >>> 0;
  }

  function srgbLuminance(color) {
    const expand = (v) => {
      const c = v / 255;
      return c < 0.03928 ? c / 12.92 : Math.pow((c + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * expand((color >>> 16) & 0xff) + 0.7152 * expand((color >>> 8) & 0xff) + 0.0722 * expand(color & 0xff);
  }

  function srgbContrastRatio(foreground, background) {
    const light = Math.max(srgbLuminance(foreground), srgbLuminance(background));
    const dark = Math.min(srgbLuminance(foreground), srgbLuminance(background));
    return (light + 0.05) / (dark + 0.05);
  }

  // 与 androidx ColorUtils.blendARGB 一致：ratio 为 0 时取 color1，1 时取 color2（含 alpha 通道）
  function blendArgb(color1, color2, ratio) {
    const inverse = 1 - ratio;
    const channel = (shift) => {
      const c1 = (color1 >>> shift) & 0xff;
      const c2 = (color2 >>> shift) & 0xff;
      return Math.round(c1 * inverse + c2 * ratio) & 0xff;
    };
    return toSignedInt32(((channel(24) << 24) | (channel(16) << 16) | (channel(8) << 8) | channel(0)) >>> 0);
  }

  function resolveKeyColorValue(key, customKey, monetKey, fallbackColor) {
    // 与 LayoutKeyColorResolver.resolve 同序：theme: 引用 → 颜色资源名（预览没有 Monet
    // 解析通道，跳过）→ 布局里写的静态色 → 调用方给的默认色。
    const monetRef = typeof key?.[monetKey] === "string" ? key[monetKey].trim() : "";
    if (monetRef.startsWith("theme:")) {
      const token = monetRef.slice("theme:".length);
      if (themeColorTokens.includes(token) || Object.hasOwn(themeOptionalColorLabels, token)) {
        if (key?.type === "BackspaceKey" && token === "altKeyTextColor" && currentThemeEntry()?.colors?.backspaceKeyTextColor != null) return resolveThemeTokenColor("backspaceKeyTextColor");
        if (key?.type === "BackspaceKey" && token === "altKeyIconColor" && currentThemeEntry()?.colors?.backspaceKeyIconColor != null) return resolveThemeTokenColor("backspaceKeyIconColor");
        if (token === "altKeyTextColor" && key?.__previewHasLetterSurface) return resolveThemeTokenColor("keyAltTextColor");
        return resolveThemeTokenColor(token);
      }
    }
    const custom = normalizeColorValue(key?.[customKey]);
    if (custom != null) return custom;
    return fallbackColor;
  }

  function resolvePreviewColorsForKey(key) {
    const borderEnabled = state.themeAppSync?.borderEnabled ?? PREVIEW_KEY_BORDER_ENABLED;
    const gboardStyle = !!state.themeAppSync?.gboardStyle;
    const variant = keyVariantClass(key);
    const isAlt = variant.includes("alt-key");
    const isAccent = variant.includes("accent-key");
    const isSpace = variant.includes("space-key");
    const isLayoutSwitch = key?.type === "LayoutSwitchKey" || key?.type === "LayerSwitchKey";
    const isReturn = key?.type === "ReturnKey";
    const isBackspace = key?.type === "BackspaceKey";
    const textToken = isSpace ? "spaceKeyTextColor" : isBackspace ? "backspaceKeyTextColor" : isAccent ? "accentKeyTextColor" : isAlt ? "altKeyTextColor" : "keyTextColor";
    const altToken = isBackspace ? "backspaceKeyTextColor" : isSpace ? (currentThemeEntry()?.colors?.spaceKeyTextColor != null ? "spaceKeyTextColor" : "keyAltTextColor") : isAccent ? "accentKeyTextColor" : isAlt ? "altKeyTextColor" : "keyAltTextColor";
    const iconToken = isSpace ? "spaceKeyIconColor" : isBackspace ? "backspaceKeyIconColor" : isAccent ? "accentKeyIconColor" : isAlt ? "altKeyIconColor" : "keyIconColor";
    const iconCss = argbToCss(resolveKeyColorValue(key, "textColor", "textColorMonet", resolveThemeTokenColor(iconToken)));
    if (!borderEnabled) {
      const backgroundColor = isSpace
        ? resolveThemeTokenColor("spaceBarColor")
        : isReturn
          ? resolveThemeTokenColor("accentKeyBackgroundColor")
        : isLayoutSwitch
          ? resolveThemeTokenColor(gboardStyle ? "altKeyBackgroundColor" : "keyboardColor")
        : isAccent
          ? resolveKeyColorValue(key, "backgroundColor", "backgroundColorMonet", resolveThemeTokenColor("accentKeyBackgroundColor"))
        : resolveThemeTokenColor("keyboardColor");
      const fallbackText = resolveThemeTokenColor(textToken);
      const fallbackAltText = resolveThemeTokenColor(altToken);
      const textColor = resolveKeyColorValue(key, "textColor", "textColorMonet", fallbackText);
      const altTextColor = resolveKeyColorValue(key, "altTextColor", "altTextColorMonet", fallbackAltText);
      return {
        backgroundCss: argbToCss(backgroundColor),
        iconCss,
        textCss: argbToCss(isReturn ? resolveThemeTokenColor("accentKeyTextColor") : textColor),
        altTextCss: argbToCss(altTextColor),
        borderCss: argbToCss(backgroundColor)
      };
    }
    const fallbackBackground = isAccent
      ? resolveThemeTokenColor("accentKeyBackgroundColor")
      : isSpace
        ? resolveThemeTokenColor(borderEnabled ? "keyBackgroundColor" : "spaceBarColor")
        : isAlt
          ? resolveThemeTokenColor("altKeyBackgroundColor")
          : resolveThemeTokenColor("keyBackgroundColor");
    const fallbackText = resolveThemeTokenColor(textToken);
    const fallbackAltText = resolveThemeTokenColor(altToken);
    const backgroundColor = resolveKeyColorValue(key, "backgroundColor", "backgroundColorMonet", fallbackBackground);
    const textColor = resolveKeyColorValue(key, "textColor", "textColorMonet", fallbackText);
    const altTextColor = resolveKeyColorValue(key, "altTextColor", "altTextColorMonet", fallbackAltText);
    const borderColor = borderEnabled
      ? resolveKeyColorValue(key, "shadowColor", "shadowColorMonet", resolveThemeTokenColor("keyShadowColor"))
      : backgroundColor;
    return {
      backgroundCss: argbToCss(backgroundColor),
      iconCss,
      textCss: argbToCss(textColor),
      altTextCss: argbToCss(altTextColor),
      borderCss: argbToCss(borderColor)
    };
  }

  function resolvePreviewSurfaceColor() {
    const borderEnabled = state.themeAppSync?.borderEnabled ?? PREVIEW_KEY_BORDER_ENABLED;
    const token = borderEnabled ? "backgroundColor" : "keyboardColor";
    return argbToCss(resolveThemeTokenColor(token));
  }

  function syncSurfaceColorIndicator() {
    const rows = el("theme-color-rows");
    if (!rows || rows.hidden) return;
    const borderEnabled = state.themeAppSync?.borderEnabled ?? PREVIEW_KEY_BORDER_ENABLED;
    const activeToken = borderEnabled ? "backgroundColor" : "keyboardColor";
    rows.querySelectorAll(".theme-color-row").forEach((row) => {
      const token = row.dataset.token;
      if (token !== "backgroundColor" && token !== "keyboardColor") return;
      let mark = row.querySelector(".surface-active-mark");
      if (token === activeToken) {
        if (!mark) {
          mark = document.createElement("span");
          mark.className = "surface-active-mark";
          mark.title = "当前作为预览区背景生效中";
          mark.textContent = " ●";
          row.querySelector("label")?.appendChild(mark);
        }
      } else {
        mark?.remove();
      }
    });
  }

  function applyPreviewThemeSurface() {
    const root = el("layout-preview");
    if (!root) return;
    const theme = currentThemeEntry();
    const sourceUrl = themePreviewImage(theme).url;
    if (sourceUrl && !state.themeImageMetaByUrl.has(sourceUrl)) {
      loadImageForCanvas(sourceUrl).then(() => {
        if (currentThemeEntry()?.id === theme?.id) {
          applyPreviewThemeSurface();
          syncPreviewBlurMaskGeometry();
        }
      }).catch(() => {});
    }
    root.style.backgroundColor = resolvePreviewSurfaceColor();
    if (sourceUrl) {
      const background = buildThemeBackgroundCss(theme);
      Object.assign(root.style, background);
    } else {
      root.style.backgroundImage = "none";
      root.style.backgroundSize = "";
      root.style.backgroundPosition = "";
      root.style.backgroundBlendMode = "";
    }
    root.style.backgroundRepeat = "no-repeat";
    root.style.borderColor = argbToCss(resolveThemeTokenColor("dividerColor"));
    // 按压反馈色：直接采用主题的 keyPressHighlightColor（通常自带透明度，作为覆盖层）
    root.style.setProperty("--preview-key-press", argbToCss(resolveThemeTokenColor("keyPressHighlightColor")));
    // 行编辑器按键芯片跟随键盘主题色（挂在根节点上，编辑器芯片与弹窗都能取到）
    const docRoot = document.documentElement;
    const chipVars = {
      "--chip-key-bg": "keyBackgroundColor",
      "--chip-key-fg": "keyTextColor",
      "--chip-alt-bg": "altKeyBackgroundColor",
      "--chip-alt-fg": "altKeyTextColor",
      "--chip-accent-bg": "accentKeyBackgroundColor",
      "--chip-accent-fg": "accentKeyTextColor",
      "--chip-space-bg": "spaceBarColor"
    };
    Object.entries(chipVars).forEach(([cssVar, token]) => {
      docRoot.style.setProperty(cssVar, argbToCss(resolveThemeTokenColor(token)));
    });
  }

  function createBuiltinThemeCatalog() {
    const localPresets = builtinThemePresets.map((preset) => ({
      id: `builtin-${preset.name}`,
      name: preset.name,
      builtin: true,
      isDark: /Dark|AMOLED|Monokai|DeepBlue/.test(preset.name),
      colors: normalizeThemeColors(deepClone(preset.colors)),
      backgroundImage: ""
    }));
    // app 内置主题追加在后:id 带 app- 前缀,与本地预设不会重名;
    // 明暗直接采用 app 主题自带的 isDark,不再靠名字猜。
    const appPresets = APP_THEME_PRESETS.map((preset) => ({
      id: `app-${preset.name}`,
      name: preset.name,
      builtin: true,
      isDark: !!preset.isDark,
      sourceLabel: "输入法内置",
      colors: normalizeThemeColors(deepClone(preset.colors)),
      backgroundImage: typeof preset.backgroundImage === "string" ? preset.backgroundImage : ""
    }));
    return localPresets.concat(appPresets);
  }

  function createBuiltinIconThemeCatalog() {
    const localTheme = createDefaultIconTheme();
    const appThemes = APP_ICON_THEME_PRESETS.map((preset) => ({
      id: `app-icon-${preset.name}`,
      name: preset.name,
      author: preset.author || "",
      version: Number(preset.version) || 1,
      builtin: true,
      sourceLabel: "输入法内置",
      ...normalizeIconThemeMetadata(preset),
      thumbnailSvg: preset.thumbnailSvg || null,
      icons: deepClone(preset.icons || {})
    }));
    return [localTheme].concat(appThemes);
  }

  function currentThemeEntry() {
    return state.themeCatalog.find((item) => item.id === state.selectedThemeId) || state.themeCatalog[0];
  }

  function isCurrentThemeEditable() {
    return !!currentThemeEntry() && !currentThemeEntry().builtin;
  }

  function updateThemeManageButtonsVisibility(editable) {
    ["theme-rename-custom", "theme-delete-custom", "theme-import-background", "theme-clear-background"].forEach((id) => {
      const btn = el(id);
      if (btn) btn.hidden = !editable;
    });
  }

  function nextCustomThemeName(baseName, excludeId = "") {
    const existed = new Set(state.themeCatalog.filter((item) => item.id !== excludeId).map((item) => item.name));
    if (!existed.has(baseName)) return baseName;
    let i = 2;
    while (existed.has(`${baseName} ${i}`)) i += 1;
    return `${baseName} ${i}`;
  }

  function generateUuidString() {
    if (window.crypto && typeof window.crypto.randomUUID === "function") return window.crypto.randomUUID();
    const seed = `${Date.now().toString(16)}${Math.random().toString(16).slice(2, 10)}`;
    return `${seed.slice(0, 8)}-${seed.slice(8, 12)}-${seed.slice(12, 16)}-${seed.slice(16, 20)}-${seed.slice(20, 32)}`;
  }

  function nextUuidThemeName() {
    let candidate = generateUuidString();
    const existed = new Set(state.themeCatalog.map((item) => item.name));
    while (existed.has(candidate)) candidate = generateUuidString();
    return candidate;
  }

  function inferThemeImageExtByPath(path, fallback = "png") {
    const normalized = String(path || "").split(/[?#]/)[0].replace(/\\/g, "/");
    const ext = normalized.includes(".") ? normalized.split(".").pop().toLowerCase() : "";
    return ext || fallback;
  }

  function syncThemeBackgroundPathsWithName(theme) {
    if (!theme || !theme.backgroundImageObject) return false;
    const safe = theme.name.replace(/[\\/:*?"<>|]/g, "_") || "theme";
    const croppedExt = inferThemeImageExtByPath(theme.backgroundImageObject.croppedFilePath, "png");
    const srcExt = inferThemeImageExtByPath(theme.backgroundImageObject.srcFilePath, croppedExt);
    const nextSpec = normalizeThemeBackgroundImageObject({
      ...theme.backgroundImageObject,
      croppedFilePath: `${safe}/${safe}.cropped.${croppedExt}`,
      srcFilePath: `${safe}/${safe}.src.${srcExt}`
    });
    if (!nextSpec) return false;
    theme.backgroundImageObject = nextSpec;
    if (typeof theme.backgroundImage === "string" && theme.backgroundImage.startsWith("blob:")) {
      registerThemeAssetForBackground(nextSpec, theme.backgroundImage);
    }
    return true;
  }

  function renameThemeAndSyncAssets(theme, requestedName) {
    const rawName = String(requestedName || "").trim();
    if (!rawName) throw new Error("主题名不能为空");
    const nextName = nextCustomThemeName(rawName, theme.id);
    if (nextName === theme.name) return { changed: false, name: nextName };
    theme.name = nextName;
    syncThemeBackgroundPathsWithName(theme);
    return { changed: true, name: nextName };
  }

  // 主题来源:自定义 / 输入法内置(app- 前缀)/ 编辑器自带(其余 builtin)
  function themeSourceOf(theme) {
    if (!theme || !theme.builtin) return "custom";
    return String(theme.id).indexOf("app-") === 0 ? "app" : "local";
  }

  const THEME_SOURCE_LABELS = { app: "输入法内置", local: "编辑器自带", custom: "自定义" };

  // 主题卡片的副标题:非自定义主题都标注来源,自定义主题标注明暗
  function themeCardMetaText(theme) {
    const source = themeSourceOf(theme);
    const tone = theme.isDark ? "深色" : "浅色";
    return source === "custom" ? "自定义 · " + tone : (THEME_SOURCE_LABELS[source] || "") + " · " + tone;
  }

  function themeFilterText(theme) {
    return (String(theme.name || "") + " " + themeCardMetaText(theme)).toLowerCase();
  }

  function themeGroupLabel(source) {
    if (source === "custom") return "自定义主题";
    if (source === "app") return "输入法内置主题";
    return "编辑器自带主题";
  }

  // 名称 + 来源筛选的结果;catalog 顺序不变,只在组内保留原相对次序
  function filterThemeCatalog(catalog) {
    const query = String(state.themeListFilter || "").trim().toLowerCase();
    const source = state.themeSourceFilter || "all";
    return (catalog || []).filter((theme) => {
      if (source !== "all" && themeSourceOf(theme) !== source) return false;
      if (query && themeFilterText(theme).indexOf(query) < 0) return false;
      return true;
    });
  }

  // 固定展示顺序:编辑器自带 → 输入法内置 → 自定义
  function themeSourceOrder(catalog) {
    const order = ["local", "app", "custom"];
    const buckets = { local: [], app: [], custom: [] };
    (catalog || []).forEach((theme) => { buckets[themeSourceOf(theme)].push(theme); });
    const out = [];
    order.forEach((key) => { if (buckets[key].length) out.push([key, buckets[key]]); });
    return out;
  }

  function themeCardHtml(theme) {
    const barColor = argbToCss(normalizeColorValue(theme.colors.barColor));
    const keyboardColor = argbToCss(normalizeColorValue(theme.colors.keyboardColor));
    const keyTextColor = argbToCss(normalizeColorValue(theme.colors.keyTextColor));
    const spaceBarColor = argbToCss(normalizeColorValue(theme.colors.spaceBarColor));
    const accentBg = argbToCss(normalizeColorValue(theme.colors.accentKeyBackgroundColor));
    const backgroundLayerStyle = buildThemeBackgroundImageLayerCss(theme);
    const bgHasImage = backgroundLayerStyle.backgroundImage !== "none";
    const bgImageCss = escapeAttr(backgroundLayerStyle.backgroundImage);
    // Card is a thumbnail — use simple cover/center regardless of crop rect.
    // The crop placement is for full-size layout preview, not scaled-down cards.
    const previewStyle = `background-color:${escapeAttr(keyboardColor)};background-image:${bgImageCss};background-size:cover;background-position:center;`;
    // Overlay only renders when there is an image; filter + transform on top
    const bgOverlayStyle = bgHasImage
      ? `background-image:${bgImageCss};background-size:cover;background-position:center;filter:${escapeAttr(backgroundLayerStyle.filter)};transform:${escapeAttr(backgroundLayerStyle.transform)};`
      : "display:none;";
    return `
        <button type="button" class="theme-card ${theme.id === state.selectedThemeId ? "active" : ""}" data-theme-id="${escapeAttr(theme.id)}" title="${escapeAttr(theme.name)}">
          <div class="theme-card-preview" style="${previewStyle}" data-theme-id="${escapeAttr(theme.id)}">
            <span class="theme-card-preview-bg" style="${bgOverlayStyle}"></span>
            <span class="theme-card-preview-bar" style="background:${escapeAttr(barColor)}"></span>
            <span class="theme-card-preview-name" style="color:${escapeAttr(keyTextColor)}">${escapeHtml(theme.name)}</span>
            <span class="theme-card-preview-key theme-card-preview-space" style="--theme-card-key-bg:${escapeAttr(spaceBarColor)}"><span class="theme-card-preview-key-mask"></span><span class="theme-card-preview-key-tint"></span></span>
            <span class="theme-card-preview-key theme-card-preview-return" style="--theme-card-key-bg:${escapeAttr(accentBg)}"><span class="theme-card-preview-key-mask"></span><span class="theme-card-preview-key-tint"></span></span>
          </div>
          <span class="theme-card-title">${escapeHtml(theme.name)}</span>
          <span class="theme-card-meta">${escapeHtml(themeCardMetaText(theme))}</span>
        </button>
      `;
  }

  function syncThemeListCountHint(visible) {
    const hint = el("theme-count-hint");
    if (!hint) return;
    const total = (state.themeCatalog || []).length;
    const filtered = (visible || []).length;
    hint.textContent = filtered === total ? `${total} 个主题` : `匹配 ${filtered} / ${total} 个主题`;
  }

  function renderThemeList() {
    const root = el("theme-list");
    if (!root) return;
    const visible = filterThemeCatalog(state.themeCatalog);
    syncThemeListCountHint(visible);
    if (!visible.length) {
      root.innerHTML = `<div class="list-empty">没有匹配的主题。<button type="button" class="mini-button" data-theme-filter-reset>清除筛选</button></div>`;
      // 空状态同样要能一键复位 —— 这里必须绑好再 return
      bindThemeFilterReset(root);
      scheduleThemeCropPreviewPrune();
      return;
    }
    const groups = themeSourceOrder(visible);
    const single = groups.length <= 1;
    root.innerHTML = groups.map(([source, items]) => `
      <div class="theme-group" data-theme-group="${escapeAttr(source)}">
        ${single ? "" : `<div class="theme-group-head"><span>${escapeHtml(themeGroupLabel(source))}</span><span class="theme-group-count">${items.length}</span></div>`}
        <div class="theme-group-body">${items.map(themeCardHtml).join("")}</div>
      </div>`).join("");
    requestAnimationFrame(syncThemeCardBlurMaskGeometry);
    root.querySelectorAll(".theme-card").forEach((card) => {
      card.addEventListener("click", () => {
        const id = card.dataset.themeId;
        if (!id) return;
        state.selectedThemeId = id;
        renderThemeList();
        renderThemeEditor();
        syncThemeJsonFromState();
        syncLayoutUiFromState();
      });
    });
    bindThemeFilterReset(root);
    scheduleThemeCropPreviewPrune();
  }

  function bindThemeFilterReset(root) {
    const reset = root.querySelector("[data-theme-filter-reset]");
    if (!reset) return;
    reset.addEventListener("click", () => {
      state.themeListFilter = "";
      state.themeSourceFilter = "all";
      const input = el("theme-filter");
      if (input) input.value = "";
      syncThemeFilterChips();
      renderThemeList();
    });
  }

  function syncThemeFilterChips() {
    document.querySelectorAll("[data-theme-source]").forEach((chip) => {
      chip.setAttribute("aria-pressed", String((chip.dataset.themeSource || "all") === (state.themeSourceFilter || "all")));
    });
  }

  function bindThemeFilters() {
    const input = el("theme-filter");
    if (input) {
      input.addEventListener("input", () => {
        state.themeListFilter = input.value || "";
        renderThemeList();
      });
    }
    document.querySelectorAll("[data-theme-source]").forEach((chip) => {
      chip.addEventListener("click", () => {
        state.themeSourceFilter = chip.dataset.themeSource || "all";
        syncThemeFilterChips();
        renderThemeList();
      });
    });
    syncThemeFilterChips();
  }

  function syncThemeCardBlurMaskGeometry() {
    const root = el("theme-list");
    if (!root) return;
    root.querySelectorAll(".theme-card-preview").forEach((preview) => {
      const theme = state.themeCatalog.find((item) => item.id === preview.dataset.themeId);
      if (!theme) return;
      const sourceUrl = themePreviewImage(theme).url;
      const blurRadius = themeBackgroundBlurRadius(theme.backgroundImageObject);
      const brightness = themeBackgroundBrightness(theme.backgroundImageObject);
      const enabled = !!sourceUrl && blurRadius > 0;
      const previewRect = preview.getBoundingClientRect();
      preview.style.setProperty("--theme-card-bg-url", enabled ? `url("${sourceUrl}")` : "none");
      preview.style.setProperty("--theme-card-bg-width", `${Math.max(1, previewRect.width)}px`);
      preview.style.setProperty("--theme-card-bg-height", `${Math.max(1, previewRect.height)}px`);
      preview.style.setProperty("--theme-card-bg-blur", `${blurRadius}px`);
      preview.style.setProperty("--theme-card-bg-bleed", `${Math.max(12, blurRadius * 2)}px`);
      preview.style.setProperty("--theme-card-bg-brightness", `${brightness}%`);
      preview.style.setProperty("--theme-card-bg-mask-opacity", enabled ? "1" : "0");
      preview.style.setProperty("--theme-card-key-tint-opacity", enabled ? "0.58" : "1");
      preview.querySelectorAll(".theme-card-preview-key").forEach((key) => {
        const keyRect = key.getBoundingClientRect();
        key.style.setProperty("--theme-card-bg-x", `${keyRect.left - previewRect.left}px`);
        key.style.setProperty("--theme-card-bg-y", `${keyRect.top - previewRect.top}px`);
      });
    });
  }

  function serializeCurrentTheme() {
    const theme = currentThemeEntry();
    return {
      ...deepClone(theme.themeFields || {}),
      name: theme.name,
      builtin: !!theme.builtin,
      isDark: !!theme.isDark,
      backgroundImage: theme.backgroundImageObject ? deepClone(theme.backgroundImageObject) : (theme.backgroundImage || ""),
      colors: deepClone(theme.colors)
    };
  }

  // app 端 CustomThemeSerializer 的当前版本号；导出必须带 version，
  // 否则 app 会按 1.0 旧版迁移，用 keyTextColor/accent 覆盖候选词、弹出框等颜色
  const APP_THEME_VERSION = "2.1";

  // 展开为 app 扁平颜色字段；waterRippleColor 为 null（自动）时省略，交给 app 端默认
  function buildAppThemeColorFields(colors) {
    const flat = { ...colors };
    themeColorTokens.forEach((token) => {
      flat[token] = colors?.[token];
    });
    const ripple = normalizeColorValue(colors?.waterRippleColor);
    if (ripple != null) flat.waterRippleColor = ripple;
    else delete flat.waterRippleColor;
    return flat;
  }

  function buildAppThemeDefinition(theme) {
    return {
      ...buildAppThemeColorFields(theme.colors),
      ...deepClone(theme.themeFields || {}),
      name: theme.name, isDark: !!theme.isDark, version: APP_THEME_VERSION,
      backgroundImage: theme.backgroundImageObject ? stripDraftBackgroundObject(theme.backgroundImageObject) : null
    };
  }

  function extractThemeFields(raw) {
    const fields = deepClone(raw);
    ["name", "isDark", "version", "builtin", "backgroundImage", "colors",
      ...themeColorTokens, ...Object.keys(themeOptionalColorLabels), "waterRippleColor"].forEach((key) => { delete fields[key]; });
    Object.keys(themeBooleanFields).forEach((key) => {
      if (Object.prototype.hasOwnProperty.call(fields, key) && typeof fields[key] !== "boolean") throw new Error(key + " 必须是布尔值");
    });
    Object.keys(themeBindingFields).forEach((key) => {
      if (fields[key] != null && typeof fields[key] !== "string") throw new Error(key + " 必须是文本或 null");
    });
    collectThemeSurfacePaths(fields); // Validate the known image maps before changing the document.
    return fields;
  }

  function collectThemeSurfacePaths(fields = {}) {
    const paths = [];
    const objectMap = (value, label) => {
      if (!value || typeof value !== "object" || Array.isArray(value)) throw new Error(label + " 必须是对象");
      return Object.entries(value);
    };
    const imagePath = (value, label) => {
      if (typeof value !== "string" || !value.trim()) throw new Error(label + " 必须是非空图片路径");
      paths.push(value);
    };
    if (fields.surfaceImages !== undefined) objectMap(fields.surfaceImages, "surfaceImages").forEach(([role, path]) => imagePath(path, role));
    if (fields.keySurfaceImages !== undefined) objectMap(fields.keySurfaceImages, "keySurfaceImages").forEach(([key, images]) => {
      objectMap(images, "keySurfaceImages." + key);
      ["normal", "pressed"].forEach((state) => { if (images[state] != null) imagePath(images[state], key + "." + state); });
      ["preserveArt", "joinLeft", "joinRight"].forEach((flag) => {
        if (images[flag] !== undefined && typeof images[flag] !== "boolean") throw new Error(key + "." + flag + " 必须是布尔值");
      });
    });
    return [...new Set(paths)];
  }

  function copyThemeCompatibilityState(theme) {
    return { themeFields: deepClone(theme.themeFields || {}), themeArchive: theme.themeArchive ? deepClone(theme.themeArchive) : null };
  }

  function syncThemeJsonFromState() {
    scheduleHistoryCommit();
    const text = `${prettyJson(serializeCurrentTheme())}\n`;
    state.suppressThemeJsonInput = true;
    setThemeJsonText(text);
    state.suppressThemeJsonInput = false;
    setStatus("theme-json-status", "JSON 已同步", "ok");
  }

  function normalizeThemeBackgroundImageObject(raw) {
    if (!raw || typeof raw !== "object") return null;
    const croppedFilePath = typeof raw.croppedFilePath === "string" ? raw.croppedFilePath : "";
    const srcFilePath = typeof raw.srcFilePath === "string" ? raw.srcFilePath : "";
    if (!croppedFilePath && !srcFilePath) return null;
    const brightness = clampNumber(raw.brightness, 0, 100, 70);
    const cropRotation = normalizeThemeBackgroundRotation(raw.cropRotation);
    const blurRadius = clampNumber(raw.blurRadius, 0, 25, 0);
    return {
      ...deepClone(raw),
      croppedFilePath,
      srcFilePath,
      brightness,
      cropRect: raw.cropRect ?? null,
      cropRotation,
      blurRadius,
      imageWidthHint: Number.isFinite(Number(raw.imageWidthHint)) ? Number(raw.imageWidthHint) : undefined,
      imageHeightHint: Number.isFinite(Number(raw.imageHeightHint)) ? Number(raw.imageHeightHint) : undefined
    };
  }

  function clampNumber(value, min, max, fallback) {
    const number = Number(value);
    if (!Number.isFinite(number)) return fallback;
    return Math.min(max, Math.max(min, number));
  }

  function normalizeThemeBackgroundRotation(value) {
    const number = Number(value);
    if (!Number.isFinite(number)) return 0;
    const normalized = ((Math.round(number / 90) * 90) % 360 + 360) % 360;
    return normalized;
  }

  function themeBackgroundBrightness(spec) {
    return clampNumber(spec?.brightness, 0, 100, 70);
  }

  function themeBackgroundBlurRadius(spec) {
    return clampNumber(spec?.blurRadius, 0, 25, 0);
  }

  function themeBackgroundRotation(spec) {
    return normalizeThemeBackgroundRotation(spec?.cropRotation);
  }

  function buildThemeBackgroundPlacement(spec, cropRect, sourceUrl = "") {
    const rect = rectFromThemeCropRect(cropRect);
    if (!rect) {
      return {
        backgroundSize: "cover",
        backgroundPosition: "center"
      };
    }
    const meta = sourceUrl ? state.themeImageMetaByUrl.get(sourceUrl) : null;
    const imageWidth = Math.max(1, Number(meta?.width) || Number(spec?.imageWidthHint) || rect.right);
    const imageHeight = Math.max(1, Number(meta?.height) || Number(spec?.imageHeightHint) || rect.bottom);
    const cropWidth = Math.max(1, rect.right - rect.left);
    const cropHeight = Math.max(1, rect.bottom - rect.top);
    const maxLeft = Math.max(1, imageWidth - cropWidth);
    const maxTop = Math.max(1, imageHeight - cropHeight);
    return {
      backgroundSize: `${(imageWidth / cropWidth) * 100}% ${(imageHeight / cropHeight) * 100}%`,
      backgroundPosition: `${(rect.left / maxLeft) * 100}% ${(rect.top / maxTop) * 100}%`
    };
  }

  // 裁剪预览和 ZIP 使用同一套像素变换。仅旋转整个 CSS 背景层会把
  // 非正方形容器的边缘裁掉,与 App 直接显示 cropped 文件的结果不同。
  const themeCropPreviewCache = new Map();
  let themeCropPruneScheduled = false;
  function themeCropPreviewKey(theme) {
    const sourceUrl = theme?.backgroundImage || resolveThemeAssetUrl(theme?.backgroundImageObject);
    const spec = theme?.backgroundImageObject || {};
    const rect = rectFromThemeCropRect(spec.cropRect);
    const rotation = themeBackgroundRotation(spec);
    return sourceUrl && (rect || rotation) ? JSON.stringify([sourceUrl, rect, rotation]) : "";
  }

  function pruneThemeCropPreviewCache() {
    const retainedKeys = new Set((state.themeCatalog || []).map(themeCropPreviewKey).filter(Boolean));
    // 回收放在视图更新之后。旧图仍被主预览/卡片/编辑面板或异步长图读取时,
    // 保留其 URL;目录中所有主题都保留,不按固定数量逐出可见主题。
    const liveStyles = Array.from(document.querySelectorAll("[style]"), (node) =>
      node.style?.cssText || `${node.style?.backgroundImage || ""} ${node.style?.getPropertyValue?.("--preview-bg-url") || ""} ${node.style?.getPropertyValue?.("--theme-card-bg-url") || ""}`);
    for (const [key, entry] of themeCropPreviewCache) {
      if (retainedKeys.has(key) || entry.users || (entry.url && liveStyles.some((style) => style.includes(entry.url)))) continue;
      if (entry.url) {
        URL.revokeObjectURL(entry.url);
        state.themeImageMetaByUrl.delete(entry.url);
      }
      themeCropPreviewCache.delete(key);
    }
  }

  function scheduleThemeCropPreviewPrune() {
    if (themeCropPruneScheduled) return;
    themeCropPruneScheduled = true;
    requestAnimationFrame(() => {
      themeCropPruneScheduled = false;
      pruneThemeCropPreviewCache();
    });
  }

  function themePreviewImage(theme) {
    const sourceUrl = theme?.backgroundImage || resolveThemeAssetUrl(theme?.backgroundImageObject);
    const spec = theme?.backgroundImageObject || {};
    const rect = rectFromThemeCropRect(spec.cropRect);
    const rotation = themeBackgroundRotation(spec);
    if (!sourceUrl || (!rect && !rotation)) return { url: sourceUrl, baked: false };
    const key = themeCropPreviewKey(theme);
    let cached = themeCropPreviewCache.get(key);
    if (!cached) {
      cached = { url: "", error: "", users: 0, ready: null };
      themeCropPreviewCache.set(key, cached);
      cached.ready = fetch(sourceUrl).then(async (response) => {
        if (!response.ok) throw new Error("无法读取主题背景图片数据");
        return await bakeThemeBackgroundCrop(await response.blob(), { cropRect: rect, cropRotation: rotation });
      }).then((result) => {
        if (themeCropPreviewCache.get(key) !== cached) return;
        cached.url = URL.createObjectURL(result.blob);
        state.themeImageMetaByUrl.set(cached.url, { width: result.width, height: result.height });
        requestAnimationFrame(() => {
          renderThemeList();
          renderThemeBackgroundEditor();
          applyPreviewThemeSurface();
          syncPreviewBlurMaskGeometry();
          scheduleThemeCropPreviewPrune();
        });
      }).catch((error) => {
        cached.error = error.message;
        const current = currentThemeEntry();
        const currentSpec = current?.backgroundImageObject || {};
        const currentKey = JSON.stringify([current?.backgroundImage || resolveThemeAssetUrl(currentSpec),
          rectFromThemeCropRect(currentSpec.cropRect), themeBackgroundRotation(currentSpec)]);
        if (current && currentKey === key) {
          setStatus("theme-editor-status", `背景裁剪预览失败：${error.message}`, "err");
        }
      });
    }
    return { url: cached.url || sourceUrl, baked: !!cached.url, ready: cached.ready, error: cached.error, entry: cached };
  }

  function buildThemeBackgroundCss(theme) {
    const image = themePreviewImage(theme);
    const sourceUrl = image.url;
    if (!sourceUrl) {
      return {
        backgroundImage: "none",
        backgroundSize: "",
        backgroundPosition: "",
        backgroundBlendMode: ""
      };
    }
    const spec = theme?.backgroundImageObject || {};
    const brightness = themeBackgroundBrightness(spec);
    const blur = themeBackgroundBlurRadius(spec);
    const dimAlpha = Math.max(0, Math.min(1, (100 - brightness) / 100));
    const placement = image.baked ? { backgroundSize: "cover", backgroundPosition: "center" }
      : buildThemeBackgroundPlacement(spec, spec.cropRect, sourceUrl);
    const imageLayer = `url("${sourceUrl}")`;
    const dimLayer = `linear-gradient(rgba(0,0,0,${dimAlpha}), rgba(0,0,0,${dimAlpha}))`;
    const blurLayer = blur > 0 ? `linear-gradient(rgba(255,255,255,${Math.min(0.18, blur / 160)}), rgba(255,255,255,${Math.min(0.18, blur / 160)}))` : "";
    const layers = [blurLayer, dimLayer, imageLayer].filter(Boolean);
    return {
      backgroundImage: layers.join(", "),
      backgroundSize: layers.map(() => placement.backgroundSize).join(", "),
      backgroundPosition: layers.map(() => placement.backgroundPosition).join(", "),
      backgroundBlendMode: layers.length > 1 ? layers.slice(0, -1).map(() => "normal").join(", ") : ""
    };
  }

  function buildThemeBackgroundImageLayerCss(theme) {
    const image = themePreviewImage(theme);
    const sourceUrl = image.url;
    const spec = theme?.backgroundImageObject || {};
    if (!sourceUrl) {
      return {
        backgroundImage: "none",
        backgroundSize: "cover",
        backgroundPosition: "center",
        filter: "none",
        transform: "none"
      };
    }
    const placement = image.baked ? { backgroundSize: "cover", backgroundPosition: "center" }
      : buildThemeBackgroundPlacement(spec, spec.cropRect, sourceUrl);
    return {
      backgroundImage: `url("${sourceUrl}")`,
      backgroundSize: placement.backgroundSize,
      backgroundPosition: placement.backgroundPosition,
      filter: `blur(${themeBackgroundBlurRadius(spec)}px) brightness(${themeBackgroundBrightness(spec)}%)`,
      transform: `rotate(${image.baked ? 0 : themeBackgroundRotation(spec)}deg) scale(${themeBackgroundBlurRadius(spec) > 0 ? 1.12 : 1})`
    };
  }

  function rectFromThemeCropRect(cropRect) {
    if (!cropRect || typeof cropRect !== "object") return null;
    const left = Number(cropRect.left);
    const top = Number(cropRect.top);
    const right = Number(cropRect.right);
    const bottom = Number(cropRect.bottom);
    if (![left, top, right, bottom].every(Number.isFinite)) return null;
    if (right <= left || bottom <= top) return null;
    return { left, top, right, bottom };
  }

  function clampCropRect(rect, width, height) {
    if (!rect) return null;
    const left = Math.max(0, Math.min(width - 1, rect.left));
    const top = Math.max(0, Math.min(height - 1, rect.top));
    const right = Math.max(left + 1, Math.min(width, rect.right));
    const bottom = Math.max(top + 1, Math.min(height, rect.bottom));
    return { left, top, right, bottom };
  }

  function syncThemeCropSelectionUi() {
    const selection = el("theme-crop-selection");
    const image = el("theme-crop-image");
    const stage = el("theme-crop-stage");
    if (!selection) return;
    const rect = state.themeCrop.rectPx;
    if (!rect) {
      selection.hidden = true;
      return;
    }
    const imageRect = image.getBoundingClientRect();
    const stageRect = stage.getBoundingClientRect();
    selection.hidden = false;
    selection.style.left = `${rect.left + imageRect.left - stageRect.left}px`;
    selection.style.top = `${rect.top + imageRect.top - stageRect.top}px`;
    selection.style.width = `${rect.right - rect.left}px`;
    selection.style.height = `${rect.bottom - rect.top}px`;
  }

  async function openThemeCropDialog() {
    const theme = currentThemeEntry();
    if (!theme?.backgroundImageObject) throw new Error("当前主题没有可裁剪的背景图片");
    const sourceUrl = theme.backgroundImage || resolveThemeAssetUrl(theme.backgroundImageObject);
    if (!sourceUrl) throw new Error("当前背景图片不可用");
    const dialog = el("theme-crop-dialog");
    const image = el("theme-crop-image");
    const selection = el("theme-crop-selection");
    const loaded = await loadImageForCanvas(sourceUrl);
    const applyLoadedState = () => {
      const imageRect = image.getBoundingClientRect();
      state.themeCrop.imageWidth = loaded.naturalWidth || loaded.width || 1;
      state.themeCrop.imageHeight = loaded.naturalHeight || loaded.height || 1;
      state.themeCrop.scaleX = state.themeCrop.imageWidth / Math.max(1, imageRect.width);
      state.themeCrop.scaleY = state.themeCrop.imageHeight / Math.max(1, imageRect.height);
      const existingRect = rectFromThemeCropRect(theme.backgroundImageObject.cropRect);
      state.themeCrop.rectPx = existingRect
        ? {
            left: existingRect.left / state.themeCrop.scaleX,
            top: existingRect.top / state.themeCrop.scaleY,
            right: existingRect.right / state.themeCrop.scaleX,
            bottom: existingRect.bottom / state.themeCrop.scaleY
          }
        : {
            left: imageRect.width * 0.15,
            top: imageRect.height * 0.12,
            right: imageRect.width * 0.85,
            bottom: imageRect.height * 0.88
          };
      state.themeCrop.rectPx = clampCropRect(state.themeCrop.rectPx, imageRect.width, imageRect.height);
      syncThemeCropSelectionUi();
      setStatus("theme-crop-status", "拖动选区或四角控制点以调整裁剪范围", "");
    };
    image.src = sourceUrl;
    selection.hidden = true;
    if (!dialog.open) dialog.showModal();
    requestAnimationFrame(applyLoadedState);
  }

  function applyThemeCropRectFromDialog() {
    const theme = currentThemeEntry();
    const rect = state.themeCrop.rectPx;
    if (!theme?.backgroundImageObject || !rect) return;
    const cropRect = {
      left: Math.round(rect.left * state.themeCrop.scaleX),
      top: Math.round(rect.top * state.themeCrop.scaleY),
      right: Math.round(rect.right * state.themeCrop.scaleX),
      bottom: Math.round(rect.bottom * state.themeCrop.scaleY)
    };
    updateCurrentThemeBackgroundSpec({
      cropRect,
      imageWidthHint: state.themeCrop.imageWidth,
      imageHeightHint: state.themeCrop.imageHeight
    }, "背景裁剪已更新");
    el("theme-crop-dialog").close();
  }

  function installThemeCropInteractions() {
    const stage = el("theme-crop-stage");
    const selection = el("theme-crop-selection");
    const image = el("theme-crop-image");
    if (!stage || !selection || !image || stage.dataset.cropBound === "1") return;
    stage.dataset.cropBound = "1";

    const pickMode = (target) => {
      if (target.classList.contains("handle-nw")) return "nw";
      if (target.classList.contains("handle-ne")) return "ne";
      if (target.classList.contains("handle-sw")) return "sw";
      if (target.classList.contains("handle-se")) return "se";
      if (target === selection) return "move";
      return "new";
    };

    stage.addEventListener("pointerdown", (ev) => {
      if (!image.src) return;
      const imageRect = image.getBoundingClientRect();
      const x = ev.clientX - imageRect.left;
      const y = ev.clientY - imageRect.top;
      if (x < 0 || y < 0 || x > imageRect.width || y > imageRect.height) return;
      state.themeCrop.pointerId = ev.pointerId;
      state.themeCrop.dragMode = pickMode(ev.target);
      state.themeCrop.startX = x;
      state.themeCrop.startY = y;
      state.themeCrop.startRect = state.themeCrop.rectPx ? { ...state.themeCrop.rectPx } : null;
      if (state.themeCrop.dragMode === "new" || !state.themeCrop.startRect) {
        state.themeCrop.dragMode = "new";
        state.themeCrop.startRect = { left: x, top: y, right: x, bottom: y };
        state.themeCrop.rectPx = { ...state.themeCrop.startRect };
        syncThemeCropSelectionUi();
      }
      stage.setPointerCapture(ev.pointerId);
      ev.preventDefault();
    });

    stage.addEventListener("pointermove", (ev) => {
      if (state.themeCrop.pointerId !== ev.pointerId || !state.themeCrop.startRect) return;
      const imageRect = image.getBoundingClientRect();
      const x = Math.max(0, Math.min(imageRect.width, ev.clientX - imageRect.left));
      const y = Math.max(0, Math.min(imageRect.height, ev.clientY - imageRect.top));
      const dx = x - state.themeCrop.startX;
      const dy = y - state.themeCrop.startY;
      const start = state.themeCrop.startRect;
      let next = { ...start };
      switch (state.themeCrop.dragMode) {
        case "move":
          next = {
            left: start.left + dx,
            top: start.top + dy,
            right: start.right + dx,
            bottom: start.bottom + dy
          };
          break;
        case "nw":
          next.left += dx;
          next.top += dy;
          break;
        case "ne":
          next.right += dx;
          next.top += dy;
          break;
        case "sw":
          next.left += dx;
          next.bottom += dy;
          break;
        case "se":
          next.right += dx;
          next.bottom += dy;
          break;
        case "new":
        default:
          next = {
            left: Math.min(state.themeCrop.startX, x),
            top: Math.min(state.themeCrop.startY, y),
            right: Math.max(state.themeCrop.startX, x),
            bottom: Math.max(state.themeCrop.startY, y)
          };
          break;
      }
      if (state.themeCrop.dragMode === "move") {
        const width = next.right - next.left;
        const height = next.bottom - next.top;
        next.left = Math.max(0, Math.min(imageRect.width - width, next.left));
        next.top = Math.max(0, Math.min(imageRect.height - height, next.top));
        next.right = next.left + width;
        next.bottom = next.top + height;
      } else {
        if (next.right - next.left < 12) {
          if (state.themeCrop.dragMode === "nw" || state.themeCrop.dragMode === "sw") {
            next.left = next.right - 12;
          } else {
            next.right = next.left + 12;
          }
        }
        if (next.bottom - next.top < 12) {
          if (state.themeCrop.dragMode === "nw" || state.themeCrop.dragMode === "ne") {
            next.top = next.bottom - 12;
          } else {
            next.bottom = next.top + 12;
          }
        }
      }
      state.themeCrop.rectPx = clampCropRect(next, imageRect.width, imageRect.height);
      syncThemeCropSelectionUi();
      ev.preventDefault();
    });

    const finish = () => {
      state.themeCrop.pointerId = null;
      state.themeCrop.dragMode = "";
      state.themeCrop.startRect = null;
    };
    stage.addEventListener("pointerup", finish);
    stage.addEventListener("pointercancel", finish);
    stage.addEventListener("lostpointercapture", finish);
  }

  function renderThemeBackgroundEditor() {
    const theme = currentThemeEntry();
    const card = el("theme-background-card");
    if (!card) return;
    const editable = !!theme && !theme.builtin;
    card.hidden = !editable;
    if (!editable) return;
    const spec = theme.backgroundImageObject;
    const sourceUrl = theme.backgroundImage || resolveThemeAssetUrl(spec);
    const preview = el("theme-background-preview");
    const meta = el("theme-background-meta");
    const brightnessInput = el("theme-background-brightness");
    const brightnessValue = el("theme-background-brightness-value");
    const blurInput = el("theme-background-blur");
    const blurValue = el("theme-background-blur-value");
    const rotationInput = el("theme-background-rotation");
    const cropInput = el("theme-background-crop-rect");
    const hasBackground = !!sourceUrl && !!spec;
    if (preview) {
      preview.innerHTML = "";
      preview.classList.toggle("empty", !hasBackground);
      if (hasBackground) {
        const image = document.createElement("div");
        image.className = "theme-background-preview-image";
        const style = buildThemeBackgroundImageLayerCss(theme);
        Object.assign(image.style, style);
        image.style.backgroundRepeat = "no-repeat";
        preview.appendChild(image);
      } else {
        preview.textContent = "未设置背景图片";
      }
    }
    if (meta) {
      meta.textContent = hasBackground
        ? `${spec.croppedFilePath || spec.srcFilePath || "背景图片"}`
        : "导入图片后可编辑亮度、模糊和旋转参数";
      meta.className = "status";
    }
    if (brightnessInput) {
      brightnessInput.disabled = !hasBackground;
      brightnessInput.value = String(themeBackgroundBrightness(spec));
    }
    if (brightnessValue) brightnessValue.textContent = `${themeBackgroundBrightness(spec)}%`;
    if (blurInput) {
      blurInput.disabled = !hasBackground;
      blurInput.value = String(themeBackgroundBlurRadius(spec));
    }
    if (blurValue) blurValue.textContent = themeBackgroundBlurRadius(spec) === 0 ? "无" : String(themeBackgroundBlurRadius(spec));
    if (rotationInput) {
      rotationInput.disabled = !hasBackground;
      rotationInput.value = String(themeBackgroundRotation(spec));
    }
    if (cropInput) {
      cropInput.disabled = !hasBackground;
      const cropRect = rectFromThemeCropRect(spec?.cropRect);
      cropInput.value = cropRect ? `${cropRect.left},${cropRect.top} - ${cropRect.right},${cropRect.bottom}` : "";
    }
  }

  function updateCurrentThemeBackgroundSpec(patch, message = "图片主题参数已更新") {
    const theme = currentThemeEntry();
    if (!theme || theme.builtin || !theme.backgroundImageObject) return;
    const nextSpec = normalizeThemeBackgroundImageObject({
      ...theme.backgroundImageObject,
      ...patch
    });
    if (!nextSpec) return;
    theme.backgroundImageObject = nextSpec;
    renderThemeBackgroundEditor();
    renderThemeList();
    syncThemeJsonFromState();
    syncLayoutUiFromState();
    setStatus("theme-editor-status", message, "ok");
  }

  function registerThemeAssetPath(path, url) {
    if (!path || !url) return;
    const normalized = String(path).replace(/\\/g, "/");
    state.themeAssetUrlByPath.set(normalized, url);
    const base = normalized.split("/").pop();
    if (base) state.themeAssetUrlByPath.set(base, url);
  }

  function registerThemeAssetForBackground(spec, url) {
    if (!spec || !url) return;
    registerThemeAssetPath(spec.croppedFilePath, url);
    registerThemeAssetPath(spec.srcFilePath, url);
  }

  function themeDraftAssetIds(theme) {
    return [draftBackgroundAssetId(theme), ...Object.values(theme?.themeArchive?.assets || {})].filter(Boolean);
  }

  function draftBackgroundAssetId(theme) {
    if (!theme.backgroundImageObject && !theme.backgroundImage) return "";
    return state.draftAssetIdByUrl.get(theme.backgroundImage) || (theme.backgroundImage ? "" : theme.backgroundAssetId || "");
  }

  function collectRetainedDraftAssetIds() {
    const ids = new Set(state.themeCatalog.flatMap(themeDraftAssetIds));
    const snapshots = [...history.undoStack, ...history.redoStack];
    try { snapshots.push(localStorage.getItem(DRAFT_KEY)); } catch (_) {}
    snapshots.forEach((raw) => {
      try { JSON.parse(raw)?.themes?.forEach((t) => themeDraftAssetIds(t).forEach((id) => ids.add(id))); } catch (_) {}
    });
    // 多张图片同时保存时，新资源也不能被另一笔事务清理。
    state.draftAssetById.forEach((asset, id) => { if (asset.pending) ids.add(id); });
    return [...ids];
  }

  function registerDraftBackgroundAsset(url, blob, kind = "background") {
    if (state.draftAssetIdByUrl.has(url)) return;
    const id = generateUuidString();
    const asset = { url, pending: true, error: "" };
    state.draftAssetIdByUrl.set(url, id);
    state.draftAssetById.set(id, asset);
    updateDraftSaveStatus();
    const save = kind === "theme-resource" ? window.F5aDraftAssets.saveThemeResource : window.F5aDraftAssets.save;
    Promise.resolve().then(() => save(id, blob, collectRetainedDraftAssetIds())).then(() => {
      asset.pending = false;
      // 启动读取期间不覆盖磁盘草稿；启动完成后保存当前文档。
      if (history.started) saveDraftNow();
    }).catch((error) => {
      asset.pending = false;
      asset.error = error.message || "浏览器禁止图片存储";
      updateDraftSaveStatus();
    });
  }

  function updateDraftSaveStatus() {
    const assets = state.themeCatalog.flatMap(themeDraftAssetIds).map((id) => state.draftAssetById.get(id));
    const failed = assets.find((asset) => !asset || asset.error);
    const missingImage = state.themeCatalog.some((theme) => theme.backgroundImageObject && !theme.backgroundImage && !resolveThemeAssetUrl(theme.backgroundImageObject));
    if (assets.some((asset) => asset?.pending)) {
      setStatus("draft-save-status", "正在保存主题资源，请稍候再关闭页面", "");
    } else if (failed || missingImage || assets.some((asset) => !asset)) {
      setStatus("draft-save-status", `主题资源草稿未保存：${failed?.error || "资源缺失，请重新导入"}。请及时导出完整包`, "err");
    } else {
      setStatus("draft-save-status", "浏览器草稿已保存", "ok");
    }
  }

  function resolveThemeAssetUrl(spec) {
    if (!spec) return "";
    const candidates = [spec.croppedFilePath, spec.srcFilePath]
      .filter((v) => typeof v === "string" && v.trim())
      .flatMap((v) => {
        const normalized = v.replace(/\\/g, "/");
        return [normalized, normalized.split("/").pop()];
      })
      .filter(Boolean);
    for (const key of candidates) {
      const url = state.themeAssetUrlByPath.get(key);
      if (url) return url;
    }
    return "";
  }

  function normalizeImportedThemePayload(rawPayload) {
    const payload = rawPayload && typeof rawPayload === "object" ? rawPayload : {};
    let themeRaw = payload;
    if (payload && Object.prototype.hasOwnProperty.call(payload, "theme")) {
      if (typeof payload.theme === "string") {
        themeRaw = JSON.parse(payload.theme);
      } else if (payload.theme && typeof payload.theme === "object") {
        themeRaw = payload.theme;
      }
    }
    if (!themeRaw || typeof themeRaw !== "object" || Array.isArray(themeRaw)) throw new Error("主题必须是 JSON 对象");
    const themeObj = themeRaw;
    const nestedColors = themeObj.colors && typeof themeObj.colors === "object" && !Array.isArray(themeObj.colors);
    const colorsSource = { ...(nestedColors ? themeObj.colors : themeObj) };
    // 当前网页的 colors 包装已经是 2.1 形态。App 的扁平主题未带版本时,
    // CustomThemeSerializer 按 1.0 依次迁移到 2.0、2.1。
    const version = String(themeObj.version ?? (nestedColors ? APP_THEME_VERSION : "1.0"));
    if (!["1.0", "2.0", APP_THEME_VERSION].includes(version)) throw new Error(`不支持的主题版本：${version}`);
    const requiredColor = (field) => {
      if (!Object.prototype.hasOwnProperty.call(colorsSource, field)) throw new Error(`旧版主题缺少 ${field}`);
      return colorsSource[field];
    };
    if (version === "1.0") {
      // Kotlin 的 get("backgroundImage") != null 判断的是字段存在性,
      // 因此显式的 JSON null 也沿用带图片的旧版弹出框回退规则。
      colorsSource.popupBackgroundColor = Object.prototype.hasOwnProperty.call(themeObj, "backgroundImage")
        ? builtinThemePresets.find((preset) => preset.name === (themeObj.isDark ? "PixelDark" : "PixelLight")).colors.popupBackgroundColor
        : requiredColor("barColor");
      colorsSource.popupTextColor = requiredColor("keyTextColor");
      colorsSource.genericActiveBackgroundColor = requiredColor("accentKeyBackgroundColor");
      colorsSource.genericActiveForegroundColor = requiredColor("accentKeyTextColor");
    }
    if (version !== APP_THEME_VERSION) {
      colorsSource.candidateTextColor = requiredColor("keyTextColor");
      colorsSource.candidateLabelColor = requiredColor("keyTextColor");
      colorsSource.candidateCommentColor = requiredColor("altKeyTextColor");
    }
    const themeName = typeof themeObj.name === "string" && themeObj.name.trim() ? themeObj.name.trim() : "Imported Theme";
    // 保留真正的图片引用。App 的 ZIP 导出是文件名,持久化定义是相对目录;
    // 强行添加主题名前缀会让本来精确的 ZIP 路径失效。
    return {
      name: themeName,
      isDark: !!themeObj.isDark,
      themeFields: extractThemeFields(themeObj),
      colors: normalizeThemeColors(nestedColors ? colorsSource : Object.fromEntries(
        [...themeColorTokens, ...Object.keys(themeOptionalColorLabels), "waterRippleColor"]
          .filter((key) => Object.prototype.hasOwnProperty.call(colorsSource, key)).map((key) => [key, colorsSource[key]]))),
      backgroundImage: typeof themeObj.backgroundImage === "string" ? themeObj.backgroundImage : "",
      backgroundImageObject: normalizeThemeBackgroundImageObject(themeObj.backgroundImage)
    };
  }

  function addImportedThemeEntry(themeData, sourceLabel = "已导入主题") {
    const sources = themeData.bundleThemes || [themeData];
    const occupied = new Set(state.themeCatalog.map((item) => item.name));
    const imported = sources.map((source) => {
      const base = source.name || "Imported Theme";
      let name = base;
      let index = 2;
      while (occupied.has(name)) name = base + " (" + index++ + ")";
      occupied.add(name);
      return {
        ...copyThemeCompatibilityState(source),
        id: "custom-" + generateUuidString(), name, builtin: false, isDark: !!source.isDark,
        colors: normalizeThemeColors(source.colors),
        backgroundImage: typeof source.backgroundImage === "string" ? source.backgroundImage : "",
        backgroundImageObject: source.backgroundImageObject ? deepClone(source.backgroundImageObject) : null
      };
    });
    imported.forEach((theme) => registerThemeAssetForBackground(theme.backgroundImageObject, theme.backgroundImage));
    state.themeCatalog.unshift(...imported);
    state.selectedThemeId = imported[0].id;
    renderThemeList();
    renderThemeEditor();
    syncThemeJsonFromState();
    syncLayoutUiFromState();
    setStatus("theme-editor-status", sourceLabel + "：" + imported.map((item) => item.name).join("、"), "ok");
    return imported[0];
  }

  function renderThemeSupplementPreview() {
    const leftRoot = el("theme-preview-extra-left");
    const rightRoot = el("theme-preview-extra-right");
    const mobileRoot = el("theme-preview-extra-mobile");
    if (!leftRoot && !rightRoot && !mobileRoot) return;
    const buildBackgroundItem = (label, value, tokenColor) => {
      const bg = argbToCss(tokenColor);
      const text = contrastTextForBackground(tokenColor);
      return `<div class="theme-preview-extra-item" style="background:${escapeAttr(bg)};color:${escapeAttr(text)}"><span class="label">${escapeHtml(label)}</span><span class="value">${escapeHtml(value)}</span></div>`;
    };
    const buildForegroundItem = (label, value, tokenColor) => {
      const fg = argbToCss(tokenColor);
      const bg = contrastBackgroundForForeground(tokenColor);
      return `<div class="theme-preview-extra-item is-foreground-tone" style="background:${escapeAttr(bg)};color:${escapeAttr(fg)}"><span class="label">${escapeHtml(label)}</span><span class="value">${escapeHtml(value)}</span></div>`;
    };
    const items = [
      buildBackgroundItem("页面底色", "Background", resolveThemeTokenColor("backgroundColor")),
      buildBackgroundItem("工具栏", "Toolbar", resolveThemeTokenColor("barColor")),
      buildForegroundItem("候选文字", "Candidate", resolveThemeTokenColor("candidateTextColor")),
      buildForegroundItem("候选标签", "Label", resolveThemeTokenColor("candidateLabelColor")),
      buildForegroundItem("候选注释", "Comment", resolveThemeTokenColor("candidateCommentColor")),
      buildForegroundItem("弹出文字", "Popup", resolveThemeTokenColor("popupTextColor")),
      buildBackgroundItem("剪贴板项", "Clipboard", resolveThemeTokenColor("clipboardEntryColor")),
      buildBackgroundItem("激活态", "Active", resolveThemeTokenColor("genericActiveBackgroundColor"))
    ];
    const surfaces = currentThemeEntry()?.themeFields?.surfaceImages || {};
    const skinSamples = ["PREEDIT", "CANDIDATE", "CANDIDATE_HIGHLIGHT"].some(slot => surfaces[slot])
      ? '<div class="theme-skin-samples"><span class="hint">贴图样例：编码、候选与选中</span>' + [
          ["PREEDIT", "ni hao", "keyTextColor", false],
          ["CANDIDATE", "你好 · 你号 · 拟好", "candidateTextColor", false],
          ["CANDIDATE", "你好", "genericActiveForegroundColor", true]
        ].map(([role, label, token, selected]) => '<div class="theme-skin-sample" data-theme-sample="' + role +
          '" data-selected="' + selected + '" style="background:' + argbToCss(resolveThemeTokenColor(selected ? "genericActiveBackgroundColor" : "barColor")) +
          ';color:' + argbToCss(resolveThemeTokenColor(token)) + '">' + label + '</div>').join("") + '</div>' : '';
    if (leftRoot) leftRoot.innerHTML = items.slice(0, 4).join("") + skinSamples;
    if (rightRoot) rightRoot.innerHTML = items.slice(4, 8).join("");
    if (mobileRoot) mobileRoot.innerHTML = items.join("") + skinSamples;
    requestAnimationFrame(() => {
      balanceThemeSideHeights();
      syncPreviewBlurMaskGeometry();
    });
  }

  function normalizePopupEntries(raw) {
    const api = window.F5aPopupProfiles;
    if (!api) throw new Error("弹出字符 profile 模块未加载");
    return api.normalize(raw);
  }

  function popupEditorContext() {
    const api = window.F5aPopupProfiles;
    const document = normalizePopupEntries(state.popupEntries);
    const profile = api.selectedProfile(document);
    const profiles = api.profileNames(document);
    const selectedProfile = profiles.includes(profile) ? profile : profiles[0] || "default";
    const schemas = api.schemaNames(document, selectedProfile);
    const selectedSchema = schemas.includes(state.popupEditorSchema) ? state.popupEditorSchema : schemas.includes("default") ? "default" : schemas[0] || "default";
    state.popupEditorSchema = selectedSchema;
    return { api, document, profile: selectedProfile, schema: selectedSchema, shifted: state.popupEditorShifted === true };
  }

  function popupVisibleEntries() {
    const context = popupEditorContext();
    return context.api.entries(context.document, context.schema, context.shifted, context.profile);
  }

  function replacePopupVisibleEntries(entries) {
    const context = popupEditorContext();
    state.popupEntries = normalizePopupEntries(context.api.replaceEntries(
      context.document, context.schema, context.shifted, entries, context.profile
    ));
  }

  function popupCandidateLabel(candidate) {
    if (typeof candidate === "string") return candidate;
    if (!candidate || typeof candidate !== "object" || Array.isArray(candidate)) return "无效候选";
    if (typeof candidate.text === "string") return candidate.text;
    if (typeof candidate.ref === "string") return `引用：${candidate.ref}`;
    if (typeof candidate.macro === "string") return `宏：${candidate.macro}`;
    if (Array.isArray(candidate.macro)) return `宏动作（${candidate.macro.length} 步）`;
    if (Array.isArray(candidate.actions)) return `动作（${candidate.actions.length} 项）`;
    if (candidate.action != null) return `动作：${String(candidate.action)}`;
    return candidate.type ? `${candidate.type} 候选` : "动作候选";
  }

  function parsePopupCandidateInput(raw, existing) {
    const value = raw.trim();
    if (!raw.length) throw new Error("候选字符不能为空");
    if (existing && typeof existing === "object") {
      const parsed = JSON.parse(value);
      if (!parsed || typeof parsed !== "object" || Array.isArray(parsed)) throw new Error("候选对象必须是 JSON 对象");
      return parsed;
    }
    if (value.startsWith("{")) {
      try {
        const parsed = JSON.parse(value);
        if (parsed && typeof parsed === "object" && !Array.isArray(parsed)) return parsed;
      } catch (_) {}
    }
    return raw;
  }

  function renderPopupProfileControls() {
    const context = popupEditorContext();
    const profileSelect = el("popup-profile-select");
    const schemaSelect = el("popup-schema-select");
    const stateSelect = el("popup-state-select");
    if (profileSelect) {
      profileSelect.innerHTML = context.api.profileNames(context.document).map((name) => `<option value="${escapeAttr(name)}">${escapeHtml(name)}</option>`).join("");
      profileSelect.value = context.profile;
    }
    if (schemaSelect) {
      schemaSelect.innerHTML = context.api.schemaNames(context.document, context.profile).map((name) => `<option value="${escapeAttr(name)}">${escapeHtml(name)}</option>`).join("");
      schemaSelect.value = context.schema;
    }
    if (stateSelect) stateSelect.value = context.shifted ? "shifted" : "normal";
    const deleteProfile = el("popup-profile-delete");
    const deleteSchema = el("popup-schema-delete");
    if (deleteProfile) deleteProfile.disabled = !context.document.profiles || Object.keys(context.document.profiles).length <= 1;
    if (deleteSchema) deleteSchema.disabled = context.api.schemaNames(context.document, context.profile).length <= 1;
  }

  function serializePopupEntries() {
    return deepClone(normalizePopupEntries(state.popupEntries));
  }

  function stringifyPopupEntriesForEditor(entries) {
    const normalized = normalizePopupEntries(entries);
    if (Object.prototype.hasOwnProperty.call(normalized, "profiles") || Object.prototype.hasOwnProperty.call(normalized, "schemas") || Object.values(normalized).some((value) => !Array.isArray(value))) {
      return JSON.stringify(normalized, null, 2);
    }
    const list = Object.entries(normalized);
    if (!list.length) return "{}";
    const lines = ["{"];
    list.forEach(([key, values], index) => {
      const comma = index < list.length - 1 ? "," : "";
      const serializedValues = values.map((value) => JSON.stringify(value)).join(", ");
      lines.push(`  ${JSON.stringify(key)}: [${serializedValues}]${comma}`);
    });
    lines.push("}");
    return lines.join("\n");
  }

  function popupHasChanges() {
    return JSON.stringify(serializePopupEntries()) !== JSON.stringify(normalizePopupEntries(state.initialPopupEntries));
  }

  function getPopupJsonText() {
    return state.popupJsonEditor?.state.doc.toString() ?? (el("popup-json")?.value ?? "");
  }

  function setPopupJsonText(text) {
    const editor = state.popupJsonEditor;
    if (editor) {
      editor.dispatch({
        changes: { from: 0, to: editor.state.doc.length, insert: text }
      });
      return;
    }
    const textarea = el("popup-json");
    if (textarea) textarea.value = text;
  }

  function syncPopupJsonFromState() {
    scheduleHistoryCommit();
    state.suppressPopupJsonInput = true;
    setPopupJsonText(`${stringifyPopupEntriesForEditor(serializePopupEntries())}\n`);
    state.suppressPopupJsonInput = false;
    setStatus("popup-json-status", "JSON 已同步", "ok");
    updatePopupQrUi();
  }

  function applyPopupJsonEditorInput() {
    if (state.suppressPopupJsonInput) return;
    scheduleJsonCheck("popup");
    try {
      const parsed = normalizePopupEntries(JSON.parse(getPopupJsonText() || "{}"));
      state.popupEntries = parsed;
      scheduleHistoryCommit();
      renderPopupEditor();
      updatePopupQrUi();
      setStatus("popup-json-status", "JSON 合法，已实时应用；profile、schema 与候选对象均保留", "ok");
    } catch (e) {
      setStatus("popup-json-status", `JSON 无效：${e.message}`, "err");
    }
  }

  function movePopupCandidate(key, fromIndex, toIndex) {
    const visible = popupVisibleEntries();
    const values = visible[key];
    if (!Array.isArray(values)) return false;
    if (fromIndex === toIndex) return false;
    if (fromIndex < 0 || fromIndex >= values.length) return false;
    let insertIndex = toIndex;
    if (insertIndex < 0) insertIndex = 0;
    if (insertIndex > values.length) insertIndex = values.length;
    const [moved] = values.splice(fromIndex, 1);
    if (fromIndex < insertIndex) insertIndex -= 1;
    if (insertIndex < 0) insertIndex = 0;
    if (insertIndex > values.length) insertIndex = values.length;
    values.splice(insertIndex, 0, moved);
    replacePopupVisibleEntries(visible);
    return true;
  }

  function previewMovePopupCandidate(key, toIndex) {
    const drag = state.popupCandidateDrag;
    if (!drag || drag.key !== key) return false;
    const moved = movePopupCandidate(key, drag.index, toIndex);
    if (!moved) return false;
    let nextIndex = Math.max(0, Math.min(toIndex, popupVisibleEntries()[key]?.length ?? 0));
    if (drag.index < nextIndex) nextIndex -= 1;
    state.popupCandidateDrag = { key, index: Math.max(0, nextIndex) };
    state.popupCandidateDragMoved = true;
    renderPopupEditor();
    return true;
  }

  function popupCandidateInsertionIndexFromPointer(key, clientX, clientY) {
    const wraps = Array.from(document.querySelectorAll(".popup-entry-values"));
    const wrap = wraps.find((node) => node.dataset.popupKey === key);
    if (!wrap) return null;
    const chips = Array.from(wrap.querySelectorAll(".popup-chip"));
    if (!chips.length) return 0;
    let bestIndex = chips.length;
    let bestDistance = Number.POSITIVE_INFINITY;
    chips.forEach((chip, index) => {
      const rect = chip.getBoundingClientRect();
      const centerX = rect.left + rect.width / 2;
      const centerY = rect.top + rect.height / 2;
      const dx = centerX - clientX;
      const dy = centerY - clientY;
      const distance = dx * dx + dy * dy;
      if (distance >= bestDistance) return;
      bestDistance = distance;
      bestIndex = clientX > centerX ? index + 1 : index;
    });
    return bestIndex;
  }

  function clearPopupPointerDragHoldTimer() {
    if (state.popupPointerDragHoldTimer != null) {
      clearTimeout(state.popupPointerDragHoldTimer);
      state.popupPointerDragHoldTimer = null;
    }
  }

  function resetPopupPointerDragState() {
    clearPopupPointerDragHoldTimer();
    state.popupPointerDragPointerId = null;
    state.popupPointerDragActive = false;
    state.popupPointerDragStartX = 0;
    state.popupPointerDragStartY = 0;
    state.popupPointerDragNode = null;
    state.popupPointerDragSource = null;
  }

  function abortPopupPointerDrag(pointerId = null) {
    const dragNode = state.popupPointerDragNode;
    resetPopupPointerDragState();
    if (dragNode && pointerId != null) {
      try {
        dragNode.releasePointerCapture(pointerId);
      } catch (_) {}
    }
  }

  function renderPopupEditor() {
    const root = el("popup-entry-list");
    if (!root) return;
    renderPopupProfileControls();
    const context = popupEditorContext();
    const entries = Object.entries(popupVisibleEntries());
    if (!entries.length) {
      root.innerHTML = `<div class="status">暂无弹出字符映射；此方案和状态将按手机规则继承。点击“新增映射”可覆盖；空候选表示禁用。</div>`;
      return;
    }
    root.innerHTML = "";
    entries.forEach(([key, values]) => {
      const stateValue = context.api.getTable(context.document, context.schema, context.profile)?.[key];
      const explicitNull = stateValue && typeof stateValue === "object" && !Array.isArray(stateValue) && stateValue[context.shifted ? "shifted" : "normal"] === null;
      const row = document.createElement("div");
      row.className = "popup-entry-row" + (explicitNull ? " popup-entry-disabled" : "");
      row.innerHTML = `
        <button type="button" class="popup-entry-key" data-action="rename">${escapeHtml(key)}</button>
        <div class="popup-entry-values"></div>
        <button type="button" class="popup-chip popup-chip-add popup-entry-add" data-action="add-candidate">+</button>
        <div class="popup-entry-actions">
          <button type="button" data-action="inherit" title="移除当前状态，按手机回退顺序继承">继承</button>
          <button type="button" data-action="disable" title="保留空数组，禁用此状态的弹出菜单">禁用</button>
          <button type="button" class="popup-entry-delete" data-action="delete" title="删除本方案下该键的普通与 Shift 映射">🗑</button>
        </div>
      `;
      const valuesWrap = row.querySelector(".popup-entry-values");
      valuesWrap.dataset.popupKey = key;
      values.forEach((value, index) => {
        const chip = document.createElement("button");
        let popupTapPointerId = null;
        let popupTapStartX = 0;
        let popupTapStartY = 0;
        chip.type = "button";
        chip.className = "popup-chip";
        chip.dataset.popupIndex = String(index);
        if (state.popupCandidateDrag?.key === key && state.popupCandidateDrag?.index === index) {
          chip.classList.add("dragging");
        }
        chip.textContent = popupCandidateLabel(value);
        chip.title = typeof value === "string" ? "点击编辑文字，右键删除" : "点击编辑候选 JSON，右键删除";
        if (typeof value !== "string") chip.classList.add("popup-chip-object");
        chip.draggable = true;
        const openPopupCandidateEditor = () => {
          const initial = typeof value === "string" ? value : JSON.stringify(value, null, 2);
          const next = prompt(`编辑「${key}」候选（对象请填写 JSON）`, initial);
          if (next == null) return;
          try {
            const visible = popupVisibleEntries();
            visible[key][index] = parsePopupCandidateInput(next, value);
            replacePopupVisibleEntries(visible);
            renderPopupEditor();
            syncPopupJsonFromState();
            setStatus("popup-editor-status", `已更新 ${key} 的候选`, "ok");
          } catch (error) {
            setStatus("popup-editor-status", `候选无效：${error.message}`, "err");
          }
        };
        chip.addEventListener("click", (ev) => {
          if (state.popupConsumeNextNativeClick) {
            state.popupConsumeNextNativeClick = false;
            return;
          }
          if (Date.now() < state.popupChipNativeClickSuppressedUntil) return;
          if (!isStrictElementClick(ev, chip)) return;
          if (Date.now() < state.popupChipClickSuppressedUntil) return;
          openPopupCandidateEditor();
        });
        chip.addEventListener("contextmenu", (ev) => {
          ev.preventDefault();
          if (!confirm(`删除「${popupCandidateLabel(value)}」候选？`)) return;
          const visible = popupVisibleEntries();
          visible[key].splice(index, 1);
          replacePopupVisibleEntries(visible);
          renderPopupEditor();
          syncPopupJsonFromState();
          setStatus("popup-editor-status", `已删除 ${key} 的候选字符`, "ok");
        });
        chip.addEventListener("dragstart", (ev) => {
          state.popupCandidateDrag = { key, index };
          state.popupCandidateDragMoved = false;
          if (ev.dataTransfer) {
            ev.dataTransfer.effectAllowed = "move";
            ev.dataTransfer.setData("text/plain", `${key}:${index}`);
          }
        });
        chip.addEventListener("dragend", () => {
          state.popupCandidateDrag = null;
          if (state.popupCandidateDragMoved) {
            state.popupChipClickSuppressedUntil = Date.now() + 250;
            syncPopupJsonFromState();
            setStatus("popup-editor-status", `已调整 ${key} 的候选顺序`, "ok");
          }
          state.popupCandidateDragMoved = false;
          renderPopupEditor();
        });
        chip.addEventListener("dragover", (ev) => {
          const drag = state.popupCandidateDrag;
          if (!drag || drag.key !== key) return;
          ev.preventDefault();
          const rect = chip.getBoundingClientRect();
          const placeAfter = ev.clientX > rect.left + rect.width / 2;
          const targetIndex = index + (placeAfter ? 1 : 0);
          previewMovePopupCandidate(key, targetIndex);
        });
        chip.addEventListener("drop", (ev) => {
          const drag = state.popupCandidateDrag;
          if (!drag || drag.key !== key) return;
          ev.preventDefault();
        });
        chip.addEventListener("pointerdown", (ev) => {
          if (ev.button !== 0 || ev.pointerType === "mouse") return;
          state.popupChipNativeClickSuppressedUntil = Date.now() + 700;
          popupTapPointerId = ev.pointerId;
          popupTapStartX = ev.clientX;
          popupTapStartY = ev.clientY;
          resetPopupPointerDragState();
          state.popupPointerDragPointerId = ev.pointerId;
          state.popupPointerDragStartX = ev.clientX;
          state.popupPointerDragStartY = ev.clientY;
          state.popupPointerDragNode = chip;
          state.popupPointerDragSource = { key, index };
          try {
            chip.setPointerCapture(ev.pointerId);
          } catch (_) {}
          state.popupPointerDragHoldTimer = setTimeout(() => {
            if (state.popupPointerDragPointerId !== ev.pointerId || !state.popupPointerDragSource) return;
            state.popupCandidateDrag = {
              key: state.popupPointerDragSource.key,
              index: state.popupPointerDragSource.index
            };
            state.popupCandidateDragMoved = false;
            state.popupPointerDragActive = true;
            renderPopupEditor();
          }, 120);
        });
        chip.addEventListener("pointerup", (ev) => {
          if (ev.pointerType === "mouse") return;
          if (popupTapPointerId !== ev.pointerId) return;
          popupTapPointerId = null;
          if (state.popupPointerDragActive) return;
          const dx = Math.abs(ev.clientX - popupTapStartX);
          const dy = Math.abs(ev.clientY - popupTapStartY);
          if (dx > 8 || dy > 8) return;
          if (!isPointInsideElement(ev.clientX, ev.clientY, chip)) return;
          if (Date.now() < state.popupChipClickSuppressedUntil) return;
          state.popupConsumeNextNativeClick = true;
          openPopupCandidateEditor();
        });
        chip.addEventListener("pointercancel", (ev) => {
          if (popupTapPointerId !== ev.pointerId) return;
          popupTapPointerId = null;
        });
        valuesWrap.appendChild(chip);
      });
      const addChip = row.querySelector('[data-action="add-candidate"]');
      addChip.addEventListener("click", () => {
        const next = prompt(`添加「${key}」的候选；普通文本直接输入，对象请粘贴 JSON`);
        if (next == null) return;
        try {
          const visible = popupVisibleEntries();
          visible[key].push(parsePopupCandidateInput(next));
          replacePopupVisibleEntries(visible);
          renderPopupEditor();
          syncPopupJsonFromState();
          setStatus("popup-editor-status", `已添加 ${key} 的候选`, "ok");
        } catch (error) {
          setStatus("popup-editor-status", `候选无效：${error.message}`, "err");
        }
      });
      addChip.addEventListener("dragover", (ev) => {
        const drag = state.popupCandidateDrag;
        if (!drag || drag.key !== key) return;
        ev.preventDefault();
        previewMovePopupCandidate(key, popupVisibleEntries()[key]?.length ?? 0);
      });
      addChip.addEventListener("drop", (ev) => {
        const drag = state.popupCandidateDrag;
        if (!drag || drag.key !== key) return;
        ev.preventDefault();
      });
      row.querySelector('[data-action="rename"]').addEventListener("click", () => {
        const next = prompt("编辑映射键名", key);
        if (next == null) return;
        const normalized = next.trim();
        if (!normalized || normalized === key) return;
        const context = popupEditorContext();
        const table = context.api.getTable(context.document, context.schema, context.profile) || {};
        if (Object.prototype.hasOwnProperty.call(table, normalized)) {
          setStatus("popup-editor-status", `键名已存在：${normalized}`, "err");
          return;
        }
        state.popupEntries = normalizePopupEntries(context.api.renameKey(context.document, context.schema, key, normalized, context.profile));
        renderPopupEditor();
        syncPopupJsonFromState();
        setStatus("popup-editor-status", `已重命名映射：${key} → ${normalized}`, "ok");
      });
      row.querySelector('[data-action="delete"]').addEventListener("click", () => {
        if (!confirm(`删除映射「${key}」？`)) return;
        const context = popupEditorContext();
        state.popupEntries = normalizePopupEntries(context.api.removeKey(context.document, context.schema, key, context.profile));
        renderPopupEditor();
        syncPopupJsonFromState();
        setStatus("popup-editor-status", `已删除映射：${key}`, "ok");
      });
      for (const action of ["inherit", "disable"]) {
        row.querySelector(`[data-action="${action}"]`).addEventListener("click", () => {
          const visible = popupVisibleEntries();
          if (action === "inherit") delete visible[key]; else visible[key] = [];
          replacePopupVisibleEntries(visible);
          renderPopupEditor(); syncPopupJsonFromState();
          setStatus("popup-editor-status", `${key}：当前状态已${action === "inherit" ? "恢复继承" : "禁用"}`, "ok");
        });
      }
      root.appendChild(row);
    });
    syncPopupJsonHeight();
  }

  function initPopupTab() {
    document.addEventListener("click", event => {
      const target = event.target.closest?.("[data-kb-tb-folder]"); if (!target) return;
      const id = target.dataset.kbTbFolder;
      const TB = window.F5aToolbarPreview;
      const button = TB.visibleButtons(toolbarPreviewButtons() || []).concat(TB.visibleButtons(toolbarPreviewStatusButtons() || TB.STATUS_BUTTONS)).find(button => button.id === id);
      if (!button?.members?.length) return;
      el("preview-toolbar-folder-title").textContent = button.label;
      el("preview-toolbar-folder-note").textContent = (button.tapFirst ? "手机点击执行首个成员，长按展开文件夹。" : "手机点击展开文件夹。") + "这里仅预览成员，不执行动作。";
      const content = el("preview-toolbar-folder-content");
      const borderEnabled = !!state.themeAppSync.borderEnabled;
      content.style.backgroundColor = resolvePreviewSurfaceColor();
      content.innerHTML = TB.renderFolder(button, { keyBorder: borderEnabled, pxPerDp: previewToolbarPxPerDp(resolvePreviewMetrics()), colors: resolveToolbarPreviewColors(), iconFor: toolbarPreviewIconFor, activeIds: resolveToolbarPreviewState().activeIds });
      const dialog = el("preview-toolbar-folder-dialog");
      dialog.showModal();
      dialog.querySelector("form").onsubmit = () => dialog.close();
    });
    el("layout-key-popup-key").addEventListener("change", setPopupKeyFromControl);
    const changeContext = (edit, message, persist = true) => {
      try {
        abortPopupPointerDrag(); state.popupCandidateDrag = null;
        const context = popupEditorContext();
        const updated = edit(context);
        if (updated) state.popupEntries = normalizePopupEntries(updated);
        renderPopupEditor();
        if (persist) syncPopupJsonFromState();
        setStatus("popup-editor-status", message, "ok");
      } catch (error) { setStatus("popup-editor-status", error.message, "err"); }
    };
    el("popup-profile-select").addEventListener("change", event => changeContext(
      c => c.api.selectProfile(c.document, event.target.value), "已切换活动弹出配置"));
    el("popup-schema-select").addEventListener("change", event => changeContext(() => {
      state.popupEditorSchema = event.target.value;
    }, "已切换编辑方案；保存保留全部方案", false));
    el("popup-state-select").addEventListener("change", event => changeContext(() => {
      state.popupEditorShifted = event.target.value === "shifted";
    }, "已切换编辑状态；另一状态保持原样", false));
    el("popup-profile-add").addEventListener("click", () => {
      const name = prompt("输入新配置名称"); if (name == null) return;
      changeContext(c => c.api.addProfile(c.document, name), "已新增并选中配置");
    });
    el("popup-profile-delete").addEventListener("click", () => {
      const c = popupEditorContext(); if (!confirm(`删除整个弹出配置「${c.profile}」？`)) return;
      changeContext(c => c.api.removeProfile(c.document, c.profile), "已删除配置");
    });
    el("popup-schema-add").addEventListener("click", () => {
      const name = prompt("输入方案 ID（需与手机上的方案 ID 一致）"); if (name == null) return;
      changeContext(c => { const result = c.api.addSchema(c.document, name, c.profile); state.popupEditorSchema = name.trim(); return result; }, "已新增方案；缺省状态继承 default");
    });
    el("popup-schema-delete").addEventListener("click", () => {
      const c = popupEditorContext(); if (!confirm(`删除方案「${c.schema}」的全部映射？`)) return;
      changeContext(c => c.api.removeSchema(c.document, c.schema, c.profile), "已删除方案映射");
    });
    el("popup-add-mapping").addEventListener("click", () => {
      const key = prompt("输入映射键名（例如 a）"); if (key == null) return;
      const name = key.trim();
      const current = popupVisibleEntries();
      if (!name || Object.prototype.hasOwnProperty.call(current, name)) {
        setStatus("popup-editor-status", "映射键名不能为空或重复", "err"); return;
      }
      const first = prompt(`输入「${name}」首个候选，对象可粘贴 JSON；留空禁用此状态`);
      if (first == null) return;
      changeContext(c => c.api.replaceEntries(c.document, c.schema, c.shifted,
        { ...current, [name]: first.length ? [parsePopupCandidateInput(first)] : [] }, c.profile), "已新增当前状态映射");
    });
    el("popup-export-json").addEventListener("click", () => {
      downloadFile("PopupPreset.json", `${prettyJson(serializePopupEntries())}\n`);
      setStatus("popup-editor-status", "已导出弹出字符 JSON", "ok");
    });
    el("popup-import-json").addEventListener("click", () => {
      const input = el("popup-import-file");
      if (!input) return;
      input.value = "";
      input.click();
    });
    el("popup-import-file").addEventListener("change", async (ev) => {
      const file = ev.target.files?.[0];
      if (!file) return;
      try {
        const parsed = normalizePopupEntries(JSON.parse(await file.text()));
        state.popupEntries = parsed;
        renderPopupEditor();
        syncPopupJsonFromState();
        setStatus("popup-editor-status", `已导入 ${Object.keys(parsed).length} 条映射`, "ok");
      } catch (e) {
        setStatus("popup-editor-status", `导入失败：${e.message}`, "err");
      } finally {
        ev.target.value = "";
      }
    });
    const popupJsonCard = el("popup-json-card");
    if (popupJsonCard) {
      if (popupJsonCard.open && !state.popupJsonEditor) {
        initPopupJsonEditor().then(() => syncPopupJsonHeight());
      } else {
        syncPopupJsonHeight();
      }
      popupJsonCard.addEventListener("toggle", () => {
        if (!popupJsonCard.open) {
          syncPopupJsonHeight();
          return;
        }
        if (!state.popupJsonEditor) {
          initPopupJsonEditor().then(() => syncPopupJsonHeight());
        } else {
          syncPopupJsonHeight();
        }
      });
      // 当左侧 popup 主卡折叠/展开时，立即同步右侧 JSON 区高度
      const popupMainCard = document.querySelector(".popup-main-card");
      if (popupMainCard) {
        popupMainCard.addEventListener("toggle", () => {
          // 彻底关闭动画：折叠时直接隐藏，展开时显示并同步高度
          const jsonCard = el("popup-json-card");
          if (!popupMainCard.open) {
            // 只让右侧 json 区高度为 0，不隐藏 details 元素本身
            if (jsonCard) {
              const editor = state.popupJsonEditor;
              if (editor) {
                editor.dom.style.height = "0px";
                editor.dom.style.maxHeight = "0px";
                editor.dom.style.minHeight = "0";
                editor.dom.style.width = "100%";
                const scroller = editor.dom.querySelector(".cm-scroller");
                if (scroller) {
                  scroller.style.height = "0px";
                  scroller.style.maxHeight = "0px";
                  scroller.style.minHeight = "0";
                  scroller.style.overflow = "hidden";
                }
              } else {
                const textarea = el("popup-json");
                if (textarea) {
                  textarea.style.height = "0px";
                  textarea.style.maxHeight = "0px";
                  textarea.style.minHeight = "0";
                  textarea.style.width = "100%";
                  textarea.style.overflow = "hidden";
                }
              }
            }
          } else {
            if (jsonCard) {
              // 恢复显示并同步高度
              if (state.popupJsonEditor) {
                jsonCard.style.display = "";
              }
              syncPopupJsonHeight();
            }
          }
        });
      }
    }
    renderPopupEditor();
    syncPopupJsonFromState();
    syncPopupJsonHeight();
    setStatus("popup-editor-status", popupHasChanges() ? "弹出字符映射已修改" : "", "");
  }

  function syncSymbolJsonHeight() {
    // 与图标主题/主题/弹出字符 JSON 卡片同款:按主卡片实际高度撑满编辑器,
    // 上限 85% 视口,超出部分在编辑器内滚动
    const jsonCard = el("sym-json-card");
    if (!jsonCard || !jsonCard.open) return;
    const mainCard = document.querySelector(".symbol-main-card");
    let referenceCardHeight = Math.round(jsonCard.getBoundingClientRect().height || 0);
    if (mainCard) {
      const style = getComputedStyle(mainCard);
      const border =
        (Number.parseFloat(style.borderTopWidth || "0") || 0) +
        (Number.parseFloat(style.borderBottomWidth || "0") || 0);
      const scrollHeight = Math.round(mainCard.scrollHeight + border);
      const mainRectHeight = Math.round(mainCard.getBoundingClientRect().height || 0);
      referenceCardHeight = scrollHeight > 0 ? scrollHeight : (mainRectHeight > 0 ? mainRectHeight : referenceCardHeight);
      state.lastSymbolJsonCardHeight = referenceCardHeight;
    }
    const summary = jsonCard.querySelector("summary");
    const status = el("sym-json-status");
    const toolbar = jsonCard.querySelector(".toolbar");
    const issues = el("sym-json-issues");
    const cardStyle = getComputedStyle(jsonCard);
    const cardVerticalPadding =
      (Number.parseFloat(cardStyle.paddingTop || "0") || 0) +
      (Number.parseFloat(cardStyle.paddingBottom || "0") || 0);
    const natural = Math.floor(
      referenceCardHeight -
      cardVerticalPadding -
      (summary?.offsetHeight || 0) -
      (status?.offsetHeight || 0) -
      (toolbar?.offsetHeight || 0) -
      (issues?.offsetHeight || 0) -
      24
    );
    const height = Math.min(Math.max(natural, 320), Math.max(420, Math.round(window.innerHeight * 0.85)));
    const textarea = el("sym-json");
    if (textarea) {
      textarea.style.height = `${height}px`;
      textarea.style.maxHeight = `${height}px`;
      textarea.style.minHeight = "260px";
      textarea.style.width = "100%";
      textarea.style.overflow = "auto";
    }
  }

  function setActiveTab(targetId) {
    if (layoutWorkspace && !layoutWorkspace.guard(() => setActiveTab(targetId))) return;
    const buttons = Array.from(document.querySelectorAll(".tabs .tab"));
    const previousTab = state.activeTab;
    state.activeTab = targetId;
    buttons.forEach((btn) => {
      const active = btn.dataset.tabTarget === targetId;
      btn.classList.toggle("active", active);
      btn.setAttribute("aria-selected", active ? "true" : "false");
      // roving tabindex:只有当前页签可 Tab 进入,其余用方向键切换
      btn.setAttribute("tabindex", active ? "0" : "-1");
    });
    document.querySelectorAll("main .panel").forEach((panel) => {
      panel.classList.toggle("active", panel.id === targetId);
    });
    layoutWorkspace?.setTab(targetId);
    updateFixedChromeMetrics();
    syncJsonEditorHeight();
    syncThemeJsonHeight();
    syncPopupJsonHeight();
    syncIconThemeJsonHeight();
    if (targetId === "tab-popup") {
      renderPopupEditor();
      syncPopupJsonFromState();
      updatePopupQrUi();
    }
    if (targetId === "tab-icon-theme") {
      renderIconThemeEditor();
      syncIconThemeJsonFromState();
    }
    if (targetId === "tab-symbols" && window.F5aSymbolPanel) {
      window.F5aSymbolPanel.init();
      hookSymbolPanelRender();
      window.F5aSymbolPanel.renderOnTabEnter();
      syncSymbolJsonHeight();
    }
    /* 预览区跟着页签换内容：符号面板页签显示符号面板，其余页签显示键盘。
     * 只在「进入 / 离开」符号页签时重渲染，初始化时 previousTab 与 targetId
     * 相同故不触发，避免在 state 还没铺好时提前渲染。 */
    if (targetId === "tab-symbols" || previousTab === "tab-symbols") {
      syncPreviewPanelTitle(targetId);
      renderLayoutPreview();
    }
    if (layoutWorkspace && targetId !== "tab-symbols" && previousTab !== "tab-symbols") renderLayoutPreview();
  }

  /* 预览面板的标题随内容变：切到符号面板页签时它不再是「布局预览」。 */
  function syncPreviewPanelTitle(targetId) {
    const summary = document.querySelector(".keyboard-preview-panel > summary");
    if (summary) {
      summary.textContent = targetId === "tab-symbols" ? "符号面板预览" : "键盘预览";
    }
  }

  // 页签键盘导航:←/→ 移动并激活,Home/End 跳首尾(Tab 语义交给按钮自身)
  function handleTabKeydown(event, btn) {
    const buttons = Array.from(document.querySelectorAll(".tabs .tab"));
    const current = buttons.indexOf(btn);
    if (current < 0) return;
    let next = -1;
    if (event.key === "ArrowRight") next = (current + 1) % buttons.length;
    else if (event.key === "ArrowLeft") next = (current - 1 + buttons.length) % buttons.length;
    else if (event.key === "Home") next = 0;
    else if (event.key === "End") next = buttons.length - 1;
    if (next < 0) return;
    event.preventDefault();
    const target = buttons[next];
    setActiveTab(target.dataset.tabTarget || "tab-layout");
    if (typeof target.focus === "function") target.focus();
  }

  function initTabs() {
    const buttons = Array.from(document.querySelectorAll(".tabs .tab"));
    buttons.forEach((btn) => {
      btn.addEventListener("click", () => setActiveTab(btn.dataset.tabTarget || "tab-layout"));
      btn.addEventListener("keydown", (event) => handleTabKeydown(event, btn));
    });
    bindThemeFilters();
    bindIconThemeFilter();
    bindIconThemeSlotFilter();
    setActiveTab(state.activeTab || "tab-layout");
  }

  function renderThemeEditor() {
    const theme = currentThemeEntry();
    const editable = !!theme && !theme.builtin;
    setThemeJsonEditable(editable);
    renderThemeBackgroundEditor();
    renderThemeCompatibilityControls(theme, editable);
    const rows = el("theme-color-rows");
    if (!rows) return;
    rows.hidden = !editable;
    updateThemeManageButtonsVisibility(editable);
    if (!editable) {
      rows.innerHTML = "";
      setStatus("theme-editor-status", "", "");
      syncThemeJsonHeight();
      return;
    }
    const borderEnabled = state.themeAppSync?.borderEnabled ?? PREVIEW_KEY_BORDER_ENABLED;
    const activeSurfaceToken = borderEnabled ? "backgroundColor" : "keyboardColor";
    const rippleAuto = normalizeColorValue(theme.colors?.waterRippleColor) == null;
    const rippleHex = toArgbHex(resolveThemeRippleColor(theme.colors) ?? 0);
    const rippleRowsHtml = `
      <div class="theme-color-row" data-token="waterRippleColor">
        <label title="app 端 Water Ripple 主题项；留空时由 app 按阴影色与键盘底色的对比度自动计算">水波纹颜色</label>
        <div class="theme-color-inputs">
          <label class="theme-ripple-auto"><input type="checkbox" id="theme-ripple-auto" ${rippleAuto ? "checked" : ""}> 自动</label>
          <input type="text" class="theme-color-input" id="theme-ripple-input" value="${escapeAttr(rippleHex)}" placeholder="#AARRGGBB" ${rippleAuto ? "readonly" : ""}>
        </div>
      </div>
    `;
    rows.innerHTML = themeColorTokens.map((token) => {
      const value = resolveThemeTokenColor(token);
      const argb = toArgbHex(value);
      const isSurfaceToken = token === "backgroundColor" || token === "keyboardColor";
      const isActive = token === activeSurfaceToken;
      const surfaceTooltip = isSurfaceToken
        ? `title="预览区背景色取决于「启用按键边框」开关：开启时使用页面底色，关闭时使用键盘底色"`
        : "";
      const activeMark = isActive ? ' <span class="surface-active-mark" title="当前作为预览区背景生效中">●</span>' : "";
      return `
        <div class="theme-color-row" data-token="${escapeAttr(token)}">
          <label ${surfaceTooltip}>${escapeHtml(themeColorLabels[token] || token)}${activeMark}</label>
          <div class="theme-color-inputs">
            <input type="text" class="theme-color-input" value="${escapeAttr(argb)}" placeholder="#AARRGGBB" aria-label="${escapeAttr(`${themeColorLabels[token] || token} ARGB`)}" ${editable ? "" : "readonly"}>
          </div>
        </div>
      `;
    }).join("") + rippleRowsHtml;

    rows.querySelectorAll(".theme-color-row").forEach((row) => {
      const token = row.dataset.token;
      if (token === "waterRippleColor") return; // 可空 token，下面单独绑定
      const input = row.querySelector(".theme-color-input");
      const syncThemeAfterColorChange = () => {
        renderThemeList();
        syncThemeJsonFromState();
        renderThemeSupplementPreview();
        syncLayoutUiFromState();
      };
      let pendingFullSync = null;
      const scheduleFullSyncDebounced = () => {
        clearTimeout(pendingFullSync);
        pendingFullSync = setTimeout(syncThemeAfterColorChange, 160);
      };
      const flushFullSync = () => {
        if (pendingFullSync) {
          clearTimeout(pendingFullSync);
          pendingFullSync = null;
        }
        syncThemeAfterColorChange();
      };
      const applyColorLive = (nextColor) => {
        const normalized = normalizeColorValue(nextColor);
        if (normalized == null) return false;
        theme.colors[token] = normalized;
        applyPreviewThemeSurface();
        return true;
      };
      const syncInputToState = ({ strict = false, live = false } = {}) => {
        if (!applyColorLive(input.value.trim())) {
          if (!strict) return;
          input.value = toArgbHex(resolveThemeTokenColor(token));
          setStatus("theme-editor-status", `${themeColorLabels[token] || token} 颜色格式无效`, "err");
          return;
        }
        syncThemePickerFromArgbInput(input);
        if (live) {
          scheduleFullSyncDebounced();
        } else {
          flushFullSync();
          setStatus("theme-editor-status", "主题颜色已更新并同步到预览", "ok");
          input.jscolor?.hide();
        }
      };
      installThemeColorPicker(input, token, syncInputToState);
      input.addEventListener("change", () => {
        if (pendingFullSync) {
          clearTimeout(pendingFullSync);
          pendingFullSync = null;
        }
        syncInputToState({ strict: true });
      });
      input.addEventListener("keydown", (event) => {
        if (event.key !== "Enter") return;
        event.preventDefault();
        syncInputToState({ strict: true });
        input.blur();
      });
    });
    const rippleRow = rows.querySelector('.theme-color-row[data-token="waterRippleColor"]');
    if (rippleRow) {
      const rippleInput = rippleRow.querySelector("#theme-ripple-input");
      const rippleAutoBox = rippleRow.querySelector("#theme-ripple-auto");
      const syncRippleTheme = () => {
        renderThemeList();
        syncThemeJsonFromState();
        renderThemeSupplementPreview();
        syncLayoutUiFromState();
      };
      const renderRippleRow = () => {
        const auto = normalizeColorValue(theme.colors?.waterRippleColor) == null;
        rippleAutoBox.checked = auto;
        rippleInput.readOnly = auto;
        rippleInput.value = toArgbHex(resolveThemeRippleColor(theme.colors) ?? 0);
      };
      rippleAutoBox.addEventListener("change", () => {
        if (rippleAutoBox.checked) {
          theme.colors.waterRippleColor = null;
          renderRippleRow();
          syncRippleTheme();
          setStatus("theme-editor-status", "水波纹颜色改为自动（由 app 按主题计算）", "ok");
          return;
        }
        const seeded = resolveThemeRippleColor(theme.colors) ?? 0;
        theme.colors.waterRippleColor = seeded;
        renderRippleRow();
        rippleInput.focus();
        syncRippleTheme();
        setStatus("theme-editor-status", "水波纹颜色改为手动", "ok");
      });
      rippleInput.addEventListener("change", () => {
        const normalized = normalizeColorValue(rippleInput.value.trim());
        if (normalized == null) {
          renderRippleRow();
          setStatus("theme-editor-status", "水波纹颜色格式无效", "err");
          return;
        }
        theme.colors.waterRippleColor = normalized;
        rippleAutoBox.checked = false;
        rippleInput.readOnly = false;
        syncRippleTheme();
        setStatus("theme-editor-status", "水波纹颜色已更新并同步到预览", "ok");
      });
    }
    syncThemeJsonHeight();
  }

  function renderThemeCompatibilityControls(theme, editable) {
    const card = el("theme-compatibility-card");
    const colors = el("theme-extended-colors");
    const fields = el("theme-extension-fields");
    if (!card || !colors || !fields) return;
    card.hidden = !editable;
    if (!editable) { colors.innerHTML = ""; fields.innerHTML = ""; return; }
    const optionalFallback = {
      keyAltTextColor: "altKeyTextColor", keyIconColor: "keyTextColor",
      altKeyIconColor: "altKeyTextColor", accentKeyIconColor: "accentKeyTextColor",
      spaceKeyTextColor: "keyTextColor", spaceKeyIconColor: "keyIconColor",
      backspaceKeyTextColor: "altKeyTextColor", backspaceKeyIconColor: "altKeyIconColor"
    };
    const sync = () => {
      renderThemeList();
      syncThemeJsonFromState();
      renderThemeSupplementPreview();
      syncLayoutUiFromState();
    };
    colors.innerHTML = Object.entries(themeOptionalColorLabels).map(([token, label]) => {
      const inherited = theme.colors[token] == null;
      return '<div class="theme-color-row" data-optional-color="' + token + '">' +
        '<label>' + escapeHtml(label) + '</label><div class="theme-color-inputs">' +
        '<label><input class="theme-color-inherit" type="checkbox" ' + (inherited ? 'checked' : '') + '> 继承</label>' +
        '<input class="theme-color-input" type="text" aria-label="' + escapeAttr(label + ' ARGB') + '" placeholder="#AARRGGBB" value="' +
        (inherited ? '' : toArgbHex(theme.colors[token])) + '" ' + (inherited ? 'readonly' : '') + '></div></div>';
    }).join("");
    colors.querySelectorAll(".theme-color-row").forEach((row) => {
      const token = row.dataset.optionalColor;
      const inherit = row.querySelector(".theme-color-inherit");
      const input = row.querySelector(".theme-color-input");
      inherit.addEventListener("change", () => {
        theme.colors[token] = inherit.checked ? null : (theme.colors[optionalFallback[token]] ?? theme.colors.keyTextColor);
        input.readOnly = inherit.checked;
        input.value = inherit.checked ? "" : toArgbHex(theme.colors[token]);
        sync();
      });
      input.addEventListener("change", () => {
        const color = normalizeColorValue(input.value.trim());
        if (color == null) {
          setStatus("theme-editor-status", themeOptionalColorLabels[token] + " 颜色格式无效；勾选继承可恢复默认", "err");
          return;
        }
        theme.colors[token] = color;
        inherit.checked = false;
        input.readOnly = false;
        sync();
      });
    });
    const themeFields = theme.themeFields || (theme.themeFields = {});
    fields.innerHTML = Object.entries(themeBooleanFields).map(([key, [label, fallback]]) =>
      '<div class="form-row"><label><input type="checkbox" data-theme-flag="' + key + '" ' +
      ((themeFields[key] ?? fallback) ? 'checked' : '') + '> ' + escapeHtml(label) + '</label></div>'
    ).join("") + Object.entries(themeBindingFields).map(([key, label]) =>
      '<div class="form-row"><label for="theme-field-' + key + '">' + escapeHtml(label) + '</label>' +
      '<input type="text" id="theme-field-' + key + '" data-theme-binding="' + key + '" value="' +
      escapeAttr(themeFields[key] ?? '') + '" placeholder="未绑定"></div>'
    ).join("");
    fields.querySelectorAll("[data-theme-flag]").forEach((input) => input.addEventListener("change", () => {
      themeFields[input.dataset.themeFlag] = input.checked;
      sync();
    }));
    fields.querySelectorAll("[data-theme-binding]").forEach((input) => input.addEventListener("change", () => {
      themeFields[input.dataset.themeBinding] = input.value.trim() || null;
      sync();
    }));
    const refs = collectThemeSurfacePaths(themeFields);
    const missing = refs.filter((ref) => !state.draftAssetById.get(theme.themeArchive?.assets?.[theme.themeArchive?.references?.[ref]])?.url);
    const bundle = theme.themeArchive?.manifest;
    const label = bundle ? '集合包「' + bundle.name + '」 · 当前' + (theme.isDark ? '深色' : '浅色') + '配色；完整包导出包含其它配色与附带组件。' : '';
    setStatus("theme-resource-status", label + '贴图引用 ' + refs.length + ' 项。' +
      (missing.length ? ' 缺少 ' + missing.length + ' 项资源，请重新导入完整 ZIP；缺失时禁止打包。' : (refs.length ? ' 原始资源已保留，点九效果请在输入法中确认。' : '')),
      missing.length ? "err" : "");
  }

  function installThemeColorPicker(input, token, onChange) {
    if (!window.jscolor || input.jscolor) return;
    try {
      const picker = new window.jscolor(input, {
        hash: true,
        closeButton: true,
        showOnClick: true,
        format: "hexa",
        alphaChannel: true,
        valueElement: null,
        onInput: () => {
          syncArgbInputFromInlinePicker(input);
          if (typeof onChange === "function") onChange({ live: true });
        }
      });
      const originalShow = picker.show.bind(picker);
      picker.show = () => {
        const result = originalShow();
        return result;
      };
      syncThemePickerFromArgbInput(input);
    } catch (_) {}
  }

  function syncThemePickerFromArgbInput(input) {
    syncInlinePickerFromArgbInput(input, false);
    syncArgbInputFromInlinePicker(input);
  }


  // ====== 随机主题(与输入法 ThemeRandomizer 同源)======
  const RANDOM_THEME_NAME = "随机主题";

  function randomThemeApi() {
    return (typeof window !== "undefined" && window.F5aRandomTheme) || null;
  }

  function randomThemeScoreText(score) {
    return `美学评分 ${score.total}/100(对比度 ${score.contrast}、色相 ${score.hue}、饱和 ${score.sat}、明度 ${score.light})`;
  }

  // 配色方案:把候选的 28 个网站色按用途分组展示
  function randomThemePaletteHtml(candidate) {
    const colors = candidate.colors || {};
    const groups = [
      ["键区", ["keyBackground", "keyPressed", "keyBorderStroke", "keyText"]],
      ["功能键", ["specialKeyBackground", "specialKeyPressed", "specialKeyBorderStroke", "specialKeyText"]],
      ["强调键", ["accentKeyBackground", "accentKeyPressed", "accentKeyBorderStroke", "accentKeyText"]],
      ["候选栏", ["panel.background", "panel.candidateBackground", "panel.candidateText", "panel.candidateIndex", "panel.candidateDivider"]],
      ["工具栏", ["panel.toolbarText", "panel.toolbarActived", "panel.toolbarIcon", "panel.toolbarPressed"]],
      ["剪贴板", ["pinner.background", "pinner.textColor", "pinner.secondaryTextColor"]],
      ["其它", ["background", "altText", "toastBackground", "toastText"]]
    ];
    return groups.map(([title, keys]) => {
      const cells = keys.filter((k) => colors[k]).map((k) => `<span class="random-swatch" title="${k} ${colors[k]}"><i style="background:${colors[k]}"></i></span>`).join("");
      return `<div class="random-palette-group"><span class="random-palette-title">${title}</span><div class="random-palette-cells">${cells}</div></div>`;
    }).join("");
  }

  function renderRandomTheme() {
    const scoreNode = el("random-theme-score");
    const paletteNode = el("random-theme-palette");
    const result = state.randomTheme;
    if (!result) {
      if (scoreNode) { scoreNode.hidden = true; scoreNode.textContent = ""; }
      if (paletteNode) paletteNode.innerHTML = "";
      const copy = el("random-theme-copy");
      if (copy) copy.disabled = true;
      return;
    }
    const copy = el("random-theme-copy");
    if (copy) copy.disabled = false;
    if (scoreNode) {
      scoreNode.hidden = false;
      scoreNode.textContent = randomThemeScoreText(result.score) + ` · ${result.candidate.scheme} · ${result.candidate.isDark ? "深色" : "浅色"} · ${result.candidate.surfaceStyle} · ${result.attempts} 次尝试`;
    }
    if (paletteNode) paletteNode.innerHTML = randomThemePaletteHtml(result.candidate);
  }

  function generateRandomTheme() {
    const api = randomThemeApi();
    if (!api) {
      setStatus("random-theme-status", "随机主题模块未加载(js/random-theme.js)", "err");
      return;
    }
    const result = api.generateBestRandomTheme(api.createBrowserRandom(), RANDOM_THEME_NAME);
    state.randomTheme = result;
    const theme = result.theme;
    const entry = {
      id: "random-theme-slot",
      name: RANDOM_THEME_NAME,
      builtin: false,
      isDark: !!theme.isDark,
      colors: normalizeThemeColors(deepClone(theme.colors || {})),
      backgroundImage: "",
      backgroundImageObject: null,
      randomSlot: true
    };
    const at = state.themeCatalog.findIndex((item) => item.id === entry.id);
    if (at >= 0) state.themeCatalog[at] = entry;
    else state.themeCatalog.unshift(entry);
    state.selectedThemeId = entry.id;
    renderThemeList();
    renderThemeEditor();
    renderRandomTheme();
    syncThemeJsonFromState();
    syncLayoutUiFromState();
    setStatus("random-theme-status", `已生成:${randomThemeScoreText(result.score)}`, "ok");
  }

  function copyRandomThemeAsCustom() {
    const result = state.randomTheme;
    if (!result) return;
    const suggested = "";
    let name = prompt("输入自定义主题名称", suggested);
    if (name == null) return;
    name = String(name).trim();
    if (!name) {
      setStatus("random-theme-status", "主题名不能为空", "err");
      return;
    }
    if (name === RANDOM_THEME_NAME) {
      setStatus("random-theme-status", "「随机主题」是保留名称,请换一个", "err");
      return;
    }
    if (state.themeCatalog.some((item) => item.name === name)) {
      setStatus("random-theme-status", "已有同名主题,请换一个", "err");
      return;
    }
    const custom = {
      id: `custom-${Math.random().toString(36).slice(2, 10)}`,
      name,
      builtin: false,
      isDark: !!result.theme.isDark,
      colors: normalizeThemeColors(deepClone(result.theme.colors || {})),
      backgroundImage: "",
      backgroundImageObject: null
    };
    syncThemeBackgroundPathsWithName(custom);
    state.themeCatalog.unshift(custom);
    state.selectedThemeId = custom.id;
    renderThemeList();
    renderThemeEditor();
    syncThemeJsonFromState();
    syncLayoutUiFromState();
    setStatus("random-theme-status", `已复制为自定义主题:${name}`, "ok");
  }
  function initThemeTab() {
    const list = el("theme-list");
    if (!list) return;
    const rtGen = el("random-theme-generate");
    if (rtGen) rtGen.addEventListener("click", generateRandomTheme);
    const rtCopy = el("random-theme-copy");
    if (rtCopy) rtCopy.addEventListener("click", copyRandomThemeAsCustom);
    renderRandomTheme();
    el("theme-create-from-current").addEventListener("click", () => {
      const source = currentThemeEntry();
      if (source.themeArchive?.manifest) {
        const family = state.themeCatalog.filter((item) => item.themeArchive?.id === source.themeArchive.id).map((item) => deepClone(item));
        const archiveId = generateUuidString();
        family.forEach((item) => { item.themeArchive.id = archiveId; });
        addImportedThemeEntry({ bundleThemes: family }, "已复制完整主题集合");
        return;
      }
      const custom = {
        ...copyThemeCompatibilityState(source),
        id: `custom-${Math.random().toString(36).slice(2, 10)}`,
        name: nextUuidThemeName(),
        builtin: false,
        isDark: !!source.isDark,
        colors: normalizeThemeColors(deepClone(source.colors)),
        backgroundImage: source.backgroundImage || "",
        backgroundImageObject: source.backgroundImageObject ? deepClone(source.backgroundImageObject) : null
      };
      syncThemeBackgroundPathsWithName(custom);
      state.themeCatalog.unshift(custom);
      state.selectedThemeId = custom.id;
      renderThemeList();
      renderThemeEditor();
      syncThemeJsonFromState();
      syncLayoutUiFromState();
      setStatus("theme-editor-status", `已创建主题：${custom.name}`, "ok");
    });
    el("theme-rename-custom").addEventListener("click", () => {
      const theme = currentThemeEntry();
      if (!theme || theme.builtin) return;
      const nextName = prompt("输入新的主题名称", theme.name);
      if (nextName == null) return;
      try {
        const result = renameThemeAndSyncAssets(theme, nextName);
        if (!result.changed) {
          setStatus("theme-editor-status", "主题名称未变化", "");
          return;
        }
        renderThemeList();
        renderThemeEditor();
        syncThemeJsonFromState();
        syncLayoutUiFromState();
        setStatus("theme-editor-status", `已重命名主题：${result.name}`, "ok");
      } catch (e) {
        setStatus("theme-editor-status", `重命名失败：${e.message}`, "err");
      }
    });
    el("theme-delete-custom").addEventListener("click", () => {
      const theme = currentThemeEntry();
      if (!theme || theme.builtin) return;
      const bundleId = theme.themeArchive?.manifest ? theme.themeArchive.id : null;
      const removed = bundleId ? state.themeCatalog.filter((item) => item.themeArchive?.id === bundleId) : [theme];
      if (!confirm(removed.length > 1 ? "确认删除完整主题集合「" + removed.map((item) => item.name).join("、") + "」？" : "确认删除主题「" + theme.name + "」？")) return;
      const removedIds = new Set(removed.map((item) => item.id));
      state.themeCatalog = state.themeCatalog.filter((item) => !removedIds.has(item.id));
      state.selectedThemeId = state.themeCatalog[0]?.id || "";
      renderThemeList();
      renderThemeEditor();
      syncThemeJsonFromState();
      syncLayoutUiFromState();
      setStatus("theme-editor-status", "已删除主题：" + removed.map((item) => item.name).join("、"), "ok");
    });
    el("theme-import-background").addEventListener("click", () => {
      if (!isCurrentThemeEditable()) return;
      const input = el("theme-import-background-file");
      input.value = "";
      input.click();
    });
    el("theme-import-background-file").addEventListener("change", (ev) => {
      const file = ev.target.files?.[0];
      const theme = currentThemeEntry();
      if (!file || !theme || theme.builtin) return;
      const previewUrl = URL.createObjectURL(file);
      registerDraftBackgroundAsset(previewUrl, file);
      const nextSpec = buildThemeBackgroundSpecForLocalImage(theme, file);
      theme.backgroundImageObject = normalizeThemeBackgroundImageObject(nextSpec);
      theme.backgroundImage = previewUrl;
      if (theme.backgroundImageObject) {
        registerThemeAssetForBackground(theme.backgroundImageObject, previewUrl);
      }
      renderThemeList();
      renderThemeBackgroundEditor();
      syncThemeJsonFromState();
      syncLayoutUiFromState();
      setStatus("theme-editor-status", "背景图片已更新", "ok");
    });
    el("theme-clear-background").addEventListener("click", () => {
      const theme = currentThemeEntry();
      if (!theme || theme.builtin) return;
      theme.backgroundImage = "";
      theme.backgroundImageObject = null;
      renderThemeList();
      renderThemeEditor();
      syncThemeJsonFromState();
      syncLayoutUiFromState();
      setStatus("theme-editor-status", "已清除背景图片", "ok");
    });
    el("theme-background-brightness")?.addEventListener("input", (ev) => {
      updateCurrentThemeBackgroundSpec({ brightness: Number(ev.target.value) }, "背景亮度已更新");
    });
    el("theme-background-blur")?.addEventListener("input", (ev) => {
      updateCurrentThemeBackgroundSpec({ blurRadius: Number(ev.target.value) }, "背景模糊已更新");
    });
    el("theme-background-rotation")?.addEventListener("change", (ev) => {
      updateCurrentThemeBackgroundSpec({ cropRotation: Number(ev.target.value) }, "背景旋转已更新");
    });
    el("theme-background-open-crop")?.addEventListener("click", async () => {
      try {
        await openThemeCropDialog();
      } catch (e) {
        setStatus("theme-editor-status", `打开裁剪失败：${e.message}`, "err");
      }
    });
    el("theme-crop-cancel")?.addEventListener("click", () => el("theme-crop-dialog").close());
    el("theme-crop-apply")?.addEventListener("click", () => applyThemeCropRectFromDialog());
    el("theme-crop-reset")?.addEventListener("click", () => {
      const image = el("theme-crop-image");
      const rect = image.getBoundingClientRect();
      state.themeCrop.rectPx = {
        left: rect.width * 0.15,
        top: rect.height * 0.12,
        right: rect.width * 0.85,
        bottom: rect.height * 0.88
      };
      syncThemeCropSelectionUi();
    });
    el("theme-crop-clear")?.addEventListener("click", () => {
      updateCurrentThemeBackgroundSpec({ cropRect: null }, "背景裁剪已清除");
      el("theme-crop-dialog").close();
    });
    el("theme-export-json").addEventListener("click", () => {
      const theme = currentThemeEntry();
      downloadFile(`${theme.name}.theme.json`, `${prettyJson(serializeCurrentTheme())}\n`);
      setStatus("theme-editor-status", `已导出主题 JSON：${theme.name}${themeHasResources(theme) ? "；JSON 只包含当前配色定义，贴图和其它配色请用导出完整包" : ""}`, "ok");
    });
    el("theme-export-zip")?.addEventListener("click", async () => {
      try {
        await exportThemeAsZip(currentThemeEntry());
        setStatus("theme-qr-meta", "已导出完整主题包（含附带资源及集合包的其它配色）", "ok");
      } catch (error) { setStatus("theme-qr-meta", "主题导出失败：" + error.message, "err"); }
    });
    el("theme-import-shared").addEventListener("click", () => {
      const input = el("theme-import-file");
      if (!input) return;
      input.value = "";
      input.click();
    });
    el("theme-import-file").addEventListener("change", async (ev) => {
      const files = Array.from(ev.target?.files || []);
      if (!files.length) return;
      if (state.themeImportRunning) {
        setStatus("theme-qr-meta", "已有主题导入任务在进行，请稍后重试", "err");
        return;
      }
      if (files.length > 50) {
        setStatus("theme-qr-meta", "一次最多导入 50 个主题文件", "err");
        return;
      }
      state.themeImportRunning = true;
      const succeeded = [];
      const failures = [];
      try {
        for (const file of files) {
          try {
            const fileName = String(file.name || "").toLowerCase();
            const isZip = file.type === "application/zip" || fileName.endsWith(".zip") || fileName.endsWith(".tgskin");
            const isJson = file.type === "application/json" || fileName.endsWith(".json");
            if (files.length > 1 && !isZip) throw new Error("批量导入只支持 ZIP 或 .tgskin；JSON 与二维码图片请单独导入");
            if (isZip || isJson) {
              const themeData = isZip ? await decodeThemeFromZipFile(file) : normalizeImportedThemePayload(JSON.parse(await file.text()));
              addImportedThemeEntry(themeData, isZip ? "已导入完整主题包" : "已导入主题 JSON");
              succeeded.push(file.name + (themeData.bundleThemes ? "（" + themeData.bundleThemes.length + " 种配色）" : ""));
            } else {
              await importThemeFromQrLongImage(file);
              return; // QR imports may only add a fragment; retain their precise progress status.
            }
          } catch (error) { failures.push(file.name + "：" + error.message); }
        }
        setStatus("theme-qr-meta", "已导入 " + succeeded.length + " 个文件" +
          (succeeded.length ? "：" + succeeded.join("、") : "") +
          (failures.length ? "；失败 " + failures.length + " 个：" + failures.join("；") : "。集合包的配色可分别选择编辑，完整包导出保留所有组件。"), failures.length ? "err" : "ok");
      } finally {
        state.themeImportRunning = false;
        const input = el("theme-import-file");
        if (input) input.value = "";
      }
    });
    if (!state.themeCatalog.find((item) => item.id === state.selectedThemeId)) {
      state.selectedThemeId = state.themeCatalog[0]?.id || "";
    }
    const themeJsonCard = el("theme-json-card");
    if (themeJsonCard) {
      if (themeJsonCard.open && !state.themeJsonEditor) {
        initThemeJsonEditor().then(() => syncThemeJsonHeight());
      } else {
        syncThemeJsonHeight();
      }
      themeJsonCard.addEventListener("toggle", () => {
        if (!themeJsonCard.open) {
          syncThemeJsonHeight();
          return;
        }
        if (!state.themeJsonEditor) {
          initThemeJsonEditor().then(() => syncThemeJsonHeight());
        } else {
          syncThemeJsonHeight();
        }
      });
      // 当左侧 theme 主卡折叠/展开时，立即同步右侧 JSON 区高度
      const themeMainCard = document.querySelector(".theme-main-card");
      if (themeMainCard) {
        themeMainCard.addEventListener("toggle", () => {
          const jsonCard = el("theme-json-card");
          if (!themeMainCard.open) {
            // 只让右侧 json 区高度为 0，不隐藏 details 元素本身
            if (jsonCard) {
              const editor = state.themeJsonEditor;
              if (editor) {
                editor.dom.style.height = "0px";
                editor.dom.style.maxHeight = "0px";
                editor.dom.style.minHeight = "0";
                editor.dom.style.width = "100%";
                const scroller = editor.dom.querySelector(".cm-scroller");
                if (scroller) {
                  scroller.style.height = "0px";
                  scroller.style.maxHeight = "0px";
                  scroller.style.minHeight = "0";
                  scroller.style.overflow = "hidden";
                }
              } else {
                const textarea = el("theme-json");
                if (textarea) {
                  textarea.style.height = "0px";
                  textarea.style.maxHeight = "0px";
                  textarea.style.minHeight = "0";
                  textarea.style.width = "100%";
                  textarea.style.overflow = "hidden";
                }
              }
            }
          } else {
            if (jsonCard) {
              // 恢复显示并同步高度
              if (state.themeJsonEditor) {
                jsonCard.style.display = "";
              }
              syncThemeJsonHeight();
            }
          }
        });
      }
    }
    renderThemeList();
    renderThemeEditor();
    syncThemeJsonFromState();
    renderThemeSupplementPreview();
  }

  function exportJsonOneKeyPerLine(v) {
    const INDENT = "  ";
    const pad = (level) => INDENT.repeat(level);
    const isPlainObject = (x) => x && typeof x === "object" && !Array.isArray(x);
    const isKeyObject = (x) => isPlainObject(x) && typeof x.type === "string";

    function format(level, value) {
      if (Array.isArray(value)) {
        if (!value.length) return [`${pad(level)}[]`];

        const isKeyRow = value.every(isKeyObject);
        if (isKeyRow) {
          const out = [`${pad(level)}[`];
          value.forEach((item, idx) => {
            const comma = idx < value.length - 1 ? "," : "";
            out.push(`${pad(level + 1)}${JSON.stringify(item)}${comma}`);
          });
          out.push(`${pad(level)}]`);
          return out;
        }

        const out = [`${pad(level)}[`];
        value.forEach((item, idx) => {
          const block = format(level + 1, item);
          const comma = idx < value.length - 1 ? "," : "";
          out.push(...block.slice(0, -1));
          out.push(`${block[block.length - 1]}${comma}`);
        });
        out.push(`${pad(level)}]`);
        return out;
      }

      if (isPlainObject(value)) {
        const keys = Object.keys(value);
        if (!keys.length) return [`${pad(level)}{}`];
        const out = [`${pad(level)}{`];
        keys.forEach((key, idx) => {
          const block = format(level + 1, value[key]);
          const comma = idx < keys.length - 1 ? "," : "";
          if (block.length === 1) {
            out.push(`${pad(level + 1)}${JSON.stringify(key)}: ${block[0].trimStart()}${comma}`);
            return;
          }
          out.push(`${pad(level + 1)}${JSON.stringify(key)}: ${block[0].trimStart()}`);
          out.push(...block.slice(1, -1));
          out.push(`${block[block.length - 1]}${comma}`);
        });
        out.push(`${pad(level)}}`);
        return out;
      }

      return [`${pad(level)}${JSON.stringify(value)}`];
    }

    return format(0, v).join("\n");
  }

  function setStatus(id, text, mode) {
    const node = el(id);
    if (!node) return;
    node.classList.remove("ok", "err");
    if (mode === "ok") node.classList.add("ok");
    if (mode === "err") node.classList.add("err");
    node.textContent = text || "";
  }

  function isStrictElementClick(ev, element) {
    if (!ev || !element) return false;
    if (ev.detail === 0) return true;
    const x = Number(ev.clientX);
    const y = Number(ev.clientY);
    return isPointInsideElement(x, y, element);
  }

  function isPointInsideElement(x, y, element) {
    if (!element) return false;
    if (!Number.isFinite(Number(x)) || !Number.isFinite(Number(y))) return false;
    const rect = element.getBoundingClientRect();
    return x >= rect.left && x <= rect.right && y >= rect.top && y <= rect.bottom;
  }

  function downloadFile(name, content) {
    const blob = new Blob([content], { type: "application/json;charset=utf-8" });
    downloadBlob(name, blob);
  }

  function downloadBlob(name, blob) {
    const a = document.createElement("a");
    const url = URL.createObjectURL(blob);
    a.href = url;
    a.download = name;
    a.click();
    URL.revokeObjectURL(url);
  }

  async function tryLoadJson(url) {
    const resp = await fetch(url, { cache: "no-store" });
    if (!resp.ok) throw new Error(`${url} -> ${resp.status}`);
    return await resp.json();
  }

  async function initializeBuiltinData() {
    try {
      const layout = normalizeLayoutObject(await tryLoadJson("./data/default-layout.json"));
      state.layout = deepClone(layout);
      state.initialLayout = deepClone(layout);
    } catch (_) {
      state.layout = deepClone(defaultLayout);
      state.initialLayout = deepClone(defaultLayout);
    }
    try {
      const popupPreset = normalizePopupEntries(await tryLoadJson("./data/default-popup-preset.json"));
      state.popupEntries = popupPreset;
      state.initialPopupEntries = deepClone(state.popupEntries);
    } catch (_) {
      state.popupEntries = {};
      state.initialPopupEntries = {};
    }
    ensureSelection();
    state.initialThemeCatalogSignature = themeCatalogSignature();
    state.initialThemeAppSyncSignature = JSON.stringify(state.themeAppSync);
    const symbols = window.F5aSymbolPanel?.snapshot?.();
    state.initialSymbolsSignature = symbols ? JSON.stringify({ profiles: symbols.profiles, jsonDrafts: symbols.jsonDrafts }) : "";
  }

  function baseNames(layout = state.layout) {
    return Object.keys(layout).filter((k) => k !== META_KEY).sort();
  }

  function isRows(v) {
    return Array.isArray(v) && v.every((row) => Array.isArray(row));
  }

  function submodeNames(base, layout = state.layout) {
    if (base === TEXT_EDITOR_LAYOUT_NAME) return [DEFAULT_SUBMODE];
    const v = layout[base];
    if (isRows(v)) return [DEFAULT_SUBMODE];
    if (!v || typeof v !== "object" || Array.isArray(v)) return [];
    const names = Object.keys(v).filter((k) => k !== META_KEY && !isVariantSubLayoutKey(k));
    // 只有分体排列时仍可选择所属布局；沿用磁盘中的方案键，不改为显示名称。
    if (getVariantRowsForLayout(v) && !names.includes(DEFAULT_SUBMODE)) names.push(DEFAULT_SUBMODE);
    return names
      .sort((a, b) => {
        if (a === DEFAULT_SUBMODE) return -1;
        if (b === DEFAULT_SUBMODE) return 1;
        const aLayer = a.startsWith(LAYER_SUBMODE_PREFIX);
        const bLayer = b.startsWith(LAYER_SUBMODE_PREFIX);
        if (aLayer !== bLayer) return aLayer ? 1 : -1;
        return a.localeCompare(b);
      });
  }

  function submodeDisplayName(submode) {
    if (submode === DEFAULT_SUBMODE) return "默认";
    return submode.startsWith(LAYER_SUBMODE_PREFIX)
      ? `层：${submode.slice(LAYER_SUBMODE_PREFIX.length)}` : submode;
  }

  function entryDisplayName(key) {
    const parsed = parseEntryKey(key);
    return parsed.submode === DEFAULT_SUBMODE ? parsed.base
      : `${parsed.base} / ${submodeDisplayName(parsed.submode)}`;
  }

  function entryKey(base, submode) {
    return submode && submode !== DEFAULT_SUBMODE ? `${base}:${submode}` : base;
  }

  function allEntryKeys() {
    // 宏切层目标白名单：分体变体条目（__variant__:split）是子布局的属性而非方案，不作目标
    return baseNames().flatMap((base) => submodeNames(base).map((sub) => entryKey(base, sub)));
  }

  function parseEntryKey(key) {
    // 与 app 的 LayoutJsonUtils.parseEntryKey 一致：先剥 __variant__: 前缀，再按第一个冒号切
    const marker = `:${VARIANT_SUBMODE_PREFIX}`;
    const markerIndex = key.indexOf(marker);
    if (markerIndex >= 0) {
      const variantKey = key.slice(markerIndex + marker.length);
      const head = key.slice(0, markerIndex);
      if (variantKey === SPLIT_VARIANT_KEY) {
        const idx = head.indexOf(":");
        if (idx < 0) return { base: head, submode: DEFAULT_SUBMODE, variant: variantKey };
        return { base: head.slice(0, idx), submode: head.slice(idx + 1) || DEFAULT_SUBMODE, variant: variantKey };
      }
    }
    const idx = key.indexOf(":");
    if (idx < 0) return { base: key, submode: DEFAULT_SUBMODE };
    return { base: key.slice(0, idx), submode: key.slice(idx + 1) || DEFAULT_SUBMODE };
  }

  function isVariantSubLayoutKey(key) {
    return String(key).startsWith(VARIANT_SUBMODE_PREFIX);
  }

  function getVariantRowsForLayout(container) {
    const raw = container?.[VARIANT_SUBMODE_PREFIX + SPLIT_VARIANT_KEY];
    return isRows(raw) ? raw : raw && isRows(raw.default) ? raw.default : null;
  }

  // 读取某条目（base+submode）的分体变体行；不存在时返回 null（调用方回退 docked）
  function getVariantRows(base, submode) {
    const v = state.layout[base];
    if (!v || typeof v !== "object" || isRows(v)) return null;
    const container = submode === DEFAULT_SUBMODE ? v : v[submode];
    if (!container || typeof container !== "object" || Array.isArray(container)) return null;
    const raw = container[VARIANT_SUBMODE_PREFIX + SPLIT_VARIANT_KEY];
    if (isRows(raw)) return raw;
    // variant 条目也可能是 {__meta__, default} 形态
    if (raw && typeof raw === "object" && isRows(raw.default)) return raw.default;
    // 不存在时必须返回 null（而非空数组），否则 hasVariantRows 误判、编辑态读到空行
    return null;
  }

  // 读取普通（docked）行，忽略分体编辑态
  function getRowsDockedRows(base, submode) {
    const v = state.layout[base];
    if (isRows(v)) return v;
    if (!v || typeof v !== "object") return [];
    return unwrapRows(v[submode] ?? v.default ?? v[""]);
  }

  function hasVariantRows(base, submode) {
    return getVariantRows(base, submode) != null;
  }

  // 写入分体变体行。布局本体是扁平数组时先升格为 { default: rows } 结构
  function setVariantRows(base, submode, rows) {
    let v = state.layout[base];
    if (!v || typeof v !== "object" || isRows(v)) {
      v = { default: isRows(v) ? v : [] };
      state.layout[base] = v;
    }
    const containerKey = submode === DEFAULT_SUBMODE ? null : submode;
    let container;
    if (!containerKey) {
      container = v;
    } else {
      if (!v[containerKey] || isRows(v[containerKey])) {
        v[containerKey] = { default: isRows(v[containerKey]) ? v[containerKey] : [] };
      }
      container = v[containerKey];
    }
    container[VARIANT_SUBMODE_PREFIX + SPLIT_VARIANT_KEY] = rows;
  }

  function deleteVariantRows(base, submode) {
    const v = state.layout[base];
    if (!v || typeof v !== "object") return;
    const container = submode === DEFAULT_SUBMODE ? v : v[submode];
    if (container && typeof container === "object" && !Array.isArray(container)) {
      delete container[VARIANT_SUBMODE_PREFIX + SPLIT_VARIANT_KEY];
    }
  }

  function buildMonetResourceIds() {
    const out = [];
    const pushRange = (prefix, values) => values.forEach((v) => out.push(`${prefix}_${v}`));
    pushRange("system_neutral1", [0, 10, 50, 100, 200, 300, 400, 500, 600, 700, 800, 900, 1000]);
    pushRange("system_neutral2", [0, 10, 50, 100, 200, 300, 400, 500, 600, 700, 800, 900, 1000]);
    pushRange("system_accent1", [0, 10, 50, 100, 200, 300, 400, 500, 600, 700, 800, 900, 1000]);
    pushRange("system_accent2", [0, 10, 50, 100, 200, 300, 400, 500, 600, 700, 800, 900, 1000]);
    pushRange("system_accent3", [0, 10, 50, 100, 200, 300, 400, 500, 600, 700, 800, 900, 1000]);
    [
      "system_primary", "system_primary_light", "system_primary_dark",
      "system_on_primary", "system_on_primary_light", "system_on_primary_dark",
      "system_secondary_container", "system_secondary_container_light", "system_secondary_container_dark",
      "system_on_surface", "system_on_surface_light", "system_on_surface_dark",
      "system_on_surface_variant", "system_on_surface_variant_light", "system_on_surface_variant_dark",
      "system_surface_container", "system_surface_container_low", "system_surface_container_lowest",
      "system_surface_container_high", "system_surface_container_highest",
      "system_surface_container_light", "system_surface_container_dark",
      "system_surface_container_high_light", "system_surface_container_high_dark",
      "system_surface_container_highest_light", "system_surface_container_highest_dark",
      "system_surface_bright", "system_surface_bright_light", "system_surface_bright_dark",
      "system_surface_dim"
    ].forEach((v) => out.push(v));
    return out;
  }

  function unwrapRows(candidate) {
    if (isRows(candidate)) return candidate;
    if (candidate && typeof candidate === "object") {
      if (isRows(candidate.default)) return candidate.default;
      if (isRows(candidate[""])) return candidate[""];
    }
    return [];
  }

  function getRows(base = state.selectedBase, submode = state.selectedSubmode) {
    if (base === TEXT_EDITOR_LAYOUT_NAME) return getRowsDockedRows(base, DEFAULT_SUBMODE);
    // 分体编辑态：读写当前条目的 __variant__:split 行（回退链 Split → [Split, Docked]）
    if (state.editingSplit) {
      const variantRows = getVariantRows(base, submode);
      if (variantRows) return variantRows;
    }
    const v = state.layout[base];
    if (isRows(v)) return v;
    if (!v || typeof v !== "object") return [];
    return unwrapRows(v[submode] ?? v.default ?? v[""]);
  }

  function getRowsByEntryKey(key) {
    const parsed = parseEntryKey(key);
    return getRows(parsed.base, parsed.submode);
  }

  function setRows(base, submode, rows) {
    if (base === TEXT_EDITOR_LAYOUT_NAME) submode = DEFAULT_SUBMODE;
    if (state.editingSplit && base !== TEXT_EDITOR_LAYOUT_NAME) {
      setVariantRows(base, submode, rows);
      return;
    }
    if (submode === DEFAULT_SUBMODE) {
      const existing = state.layout[base];
      if (isRows(existing) || !existing || typeof existing !== "object") {
        state.layout[base] = rows;
      } else {
        existing.default = rows;
      }
      return;
    }
    if (!state.layout[base] || isRows(state.layout[base])) {
      state.layout[base] = { default: isRows(state.layout[base]) ? state.layout[base] : [] };
    }
    state.layout[base][submode] = rows;
  }

  function getMetaContainer(base, submode = state.selectedSubmode, create = false) {
    // TextKeyboard 按子布局本体读取高度和辅助栏；分体条目只保存排列。
    // 保留导入的变体元数据，但不能将可视化设置写进运行时不读取的位置。
    const v = state.layout[base];
    if (submode === DEFAULT_SUBMODE) {
      if (isRows(v)) {
        if (!create) return null;
        state.layout[base] = { default: v, [META_KEY]: {} };
        return state.layout[base][META_KEY];
      }
      if (!v || typeof v !== "object") return null;
      if (!v[META_KEY] && create) v[META_KEY] = {};
      return v[META_KEY] || null;
    }
    if (!v || typeof v !== "object" || isRows(v)) return null;
    const sub = v[submode];
    if (isRows(sub)) {
      if (!create) return null;
      v[submode] = { default: sub, [META_KEY]: {} };
      return v[submode][META_KEY];
    }
    if (!sub || typeof sub !== "object") return null;
    if (!sub[META_KEY] && create) sub[META_KEY] = {};
    return sub[META_KEY] || null;
  }

  function getHeightOverride(base = state.selectedBase, submode = state.selectedSubmode) {
    const meta = getMetaContainer(base, submode, false);
    const n = Number(meta?.[HEIGHT_KEY]);
    return Number.isFinite(n) && n >= 10 && n <= 90 ? Math.round(n) : "";
  }

  function getHeightOverrideLandscape(base = state.selectedBase, submode = state.selectedSubmode) {
    const meta = getMetaContainer(base, submode, false);
    const n = Number(meta?.[HEIGHT_KEY_LANDSCAPE]);
    return Number.isFinite(n) && n >= 10 && n <= 90 ? Math.round(n) : "";
  }

  function setHeightOverrideLandscape(base, submode, rawValue) {
    const raw = String(rawValue ?? "").trim();
    if (!raw) {
      const meta = getMetaContainer(base, submode, false);
      if (meta) delete meta[HEIGHT_KEY_LANDSCAPE];
      return;
    }
    const n = Number(raw);
    if (!Number.isInteger(n) || n < 10 || n > 90) throw new Error("横屏键盘高度 override 必须是 10..90 的整数");
    getMetaContainer(base, submode, true)[HEIGHT_KEY_LANDSCAPE] = n;
  }

  function setHeightOverride(base, submode, rawValue) {
    const raw = String(rawValue ?? "").trim();
    if (!raw) {
      const meta = getMetaContainer(base, submode, false);
      if (meta) delete meta[HEIGHT_KEY];
      return;
    }
    const n = Number(raw);
    if (!Number.isInteger(n) || n < 10 || n > 90) throw new Error("键盘高度 override 必须是 10..90 的整数");
    getMetaContainer(base, submode, true)[HEIGHT_KEY] = n;
  }

  function normalizeLayoutObject(obj) {
    if (!obj || typeof obj !== "object" || Array.isArray(obj)) throw new Error("Layout JSON 必须是对象");
    const names = baseNames(obj);
    if (!names.length) throw new Error("至少需要一个布局");
    names.forEach((base) => {
      const v = obj[base];
      if (isRows(v)) {
        validateRows(v, base);
      } else if (v && typeof v === "object" && !Array.isArray(v)) {
        const subs = Object.keys(v).filter((k) => k !== META_KEY && !isVariantSubLayoutKey(k));
        const variantKeys = Object.keys(v).filter(isVariantSubLayoutKey);
        if (!subs.length && !variantKeys.length) throw new Error(`布局 ${base} 至少需要一个子模式`);
        subs.forEach((sub) => {
          const rows = unwrapRows(v[sub]);
          validateRows(rows, entryKey(base, sub));
          // 子布局自己的辅助栏也可能来自旧网页的嵌套 keys 格式。
          validateAuxBarMeta(v[sub]?.[META_KEY]?.[AUX_BAR_KEY], entryKey(base, sub));
        });
        // 分体变体条目（__variant__:split）：行数组或 {__meta__, default}
        variantKeys.forEach((variantKey) => {
          const rows = unwrapRows(v[variantKey]);
          validateRows(rows, `${entryKey(base, "")}${variantKey}`);
          const variantMeta = v[variantKey] && typeof v[variantKey] === "object" && !Array.isArray(v[variantKey])
            ? v[variantKey][META_KEY]
            : null;
          if (variantMeta) validateMeta(variantMeta, `${base}${variantKey}`);
        });
        validateMeta(v[META_KEY], base);
      } else {
        throw new Error(`布局 ${base} 格式无效`);
      }
    });
    return obj;
  }

  function validateRows(rows, name) {
    if (!isRows(rows)) throw new Error(`布局 ${name} 不是有效行数组`);
    rows.forEach((row, ri) => {
      row.forEach((key, ki) => {
        if (!key || typeof key !== "object" || Array.isArray(key)) {
          throw new Error(`布局 ${name} 第 ${ri + 1} 行第 ${ki + 1} 个按键不是对象`);
        }
        if (key.rowHeightPercent != null) normalizeRowHeightKey(key);
      });
    });
  }

  // 与 app LayoutJsonUtils.legacySwipeTargetsUp 一致（4eae6539）：
  // 只有上划一侧有槽位（上划宏或上滑标签）时旧字段跟到上滑，否则落到下滑。
  // 主题「标点位置」与「符号划动方向」绝不参与判定。
  function legacySwipeTargetsUp(hasUpMacro, hasDownMacro, hasUpLabel, hasDownLabel) {
    return (hasUpMacro || hasUpLabel) && !(hasDownMacro || hasDownLabel);
  }

  function supportsKeyActions(type) {
    return type !== "PlaceholderKey";
  }
  const hasSwipeMacro = value => Array.isArray(value?.macro) && value.macro.length > 0;
  const hasSwipeText = value => typeof value === "string" && value.trim() !== "";
  const swipePairs = type => [["swipeUp", "swipeDown", "swipe", hasSwipeMacro],
    ["swipeUpLabel", "swipeDownLabel", type === "MacroKey" ? "altLabel" : "swipeLabel", hasSwipeText]];

  function equalLayoutValue(first, second) {
    if (first === second) return true;
    if (!first || !second || typeof first !== "object" || typeof second !== "object" || Array.isArray(first) !== Array.isArray(second)) return false;
    const keys = Object.keys(first);
    return keys.length === Object.keys(second).length && keys.every(name => Object.hasOwn(second, name) && equalLayoutValue(first[name], second[name]));
  }

  function swipeOrigin(key, fallback) {
    const clues = ["swipeUp", "swipeDown", "swipeUpLabel", "swipeDownLabel"].map(name => Object.hasOwn(key, name));
    return clues.some(Boolean) ? legacySwipeTargetsUp(...clues) : fallback;
  }

  function ambiguousSwipe(key, type) {
    return supportsKeyActions(type) && swipeOrigin(key, null) === null &&
      swipePairs(type).some(([, , legacy, configured]) => configured(key[legacy]));
  }

  function swipeKeyNeedsOrigin(key) {
    if (typeof key?.type !== "string") return false;
    const nested = key.composeOverride;
    return ambiguousSwipe(key, key.type) || (!!nested && typeof nested === "object" && !Array.isArray(nested) &&
      ambiguousSwipe(nested, Object.hasOwn(nested, "type") ? nested.type : key.type));
  }

  function swappedSwipeFields(key, type, fallback) {
    if (!supportsKeyActions(type)) return null;
    const pairs = swipePairs(type);
    if (!pairs.some(([up, down, legacy, configured]) => {
      if (!Object.hasOwn(key, up) && !Object.hasOwn(key, down)) return configured(key[legacy]);
      return !equalLayoutValue(configured(key[up]) ? key[up] : null, configured(key[down]) ? key[down] : null);
    })) return null;
    const result = { ...key };
    const legacyUp = swipeOrigin(key, fallback);
    for (const [up, down, legacy, configured] of pairs) {
      if (Object.hasOwn(key, up) || Object.hasOwn(key, down)) {
        if (Object.hasOwn(key, up)) result[down] = key[up]; else delete result[down];
        if (Object.hasOwn(key, down)) result[up] = key[down]; else delete result[up];
      } else if (configured(key[legacy])) {
        if (typeof legacyUp !== "boolean") throw new Error("请先选择旧单槽划动原来对应的方向。");
        result[legacyUp ? down : up] = key[legacy];
        delete result[legacy];
      }
    }
    return result;
  }

  function swappedSwipeKey(key, fallback) {
    if (typeof key?.type !== "string") return null;
    const result = swappedSwipeFields(key, key.type, fallback);
    const nested = key.composeOverride;
    if (!nested || typeof nested !== "object" || Array.isArray(nested)) return result;
    const override = swappedSwipeFields(nested, Object.hasOwn(nested, "type") ? nested.type : key.type, fallback);
    return override ? { ...(result || key), composeOverride: override } : result;
  }

  // 与 app migrateDirectionalSwipeFields 一致：只有带方向线索的键才迁移
  // （旧标签非空，或已有任一方向宏/方向标签）；SpaceKey 不参与。
  // 宏与标签分别判断：各自已有方向字段时删旧字段，否则迁移旧字段。
  function migrateDirectionalSwipeFieldsForKey(key) {
    const type = String(key?.type || "").trim();
    if (!keyTypeCapabilities(type).hasDirectionalSwipeActions) return false;
    const legacyLabelField = type === "MacroKey" ? "altLabel" : "swipeLabel";
    const hasNewMacro = key.swipeUp != null || key.swipeDown != null;
    const hasNewLabel = key.swipeUpLabel != null || key.swipeDownLabel != null;
    const legacyLabel = key[legacyLabelField];
    const hasLegacyLabel = typeof legacyLabel === "string" ? legacyLabel.trim() !== "" : legacyLabel != null;
    if (!hasLegacyLabel && !hasNewMacro && !hasNewLabel) return false;
    let changed = false;
    const targetsUp = legacySwipeTargetsUp(
      key.swipeUp != null, key.swipeDown != null,
      key.swipeUpLabel != null, key.swipeDownLabel != null
    );
    if (hasNewMacro) {
      if ("swipe" in key) { delete key.swipe; changed = true; }
    } else if ("swipe" in key) {
      key[targetsUp ? "swipeUp" : "swipeDown"] = key.swipe;
      delete key.swipe;
      changed = true;
    }
    if (hasNewLabel) {
      if (legacyLabelField in key) { delete key[legacyLabelField]; changed = true; }
    } else if (legacyLabelField in key) {
      key[targetsUp ? "swipeUpLabel" : "swipeDownLabel"] = key[legacyLabelField];
      delete key[legacyLabelField];
      changed = true;
    }
    return changed;
  }

  // validateRows / validateAuxBarMeta 内已逐键迁移（含 composeOverride 嵌套）；
  // 保留本函数供其它调用方（如合成嵌套编辑保存）复用。
  function migrateDirectionalSwipeFieldsInRows(rows) {
    let changed = false;
    (rows || []).forEach((row) => (row || []).forEach((key) => {
      if (!key || typeof key !== "object" || Array.isArray(key)) return;
      if (migrateDirectionalSwipeFieldsForKey(key)) changed = true;
      // 合成覆盖内的嵌套键同样迁移（与 app migrateKey 递归一致）
      const nested = key.composeOverride;
      if (nested && typeof nested === "object" && !Array.isArray(nested)) {
        const copy = { ...nested, type: nested.type || key.type };
        if (migrateDirectionalSwipeFieldsForKey(copy)) {
          if (nested.type == null) delete copy.type;
          key.composeOverride = copy;
          changed = true;
        }
      }
    }));
    return changed;
  }

  function validateMeta(meta, name) {
    if (meta == null) return;
    if (typeof meta !== "object" || Array.isArray(meta)) throw new Error(`布局 ${name} 的 ${META_KEY} 必须是对象`);
    const n = meta[HEIGHT_KEY];
    if (n != null) {
      if (!Number.isInteger(Number(n)) || Number(n) < 10 || Number(n) > 90) {
        throw new Error(`布局 ${name} 的 ${HEIGHT_KEY} 必须是 10..90`);
      }
      meta[HEIGHT_KEY] = Number(n);
    }
    const landscape = meta[HEIGHT_KEY_LANDSCAPE];
    if (landscape != null) {
      if (!Number.isInteger(Number(landscape)) || Number(landscape) < 10 || Number(landscape) > 90) {
        throw new Error(`布局 ${name} 的 ${HEIGHT_KEY_LANDSCAPE} 必须是 10..90`);
      }
      meta[HEIGHT_KEY_LANDSCAPE] = Number(landscape);
    }
    validateAuxBarMeta(meta[AUX_BAR_KEY], name);
  }

  function validateAuxBarMeta(auxBar, name) {
    if (auxBar == null) return;
    if (typeof auxBar !== "object" || Array.isArray(auxBar)) {
      throw new Error(`布局 ${name} 的 ${AUX_BAR_KEY} 必须是对象`);
    }
    const position = auxBar.position;
    if (position != null && !AUX_BAR_POSITIONS.includes(position)) {
      throw new Error(`布局 ${name} 的 ${AUX_BAR_KEY}.position 必须是 ${AUX_BAR_POSITIONS.join("/")}`);
    }
    // 没有位置和按键时为停用配置；保留未知扩展字段供再次启用或往返。
    if (position == null && auxBar.keys == null) return;
    const size = auxBar.size_percent;
    if (position != null && position !== "above_preedit") {
      if (!Number.isFinite(Number(size)) || Number(size) < 5 || Number(size) > 95) {
        throw new Error(`布局 ${name} 的 ${AUX_BAR_KEY}.size_percent 必须是 5..95`);
      }
    }
    if (auxBar.keys != null) {
      const normalizedKeys = normalizeAuxBarKeys(auxBar);
      if (!normalizedKeys.length) {
        throw new Error(`布局 ${name} 的 ${AUX_BAR_KEY}.keys 必须是按键数组（单行嵌套或扁平）`);
      }
      normalizedKeys.forEach((key, ki) => {
        if (!key || typeof key !== "object" || Array.isArray(key)) {
          throw new Error(`布局 ${name} 的 ${AUX_BAR_KEY}.keys 第 ${ki + 1} 个按键不是对象`);
        }
        if (key.rowHeightPercent != null) normalizeRowHeightKey(key);
      });
      // TextKeyboard.parseAuxBarKeys 包装这一维数组为一行；旧网页的嵌套格式在导入时修复。
      auxBar.keys = normalizedKeys;
    }
  }

  function normalizeAuxBarTabVisibleCount(value) {
    const count = typeof value === "number" || (typeof value === "string" && value.trim()) ? Number(value) : NaN;
    return Number.isFinite(count) ? Math.min(9, Math.max(3, count)) : 6.5;
  }

  function normalizeAuxBarKeys(auxBar) {
    if (!Array.isArray(auxBar.keys) || !auxBar.keys.length) return [];
    const keys = auxBar.keys.length === 1 && Array.isArray(auxBar.keys[0])
      ? auxBar.keys[0] // 兼容旧网页导出的单行嵌套格式。
      : auxBar.keys;
    if (keys.every((key) => key && typeof key === "object" && !Array.isArray(key))) {
      // App 读取与导出的格式始终是一维 keys: [...keys...]。
      return deepClone(keys);
    }
    return [];
  }

  function normalizeAuxBarMeta(auxBar) {
    if (!auxBar || typeof auxBar !== "object" || Array.isArray(auxBar)) return null;
    const position = AUX_BAR_POSITIONS.includes(auxBar.position) ? auxBar.position : null;
    const keys = normalizeAuxBarKeys(auxBar);
    if (!position && !keys.length) return null;
    const out = {};
    if (position) {
      out.position = position;
      if (position === "above_preedit") {
        out.size_percent = 0;
      } else {
        const size = Number(auxBar.size_percent);
        out.size_percent = Number.isFinite(size) ? Math.min(95, Math.max(5, size)) : 15;
      }
    }
    const tabVisibleCount = normalizeAuxBarTabVisibleCount(auxBar.tab_visible_count);
    if (tabVisibleCount !== 6.5) out.tab_visible_count = tabVisibleCount;
    if (auxBar.pin_last_key === true) out.pin_last_key = true;
    if (keys.length) out.keys = keys;
    return out;
  }

  function getAuxBarMeta(base = state.selectedBase, submode = state.selectedSubmode, create = false) {
    // 辅助栏属于子布局，普通/分体共用；高度等其它元数据仍可属于分体排列。
    const meta = getMetaContainer(base, submode, create, false);
    if (!meta) return null;
    if (!meta[AUX_BAR_KEY]) {
      if (!create) return null;
      meta[AUX_BAR_KEY] = {};
    }
    return meta[AUX_BAR_KEY];
  }

  function getAuxBarConfig(base = state.selectedBase, submode = state.selectedSubmode) {
    const auxBar = getAuxBarMeta(base, submode, false);
    const normalized = normalizeAuxBarMeta(auxBar);
    return normalized && normalized.position ? {
      position: normalized.position,
      sizePercent: normalized.size_percent,
      tabVisibleCount: normalizeAuxBarTabVisibleCount(normalized.tab_visible_count),
      pinLastKey: normalized.pin_last_key === true
    } : null;
  }

  function setAuxBarConfig(base, submode, config) {
    if (!config || !AUX_BAR_POSITIONS.includes(config.position)) {
      // 清除位置配置时保留自定义按键与未知扩展字段。
      const auxBar = getAuxBarMeta(base, submode, false);
      if (!auxBar) return;
      const keys = normalizeAuxBarKeys(auxBar);
      for (const field of ["position", "size_percent", "tab_visible_count", "pin_last_key", "keys"]) delete auxBar[field];
      if (keys.length) auxBar.keys = keys;
      if (!Object.keys(auxBar).length) {
        const meta = getMetaContainer(base, submode, false, false);
        if (meta) delete meta[AUX_BAR_KEY];
      }
      return;
    }
    const auxBar = getAuxBarMeta(base, submode, true);
    const keepKeys = Array.isArray(auxBar.keys) && auxBar.keys.length ? deepClone(auxBar.keys) : null;
    const normalized = normalizeAuxBarMeta({
      position: config.position,
      size_percent: config.position === "above_preedit" ? 0 : config.sizePercent,
      tab_visible_count: config.tabVisibleCount ?? auxBar.tab_visible_count,
      pin_last_key: config.pinLastKey ?? auxBar.pin_last_key,
      keys: keepKeys
    }) || { position: config.position };
    delete auxBar.position;
    delete auxBar.size_percent;
    delete auxBar.tab_visible_count;
    delete auxBar.pin_last_key;
    delete auxBar.keys;
    Object.assign(auxBar, normalized);
  }

  function getAuxBarKeys(base = state.selectedBase, submode = state.selectedSubmode) {
    const auxBar = getAuxBarMeta(base, submode, false);
    const normalized = normalizeAuxBarMeta(auxBar);
    return normalized?.keys || [];
  }

  function setAuxBarKeys(base, submode, keys) {
    const auxBar = getAuxBarMeta(base, submode, true);
    // TextKeyboard.parseAuxBarKeys 需要一维按键数组。
    const flat = Array.isArray(keys) ? keys : [];
    const cleanKeys = deepClone(flat).filter((key) => key && typeof key === "object" && !Array.isArray(key));
    if (cleanKeys.length) {
      auxBar.keys = cleanKeys;
    } else {
      delete auxBar.keys;
    }
    if (!Object.keys(auxBar).length) {
      const meta = getMetaContainer(base, submode, false, false);
      if (meta) delete meta[AUX_BAR_KEY];
    }
  }

  function syncSplitModeCheckbox() {
    const box = el("layout-split-mode");
    if (!box) return;
    const textEditor = state.selectedBase === TEXT_EDITOR_LAYOUT_NAME;
    box.checked = !textEditor && !!state.editingSplit;
    box.disabled = textEditor;
    const addBtn = el("layout-add-layout");
    if (addBtn) addBtn.disabled = !textEditor && !!state.editingSplit;
  }

  function ensureSelection() {
    const bases = baseNames();
    if (!bases.includes(state.selectedBase)) state.selectedBase = bases[0] || "default";
    const subs = submodeNames(state.selectedBase);
    if (!subs.includes(state.selectedSubmode)) state.selectedSubmode = subs[0] || DEFAULT_SUBMODE;
  }

  function previewLetterCase(text, literal = false) {
    const value = typeof text === "string" ? text : "";
    if (!/^[A-Za-z]$/.test(value)) return value;
    if (state.previewShift || state.layoutUppercaseLetters) return value.toUpperCase();
    return literal ? value : value.toLowerCase();
  }

  function normalizeSharedLetters(letters) {
    if (!Array.isArray(letters)) return null;
    if (!letters.length) return [];
    if (letters.length < 2 || letters.length > 4
        || letters.some(letter => typeof letter !== "string" || !/^[A-Za-z]$/.test(letter))) return null;
    const normalized = letters.map(letter => letter.toLowerCase());
    return new Set(normalized).size === normalized.length ? normalized : null;
  }

  function customSharedMacroLabel(key, letters) {
    const label = typeof key.label === "string" ? key.label : "";
    return label.trim() && label !== letters.join(" ").toUpperCase() ? label : "";
  }

  function previewSharedLetterTitle(key) {
    if (!keyTypeCapabilities(key.type).hasSharedLetters) return "";
    const letters = normalizeSharedLetters(key.sharedLetters);
    if (!letters?.length) return "";
    const label = key.type === "MacroKey" ? customSharedMacroLabel(key, letters) : "";
    const shared = letters.join(" ");
    return label || (state.previewShift || state.layoutUppercaseLetters ? shared.toUpperCase() : shared);
  }

  function previewTitleFromObj(key) {
    if (!key || typeof key !== "object") return "?";
    if (key.type === "AlphabetKey" || key.type === "MacroKey") {
      const display = keyFaceDisplayText(key);
      if (display) return display;
      const shared = previewSharedLetterTitle(key);
      if (shared) return shared;
    }
    switch (key.type) {
      case "PlaceholderKey": return key.main || key.alt || "";
      case "CapsKey": return "⇧";
      case "LayoutSwitchKey": return key.label || "?123";
      case "LayerSwitchKey": return key.label || "?123";
      case "CommaKey": return ",";
      case "LanguageKey": return "🌐";
      case "SpaceKey": {
        // 实机写的是输入法方案名（TextKeyboard.updateSpaceKeyLabel），网页拿不到运行时方案名：
        // 有布局自定义标签就用它，否则给一个中性占位，绝不把内部 base 名（default 之类）画上去。
        if (typeof key.label === "string" && key.label.trim()) return key.label;
        if (typeof key.main === "string" && key.main.trim()) return key.main;
        return "空格";
      }
      case "SymbolKey": return key.label || ".";
      case "ReturnKey": return "↵";
      case "BackspaceKey": return "⌫";
      case "NumPadKey": return key.label || "0";
      case "MiniSpaceKey": return "␣";
      case "AlphabetKey": {
        const label = key.main || "?";
        return key.tap && !/^[A-Za-z]$/.test(singleFcitxTapCode(key) || "")
          ? label : previewLetterCase(label, key.literalMain === true);
      }
      case "MacroKey": {
        const label = key.label || "M";
        return /^[A-Za-z]$/.test(singleFcitxTapCode(key) || "") ? previewLetterCase(label) : label;
      }
      default:
        return editorKeyLabel(key);
    }
  }

  function editorKeyLabel(key) {
    if (!key || typeof key !== "object") return "?";
    if (key.type === "PlaceholderKey") return key.main || key.alt || "·";
    if (typeof key.type === "string") {
      switch (key.type) {
        case "CapsKey": return "Caps";
        case "LayoutSwitchKey": return key.label || "?123";
        case "LayerSwitchKey": return key.label || "?123";
        case "CommaKey": return ",";
        case "LanguageKey": return "Lang";
        case "SpaceKey": return "Space";
        case "SymbolKey": return key.label || ".";
        case "ReturnKey": return "Enter";
        case "BackspaceKey": return "⌫";
        case "NumPadKey": return key.label || "0";
        case "MiniSpaceKey": return "Space";
        case "AlphabetKey": return key.main || "?";
        case "MacroKey": return key.label || "M";
        default: return key.type;
      }
    }
    if (typeof key.main === "string" && key.main) return key.main;
    return "?";
  }

  function keySubText(key) {
    if (!key || typeof key !== "object") return "";
    if (key.type === "AlphabetKey") return key.alt || "";
    if (key.type === "PlaceholderKey") return key.alt || "";
    // MacroKey 副文本优先方向标签（app altText/altText1），旧 altLabel 只作兼容回退
    if (key.type === "MacroKey") {
      if (key.swipeUpLabel != null || key.swipeDownLabel != null) return key.swipeUpLabel || key.swipeDownLabel || "";
      return key.altLabel || "";
    }
    // 方向性键：上标签恒在上、下标签恒在下（app 4eae6539，不再读标点位置）；
    // 预览 hint 行同时展示两侧，副文本取上标签
    if (key.swipeUpLabel || key.swipeDownLabel) return key.swipeUpLabel || key.swipeDownLabel || "";
    if (key.swipeLabel) return key.swipeLabel;
    return "";
  }

  // 原生副标签是键面内容；编辑提示圆点是独立的一层，不能控制副标签或添加箭头。
  function keySwipeHintHtml(key, layout = resolvePreviewAltTextLayout(key, state.themeAppSync.punctPos, 0), colors = resolvePreviewColorsForKey(key)) {
    return layout.labels.map(label => `<span class="layout-key-alt layout-key-native-alt native-alt-${label.position}${label.position === "bottom-center" ? " bottom" : ""}" style="color:${escapeAttr(colors.altTextCss)};--native-label-top:${label.topInset}px;--native-label-height:${layout.labelHeight}px">${escapeHtml(label.text)}</span>`).join("");
  }

  // 分体预览：奇数字符行复制几何中间键（app splitKeyboardDuplicateMiddleKey 默认开）。
  // 复制键带 __dupOf 指回原键下标，点击编辑仍落到原键。
  function duplicateMiddleKeyForPreview(row) {
    if (row?.[0]?.splitRowDisabled === true) return row;
    if (!row || row.length < 3 || row.length % 2 === 0) return row;
    if (row.some((k) => k.type === "SpaceKey" || k.type === "MiniSpaceKey")) return row;
    if (row.some((k) => k.splitAfter === true)) return row;
    const midIndex = Math.floor(row.length / 2);
    const mid = row[midIndex];
    const pureCharMacro = mid.type === "MacroKey" && (() => {
      const steps = mid?.tap?.macro || [];
      return steps.length > 0 && steps.every((s) => s.type === "text" || s.type === "tap");
    })();
    if (mid.type !== "AlphabetKey" && !pureCharMacro) return row;
    const copy = { ...mid, __dupOf: midIndex };
    return [...row.slice(0, midIndex + 1), copy, ...row.slice(midIndex + 1)];
  }

  function previewMainFontMaxForKey(key) {
    if (key?.type === "SpaceKey") return 13;
    if (key?.type === "LayoutSwitchKey" || key?.type === "LayerSwitchKey" || key?.type === "NumPadKey") return 16;
    return 23;
  }

  function previewFontHeight(size, weight) {
    if (typeof document.createElement !== "function") return size;
    const canvas = previewFontHeight.canvas || (previewFontHeight.canvas = document.createElement("canvas"));
    const context = canvas.getContext?.("2d");
    if (!context) return size;
    context.font = `${weight} ${size}px -apple-system, BlinkMacSystemFont, "Segoe UI", Arial, sans-serif`;
    const metrics = context.measureText("Hg");
    const height = Number(metrics.fontBoundingBoxAscent) + Number(metrics.fontBoundingBoxDescent);
    return Number.isFinite(height) && height > 0 ? height : size;
  }

  function previewCharacterForKey(key) {
    if (key?.type === "AlphabetKey") return typeof key.main === "string" ? key.main : "";
    if (key?.type !== "MacroKey") return "";
    // LayoutJsonUtils constructs MacroKey.character from baseLabel first. Explicit
    // displayText is only its fallback when the label is empty, and a map must be
    // resolved for the selected source before testing whether it is one ASCII letter.
    if (typeof key.label === "string" && key.label.length) return key.label;
    if (typeof key.displayText === "string") return key.displayText;
    if (key.displayText && typeof key.displayText === "object" && !Array.isArray(key.displayText)) {
      for (const candidate of [...new Set([state.selectedSubmode, "default", ""])]) {
        const value = key.displayText[candidate];
        if (value != null && ["string", "number", "boolean"].includes(typeof value)) return String(value);
      }
    }
    return "";
  }

  function resolvePreviewAltTextLayout(key, preferred = "bottom", keyHeight = 0, scale = 1, appearanceKey = key) {
    const prefs = state.themeAppSync;
    const radius = Math.max(0, Number(prefs.keyRadius) || 0) * scale;
    const safeH = Math.max(3 * scale, Math.min(radius * 0.5, 12 * scale));
    const safeTop = Math.max(scale, Math.min(radius * 0.2, 4 * scale));
    const labelHeight = previewFontHeight(10.666667 * scale, 700);
    const mainHeight = Math.max(previewFontHeight(previewMainFontMaxForKey(appearanceKey) * scale, 600),
      ["CapsKey", "BackspaceKey", "ReturnKey", "LanguageKey", "MiniSpaceKey"].includes(key?.type) ? 24 * scale : 0);
    const result = { mode: "none", labels: [], moveMain: false, labelHeight, mainHeight, safeH, safeTop,
      mainBottomInset: labelHeight + 2 * scale };
    if (!key || prefs.showKeyAltLabels === false) return result;
    // Only branches that resolve an old slot into an explicit direction need this projection.
    const presentation = { ...key };
    if (key.type !== "AlphabetKey" && key.type !== "SpaceKey"
        && [key.swipeUp, key.swipeDown, key.swipeUpLabel, key.swipeDownLabel].some(value => value != null)) {
      migrateDirectionalSwipeFieldsForKey(presentation);
    }
    const rawUp = presentation.swipeUpLabel;
    const rawDown = presentation.swipeDownLabel;
    const directional = rawUp != null || rawDown != null;
    const nonBlank = text => typeof text === "string" && /\S/.test(text);
    const rawLabels = directional ? [
      ...(nonBlank(rawUp) ? [{ text: rawUp, direction: "up" }] : []),
      ...(nonBlank(rawDown) ? [{ text: rawDown, direction: "down" }] : []),
    ] : nonBlank(keySubText(presentation)) ? [{ text: keySubText(presentation), direction: "plain" }] : [];
    if (!rawLabels.length) return result;
    const character = previewCharacterForKey(key);
    if (!/^[A-Za-z]$/.test(character)) preferred = "bottom";
    if (!directional && preferred === "none") return result;
    const side = prefs.altLabelSide === "left" ? "left" : "right";
    const stacked = mainHeight + labelHeight + scale;
    const compact = Math.max(mainHeight, labelHeight + safeTop);
    const fitsStack = keyHeight <= 0 || keyHeight >= stacked;
    const fitsCorner = keyHeight <= 0 || keyHeight >= compact;
    let mode;
    if (prefs.altLabelOnSide) {
      mode = directional && rawLabels.length > 1 ? `corners-${side}`
        : `${(directional ? rawLabels[0].direction === "down" : preferred === "bottom") ? "bottom" : "top"}-${side}`;
    } else if (directional) {
      if (rawLabels.length > 1) mode = fitsStack ? "top-bottom" : fitsCorner ? "corners-right" : "none";
      else if (rawLabels[0].direction === "down") mode = fitsStack ? "bottom" : fitsCorner ? "bottom-right" : "none";
      else mode = fitsStack ? "top-center" : fitsCorner ? "top-right" : "none";
    } else if (preferred === "bottom" || preferred === "top-center") {
      mode = fitsStack ? preferred : fitsCorner ? "top-right" : "none";
    } else mode = fitsCorner ? "top-right" : "none";
    result.mode = mode;
    if (mode === "none") return result;
    result.moveMain = mode === "bottom" && prefs.moveMainTextForAltLabel !== false;
    result.labels = rawLabels.map(label => {
      const position = mode === "top-bottom" ? (label.direction === "down" ? "bottom-center" : "top-center")
        : mode.startsWith("corners-") ? `${label.direction === "down" ? "bottom" : "top"}-${mode.slice("corners-".length)}`
        : mode === "bottom" ? "bottom-center" : mode;
      return { ...label, position, topInset: mode === "top-bottom" ? 0 : safeTop };
    });
    return result;
  }

  function resolvePreviewPunctPlacement(key, preferred, keyHeight, scale = 1) {
    return resolvePreviewAltTextLayout(key, preferred, keyHeight, scale).mode;
  }

  // text_editor 是文本编辑底部栏的布局（app TextEditingLayoutLoader.LAYOUT_NAME），
  // 与普通键盘布局同属一份布局 JSON，编辑器内可直接增删改（baseNames 通用入口已覆盖）。
  const TEXT_EDITOR_LAYOUT_NAME = "text_editor";

  function renderSelectors() {
    ensureSelection();
    const entries = allEntryKeys();
    const copySourceNode = el("layout-copy-source");
    if (copySourceNode) {
      copySourceNode.innerHTML = entries.map((k) => `<option value="${escapeAttr(k)}">${escapeHtml(entryDisplayName(k))}</option>`).join("");
      copySourceNode.value = entryKey(state.selectedBase, state.selectedSubmode);
    }
    el("layout-height-override").value = getHeightOverride();
    const landscapeInput = el("layout-height-override-landscape");
    if (landscapeInput) landscapeInput.value = getHeightOverrideLandscape();
    syncSplitModeCheckbox();
  }

  // 键盘高度 override 的缩放系数：相对当前方向的基准百分比
  function previewHeightPercentOf(layoutElement, landscape) {
    const meta = layoutElement && !Array.isArray(layoutElement) && layoutElement[META_KEY];
    if (!meta || typeof meta !== "object" || Array.isArray(meta)) return null;
    const read = (field) => {
      const raw = meta[field];
      if (typeof raw !== "number" && (typeof raw !== "string" || !/^[+-]?\d+$/.test(raw))) return null;
      const value = Number(raw);
      return Number.isInteger(value) && value >= 10 && value <= 90 ? value : null;
    };
    return landscape ? read(HEIGHT_KEY_LANDSCAPE) ?? read(HEIGHT_KEY) : read(HEIGHT_KEY);
  }

  function resolveEffectivePreviewHeightPercent(landscape = false, base = state.selectedBase, submode = state.selectedSubmode) {
    const layoutElement = state.layout[base];
    const rowsElement = layoutElement && !Array.isArray(layoutElement)
      ? (submode === DEFAULT_SUBMODE ? layoutElement.default ?? layoutElement[""] : layoutElement[submode])
      : null;
    // TextKeyboard resolves the selected docked child first, then its parent. Within
    // each element landscape falls back to portrait before considering the parent.
    // Split entries do not supply the window height; the editor's local fields remain
    // separate so inherited values never get materialized when merely opening a form.
    return previewHeightPercentOf(rowsElement, landscape) ?? previewHeightPercentOf(layoutElement, landscape);
  }

  function resolvePreviewHeightScale(previewMetrics, landscape = false) {
    const override = resolveEffectivePreviewHeightPercent(landscape);
    if (!Number.isFinite(override) || override <= 0) return 1;
    const defaultPercent = landscape ? 49 : 30;
    const base = previewMetrics && Number(previewMetrics.keyboardHeightPercent) > 0
      ? Number(previewMetrics.keyboardHeightPercent)
      : defaultPercent;
    return override / base;
  }

  // 分体行宽计算（对应 app 端 BaseKeyboard.buildSplitRow 的简化预览版）：
  // - 桥接模式（行中间有 Space/MiniSpace 且弹性键 ≤1）：中缝宽度并入桥接空格键，
  //   其余键按 splitScale 缩放，溢出时先压弹性键再压固定键，桥接键过宽时反哺两侧
  // - 无桥接：取最接近中线的边界切开，两侧等比缩到 (1-gap)/2，中间留空缝
  //   （app 端此处对弹性键有最低占比保护，预览按简单等比近似）
  // ── 分体行宽计算（对齐输入法的 BaseKeyboard.buildSplitRow + SplitRowWidths）──
  // - 行中间有空格桥接键且弹性键 ≤1：中缝并入桥接空格键（bridgeWidth 含溢出压缩与反哺）
  // - 否则取断点：splitAfter 手动标记（最后一个）优先，否则用「只看承载键」的宽度向量
  //   选累计宽度最接近中线的边界（空格键相邻边界享 0.06 容差）
  // - 中缝对齐（默认开）：两侧各缩到 (1-gap)/2；侧内弹性键保留 30%..55% 份额
  // - 关闭对齐：承载键按「池内」归一化 × (1-gap)（占位键不进池，加占位键不挤压其它键），
  //   占位键按绝对宽 × (1-gap) 位移；两侧之和超 1-2% 时 fitSides 等比压窄保底
  function resolveSplitRowLayout(row, gapFrac, alignHalves, keyAreaScale = 1) {
    if (!row || row.length < 2) return null;
    if (row[0].splitRowDisabled === true) return null;
    const keyWeightOf = (key) => {
      const n = Number(keyWeight(key));
      return Number.isFinite(n) && n > 0 ? n : 0;
    };
    const isPlaceholder = (key) => key?.type === "PlaceholderKey";
    const fixedSum = row.reduce((a, k) => a + (keyWeightOf(k) || 0), 0);
    const flexCount = row.filter((k) => keyWeightOf(k) <= 0).length;
    const remaining = Math.max(0, 1 - fixedSum);
    const flexWidth = flexCount > 0 ? remaining / flexCount : 0;
    const absoluteWidths = row.map((k) => (keyWeightOf(k) > 0 ? keyWeightOf(k) : flexWidth));
    const widthsSum = absoluteWidths.reduce((a, b) => a + b, 0);
    const normalizedWidths = widthsSum > 0
      ? absoluteWidths.map((w) => w / widthsSum)
      : row.map(() => 1 / row.length);
    const pooled = row.map((k) => !isPlaceholder(k));

    const spaceIdx = row.findIndex((k) => k.type === "SpaceKey" || k.type === "MiniSpaceKey");
    const bridgeIndex = spaceIdx >= 1 && spaceIdx <= row.length - 2 && flexCount <= 1 ? spaceIdx : -1;
    if (bridgeIndex >= 0) {
      const splitScale = Math.min(0.95, Math.max(0.40, 1 - gapFrac));
      const nonBridge = row.map((_, i) => i).filter((i) => i !== bridgeIndex);
      const isFixed = (i) => keyWeightOf(row[i]) > 0;
      const preferred = nonBridge.filter((i) => isFixed(i) && row[i].type !== "SpaceKey" && row[i].type !== "MiniSpaceKey").map((i) => keyWeightOf(row[i]));
      const fallbackW = nonBridge.filter((i) => isFixed(i)).map((i) => keyWeightOf(row[i]));
      const refWidth = preferred.length
        ? preferred.reduce((a, b) => a + b, 0) / preferred.length
        : fallbackW.length
          ? fallbackW.reduce((a, b) => a + b, 0) / fallbackW.length
          : 1 / Math.max(1, row.length);
      const assigned = {};
      nonBridge.forEach((i) => { assigned[i] = (isFixed(i) ? keyWeightOf(row[i]) : refWidth) * splitScale * keyAreaScale; });
      const sumAssigned = () => nonBridge.reduce((a, i) => a + (assigned[i] || 0), 0);
      const flexIndices = nonBridge.filter((i) => !isFixed(i));
      const fixedIndices = nonBridge.filter((i) => isFixed(i));
      const bridgeMinWidth = Math.min(gapFrac + 0.12, 0.75);
      let overflow = Math.max(0, sumAssigned() + bridgeMinWidth - 1);
      if (overflow > 0 && flexIndices.length) {
        const flexSum = flexIndices.reduce((a, i) => a + (assigned[i] || 0), 0);
        if (flexSum > 0) {
          const reduce = Math.min(overflow, flexSum);
          flexIndices.forEach((i) => { assigned[i] -= reduce * ((assigned[i] || 0) / flexSum); });
          overflow = Math.max(0, sumAssigned() + bridgeMinWidth - 1);
        }
      }
      if (overflow > 0 && fixedIndices.length) {
        const fixedSumN = fixedIndices.reduce((a, i) => a + (assigned[i] || 0), 0);
        if (fixedSumN > 0) {
          fixedIndices.forEach((i) => { assigned[i] -= overflow * ((assigned[i] || 0) / fixedSumN); });
        }
      }
      let bridgeWidth = Math.max(1 - sumAssigned(), bridgeMinWidth);
      if (bridgeWidth > 0.75) {
        const extra = bridgeWidth - 0.75;
        const growTargets = flexIndices.length ? flexIndices : fixedIndices;
        const targetSum = growTargets.reduce((a, i) => a + (assigned[i] || 0), 0);
        if (targetSum > 0) {
          growTargets.forEach((i) => { assigned[i] += extra * ((assigned[i] || 0) / targetSum); });
        }
        bridgeWidth = 0.75;
      }
      return { widths: row.map((_, i) => (i === bridgeIndex ? bridgeWidth : (assigned[i] || 0))), gapAfter: -1, gapFracRendered: 0 };
    }

    // 断点：splitAfter 手动标记（最后一个，且不在行尾）优先；
    // 自动断点用「只看承载键」的宽度向量（占位键计 0，不推偏断点）
    const manualMarks = row
      .map((k, i) => (k.splitAfter === true && i < row.length - 1 ? i : -1))
      .filter((i) => i >= 0);
    let splitIndex;
    if (manualMarks.length) {
      splitIndex = manualMarks[manualMarks.length - 1];
    } else {
      const carrierSum = absoluteWidths.reduce((a, w, i) => a + (pooled[i] ? Math.max(0, w) : 0), 0);
      const breakpointWidths = carrierSum > 0
        ? absoluteWidths.map((w, i) => (pooled[i] ? Math.max(0, w) / carrierSum : 0))
        : absoluteWidths.slice();
      let prefix = 0;
      let bestDist = Infinity;
      splitIndex = 0;
      for (let i = 0; i < row.length - 1; i++) {
        prefix += breakpointWidths[i] || 0;
        const d = Math.abs(prefix - 0.5);
        if (d < bestDist) { bestDist = d; splitIndex = i; }
      }
      const spaceIndices = row
        .map((k, i) => (k.type === "SpaceKey" || k.type === "MiniSpaceKey") ? i : -1)
        .filter((i) => i >= 1 && i <= row.length - 2);
      if (spaceIndices.length) {
        let running = 0;
        const prefixByBoundary = [];
        for (let i = 0; i < row.length - 1; i++) { running += (breakpointWidths[i] || 0); prefixByBoundary[i] = running; }
        spaceIndices.forEach((spaceIndex) => {
          [spaceIndex - 1, spaceIndex].forEach((index) => {
            if (index < 0 || index >= row.length - 1) return;
            const d = Math.abs((prefixByBoundary[index] || 0) - 0.5);
            if (d <= bestDist + 0.06) { bestDist = d; splitIndex = index; }
          });
        });
      }
    }

    const leftIndices = row.map((_, i) => i).filter((i) => i <= splitIndex);
    const rightIndices = row.map((_, i) => i).filter((i) => i > splitIndex);
    const sideCapacity = Math.max(0.05, (1 - gapFrac) / 2);
    const minFlexShare = Math.min(0.55, Math.max(0.30, 0.30 + (gapFrac - 0.20) * 0.80));
    const allSideIndices = [...leftIndices, ...rightIndices];
    const unalignedPoolSum = allSideIndices.reduce(
      (sum, i) => sum + (pooled[i] ? Math.max(0, absoluteWidths[i]) : 0),
      0
    );
    const unalignedPoolScale = unalignedPoolSum > 0
      ? (1 - gapFrac) / unalignedPoolSum
      : (1 - gapFrac);

    const forSide = (indices) => {
      if (!indices.length) return {};
      if (!alignHalves) {
        // 不对齐：承载键共用整行的 (1-gap) 池，保留原始宽度比例；占位键按绝对宽占位
        const scale = unalignedPoolScale;
        const out = {};
        indices.forEach((i) => {
          out[i] = pooled[i] ? absoluteWidths[i] * unalignedPoolScale : absoluteWidths[i] * scale;
        });
        return out;
      }
      const base = {};
      indices.forEach((i) => { base[i] = normalizedWidths[i] || 0; });
      const flexible = indices.filter((i) => keyWeightOf(row[i]) <= 0);
      const fixed = indices.filter((i) => keyWeightOf(row[i]) > 0);
      const fixedSumS = fixed.reduce((a, i) => a + base[i], 0);
      const flexSumS = flexible.reduce((a, i) => a + base[i], 0);
      const total = Math.max(0.0001, fixedSumS + flexSumS);
      if (!flexible.length) {
        const ratio = sideCapacity / total;
        const out = {};
        indices.forEach((i) => { out[i] = base[i] * ratio; });
        return out;
      }
      const targetFlex = Math.min(
        sideCapacity,
        Math.max(sideCapacity * minFlexShare, Math.max(0, sideCapacity - fixedSumS))
      );
      const targetFixed = Math.max(0, sideCapacity - targetFlex);
      const fixedScale = fixedSumS > 0 ? targetFixed / fixedSumS : 0;
      const flexScale = flexSumS > 0 ? targetFlex / flexSumS : 0;
      const out = {};
      fixed.forEach((i) => { out[i] = base[i] * fixedScale; });
      flexible.forEach((i) => { out[i] = base[i] * flexScale; });
      return out;
    };

    const leftAdjusted = forSide(leftIndices);
    const rightAdjusted = forSide(rightIndices);
    leftIndices.forEach((i) => { leftAdjusted[i] *= keyAreaScale; });
    rightIndices.forEach((i) => { rightAdjusted[i] *= keyAreaScale; });
    if (!alignHalves) {
      // fitSides：两侧之和超过 1 - 2% 时等比收窄，保底中缝
      const leftTotal = leftIndices.reduce((a, i) => a + (leftAdjusted[i] || 0), 0);
      const rightTotal = rightIndices.reduce((a, i) => a + (rightAdjusted[i] || 0), 0);
      const sum = leftTotal + rightTotal;
      const usable = 0.98;
      if (sum > usable && sum > 0) {
        const factor = usable / sum;
        leftIndices.forEach((i) => { leftAdjusted[i] *= factor; });
        rightIndices.forEach((i) => { rightAdjusted[i] *= factor; });
      }
    }
    const leftTotal = leftIndices.reduce((a, i) => a + (leftAdjusted[i] || 0), 0);
    const rightTotal = rightIndices.reduce((a, i) => a + (rightAdjusted[i] || 0), 0);
    const renderedGap = Math.max(0, 1 - leftTotal - rightTotal);
    const widths = row.map((_, i) => (i <= splitIndex ? (leftAdjusted[i] || 0) : (rightAdjusted[i] || 0)));
    return { widths, gapAfter: splitIndex, gapFracRendered: renderedGap };
  }

  // 特殊键图标（借鉴 foxy-see-me 预览：退格/Shift/回车用 SVG 图标而非文字）
  const PREVIEW_SPECIAL_KEY_ICONS = {
    CapsKey: `<svg class="layout-key-icon" viewBox="0 0 24 24" aria-hidden="true"><path fill="currentColor" d="M12 8.41 16.59 13 18 11.59l-6-6-6 6L7.41 13 12 8.41zM6 18v-2h12v2H6z"/></svg>`,
    BackspaceKey: `<svg class="layout-key-icon" viewBox="0 0 24 24" aria-hidden="true"><path fill="currentColor" d="M22 3H7c-.69 0-1.23.35-1.59.88L0 12l5.41 8.11c.36.53.9.89 1.59.89h15c1.1 0 2-.9 2-2V5c0-1.1-.9-2-2-2zm-3 12.59L17.59 17 14 13.41 10.41 17 9 15.59 12.59 12 9 8.41 10.41 7 14 10.59 17.59 7 19 8.41 15.41 12 19 15.59z"/></svg>`,
    ReturnKey: `<svg class="layout-key-icon" viewBox="0 0 24 24" aria-hidden="true"><path fill="currentColor" d="M19 7v4H5.83l3.58-3.59L8 6l-6 6 6 6 1.41-1.41L5.83 13H21V7h-2z"/></svg>`
  };

  // App KeyDef.effectiveIconSlot = 显式 iconSlotOverride ?: 类型默认槽位。
  // 显式值即使是未知槽位也会遮住默认值（App 端同样按显式值查表）。
  function explicitIconSlotOf(key) {
    const raw = key && key.iconSlot;
    return typeof raw === "string" && raw.trim() ? raw.trim() : null;
  }

  function letterIconSlotOfText(text) {
    const value = String(text == null ? "" : text);
    if (!/^[A-Za-z]$/.test(value)) return null;
    return `keys.letter.${value.toLowerCase()}`;
  }

  function keyFaceDisplayText(key) {
    const value = key?.displayText;
    if (typeof value === "string") return value;
    if (value && typeof value === "object" && !Array.isArray(value)) {
      for (const name of [state.selectedSubmode, "default", ""]) {
        if (Object.hasOwn(value, name) && typeof value[name] === "string") return value[name];
      }
    }
    return "";
  }

  function singleFcitxTapCode(key) {
    const steps = key?.tap?.macro;
    if (!Array.isArray(steps) || steps.length !== 1 || steps[0]?.type !== "tap") return null;
    const refs = steps[0].keys;
    return Array.isArray(refs) && refs.length === 1 && typeof refs[0]?.fcitx === "string" ? refs[0].fcitx : null;
  }

  function numericFaceSlot(label, code) {
    if (/^[0-9]$/.test(label) && (code === label || code === `KP_${label}`)) return `keys.numpad.${label}`;
    const operator = { "+": "Add", "-": "Subtract", "*": "Multiply", "/": "Divide", "=": "Equal", ".": "Decimal" }[label];
    return typeof operator === "string" && code === `KP_${operator}` ? `keys.numpad.${operator.toLowerCase()}` : null;
  }

  function letterFaceGroup(key) {
    if (!key || explicitIconSlotOf(key) || !keyTypeCapabilities(key.type).hasSharedLetters) return null;
    const letters = normalizeSharedLetters(key.sharedLetters);
    return letters?.length ? letters.map(letterIconSlotOfText) : null;
  }

  function letterFacePair(key) {
    const group = letterFaceGroup(key);
    return group?.length === 2 ? group : null;
  }

  function automaticIconSlotOf(key) {
    if (!key || typeof key !== "object") return null;
    switch (key.type) {
      case "AlphabetKey": {
        const slot = letterIconSlotOfText(keyFaceDisplayText(key) || key.main);
        return slot === letterIconSlotOfText(key.main) ? slot : null;
      }
      case "MacroKey": {
        const visible = keyFaceDisplayText(key) || String(key.label ?? "");
        const code = singleFcitxTapCode(key);
        if (!code) return null;
        const slot = letterIconSlotOfText(visible);
        return slot && slot === letterIconSlotOfText(code) ? slot : numericFaceSlot(visible, code);
      }
      case "NumPadKey": {
        const label = String(key.label ?? "0");
        const input = key.sym ?? label;
        const literal = String(input).trim();
        if (/^[0-9]$/.test(label) && /^(?:\d+|0x[\da-f]+|#[\da-f]+)$/i.test(literal) &&
            Number(literal.replace(/^#/, "0x")) === label.charCodeAt(0)) return `keys.numpad.${label}`;
        return numericFaceSlot(label, resolveNumpadSymName(input));
      }
      case "CapsKey": return state.previewShift ? "keys.capslock.once" : "keys.capslock.none";
      case "BackspaceKey": return "keys.backspace";
      case "ReturnKey": return "keys.return.default";
      case "LanguageKey": return "keys.language";
      case "MiniSpaceKey": return "keys.space";
      case "CommaKey": return "keys.emoji";
      default: return null;
    }
  }

  function effectiveIconSlotOf(key) {
    return explicitIconSlotOf(key) || (letterFaceGroup(key) ? null : automaticIconSlotOf(key));
  }

  function iconThemeValueForSlot(slot) {
    if (!slot) return null;
    const theme = currentIconThemeEntry && currentIconThemeEntry();
    const disabled = theme?.disabledCategories ?? theme?.disabled_categories ?? [];
    if (Array.isArray(disabled) && disabled.includes(iconThemeCategoryForSlot(slot))) return null;
    const raw = theme && theme.icons ? theme.icons[slot] : null;
    return typeof raw === "string" && raw.trim() ? (inlineSvgSource(raw) || raw.trim()) : null;
  }

  function keyIconPreviewHtml(key) {
    const slot = effectiveIconSlotOf(key);
    if (!slot) return "";
    const value = iconThemeValueForSlot(slot);
    if (!value) return "";
    const scaled = html => `<span style="display:inline-flex;align-items:center;justify-content:center;transform:scale(${iconThemeScaleForSlot(slot)})">${html}</span>`;
    const themeName = (currentIconThemeEntry() || {}).name || "";
    if (isLocalIconRef(value)) {
      return scaled(`<img class="layout-key-icon" src="${escapeAttr(value)}" alt="">`);
    }
    if (isFileIconRef(value)) {
      const cached = iconThemePreviewCache.get(iconPreviewCacheKey(themeName, slot, value));
      if (!cached) {
        if (IME_API_BASE) fetchIconFilePreview(themeName, slot, value);
        return "";
      }
      return scaled(`<img class="layout-key-icon" src="${escapeAttr(cached)}" alt="">`);
    }
    if (isInlineXmlDrawableValue(value)) {
      const converted = vectorDrawableToSvg(value);
      if (converted) return scaled(keyIconPreviewHtmlFromSvg(converted));
      return "";
    }
    if (isInlineSvgValue(value)) return scaled(keyIconPreviewHtmlFromSvg(value));
    return `<span class="layout-key-icon layout-key-icon-text">${escapeHtml(value)}</span>`;
  }

  function keyIconPreviewHtmlFromSvg(svg) {
    const TB = window.F5aToolbarPreview;
    if (!TB || !TB.svgDataUrl) {
      return `<img class="layout-key-icon" src="${escapeAttr("data:image/svg+xml;charset=utf-8," + encodeURIComponent(svg))}" alt="">`;
    }
    const url = TB.svgDataUrl(svg);
    if (!url) return "";
    if (TB.iconTintable(svg)) {
      return `<span class="layout-key-icon layout-key-icon-mask" style="--icon-src:url('${url}')"></span>`;
    }
    return `<img class="layout-key-icon" src="${escapeAttr(url)}" alt="">`;
  }

  const textFaceTypes = new Set(["AlphabetKey", "MacroKey", "NumPadKey", "LayoutSwitchKey", "LayerSwitchKey", "SpaceKey", "StickyModifierKey", "SymbolKey"]);
  const keyFaceSources = new Map();
  const keyFaceRasters = new Map();
  const keyFaceBindings = new WeakMap();
  const keyFacePixelLimit = 1024 * 1024;
  let keyFaceCachedPixels = 0;
  const wideKeyFacePref = "f5a-editor-preview-wide-key-icons";
  let previewWideKeyIcons = false;
  try { previewWideKeyIcons = localStorage.getItem(wideKeyFacePref) === "1"; } catch (_) {}

  function keyFaceSpec(key) {
    if (!textFaceTypes.has(key?.type)) return null;
    const group = letterFaceGroup(key);
    if (group) return { kind: "group", slots: group };
    const slot = effectiveIconSlotOf(key);
    const raw = iconThemeValueForSlot(slot);
    if (!raw || !isInlineSvgValue(raw)) return null;
    return { kind: explicitIconSlotOf(key) ? "wide" : "single", slots: [slot] };
  }

  const keyFaceNamedColors = Object.freeze({ black: "000000", darkgray: "444444", darkgrey: "444444", gray: "888888", grey: "888888",
    lightgray: "cccccc", lightgrey: "cccccc", white: "ffffff", red: "ff0000", green: "00ff00", lime: "00ff00", blue: "0000ff",
    yellow: "ffff00", cyan: "00ffff", aqua: "00ffff", magenta: "ff00ff", fuchsia: "ff00ff", maroon: "800000", navy: "000080",
    olive: "808000", purple: "800080", silver: "c0c0c0", teal: "008080" });

  function keyFaceColor(raw) {
    const value = raw.trim().toLowerCase();
    const hex = /^#(?:[0-9a-f]{6}|[0-9a-f]{8})$/.test(value) ? value.slice(1) : keyFaceNamedColors[value];
    return typeof hex === "string" ? parseInt(hex.padStart(8, "f"), 16) : null;
  }

  function mapKeyFacePaint(svg, visit) {
    return svg.replace(/<!--[\s\S]*?-->|<!\[CDATA\[[\s\S]*?\]\]>|<\?[\s\S]*?\?>|<[A-Za-z_][\w:.-]*(?:[^<>"']|"[^"]*"|'[^']*')*>/g, tag => {
      if (!/^<[A-Za-z_]/.test(tag)) return tag;
      return tag.replace(/(\s+)([\w:.-]+)(\s*=\s*)("[^"]*"|'[^']*')/g, (attr, space, name, equal, quoted) => {
        if (name !== "fill" && name !== "stroke") return attr;
        const color = keyFaceColor(quoted.slice(1, -1));
        const replacement = color === null ? null : visit(color);
        return replacement ? `${space}${name}${equal}${quoted[0]}${replacement}${quoted[0]}` : attr;
      });
    });
  }

  function keyFaceInkHex(css) {
    const value = String(css).trim();
    const cssHex = /^#([a-f\d]{6})(?:[a-f\d]{2})?$/i.exec(value);
    if (cssHex) return `#${cssHex[1]}`;
    const rgb = /^rgba?\(\s*([\d.]+)[,\s]+([\d.]+)[,\s]+([\d.]+)/i.exec(value);
    if (rgb) return `#${rgb.slice(1, 4).map(channel => Math.max(0, Math.min(255, Math.round(Number(channel)))).toString(16).padStart(2, "0")).join("")}`;
    return typeof keyFaceNamedColors[value] === "string" ? `#${keyFaceNamedColors[value]}` : null;
  }

  function keyFaceSvgAtSize(source, width, height, ink) {
    const hex = keyFaceInkHex(ink);
    const svg = !source.monochrome && hex ? mapKeyFacePaint(source.svg, color =>
      ((color >>> 16) & 255) <= 48 && ((color >>> 8) & 255) <= 48 && (color & 255) <= 48 ? hex : null) : source.svg;
    return svg.replace(/^<svg/i, `<svg width="${width}" height="${height}"`);
  }

  function faceSvgSource(raw) {
    if (keyFaceSources.has(raw)) return keyFaceSources.get(raw);
    const source = inlineSvgSource(raw);
    if (!source) return null;
    const head = /^<svg(?=[\s/>])(?:[^<>"']|"[^"]*"|'[^']*')*>/i.exec(source);
    if (!head) return null;
    let box = null, rootNamespace = null;
    const open = head[0].replace(/\s+([\w:.-]+)\s*=\s*("[^"]*"|'[^']*')/g, (attribute, name, value) => {
      if (name === "xmlns") rootNamespace = value.slice(1, -1);
      if (name === "viewBox") {
        const nums = value.slice(1, -1).trim().split(/[\s,]+/).map(Number);
        if (nums.length === 4 && nums.every(Number.isFinite) && nums[2] > 0 && nums[3] > 0) box = nums.slice(2);
      }
      return name === "width" || name === "height" ? "" : attribute;
    });
    if (rootNamespace !== null && rootNamespace !== "http://www.w3.org/2000/svg") return null;
    const namespace = rootNamespace === null ? ' xmlns="http://www.w3.org/2000/svg"' : "";
    const xlink = source.includes("xlink:") && !/\sxmlns:xlink\s*=/.test(open) ? ' xmlns:xlink="http://www.w3.org/1999/xlink"' : "";
    const svg = open.replace(/^<svg/i, `<svg${namespace}${xlink}`) + source.slice(head[0].length);
    let firstGray = null;
    let monochrome = true;
    mapKeyFacePaint(svg, color => {
      if ((color >>> 24) !== 0) {
        const red = (color >>> 16) & 255, green = (color >>> 8) & 255, blue = color & 255;
        if (red !== green || green !== blue || (firstGray !== null && firstGray !== color)) monochrome = false;
        firstGray = color;
      }
      return null;
    });
    const parsed = { box, svg, monochrome };
    if (keyFaceSources.size >= 64) keyFaceSources.delete(keyFaceSources.keys().next().value);
    keyFaceSources.set(raw, parsed);
    return parsed;
  }

  function keyFaceGeometry(width, keyHeight, scale, density) {
    if (![width, keyHeight, scale, density].every(value => Number.isFinite(value) && value > 0)) return null;
    const unit = scale / density;
    const size = Math.max(8, Math.floor(Math.min(Math.round(24 * density), Math.round(keyHeight / unit * 0.68)) / 8) * 8);
    if (size * size > keyFacePixelLimit) return null;
    return { size, available: Math.floor(width / unit + 1e-7), unit };
  }

  function keyFaceDensity() {
    const measured = state.themeAppSync?.previewMetrics;
    return measured && Number.isFinite(Number(measured.screenWidthPx)) && Number.isFinite(Number(measured.screenHeightPx))
      ? Math.max(0.1, Number(measured.density) || 1) : NOMINAL_PREVIEW_DEVICE.density;
  }

  function keyFaceWideWidth(source, size, available, allowWide) {
    if (!allowWide || !source.box || source.box[0] <= source.box[1]) return size;
    const natural = Math.ceil(size * source.box[0] / source.box[1]);
    return natural <= available && natural * size <= keyFacePixelLimit ? natural : 0;
  }

  function keyFaceGroupPlacement(size, available, ink, sharedSize = null) {
    if (!(size > 0) || !Array.isArray(ink) || ink.length < 2 || ink.length > 4 || available < ink.length ||
        ink.some(range => !range || range[1] < range[0])) return null;
    const widths = ink.map(range => range[1] - range[0] + 1);
    const inkWidth = widths.reduce((sum, width) => sum + width, 0);
    const fullWidth = size * ink.length;
    const fittingSize = ink.length > 2 && available < inkWidth ? Math.floor(available * size / inkWidth) : size;
    const height = Math.min(fittingSize, sharedSize ?? size);
    if (height <= 0) return null;
    const drawingWidth = Math.min(fullWidth, Math.floor(available * size / height));
    if (drawingWidth < inkWidth) return null;
    const width = Math.ceil(drawingWidth * height / size);
    let starts;
    if (drawingWidth === fullWidth) starts = ink.map((_, index) => index * size);
    else {
      const gaps = ink.slice(1).map((range, index) => size - 1 - ink[index][1] + range[0]);
      const fullGapWidth = gaps.reduce((sum, gap) => sum + gap, 0);
      const spare = drawingWidth - inkWidth;
      const gapWidth = Math.min(fullGapWidth, spare);
      let inkStart = Math.floor((spare - gapWidth) / 2), precedingGaps = 0;
      starts = ink.map((range, index) => {
        const before = fullGapWidth === 0 ? 0 : Math.floor(precedingGaps * gapWidth / fullGapWidth);
        const start = inkStart + before - range[0];
        inkStart += widths[index];
        precedingGaps += gaps[index] || 0;
        return start;
      });
    }
    return { width, height, starts, fittingSize, sourceSize: size };
  }

  function keyFacePairPlacement(size, available, first, second) {
    const placement = keyFaceGroupPlacement(size, available, [first, second]);
    return placement && { width: placement.width, starts: placement.starts };
  }

  function resolveSharedLetterSize(entries) {
    const letters = entries.filter(entry => entry.isLetter && !entry.auxiliary);
    const limits = letters.filter(entry => entry.face && entry.face.fittingSize < entry.geometry.size)
      .map(entry => entry.face.fittingSize);
    if (!limits.length) return null;
    return Math.min(...limits, ...letters.filter(entry => entry.face).map(entry => entry.geometry.size));
  }

  async function prepareKeyFaceBatch(entries) {
    const prepared = await Promise.all(entries.map(async entry => ({ ...entry,
      face: await prepareKeyFace(entry.kind, entry.sources, entry.geometry, entry.color, entry.wide, null, entry.iconScale, entry.isLetter)
    })));
    const sharedSize = resolveSharedLetterSize(prepared);
    if (sharedSize !== null) await Promise.all(prepared.map(async entry => {
      if (entry.isLetter && !entry.auxiliary) entry.face = await prepareKeyFace(entry.kind, entry.sources, entry.geometry,
        entry.color, entry.wide, sharedSize, entry.iconScale, true);
    }));
    return prepared;
  }

  function loadKeyFaceRaster(source, width, height, color) {
    const token = JSON.stringify([source.svg, width, height, color]);
    const hit = keyFaceRasters.get(token);
    if (hit) {
      keyFaceRasters.delete(token);
      keyFaceRasters.set(token, hit);
      return hit.result;
    }
    const pixels = width * height;
    if (!(pixels > 0 && pixels <= keyFacePixelLimit)) return Promise.resolve(null);
    const result = (async () => {
      const codec = window.F5aToolbarPreview;
      if (!codec?.svgDataUrl || typeof Image !== "function") return null;
      const svg = keyFaceSvgAtSize(source, width, height, color);
      const url = codec.svgDataUrl(svg);
      if (!url) return null;
      const image = new Image();
      await new Promise((resolve, reject) => { image.onload = resolve; image.onerror = reject; image.src = url; });
      const canvas = document.createElement("canvas");
      canvas.width = width;
      canvas.height = height;
      const context = canvas.getContext("2d", { willReadFrequently: true });
      context.drawImage(image, 0, 0, width, height);
      if (source.monochrome) {
        context.globalCompositeOperation = "source-in";
        context.fillStyle = color;
        context.fillRect(0, 0, width, height);
      }
      const data = context.getImageData(0, 0, width, height).data;
      let left = width;
      let right = -1;
      for (let pos = 3; pos < data.length; pos += 4) {
        if (data[pos]) {
          const column = ((pos - 3) / 4) % width;
          left = Math.min(left, column);
          right = Math.max(right, column);
        }
      }
      return right >= left ? { canvas, ink: [left, right] } : null;
    })().catch(() => null);
    keyFaceRasters.set(token, { result, pixels });
    keyFaceCachedPixels += pixels;
    while (keyFaceRasters.size > 64 || keyFaceCachedPixels > 4 * keyFacePixelLimit) {
      const oldest = keyFaceRasters.keys().next().value;
      keyFaceCachedPixels -= keyFaceRasters.get(oldest).pixels;
      keyFaceRasters.delete(oldest);
    }
    return result;
  }

  async function prepareKeyFace(kind, rawIcons, geometry, color, wide, sharedSize = null, iconScale = 1, isLetter = false) {
    if (!geometry) return null;
    const { size, available } = geometry;
    const sources = rawIcons.map(faceSvgSource);
    if (!sources.length || sources.some(source => !source)) return null;
    const scale = Number.isFinite(iconScale) ? Math.min(2, Math.max(0.25, iconScale)) : 1;
    if (kind === "group" || kind === "pair") {
      const rasterSize = Math.max(1, Math.floor(size * scale));
      const frames = await Promise.all(sources.map(source => loadKeyFaceRaster(source, rasterSize, rasterSize, color)));
      const placement = keyFaceGroupPlacement(size, available, frames.map(frame => frame?.ink), sharedSize);
      return placement && { ...placement, frames };
    }
    const height = Math.max(1, Math.floor((isLetter ? Math.min(size, sharedSize ?? size) : size) * scale));
    const width = keyFaceWideWidth(sources[0], height, available, kind === "wide" && wide);
    if (!width) return null;
    const frame = await loadKeyFaceRaster(sources[0], width, height, color);
    return frame && { width, height, frames: [frame], starts: [0] };
  }

  function paintKeyFace(context, face, left, top, unit) {
    context.save();
    context.translate(left, top);
    context.scale(unit, unit);
    context.beginPath();
    context.rect(0, 0, face.width, face.height);
    context.clip();
    if (face.sourceSize) context.scale(face.height / face.sourceSize, face.height / face.sourceSize);
    face.frames.forEach((frame, index) => {
      if (face.sourceSize) context.drawImage(frame.canvas, face.starts[index], 0, face.sourceSize, face.sourceSize);
      else context.drawImage(frame.canvas, face.starts[index], 0);
    });
    context.restore();
  }

  async function bindPreviewKeyFaces(root, scale) {
    const density = keyFaceDensity();
    const entries = Array.from(root.querySelectorAll(".layout-key-face")).map(host => {
      const key = host.closest(".layout-key");
      const bounds = key.getBoundingClientRect();
      const style = getComputedStyle(key);
      const gap = parseFloat(style.getPropertyValue("--preview-key-vgap")) || 0;
      const width = host.dataset.faceSpace === "1" && state.themeAppSync.borderEnabled === false
        ? Math.min(bounds.width, key.parentElement.getBoundingClientRect().width - 20 * scale) : bounds.width;
      const slots = JSON.parse(host.dataset.faceSlots || "[]");
      const entry = { host, slots, kind: host.dataset.faceKind, sources: slots.map(iconThemeValueForSlot),
        geometry: keyFaceGeometry(width, bounds.height + 2 * gap, scale, density),
        color: style.getPropertyValue("--preview-icon-color").trim() || style.color,
        wide: previewWideKeyIcons, iconScale: iconThemeScaleForSlot(slots[0] || ""),
        isLetter: slots.length > 1 || iconThemeLetterSlots.includes(slots[0]),
        auxiliary: key.hasAttribute("data-preview-aux-key") };
      keyFaceBindings.set(host, entry);
      return entry;
    });
    const prepared = await prepareKeyFaceBatch(entries);
    for (const entry of prepared) {
      const { host, face, geometry, slots, sources } = entry;
      if (!host.isConnected || keyFaceBindings.get(host) !== entries.find(item => item.host === host) ||
          slots.some((slot, index) => iconThemeValueForSlot(slot) !== sources[index])) continue;
      const art = host.querySelector("canvas");
      const fallback = host.querySelector(".layout-key-face-fallback");
      if (face) {
        art.width = face.width;
        art.height = face.height;
        art.style.width = (face.width * geometry.unit) + "px";
        art.style.height = (face.height * geometry.unit) + "px";
        paintKeyFace(art.getContext("2d"), face, 0, 0, 1);
      }
      art.hidden = !face;
      fallback.hidden = !!face;
      host.dataset.faceState = face ? "icon" : "text";
    }
  }

  function previewKeyFaceHtml(key) {
    const spec = keyFaceSpec(key);
    if (spec) {
      const label = escapeHtml(previewTitleFromObj(key));
      return `<span class="layout-key-face" role="img" aria-label="${escapeAttr(previewTitleFromObj(key))}" data-face-kind="${spec.kind}" data-face-slots="${escapeAttr(JSON.stringify(spec.slots))}" data-face-slot="${escapeAttr(spec.slots[0])}"${spec.slots[1] ? ` data-face-second="${escapeAttr(spec.slots[1])}"` : ""}${key.type === "SpaceKey" ? ' data-face-space="1"' : ""} data-face-state="text"><canvas class="layout-key-icon" aria-hidden="true" hidden></canvas><span class="layout-key-face-fallback">${label}</span></span>`;
    }
    const themeIcon = keyIconPreviewHtml(key);
    if (themeIcon) return themeIcon;
    if (key?.type === "LanguageKey" || key?.type === "MiniSpaceKey") {
      return getDefaultSlotPreviewHtml(key.type === "LanguageKey" ? "keys.language" : "keys.space");
    }
    const icon = PREVIEW_SPECIAL_KEY_ICONS[key?.type];
    return icon || escapeHtml(previewTitleFromObj(key));
  }

  function resolvePreviewKey(sourceKey) {
    const override = state.previewComposing && sourceKey?.composeOverride;
    if (!override || typeof override !== "object" || Array.isArray(override)) {
      return { key: sourceKey, appearanceKey: sourceKey };
    }
    // App 的合成覆盖替换文字/图标/动作，尺寸、外观类型和透明标记沿用基础键。
    const key = { ...override, type: override.type ?? sourceKey.type, weight: sourceKey.weight, rowHeightPercent: sourceKey.rowHeightPercent,
      splitAfter: sourceKey.splitAfter, transparent: sourceKey.transparent };
    let appearanceKey = sourceKey;
    if (override.independentColor === true) {
      appearanceKey = { type: sourceKey.type };
      keyColorFields.forEach((field) => {
        if (override[field.customKey] != null) appearanceKey[field.customKey] = override[field.customKey];
        if (override[field.monetKey] != null) appearanceKey[field.monetKey] = override[field.monetKey];
      });
    }
    return { key, appearanceKey };
  }

  function resolveAuxBarPreviewGeometry(config, split, gapFraction, contentHeight = null, dpScale = 1) {
    const sizeFraction = (Number(config?.sizePercent) || 0) / 100;
    let geometry;
    if (!split || (config?.position !== "left" && config?.position !== "right")) {
      geometry = { sizePercent: sizeFraction * 100, keyAreaScale: 1 };
    } else {
      const scaledFraction = sizeFraction * (1 - gapFraction);
      geometry = { sizePercent: scaledFraction * 100, keyAreaScale: (1 - sizeFraction) / (1 - scaledFraction) };
    }
    if (Number(contentHeight) > 0) {
      const horizontal = config?.position === "top" || config?.position === "bottom";
      geometry.height = horizontal ? contentHeight * sizeFraction : null;
      geometry.mainHeight = horizontal ? contentHeight - geometry.height : contentHeight;
      geometry.dpScale = dpScale;
    }
    return geometry;
  }

  function resolveTextEditorPreviewRows(rows) {
    const configured = rows.map((row, rowIndex) => row.map((key, keyIndex) => ({ key, rowIndex, keyIndex }))
      .filter(({ key }) => key && typeof key === "object" && !Array.isArray(key)
        && (key.type !== "MacroKey" || key.tap))
      .map((item) => keyTypes.includes(item.key.type) && item.key.type !== "LayerSwitchKey"
        ? item : { ...item, key: { type: "SpaceKey" } })).filter((row) => row.length);
    if (configured.length) return { rows: configured, fallback: false };
    const actionKey = (label, action) => ({ type: "MacroKey", label, tap: { macro: [{ type: "edit", action }] } });
    return { fallback: true, rows: [[
      actionKey("ABC", "back"), actionKey("全选", "selectAll"),
      actionKey("剪切", "cut"), actionKey("复制", "copy"), actionKey("粘贴", "paste"), { type: "BackspaceKey" }
    ].map((key) => ({ key }))] };
  }

  /* keyboardHeightPx 是标题栏下方的内容区；40dp KawaiiBar 另外显示在其上方。
   * 内容区内有50dp底栏，其余空间交给光标触控板。 */
  function resolveTextEditorPreviewGeometry(width, previewMetrics = resolvePreviewMetrics(false)) {
    const metrics = previewMetrics || resolvePreviewMetrics(false);
    const dpScale = width / Math.max(1, Number(metrics?.maxWidth) || width);
    const totalHeight = Number(metrics?.targetHeight) > 0
      ? Number(metrics.targetHeight) * dpScale
      : width * (20 / 9) * 0.3;
    const titleHeight = (Number(metrics?.topBarHeight) || 40) * dpScale;
    const bottomHeight = 50 * dpScale;
    return {
      dpScale,
      height: titleHeight + Math.max(bottomHeight, totalHeight),
      bottomHeight,
      titleHeight
    };
  }

  function textEditorPreviewButtonColors(key, borderEnabled) {
    // FoxyTextEditingUi.createConfiguredButton 先解析按键自己的 backgroundColor/shadowColor/
    // textColorMonet，再交给 TextEditingButton；缺省才回落到 key/altKey 主题色。
    const bg = resolveKeyColorValue(key, "backgroundColor", "backgroundColorMonet", null);
    const shadow = resolveKeyColorValue(key, "shadowColor", "shadowColorMonet", null);
    const text = resolveKeyColorValue(key, "textColor", "textColorMonet", null);
    const alt = keyVariantClass(key).includes("alt-key") || key.type === "MiniSpaceKey";
    return {
      backgroundCss: borderEnabled
        ? (bg != null ? argbToCss(bg) : argbToCss(resolveThemeTokenColor(alt ? "altKeyBackgroundColor" : "keyBackgroundColor")))
        : "transparent",
      textCss: argbToCss(text != null ? text : resolveThemeTokenColor(alt ? "altKeyTextColor" : "keyTextColor")),
      borderCss: argbToCss(resolveThemeTokenColor("dividerColor")),
      shadowCss: argbToCss(shadow != null ? shadow : resolveThemeTokenColor("keyShadowColor"))
    };
  }

  function textEditorPreviewKeyFaceHtml(key) {
    const themeIcon = keyIconPreviewHtml(key);
    if (themeIcon) return themeIcon;
    if (key.type === "LanguageKey" || key.type === "MiniSpaceKey") {
      return getDefaultSlotPreviewHtml(key.type === "LanguageKey" ? "keys.language" : "keys.space");
    }
    if (key.type === "SpaceKey") return "";
    if (key.type === "PlaceholderKey") return escapeHtml(key.main || "");
    return previewKeyFaceHtml(key);
  }

  // TextEditingWindow 顶上是 KawaiiBar：返回键 + 标题 + undo/redo/clipboard 三枚 40dp 按钮，
  // 开启键框时标题栏透明，露出IME背景；内容区继续使用keyboardColor。
  function textEditorTitleIconHtml(slot, sizePx, colorCss) {
    const icon = toolbarPreviewIconFor({ slot });
    if (!icon) return "";
    if (icon.kind !== "text" && Number.isFinite(icon.scale)) sizePx *= icon.scale;
    if (icon.kind === "text") {
      return `<span class="te-btn-glyph" style="font-size:${sizePx * 0.62}px;color:${colorCss}">${escapeHtml(icon.value)}</span>`;
    }
    const TB = window.F5aToolbarPreview;
    if (icon.kind === "svg" && TB && TB.svgDataUrl) {
      const url = TB.svgDataUrl(icon.value);
      if (!url) return "";
      if (TB.iconTintable(icon.value)) {
        return `<span class="te-btn-icon" style="width:${sizePx}px;height:${sizePx}px;background-color:${colorCss};-webkit-mask-image:url('${url}');mask-image:url('${url}')"></span>`;
      }
      return `<img class="te-btn-icon" src="${escapeAttr(url)}" alt="" style="width:${sizePx}px;height:${sizePx}px">`;
    }
    if (icon.kind === "url") {
      return `<img class="te-btn-icon" src="${escapeAttr(icon.value)}" alt="" style="width:${sizePx}px;height:${sizePx}px">`;
    }
    return "";
  }

  function buildTextEditorPreviewHtml(rows, geometry, borderEnabled) {
    const data = resolveTextEditorPreviewRows(rows);
    const scale = geometry.dpScale;
    const alphaText = (alpha) => argbToCss(((resolveThemeTokenColor("keyTextColor") & 0x00ffffff) | (alpha << 24)) >>> 0);
    const padColor = argbToCss((resolveThemeTokenColor("keyBackgroundColor") | 0xff000000) >>> 0);
    const rowHeight = geometry.bottomHeight / data.rows.length;
    const bottom = data.rows.map((row) => {
      // App 的 percentWidth 在这里作为 LinearLayout 权重，最小 0.5，而非普通键盘的百分比。
      const weights = row.map(({ key }) => Number.isFinite(Number(key.weight)) ? Math.max(0.5, Number(key.weight)) : 0.5);
      const total = weights.reduce((sum, weight) => sum + weight, 0);
      return `<div class="text-editor-key-row" style="height:${rowHeight}px">${row.map(({ key, rowIndex, keyIndex }, index) => {
        const colors = textEditorPreviewButtonColors(key, borderEnabled);
        const attr = data.fallback ? ' aria-disabled="true"' : ` data-preview-row="${rowIndex}" data-preview-key="${key.__workspaceIndex ?? keyIndex}"`;
        const face = textEditorPreviewKeyFaceHtml(key);
        const inset = borderEnabled ? 4 * scale : 0;
        return `<div class="text-editor-key-slot" style="width:${weights[index] / total * 100}%;padding:${inset}px"><div class="layout-key text-editor-key"${attr} role="button" tabindex="${data.fallback ? -1 : 0}" title="${escapeAttr(data.fallback ? "App 默认编辑按钮（仅预览）" : `${keyTypeLabel(key.type)}。点击编辑`)}" style="--preview-key-bg:${colors.backgroundCss};color:${colors.textCss};--preview-icon-color:${colors.iconCss || colors.textCss};border-color:${colors.borderCss};border-width:${borderEnabled ? 0 : Math.max(1, scale / 2)}px;border-radius:${12 * scale}px;box-shadow:${borderEnabled ? `0 ${scale}px 0 ${colors.shadowCss}` : "none"};font-size:${14 * scale}px;opacity:${data.fallback && index === 2 ? 0.45 : 1}"><span class="text-editor-key-label">${face}</span></div></div>`;
      }).join("")}</div>`;
    }).join("");
    const barColor = borderEnabled ? "transparent" : argbToCss(resolveThemeTokenColor("barColor"));
    const contentColor = argbToCss(resolveThemeTokenColor("keyboardColor"));
    const titleColor = argbToCss(resolveThemeTokenColor("altKeyTextColor"));
    const titleSize = 16 * scale;
    const titleButton = 40 * scale;
    const titleIcon = 24 * scale;
    const titleBar = `<div class="text-editor-titlebar" style="height:${geometry.titleHeight}px;background:${barColor};color:${titleColor}"><button class="te-btn" type="button" aria-label="返回" style="width:${titleButton}px;height:${titleButton}px">${textEditorTitleIconHtml("system.back", titleIcon, titleColor)}</button><span class="te-title" style="font-size:${titleSize}px;color:${titleColor}">文本编辑</span><span class="te-actions">${["toolbar.undo", "toolbar.redo", "toolbar.clipboard"].map((slot) => `<button class="te-btn" type="button" aria-label="${slot}" style="width:${titleButton}px;height:${titleButton}px">${textEditorTitleIconHtml(slot, titleIcon, titleColor)}</button>`).join("")}</span></div>`;
    return `<div class="text-editor-preview-frame" style="height:${geometry.height}px;--text-editor-icon-size:${24 * scale}px">${titleBar}<div class="text-editor-pad-area" style="background:${contentColor}" role="img" aria-label="文本编辑光标触控区：滑动可移动光标；长按后滑动可选择文字"><div class="text-editor-pad" style="margin:${8 * scale}px;border-radius:${6 * scale}px;background:${padColor}"><svg class="text-editor-pad-prompts" aria-hidden="true"><text x="50%" y="50%" dy="${-6 * scale}" fill="${alphaText(165)}" font-size="${15 * scale}">滑动可移动光标</text><text x="50%" y="50%" dy="${18 * scale}" fill="${alphaText(110)}" font-size="${12 * scale}">长按后滑动可选择文字</text></svg></div></div><div class="text-editor-bottom" style="height:${geometry.bottomHeight}px;background:${contentColor}">${bottom}</div></div>`;
  }

  function renderTextEditorPreview(root) {
    const landscape = resolvePreviewLandscape();
    const metrics = resolvePreviewMetrics(landscape);
    const width = resolvePreviewKeyboardWidth(root, metrics, landscape);
    const sourceRows = getRowsDockedRows(TEXT_EDITOR_LAYOUT_NAME, DEFAULT_SUBMODE);
    const rows = layoutWorkspace?.previewRows(sourceRows) || sourceRows;
    const geometry = resolveTextEditorPreviewGeometry(width, metrics);
    const fallback = resolveTextEditorPreviewRows(rows).fallback;
    applyPreviewThemeSurface();
    root.style.setProperty("--preview-keyboard-max-width", `${width}px`);
    root.style.setProperty("--preview-top-bar-height", "0px");
    root.style.setProperty("--preview-bottom-padding", "0px");
    root.innerHTML = buildTextEditorPreviewHtml(rows, geometry, !!state.themeAppSync.borderEnabled);
    requestAnimationFrame(pinPreviewContainerWidth);
    setStatus("layout-preview-meta", `text_editor：光标触控板 + 底部编辑栏${fallback ? "（空布局，预览 App 默认按钮）" : ""}`, "");
    renderThemeSupplementPreview();
    schedulePreviewThemeSurfaces(root, rows, [], geometry.dpScale);
    updateFixedChromeMetrics();
  }

  /* ── 符号面板预览（对照 foxy-editor 的 js/symbol-preview.js）────────────
   * 符号 / emoji / 颜文字三类 catalog 在 App 里**不是弹层**，而是一块整屏
   * 替换键盘的横排面板。编辑符号时看不到它长什么样，很难判断格子密度、
   * 分组名长度、multiLine 是否合适 —— 所以切到「符号面板」页签时，把预览区
   * 从键盘换成这块面板。
   *
   * 几何与配色全部由 js/symbol-preview.js 负责（规格来自 App 反编译，
   * 权威依据见 foxy/foxy-render-spec.md §8）。这里只做三件事：
   *   ① 复用 f5a 现有的预览尺寸解析取宽高（与布局预览严格同一个盒子）；
   *   ② 把主题 token 与「面板底 / 是否画描边」注入进去；
   *   ③ 把说明文字放进预览面板的状态行（不画进预览区 —— 那里只该有
   *      「手机的样貌」，文字会把盒子撑高，也会挡住用户想看的观感）。
   */
  function symbolPreviewThemeField(field) {
    if (field === "groupInactiveTextColor") {
      const color = resolveThemeTokenColor("keyTextColor") >>> 0;
      return argbToCss((color & 0x00ffffff) | (Math.round(((color >>> 24) & 0xff) * 0.65) << 24));
    }
    return argbToCss(resolveThemeTokenColor(field));
  }

  /* 描边是否画：f5a 的「按键边框」与「边框描边」同时开启才画
   * （对应 foxy 的 if (m00Var.B && m00Var.C)，ly.java:332-334）。
   * ⚠️ 必须同时判两个：只看描边的话，一旦用户把键边框关掉，预览仍会画描边，
   * 与实机不符。 */
  function symbolPreviewStrokeEnabled() {
    return !!state.themeAppSync?.borderEnabled && !!state.themeAppSync?.borderOutline;
  }

  function renderSymbolPanelPreview(root) {
    root.classList.remove("layout-preview-text-editor", "layout-preview-split");
    root.classList.add("layout-preview-symbol");
    const PV = window.F5aSymbolPreview;
    if (!PV || typeof PV.render !== "function") {
      root.innerHTML = "";
      setStatus("layout-preview-meta", "符号面板预览模块未加载（js/symbol-preview.js）", "err");
      return;
    }
    const landscape = resolvePreviewLandscape();
    const metrics = resolvePreviewMetrics(landscape);
    const renderWidth = resolvePreviewKeyboardWidth(root, metrics, landscape);
    const heightScale = resolvePreviewHeightScale(metrics, landscape);
    const contentHeight = resolvePreviewContentHeight(getRows(), heightScale, renderWidth, metrics)
      ?? resolveFallbackContentHeight(renderWidth, landscape);
    applyPreviewThemeSurface();
    // The toolbar is rendered explicitly; do not reserve a second top-bar inset.
    root.style.setProperty("--preview-top-bar-height", "0px");
    root.style.setProperty("--preview-bottom-padding", "0px");
    /* 容器宽度交给 pinPreviewContainerWidth：全局 box-sizing: border-box，
     * 直接写 width 会把左右 padding 吃掉，面板会比键盘预览窄一圈。 */
    root.style.setProperty("--preview-keyboard-max-width", renderWidth + "px");
    /* unit = 键盘宽 / 10（与键盘预览同尺度）—— 面板格子与键盘按键的物理
     * 大小才可比，这也是「1dp ≈ unit/36」的由来。 */
    const toolbar = state.previewKbToolbar !== false ? renderKeyboardToolbarPreviewHtml(metrics, renderWidth) : "";
    const statusArea = toolbar && state.previewKbToolbarStatus ? renderKeyboardStatusAreaPreviewHtml(metrics, renderWidth) : "";
    root.innerHTML = toolbar;
    const symbolHost = document.createElement("div");
    symbolHost.className = "symbol-preview-content";
    if (statusArea) {
      const stage = document.createElement("div");
      stage.className = "kb-tb-status-stage";
      const underlay = document.createElement("div");
      underlay.className = "kb-tb-status-underlay";
      underlay.setAttribute("aria-hidden", "true");
      underlay.inert = true;
      underlay.appendChild(symbolHost);
      const overlay = document.createElement("div");
      overlay.className = "kb-tb-status-overlay";
      overlay.innerHTML = statusArea;
      stage.append(underlay, overlay);
      root.appendChild(stage);
    } else root.appendChild(symbolHost);
    const result = PV.render(symbolHost, {
      unit: renderWidth / metrics.maxWidth * 36,
      width: renderWidth,
      height: contentHeight,
      panelStyle: state.previewSymbolStyle,
      query: state.previewSymbolQuery,
      onSearch: () => { el("preview-simulation").open = true; el("pt-symbol-search")?.focus(); },
      onSelectKind: (kind) => { state.previewSymbolQuery = ""; window.F5aSymbolPanel?.selectKind(kind); syncPreviewToolbarUi(); },
      onKeyboard: () => setActiveTab("tab-layout"),
      keyHGap: state.themeAppSync.keyHGap,
      keyVGap: state.themeAppSync.keyVGap,
      keyRadius: state.themeAppSync.keyRadius,
      borderEnabled: !!state.themeAppSync.borderEnabled,
      iconHtml: (slot) => textEditorTitleIconHtml(slot, 24 * renderWidth / metrics.maxWidth,
        argbToCss(resolveThemeTokenColor("altKeyTextColor"))),
      theme: symbolPreviewThemeField,
      surface: resolvePreviewSurfaceColor,
      strokeEnabled: symbolPreviewStrokeEnabled,
    });
    /* 说明文字放面板下方（不画进预览区、也不压在面板上）。 */
    const metaEl = el("layout-preview-meta");
    if (metaEl) metaEl.hidden = true;
    const notesEl = el("symbol-preview-notes");
    if (notesEl) {
      notesEl.textContent = "";
      if (!result) {
        notesEl.hidden = false;
        const tip = document.createElement("div");
        tip.className = "sym-pv-note";
        tip.textContent = "当前类别还没有分组，先在下方新建分组，或点「重置为内置」载入内置目录。";
        notesEl.appendChild(tip);
      } else {
        notesEl.hidden = false;
        const note = document.createElement("div");
        note.className = "sym-pv-note";
        const columns = state.previewSymbolStyle === "swan" && result.kind === "kaomoji" ? "1–3" : result.columns;
        note.textContent = `${result.groups.length} 个分组 · 每行 ${columns} 格。分组和符号可分别滚动；“最近使用”内容仅在输入法中显示。`;
        notesEl.appendChild(note);
      }
    }
    requestAnimationFrame(pinPreviewContainerWidth);
    schedulePreviewThemeSurfaces(root, [], [], renderWidth / metrics.maxWidth);
  }

  /* 离开符号页签：把说明收起来、把 meta 还给键盘预览。 */
  function leaveSymbolPanelPreview() {
    window.F5aSymbolPreview?.dispose();
    const notesEl = el("symbol-preview-notes");
    if (notesEl) { notesEl.hidden = true; notesEl.textContent = ""; }
    const metaEl = el("layout-preview-meta");
    if (metaEl) metaEl.hidden = false;
  }

  /* 符号数据一改（切类别、改 multiLine、增删分组、导入、重置），预览要跟着变。
   * 包一层 SP.render：符号面板自己的每个改动路径都会走它，不必逐个去接。 */
  function hookSymbolPanelRender() {
    const SP = window.F5aSymbolPanel;
    if (!SP || typeof SP.render !== "function" || SP.__previewHooked) return;
    const original = SP.render;
    SP.render = function () {
      const out = original.apply(this, arguments);
      if (state.activeTab === "tab-symbols") renderLayoutPreview();
      return out;
    };
    SP.__previewHooked = true;
  }

  function resolveThemePreviewAsset(theme, ref) {
    try {
      const path = themeArchiveAssetPath(theme, ref);
      const asset = state.draftAssetById.get(theme.themeArchive?.assets?.[path]);
      return asset?.url ? { url: asset.url, filename: path } : null;
    } catch (_) { return null; }
  }

  async function paintThemePreviewCanvas(ctx, theme, spec, geometry, drawBase) {
    const api = window.F5aThemeSurfacePreview;
    if (!api?.paintToCanvas || !spec) { drawBase(); return; }
    const result = await api.paintToCanvas(ctx, spec, {
      ...geometry, pxPerDp: geometry.scale, patchScale: geometry.scale,
      resolveAsset: ref => resolveThemePreviewAsset(theme, ref),
      drawBase: (_context, image) => { if (!image.current) drawBase(); }
    });
    if (!result.painted) drawBase();
    return result;
  }

  let previewThemeSurfaceGeneration = 0;

  function schedulePreviewThemeSurfaces(root, rows = [], auxKeys = [], scale = 1) {
    const generation = previewThemeSurfaceGeneration;
    requestAnimationFrame(() => {
      if (generation !== previewThemeSurfaceGeneration || !window.F5aThemePreviewBindings) return;
      const theme = currentThemeEntry();
      window.F5aThemePreviewBindings.bind(root, {
        themeFields: theme?.themeFields || {}, rows, auxKeys,
        baseName: state.selectedBase, pxPerDp: scale, keyHGap: state.themeAppSync.keyHGap,
        resolveKey: resolvePreviewKey,
        surfaceColors: (key, hasLetterSurface) => resolvePreviewColorsForKey({ ...key, __previewHasLetterSurface: hasLetterSurface }),
        refreshKeyFaces: () => bindPreviewKeyFaces(root),
        fitMainLabel: node => fitLayoutPreviewText([node]),
        resolveAsset: ref => resolveThemePreviewAsset(theme, ref)
      });
    });
  }

  function renderLayoutPreview() {
    previewThemeSurfaceGeneration++;
    window.F5aThemePreviewBindings?.reset();
    scheduleHistoryCommit();
    const root = el("layout-preview");
    window.F5aPreviewRipple?.reset(root);
    const textEditor = state.selectedBase === TEXT_EDITOR_LAYOUT_NAME;
    root.style.width = "";
    root.classList.toggle("layout-preview-text-editor", textEditor);
    root.classList.toggle("layout-preview-split", !textEditor && !!state.previewSplit);
    syncPreviewToolbarUi();
    if (state.activeTab === "tab-symbols") { renderSymbolPanelPreview(root); return; }
    root.classList.remove("layout-preview-symbol");
    leaveSymbolPanelPreview();
    if (textEditor) { renderTextEditorPreview(root); return; }
    const previewSplit = !!state.previewSplit;
    let rows = previewSplit && !state.editingSplit
      ? (getVariantRows(state.selectedBase, state.selectedSubmode)
        || getRowsDockedRows(state.selectedBase, state.selectedSubmode))
      : getRows();
    rows = layoutWorkspace?.previewRows(rows) || rows;
    const rowPercents = resolveRowHeightPercents(rows);
    const auxBarConfig = getAuxBarConfig();
    const auxBarKeys = getAuxBarKeys();
    const cfg = state.themeAppSync;
    const configuredKeyVGap = Math.max(0, Number(cfg.keyVGap) || 0);
    const punctPos = cfg.punctPos || 'bottom';
    const landscape = resolvePreviewLandscape();
    const previewMetrics = resolvePreviewMetrics(landscape);
    const keyboardRenderWidth = resolvePreviewKeyboardWidth(root, previewMetrics, landscape);
    const previewScale = keyboardRenderWidth / previewMetrics.maxWidth;
    const keyVGap = configuredKeyVGap * previewScale;
    const heightScale = resolvePreviewHeightScale(previewMetrics, landscape);
    const previewContentHeight = resolvePreviewContentHeight(rows, heightScale, keyboardRenderWidth, previewMetrics);
    const fallbackContentHeight = previewContentHeight ?? resolveFallbackContentHeight(keyboardRenderWidth, landscape);
    const splitGapFrac = Math.min(0.6, Math.max(0.05, Number(cfg.splitGapPercent) / 100 || 0.2));
    // 分体预览跟随工具栏的「分体键盘」开关；布局编辑态仍决定是否读取 variant:split 行，
    // 中缝宽度/对齐开关是独立的预览参数。
    const splitRender = previewSplit && splitGapFrac >= 0.05;
    const auxGeometry = resolveAuxBarPreviewGeometry(auxBarConfig, splitRender, splitGapFrac, fallbackContentHeight, previewScale);
    const mainContentHeight = auxGeometry.mainHeight;
    const splitAlignHalves = state.themeAppSync.splitAlignHalves !== false;
    applyPreviewThemeSurface();
    root.style.setProperty('--preview-row-gap', '8px');
    root.style.setProperty('--preview-scale', `${previewScale}`);
    root.style.setProperty('--preview-key-hgap', `${(cfg.keyHGap || 0) * previewScale}px`);
    root.style.setProperty('--preview-key-vgap', `${keyVGap}px`);
    root.style.setProperty('--preview-key-radius', `${(cfg.keyRadius || 0) * previewScale}px`);
    root.style.setProperty('--preview-keyboard-max-width', `${keyboardRenderWidth}px`);
    root.style.setProperty('--preview-side-padding', `${previewMetrics.sidePadding * previewScale}px`);
    root.style.setProperty('--preview-bottom-padding', `${previewMetrics.bottomPadding * previewScale}px`);
    const kbToolbarHtml = state.previewKbToolbar !== false
      ? renderKeyboardToolbarPreviewHtml(previewMetrics, keyboardRenderWidth)
      : "";
    const kbStatusAreaHtml = kbToolbarHtml && state.previewKbToolbarStatus
      ? renderKeyboardStatusAreaPreviewHtml(previewMetrics, keyboardRenderWidth)
      : "";
    // 已画出真实工具栏时不再为真机 kawaiiBarHeightPx 预留空白，避免重复留白。
    root.style.setProperty('--preview-top-bar-height', kbToolbarHtml ? "0px" : `${previewMetrics.topBarHeight * previewScale}px`);
    const rowsHtml = rows.map((row, rowIndex) => {
      const rowHeight = Math.max(
        1,
        Math.round(mainContentHeight * (rowPercents[rowIndex] || 0) / 100)
      );
      const keyHeight = effectivePreviewKeyHeight(rowHeight, keyVGap);
      const workRow = splitRender ? duplicateMiddleKeyForPreview(row) : row;
      const splitLayout = splitRender ? resolveSplitRowLayout(workRow, splitGapFrac, splitAlignHalves, auxGeometry.keyAreaScale) : null;
      const widths = splitLayout ? splitLayout.widths : resolveRegularRowWidths(workRow);
      return `<div class="layout-row" style="--row-height:${rowHeight}px;--key-height:${keyHeight}px"><div class="keys">${workRow.map((sourceKey, keyIndex) => {
        const { key, appearanceKey } = resolvePreviewKey(sourceKey);
        const w = widths[keyIndex] || 0;
        const widthPercent = `${(w * 100).toFixed(6)}%`;
        const previewColors = resolvePreviewColorsForKey(appearanceKey);
        const isActionKey = appearanceKey.type === 'ReturnKey' || appearanceKey.type === 'LayoutSwitchKey' || appearanceKey.type === 'LayerSwitchKey';
        const altLayout = resolvePreviewAltTextLayout(key, punctPos, keyHeight, previewScale, appearanceKey);
        const punctPlacement = altLayout.mode;
        const keyExtraClasses = [
          cfg.borderEnabled ? '' : 'no-border',
          cfg.borderEnabled && !cfg.borderOutline ? 'border-shadow' : '',
          cfg.borderEnabled && cfg.borderOutline ? 'border-outline' : '',
          (cfg.borderEnabled
            ? (cfg.gboardStyle && isActionKey)
            : (appearanceKey.type === 'ReturnKey' || (cfg.gboardStyle && (appearanceKey.type === 'LayoutSwitchKey' || appearanceKey.type === 'LayerSwitchKey'))))
            ? 'gboard-pill'
            : '',
          punctPlacement === 'bottom' ? 'punct-bottom' : punctPlacement === 'top-center' ? 'punct-top-center' : '',
          altLayout.moveMain ? 'preview-alt-moves-main' : ''
        ].filter(Boolean).join(' ');
        const borderWidth = cfg.borderEnabled ? (cfg.borderOutline ? previewScale : 0) : 0;
        const keyStyle = `--preview-main-size:${previewMainFontMaxForKey(appearanceKey)};--preview-main-bottom-inset:${altLayout.mainBottomInset}px;--preview-label-safe-h:${altLayout.safeH}px;--preview-key-bg:${previewColors.backgroundCss};color:${previewColors.textCss};--preview-icon-color:${previewColors.iconCss};border-color:${previewColors.borderCss};--preview-key-shadow:${previewColors.borderCss};border-width:${borderWidth}px;border-style:${borderWidth > 0 ? 'solid' : 'none'};`;
        const alt = keySwipeHintHtml(key, altLayout, previewColors);
        let badges = "";
        if (state.previewShowHints !== false) {
          if (key.longPress) badges += `<span class="key-badge key-badge-lp" title="长按事件"></span>`;
          if (key.tap) badges += `<span class="key-badge key-badge-macro" title="含点击宏"></span>`;
          if (key.swipeUp || key.swipeDown) badges += `<span class="key-badge key-badge-swipe" title="含上下划动"></span>`;
          else if (key.swipe) badges += `<span class="key-badge key-badge-swipe-legacy" title="含划动（旧单槽）"></span>`;
        }
        if (badges) badges = `<span class="layout-key-badges" aria-hidden="true">${badges}</span>`;
        const originalIndex = sourceKey.__workspaceIndex ?? (typeof sourceKey.__dupOf === "number" ? sourceKey.__dupOf : keyIndex);
        const previewEditTitle = `${keyTypeLabel(sourceKey.type)}${state.previewComposing ? "（合成中预览）" : ""}。点击按键可直接编辑`;
        // PlaceholderKey 始终只承担布局占位，不在预览中绘制成独立按键；
        // transparent 仅影响编辑器/导出语义，不能改变预览的空白占位外观。
        const isGhostPlaceholder = sourceKey.type === "PlaceholderKey";
        const dupAttr = typeof sourceKey.__dupOf === "number" ? ` data-preview-dup="1"` : "";
        const slotHtml = isGhostPlaceholder
          ? `<div class="layout-key-slot" style="--key-width:${widthPercent}"><div class="layout-key placeholder-key-ghost" style="--key-width:${widthPercent}" data-preview-row="${rowIndex}" data-preview-key="${originalIndex}"${dupAttr} tabindex="0" role="button" title="${escapeAttr(previewEditTitle)}"></div></div>`
          : `<div class="layout-key-slot" style="--key-width:${widthPercent}"><div class="layout-key ${previewVariantClass(appearanceKey)} ${keyExtraClasses}" style="${escapeAttr(keyStyle)}" data-preview-row="${rowIndex}" data-preview-key="${originalIndex}"${dupAttr} tabindex="0" role="button" title="${escapeAttr(previewEditTitle)}"><span class="layout-key-blur-mask"></span><span class="layout-key-blur-tint"></span><span class="layout-key-main">${previewKeyFaceHtml(key)}</span>${alt}${badges}</div></div>`;
        if (splitLayout && splitLayout.gapAfter === keyIndex) {
          const renderedGapPct = Math.max(0, (splitLayout.gapFracRendered ?? splitGapFrac) * 100).toFixed(4);
          return `${slotHtml}<div class="layout-key-slot layout-split-gap" style="--key-width:${renderedGapPct}%"></div>`;
        }
        return slotHtml;
      }).join("")}</div></div>`;
    }).join("");
    // 状态区展开只替换键盘区的内容、绝不改变预览高度：键盘行继续留在 DOM 里当高度基准
    // （visibility:hidden 仍参与布局），状态区叠在它上方并裁剪收口。因为高度由未展开时的
    // 键盘行决定，所以勾选前后卡片外框尺寸、工具栏位置都不位移；状态区条目比按键少，
    // 下方留白是正常结果，不为了填满而拉伸按键。
    const keyboardAreaHtml = buildAuxBarPreviewHtml(auxBarConfig, auxBarKeys,
      `<div class="preview-ripple-board">${rowsHtml}</div>`, cfg, auxGeometry, rows.length);
    root.innerHTML = kbToolbarHtml + (kbStatusAreaHtml
      ? `<div class="kb-tb-status-stage"><div class="kb-tb-status-underlay" aria-hidden="true">${keyboardAreaHtml}</div><div class="kb-tb-status-overlay">${kbStatusAreaHtml}</div></div>`
      : keyboardAreaHtml);
    requestAnimationFrame(() => {
      pinPreviewContainerWidth();
      syncPreviewBlurMaskGeometry();
      fitLayoutPreviewText();
    });
    const height = landscape ? getHeightOverrideLandscape() : getHeightOverride();
    const kbMeta = kbToolbarHtml ? `，键盘工具栏预览${state.previewKbToolbarStatus ? " + 状态区(替换键盘)" : ""}` : "";
    const auxMeta = auxBarConfig ? `，辅助选择栏 ${auxBarConfig.position}${auxBarConfig.position !== "above_preedit" ? ` ${Math.round(auxBarConfig.sizePercent)}%` : "（显示位置示意，实际候选标签由输入法提供）"}` : "";
    const splitMeta = splitRender
      ? `，分体布局（中缝 ${Math.round(splitGapFrac * 100)}%${splitAlignHalves ? "" : "，不强制对齐"}）`
      : "";
    setStatus("layout-preview-meta", `${entryKey(state.selectedBase, state.selectedSubmode)}，${landscape ? "横屏" : "竖屏"}${state.previewComposing ? "，合成中" : ""}${height ? `，键盘高度 ${height}%` : ""}${splitMeta}${auxMeta}${kbMeta}`, "");
    renderThemeSupplementPreview();
    schedulePreviewThemeSurfaces(root, rows, auxBarKeys, previewScale);
    updateFixedChromeMetrics();
  }

  function resolveVerticalAuxBarPreview(config, keys, keyRowCount, totalHeight) {
    // BaseKeyboard 限制自定义键数；固定末键也取这一截断列表的最后一个。
    const visibleKeys = keys.slice(0, keyRowCount);
    const heightPercents = resolveRowHeightPercents(visibleKeys.map(key => [key]));
    const lastIndex = visibleKeys.length - 1;
    const pinnedPercent = state.previewComposing && config.pinLastKey && lastIndex >= 0
      ? Math.min(50, heightPercents[lastIndex] || 0) : 0;
    const viewportHeight = Math.max(0, Number(totalHeight) || 0) * (1 - pinnedPercent / 100);
    const visibleCount = normalizeAuxBarTabVisibleCount(config.tabVisibleCount);
    return { keys: visibleKeys, heightPercents, lastIndex, pinnedPercent, viewportHeight, visibleCount,
      tabHeight: viewportHeight > 0 ? Math.max(1, Math.floor(viewportHeight / visibleCount)) : 0,
      // 固定示例只用于尺寸预览；实际音节由输入法提供。
      tabs: state.previewComposing ? ["ni", "hao", "zhong", "zhou", "e", "shu", "ru", "fa", "ce", "shi"] : [] };
  }

  function buildAuxBarPreviewHtml(auxBarConfig, auxBarKeys, rowsHtml, cfg, geometry = resolveAuxBarPreviewGeometry(auxBarConfig, false, 0), keyRowCount = getRows().length) {
    if (!auxBarConfig) return rowsHtml;
    const vertical = auxBarConfig.position === "left" || auxBarConfig.position === "right";
    const verticalModel = vertical ? resolveVerticalAuxBarPreview(auxBarConfig, auxBarKeys, keyRowCount, geometry.mainHeight) : null;
    if (vertical) auxBarKeys = verticalModel.keys;
    const verticalHeights = verticalModel?.heightPercents || resolveRowHeightPercents(auxBarKeys.map((key) => [key]));
    const borderWidth = cfg.borderEnabled ? (cfg.borderOutline ? 1 : 0) : 0;
    const keyStyleOf = (key) => {
      const colors = resolvePreviewColorsForKey(resolvePreviewKey(key).appearanceKey);
      return `--preview-main-size:${previewMainFontMaxForKey(key)};--preview-key-bg:${colors.backgroundCss};color:${colors.textCss};--preview-icon-color:${colors.iconCss || colors.textCss};border-color:${colors.borderCss};--preview-key-shadow:${colors.borderCss};border-width:${borderWidth}px;border-style:${borderWidth > 0 ? 'solid' : 'none'};`;
    };
    const chipOf = (key, auxIndex, heightPercent = verticalHeights[auxIndex] || 0) => {
      const active = resolvePreviewKey(key);
      const scale = geometry.dpScale || 1;
      const slotHeight = vertical ? (geometry.mainHeight || 0) * heightPercent / 100 : geometry.height || 0;
      const keyHeight = slotHeight > 0 ? effectivePreviewKeyHeight(slotHeight, (Number(cfg.keyVGap) || 0) * scale) : 0;
      const layout = resolvePreviewAltTextLayout(active.key, cfg.punctPos, keyHeight, scale, active.appearanceKey);
      const colors = resolvePreviewColorsForKey(active.appearanceKey);
      const style = `${keyStyleOf(key)}--preview-main-bottom-inset:${layout.mainBottomInset}px;--preview-label-safe-h:${layout.safeH}px;`;
      return `<div class="layout-key-slot" style="--key-width:0%;--aux-key-flex:${verticalHeights[auxIndex] || 0}"><div class="layout-key ${previewVariantClass(active.appearanceKey)}${layout.moveMain ? " preview-alt-moves-main" : ""}" style="${escapeAttr(style)}" data-preview-aux-key="${auxIndex}" tabindex="0" role="button" title="${escapeAttr(`${keyTypeLabel(key.type)}。点击按键可直接编辑`)}"><span class="layout-key-blur-mask"></span><span class="layout-key-blur-tint"></span><span class="layout-key-main">${previewKeyFaceHtml(active.key)}</span>${keySwipeHintHtml(active.key, layout, colors)}</div></div>`;
    };
    let auxKeysHtml = auxBarKeys.length
      ? `<div class="keys aux-bar-keys">${auxBarKeys.map((key, index) => chipOf(key, index)).join("")}</div>`
      : `<div class="aux-bar-placeholder">辅助选择栏（无按键，运行时显示候选标签页）</div>`;
    if (vertical && state.previewComposing) {
      const { tabs: examples, lastIndex, pinnedPercent, tabHeight, visibleCount } = verticalModel;
      const tabSize = tabHeight > 0 ? tabHeight + "px" : (100 / visibleCount) + "%";
      const colors = resolvePreviewColorsForKey({ type: "AlphabetKey" });
      const tabs = examples.map((text) => `<div class="layout-key-slot" style="flex:0 0 ${tabSize};height:${tabSize};width:100%"><div class="layout-key" style="background:${colors.backgroundCss};color:${colors.textCss};height:calc(100% - var(--preview-key-vgap, 0px) * 2)"><span class="layout-key-main">${text}</span></div></div>`).join("");
      const pinned = pinnedPercent > 0
        ? `<div class="keys aux-bar-keys aux-bar-pinned-key" style="height:${pinnedPercent}%;flex:0 0 ${pinnedPercent}%">${chipOf(auxBarKeys[lastIndex], lastIndex, pinnedPercent)}</div>` : "";
      auxKeysHtml = `<div class="aux-bar-composing-preview" style="display:flex;flex-direction:column;width:100%;height:100%;min-height:0"><div class="keys aux-bar-keys aux-bar-tab-examples" title="音节示例，实际内容由输入法提供" style="flex:1 1 0;height:0;min-height:0;overflow:hidden;align-items:stretch">${tabs}</div>${pinned}</div>`;
    }
    const heightStyle = Number(geometry.height) > 0
      ? `height:${geometry.height}px;--row-height:${geometry.height}px;--key-height:${Math.max(1, geometry.height - (Number(cfg.keyVGap) || 0) * 2 * (geometry.dpScale || 1))}px;`
      : "";
    const auxHtml = `<div class="aux-bar-preview aux-bar-${escapeAttr(auxBarConfig.position)}" style="--aux-bar-size:${geometry.sizePercent}%;${heightStyle}">${auxKeysHtml}</div>`;
    const position = auxBarConfig.position;
    if (position === "above_preedit") {
      return `<div class="aux-bar-above-preedit">${auxHtml}</div>${rowsHtml}`;
    }
    if (position === "top") {
      return `${auxHtml}${rowsHtml}`;
    }
    if (position === "bottom") {
      return `${rowsHtml}${auxHtml}`;
    }
    if (position === "left") {
      return `<div class="aux-bar-hwrap" style="--aux-bar-size:${geometry.sizePercent}%"><div class="aux-bar-vwrap aux-bar-left-v">${auxHtml}</div><div class="aux-bar-main">${rowsHtml}</div></div>`;
    }
    if (position === "right") {
      return `<div class="aux-bar-hwrap" style="--aux-bar-size:${geometry.sizePercent}%"><div class="aux-bar-main">${rowsHtml}</div><div class="aux-bar-vwrap aux-bar-right-v">${auxHtml}</div></div>`;
    }
    return rowsHtml;
  }

  // Preview click-to-edit: open the existing key editor dialog for the
  // preview key under the pointer. Runs once via delegation on
  // #layout-preview, so re-renders (innerHTML) never duplicate listeners.
  // Note: unlike the row-editor chips (which open on touch pointerup and
  // must swallow the trailing compat click via layoutKeyDialogTouchOpenUntil),
  // preview opens synchronously inside the click itself, so no compat click
  // follows and the guard must NOT be armed — otherwise the user's first
  // real click inside the dialog would be eaten on desktop.
  function openPreviewKeyEditor(target) {
    if (!target || typeof openKeyEditorDialog !== "function") return false;
    const auxAttr = target.getAttribute("data-preview-aux-key");
    if (auxAttr !== null && auxAttr !== "") {
      const auxIndex = Number(auxAttr);
      if (!Number.isInteger(auxIndex) || auxIndex < 0 || auxIndex >= getAuxBarKeys().length) return false;
      if (layoutWorkspace && !layoutWorkspace.guard(() => openPreviewKeyEditor(target))) return false;
      openKeyEditorDialog(-1, -1, false, auxIndex);
      return true;
    }
    const rowAttr = target.getAttribute("data-preview-row");
    const keyAttr = target.getAttribute("data-preview-key");
    if (rowAttr === null || keyAttr === null || rowAttr === "" || keyAttr === "") return false;
    const rowIndex = Number(rowAttr);
    const keyIndex = Number(keyAttr);
    // A separately configured split preview must edit the split source it displays.
    if (state.previewSplit && !state.editingSplit && getVariantRows(state.selectedBase, state.selectedSubmode)) {
      if (layoutWorkspace && !layoutWorkspace.guard(() => openPreviewKeyEditor(target))) return false;
      layoutWorkspace?.suspend();
      state.editingSplit = true;
      syncLayoutUiFromState();
    }
    const rows = getRows();
    if (!Number.isInteger(rowIndex) || !Number.isInteger(keyIndex)) return false;
    if (!rows[rowIndex] || keyIndex < 0 || keyIndex >= rows[rowIndex].length) return false;
    if (layoutWorkspace) layoutWorkspace.select(rowIndex, keyIndex);
    else openKeyEditorDialog(rowIndex, keyIndex, false);
    return true;
  }

  let previewKeyEditingBound = false;
  function initPreviewKeyEditing() {
    if (previewKeyEditingBound) return;
    const root = el("layout-preview");
    if (!root) return;
    previewKeyEditingBound = true;
    root.addEventListener("click", (ev) => {
      if (ev.defaultPrevented) return;
      if (typeof el === "function" && el("layout-key-dialog")?.open) return;
      const target = ev.target?.closest?.("[data-preview-row][data-preview-key], [data-preview-aux-key]");
      if (!target || !root.contains(target)) return;
      if (ev.detail !== 0 && !isPointInsideElement(ev.clientX, ev.clientY, target)) return;
      openPreviewKeyEditor(target);
    });
    root.addEventListener("keydown", (ev) => {
      if (ev.key !== "Enter" && ev.key !== " ") return;
      const target = ev.target?.closest?.("[data-preview-row][data-preview-key], [data-preview-aux-key]");
      if (!target || !root.contains(target)) return;
      if (typeof el === "function" && el("layout-key-dialog")?.open) return;
      ev.preventDefault();
      openPreviewKeyEditor(target);
    });
  }

  function pinPreviewContainerWidth() {
    const root = el("layout-preview");
    if (!root) return;
    // Every workspace breakpoint uses the same measured keyboard width as its height.
    // 按完整键盘画布定宽，不能用辅助栏内部的主行宽度反向收缩容器。
    const contentWidth = Number.parseFloat(root.style.getPropertyValue("--preview-keyboard-max-width"));
    if (Number.isFinite(contentWidth) && contentWidth > 0) {
      const centerWidth = root.closest(".preview-center")?.clientWidth || Infinity;
      const style = getComputedStyle(root);
      const padding = (Number.parseFloat(style.paddingLeft) || 0) + (Number.parseFloat(style.paddingRight) || 0);
      root.style.width = `${Math.min(contentWidth + padding, centerWidth)}px`;
    }
  }

  function syncPreviewBlurMaskGeometry() {
    const root = el("layout-preview");
    const theme = currentThemeEntry();
    if (!root || !theme) return;
    const sourceUrl = themePreviewImage(theme).url;
    const blurRadius = themeBackgroundBlurRadius(theme.backgroundImageObject);
    const brightness = themeBackgroundBrightness(theme.backgroundImageObject);
    const enabled = !!sourceUrl && blurRadius > 0;
    const rootRect = root.getBoundingClientRect();
    root.style.setProperty("--preview-bg-url", enabled ? `url("${sourceUrl}")` : "none");

    // Use center-crop sizing (matching Android's calculateCenterCropSource)
    // instead of stretching the image to the container.
    const meta = sourceUrl ? state.themeImageMetaByUrl.get(sourceUrl) : null;
    const imgW = Number(meta?.width) || 0;
    const imgH = Number(meta?.height) || 0;
    let bgWidth, bgHeight, cropOffsetX, cropOffsetY;
    if (imgW > 0 && imgH > 0 && rootRect.width > 0 && rootRect.height > 0) {
      const scale = Math.max(rootRect.width / imgW, rootRect.height / imgH);
      bgWidth = imgW * scale;
      bgHeight = imgH * scale;
      cropOffsetX = (bgWidth - rootRect.width) / 2;
      cropOffsetY = (bgHeight - rootRect.height) / 2;
    } else {
      // Fallback: stretch to container (no center-crop without image dimensions)
      bgWidth = rootRect.width;
      bgHeight = rootRect.height;
      cropOffsetX = 0;
      cropOffsetY = 0;
    }
    root.style.setProperty("--preview-bg-width", `${Math.max(1, bgWidth)}px`);
    root.style.setProperty("--preview-bg-height", `${Math.max(1, bgHeight)}px`);

    root.style.setProperty("--preview-bg-blur", `${blurRadius}px`);
    root.style.setProperty("--preview-bg-bleed", `${Math.max(16, blurRadius * 2)}px`);
    root.style.setProperty("--preview-bg-brightness", `${brightness}%`);
    root.style.setProperty("--preview-bg-mask-opacity", enabled ? "1" : "0");
    root.style.setProperty("--preview-bg-key-tint-opacity", enabled ? "0.58" : "1");
    root.querySelectorAll(".layout-key").forEach((key) => {
      const rect = key.getBoundingClientRect();
      key.style.setProperty("--preview-bg-x", `${rect.left - rootRect.left + cropOffsetX}px`);
      key.style.setProperty("--preview-bg-y", `${rect.top - rootRect.top + cropOffsetY}px`);
    });
  }

  function fitLayoutPreviewText(mainNodes = null) {
    const scopedNodes = Array.isArray(mainNodes) ? mainNodes : null;
    const root = el("layout-preview");
    const scale = Number.parseFloat(root?.style.getPropertyValue("--preview-scale")) || 1;
    if (root && !scopedNodes) bindPreviewKeyFaces(root, scale);
    const canvas = fitLayoutPreviewText.canvas || (fitLayoutPreviewText.canvas = document.createElement("canvas"));
    const ctx = canvas.getContext("2d");
    const fitText = (node, maxSize, minSize, weight, reserve = 8) => {
      maxSize *= scale;
      minSize *= scale;
      reserve *= scale;
      const key = node.closest(".layout-key");
      if (!key) return;
      const icon = node.querySelector(".layout-key-icon");
      if (icon && !icon.hidden) { node.style.lineHeight = "normal"; return; }
      const value = node.textContent || "";
      if (!value || key.clientWidth <= 0 || key.clientHeight <= 0) return;
      const width = Math.max(1, key.clientWidth - Math.min(reserve, key.clientWidth / 2));
      const movesMain = key.classList.contains("preview-alt-moves-main");
      const isMain = node.classList.contains("layout-key-main");
      const isBottomAlt = node.classList.contains("layout-key-alt") && node.classList.contains("bottom");
      const mainInset = movesMain ? Number.parseFloat(key.style.getPropertyValue("--preview-main-bottom-inset")) || 0 : 0;
      const maxHeight = isMain
        ? Math.max(1, Math.floor(key.clientHeight - mainInset - 4 * scale))
        : isBottomAlt
          ? 10 * scale
          : Math.max(6 * scale, Math.floor(key.clientHeight * 0.4));
      let size = maxSize;
      const computed = getComputedStyle(node);
      const measure = () => {
        ctx.font = `${computed.fontStyle || "normal"} ${computed.fontWeight || weight} ${size}px ${computed.fontFamily || 'sans-serif'}`;
        const metrics = ctx.measureText(value);
        const fontHeight = Number(metrics.fontBoundingBoxAscent) + Number(metrics.fontBoundingBoxDescent);
        const glyphHeight = Number(metrics.actualBoundingBoxAscent) + Number(metrics.actualBoundingBoxDescent);
        const glyphWidth = Number(metrics.actualBoundingBoxLeft) + Number(metrics.actualBoundingBoxRight);
        return { width: Math.max(metrics.width, Number.isFinite(glyphWidth) ? glyphWidth : 0), height: Math.max(size, Number.isFinite(fontHeight) ? fontHeight : 0, Number.isFinite(glyphHeight) ? glyphHeight : 0) };
      };
      let measured = measure();
      while (size > minSize && (measured.width > width || measured.height > maxHeight)) {
        size = Math.max(minSize, size - 1);
        measured = measure();
      }
      // AutoScaleTextView keeps scaling proportionally when a long label or short
      // row cannot fit. The usual readable minimum is not a clipping boundary.
      for (let attempt = 0; attempt < 8 && (measured.width > width || Math.ceil(measured.height) > maxHeight); attempt++) {
        size *= Math.min(width / Math.max(1, measured.width), maxHeight / Math.max(1, measured.height)) * 0.98;
        measured = measure();
      }
      node.style.fontSize = `${size}px`;
      node.style.lineHeight = `${Math.ceil(measured.height)}px`;
    };

    (scopedNodes || document.querySelectorAll("#layout-preview .layout-key-main")).forEach((node) => {
      const key = node.closest(".layout-key");
      const max = Number.parseFloat(key?.style.getPropertyValue("--preview-main-size")) || 23;
      fitText(node, max, 7, 600, 8);
    });
    if (scopedNodes) return;
    document.querySelectorAll("#layout-preview .layout-key-native-alt").forEach((node) => {
      const max = 10.666667 * scale;
      const value = node.textContent || "";
      const style = getComputedStyle(node);
      const width = Math.max(1, node.clientWidth - (Number.parseFloat(style.paddingLeft) || 0) - (Number.parseFloat(style.paddingRight) || 0));
      ctx.font = `700 ${max}px -apple-system, BlinkMacSystemFont, "Segoe UI", Arial, sans-serif`;
      node.style.fontSize = `${Math.max(1, Math.min(max, max * width / Math.max(1, ctx.measureText(value).width)))}px`;
    });
  }

  function updateFixedChromeMetrics() {
    // 预览面板为文档流自然高度（借鉴 foxy-see-me）：不再按视口压缩 zoom，
    // 键盘以原始尺寸渲染；顶栏/预览随页面滚动，悬浮工具接管离开后的操作。
    const topbar = document.querySelector(".topbar");
    const preview = document.querySelector(".keyboard-preview-panel");
    const topbarHeight = topbar?.offsetHeight || 0;
    const previewHeight = preview?.offsetHeight || 0;
    // 钳制防反馈循环：顶栏异常撑高时不把大值写回定位变量
    const safeTopbarHeight = Math.min(Math.max(topbarHeight, 56), 160);
    document.documentElement.style.setProperty("--topbar-height", `${safeTopbarHeight}px`);
    document.documentElement.style.setProperty("--preview-panel-height", `${previewHeight}px`);

    // Balance theme side heights AFTER zoom is applied — purely visual, doesn't affect scaling
    requestAnimationFrame(() => balanceThemeSideHeights());
  }

  function balanceThemeSideHeights() {
    const center = document.querySelector(".preview-center");
    const sides = document.querySelectorAll(".theme-preview-extra-side");
    if (!center || sides.length === 0) return;
    const centerH = center.offsetHeight;
    sides.forEach(side => {
      if (centerH > 0) {
        side.style.minHeight = centerH + "px";
      } else {
        side.style.minHeight = "";
      }
    });
  }

  function defaultRowHeightPercent(rowCount) {
    if (rowCount <= 0) return 25;
    return Math.max(1, 100 / rowCount);
  }

  function resolveRowHeightPercents(rows) {
    if (!rows.length) return [];

    const parsedPercents = rows.map((row) => {
      const rowMax = row
        .map((key) => Number(key.rowHeightPercent))
        .filter((value) => Number.isFinite(value) && value >= 1 && value <= 100)
        .reduce((max, value) => Math.max(max, value), 0);
      return rowMax > 0 ? rowMax : null;
    });
    const definedSum = parsedPercents.filter((value) => value != null).reduce((sum, value) => sum + value, 0);
    const undefinedCount = parsedPercents.filter((value) => value == null).length;

    const distributed = undefinedCount === 0
      ? parsedPercents.map((value) => value || 0)
      : (() => {
          const remaining = Math.max(0, 100 - definedSum);
          const avg = remaining / undefinedCount;
          return parsedPercents.map((value) => value != null ? value : avg);
        })();

    const sum = distributed.reduce((acc, value) => acc + value, 0);
    if (sum <= 0) {
      const fallback = defaultRowHeightPercent(rows.length);
      return Array.from({ length: rows.length }, () => fallback);
    }

    return distributed.map((value) => value * 100 / sum);
  }

  function normalizePreviewMetrics(raw) {
    if (!raw || typeof raw !== "object") return null;
    const screenWidthPx = Number(raw.screenWidthPx);
    const screenHeightPx = Number(raw.screenHeightPx);
    const keyboardHeightPx = Number(raw.keyboardHeightPx);
    if (!Number.isFinite(screenWidthPx) || !Number.isFinite(screenHeightPx) || !Number.isFinite(keyboardHeightPx)) {
      return null;
    }
    return {
      screenWidthPx,
      screenHeightPx,
      keyboardHeightPx,
      density: Number(raw.density) || 1,
      densityDpi: Number(raw.densityDpi) || 0,
      orientation: String(raw.orientation || ""),
      keyboardHeightPercent: Number(raw.keyboardHeightPercent) || 0,
      keyboardHeightPercentLandscape: Number(raw.keyboardHeightPercentLandscape) || 0,
      keyboardSidePaddingPx: Number(raw.keyboardSidePaddingPx) || 0,
      keyboardBottomPaddingPx: Number(raw.keyboardBottomPaddingPx) || 0,
      kawaiiBarHeightPx: Number(raw.kawaiiBarHeightPx) || 0
    };
  }

  /* 预览几何的唯一真源：输入法量测值；没有量测时用同一机型的名义参数。
   *
   * 关键点：maxWidth 是设备的**逻辑宽度（dp）**，不是预览显示宽度。预览画布宽
   * （--preview-keyboard-max-width）另由 resolvePreviewKeyboardWidth 给，两者之比就是
   * 本预览的 px/dp；工具栏 40dp、底栏 50dp、圆角 12dp 等常量都乘这个比例。
   * 曾经没有量测时直接返回 null，调用方退回「360dp 宽 + 20/9 名义高」，
   * 于是工具栏按 40 CSS px（≈25dp）绘制、键盘行却按 30% 的另一套比例撑高，
   * 同一块预览里出现两种密度，和实机必然对不上。 */
  function resolvePreviewLandscape() {
    if (state.previewOrientation === "landscape") return true;
    if (state.previewOrientation === "portrait") return false;
    return state.activeTab !== "tab-symbols" && state.selectedBase !== TEXT_EDITOR_LAYOUT_NAME && !!state.previewSplit;
  }

  function resolvePreviewMetrics(landscape = false) {
    const measured = state.themeAppSync?.previewMetrics;
    const metrics = measured && Number.isFinite(Number(measured.screenWidthPx))
      && Number.isFinite(Number(measured.screenHeightPx))
      ? measured
      : NOMINAL_PREVIEW_DEVICE;
    const rawWidth = Math.max(1, Number(metrics.screenWidthPx));
    const rawHeight = Math.max(1, Number(metrics.screenHeightPx));
    const screenWidthPx = landscape ? Math.max(rawWidth, rawHeight) : Math.min(rawWidth, rawHeight);
    const screenHeightPx = landscape ? Math.min(rawWidth, rawHeight) : Math.max(rawWidth, rawHeight);
    const density = Math.max(0.1, Number(metrics.density) || 1);
    const measuredLandscape = String(metrics.orientation).toLowerCase() === "landscape" || rawWidth > rawHeight;
    const hasTwoPercentages = Number(metrics.keyboardHeightPercentLandscape) > 0;
    // The current bridge exports one percentage for the captured orientation. Only
    // consume it as portrait when the capture is portrait, or an explicit pair exists.
    const portraitPercent = !measuredLandscape || hasTwoPercentages
      ? (Number(metrics.keyboardHeightPercent) > 0 ? Number(metrics.keyboardHeightPercent) : 30) : 30;
    const landscapePercent = hasTwoPercentages ? Number(metrics.keyboardHeightPercentLandscape)
      : measuredLandscape && Number(metrics.keyboardHeightPercent) > 0 ? Number(metrics.keyboardHeightPercent) : 49;
    const keyboardHeightPercent = landscape
      ? landscapePercent : portraitPercent;
    // Measured height belongs to its captured orientation; rotating must use the other
    // direction's percentage instead of transplanting a portrait window into landscape.
    const keyboardHeightPx = Math.max(1,
      measuredLandscape === landscape && Number(metrics.keyboardHeightPx) > 0
        ? Number(metrics.keyboardHeightPx) : screenHeightPx * keyboardHeightPercent / 100);
    // 逻辑宽度即设备 dp 宽；横向时取长边。
    const maxWidth = Math.max(320, screenWidthPx / density);
    // windowManager.view 的键盘内容高度；Kawaii Bar 和底部留白在它外部。
    const targetHeight = Math.max(1, maxWidth * keyboardHeightPx / screenWidthPx);
    const sideDp = Math.max(0, Number(metrics.keyboardSidePaddingPx || 0) / density);
    const bottomDp = Math.max(0, Number(metrics.keyboardBottomPaddingPx || 0) / density);
    // Kawaii Bar 在 IME 内部占据顶部 40dp；没有量测时按 40dp 兜底。
    const barPx = Number(metrics.kawaiiBarHeightPx) > 0 ? Number(metrics.kawaiiBarHeightPx) : density * 40;
    const topBarDp = Math.max(0, barPx / density);
    return {
      maxWidth,
      targetHeight,
      keyboardHeightPercent,
      sidePadding: Math.min(maxWidth / 3, sideDp),
      bottomPadding: Math.min(targetHeight / 3, bottomDp),
      topBarHeight: topBarDp
    };
  }

  function resolvePreviewAvailableWidth(root, landscape = false) {
    const center = root?.closest?.(".preview-center");
    const containerWidth = Number(center?.clientWidth || root?.clientWidth || 0);
    if (!Number.isFinite(containerWidth) || containerWidth <= 0) {
      return landscape ? LIVE_PREVIEW_SPLIT_MAX_WIDTH : LIVE_PREVIEW_KEYBOARD_MAX_WIDTH;
    }
    const style = root ? getComputedStyle(root) : null;
    const horizontalPadding = (Number.parseFloat(style?.paddingLeft || "0") || 0)
      + (Number.parseFloat(style?.paddingRight || "0") || 0);
    return Math.max(1, containerWidth - horizontalPadding);
  }

  /* 预览画布宽度只决定「放多大」，不代表设备 dp 宽。设备 dp 宽在 metrics.maxWidth，
   * 两者之比由调用方换算成 px/dp。 */
  function resolvePreviewKeyboardWidth(root, previewMetrics, landscape = false) {
    const displayWidth = landscape ? LIVE_PREVIEW_SPLIT_MAX_WIDTH : LIVE_PREVIEW_KEYBOARD_MAX_WIDTH;
    return Math.max(1, Math.min(displayWidth, resolvePreviewAvailableWidth(root, landscape)));
  }

  /* InputView 将 keyboardHeightPx 直接赋给 windowManager.view；工具栏和底部
   * 留白另外添加。这里不能再次扣除它们，否则四行键盘会少掉整条工具栏的高度。 */
  function resolvePreviewContentHeight(rows, heightScale = 1, renderWidth = null, previewMetrics = null) {
    const metrics = previewMetrics || resolvePreviewMetrics();
    if (!metrics) return null;
    const rowCount = Math.max(1, rows.length);
    // targetHeight follows the actual rendered width so desktop and mobile keep one aspect ratio.
    const width = Number(renderWidth) > 0 ? Number(renderWidth) : metrics.maxWidth;
    const pxPerDp = width / Math.max(1, metrics.maxWidth);
    const targetHeight = metrics.targetHeight * pxPerDp;
    const scale = Number.isFinite(heightScale) && heightScale > 0 ? heightScale : 1;
    return Math.max(1, targetHeight * scale);
  }

  // 无 IME 量测时按 Android 的名义设备比例生成预览高度。
  function resolveFallbackContentHeight(keyboardWidthPx, landscape = false) {
    const override = Number(landscape ? getHeightOverrideLandscape() : getHeightOverride());
    const pct = Number.isFinite(override) && override >= 10 ? override : (landscape ? 49 : 30);
    const nominalAspect = landscape ? 9 / 20 : 20 / 9;
    return keyboardWidthPx * nominalAspect * pct / 100;
  }

  function effectivePreviewKeyHeight(rowHeight, keyVGap) {
    const row = Math.max(1, Number(rowHeight) || 0);
    const gap = Math.max(0, Number(keyVGap) || 0);
    return Math.max(1, row - gap * 2);
  }

  function keyWeight(key) {
    if (key && Object.prototype.hasOwnProperty.call(key, "weight")) {
      const n = Number(key.weight);
      if (Number.isFinite(n)) return n;
    }
    return defaultKeyWeight(key);
  }

  function defaultKeyWeight(key) {
    switch (key?.type) {
      case "CapsKey":
      case "LayoutSwitchKey":
      case "LayerSwitchKey":
      case "ReturnKey":
      case "BackspaceKey":
        return 0.15;
      case "CommaKey":
        return 0.1;
      case "LanguageKey":
        return 0.1;
      case "SpaceKey":
        return 0;
      case "AlphabetKey":
      case "SymbolKey":
      case "MacroKey":
      case "NumPadKey":
        return 0.1;
      case "MiniSpaceKey":
        return 0.15;
      default:
        return 0.1;
    }
  }

  function resolveRegularRowWidths(row) {
    if (!row.length) return [];
    const entries = row.map((key) => {
      const hasWeight = key && Object.prototype.hasOwnProperty.call(key, "weight");
      const defaultWidth = defaultKeyWeight(key);
      const raw = hasWeight ? Number(key.weight) : defaultWidth;
      const width = Number.isFinite(raw) ? raw : defaultWidth;
      return {
        width: Math.max(0, width),
        auto: hasWeight ? width <= 0 : defaultWidth <= 0
      };
    });
    const fixedSum = entries.reduce((sum, item) => sum + (item.auto ? 0 : item.width), 0);
    const flexCount = entries.filter((item) => item.auto).length;
    const remaining = Math.max(0, 1 - fixedSum);
    const flexWidth = flexCount > 0 ? remaining / flexCount : 0;
    return entries.map((item) => item.auto ? flexWidth : item.width);
  }

  function keyVariantClass(key) {
    const classes = [];
    switch (key?.type) {
      case "CapsKey":
      case "LayoutSwitchKey":
      case "LayerSwitchKey":
      case "CommaKey":
      case "SymbolKey":
      case "LanguageKey":
      case "BackspaceKey":
        classes.push("alt-key");
        break;
      case "SpaceKey":
      case "MiniSpaceKey":
        classes.push("space-key");
        break;
      case "ReturnKey":
        classes.push("accent-key");
        break;
    }
    if (key?.type === "MacroKey") classes.push("macro-key");
    if (key?.composeOverride && key?.type !== "MacroKey") classes.push("compose-key");
    return classes.join(" ");
  }

  function keyVariantStyle(key) {
    if (key?.type === "MacroKey") {
      return "background:#3f8f6a;border-color:#3f8f6a;color:#fff;border-width:2px;";
    }
    if (key?.composeOverride && key?.type !== "MacroKey") {
      return "color:#3f8f6a;";
    }
    return "";
  }

  function previewVariantClass(key) {
    const classes = keyVariantClass(key)
      .split(/\s+/)
      .filter((cls) => cls && cls !== "macro-key" && cls !== "compose-key")
    if (key?.type === "LanguageKey") classes.push("language-key");
    return classes.join(" ");
  }

  function renderLayoutEditor() {
    const rows = getRows();
    const root = el("layout-rows");
    root.innerHTML = "";
    rows.forEach((row, rowIndex) => {
      const block = document.createElement("div");
      block.className = "layout-row-editor";
      if (state.dragRow === rowIndex) block.classList.add("dragging");
      block.dataset.rowIndex = String(rowIndex);
      block.innerHTML = `
        <span class="row-drag-handle" title="拖拽第 ${rowIndex + 1} 行排序">${rowIndex + 1}<span aria-hidden="true">⠿</span></span>
        <div class="chip-list key-list" data-row-index="${rowIndex}" title="按住空白处可上下拖拽调整行顺序"></div>
        <button type="button" class="row-settings" title="第 ${rowIndex + 1} 行设置：行高与分体断点" ${row.length ? "" : "disabled"}>设置</button>
        <button type="button" class="row-swipe-menu mini-button" aria-label="第 ${rowIndex + 1} 行操作" aria-haspopup="dialog" aria-controls="layout-swipe-menu">⋯</button>
        <button class="row-add-key" title="新增按键">+</button>
        <button class="row-copy" title="复制整行" ${state.selectedBase === TEXT_EDITOR_LAYOUT_NAME ? "disabled" : ""}>⧉</button>
        <button class="row-delete" title="删除行">🗑</button>
      `;
      block.querySelector(".row-add-key").addEventListener("click", () => openLayoutKeyDialog(rowIndex, -1, true));
      block.querySelector(".row-settings").addEventListener("click", () => openLayoutRowSettings(rowIndex));
      block.querySelector(".row-swipe-menu").addEventListener("click", () => openRowSwipeMenu(rowIndex));
      block.querySelector(".row-copy").addEventListener("click", () => copyLayoutRow(rowIndex));
      block.querySelector(".row-delete").addEventListener("click", () => deleteRow(rowIndex));
      bindRowDrag(block);

      const keysWrap = block.querySelector(".key-list");
      row.forEach((key, keyIndex) => {
        const keyBtn = document.createElement("button");
        let keyTapPointerId = null;
        let keyTapStartX = 0;
        let keyTapStartY = 0;
        keyBtn.className = `layout-chip ${keyVariantClass(key)}`;
        keyBtn.style.cssText = keyVariantStyle(key);
        if (state.dragKey?.row === rowIndex && state.dragKey?.index === keyIndex) {
          keyBtn.classList.add("dragging");
        }
        keyBtn.draggable = true;
        keyBtn.dataset.rowIndex = String(rowIndex);
        keyBtn.dataset.keyIndex = String(keyIndex);
        keyBtn.innerHTML = `
          <span class="chip-main">${escapeHtml(editorKeyLabel(key))}</span>
        `;
        keyBtn.title = `${keyTypeLabel(key.type)}。点击编辑，拖拽排序，右键删除`;
        const openLayoutKeyEditor = () => {
          openLayoutKeyDialog(rowIndex, keyIndex, false);
        };
        keyBtn.addEventListener("click", (ev) => {
          if (Date.now() < state.layoutChipNativeClickSuppressedUntil) return;
          if (!isStrictElementClick(ev, keyBtn)) return;
          if (Date.now() < state.layoutChipClickSuppressedUntil) return;
          openLayoutKeyEditor();
        });
        keyBtn.addEventListener("pointerdown", (ev) => {
          if (ev.button !== 0 || ev.pointerType === "mouse") return;
          state.layoutChipNativeClickSuppressedUntil = Date.now() + 700;
          keyTapPointerId = ev.pointerId;
          keyTapStartX = ev.clientX;
          keyTapStartY = ev.clientY;
        });
        keyBtn.addEventListener("pointerup", (ev) => {
          if (ev.pointerType === "mouse") return;
          if (keyTapPointerId !== ev.pointerId) return;
          keyTapPointerId = null;
          if (state.keyPointerDragActive) return;
          const dx = Math.abs(ev.clientX - keyTapStartX);
          const dy = Math.abs(ev.clientY - keyTapStartY);
          if (dx > 8 || dy > 8) return;
          if (!isPointInsideElement(ev.clientX, ev.clientY, keyBtn)) return;
          if (Date.now() < state.layoutChipClickSuppressedUntil) return;
          state.layoutKeyDialogTouchOpenUntil = Date.now() + 1000;
          openLayoutKeyEditor();
        });
        keyBtn.addEventListener("pointercancel", (ev) => {
          if (keyTapPointerId !== ev.pointerId) return;
          keyTapPointerId = null;
        });
        keyBtn.addEventListener("contextmenu", (ev) => {
          ev.preventDefault();
          const keyName = editorKeyLabel(key);
          if (!confirm(`确认删除按键「${keyName}」？`)) return;
          deleteKey(rowIndex, keyIndex);
        });
        bindKeyDrag(keyBtn);
        keysWrap.appendChild(keyBtn);
      });
      root.appendChild(block);
    });
    const addRowWrap = document.createElement("div");
    addRowWrap.className = "add-row-wrap";
    addRowWrap.innerHTML = `<button id="layout-add-row-footer" class="add-row-button">新增行</button>`;
    addRowWrap.querySelector("button").addEventListener("click", () => {
      getRows().push([]);
      syncLayoutUiFromState();
    });
    root.appendChild(addRowWrap);
  }

  function rowSettingsContext() {
    return JSON.stringify([state.selectedBase, state.selectedSubmode, !!state.editingSplit]);
  }

  function showSwipeMenu(title, read, apply, note) {
    const keys = read();
    if (!keys) return;
    swipeMenuSession = { read, apply, source: JSON.stringify(keys) };
    el("layout-swipe-menu-title").textContent = title;
    el("layout-swipe-menu-origin").value = "";
    el("layout-swipe-menu-origin-row").hidden = !keys.some(swipeKeyNeedsOrigin);
    const eligible = keys.some(key => swappedSwipeKey(key, true));
    el("layout-swipe-menu-swap").disabled = !eligible || !el("layout-swipe-menu-origin-row").hidden;
    setStatus("layout-swipe-menu-status", eligible ? note : "没有可互换的上下滑动作或副标签。", "");
    el("layout-swipe-menu").showModal();
  }

  function applySwipeMenu() {
    const session = swipeMenuSession;
    const keys = session?.read();
    if (!keys || JSON.stringify(keys) !== session.source) {
      setStatus("layout-swipe-menu-status", "目标已变化，请关闭并重新选择。", "err");
      return false;
    }
    const origin = el("layout-swipe-menu-origin").value;
    if (keys.some(swipeKeyNeedsOrigin) && !["up", "down"].includes(origin)) return false;
    const changes = keys.map(key => swappedSwipeKey(key, origin === "up"));
    if (!changes.some(Boolean)) return false;
    session.apply(changes);
    el("layout-swipe-menu").close();
    return true;
  }

  function openRowSwipeMenu(rowIndex) {
    if (layoutWorkspace && !layoutWorkspace.guard(() => openRowSwipeMenu(rowIndex))) return;
    const context = rowSettingsContext();
    const row = getRows()[rowIndex];
    if (!row) return;
    showSwipeMenu(`第 ${rowIndex + 1} 行操作`, () => context === rowSettingsContext() && getRows()[rowIndex] === row ? row : null, changes => {
      const previousSource = JSON.stringify(getRows());
      changes.forEach((key, index) => { if (key) row[index] = key; });
      layoutWorkspace?.rebindAfterSwipe(previousSource);
      syncLayoutUiFromState(false);
      scheduleHistoryCommit();
    }, "一次互换整行中已配置的按键；可撤销，不会写入设备。");
  }

  function openFullKeySwipeMenu() {
    const original = keyDialogState.draft;
    if (!original) return;
    showSwipeMenu("按键操作", () => keyDialogState.draft === original ? [original] : null, ([key]) => {
      keyDialogState.draft = key;
      refreshKeyDialogSummaries();
    }, "只修改当前按键草稿，点保存后写入本地布局。");
  }

  function openLayoutRowSettings(rowIndex) {
    if (layoutWorkspace && !layoutWorkspace.guard(() => openLayoutRowSettings(rowIndex))) return;
    const row = getRows()[rowIndex];
    if (!row?.length) return;
    rowSettingsSession = { rowIndex, context: rowSettingsContext(), source: JSON.stringify(row) };
    el("layout-row-settings-title").textContent = `第 ${rowIndex + 1} 行设置`;
    const heights = row.map(key => Number(key.rowHeightPercent))
      .filter(value => Number.isFinite(value) && value >= 1 && value <= 100);
    el("layout-row-settings-height").value = heights.length ? String(Math.max(...heights)) : "";
    const keepTogether = el("layout-row-settings-keep-together");
    keepTogether.checked = row[0]?.splitRowDisabled === true;
    el("layout-row-settings-keep-wrap").hidden = !state.editingSplit;
    const boundary = el("layout-row-settings-boundary");
    boundary.innerHTML = `<option value="-1">自动分界</option>` + row.slice(0, -1)
      .map((key, index) => `<option value="${index}">第 ${index + 1} 键 ${escapeHtml(editorKeyLabel(key))} 后</option>`).join("");
    const lastBoundary = row.findLastIndex(key => key.splitAfter === true);
    boundary.value = String(lastBoundary >= 0 && lastBoundary < row.length - 1 ? lastBoundary : -1);
    boundary.disabled = !!state.editingSplit && keepTogether.checked;
    setStatus("layout-row-settings-status", "", "");
    el("layout-row-settings-dialog").showModal();
  }

  function saveLayoutRowSettings() {
    const session = rowSettingsSession;
    const row = session && getRows()[session.rowIndex];
    if (!session || session.context !== rowSettingsContext() || JSON.stringify(row) !== session.source) {
      setStatus("layout-row-settings-status", "这一行已经变化，请重新打开行设置。", "err");
      return false;
    }
    const raw = el("layout-row-settings-height").value.trim();
    const height = raw ? Number(raw) : null;
    const boundary = Number(el("layout-row-settings-boundary").value);
    if (raw && (!Number.isFinite(height) || height < 1 || height > 100)) {
      setStatus("layout-row-settings-status", "行高必须在 1..100，留空使用自动分配。", "err");
      return false;
    }
    if (!Number.isInteger(boundary) || boundary < -1 || boundary >= row.length - 1) {
      setStatus("layout-row-settings-status", "请选择这一行内的分界位置。", "err");
      return false;
    }
    row.forEach((key, index) => {
      if (height === null) delete key.rowHeightPercent;
      else key.rowHeightPercent = height;
      if (index === boundary) key.splitAfter = true;
      else delete key.splitAfter;
    });
    if (state.editingSplit) setSplitRowDisabled(row, el("layout-row-settings-keep-together").checked);
    layoutWorkspace?.clear();
    syncLayoutUiFromState();
    rowSettingsSession = null;
    el("layout-row-settings-dialog").close();
    return true;
  }

  function moveRow(from, to, shouldSync = true) {
    const rows = getRows();
    if (from < 0 || to < 0 || from >= rows.length || to >= rows.length || from === to) return null;
    layoutWorkspace?.clear();
    const [row] = rows.splice(from, 1);
    rows.splice(to, 0, row);
    if (shouldSync) syncLayoutUiFromState();
    return to;
  }

  function moveRowToInsertionIndex(from, insertionIndex, shouldSync = true) {
    const rows = getRows();
    if (from < 0 || from >= rows.length) return null;
    const nextIndex = Math.max(0, Math.min(insertionIndex, rows.length - 1));
    if (nextIndex === from) return null;
    layoutWorkspace?.clear();
    const [row] = rows.splice(from, 1);
    rows.splice(nextIndex, 0, row);
    if (shouldSync) syncLayoutUiFromState();
    return nextIndex;
  }

  function copyLayoutRow(rowIndex) {
    if (state.selectedBase === TEXT_EDITOR_LAYOUT_NAME) return;
    if (layoutWorkspace && !layoutWorkspace.guard(() => copyLayoutRow(rowIndex))) return;
    const rows = getRows();
    if (!rows[rowIndex]) return;
    layoutWorkspace?.clear();
    rows.splice(rowIndex + 1, 0, deepClone(rows[rowIndex]));
    syncLayoutUiFromState();
  }

  function deleteRow(rowIndex) {
    if (layoutWorkspace && !layoutWorkspace.guard(() => deleteRow(rowIndex))) return;
    if (!confirm(`删除第 ${rowIndex + 1} 行？`)) return;
    layoutWorkspace?.clear();
    getRows().splice(rowIndex, 1);
    syncLayoutUiFromState();
  }

  // Row metadata stays with the row when its first key is edited or moved.
  function setSplitRowDisabled(row, disabled) {
    row.forEach(key => { delete key.splitRowDisabled; });
    if (disabled && row[0]) row[0].splitRowDisabled = true;
  }

  function deleteKey(rowIndex, keyIndex) {
    if (layoutWorkspace && !layoutWorkspace.guard(() => deleteKey(rowIndex, keyIndex))) return;
    const rows = getRows();
    if (!rows[rowIndex] || keyIndex < 0 || keyIndex >= rows[rowIndex].length) return;
    layoutWorkspace?.clear();
    const splitDisabled = rows[rowIndex][0]?.splitRowDisabled === true;
    rows[rowIndex].splice(keyIndex, 1);
    setSplitRowDisabled(rows[rowIndex], splitDisabled);
    syncLayoutUiFromState();
  }

  function deleteAuxBarKey(auxBarKeyIndex) {
    const keys = getAuxBarKeys();
    if (auxBarKeyIndex < 0 || auxBarKeyIndex >= keys.length) return;
    keys.splice(auxBarKeyIndex, 1);
    setAuxBarKeys(state.selectedBase, state.selectedSubmode, keys);
    syncLayoutUiFromState();
    renderAuxBarKeyChips();
  }

  function bindRowDrag(node) {
    const handle = node.querySelector(".row-drag-handle");
    if (!handle) return;

    const canStartRowDrag = (ev) => {
      if (ev.button !== 0 || state.dragKey) return false;
      const interactive = ev.target.closest?.(".layout-chip, button, input, select, textarea, .cm-editor");
      return !interactive || ev.target.closest?.(".row-drag-handle");
    };

    node.addEventListener("pointerdown", (ev) => {
      if (!canStartRowDrag(ev)) return;
      ev.preventDefault();
      state.dragRowPointerId = ev.pointerId;
      state.dragRow = Number(node.dataset.rowIndex);
      state.dragRowNode = node;
      node.classList.add("dragging");
    });

    node.addEventListener("dragstart", (ev) => {
      if (state.dragKey) {
        ev.preventDefault();
        return;
      }
      ev.preventDefault();
    });
  }

  function rowInsertionIndexFromPointerY(clientY) {
    const rowNodes = Array.from(el("layout-rows").querySelectorAll(":scope > .layout-row-editor"));
    if (!rowNodes.length) return null;
    const sourceIndex = state.dragRow;
    const otherRows = rowNodes
      .map((node, index) => ({ node, index }))
      .filter(({ index }) => index !== sourceIndex);
    for (let slot = 0; slot < otherRows.length; slot++) {
      const rect = otherRows[slot].node.getBoundingClientRect();
      if (clientY < rect.top + rect.height / 2) {
        return slot;
      }
    }
    return rowNodes.length;
  }

  function bindKeyDrag(node) {
    // 桌面端原生拖拽
    node.addEventListener("dragstart", (ev) => {
      ev.stopPropagation();
      ev.dataTransfer.setData("text/x-layout-key", `${node.dataset.rowIndex}:${node.dataset.keyIndex}`);
      ev.dataTransfer.effectAllowed = "move";
      state.dragKey = {
        row: Number(node.dataset.rowIndex),
        index: Number(node.dataset.keyIndex)
      };
      node.classList.add("dragging");
    });
    node.addEventListener("dragend", () => {
      state.dragKey = null;
      syncLayoutUiFromState();
    });
    node.addEventListener("dragover", (ev) => {
      if (!ev.dataTransfer.types.includes("text/x-layout-key")) return;
      ev.preventDefault();
      ev.stopPropagation();
      previewMoveKey(Number(node.dataset.rowIndex), insertionIndexFromKeyEvent(node, ev));
    });
    node.addEventListener("drop", (ev) => {
      ev.preventDefault();
      ev.stopPropagation();
      state.dragKey = null;
      syncLayoutUiFromState();
    });

    // 移动端（touch/pen）使用 pointer 长按拖拽，避免浏览器滚动吞掉触摸手势。
    node.addEventListener("pointerdown", (ev) => {
      if (ev.button !== 0 || ev.pointerType === "mouse") return;
      resetKeyPointerDragState();
      state.keyPointerDragPointerId = ev.pointerId;
      state.keyPointerDragStartX = ev.clientX;
      state.keyPointerDragStartY = ev.clientY;
      state.keyPointerDragNode = node;
      state.keyPointerDragSource = {
        row: Number(node.dataset.rowIndex),
        index: Number(node.dataset.keyIndex)
      };
      try {
        node.setPointerCapture(ev.pointerId);
      } catch (_) {}
      state.keyPointerDragHoldTimer = setTimeout(() => {
        if (state.keyPointerDragPointerId !== ev.pointerId || !state.keyPointerDragSource) return;
        state.dragKey = {
          row: state.keyPointerDragSource.row,
          index: state.keyPointerDragSource.index
        };
        state.keyPointerDragActive = true;
        node.classList.add("dragging");
        renderLayoutEditor();
      }, 150);
    });
  }

  function clearKeyPointerDragHoldTimer() {
    if (state.keyPointerDragHoldTimer != null) {
      clearTimeout(state.keyPointerDragHoldTimer);
      state.keyPointerDragHoldTimer = null;
    }
  }

  function resetKeyPointerDragState() {
    clearKeyPointerDragHoldTimer();
    state.keyPointerDragPointerId = null;
    state.keyPointerDragActive = false;
    state.keyPointerDragStartX = 0;
    state.keyPointerDragStartY = 0;
    state.keyPointerDragNode = null;
    state.keyPointerDragSource = null;
  }

  function abortKeyPointerDrag(pointerId = null) {
    const dragNode = state.keyPointerDragNode;
    resetKeyPointerDragState();
    if (dragNode && pointerId != null) {
      try {
        dragNode.releasePointerCapture(pointerId);
      } catch (_) {}
    }
  }

  function keyPointerDropTargetFromPoint(clientX, clientY) {
    const chip = document.elementFromPoint(clientX, clientY)?.closest?.(".layout-chip");
    if (!chip) return null;
    const direct = chip.closest?.(".key-list");
    if (!direct) return null;
    return {
      row: Number(direct.dataset.rowIndex),
      index: insertionIndexFromKeyEvent(chip, { clientX })
    };
  }

  function popupPointerDropTargetFromPoint(clientX, clientY) {
    const drag = state.popupCandidateDrag;
    if (!drag) return null;
    const chip = document.elementFromPoint(clientX, clientY)?.closest?.(".popup-chip");
    if (!chip) return null;
    const direct = chip.closest?.(".popup-entry-values");
    if (!direct || direct.dataset.popupKey !== drag.key) return null;
    const index = Number(chip.dataset.popupIndex);
    if (!Number.isInteger(index) || index < 0) return null;
    const rect = chip.getBoundingClientRect();
    const placeAfter = clientX > rect.left + rect.width / 2;
    return {
      key: drag.key,
      index: index + (placeAfter ? 1 : 0)
    };
  }

  function keyInsertionIndexFromPointerInRow(list, clientX, clientY) {
    const chips = Array.from(list.querySelectorAll(".layout-chip"));
    if (!chips.length) return 0;
    let bestIndex = chips.length;
    let bestDistance = Number.POSITIVE_INFINITY;
    chips.forEach((chip, index) => {
      const rect = chip.getBoundingClientRect();
      const centerX = rect.left + rect.width / 2;
      const centerY = rect.top + rect.height / 2;
      const dx = centerX - clientX;
      const dy = centerY - clientY;
      const distance = dx * dx + dy * dy;
      if (distance >= bestDistance) return;
      bestDistance = distance;
      bestIndex = clientX > centerX ? index + 1 : index;
    });
    return bestIndex;
  }

  function finishRowPointerDrag() {
    if (state.dragRowPointerId == null) return;
    state.dragRowPointerId = null;
    if (state.dragRow == null) return;
    state.dragRow = null;
    state.dragRowNode = null;
    syncLayoutUiFromState();
  }

  document.addEventListener("pointermove", (ev) => {
    if (state.keyPointerDragPointerId === ev.pointerId) {
      if (!state.keyPointerDragActive) {
        const dx = Math.abs(ev.clientX - state.keyPointerDragStartX);
        const dy = Math.abs(ev.clientY - state.keyPointerDragStartY);
        if (dx > 8 || dy > 8) abortKeyPointerDrag(ev.pointerId);
      } else {
        ev.preventDefault();
        const target = keyPointerDropTargetFromPoint(ev.clientX, ev.clientY);
        if (target) previewMoveKey(target.row, target.index);
      }
    }
    if (state.dragRowPointerId !== ev.pointerId || state.dragRow == null) return;
    ev.preventDefault();
    const insertionIndex = rowInsertionIndexFromPointerY(ev.clientY);
    if (insertionIndex == null) return;
    previewMoveRowToInsertionIndex(insertionIndex);
  });

  document.addEventListener("pointerup", (ev) => {
    if (state.keyPointerDragPointerId === ev.pointerId) {
      const moved = state.keyPointerDragActive && !!state.dragKey;
      abortKeyPointerDrag(ev.pointerId);
      if (moved) {
        state.layoutChipClickSuppressedUntil = Date.now() + 250;
        state.dragKey = null;
        syncLayoutUiFromState();
      }
    }
    if (state.dragRowPointerId !== ev.pointerId) return;
    finishRowPointerDrag();
  });

  document.addEventListener("pointercancel", (ev) => {
    if (state.keyPointerDragPointerId === ev.pointerId) {
      abortKeyPointerDrag(ev.pointerId);
      state.dragKey = null;
      syncLayoutUiFromState();
    }
    if (state.dragRowPointerId !== ev.pointerId) return;
    finishRowPointerDrag();
  });

  document.addEventListener("dragend", () => {
    if (state.dragRow != null) {
      state.dragRowPointerId = null;
      state.dragRow = null;
      state.dragRowNode = null;
      syncLayoutUiFromState();
    }
    if (!state.dragKey) return;
    state.dragKey = null;
    syncLayoutUiFromState();
  });

  function clearMacroStepDragHoldTimer() {
    if (state.macroStepDragHoldTimer != null) {
      clearTimeout(state.macroStepDragHoldTimer);
      state.macroStepDragHoldTimer = null;
    }
  }

  function resetMacroStepDragState() {
    clearMacroStepDragHoldTimer();
    state.macroStepDrag = null;
    state.macroStepDragPointerId = null;
    state.macroStepDragNode = null;
    state.macroStepDragActive = false;
    state.macroStepDragStartX = 0;
    state.macroStepDragStartY = 0;
  }

  function macroStepInsertionIndexFromPointerY(clientY) {
    const root = el("layout-key-macro-event-steps");
    if (!root) return null;
    const stepNodes = Array.from(root.querySelectorAll(":scope > .macro-step-row"));
    if (!stepNodes.length) return null;
    const sourceIndex = state.macroStepDrag;
    const otherRows = stepNodes
      .map((node, index) => ({ node, index }))
      .filter(({ index }) => index !== sourceIndex);
    for (let slot = 0; slot < otherRows.length; slot += 1) {
      const rect = otherRows[slot].node.getBoundingClientRect();
      if (clientY < rect.top + rect.height / 2) return slot;
    }
    return stepNodes.length;
  }

  function moveMacroStepToInsertionIndex(from, insertionIndex) {
    const steps = state.macroEventEditor.steps;
    if (!Array.isArray(steps) || from < 0 || from >= steps.length) return null;
    const nextIndex = Math.max(0, Math.min(insertionIndex, steps.length - 1));
    if (nextIndex === from) return null;
    const [step] = steps.splice(from, 1);
    steps.splice(nextIndex, 0, step);
    return nextIndex;
  }

  function previewMoveMacroStepToInsertionIndex(insertionIndex) {
    if (state.macroStepDrag == null || !Number.isInteger(insertionIndex)) return;
    const movedTo = moveMacroStepToInsertionIndex(state.macroStepDrag, insertionIndex);
    if (movedTo == null) return;
    state.macroStepDrag = movedTo;
    renderMacroEventEditor();
  }

  function canStartMacroStepDrag(ev) {
    if (ev.button !== 0) return false;
    const interactive = ev.target.closest?.("button, input, select, textarea, .cm-editor, .macro-key-row");
    return !interactive;
  }

  function bindMacroStepDrag(node, stepIndex) {
    node.addEventListener("pointerdown", (ev) => {
      if (!canStartMacroStepDrag(ev)) return;
      resetMacroStepDragState();
      state.macroStepDragPointerId = ev.pointerId;
      state.macroStepDragStartX = ev.clientX;
      state.macroStepDragStartY = ev.clientY;
      state.macroStepDragHoldTimer = setTimeout(() => {
        if (state.macroStepDragPointerId !== ev.pointerId) return;
        state.macroStepDrag = stepIndex;
        state.macroStepDragNode = node;
        state.macroStepDragActive = true;
        node.classList.add("dragging");
        renderMacroEventEditor();
      }, 100);
    });
  }

  document.addEventListener("pointermove", (ev) => {
    if (state.popupPointerDragPointerId === ev.pointerId) {
      if (!state.popupPointerDragActive) {
        const dx = Math.abs(ev.clientX - state.popupPointerDragStartX);
        const dy = Math.abs(ev.clientY - state.popupPointerDragStartY);
        if (dx > 8 || dy > 8) abortPopupPointerDrag(ev.pointerId);
      } else {
        ev.preventDefault();
        const target = popupPointerDropTargetFromPoint(ev.clientX, ev.clientY);
        if (target) {
          previewMovePopupCandidate(target.key, target.index);
        }
      }
    }
    if (state.macroStepDragPointerId !== ev.pointerId) return;
    if (!state.macroStepDragActive) {
      const dx = Math.abs(ev.clientX - state.macroStepDragStartX);
      const dy = Math.abs(ev.clientY - state.macroStepDragStartY);
      if (dx > 8 || dy > 8) resetMacroStepDragState();
      return;
    }
    ev.preventDefault();
    const insertionIndex = macroStepInsertionIndexFromPointerY(ev.clientY);
    if (insertionIndex == null) return;
    previewMoveMacroStepToInsertionIndex(insertionIndex);
  });

  document.addEventListener("pointerup", (ev) => {
    if (state.popupPointerDragPointerId === ev.pointerId) {
      const dragKey = state.popupCandidateDrag?.key || "";
      const moved = state.popupPointerDragActive && state.popupCandidateDragMoved;
      abortPopupPointerDrag(ev.pointerId);
      state.popupCandidateDrag = null;
      if (moved) {
        state.popupChipClickSuppressedUntil = Date.now() + 250;
        syncPopupJsonFromState();
        if (dragKey) setStatus("popup-editor-status", `已调整 ${dragKey} 的候选顺序`, "ok");
      }
      state.popupCandidateDragMoved = false;
      renderPopupEditor();
    }
    if (state.macroStepDragPointerId !== ev.pointerId) return;
    const wasActive = state.macroStepDragActive;
    resetMacroStepDragState();
    if (wasActive) renderMacroEventEditor();
  });

  document.addEventListener("pointercancel", (ev) => {
    if (state.popupPointerDragPointerId === ev.pointerId) {
      abortPopupPointerDrag(ev.pointerId);
      state.popupCandidateDrag = null;
      state.popupCandidateDragMoved = false;
      renderPopupEditor();
    }
    if (state.macroStepDragPointerId !== ev.pointerId) return;
    const wasActive = state.macroStepDragActive;
    resetMacroStepDragState();
    if (wasActive) renderMacroEventEditor();
  });

  document.addEventListener("dragover", (ev) => {
    const row = ev.target.closest?.(".layout-row-editor");
    if (row && ev.dataTransfer.types.includes("text/x-layout-row")) {
      ev.preventDefault();
      previewMoveRow(Number(row.dataset.rowIndex));
      return;
    }
    const list = ev.target.closest?.(".key-list");
    if (!list || !ev.dataTransfer.types.includes("text/x-layout-key")) return;
    ev.preventDefault();
    if (ev.target.closest?.(".layout-chip")) return;
    {
      const toRow = Number(list.dataset.rowIndex);
      previewMoveKey(toRow, getRows()[toRow]?.length ?? 0);
    }
  });

  function insertionIndexFromKeyEvent(node, ev) {
    const keyIndex = Number(node.dataset.keyIndex);
    const rect = node.getBoundingClientRect();
    const after = ev.clientX > rect.left + rect.width / 2;
    return keyIndex + (after ? 1 : 0);
  }

  document.addEventListener("drop", (ev) => {
    const row = ev.target.closest?.(".layout-row-editor");
    if (row && ev.dataTransfer.types.includes("text/x-layout-row")) {
      ev.preventDefault();
      state.dragRow = null;
      state.dragRowNode = null;
      syncLayoutUiFromState();
      return;
    }
    const list = ev.target.closest?.(".key-list");
    if (!list || !ev.dataTransfer.types.includes("text/x-layout-key")) return;
    ev.preventDefault();
    state.dragKey = null;
    syncLayoutUiFromState();
  });

  function previewMoveKey(toRow, toIndex) {
    if (!state.dragKey) return;
    const moved = moveKey(state.dragKey.row, state.dragKey.index, toRow, toIndex, false);
    if (!moved) return;
    state.dragKey = moved;
    renderLayoutEditor();
    renderLayoutPreview();
  }

  function previewMoveRow(toRow) {
    if (state.dragRow == null) return;
    if (!Number.isInteger(toRow) || toRow === state.dragRow) return;
    const fromRow = state.dragRow;
    const movedTo = moveRow(state.dragRow, toRow, false);
    if (movedTo == null) return;
    moveRowEditorNode(fromRow, movedTo);
    state.dragRow = movedTo;
    syncRowEditorDatasets();
    renderLayoutPreview();
  }

  function previewMoveRowToInsertionIndex(insertionIndex) {
    if (state.dragRow == null) return;
    if (!Number.isInteger(insertionIndex)) return;
    const fromRow = state.dragRow;
    const movedTo = moveRowToInsertionIndex(fromRow, insertionIndex, false);
    if (movedTo == null) return;
    moveRowEditorNode(fromRow, movedTo);
    state.dragRow = movedTo;
    syncRowEditorDatasets();
    renderLayoutPreview();
  }

  function moveRowEditorNode(fromRow, toRow) {
    const root = el("layout-rows");
    const rowNodes = Array.from(root.querySelectorAll(":scope > .layout-row-editor"));
    const source = state.dragRowNode || rowNodes[fromRow];
    const target = rowNodes[toRow];
    if (!source || !target || source === target) return;
    root.insertBefore(source, fromRow < toRow ? target.nextSibling : target);
    state.dragRowNode = source;
  }

  function syncRowEditorDatasets() {
    const rowNodes = Array.from(el("layout-rows").querySelectorAll(":scope > .layout-row-editor"));
    rowNodes.forEach((rowNode, rowIndex) => {
      rowNode.dataset.rowIndex = String(rowIndex);
      rowNode.classList.toggle("dragging", state.dragRow === rowIndex);
      rowNode.querySelector(".key-list")?.setAttribute("data-row-index", String(rowIndex));
      rowNode.querySelectorAll(".layout-chip").forEach((keyNode, keyIndex) => {
        keyNode.dataset.rowIndex = String(rowIndex);
        keyNode.dataset.keyIndex = String(keyIndex);
      });
    });
  }

  function moveKey(fromRow, fromIndex, toRow, toIndex, shouldSync = true) {
    const rows = getRows();
    if (!rows[fromRow] || !rows[toRow]) return null;
    if (fromIndex < 0 || fromIndex >= rows[fromRow].length) return null;
    layoutWorkspace?.clear();
    const sourceSplitDisabled = rows[fromRow][0]?.splitRowDisabled === true;
    const targetSplitDisabled = rows[toRow][0]?.splitRowDisabled === true;
    const [key] = rows[fromRow].splice(fromIndex, 1);
    const adjusted = fromRow === toRow && toIndex > fromIndex ? toIndex - 1 : toIndex;
    const nextIndex = Math.max(0, Math.min(adjusted, rows[toRow].length));
    if (fromRow === toRow && nextIndex === fromIndex) {
      rows[fromRow].splice(fromIndex, 0, key);
      return null;
    }
    rows[toRow].splice(nextIndex, 0, key);
    setSplitRowDisabled(rows[fromRow], sourceSplitDisabled);
    if (fromRow !== toRow) setSplitRowDisabled(rows[toRow], targetSplitDisabled);
    if (shouldSync) syncLayoutUiFromState();
    return { row: toRow, index: nextIndex };
  }

  function openLayoutKeyDialog(rowIndex, keyIndex, isNew) {
    if (layoutWorkspace && !layoutWorkspace.guard(() => openLayoutKeyDialog(rowIndex, keyIndex, isNew))) return;
    layoutWorkspace?.clear();
    openKeyEditorDialog(rowIndex, keyIndex, isNew);
  }

  function openKeyEditorDialog(rowIndex, keyIndex, isNew, auxBarKeyIndex = -1) {
    try {
      const auxBarMode = auxBarKeyIndex >= 0 || (isNew && keyDialogState.auxBarMode && rowIndex === -1);
      const key = isNew
        ? (auxBarMode ? { type: "AlphabetKey", main: "x", alt: "" } : { type: "AlphabetKey", main: "x", alt: "", weight: 0.1 })
        : deepClone(getEditingKeySource(rowIndex, keyIndex, auxBarKeyIndex));
      keyDialogState.rowIndex = rowIndex;
      keyDialogState.keyIndex = keyIndex;
      keyDialogState.auxBarKeyIndex = auxBarKeyIndex;
      keyDialogState.auxBarMode = auxBarMode;
      keyDialogState.draft = deepClone(key);
      el("layout-key-dialog-title").textContent = isNew ? "新增按键" : "编辑按键";
      populateMainKeyFieldsFromDraft();
      syncKeyDialogActionButtons();
      el("layout-key-delete").disabled = isNew && auxBarKeyIndex < 0;
      setStatus("layout-key-dialog-status", "", "");
      if (Date.now() < state.layoutKeyDialogTouchOpenUntil) {
        state.layoutKeyDialogConsumeNextClick = true;
      }
      el("layout-key-dialog").showModal();
    } catch (e) {
      console.error("openKeyEditorDialog failed", e);
      alert(`打开按键编辑器失败：${e.message}`);
    }
  }

  function getEditingKeySource(rowIndex, keyIndex, auxBarKeyIndex = -1) {
    if (auxBarKeyIndex >= 0) {
      const keys = getAuxBarKeys();
      return keys[auxBarKeyIndex] || { type: "AlphabetKey", main: "x", alt: "" };
    }
    const rows = getRows();
    return rows[rowIndex][keyIndex];
  }

  const AUX_BAR_DIALOG_POSITIONS = [
    { value: "", label: "无" },
    { value: "left", label: "左侧" },
    { value: "right", label: "右侧" },
    { value: "top", label: "顶部" },
    { value: "bottom", label: "底部" },
    { value: "above_preedit", label: "预编辑上方" }
  ];

  function openAuxBarDialog() {
    try {
      const base = state.selectedBase;
      const submode = state.selectedSubmode;
      const config = getAuxBarConfig(base, submode);
      const positionSelect = el("layout-aux-bar-position");
      positionSelect.innerHTML = AUX_BAR_DIALOG_POSITIONS
        .map((o) => `<option value="${escapeAttr(o.value)}">${escapeHtml(o.label)}</option>`)
        .join("");
      positionSelect.value = AUX_BAR_DIALOG_POSITIONS.some((o) => o.value === (config?.position || ""))
        ? (config?.position || "") : "";
      const sizeRange = el("layout-aux-bar-size");
      const sizeValue = el("layout-aux-bar-size-value");
      const sizePct = Math.round(Number(config?.sizePercent) || 15);
      sizeRange.value = String(Math.min(95, Math.max(5, sizePct)));
      sizeValue.textContent = `${sizeRange.value}%`;
      el("layout-aux-bar-tab-count").value = String(normalizeAuxBarTabVisibleCount(config?.tabVisibleCount));
      el("layout-aux-bar-tab-count-value").textContent = el("layout-aux-bar-tab-count").value;
      el("layout-aux-bar-pin-last-key").checked = config?.pinLastKey === true;
      el("layout-aux-bar-target").textContent = entryKey(base, submode);
      renderAuxBarKeyChips();
      updateAuxBarDialogFieldVisibility();
      setStatus("layout-aux-bar-status", "", "");
      el("layout-aux-bar-dialog").showModal();
    } catch (e) {
      console.error("openAuxBarDialog failed", e);
      alert(`打开辅助选择栏设置失败：${e.message}`);
    }
  }

  function updateAuxBarDialogFieldVisibility() {
    const position = el("layout-aux-bar-position").value;
    const showSize = !!position && position !== "above_preedit";
    ["layout-aux-bar-size", "layout-aux-bar-size-value"].forEach((id) => {
      const node = el(id);
      if (node) node.disabled = !showSize;
    });
    const vertical = position === "left" || position === "right";
    for (const id of ["layout-aux-bar-tab-count", "layout-aux-bar-pin-last-key"]) el(id).disabled = !vertical;
    for (const id of ["layout-aux-bar-tab-count-label", "layout-aux-bar-pin-last-key-label"]) el(id).classList.toggle("dimmed", !vertical);
    const sizeLabel = el("layout-aux-bar-size-label");
    if (sizeLabel) sizeLabel.classList.toggle("dimmed", !showSize);
    const keysSection = el("layout-aux-bar-keys-section");
    if (keysSection) keysSection.hidden = !position || position === "above_preedit";
    const keysHint = el("layout-aux-bar-keys-hint");
    if (keysHint) keysHint.hidden = !!position && position !== "above_preedit";
  }

  function renderAuxBarKeyChips() {
    const wrap = el("layout-aux-bar-key-list");
    if (!wrap) return;
    const keys = getAuxBarKeys();
    wrap.innerHTML = "";
    keys.forEach((key, index) => {
      const chip = document.createElement("button");
      chip.type = "button";
      chip.className = `layout-chip aux-bar-chip ${keyVariantClass(key)}`;
      chip.style.cssText = keyVariantStyle(key);
      chip.innerHTML = `<span class="chip-main">${escapeHtml(editorKeyLabel(key))}</span>`;
      chip.title = `${keyTypeLabel(key.type)}。点击编辑，右键删除`;
      chip.addEventListener("click", () => {
        state.layoutKeyDialogTouchOpenUntil = Date.now() + 1000;
        openKeyEditorDialog(-1, -1, false, index);
      });
      chip.addEventListener("contextmenu", (ev) => {
        ev.preventDefault();
        if (!confirm(`删除辅助栏按键「${editorKeyLabel(key)}」？`)) return;
        deleteAuxBarKey(index);
        renderAuxBarKeyChips();
      });
      wrap.appendChild(chip);
    });
    const add = document.createElement("button");
    add.type = "button";
    add.className = "layout-chip aux-bar-chip aux-bar-chip-add";
    add.innerHTML = `<span class="chip-main">+</span>`;
    add.title = "新增辅助栏按键";
    add.addEventListener("click", () => {
      state.layoutKeyDialogTouchOpenUntil = Date.now() + 1000;
      keyDialogState.auxBarMode = true;
      openKeyEditorDialog(-1, -1, true, -1);
    });
    wrap.appendChild(add);
    const empty = el("layout-aux-bar-keys-empty");
    if (empty) empty.hidden = keys.length > 0;
  }

  function saveAuxBarDialog() {
    try {
      const base = state.selectedBase;
      const submode = state.selectedSubmode;
      const position = el("layout-aux-bar-position").value;
      if (!position) {
        setAuxBarConfig(base, submode, null);
      } else {
        const sizePercent = position === "above_preedit"
          ? 0
          : Math.min(95, Math.max(5, Number(el("layout-aux-bar-size").value) || 15));
        const vertical = position === "left" || position === "right";
        const tabVisibleCount = vertical ? normalizeAuxBarTabVisibleCount(el("layout-aux-bar-tab-count").value) : 6.5;
        const pinLastKey = vertical && el("layout-aux-bar-pin-last-key").checked;
        setAuxBarConfig(base, submode, { position, sizePercent, tabVisibleCount, pinLastKey });
      }
      el("layout-aux-bar-dialog").close();
      syncLayoutUiFromState();
    } catch (e) {
      setStatus("layout-aux-bar-status", `保存失败：${e.message}`, "err");
    }
  }

  function keyTypeCapabilities(type) {
    const hasActions = supportsKeyActions(type);
    const fixedSpaceHold = type === "SpaceKey" || type === "MiniSpaceKey";
    const hasSharedLetters = type === "AlphabetKey" || type === "MacroKey";
    const hasLegacySwipeLabel = ["CapsKey", "LayoutSwitchKey", "SymbolKey", "ReturnKey",
      "BackspaceKey", "SpaceKey", "StickyModifierKey"].includes(type);
    return {
      hasMainAlt: type === "AlphabetKey" || type === "PlaceholderKey",
      hasStaticMainAlt: type === "PlaceholderKey",
      hasTransparentBg: type === "PlaceholderKey",
      hasLabel: ["LayoutSwitchKey", "SymbolKey", "MacroKey", "SpaceKey", "StickyModifierKey"].includes(type),
      hasSubLabel: type === "LayoutSwitchKey",
      hasEditableSubLabel: false,
      hasDisplayText: hasSharedLetters,
      hasSharedLetters,
      hasSwipeLabel: hasLegacySwipeLabel,
      hasDirectionalSwipeLabels: hasSharedLetters || hasLegacySwipeLabel,
      hasMacroLabels: type === "MacroKey",
      hasTapAction: hasActions && type !== "LanguageKey",
      hasSwipeAction: hasActions,
      hasDirectionalSwipeActions: hasActions,
      hasSpaceSwipeAction: type === "SpaceKey",
      hasLongPressAction: hasActions && !fixedSpaceHold,
      hasPopupReference: hasActions && !fixedSpaceHold,
      fixedSpaceHold,
      hasNumpadSym: type === "NumPadKey",
      hasSwitchTarget: type === "LayoutSwitchKey"
    };
  }

  function alphabetMainForEditing(key) {
    const main = key.main || "";
    return key.literalMain === true || !/^[A-Z]$/.test(main) ? main : main.toLowerCase();
  }

  function readSharedLettersField() {
    return [...el("layout-key-shared-letters").value.replace(/[\s,，]/gu, "")];
  }

  function refreshSharedLettersHint() {
    const input = el("layout-key-shared-letters");
    const letters = normalizeSharedLetters(readSharedLettersField());
    const hint = el("layout-key-shared-hint");
    const invalid = letters === null;
    input.setAttribute("aria-invalid", String(invalid));
    hint.classList.toggle("err", invalid);
    if (invalid) hint.textContent = "请填写 2–4 个不同的英文字母，或留空。";
    else if (letters.length === 2) {
      hint.textContent = `左滑发送 ${letters[0]}，右滑发送 ${letters[1]}。默认长按可选共键字母。`;
    } else if (letters.length) hint.textContent = `默认长按可选 ${letters.join("、")}。`;
    else hint.textContent = "按顺序填写 2–4 个字母，点按发送单独设置。";
  }

  function populateMainKeyFieldsFromDraft() {
    const key = keyDialogState.draft || {};
    el("layout-key-group-origin").value = "";
    const type = key.type || "AlphabetKey";
    const typeSelect = el("layout-key-type");
    typeSelect.innerHTML = (keyTypes.includes(type) ? keyTypes : [...keyTypes, type]).map((t) =>
      `<option value="${escapeAttr(t)}">${escapeHtml(keyTypeLabel(t))}</option>`).join("");
    typeSelect.value = type;
    typeSelect.disabled = state.composeNestedContext?.draft?.type === "LanguageKey";
    el("layout-key-main").value = type === "AlphabetKey" ? alphabetMainForEditing(key) : key.main || "";
    el("layout-key-alt").value = key.alt || "";
    const shared = normalizeSharedLetters(key.sharedLetters);
    el("layout-key-shared-letters").value = shared?.join(" ") || "";
    el("layout-key-label").value = type === "MacroKey" && shared?.length
      ? customSharedMacroLabel(key, shared) : key.label || "";
    el("layout-key-sub-label").value = key.subLabel || "";
    el("layout-key-weight").value = key.weight == null ? "" : String(key.weight);
    el("layout-key-row-height").value = key.rowHeightPercent == null ? "" : String(key.rowHeightPercent);
    el("layout-key-icon-slot").value = typeof key.iconSlot === "string" ? key.iconSlot : "";
    populateKeyIconSlotOptions();
    const numpadSel = el("layout-key-numpad-sym");
    const symName = resolveNumpadSymName(key.sym ?? key.label) ??
      (key.sym != null && String(key.sym).trim() ? key.sym : "KP_0");
    // KeyboardEditorUiBuilder 会把非预置的当前 sym 追加到选择器，保存仍使用原值。
    const numpadOptionsForDialog = numpadSymOptions.some((o) => o.sym === symName)
      ? numpadSymOptions : [...numpadSymOptions, { sym: symName, label: `${key.label || symName}（原始键码：${symName}）` }];
    numpadSel.innerHTML = numpadOptionsForDialog
      .map((o) => `<option value="${escapeAttr(o.sym)}">${escapeHtml(o.label)}</option>`)
      .join("");
    numpadSel.value = String(symName);
    const targetSel = el("layout-key-switch-target");
    // 存量配置的 subLabel 可能是已不存在的旧目标名（如颜文字面板改名前的 Emoticon）。
    // 若该值不在预设选项里，必须把它作为一个选项补进去，否则 <select> 会回落成
    // 「默认」，用户一保存就把配置悄悄改掉了（等于静默丢数据）。
    // app 侧 createSwitchTargetSpinner 同样会追加当前值。
    const currentSubLabel = key.subLabel || "";
    const switchTargetsForDialog = switchTargetOptions.some((o) => o.value === currentSubLabel)
      ? switchTargetOptions
      : [...switchTargetOptions, { value: currentSubLabel, label: `${currentSubLabel}（未知目标，保留原值）` }];
    targetSel.innerHTML = switchTargetsForDialog
      .map((o) => `<option value="${escapeAttr(o.value)}">${escapeHtml(o.label)}</option>`)
      .join("");
    targetSel.value = switchTargetsForDialog.some((o) => o.value === currentSubLabel)
      ? currentSubLabel : "";
    populatePopupKeyOptions(key);
    const splitAfterBox = el("layout-key-split-after");
    if (splitAfterBox) splitAfterBox.checked = key.splitAfter === true;
    const transparentBox = el("layout-key-transparent");
    if (transparentBox) transparentBox.checked = type === "PlaceholderKey" && key.transparent !== false;
    updateKeyDialogFieldVisibility(type);
    syncComposeInlineUi();
    refreshKeyDialogSummaries();
  }

  function updateKeyDialogFieldVisibility(type) {
    const c = keyTypeCapabilities(type);
    const inComposeEdit = !!state.composeNestedContext;
    const inAuxBarEdit = keyDialogState.auxBarMode === true && keyDialogState.rowIndex === -1 && !inComposeEdit;
    const canEditCompose = !inComposeEdit && !inAuxBarEdit;
    const showDisplay = c.hasDisplayText;
    const showLabels = c.hasSwipeLabel || c.hasDirectionalSwipeLabels || c.hasMacroLabels;
    const showMacro = c.hasTapAction || c.hasSwipeAction || c.hasLongPressAction;
    document.querySelectorAll(".key-basic-main, .key-basic-alt").forEach((node) => { node.hidden = !c.hasMainAlt; });
    document.querySelectorAll(".key-basic-label").forEach((node) => { node.hidden = !c.hasLabel; });
    document.querySelectorAll(".key-basic-sublabel").forEach((node) => { node.hidden = !c.hasEditableSubLabel; });
    document.querySelectorAll(".key-basic-numpad-sym").forEach((node) => { node.hidden = !c.hasNumpadSym; });
    document.querySelectorAll(".key-basic-switch-target").forEach((node) => { node.hidden = !c.hasSwitchTarget; });
    document.querySelectorAll(".key-basic-weight").forEach((node) => { node.hidden = inComposeEdit || inAuxBarEdit; });
    document.querySelectorAll(".key-basic-row-height").forEach((node) => { node.hidden = inComposeEdit; });
    const mainInput = el("layout-key-main");
    const altInput = el("layout-key-alt");
    const labelInput = el("layout-key-label");
    const subLabelInput = el("layout-key-sub-label");
    const weightInput = el("layout-key-weight");
    const rowHeightInput = el("layout-key-row-height");
    el("layout-key-main-label").textContent = c.hasStaticMainAlt ? "主文本" : "点按发送";
    const sharedRow = el("layout-key-shared-row");
    sharedRow.hidden = !c.hasSharedLetters;
    el("layout-key-shared-letters").disabled = sharedRow.hidden;
    refreshSharedLettersHint();
    if (mainInput) mainInput.disabled = !c.hasMainAlt;
    if (altInput) altInput.disabled = !c.hasMainAlt;
    if (labelInput) labelInput.disabled = !c.hasLabel;
    if (subLabelInput) subLabelInput.disabled = !c.hasEditableSubLabel;
    if (weightInput) weightInput.disabled = inComposeEdit || inAuxBarEdit;
    if (rowHeightInput) rowHeightInput.disabled = inComposeEdit;
    const splitAfterRow = el("layout-key-split-after-row");
    if (splitAfterRow) splitAfterRow.hidden = inComposeEdit || inAuxBarEdit;
    const popupRow = el("layout-key-popup-row");
    if (popupRow) popupRow.hidden = !c.hasPopupReference;
    const transparentRow = el("layout-key-transparent-row");
    if (transparentRow) transparentRow.hidden = type !== "PlaceholderKey";
    const displayBtn = el("layout-key-open-display-text");
    const labelsBtn = el("layout-key-open-labels");
    const macroBtn = el("layout-key-open-macro");
    const colorsBtn = el("layout-key-open-colors");
    const composeBtn = el("layout-key-open-compose");
    if (displayBtn) displayBtn.hidden = !showDisplay;
    if (labelsBtn) labelsBtn.hidden = !showLabels;
    if (macroBtn) macroBtn.hidden = !showMacro;
    if (colorsBtn) colorsBtn.hidden = inComposeEdit && !isComposeIndependentColorEnabled();
    if (composeBtn) composeBtn.hidden = !canEditCompose;
    const displaySummary = el("layout-key-display-text-summary");
    const labelsSummary = el("layout-key-labels-summary");
    const macroSummary = el("layout-key-macro-summary");
    const composeSummary = el("layout-key-compose-summary");
    if (displaySummary) displaySummary.hidden = !showDisplay;
    if (labelsSummary) labelsSummary.hidden = !showLabels;
    if (macroSummary) macroSummary.hidden = !showMacro;
    if (composeSummary) composeSummary.hidden = inComposeEdit;
    // 宏事件子按钮（点击/划动/长按的编辑与清空）的禁用态必须随类型即时同步：
    // 此前只在 openMacroDialog 打开时刷新，类型切换后残留上一次的禁用状态
    syncMacroEventButtonsEnabled(type);
    refreshKeyDialogSummaries();
    syncKeyDialogActionButtons();
  }

  function syncMacroEventButtonsEnabled(type) {
    const c = keyTypeCapabilities(type || "AlphabetKey");
    const tapRow = el("layout-key-macro-tap-row");
    if (tapRow) tapRow.hidden = !c.hasTapAction;
    [
      ["layout-key-macro-edit-tap", c.hasTapAction],
      ["layout-key-macro-clear-tap", c.hasTapAction],
      ["layout-key-macro-edit-swipe-up", c.hasDirectionalSwipeActions],
      ["layout-key-macro-clear-swipe-up", c.hasDirectionalSwipeActions],
      ["layout-key-macro-edit-swipe-down", c.hasDirectionalSwipeActions],
      ["layout-key-macro-clear-swipe-down", c.hasDirectionalSwipeActions],
      ["layout-key-macro-edit-swipe", c.hasSwipeAction],
      ["layout-key-macro-clear-swipe", c.hasSwipeAction],
      ["layout-key-macro-edit-long-press", c.hasLongPressAction],
      ["layout-key-macro-clear-long-press", c.hasLongPressAction]
    ].forEach(([id, enabled]) => {
      const node = el(id);
      if (node) node.disabled = !enabled;
    });
  }

  function syncKeyDialogActionButtons() {
    const inComposeEdit = !!state.composeNestedContext;
    const inAuxBarEdit = keyDialogState.auxBarMode === true
      && (keyDialogState.auxBarKeyIndex ?? -1) >= -1
      && !inComposeEdit
      && keyDialogState.rowIndex === -1;
    const deleteBtn = el("layout-key-delete");
    const clearComposeBtn = el("layout-key-compose-clear");
    const composeOpenBtn = el("layout-key-open-compose");
    if (deleteBtn) {
      deleteBtn.hidden = inComposeEdit;
      deleteBtn.textContent = inAuxBarEdit ? "删除辅助栏按键" : "删除按键";
    }
    if (clearComposeBtn) clearComposeBtn.hidden = !inComposeEdit;
    if (composeOpenBtn) composeOpenBtn.hidden = inAuxBarEdit || inComposeEdit;
  }

  function refreshKeyDialogSummaries() {
    const key = keyDialogState.draft || {};
    const type = key.type || "AlphabetKey";
    refreshMacroSwipeGroups();
    const c = keyTypeCapabilities(type);
    const displaySummary = !c.hasDisplayText ? "显示文本：当前类型不适用" :
      (key.displayText == null ? "显示文本：未设置" :
        (typeof key.displayText === "string" ? `显示文本：${key.displayText || "(空)"}` : `显示文本：${Object.keys(key.displayText || {}).length} 条映射`));
    setStatus("layout-key-display-text-summary", displaySummary, "");
    const labelParts = [];
    if (c.hasDirectionalSwipeLabels) {
      labelParts.push(`swipeUpLabel${key.swipeUpLabel ? "✓" : "×"}`);
      labelParts.push(`swipeDownLabel${key.swipeDownLabel ? "✓" : "×"}`);
      if (type === "MacroKey") {
        if (key.altLabel) labelParts.push(`altLabel(旧)${"✓"}`);
      } else if (key.swipeLabel) {
        labelParts.push(`swipeLabel(旧)${"✓"}`);
      }
    } else {
      if (c.hasSwipeLabel) labelParts.push(`swipeLabel${key.swipeLabel ? "✓" : "×"}`);
    }
    if (c.hasMacroLabels) {
      labelParts.push(`altLabel${key.altLabel ? "✓" : "×"}`);
      labelParts.push(`longPressLabel${key.longPressLabel ? "✓" : "×"}`);
    }
    setStatus("layout-key-labels-summary", `标签：${labelParts.length ? labelParts.join(" / ") : "当前类型不适用"}`, "");
    const macroParts = [];
    if (c.hasTapAction) macroParts.push(`tap${key.tap ? "✓" : "×"}`);
    if (c.hasDirectionalSwipeActions) {
      macroParts.push(`swipeUp${key.swipeUp ? "✓" : "×"}`);
      macroParts.push(`swipeDown${key.swipeDown ? "✓" : "×"}`);
      if (key.swipe) macroParts.push(`swipe(旧)${"✓"}`);
    } else if (c.hasSwipeAction) {
      macroParts.push(`swipe${key.swipe ? "✓" : "×"}`);
    }
    if (c.hasLongPressAction) macroParts.push(`longPress${key.longPress ? "✓" : "×"}`);
    const popupHint = el("layout-key-popup-hint");
    if (popupHint) popupHint.textContent = popupKeyReference(key.longPress)
      ? `长按打开：${popupKeyReference(key.longPress)}。引用随布局保存，候选在“弹出字符”页编辑。`
      : "选用弹出配置中的映射；手机根据当前方案与 Shift 状态解析。";
    setStatus("layout-key-macro-summary", `事件：${macroParts.length ? macroParts.join(" / ") : "当前类型不适用"}`, "");
    const colorFields = availableColorFieldsForType(type);
    const colorSet = colorFields.filter((f) => key[f.customKey] != null || key[f.monetKey] != null).length;
    setStatus("layout-key-color-summary", `颜色覆盖：${colorSet}/${colorFields.length}`, "");
    setStatus("layout-key-compose-summary", `合成中覆盖：${key.composeOverride ? "已设置" : "未设置"}${key.composeOverride?.independentColor ? "，独立按键颜色" : ""}`, "");
    refreshKeyIconSlotHint();
  }

  function updateDraftFromMainFields() {
    if (!keyDialogState.draft) keyDialogState.draft = {};
    applyMainFieldsToDraft(keyDialogState.draft);
    if (keyDialogState.auxBarMode === true && keyDialogState.rowIndex === -1 && !state.composeNestedContext) {
      // 辅助栏不使用行内宽度权重；纵向辅助栏仍使用按键高度比例。
      delete keyDialogState.draft.weight;
    }
    refreshKeyDialogSummaries();
  }

  function applyMainFieldsToDraft(key) {
    const type = el("layout-key-type").value.trim();
    const keepUnknown = !keyTypes.includes(type) && type !== "StickyModifierKey";
    const previousNumpadSym = key.type === "NumPadKey" ? key.sym : null;
    const previousNumpadLabel = key.type === "NumPadKey" ? key.label : null;
    // 切换到空白占位键时清空普通键的文字，缺省就是透明的纯占位。
    // 已有占位键再次打开时保留其装饰文字、颜色和透明设置。
    if (type === "PlaceholderKey" && key.type !== type) {
      el("layout-key-main").value = "";
      el("layout-key-alt").value = "";
      el("layout-key-transparent").checked = true;
    }
    const c = keyTypeCapabilities(type || "AlphabetKey");
    const main = el("layout-key-main").value;
    const alt = el("layout-key-alt").value;
    const typeChanged = !!type && key.type !== type;
    if (c.hasSharedLetters) {
      const entered = readSharedLettersField();
      const normalized = normalizeSharedLetters(entered);
      if (entered.length || Object.hasOwn(key, "sharedLetters")) key.sharedLetters = normalized ?? entered;
    } else if (typeChanged) {
      delete key.sharedLetters;
    }
    if (type === "AlphabetKey") {
      if (main.trim() !== main.trim().toLowerCase()) key.literalMain = true;
    } else if (typeChanged) {
      delete key.literalMain;
    }
    if (typeChanged && !supportsKeyActions(type)) {
      for (const field of ["tap", "swipe", "swipeUp", "swipeDown", "longPress", "swipeLabel",
        "swipeUpLabel", "swipeDownLabel", "altLabel", "longPressLabel"]) delete key[field];
    }
    const label = el("layout-key-label").value;
    const subLabel = el("layout-key-sub-label").value;
    const weightRaw = el("layout-key-weight").value.trim();
    const rowHeightRaw = el("layout-key-row-height").value.trim();
    const inComposeEdit = !!state.composeNestedContext;
    if (type) key.type = type;
    normalizeLanguageKeyActions(key);
    if (c.hasMainAlt) {
      if (main.trim()) key.main = main; else delete key.main;
      if (alt.trim()) key.alt = alt; else delete key.alt;
    } else if (!keepUnknown) {
      delete key.main;
      delete key.alt;
    }
    if (c.hasLabel) {
      if (type === "LayoutSwitchKey") key.label = label.trim() ? label : "?123";
      else if (type === "SymbolKey") key.label = label.trim() ? label : ".";
      else if (label.trim()) key.label = label;
      else delete key.label;
    } else if (!keepUnknown) {
      delete key.label;
    }
    if (c.hasEditableSubLabel) {
      if (subLabel.trim()) key.subLabel = subLabel;
      else delete key.subLabel;
    }
    if (c.hasNumpadSym) {
      const numpadSel = el("layout-key-numpad-sym");
      const opt = numpadSymOptions.find((o) => o.sym === numpadSel.value);
      const unchanged = String(resolveNumpadSymName(previousNumpadSym) ?? previousNumpadSym) === numpadSel.value;
      key.sym = unchanged ? (resolveNumpadSymName(previousNumpadSym) ?? previousNumpadSym)
        : opt?.sym ?? numpadSel.value;
      key.label = unchanged && typeof previousNumpadLabel === "string" ? previousNumpadLabel : opt?.label ?? "0";
    }
    if (c.hasSwitchTarget) {
      const targetSel = el("layout-key-switch-target");
      const value = String(targetSel.value || "").trim();
      if (value) key.subLabel = value;
      else delete key.subLabel;
    }
    // 分体断点标记：仅勾选时保留（normalize 阶段会剔除 false/缺失）
    const splitAfterBox = el("layout-key-split-after");
    if (splitAfterBox && splitAfterBox.checked) key.splitAfter = true;
    else delete key.splitAfter;
    // 占位键透明底：勾选（默认）= 不写字段（app 缺省即透明）；取消勾选 = "transparent": false
    const transparentBox = el("layout-key-transparent");
    if (transparentBox && type === "PlaceholderKey") {
      if (transparentBox.checked) delete key.transparent;
      else key.transparent = false;
    }
    if (inComposeEdit) {
      delete key.weight;
      delete key.rowHeightPercent;
    } else if (weightRaw) {
      const w = Number(weightRaw);
      if (!Number.isFinite(w) || w < 0 || w > 1) throw new Error("weight 必须在 0..1");
      key.weight = w;
    } else {
      delete key.weight;
    }
    if (!inComposeEdit) {
      if (rowHeightRaw) key.rowHeightPercent = rowHeightRaw;
      else delete key.rowHeightPercent;
    }
    const iconSlotInput = el("layout-key-icon-slot");
    const iconSlot = iconSlotInput ? iconSlotInput.value.trim() : "";
    if (iconSlot) key.iconSlot = iconSlot;
    else delete key.iconSlot;
  }

  function popupKeyReference(action) {
    return action && typeof action === "object" && !Array.isArray(action) &&
      Object.keys(action).length === 1 && typeof action.popupKey === "string" && action.popupKey.trim() ? action.popupKey : "";
  }
  function populatePopupKeyOptions(key) {
    const select = el("layout-key-popup-key"); if (!select) return;
    const current = popupKeyReference(key.longPress);
    let names = [];
    try { names = window.F5aPopupProfiles.keyNames(normalizePopupEntries(state.popupEntries)); } catch (_) {}
    if (current && !names.includes(current)) names.push(current);
    select.innerHTML = `<option value="">默认长按行为</option>` +
      (!current && key.longPress ? `<option value="__keep_macro__">保留现有长按动作</option>` : "") +
      names.map(name => `<option value="${escapeAttr(name)}">${escapeHtml(name)}</option>`).join("");
    select.value = current || (key.longPress ? "__keep_macro__" : "");
  }
  function setPopupKeyFromControl() {
    const key = keyDialogState.draft; if (!key) return;
    const value = el("layout-key-popup-key").value;
    if (value === "__keep_macro__") return;
    if (value) key.longPress = { popupKey: value };
    else delete key.longPress;
    delete key.longPressLabel;
    refreshKeyDialogSummaries();
  }

  function populateKeyIconSlotOptions() {
    const root = el("layout-key-icon-slot-options");
    if (!root || root.dataset.ready === "1") return;
    root.innerHTML = iconThemeSlotsAll
      .map((slot) => `<option value="${escapeAttr(slot)}">${escapeHtml(iconThemeSlotToDisplayName(slot))}</option>`)
      .join("");
    root.dataset.ready = "1";
  }

  function refreshKeyIconSlotHint() {
    const hint = el("layout-key-icon-slot-hint");
    if (!hint) return;
    const key = keyDialogState.draft || {};
    const explicit = explicitIconSlotOf(key);
    const auto = automaticIconSlotOf(key);
    const effective = explicit || auto;
    const known = explicit ? iconThemeSlotsAll.includes(explicit) : true;
    const configured = effective ? !!iconThemeValueForSlot(effective) : false;
    let text;
    if (explicit && !known) text = `未知槽位 "${explicit}"：App 会按显式值查表，通常不显示图标`;
    else if (explicit) text = `显式槽位：${explicit}`;
    else if (auto) text = `留空自动：${auto}`;
    else text = "该类型没有自动槽位；留空则不显示图标";
    if (effective && known) text += configured ? " · 当前图标主题已配置" : " · 当前图标主题未配置";
    hint.textContent = text;
    hint.className = `status${explicit && !known ? " err" : ""}`;
    const preview = el("layout-key-icon-slot-preview");
    if (preview) {
      const html = keyIconPreviewHtml(key);
      preview.innerHTML = html || `<span class="icon-slot-hint-empty">无图标，显示文字</span>`;
    }
  }

  function normalizeLanguageKeyActions(key) {
    if (key.type !== "LanguageKey") return;
    delete key.tap;
    const override = key.composeOverride;
    if (!override || typeof override !== "object") return;
    if (override.type && override.type !== key.type) delete key.composeOverride;
    else delete override.tap;
  }

  function normalizeDraftForSaveByAppRules(key) {
    const type = String(key?.type || "").trim();
    if (!type) throw new Error("type 不能为空");
    normalizeLanguageKeyActions(key);
    if (keyTypeCapabilities(type).hasSharedLetters && Object.hasOwn(key, "sharedLetters")) {
      const letters = normalizeSharedLetters(key.sharedLetters);
      if (!letters) throw new Error("共键字母必须是 2–4 个不同的英文字母，或留空");
      key.sharedLetters = letters;
    }
    if (type === "AlphabetKey") {
      const main = String(key.main || "").trim();
      const alt = String(key.alt || "").trim();
      if (!main) throw new Error("点按发送不能为空");
      if (main.length !== 1) throw new Error("点按发送必须是单个字符");
      if (alt.length > 1) throw new Error("副字符最多为一个字符");
      key.main = main;
      if (main !== main.toLowerCase()) key.literalMain = true;
      if (alt) key.alt = alt; else delete key.alt;
    }
    if (type === "MacroKey") {
      const shared = key.sharedLetters?.length > 0;
      const tapSteps = readMacroStepsFromAction(key.tap);
      if (shared && !tapSteps.length) throw new Error("共键按键需要设置点按发送");
      if (!shared && !String(key.label || "").trim()) throw new Error("标签不能为空");
      if (!tapSteps.length && !key.tap) key.tap = { macro: [{ type: "text", text: "" }] };
    }
  }

  function saveLayoutKeyDialog() {
    try {
      if (state.composeNestedContext) {
        updateDraftFromMainFields();
        syncComposeMetaToParentDraft();
        const key = deepClone(keyDialogState.draft || {});
        normalizeRowHeightKey(key);
        normalizeDraftForSaveByAppRules(key);
        keyDialogState.draft = key;
        finishComposeNestedEdit(true);
        return;
      }
      const rowIndex = keyDialogState.rowIndex;
      const keyIndex = keyDialogState.keyIndex;
      const auxBarKeyIndex = keyDialogState.auxBarKeyIndex ?? -1;
      if (auxBarKeyIndex >= 0 || keyDialogState.auxBarMode) {
        updateDraftFromMainFields();
        const key = deepClone(keyDialogState.draft || {});
        normalizeRowHeightKey(key);
        normalizeDraftForSaveByAppRules(key);
        const keys = getAuxBarKeys();
        if (auxBarKeyIndex >= 0 && auxBarKeyIndex < keys.length) keys[auxBarKeyIndex] = key;
        else keys.push(key);
        setAuxBarKeys(state.selectedBase, state.selectedSubmode, keys);
        el("layout-key-dialog").close();
        syncLayoutUiFromState();
        renderAuxBarKeyChips();
        return;
      }
      const rows = getRows();
      if (!rows[rowIndex]) throw new Error("目标行不存在");
      updateDraftFromMainFields();
      const key = deepClone(keyDialogState.draft || {});
      normalizeRowHeightKey(key);
      normalizeDraftForSaveByAppRules(key);
      if (keyIndex >= 0 && keyIndex < rows[rowIndex].length) rows[rowIndex][keyIndex] = key;
      else rows[rowIndex].push(key);
      el("layout-key-dialog").close();
      syncLayoutUiFromState();
    } catch (e) {
      setStatus("layout-key-dialog-status", `保存失败：${e.message}`, "err");
    }
  }

  function openDisplayTextDialog() {
    updateDraftFromMainFields();
    const key = keyDialogState.draft || {};
    const mode = key.displayText && typeof key.displayText === "object" && !Array.isArray(key.displayText) ? "mapping" : "simple";
    el("layout-key-display-mode").value = mode;
    el("layout-key-display-simple").value = typeof key.displayText === "string" ? key.displayText : "";
    const rows = el("layout-key-display-map-rows");
    rows.innerHTML = "";
    if (mode === "mapping") {
      const entries = Object.entries(key.displayText || {});
      if (entries.length) entries.forEach(([k, v]) => appendDisplayMapRow(k, String(v)));
      else appendDisplayMapRow("", "");
    }
    updateDisplayTextDialogVisibility();
    el("layout-key-display-dialog").showModal();
  }

  function appendDisplayMapRow(mode = "", value = "") {
    const row = document.createElement("div");
    row.className = "display-map-row";
    row.innerHTML = `
      <input type="text" class="display-map-key" placeholder="方案 ID / 名称；空为回退" aria-label="方案 ID 或名称，留空为回退" value="${escapeAttr(mode)}">
      <input type="text" class="display-map-value" placeholder="显示值" value="${escapeAttr(value)}">
      <button type="button" class="display-map-delete">删</button>
    `;
    row.querySelector(".display-map-delete").addEventListener("click", () => row.remove());
    el("layout-key-display-map-rows").appendChild(row);
  }

  function updateDisplayTextDialogVisibility() {
    const mapping = el("layout-key-display-mode").value === "mapping";
    el("layout-key-display-simple-wrap").hidden = mapping;
    el("layout-key-display-map-wrap").hidden = !mapping;
  }

  function saveDisplayTextDialog() {
    const key = keyDialogState.draft || {};
    const mapping = el("layout-key-display-mode").value === "mapping";
    if (!mapping) {
      const text = el("layout-key-display-simple").value;
      if (text.length) key.displayText = text;
      else delete key.displayText;
    } else {
      const rows = Array.from(el("layout-key-display-map-rows").querySelectorAll(".display-map-row"));
      const map = {};
      rows.forEach((row) => {
        const mode = row.querySelector(".display-map-key").value.trim();
        const value = row.querySelector(".display-map-value").value;
        // 空键是 LayoutJsonUtils.resolveDisplayTextMap 的合法最后一级回退；
        // 显示文字按原文保存，保留用空白/留白表达的键面。
        if (mode || value.length) map[mode] = value;
      });
      if (Object.keys(map).length) key.displayText = map;
      else delete key.displayText;
    }
    keyDialogState.draft = key;
    refreshKeyDialogSummaries();
    el("layout-key-display-dialog").close();
  }

  function openLabelsDialog() {
    updateDraftFromMainFields();
    const key = keyDialogState.draft || {};
    const c = keyTypeCapabilities(key.type || "AlphabetKey");
    el("layout-key-labels-swipe").value = key.swipeLabel || "";
    el("layout-key-labels-alt").value = key.altLabel || "";
    el("layout-key-labels-long-press").value = key.longPressLabel || "";
    el("layout-key-labels-swipe-up").value = key.swipeUpLabel || "";
    el("layout-key-labels-swipe-down").value = key.swipeDownLabel || "";
    const swipeRow = el("layout-key-labels-swipe")?.closest(".form-row");
    const altRow = el("layout-key-labels-alt")?.closest(".form-row");
    const longPressRow = el("layout-key-labels-long-press")?.closest(".form-row");
    const swipeUpRow = el("layout-key-labels-swipe-up")?.closest(".form-row");
    const swipeDownRow = el("layout-key-labels-swipe-down")?.closest(".form-row");
    if (swipeRow) swipeRow.hidden = !c.hasSwipeLabel || (key.type !== "SpaceKey" && !key.swipeLabel);
    // SpaceKey 互斥提示（app f84084c3）：开关默认开启=光标手势接管，划动动作不生效
    if (swipeRow && !swipeRow.hidden && key.type === "SpaceKey") {
      swipeRow.title = "仅在「划动空格键以移动光标」关闭时生效（该开关默认开启）";
    }
    if (swipeUpRow) swipeUpRow.hidden = !c.hasDirectionalSwipeLabels || key.type === "MacroKey";
    if (swipeDownRow) swipeDownRow.hidden = !c.hasDirectionalSwipeLabels || key.type === "MacroKey";
    if (altRow) altRow.hidden = !c.hasMacroLabels;
    if (longPressRow) longPressRow.hidden = !c.hasMacroLabels;
    el("layout-key-labels-dialog").showModal();
  }

  function saveLabelsDialog() {
    const key = keyDialogState.draft || {};
    const type = key.type || "AlphabetKey";
    const c = keyTypeCapabilities(type);
    if (c.hasSwipeLabel) {
      const swipe = el("layout-key-labels-swipe").value.trim();
      if (swipe) key.swipeLabel = swipe; else delete key.swipeLabel;
    } else {
      delete key.swipeLabel;
    }
    if (c.hasMacroLabels) {
      const alt = el("layout-key-labels-alt").value.trim();
      const longPress = el("layout-key-labels-long-press").value.trim();
      if (alt) key.altLabel = alt; else delete key.altLabel;
      if (longPress) key.longPressLabel = longPress; else delete key.longPressLabel;
    } else {
      delete key.altLabel;
      delete key.longPressLabel;
    }
    // 方向性划动标签（app d156052b/4f0d6fb8/4eae6539）：MacroKey 走 alt 槽位同排的上/下输入，
    // 普通键走 swipe 槽位同排的上/下输入；普通键的旧 swipeLabel 保留兼容。
    if (c.hasDirectionalSwipeLabels && type !== "MacroKey") {
      const up = el("layout-key-labels-swipe-up").value.trim();
      const down = el("layout-key-labels-swipe-down").value.trim();
      if (up) key.swipeUpLabel = up; else delete key.swipeUpLabel;
      if (down) key.swipeDownLabel = down; else delete key.swipeDownLabel;
      // 新旧标签不并存（与 app putDirectionalSwipeFields 一致）：
      // 一旦配了任一方向标签，就清掉旧标签，避免运行时歧义。
      if (up || down) delete key.swipeLabel;
    }
    keyDialogState.draft = key;
    refreshKeyDialogSummaries();
    el("layout-key-labels-dialog").close();
  }

  function openMacroDialog() {
    updateDraftFromMainFields();
    const key = keyDialogState.draft || {};
    syncMacroEventButtonsEnabled(key.type || "AlphabetKey");
    setStatus("layout-key-macro-tap-summary", formatMacroStepsSummary(readMacroStepsFromAction(key.tap)), "");
    setStatus("layout-key-macro-swipe-summary", formatMacroStepsSummary(readMacroStepsFromAction(key.swipe)), "");
    setStatus("layout-key-macro-swipe-up-summary", formatMacroStepsSummary(readMacroStepsFromAction(key.swipeUp)), "");
    setStatus("layout-key-macro-swipe-down-summary", formatMacroStepsSummary(readMacroStepsFromAction(key.swipeDown)), "");
    setStatus("layout-key-macro-long-press-summary", popupKeyReference(key.longPress) ? `弹出菜单：${popupKeyReference(key.longPress)}（在主表单选择）` : formatMacroStepsSummary(readMacroStepsFromAction(key.longPress)), "");
    // 尚未迁移的旧单槽仍可编辑。新动作直接选择上滑或下滑。
    const c = keyTypeCapabilities(key.type || "AlphabetKey");
    const legacyRow = el("layout-key-macro-swipe-row");
    if (legacyRow) {
      legacyRow.hidden = !c.hasSwipeAction || !key.swipe || key.swipeUp != null || key.swipeDown != null;
      // SpaceKey 互斥提示（app f84084c3）：开关开（默认）时光标手势接管，划动动作不生效
      const legacySummary = el("layout-key-macro-swipe-summary");
      if (legacySummary && c.hasSpaceSwipeAction) {
        const cur = legacySummary.textContent || "";
        const note = "（空格键划动动作仅在「划动空格键以移动光标」关闭时生效，默认开启=光标手势接管）";
        if (key.swipe && !cur.includes("仅在")) legacySummary.textContent = `${cur}${note}`;
      }
    }
    const upRow = el("layout-key-macro-swipe-up-row");
    if (upRow) upRow.hidden = !c.hasDirectionalSwipeActions || key.type === "MacroKey";
    const downRow = el("layout-key-macro-swipe-down-row");
    if (downRow) downRow.hidden = !c.hasDirectionalSwipeActions || key.type === "MacroKey";
    el("layout-key-macro-long-press-row").hidden = !c.hasLongPressAction;
    el("layout-key-macro-dialog").showModal();
  }

  function saveMacroDialog() {
    const key = keyDialogState.draft || {};
    const c = keyTypeCapabilities(key.type || "AlphabetKey");
    if (!c.hasTapAction) delete key.tap;
    if (!c.hasSwipeAction) {
      delete key.swipe;
      delete key.swipeUp;
      delete key.swipeDown;
    } else if (!c.hasDirectionalSwipeActions) {
      delete key.swipeUp;
      delete key.swipeDown;
    } else {
      // 新旧宏不并存（与 app putDirectionalSwipeFields 一致）：
      // 一旦配了任一方向宏，就清掉旧 swipe，避免运行时从另一方向漏出来。
      if (key.swipeUp != null || key.swipeDown != null) delete key.swipe;
    }
    if (!c.fixedSpaceHold && !c.hasLongPressAction && !(c.hasPopupReference && popupKeyReference(key.longPress))) delete key.longPress;
    keyDialogState.draft = key;
    refreshKeyDialogSummaries();
    el("layout-key-macro-dialog").close();
  }

  function readMacroStepsFromAction(action) {
    if (!action || typeof action !== "object" || Array.isArray(action) || popupKeyReference(action)) return [];
    const steps = Array.isArray(action.macro) ? action.macro : Array.isArray(action.actions) ? action.actions : action.type ? [action] : [];
    return steps.map(parseMacroStep).filter(Boolean);
  }

  function parseMacroStep(step) {
    if (!step || typeof step !== "object" || Array.isArray(step)) return null;
    const type = typeof step.type === "string" ? step.type : "tap";
    const source = deepClone(step);
    if (type === "layer") return { type, keys: [{ keyType: "fcitx", code: normalizeLayerMode(step.mode) }], text: String(step.target || ""), source };
    if (type === "text") return { type, keys: [], text: String(step.text || ""), source };
    if (type === "edit") return { type, keys: [{ keyType: "fcitx", code: String(step.action || "copy") }], text: "", source };
    if (type === "app") {
      let resolved;
      try { resolved = window.F5aPopupProfiles.appCommand(step); } catch (_) { resolved = { type: "app", code: String(step.id || step.command || "") }; }
      return { type: resolved.type, keys: [{ keyType: "fcitx", code: resolved.code }], text: "", source };
    }
    if (type === "shortcut") {
      const keys = [];
      const modifiers = Array.isArray(step.modifiers) ? step.modifiers : step.modifier ? [step.modifier] : [];
      modifiers.forEach(k => { const parsed = parseMacroKey(k); if (parsed) keys.push({ ...parsed, role: "modifier" }); });
      const key = parseMacroKey(step.key); if (key) keys.push({ ...key, role: "target" });
      return { type, keys, text: "", source };
    }
    const keys = Array.isArray(step.keys) ? step.keys.map(parseMacroKey).filter(Boolean) : [];
    return { type, keys, text: String(step.text || ""), source };
  }

  function parseMacroKey(v) {
    if (!v || typeof v !== "object" || Array.isArray(v)) return null;
    if (v.fcitx != null) return { keyType: "fcitx", code: String(v.fcitx) };
    if (v.android != null) {
      const code = String(v.android);
      return { keyType: /^-?\d+$/.test(code) ? "android" : "fcitx", code };
    }
    return null;
  }

  function normalizeLayerMode(raw) {
    // 与 app 的 LayoutJsonUtils.parseLayerSwitchMode 一致：未知值回落 to
    const mode = String(raw || "").toLowerCase();
    if (mode === "osl") return "osl";
    if (mode === "back") return "back";
    return "to";
  }

  function sanitizeMacroKeys(rawKeys) {
    const seen = new Set();
    const out = [];
    (Array.isArray(rawKeys) ? rawKeys : []).forEach((key) => {
      const code = String(key?.code || "").trim();
      if (!code) return;
      const keyType = key.keyType === "android" ? "android" : "fcitx";
      const id = `${keyType}:${code}`;
      if (seen.has(id)) return;
      seen.add(id);
      out.push({ keyType, code, ...(key.role ? { role: key.role } : {}) });
    });
    return out;
  }

  function macroIsModifier(key) {
    if (key.role) return key.role === "modifier";
    return key.keyType !== "android" && macroModifierKeys.has(key.code);
  }

  function serializeMacroKey(key) {
    return key.keyType === "android" ? { android: Number(key.code) } : { fcitx: key.code };
  }

  function firstMacroCode(preferNonModifier = false, used = []) {
    const usedSet = new Set((used || []).map((k) => k.code));
    for (const code of macroFcitxKeys) {
      if (usedSet.has(code)) continue;
      if (preferNonModifier && macroModifierKeys.has(code)) continue;
      return code;
    }
    return preferNonModifier ? "A" : (macroFcitxKeys[0] || "A");
  }

  function normalizeStepForType(step, nextType) {
    step.type = nextType;
    const keys = sanitizeMacroKeys(step.keys);
    if (nextType === "edit") {
      const prev = String(keys[0]?.code || "");
      const next = macroEditActions.includes(prev) ? prev : (macroEditActions[0] || "copy");
      step.keys = [{ keyType: "fcitx", code: next }];
      step.text = "";
      return;
    }
    if (nextType === "app") {
      const prev = String(keys[0]?.code || "");
      const next = prev || (macroAppActions[0] || "theme");
      step.keys = [{ keyType: "fcitx", code: next }];
      step.text = "";
      return;
    }
    if (nextType === "layer") {
      const prevMode = String(step.keys?.[0]?.code || "");
      step.keys = [{ keyType: "fcitx", code: normalizeLayerMode(prevMode) }];
      step.text = String(step.text || "");
      return;
    }
    if (nextType === "text") {
      step.keys = [];
      step.text = String(step.text || "");
      return;
    }
    if (nextType === "shortcut") {
      const modifiers = keys.filter(macroIsModifier);
      const nonModifiers = keys.filter((k) => !macroIsModifier(k));
      const safeModifiers = modifiers.length ? modifiers : [{ keyType: "fcitx", code: "Ctrl_L" }];
      const target = nonModifiers[0] || { keyType: "fcitx", code: firstMacroCode(true, safeModifiers) };
      step.keys = [...safeModifiers, target];
      step.text = "";
      return;
    }
    if (nextType === "tap" || nextType === "down" || nextType === "up") {
      step.keys = keys.length ? keys : [{ keyType: "fcitx", code: firstMacroCode(false) }];
      step.text = "";
      return;
    }
    step.keys = keys;
    step.text = String(step.text || "");
  }

  function formatMacroStepsSummary(steps) {
    if (!steps.length) return "未设置";
    const preview = steps.slice(0, 3).map((s) => {
      if (s.type === "text") return `text("${(s.text || "").slice(0, 8)}")`;
      if (s.type === "layer") return `layer(${normalizeLayerMode(s.keys?.[0]?.code)}:${s.text || "?"})`;
      if (s.type === "edit") return `${s.type}:${macroEditActionLabels[s.keys?.[0]?.code] || s.keys?.[0]?.code || "?"}`;
      if (s.type === "app") return `${s.type}:${macroAppActionLabels[s.keys?.[0]?.code] || s.keys?.[0]?.code || "?"}`;
      return `${s.type}[${(s.keys || []).map((k) => k.code).join("+")}]`;
    }).join(" -> ");
    return steps.length > 3 ? `${preview} ... (${steps.length} steps)` : preview;
  }

  function macroDirectionFields(key) {
    const value = el("layout-key-group-origin").value;
    const oldUp = swipeOrigin(key, value === "up" ? true : value === "down" ? false : null);
    if (oldUp === null && ambiguousSwipe(key, key.type)) return null;
    const result = { ...key };
    for (const [up, down, legacy, configured] of swipePairs("MacroKey")) {
      if (!Object.hasOwn(key, up) && !Object.hasOwn(key, down) && configured(key[legacy])) {
        result[oldUp ? up : down] = key[legacy];
        delete result[legacy];
      }
    }
    return result;
  }

  function refreshMacroSwipeGroups() {
    const key = keyDialogState.draft;
    const groups = el("layout-key-macro-directions");
    groups.hidden = key?.type !== "MacroKey";
    if (groups.hidden) return;
    el("layout-key-group-origin-row").hidden = !ambiguousSwipe(key, key.type);
    const resolved = macroDirectionFields(key);
    for (const [side, event] of [["up", "swipeUp"], ["down", "swipeDown"]]) {
      const field = el(`layout-key-group-${side}-label`);
      const text = resolved?.[event + "Label"] ?? "";
      if (field.value !== text) field.value = text;
      field.disabled = !resolved;
      el(`layout-key-group-${side}-edit`).disabled = !resolved;
      el(`layout-key-group-${side}-summary`).textContent = resolved
        ? formatMacroStepsSummary(readMacroStepsFromAction(resolved[event])) : "待确认旧方向";
    }
  }

  function editGroupedSwipeLabel(side, value) {
    if (keyDialogState.draft?.type !== "MacroKey") return;
    const key = macroDirectionFields(keyDialogState.draft);
    if (!key) return;
    const field = side === "up" ? "swipeUpLabel" : "swipeDownLabel";
    if (value) key[field] = value;
    else { delete key[field]; if (!("swipeUpLabel" in key || "swipeDownLabel" in key)) delete key.altLabel; }
    keyDialogState.draft = key;
    refreshKeyDialogSummaries();
  }

  function openMacroEventEditor(eventName, fromGroup = false) {
    resetMacroStepDragState();
    const original = keyDialogState.draft || {};
    const key = fromGroup ? macroDirectionFields(original) : original;
    if (!key || (fromGroup && key.type !== "MacroKey")) return;
    // 新方向动作和存量的单槽动作使用各自的字段。
    const actionKey = eventName === "tap" ? "tap"
      : eventName === "swipeUp" ? "swipeUp"
      : eventName === "swipeDown" ? "swipeDown"
      : eventName === "swipe" ? "swipe" : "longPress";
    state.macroEventEditor = {
      eventName, fromGroup,
      steps: readMacroStepsFromAction(key[actionKey])
    };
    renderMacroEventEditor();
    const eventNameMap = { tap: "点击事件", swipeUp: "上划事件", swipeDown: "下划事件", swipe: "划动事件", longPress: "长按事件" };
    el("layout-key-macro-event-title").textContent = `编辑 ${eventNameMap[eventName] || eventName}`;
    el("layout-key-macro-event-dialog").showModal();
  }

  function renderMacroEventEditor() {
    const root = el("layout-key-macro-event-steps");
    root.innerHTML = "";
    state.macroEventEditor.steps.forEach((step, index) => {
      const row = document.createElement("div");
      row.className = "macro-step-row";
      row.dataset.stepIndex = String(index);
      row.title = "长按空白区域可拖拽调整顺序";
      if (state.macroStepDragActive && state.macroStepDrag === index) {
        row.classList.add("dragging");
      }
      row.innerHTML = `
        <div class="macro-step-body"></div>
      `;
      bindMacroStepDrag(row, index);
      const body = row.querySelector(".macro-step-body");
      const typeSel = document.createElement("select");
      typeSel.className = "macro-step-type macro-chip-select";
      typeSel.innerHTML = macroStepTypes.map((t) => `<option value="${escapeAttr(t)}">${escapeHtml(macroStepTypeLabels[t] || t)}</option>`).join("");
      const deleteBtn = document.createElement("button");
      deleteBtn.type = "button";
      deleteBtn.className = "macro-chip macro-step-delete";
      deleteBtn.textContent = "删除";
      typeSel.value = step.type || "tap";
      const renderBody = () => renderMacroStepBody(body, step, typeSel.value, deleteBtn, typeSel);
      typeSel.addEventListener("change", () => {
        normalizeStepForType(step, typeSel.value);
        renderBody();
      });
      deleteBtn.addEventListener("click", () => {
        state.macroEventEditor.steps.splice(index, 1);
        renderMacroEventEditor();
      });
      renderBody();
      root.appendChild(row);
    });
  }

  function renderMacroStepBody(body, step, stepType, deleteBtn, typeSel) {
    body.innerHTML = "";
    if (typeSel) body.appendChild(typeSel);
    if (stepType === "text") {
      const input = document.createElement("textarea");
      input.className = "json-editor compact macro-chip macro-chip-text";
      input.placeholder = "输入文本";
      input.value = step.text || "";
      input.addEventListener("input", () => { step.text = input.value; });
      body.appendChild(input);
      body.appendChild(deleteBtn);
      return;
    }
    if (stepType === "edit" || stepType === "app") {
      const select = document.createElement("input");
      select.className = "macro-chip-select";
      select.setAttribute("aria-label", stepType === "app" ? "应用动作 ID" : "编辑动作");
      const options = stepType === "edit" ? macroEditActions : macroAppActions;
      const preferred = String(step.keys?.[0]?.code || "");
      const suggestions = document.createElement("datalist");
      suggestions.id = `macro-action-options-${state.macroEventEditor.steps.indexOf(step)}`;
      suggestions.innerHTML = options.map((v) => `<option value="${escapeAttr(v)}">${escapeHtml(stepType === "edit" ? (macroEditActionLabels[v] || v) : (macroAppActionLabels[v] || v))}</option>`).join("");
      select.setAttribute("list", suggestions.id);
      select.value = preferred || options[0] || "";
      select.placeholder = stepType === "app" ? "动作 ID 或 js_app:插件/App" : "编辑动作";
      step.keys = [{ keyType: "fcitx", code: select.value }];
      select.addEventListener("input", () => { step.keys = [{ keyType: "fcitx", code: select.value }]; });
      body.appendChild(select);
      body.appendChild(suggestions);
      body.appendChild(deleteBtn);
      return;
    }
    if (stepType === "layer") {
      const mode = document.createElement("select");
      mode.className = "macro-chip-select";
      mode.innerHTML = Object.entries(macroLayerModeLabels)
        .map(([value, label]) => `<option value="${escapeAttr(value)}">${escapeHtml(label)}</option>`)
        .join("");
      mode.value = normalizeLayerMode(step.keys?.[0]?.code);
      const target = document.createElement("input");
      target.className = "macro-chip-select";
      target.setAttribute("aria-label", "目标布局或层");
      target.placeholder = "布局、层名称或符号面板";
      // 三个符号面板（Symbol / Emoji / Kaomoji）也是合法目标，但它们不是布局里的层，
      // 不在 allEntryKeys() 里，必须显式并入候选（与 app 内 MacroEditorActivity 一致）。
      // 存量配置里可能存着旧名 Emoticon：靠下面的 step.text 一并入列，无需再列出来。
      const targets = Array.from(new Set([step.text, ...allEntryKeys(), ...pickerLayerTargets].filter(Boolean)));
      const suggestions = document.createElement("datalist");
      suggestions.id = `macro-layer-options-${state.macroEventEditor.steps.indexOf(step)}`;
      suggestions.innerHTML = targets.map((v) => `<option value="${escapeAttr(v)}">${escapeHtml(pickerLayerTargetLabels[v] || v)}</option>`).join("");
      target.setAttribute("list", suggestions.id);
      target.value = step.text || "";
      // TO 的空目标返回默认层；BACK 不显示目标，OSL 则必须指定目标。
      target.placeholder = mode.value === "to" ? "留空返回默认层，或填写布局/层名称" : "布局、层名称或符号面板";
      target.style.display = mode.value === "back" ? "none" : "";
      step.keys = [{ keyType: "fcitx", code: mode.value }];
      step.text = target.value || "";
      mode.addEventListener("change", () => {
        step.keys = [{ keyType: "fcitx", code: normalizeLayerMode(mode.value) }];
        target.style.display = mode.value === "back" ? "none" : "";
        target.placeholder = mode.value === "to" ? "留空返回默认层，或填写布局/层名称" : "布局、层名称或符号面板";
      });
      target.addEventListener("input", () => { step.text = target.value; });
      body.appendChild(mode);
      body.appendChild(target);
      body.appendChild(suggestions);
      body.appendChild(deleteBtn);
      return;
    }
    const list = document.createElement("div");
    list.className = "macro-key-list";
    const keys = Array.isArray(step.keys) ? step.keys : [];
    const describeKey = (key) => getMacroKeyDisplayName(key.code || "");
    const renderKeys = () => {
      list.innerHTML = "";
      keys.forEach((key, idx) => {
        const row = document.createElement("div");
        row.className = "macro-key-row";
        row.innerHTML = `
          <select class="macro-key-type-select macro-chip-select" aria-label="按键类型"><option value="fcitx">X11 按键名</option><option value="android">Android 键码</option></select>
          <input class="macro-key-code-select macro-chip-select" aria-label="按键名或键码">
          <datalist id="macro-key-options-${state.macroEventEditor.steps.indexOf(step)}-${idx}"></datalist>
          <button type="button" class="macro-key-delete macro-chip">删</button>
        `;
        const codeSel = row.querySelector(".macro-key-code-select");
        const keyTypeSel = row.querySelector(".macro-key-type-select");
        keyTypeSel.value = key.keyType || "fcitx";
        codeSel.setAttribute("list", `macro-key-options-${state.macroEventEditor.steps.indexOf(step)}-${idx}`);
        const syncOptions = () => {
          const options = macroFcitxKeys;
          row.querySelector("datalist").innerHTML = key.keyType === "android" ? "" : options.map((v) => `<option value="${escapeAttr(v)}">${escapeHtml(getMacroKeyDisplayName(v))}</option>`).join("");
          codeSel.value = key.code || "";
          codeSel.placeholder = key.keyType === "android" ? "整数键码，如 29" : "X11 按键名，如 Left";
          codeSel.title = describeKey(key);
        };
        keyTypeSel.addEventListener("change", () => { key.keyType = keyTypeSel.value; syncOptions(); });
        syncOptions();
        codeSel.addEventListener("input", () => {
          key.code = codeSel.value;
          codeSel.title = describeKey(key);
        });
        if (stepType === "shortcut") {
          const role = document.createElement("label");
          const checkbox = document.createElement("input");
          checkbox.type = "checkbox";
          checkbox.checked = macroIsModifier(key);
          key.role = checkbox.checked ? "modifier" : "target";
          checkbox.setAttribute("aria-label", "作为修饰键按住");
          checkbox.addEventListener("change", () => { key.role = checkbox.checked ? "modifier" : "target"; });
          role.appendChild(checkbox);
          role.appendChild(document.createTextNode("修饰键"));
          row.appendChild(role);
        }
        row.querySelector(".macro-key-delete").addEventListener("click", () => {
          keys.splice(idx, 1);
          step.keys = keys;
          renderKeys();
        });
        list.appendChild(row);
      });
      const addBtn = document.createElement("button");
      addBtn.type = "button";
      addBtn.className = "macro-chip macro-chip-add";
      addBtn.textContent = "+ 按键";
      addBtn.addEventListener("click", () => {
        const next = firstAvailableMacroKey(keys);
        if (!next) {
          alert("没有可新增的按键");
          return;
        }
        keys.push({ keyType: "fcitx", code: next });
        step.keys = keys;
        renderKeys();
      });
      list.appendChild(addBtn);
    };
    renderKeys();
    body.appendChild(list);
    body.appendChild(deleteBtn);
  }

  function getMacroKeyDisplayName(code) {
    const raw = String(code || "").trim();
    if (!raw) return "未设置";
    let name;
    if (/^[A-Z0-9]$/.test(raw) || /^F\d+$/.test(raw)) {
      name = raw;
    } else if (raw === "BackSpace") {
      name = "Backspace";
    } else if (raw === "Page_Up") {
      name = "Page Up";
    } else if (raw === "Page_Down") {
      name = "Page Down";
    } else if (raw === "Scroll_Lock") {
      name = "Scroll Lock";
    } else if (raw === "Caps_Lock") {
      name = "Caps Lock";
    } else if (raw === "Num_Lock") {
      name = "Num Lock";
    } else if (raw === "HomePage") {
      name = "Home Page";
    } else if (raw.startsWith("XF86")) {
      name = raw.slice(4);
    } else {
      name = raw.replace(/_/g, " ");
    }
    // Append the output character hint like the app's key picker (e.g. Grave(`)).
    const symbol = fcitxKeySymbol(raw);
    if (symbol) {
      const display = name.charAt(0).toUpperCase() + name.slice(1);
      return `${display} (${symbol})`;
    }
    return name;
  }

  function addMacroEventStep() {
    const error = validateMacroSteps(normalizeMacroStepsForSave(state.macroEventEditor.steps), false);
    if (error) {
      alert(error);
      return;
    }
    state.macroEventEditor.steps.push({ type: "tap", keys: [{ keyType: "fcitx", code: firstAvailableMacroKey([]) || "A" }], text: "" });
    renderMacroEventEditor();
  }

  function saveMacroEventEditor() {
    resetMacroStepDragState();
    const normalized = normalizeMacroStepsForSave(state.macroEventEditor.steps);
    const error = validateMacroSteps(normalized, true);
    if (error) {
      alert(error);
      return;
    }
    const action = buildMacroActionFromSteps(normalized);
    const { eventName: evName, fromGroup } = state.macroEventEditor;
    const key = fromGroup ? macroDirectionFields(keyDialogState.draft) : keyDialogState.draft || {};
    if (!key) return;
    const actionKey = evName === "tap" ? "tap"
      : evName === "swipeUp" ? "swipeUp"
      : evName === "swipeDown" ? "swipeDown"
      : evName === "swipe" ? "swipe" : "longPress";
    if (action) key[actionKey] = { ...(key[actionKey] && !popupKeyReference(key[actionKey]) ? key[actionKey] : {}), ...action };
    else delete key[actionKey];
    // 新旧宏不并存：方向宏任一存在即清旧 swipe（与 app putDirectionalSwipeFields 一致）
    if (fromGroup) {
      if (!("swipeUp" in key || "swipeDown" in key)) delete key.swipe;
    } else if ((key.swipeUp != null || key.swipeDown != null) && evName !== "swipe") delete key.swipe;
    keyDialogState.draft = key;
    el("layout-key-macro-event-dialog").close();
    if (!fromGroup) openMacroDialog();
    refreshKeyDialogSummaries();
  }

  function normalizeMacroStepsForSave(steps) {
    return steps.map((step) => {
      const type = step.type || "tap";
      if (type === "edit") {
        const rawAction = String(step.keys?.[0]?.code || "").trim().toLowerCase();
        const action = rawAction === "select_all" ? "selectAll" : rawAction === "selectall" ? "selectAll" : rawAction;
        return {
          ...step, type,
          keys: [{ keyType: "fcitx", code: action }],
          text: ""
        };
      }
      if (type === "app") {
        const action = String(step.keys?.[0]?.code || "").trim();
        return {
          ...step, type,
          keys: [{ keyType: "fcitx", code: action }],
          text: ""
        };
      }
      if (type === "layer") {
        return {
          ...step, type,
          keys: [{ keyType: "fcitx", code: normalizeLayerMode(step.keys?.[0]?.code) }],
          text: String(step.text || "")
        };
      }
      if (type === "text") {
        return { ...step, type, keys: [], text: String(step.text || "") };
      }
      const keys = (Array.isArray(step.keys) ? step.keys : []).map((k) => ({ ...k, keyType: k.keyType === "android" ? "android" : "fcitx", code: String(k?.code || "").trim() }));
      const text = String(step.text || "");
      return { ...step, type, keys, text };
    });
  }

  function validateMacroSteps(steps, includeKeyBalance) {
    for (let i = 0; i < steps.length; i += 1) {
      const step = steps[i];
      const n = i + 1;
      const keys = step.keys || [];
      if (["tap", "down", "up", "shortcut"].includes(step.type)) {
        for (const key of keys) {
          if (!key.code) return `步骤 ${n} 的按键不能为空`;
          if (key.keyType === "android" && (!/^-?\d+$/.test(key.code) || !Number.isInteger(Number(key.code)) || Number(key.code) < -2147483648 || Number(key.code) > 2147483647)) return `步骤 ${n} 的 Android 键码必须是整数`;
        }
      }
      if (step.type === "text" && !step.text.trim()) return "文本不能为空";
      if ((step.type === "tap" || step.type === "down" || step.type === "up") && !keys.length) return `步骤 ${n} 至少需要一个按键`;
      if (step.type === "tap" || step.type === "down" || step.type === "up" || step.type === "shortcut") {
        const duplicate = firstDuplicateMacroKey(keys);
        if (duplicate) return `步骤 ${n} 中按键 ${duplicate} 已存在`;
      }
      if (step.type === "shortcut") {
        const modifiers = keys.filter(macroIsModifier);
        const nonModifiers = keys.filter((k) => !macroIsModifier(k));
        if (!modifiers.length) return `步骤 ${n} 需要至少一个修饰键（Ctrl/Alt/Shift/Meta）`;
        if (nonModifiers.length !== 1) return `步骤 ${n} 只能有一个目标按键`;
      }
      if (step.type === "edit" && !macroEditActions.includes(keys[0]?.code)) return `步骤 ${n} 需要选择有效的编辑动作`;
      if (step.type === "app" && !keys[0]?.code.trim()) return `步骤 ${n} 需要一个应用动作`;
      if (step.type === "layer") {
        const mode = normalizeLayerMode(step.keys?.[0]?.code);
        // TO 的空目标是合法默认层动作，只有 OSL 必须指定非空目标。
        if (mode === "osl" && !step.text.trim()) return `步骤 ${n} 需要填写目标布局`;
      }
    }

    if (!includeKeyBalance) return "";

    const counts = new Map();
    const bump = (key, down, up) => {
      const id = `${key.keyType || "fcitx"}:${key.code}`;
      const prev = counts.get(id) || { down: 0, up: 0 };
      prev.down += down;
      prev.up += up;
      counts.set(id, prev);
    };
    steps.forEach((step) => {
      if (step.type === "tap") {
        step.keys.forEach((key) => bump(key, 1, 1));
      } else if (step.type === "down") {
        step.keys.forEach((key) => bump(key, 1, 0));
      } else if (step.type === "up") {
        step.keys.forEach((key) => bump(key, 0, 1));
      } else if (step.type === "shortcut") {
        const modifiers = step.keys.filter(macroIsModifier);
        const nonModifier = step.keys.find((k) => !macroIsModifier(k));
        modifiers.forEach((key) => bump(key, 1, 1));
        if (nonModifier) bump(nonModifier, 1, 1);
      }
    });
    const unmatched = Array.from(counts.entries()).filter(([, c]) => c.down !== c.up).map(([id]) => id);
    return unmatched.length ? `按键 down/up 数量不匹配：${unmatched.join(", ")}` : "";
  }

  function firstDuplicateMacroKey(keys) {
    const seen = new Set();
    for (const key of keys || []) {
      const code = String(key.code || "").trim();
      if (!code) continue;
      const id = `${key.keyType || "fcitx"}:${code}`;
      if (seen.has(id)) return code;
      seen.add(id);
    }
    return "";
  }

  function firstAvailableMacroKey(keys) {
    const used = new Set((keys || []).map((k) => String(k.code || "").trim()).filter(Boolean));
    return macroFcitxKeys.find((k) => !used.has(k)) || "";
  }

  function buildMacroActionFromSteps(steps) {
    const mapped = steps.map((step) => {
      const type = step.type;
      const source = step.source || {};
      if (source.type) {
        const original = normalizeMacroStepsForSave([parseMacroStep(source)])[0];
        const signature = (value) => JSON.stringify([value.type, value.keys || [], value.text || ""]);
        if (signature(original) === signature(step) && (type !== "shortcut" || Array.isArray(source.modifiers))) return deepClone(source);
      }
      const known = new Set(["type", "keys", "text", "action", "id", "command", "container", "mode", "target", "key", "modifier", "modifiers"]);
      const extra = Object.fromEntries(Object.entries(source).filter(([key]) => !known.has(key)));
      if (type === "text") return { ...extra, type: "text", text: step.text || "" };
      if (type === "edit") return { ...extra, type: "edit", action: step.keys?.[0]?.code || "copy" };
      if (type === "app") return { ...extra, type: "app", id: step.keys?.[0]?.code || source.id || "theme" };
      if (type === "layer") return { ...extra, type: "layer", mode: normalizeLayerMode(step.keys?.[0]?.code), target: step.text || "" };
      if (type === "shortcut") {
        const keys = step.keys || [];
        const sourceModifiers = Array.isArray(source.modifiers) ? source.modifiers : source.modifier ? [source.modifier] : [];
        const serializeWithMetadata = (key, original) => {
          const { fcitx, android, ...metadata } = original || {};
          return { ...metadata, ...serializeMacroKey(key) };
        };
        const modifiers = keys.filter(macroIsModifier).map((key, index) => serializeWithMetadata(key, sourceModifiers[index]));
        const nonModifier = keys.find((k) => !macroIsModifier(k));
        if (!modifiers.length || !nonModifier) return null;
        return { ...extra, type: "shortcut", modifiers, key: serializeWithMetadata(nonModifier, source.key) };
      }
      const keys = (step.keys || []).map(serializeMacroKey);
      return keys.length ? { ...extra, type, keys } : null;
    }).filter(Boolean);
    return mapped.length ? { macro: mapped } : null;
  }

  function availableColorFieldsForType(type) {
    return keyColorFields.filter((f) => !f.supportedTypes || f.supportedTypes.has(type));
  }

  function colorModeFromKeyField(key, field) {
    const monet = key[field.monetKey];
    if (typeof monet === "string" && monet.trim()) return monet.startsWith("theme:") ? "theme" : "monet";
    return key[field.customKey] == null ? "inherit" : "custom";
  }

  function formatColorCode(value) {
    const n = parseColorValue(String(value ?? "").trim());
    if (n == null) return "";
    const unsigned = n >>> 0;
    return `#${unsigned.toString(16).toUpperCase().padStart(8, "0")}`;
  }

  function toSignedInt32(unsigned) {
    const u = unsigned >>> 0;
    return u > 0x7fffffff ? u - 0x100000000 : u;
  }

  function openColorsDialog() {
    updateDraftFromMainFields();
    if (state.composeNestedContext && !isComposeIndependentColorEnabled()) return;
    const key = keyDialogState.draft || {};
    const fields = availableColorFieldsForType(key.type || "AlphabetKey");
    const root = el("layout-key-colors-rows");
    root.innerHTML = "";
    fields.forEach((field) => {
      const row = document.createElement("div");
      row.className = "color-edit-row";
      const mode = colorModeFromKeyField(key, field);
      const monetRef = typeof key[field.monetKey] === "string" ? key[field.monetKey] : "";
      const themeToken = monetRef.startsWith("theme:") ? monetRef.slice("theme:".length) : "";
      const monetToken = monetRef && !monetRef.startsWith("theme:") ? monetRef : "";
      const customColorInt = key[field.customKey] == null ? null : parseColorValue(String(key[field.customKey]));
      const customColor = customColorInt == null ? "" : formatColorCode(customColorInt);
      row.innerHTML = `
        <label>${escapeHtml(field.label)}</label>
        <select class="color-mode">
          <option value="inherit">跟随主题</option>
          <option value="theme">引用主题颜色</option>
          <option value="monet">Monet 动态颜色</option>
          <option value="custom">自定义颜色</option>
        </select>
        <select class="color-theme-select">${themeColorTokens.map((t) => `<option value="${escapeAttr(t)}">${escapeHtml(t)}</option>`).join("")}</select>
        <select class="color-monet-select">${monetResourceIds.map((t) => `<option value="${escapeAttr(t)}">${escapeHtml(t)}</option>`).join("")}</select>
        <input class="color-custom-input" type="text" data-jscolor="{}" placeholder="#AARRGGBB" value="${escapeAttr(customColor)}">
      `;
      row.dataset.customKey = field.customKey;
      row.dataset.monetKey = field.monetKey;
      const modeSel = row.querySelector(".color-mode");
      const themeSel = row.querySelector(".color-theme-select");
      const monetSel = row.querySelector(".color-monet-select");
      const customInput = row.querySelector(".color-custom-input");
      if (themeToken && themeColorTokens.includes(themeToken)) themeSel.value = themeToken;
      if (monetToken && monetResourceIds.includes(monetToken)) monetSel.value = monetToken;
      modeSel.value = mode;
      const syncState = () => {
        const m = modeSel.value;
        themeSel.hidden = m !== "theme";
        monetSel.hidden = m !== "monet";
        customInput.hidden = m !== "custom";
      };
      modeSel.addEventListener("change", syncState);
      customInput.addEventListener("pointerdown", () => {
        syncInlinePickerFromArgbInput(customInput, false);
      });
      customInput.addEventListener("click", () => {
        positionInlineColorPicker(customInput);
      });
      customInput.addEventListener("input", () => {
        syncInlinePickerFromArgbInput(customInput, false);
      });
      customInput.addEventListener("change", () => {
        syncInlinePickerFromArgbInput(customInput);
      });
      syncState();
      root.appendChild(row);
      installInlineColorPicker(customInput, row);
    });
    el("layout-key-colors-dialog").showModal();
  }

  function installInlineColorPicker(input, row, container = el("layout-key-colors-dialog")) {
    if (!window.jscolor || input.jscolor) return;
    try {
      const picker = new window.jscolor(input, {
        hash: true,
        closeButton: true,
        showOnClick: true,
        format: "hexa",
        alphaChannel: true,
        container,
        valueElement: null,
        onInput: () => {
          syncArgbInputFromInlinePicker(input);
          positionInlineColorPicker(input);
        }
      });
      const originalShow = picker.show.bind(picker);
      picker.show = () => {
        const result = originalShow();
        positionInlineColorPicker(input, true);
        return result;
      };
      syncInlinePickerFromArgbInput(input);
    } catch (_) {}
  }

  function positionInlineColorPicker(input, immediate = false) {
    const placePicker = () => {
      const dialog = input.closest("dialog") || el("layout-key-colors-dialog");
      const wrap = dialog?.querySelector(".jscolor-wrap");
      if (!wrap || !input.classList.contains("jscolor-active")) return;
      const rect = input.getBoundingClientRect();
      wrap.style.position = "fixed";
      wrap.style.left = `${Math.round(rect.left)}px`;
      wrap.style.top = `${Math.round(rect.bottom + 4)}px`;
      wrap.style.zIndex = "100000";
    };

    if (immediate) placePicker();
    requestAnimationFrame(placePicker);
  }

  function syncArgbInputFromInlinePicker(input) {
    const picker = input.jscolor;
    if (!picker) return;
    const rgba = picker.toHEXAString?.() || picker.toHEXString?.();
    const argb = rgbaHexToArgbHex(rgba);
    if (argb) input.value = argb;
  }

  function syncInlinePickerFromArgbInput(input, normalizeInput = true) {
    const picker = input.jscolor;
    if (!picker) return;
    const rgba = argbHexToRgbaHex(input.value);
    if (!rgba) return;
    try {
      picker.fromString(rgba);
      if (normalizeInput) syncArgbInputFromInlinePicker(input);
    } catch (_) {}
  }

  function argbHexToRgbaHex(raw) {
    const color = parseColorValue(String(raw || "").trim());
    if (color == null) return "";
    const unsigned = color >>> 0;
    const a = (unsigned >>> 24) & 0xff;
    const r = (unsigned >>> 16) & 0xff;
    const g = (unsigned >>> 8) & 0xff;
    const b = unsigned & 0xff;
    return `#${hexByte(a)}${hexByte(b)}${hexByte(g)}${hexByte(r)}`;
  }

  function rgbaHexToArgbHex(raw) {
    const hex = String(raw || "").trim().replace(/^#/, "");
    if (!/^[0-9a-fA-F]{6}([0-9a-fA-F]{2})?$/.test(hex)) return "";
    const normalized = hex.toUpperCase();
    if (normalized.length === 6) {
      const b = normalized.slice(0, 2);
      const g = normalized.slice(2, 4);
      const r = normalized.slice(4, 6);
      return `#FF${r}${g}${b}`;
    }
    const a = normalized.slice(0, 2);
    const b = normalized.slice(2, 4);
    const g = normalized.slice(4, 6);
    const r = normalized.slice(6, 8);
    return `#${a}${r}${g}${b}`;
  }

  function hexByte(value) {
    return value.toString(16).toUpperCase().padStart(2, "0");
  }

  function saveColorsDialog() {
    const key = keyDialogState.draft || {};
    const available = new Set(availableColorFieldsForType(key.type || "AlphabetKey").map((f) => f.customKey));
    keyColorFields.forEach((f) => {
      if (!available.has(f.customKey)) {
        delete key[f.customKey];
        delete key[f.monetKey];
      }
    });
    Array.from(el("layout-key-colors-rows").querySelectorAll(".color-edit-row")).forEach((row) => {
      const customKey = row.dataset.customKey;
      const monetKey = row.dataset.monetKey;
      const mode = row.querySelector(".color-mode").value;
      if (mode === "inherit") {
        delete key[customKey];
        delete key[monetKey];
      } else if (mode === "theme") {
        key[monetKey] = `theme:${row.querySelector(".color-theme-select").value.trim()}`;
        delete key[customKey];
      } else if (mode === "monet") {
        key[monetKey] = row.querySelector(".color-monet-select").value.trim();
        delete key[customKey];
      } else {
        const parsed = parseColorValue(row.querySelector(".color-custom-input").value.trim());
        const color = parsed == null ? null : toSignedInt32(parsed >>> 0);
        if (color == null) {
          delete key[customKey];
          delete key[monetKey];
        } else {
          key[customKey] = color;
          delete key[monetKey];
        }
      }
    });
    keyDialogState.draft = key;
    refreshKeyDialogSummaries();
    el("layout-key-colors-dialog").close();
  }

  function openLayoutGradientDialog() {
    const points = collectLayoutGradientPoints();
    if (!points.length) {
      setStatus("layout-json-status", "当前布局没有可处理的按键", "err");
      return;
    }
    gradientDialogState.anchors = buildDefault2dGradientAnchors(points);
    renderLayoutGradientAnchors();
    setStatus("layout-gradient-status", "可分别设置背景/文字/副文字/阴影；每个字段都会按二维位置独立插值。", "");
    el("layout-gradient-dialog").showModal();
  }

  function collectLayoutGradientPoints() {
    const rows = getRows();
    const rowPercents = resolveRowHeightPercents(rows);
    const rowHeights = rowPercents.map(effectiveRowHeight);
    const totalHeight = rowHeights.reduce((sum, value) => sum + value, 0);
    const points = [];
    let yCursor = 0;
    rows.forEach((row, rowIndex) => {
      const widths = resolveRegularRowWidths(row);
      const rowHeight = rowHeights[rowIndex] || 0;
      const top = totalHeight > 0 ? yCursor / totalHeight : rowIndex / Math.max(rows.length, 1);
      const bottom = totalHeight > 0 ? (yCursor + rowHeight) / totalHeight : (rowIndex + 1) / Math.max(rows.length, 1);
      const centerY = totalHeight > 0 ? (yCursor + rowHeight * 0.5) / totalHeight : (rowIndex + 0.5) / Math.max(rows.length, 1);
      let xCursor = 0;
      row.forEach((key, keyIndex) => {
        const width = Math.max(0, Number(widths[keyIndex]) || 0);
        const left = xCursor;
        const right = xCursor + width;
        const centerX = xCursor + width * 0.5;
        points.push({ rowIndex, keyIndex, key, x: centerX, y: centerY, left, right, top, bottom });
        xCursor += width;
      });
      yCursor += rowHeight;
    });
    return points;
  }

  function buildDefault2dGradientAnchors(points) {
    if (!points.length) return [];
    if (points.length === 1) return [{ keyRef: pointRef(points[0]), colors: defaultAnchorColorsFromPoint(points[0]) }];
    const sorted = points.slice().sort((a, b) => (a.y - b.y) || (a.x - b.x));
    const first = sorted[0];
    const last = sorted[sorted.length - 1];
    return [
      { keyRef: pointRef(first), colors: defaultAnchorColorsFromPoint(first) },
      { keyRef: pointRef(last), colors: defaultAnchorColorsFromPoint(last) }
    ];
  }

  function defaultAnchorColorsFromPoint(point) {
    const colors = {};
    keyColorFields.forEach((field) => {
      const value = formatColorCode(point?.key?.[field.customKey]);
      colors[field.customKey] = value || "";
    });
    return colors;
  }

  function pointRef(point) {
    return `${point.rowIndex}:${point.keyIndex}`;
  }

  function parsePointRef(ref) {
    const text = String(ref || "");
    const parts = text.split(":");
    if (parts.length !== 2) return null;
    const rowIndex = Number(parts[0]);
    const keyIndex = Number(parts[1]);
    if (!Number.isInteger(rowIndex) || !Number.isInteger(keyIndex)) return null;
    return { rowIndex, keyIndex };
  }

  function syncGradientAnchorsFromDialog() {
    const anchorRows = Array.from(el("layout-gradient-anchor-list")?.querySelectorAll(".layout-gradient-anchor-row") || []);
    if (!anchorRows.length) return;
    gradientDialogState.anchors = anchorRows.map((rowNode) => {
      const keyRef = rowNode.querySelector(".layout-gradient-anchor-key")?.value || "";
      const colors = {};
      Array.from(rowNode.querySelectorAll(".layout-gradient-anchor-color")).forEach((input) => {
        const field = input.dataset.field;
        colors[field] = input.value;
      });
      return { keyRef, colors };
    });
  }

  function renderLayoutGradientAnchors(options = {}) {
    if (options.syncFromDom !== false) syncGradientAnchorsFromDialog();
    const points = collectLayoutGradientPoints();
    const pointMap = new Map(points.map((point) => [pointRef(point), point]));
    const list = el("layout-gradient-anchor-list");
    list.innerHTML = "";
    if (!points.length) {
      setStatus("layout-gradient-status", "当前布局没有可处理的按键", "err");
      return;
    }

    if (!Array.isArray(gradientDialogState.anchors) || !gradientDialogState.anchors.length) {
      gradientDialogState.anchors = buildDefault2dGradientAnchors(points);
    }

    gradientDialogState.anchors = gradientDialogState.anchors.map((anchor, index) => {
      const parsedRef = parsePointRef(anchor.keyRef);
      const fallbackRef = pointRef(points[Math.min(index, points.length - 1)]);
      const keyRef = parsedRef && pointMap.has(anchor.keyRef) ? anchor.keyRef : fallbackRef;
      const colors = {};
      keyColorFields.forEach((field) => {
        const raw = anchor?.colors?.[field.customKey] || "";
        colors[field.customKey] = raw ? (formatColorCode(raw) || String(raw)) : "";
      });
      return { keyRef, colors };
    });

    gradientDialogState.anchors.forEach((anchor, anchorIndex) => {
      const rowNode = document.createElement("div");
      rowNode.className = "layout-gradient-anchor-row";
      rowNode.innerHTML = `
        <select class="layout-gradient-anchor-key"></select>
        <input class="layout-gradient-anchor-color" data-field="backgroundColor" type="text" data-jscolor="{}" placeholder="背景 #AARRGGBB" value="${escapeAttr(anchor.colors.backgroundColor || "")}">
        <input class="layout-gradient-anchor-color" data-field="textColor" type="text" data-jscolor="{}" placeholder="文字 #AARRGGBB" value="${escapeAttr(anchor.colors.textColor || "")}">
        <input class="layout-gradient-anchor-color" data-field="altTextColor" type="text" data-jscolor="{}" placeholder="副文字 #AARRGGBB" value="${escapeAttr(anchor.colors.altTextColor || "")}">
        <input class="layout-gradient-anchor-color" data-field="shadowColor" type="text" data-jscolor="{}" placeholder="阴影 #AARRGGBB" value="${escapeAttr(anchor.colors.shadowColor || "")}">
        <button type="button" class="layout-gradient-anchor-remove" title="删除锚点">×</button>
      `;

      const keySel = rowNode.querySelector(".layout-gradient-anchor-key");
      keySel.innerHTML = points.map((point) => {
        const label = `第 ${point.rowIndex + 1} 行 / 键 ${point.keyIndex + 1} / ${editorKeyLabel(point.key)}`;
        return `<option value="${escapeAttr(pointRef(point))}">${escapeHtml(label)}</option>`;
      }).join("");
      if (pointMap.has(anchor.keyRef)) keySel.value = anchor.keyRef;
      keySel.addEventListener("change", () => {
        gradientDialogState.anchors[anchorIndex].keyRef = keySel.value;
      });

      Array.from(rowNode.querySelectorAll(".layout-gradient-anchor-color")).forEach((input) => {
        const field = input.dataset.field;
        input.addEventListener("input", () => {
          gradientDialogState.anchors[anchorIndex].colors[field] = input.value;
        });
        input.addEventListener("pointerdown", () => syncInlinePickerFromArgbInput(input, false));
        input.addEventListener("click", () => positionInlineColorPicker(input));
        input.addEventListener("change", () => {
          if (!input.value.trim()) {
            gradientDialogState.anchors[anchorIndex].colors[field] = "";
            return;
          }
          syncInlinePickerFromArgbInput(input);
          gradientDialogState.anchors[anchorIndex].colors[field] = input.value;
        });
        installInlineColorPicker(input, rowNode, el("layout-gradient-dialog"));
      });

      const removeBtn = rowNode.querySelector(".layout-gradient-anchor-remove");
      removeBtn.disabled = gradientDialogState.anchors.length <= 2;
      removeBtn.addEventListener("click", () => {
        if (gradientDialogState.anchors.length <= 2) return;
        syncGradientAnchorsFromDialog();
        gradientDialogState.anchors.splice(anchorIndex, 1);
        renderLayoutGradientAnchors({ syncFromDom: false });
      });

      list.appendChild(rowNode);
    });
  }

  function addLayoutGradientAnchor() {
    syncGradientAnchorsFromDialog();
    const points = collectLayoutGradientPoints();
    if (!points.length) return;
    const pick = points[Math.min(gradientDialogState.anchors.length, points.length - 1)];
    gradientDialogState.anchors.push({
      keyRef: pointRef(pick),
      colors: { backgroundColor: "", textColor: "", altTextColor: "", shadowColor: "" }
    });
    renderLayoutGradientAnchors({ syncFromDom: false });
  }

  function applyLayoutGradientColors() {
    const points = collectLayoutGradientPoints();
    if (!points.length) throw new Error("当前布局没有可处理的按键");
    const pointMap = new Map(points.map((point) => [pointRef(point), point]));
    const anchorRows = Array.from(el("layout-gradient-anchor-list").querySelectorAll(".layout-gradient-anchor-row"));
    const parsedAnchors = anchorRows.map((rowNode) => {
      const keyRef = rowNode.querySelector(".layout-gradient-anchor-key").value;
      const point = pointMap.get(keyRef);
      if (!point) throw new Error("锚点按键位置无效");
      const colors = {};
      Array.from(rowNode.querySelectorAll(".layout-gradient-anchor-color")).forEach((input) => {
        const field = input.dataset.field;
        const value = input.value.trim();
        if (!value) {
          colors[field] = null;
          return;
        }
        const parsed = parseColorValue(value);
        if (parsed == null) throw new Error(`颜色格式无效：${value}`);
        colors[field] = parsed >>> 0;
      });
      return { point, colors };
    });

    if (parsedAnchors.length < 2) throw new Error("至少需要两个锚点");
    const uniqueRefs = new Set(parsedAnchors.map((entry) => pointRef(entry.point)));
    if (uniqueRefs.size !== parsedAnchors.length) throw new Error("同一个按键不能设置多个锚点");

    let appliedCount = 0;
    let skippedCount = 0;
    keyColorFields.forEach((field) => {
      const channelAnchors = parsedAnchors
        .filter((entry) => entry.colors[field.customKey] != null)
        .filter((entry) => !field.supportedTypes || field.supportedTypes.has(entry.point.key?.type))
        .map((entry) => ({
          x: entry.point.x,
          y: entry.point.y,
          left: entry.point.left,
          right: entry.point.right,
          top: entry.point.top,
          bottom: entry.point.bottom,
          color: entry.colors[field.customKey]
        }));
      if (!channelAnchors.length) return;
      const bounds = calculateAnchorBounds(channelAnchors);

      points.forEach((point) => {
        const key = point.key;
        if (!key) return;
        if (field.supportedTypes && !field.supportedTypes.has(key.type)) {
          skippedCount += 1;
          return;
        }
        if (!isPointInsideBounds(point, bounds)) return;
        const color = interpolateColorByDistance(point.x, point.y, channelAnchors);
        key[field.customKey] = color;
        delete key[field.monetKey];
        appliedCount += 1;
      });
    });

    if (!appliedCount) throw new Error("没有可应用颜色，请至少在一个字段中填写两个有效锚点颜色");
    syncLayoutUiFromState();
    const skipText = skippedCount ? `，跳过 ${skippedCount} 次不支持字段的按键着色` : "";
    setStatus("layout-json-status", `已完成二维渐变着色，共应用 ${appliedCount} 次${skipText}`, "ok");
    el("layout-gradient-dialog").close();
  }

  function clearKeyColorOverrides(key) {
    if (!key || typeof key !== "object" || Array.isArray(key)) return 0;
    let count = 0;
    keyColorFields.forEach((field) => {
      if (Object.prototype.hasOwnProperty.call(key, field.customKey)) {
        delete key[field.customKey];
        count += 1;
      }
      if (Object.prototype.hasOwnProperty.call(key, field.monetKey)) {
        delete key[field.monetKey];
        count += 1;
      }
    });
    if (key.composeOverride && typeof key.composeOverride === "object" && !Array.isArray(key.composeOverride)) {
      count += clearKeyColorOverrides(key.composeOverride);
    }
    return count;
  }

  function clearLayoutKeyColors() {
    let cleared = 0;
    baseNames(state.layout).forEach((base) => {
      const value = state.layout[base];
      if (isRows(value)) {
        value.forEach((row) => row.forEach((key) => { cleared += clearKeyColorOverrides(key); }));
        return;
      }
      if (!value || typeof value !== "object" || Array.isArray(value)) return;
      Object.keys(value)
        .filter((key) => key !== META_KEY)
        .forEach((sub) => {
          const rows = unwrapRows(value[sub]);
          if (isRows(rows)) rows.forEach((row) => row.forEach((key) => { cleared += clearKeyColorOverrides(key); }));
        });
    });
    syncLayoutUiFromState();
    setStatus("layout-json-status", cleared ? `已清除 ${cleared} 个按键颜色覆盖` : "没有可清除的按键颜色覆盖", cleared ? "ok" : "");
    el("layout-clear-colors-dialog").close();
  }

  function interpolateColorByDistance(x, y, anchors) {
    let weightSum = 0;
    let aSum = 0;
    let rSum = 0;
    let gSum = 0;
    let bSum = 0;
    for (const anchor of anchors) {
      const dx = x - anchor.x;
      const dy = y - anchor.y;
      const dist2 = dx * dx + dy * dy;
      if (dist2 <= 1e-8) return toSignedInt32(anchor.color >>> 0);
      const w = 1 / dist2;
      const c = anchor.color >>> 0;
      aSum += ((c >>> 24) & 0xff) * w;
      rSum += ((c >>> 16) & 0xff) * w;
      gSum += ((c >>> 8) & 0xff) * w;
      bSum += (c & 0xff) * w;
      weightSum += w;
    }
    if (!weightSum) return toSignedInt32(0xffffffff);
    const a = Math.round(aSum / weightSum);
    const r = Math.round(rSum / weightSum);
    const g = Math.round(gSum / weightSum);
    const b = Math.round(bSum / weightSum);
    const unsigned = ((((a & 0xff) << 24) >>> 0) | ((r & 0xff) << 16) | ((g & 0xff) << 8) | (b & 0xff)) >>> 0;
    return toSignedInt32(unsigned);
  }

  function calculateAnchorBounds(anchors) {
    const lefts = anchors.map((anchor) => anchor.left ?? anchor.x);
    const rights = anchors.map((anchor) => anchor.right ?? anchor.x);
    const tops = anchors.map((anchor) => anchor.top ?? anchor.y);
    const bottoms = anchors.map((anchor) => anchor.bottom ?? anchor.y);
    return {
      minX: Math.min(...lefts),
      maxX: Math.max(...rights),
      minY: Math.min(...tops),
      maxY: Math.max(...bottoms)
    };
  }

  function isPointInsideBounds(point, bounds) {
    const epsilon = 1e-6;
    return point.left < bounds.maxX - epsilon && point.right > bounds.minX + epsilon
      && point.top < bounds.maxY - epsilon && point.bottom > bounds.minY + epsilon;
  }

  function openComposeDialog() {
    startComposeNestedEdit();
  }

  function syncComposeMetaToParentDraft() {
    if (!state.composeNestedContext) return;
    const composeDraft = keyDialogState.draft || {};
    if (el("layout-key-compose-independent").checked) composeDraft.independentColor = true;
    else delete composeDraft.independentColor;
    keyDialogState.draft = composeDraft;
  }

  function startComposeNestedEdit() {
    updateDraftFromMainFields();
    const parentDraft = keyDialogState.draft || {};
    const composeDraft = deepClone(parentDraft.composeOverride || parentDraft);
    if (parentDraft.type === "LanguageKey") composeDraft.type = parentDraft.type;
    delete composeDraft.composeOverride;
    delete composeDraft.weight;
    delete composeDraft.rowHeightPercent;
    delete composeDraft.splitAfter;
    delete composeDraft.splitRowDisabled;
    if (parentDraft.independentColor && composeDraft.independentColor == null) {
      composeDraft.independentColor = true;
    }
    delete parentDraft.independentColor;
    state.composeNestedContext = {
      rowIndex: keyDialogState.rowIndex,
      keyIndex: keyDialogState.keyIndex,
      draft: deepClone(parentDraft)
    };
    keyDialogState.rowIndex = -1;
    keyDialogState.keyIndex = -1;
    keyDialogState.draft = composeDraft;
    el("layout-key-dialog-title").textContent = "编辑合成中按键";
    el("layout-key-delete").disabled = true;
    populateMainKeyFieldsFromDraft();
    syncComposeInlineUi();
    syncKeyDialogActionButtons();
  }

  function clearComposeNested() {
    if (state.composeNestedContext) {
      const parent = state.composeNestedContext;
      delete parent.draft.composeOverride;
      syncComposeMetaToParentDraft();
      finishComposeNestedEdit(false);
      return;
    }
    updateDraftFromMainFields();
    const key = keyDialogState.draft || {};
    delete key.composeOverride;
    delete key.independentColor;
    keyDialogState.draft = key;
    setStatus("layout-key-compose-nested-summary", "未配置", "");
    refreshKeyDialogSummaries();
  }

  function syncComposeInlineUi() {
    const container = el("layout-key-compose-inline");
    if (!container) return;
    const inComposeEdit = !!state.composeNestedContext;
    container.hidden = !inComposeEdit;
    if (!inComposeEdit) return;
    const parentDraft = state.composeNestedContext?.draft || {};
    el("layout-key-compose-independent").checked = !!keyDialogState.draft?.independentColor;
    const currentType = (keyDialogState.draft && keyDialogState.draft.type) || parentDraft.composeOverride?.type || "未知";
    setStatus("layout-key-compose-nested-summary", `正在编辑 (${currentType})`, "");
    updateKeyDialogFieldVisibility((keyDialogState.draft && keyDialogState.draft.type) || "AlphabetKey");
  }

  function isComposeIndependentColorEnabled() {
    if (!state.composeNestedContext) return true;
    return !!keyDialogState.draft?.independentColor;
  }

  function clearComposeColorOverridesWhenInherited() {
    if (!state.composeNestedContext || isComposeIndependentColorEnabled()) return;
    const key = keyDialogState.draft || {};
    keyColorFields.forEach((field) => {
      delete key[field.customKey];
      delete key[field.monetKey];
    });
    keyDialogState.draft = key;
  }

  function finishComposeNestedEdit(save) {
    if (!state.composeNestedContext) return false;
    const parent = state.composeNestedContext;
    syncComposeMetaToParentDraft();
    clearComposeColorOverridesWhenInherited();
    const editedCompose = save ? deepClone(keyDialogState.draft || {}) : null;
    keyDialogState.rowIndex = parent.rowIndex;
    keyDialogState.keyIndex = parent.keyIndex;
    keyDialogState.draft = deepClone(parent.draft);
    if (save && editedCompose && editedCompose.type) {
      migrateDirectionalSwipeFieldsForKey(editedCompose);
      keyDialogState.draft.composeOverride = editedCompose;
    }
    state.composeNestedContext = null;
    el("layout-key-dialog-title").textContent = keyDialogState.keyIndex >= 0 ? "编辑按键" : "新增按键";
    el("layout-key-delete").disabled = keyDialogState.keyIndex < 0;
    populateMainKeyFieldsFromDraft();
    syncComposeInlineUi();
    syncKeyDialogActionButtons();
    refreshKeyDialogSummaries();
    return true;
  }

  function openKeyJsonDialog() {
    updateDraftFromMainFields();
    setLayoutKeyJsonText(prettyJson(keyDialogState.draft || {}));
    el("layout-key-json-dialog").showModal();
    void initLayoutKeyJsonEditor();
    requestAnimationFrame(() => state.layoutKeyJsonEditor?.requestMeasure?.());
  }

  function saveKeyJsonDialog() {
    const parsed = JSON.parse(getLayoutKeyJsonText() || "{}");
    if (!parsed || typeof parsed !== "object" || Array.isArray(parsed)) throw new Error("按键 JSON 必须是对象");
    keyDialogState.draft = deepClone(parsed);
    populateMainKeyFieldsFromDraft();
    el("layout-key-json-dialog").close();
  }

  function handleKeyDialogCancel() {
    if (state.composeNestedContext) {
      finishComposeNestedEdit(false);
      return;
    }
    el("layout-key-dialog").close();
  }

  function parseColorValue(raw) {
    if (raw == null) return null;
    const text = String(raw).trim();
    if (!text) return null;
    const toSigned = (unsigned) => (unsigned > 0x7fffffff ? unsigned - 0x100000000 : unsigned);
    if (text.startsWith("#")) {
      const hex = text.slice(1);
      let full;
      if (/^[0-9a-fA-F]{3}$/.test(hex)) full = `FF${hex.split("").map((c) => c + c).join("")}`;
      else if (/^[0-9a-fA-F]{4}$/.test(hex)) full = hex.split("").map((c) => c + c).join("");
      else if (/^[0-9a-fA-F]{6}$/.test(hex)) full = `FF${hex}`;
      else if (/^[0-9a-fA-F]{8}$/.test(hex)) full = hex;
      else throw new Error(`颜色格式无效：${raw}`);
      return toSigned(parseInt(full, 16) >>> 0);
    }
    if (/^[0-9a-fA-F]{6}$|^[0-9a-fA-F]{8}$/.test(text)) {
      const full = text.length === 6 ? `FF${text}` : text;
      return toSigned(parseInt(full, 16) >>> 0);
    }
    if (/^0x[0-9a-fA-F]+$/.test(text)) return toSigned(parseInt(text.slice(2), 16) >>> 0);
    const n = Number(text);
    if (!Number.isInteger(n)) throw new Error(`颜色必须是整数或 #AARRGGBB：${raw}`);
    return toSigned(n >>> 0);
  }

  function normalizeRowHeightKey(key) {
    if (key.rowHeightPercent == null || key.rowHeightPercent === "") {
      delete key.rowHeightPercent;
      return;
    }
    const h = Number(key.rowHeightPercent);
    if (!Number.isFinite(h) || h < 1 || h > 100) throw new Error("rowHeightPercent 必须在 1..100");
    key.rowHeightPercent = h;
  }

  function addLayout(nameInput, sourceInput) {
    const name = String(nameInput ?? "").trim();
    if (!name) return false;
    if (name.includes(":")) {
      alert("全局布局名不能包含冒号");
      return false;
    }
    if (state.layout[name]) {
      alert("布局已存在");
      return false;
    }
    const copyNodeForAdd = el("layout-copy-source");
    const source = String(sourceInput || "").trim() || (copyNodeForAdd && copyNodeForAdd.value) || entryKey(state.selectedBase, state.selectedSubmode);
    state.layout[name] = deepClone(getRowsByEntryKey(source));
    state.editingSplit = false;
    state.selectedBase = name;
    state.selectedSubmode = DEFAULT_SUBMODE;
    syncLayoutUiFromState();
    return true;
  }

  function renameLayout() {
    const oldName = state.selectedBase;
    const name = (prompt("新布局名", oldName) || "").trim();
    if (!name || name === oldName) return;
    if (name.includes(":")) return alert("全局布局名不能包含冒号");
    if (state.layout[name]) return alert("布局已存在");
    state.layout[name] = state.layout[oldName];
    delete state.layout[oldName];
    state.selectedBase = name;
    syncLayoutUiFromState();
  }

  function deleteLayout() {
    // 分体编辑态：删除的是当前条目的分体布局（variant），回到普通布局
    if (state.editingSplit) {
      if (!confirm(`删除 ${entryKey(state.selectedBase, state.selectedSubmode)} 的分体布局？`)) return;
      deleteVariantRows(state.selectedBase, state.selectedSubmode);
      state.editingSplit = false;
      const box = el("layout-split-mode");
      if (box) box.checked = false;
      syncLayoutUiFromState();
      setStatus("layout-json-status", "已删除分体布局，回到普通排列", "ok");
      return;
    }
    const bases = baseNames();
    if (bases.length <= 1) return alert("至少保留一个布局");

    const base = state.selectedBase;
    const sub = state.selectedSubmode;
    const subs = submodeNames(base);

    // If current selected submode has a dedicated layout, delete that submode only.
    if (sub !== DEFAULT_SUBMODE && subs.includes(sub)) {
      if (!confirm(`删除子模式 ${sub}？`)) return;
      deleteVariantRows(base, sub);
      const v = state.layout[base];
      if (v && typeof v === "object" && !isRows(v)) delete v[sub];
      state.selectedSubmode = submodeNames(base)[0] || DEFAULT_SUBMODE;
      syncLayoutUiFromState();
      return;
    }

    // Otherwise remove the default layout for this IME (base).
    // If this IME only has one submode, delete the whole base instead.
    if (subs.length <= 1) {
      if (!confirm(`删除布局 ${base} 及其全部子模式？`)) return;
      delete state.layout[base];
      state.selectedBase = baseNames()[0];
      state.selectedSubmode = DEFAULT_SUBMODE;
      syncLayoutUiFromState();
      return;
    }

    // Has multiple submodes but no dedicated entry for current sub — delete the default submode layout.
    if (!confirm(`删除 ${base}:${DEFAULT_SUBMODE}（默认子模式）布局？`)) return;
    const v2 = state.layout[base];
    if (v2 && typeof v2 === "object" && !isRows(v2) && v2[DEFAULT_SUBMODE]) {
      delete v2[DEFAULT_SUBMODE];
    }
    state.selectedSubmode = submodeNames(base)[0] || DEFAULT_SUBMODE;
    syncLayoutUiFromState();
  }

  function addSubmodeWithName(submodeInput, sourceInput) {
    const base = state.selectedBase;
    const submode = String(submodeInput || "").trim();
    if (!submode) return false;
    const childName = submode.startsWith(LAYER_SUBMODE_PREFIX)
      ? submode.slice(LAYER_SUBMODE_PREFIX.length) : submode;
    if (!childName || childName.includes(":") || submode === DEFAULT_SUBMODE ||
        submode === META_KEY || isVariantSubLayoutKey(submode) || base === TEXT_EDITOR_LAYOUT_NAME) {
      setStatus("layout-add-status", base === TEXT_EDITOR_LAYOUT_NAME
        ? "文本编辑栏只使用默认排列，请新建独立布局。"
        : "名称不能为空、含冒号或使用保留名称。", "err");
      return false;
    }
    if (submodeNames(base).includes(submode)) {
      setStatus("layout-add-status", `${submodeDisplayName(submode)}已有专用布局`, "err");
      return false;
    }
    const copyNodeForSubWithName = el("layout-copy-source");
    const source = String(sourceInput || "").trim() || (copyNodeForSubWithName && copyNodeForSubWithName.value) || entryKey(state.selectedBase, state.selectedSubmode);
    const copiedRows = deepClone(getRowsByEntryKey(source));
    state.editingSplit = false;
    if (!state.layout[base]) state.layout[base] = deepClone(copiedRows);
    setRows(base, submode, copiedRows);
    state.selectedBase = base;
    state.selectedSubmode = submode;
    syncLayoutUiFromState();
    return true;
  }

  function deleteSubmode() {
    const subs = submodeNames(state.selectedBase);
    if (subs.length <= 1) return alert("当前布局只有一个子模式");
    if (!confirm(`删除子模式 ${state.selectedSubmode}？`)) return;
    deleteVariantRows(state.selectedBase, state.selectedSubmode);
    const v = state.layout[state.selectedBase];
    if (v && typeof v === "object" && !isRows(v)) delete v[state.selectedSubmode];
    state.selectedSubmode = submodeNames(state.selectedBase)[0] || DEFAULT_SUBMODE;
    syncLayoutUiFromState();
  }

  function syncLayoutJsonFromState() {
    if (layoutJsonDraft !== null) {
      setStatus("layout-json-status", "JSON 有未应用的修改；可视化操作只更新已应用布局。", "");
      return;
    }
    state.suppressLayoutJsonInput = true;
    setLayoutJsonText(`${prettyJson(state.layout)}\n`);
    state.suppressLayoutJsonInput = false;
    setStatus("layout-json-status", "JSON 已同步", "ok");
  }

  function getLayoutJsonText() {
    return state.layoutJsonEditor?.state.doc.toString() ?? el("layout-json").value;
  }

  function setLayoutJsonText(text) {
    const editor = state.layoutJsonEditor;
    if (editor) {
      editor.dispatch({
        changes: { from: 0, to: editor.state.doc.length, insert: text }
      });
      return;
    }
    el("layout-json").value = text;
  }

  function getLayoutKeyJsonText() {
    return state.layoutKeyJsonEditor?.state.doc.toString() ?? el("layout-key-json").value;
  }

  function setLayoutKeyJsonText(text) {
    const editor = state.layoutKeyJsonEditor;
    if (editor) {
      editor.dispatch({
        changes: { from: 0, to: editor.state.doc.length, insert: text }
      });
      return;
    }
    el("layout-key-json").value = text;
  }

  async function loadCodeMirrorModules() {
    if (!state.codeMirrorModulesPromise) {
      state.codeMirrorModulesPromise = Promise.all([
        import("/js/vendor/codemirror.bundle.mjs"),
        import("/js/vendor/lang-json.bundle.mjs"),
        import("/js/vendor/theme-one-dark.bundle.mjs")
      ]).then(([
        { EditorView, basicSetup },
        { json },
        { oneDark }
      ]) => ({ EditorView, basicSetup, json, oneDark }));
    }
    return state.codeMirrorModulesPromise;
  }

  function syncJsonEditorHeight() {
    const jsonCard = el("layout-json-card");
    if (!jsonCard) return;
    if (!jsonCard.open) {
      state.lastJsonCardHeight = 0;
      const editor = state.layoutJsonEditor;
      if (editor) {
        editor.dom.style.height = "";
        editor.dom.style.minHeight = "";
        editor.dom.style.maxHeight = "";
        editor.dom.style.width = "";
        const scroller = editor.dom.querySelector(".cm-scroller");
        if (scroller) {
          scroller.style.height = "";
          scroller.style.maxHeight = "";
          scroller.style.overflow = "";
        }

      } else {
        const textarea = el("layout-json");
        textarea.style.height = "";
        textarea.style.minHeight = "";
        textarea.style.maxHeight = "";
        textarea.style.width = "";
        textarea.style.overflow = "";
      }
      return;
    }
    const mainCard = document.getElementById("layout-main-column-card") || document.querySelector(".layout-main-column-card");
    let referenceCardHeight = Math.round(jsonCard.getBoundingClientRect().height || 0);
    if (mainCard) {
      const mainCardStyle = getComputedStyle(mainCard);
      const mainCardChrome =
        (Number.parseFloat(mainCardStyle.paddingTop || "0") || 0) +
        (Number.parseFloat(mainCardStyle.paddingBottom || "0") || 0) +
        (Number.parseFloat(mainCardStyle.borderTopWidth || "0") || 0) +
        (Number.parseFloat(mainCardStyle.borderBottomWidth || "0") || 0);
      const mainContent = mainCard.querySelector(".layout-main-column");
      const mainContentHeight = mainContent ? mainContent.scrollHeight : Math.max(0, mainCard.scrollHeight - mainCardChrome);
      referenceCardHeight = Math.max(0, Math.round(mainContentHeight + mainCardChrome));
      state.lastJsonCardHeight = referenceCardHeight;
    } else {
      state.lastJsonCardHeight = 0;
    }
    const summary = jsonCard.querySelector("summary");
    const status = jsonCard.querySelector(".status");
    const cardStyle = getComputedStyle(jsonCard);
    const cardVerticalPadding =
      (Number.parseFloat(cardStyle.paddingTop || "0") || 0) +
      (Number.parseFloat(cardStyle.paddingBottom || "0") || 0);
    const statusStyle = status ? getComputedStyle(status) : null;
    const statusVerticalMargin = statusStyle
      ? (Number.parseFloat(statusStyle.marginTop || "0") || 0) +
        (Number.parseFloat(statusStyle.marginBottom || "0") || 0)
      : 0;
    const editorHeight = Math.max(
      160,
      Math.floor(
        referenceCardHeight -
          cardVerticalPadding -
          (summary?.offsetHeight ?? 0) -
          (status?.offsetHeight ?? 0) -
          statusVerticalMargin -
          8
      )
    );
    const editor = state.layoutJsonEditor;
    if (editor) {
      editor.dom.style.height = `${editorHeight}px`;
      editor.dom.style.maxHeight = `${editorHeight}px`;
      editor.dom.style.minHeight = "0";
      editor.dom.style.width = "100%";
      const scroller = editor.dom.querySelector(".cm-scroller");
      if (scroller) {
        scroller.style.height = `${editorHeight}px`;
        scroller.style.maxHeight = `${editorHeight}px`;
        scroller.style.minHeight = "0";
        scroller.style.overflow = "auto";
      }
      editor.requestMeasure();
      return;
    }
    const textarea = el("layout-json");
    textarea.style.height = `${editorHeight}px`;
    textarea.style.maxHeight = `${editorHeight}px`;
    textarea.style.minHeight = "0";
    textarea.style.width = "100%";
    textarea.style.overflow = "auto";
  }

  function syncThemeJsonHeight() {
    if (state.activeTab !== "tab-theme") return;
    const jsonCard = el("theme-json-card");
    if (!jsonCard) return;
    if (!jsonCard.open) {
      return;
    }
    const mainCard = document.querySelector(".theme-main-card");
    let referenceCardHeight = Math.round(jsonCard.getBoundingClientRect().height || 0);
    if (mainCard) {
      const style = getComputedStyle(mainCard);
      const border =
        (Number.parseFloat(style.borderTopWidth || "0") || 0) +
        (Number.parseFloat(style.borderBottomWidth || "0") || 0);
      const scrollHeight = Math.round(mainCard.scrollHeight + border);
      const mainRectHeight = Math.round(mainCard.getBoundingClientRect().height || 0);
      referenceCardHeight = scrollHeight > 0 ? scrollHeight : (mainRectHeight > 0 ? mainRectHeight : referenceCardHeight);
      state.lastThemeJsonCardHeight = referenceCardHeight;
    }
    const summary = jsonCard.querySelector("summary");
    const status = el("theme-json-status");
    const toolbar = jsonCard.querySelector(".toolbar");
    const cardStyle = getComputedStyle(jsonCard);
    const cardVerticalPadding =
      (Number.parseFloat(cardStyle.paddingTop || "0") || 0) +
      (Number.parseFloat(cardStyle.paddingBottom || "0") || 0);
    const height = Math.max(
      200,
      Math.floor(
        referenceCardHeight -
        cardVerticalPadding -
        (summary?.offsetHeight || 0) -
        (status?.offsetHeight || 0) -
        (toolbar?.offsetHeight || 0) -
        24
      )
    );
    const editor = state.themeJsonEditor;
    if (editor) {
      editor.dom.style.height = `${height}px`;
      editor.dom.style.maxHeight = `${height}px`;
      editor.dom.style.minHeight = "0";
      editor.dom.style.width = "100%";
      const scroller = editor.dom.querySelector(".cm-scroller");
      if (scroller) {
        scroller.style.height = `${height}px`;
        scroller.style.maxHeight = `${height}px`;
        scroller.style.minHeight = "0";
        scroller.style.overflow = "auto";
      }
      editor.requestMeasure();
      return;
    }
    const textarea = el("theme-json");
    if (textarea) {
      textarea.style.height = `${height}px`;
      textarea.style.maxHeight = `${height}px`;
      textarea.style.minHeight = "0";
      textarea.style.width = "100%";
      textarea.style.overflow = "auto";
    }
  }

  function syncPopupJsonHeight() {
    if (state.activeTab !== "tab-popup") return;
    const jsonCard = el("popup-json-card");
    if (!jsonCard) return;
    if (!jsonCard.open) return;
    const mainCard = document.querySelector(".popup-main-card");
    let referenceCardHeight = Math.round(jsonCard.getBoundingClientRect().height || 0);
    if (mainCard) {
      const style = getComputedStyle(mainCard);
      const border =
        (Number.parseFloat(style.borderTopWidth || "0") || 0) +
        (Number.parseFloat(style.borderBottomWidth || "0") || 0);
      const scrollHeight = Math.round(mainCard.scrollHeight + border);
      const mainRectHeight = Math.round(mainCard.getBoundingClientRect().height || 0);
      referenceCardHeight = scrollHeight > 0 ? scrollHeight : (mainRectHeight > 0 ? mainRectHeight : referenceCardHeight);
      state.lastPopupJsonCardHeight = referenceCardHeight;
    }
    const summary = jsonCard.querySelector("summary");
    const status = el("popup-json-status");
    const toolbar = jsonCard.querySelector(".toolbar");
    const cardStyle = getComputedStyle(jsonCard);
    const cardVerticalPadding =
      (Number.parseFloat(cardStyle.paddingTop || "0") || 0) +
      (Number.parseFloat(cardStyle.paddingBottom || "0") || 0);
    const height = Math.max(
      200,
      Math.floor(
        referenceCardHeight -
        cardVerticalPadding -
        (summary?.offsetHeight || 0) -
        (status?.offsetHeight || 0) -
        (toolbar?.offsetHeight || 0) -
        24
      )
    );
    const editor = state.popupJsonEditor;
    if (editor) {
      editor.dom.style.height = `${height}px`;
      editor.dom.style.maxHeight = `${height}px`;
      editor.dom.style.minHeight = "0";
      editor.dom.style.width = "100%";
      const scroller = editor.dom.querySelector(".cm-scroller");
      if (scroller) {
        scroller.style.height = `${height}px`;
        scroller.style.maxHeight = `${height}px`;
        scroller.style.minHeight = "0";
        scroller.style.overflow = "auto";
      }
      editor.requestMeasure();
      return;
    }
    const textarea = el("popup-json");
    if (textarea) {
      textarea.style.height = `${height}px`;
      textarea.style.maxHeight = `${height}px`;
      textarea.style.minHeight = "0";
      textarea.style.width = "100%";
      textarea.style.overflow = "auto";
    }
  }

  function getThemeJsonText() {
    return state.themeJsonEditor?.state.doc.toString() ?? el("theme-json").value;
  }

  function setThemeJsonText(text) {
    const editor = state.themeJsonEditor;
    if (editor) {
      editor.dispatch({
        changes: { from: 0, to: editor.state.doc.length, insert: text }
      });
      return;
    }
    el("theme-json").value = text;
  }

  function setThemeJsonEditable(editable) {
    const textarea = el("theme-json");
    if (textarea) textarea.readOnly = !editable;
    const editor = state.themeJsonEditor;
    if (!editor) return;
    if (editor.contentDOM) {
      editor.contentDOM.contentEditable = editable ? "true" : "false";
      editor.contentDOM.setAttribute("aria-readonly", editable ? "false" : "true");
    }
    editor.dom.classList.toggle("cm-readonly", !editable);
  }

  function applyThemeJsonEditorInput() {
    if (state.suppressThemeJsonInput) return;
    scheduleJsonCheck("theme");
    const theme = currentThemeEntry();
    if (!theme || theme.builtin) {
      setStatus("theme-json-status", "内置主题不可直接编辑，请先复制为自定义主题", "err");
      return;
    }
    try {
      const parsed = JSON.parse(getThemeJsonText() || "{}");
      // Live editor documents already use the current schema; partial JSON may omit colors/version.
      const normalized = normalizeImportedThemePayload(parsed && typeof parsed === "object" && !Array.isArray(parsed)
        ? { version: APP_THEME_VERSION, ...parsed } : parsed);
      theme.colors = normalized.colors;
      theme.themeFields = normalized.themeFields;
      if (typeof parsed.name === "string" && parsed.name.trim()) {
        renameThemeAndSyncAssets(theme, parsed.name.trim());
      }
      if (typeof parsed.isDark === "boolean") theme.isDark = parsed.isDark;
      if (typeof parsed.backgroundImage === "string") {
        theme.backgroundImage = parsed.backgroundImage;
        theme.backgroundImageObject = null;
      } else if (parsed.backgroundImage && typeof parsed.backgroundImage === "object") {
        const bgSpec = normalizeThemeBackgroundImageObject(parsed.backgroundImage);
        theme.backgroundImageObject = bgSpec;
        theme.backgroundImage = resolveThemeAssetUrl(bgSpec);
      } else if (Object.prototype.hasOwnProperty.call(parsed, "backgroundImage") && parsed.backgroundImage === null) {
        theme.backgroundImageObject = null;
        theme.backgroundImage = "";
      }
      renderThemeList();
      renderThemeEditor();
      renderThemeSupplementPreview();
      syncLayoutUiFromState();
      setStatus("theme-json-status", "JSON 合法，已实时应用到当前主题", "ok");
    } catch (e) {
      setStatus("theme-json-status", `JSON 无效：${e.message}`, "err");
    }
  }

  function layoutJsonDraftKey() {
    return state.imeLayoutId ? `${LAYOUT_JSON_DRAFT_KEY}:${state.imeLayoutId}` : LAYOUT_JSON_DRAFT_KEY;
  }

  function persistLayoutJsonDraft() {
    try {
      const key = layoutJsonDraftKey();
      if (layoutJsonDraft === null) localStorage.removeItem(key);
      else localStorage.setItem(key, layoutJsonDraft);
    } catch (_) {
      setStatus("layout-json-status", "JSON 草稿无法缓存，请保持页面打开并复制备份。", "err");
    }
  }

  function restoreLayoutJsonDraft() {
    layoutJsonDraft = null;
    try { layoutJsonDraft = localStorage.getItem(layoutJsonDraftKey()); } catch (_) {}
    if (layoutJsonDraft === null) return;
    el("layout-json-card").open = true;
    state.suppressLayoutJsonInput = true;
    setLayoutJsonText(layoutJsonDraft);
    state.suppressLayoutJsonInput = false;
    setStatus("layout-json-status", "已恢复未应用的 JSON 草稿。", "");
  }

  function applyLayoutJsonEditorInput() {
    if (state.suppressLayoutJsonInput) return;
    const text = getLayoutJsonText();
    layoutJsonDraft = text === `${prettyJson(state.layout)}\n` ? null : text;
    persistLayoutJsonDraft();
    scheduleJsonCheck("layout");
    setStatus("layout-json-status", layoutJsonDraft === null ? "JSON 已同步" : "JSON 草稿未应用，点击“应用 JSON”更新布局。", "");
  }

  function commitLayoutJsonDraft() {
    try {
      const parsed = normalizeLayoutObject(JSON.parse(getLayoutJsonText()));
      layoutWorkspace?.clear();
      state.layout = parsed;
      layoutJsonDraft = null;
      persistLayoutJsonDraft();
      syncLayoutUiFromState();
      setStatus("layout-json-status", "JSON 已应用到布局", "ok");
      return true;
    } catch (e) {
      setStatus("layout-json-status", `JSON 错误：${e.message}`, "err");
      el("layout-json-card").open = true;
      return false;
    }
  }

  function setupLayoutJsonDraftActions() {
    el("layout-json").addEventListener("input", applyLayoutJsonEditorInput);
    el("layout-json-apply").addEventListener("click", commitLayoutJsonDraft);
    el("layout-json-revert").addEventListener("click", () => {
      layoutJsonDraft = null;
      persistLayoutJsonDraft();
      syncLayoutJsonFromState();
    });
    const dialog = el("workspace-json-dialog");
    let next = null;
    let bypass = false;
    const returnToJson = () => {
      dialog.close();
      el("layout-json-card").open = true;
      el("layout-json-card").scrollIntoView({ behavior: "smooth", block: "start" });
    };
    el("workspace-json-stay").addEventListener("click", returnToJson);
    const proceed = () => {
      dialog.close();
      bypass = true;
      try { next?.click(); } finally { bypass = false; }
    };
    el("workspace-json-current").addEventListener("click", proceed);
    el("workspace-json-apply").addEventListener("click", () => {
      if (commitLayoutJsonDraft()) proceed();
      else returnToJson();
    });
    ["layout-download-json", "layout-share-current", "layout-ime-save"].forEach(id => {
      el(id).addEventListener("click", event => {
        if (bypass || layoutJsonDraft === null) return;
        event.preventDefault(); event.stopImmediatePropagation();
        next = el(id);
        dialog.showModal();
      }, true);
    });
  }

  async function initLayoutJsonEditor() {
    if (state.layoutJsonEditor || state.layoutJsonEditorLoading) return;
    state.layoutJsonEditorLoading = true;
    const textarea = el("layout-json");
    try {
      const { EditorView, basicSetup, json, oneDark } = await loadCodeMirrorModules();
      const updateListener = EditorView.updateListener.of((update) => {
        if (update.docChanged) applyLayoutJsonEditorInput();
      });
      const editor = new EditorView({
        doc: textarea.value,
        extensions: [
          basicSetup,
          json(),
          oneDark,
          updateListener,
          EditorView.lineWrapping
        ]
      });
      textarea.classList.add("json-editor-fallback");
      textarea.after(editor.dom);
      state.layoutJsonEditor = editor;
      syncJsonEditorHeight();
    } catch (e) {
      console.warn("CodeMirror failed to load, using textarea fallback", e);
      syncJsonEditorHeight();
    } finally {
      state.layoutJsonEditorLoading = false;
    }
  }

  async function initThemeJsonEditor() {
    if (state.themeJsonEditor || state.themeJsonEditorLoading) return;
    state.themeJsonEditorLoading = true;
    const textarea = el("theme-json");
    textarea.addEventListener("input", applyThemeJsonEditorInput);
    try {
      const { EditorView, basicSetup, json, oneDark } = await loadCodeMirrorModules();
      const updateListener = EditorView.updateListener.of((update) => {
        if (update.docChanged) applyThemeJsonEditorInput();
      });
      const editor = new EditorView({
        doc: textarea.value,
        extensions: [
          basicSetup,
          json(),
          oneDark,
          updateListener,
          EditorView.lineWrapping
        ]
      });
      textarea.classList.add("json-editor-fallback");
      textarea.after(editor.dom);
      state.themeJsonEditor = editor;
      setThemeJsonEditable(isCurrentThemeEditable());
      syncThemeJsonHeight();
    } catch (e) {
      console.warn("CodeMirror failed to load, using textarea fallback", e);
      syncThemeJsonHeight();
    } finally {
      state.themeJsonEditorLoading = false;
    }
  }

  async function initPopupJsonEditor() {
    if (state.popupJsonEditor || state.popupJsonEditorLoading) return;
    state.popupJsonEditorLoading = true;
    const textarea = el("popup-json");
    textarea.addEventListener("input", applyPopupJsonEditorInput);
    try {
      const { EditorView, basicSetup, json, oneDark } = await loadCodeMirrorModules();
      const updateListener = EditorView.updateListener.of((update) => {
        if (update.docChanged) applyPopupJsonEditorInput();
      });
      const editor = new EditorView({
        doc: textarea.value,
        extensions: [
          basicSetup,
          json(),
          oneDark,
          updateListener,
          EditorView.lineWrapping
        ]
      });
      textarea.classList.add("json-editor-fallback");
      textarea.after(editor.dom);
      state.popupJsonEditor = editor;
      syncPopupJsonHeight();
    } catch (e) {
      console.warn("CodeMirror failed to load, using textarea fallback", e);
      syncPopupJsonHeight();
    } finally {
      state.popupJsonEditorLoading = false;
    }
  }

  async function initLayoutKeyJsonEditor() {
    if (state.layoutKeyJsonEditor || state.layoutKeyJsonEditorLoading) return;
    state.layoutKeyJsonEditorLoading = true;
    const textarea = el("layout-key-json");
    try {
      const { EditorView, basicSetup, json, oneDark } = await loadCodeMirrorModules();
      const editor = new EditorView({
        doc: textarea.value,
        extensions: [
          basicSetup,
          json(),
          oneDark,
          EditorView.lineWrapping
        ]
      });
      textarea.classList.add("json-editor-fallback");
      textarea.after(editor.dom);
      state.layoutKeyJsonEditor = editor;
    } catch (e) {
      console.warn("CodeMirror failed to load, using textarea fallback", e);
    } finally {
      state.layoutKeyJsonEditorLoading = false;
    }
  }

  function syncLayoutUiFromState(normalize = true) {
    try {
      if (normalize !== false) state.layout = normalizeLayoutObject(state.layout);
      ensureSelection();
      renderSelectors();
      renderLayoutEditor();
      renderImeLayoutControls();
      renderLayoutPreview();
      syncLayoutJsonFromState();
      updateQrUi();
      updateThemeQrUi();
      layoutWorkspace?.refresh();
    } catch (e) {
      setStatus("layout-json-status", `布局错误：${e.message}`, "err");
    }
  }

  function initLayoutTab() {
    initKeyboardSelectors();
    el("layout-height-override").addEventListener("change", (e) => {
      try {
        setHeightOverride(state.selectedBase, state.selectedSubmode, e.target.value);
        syncLayoutUiFromState();
      } catch (err) {
        alert(err.message);
        renderSelectors();
      }
    });
    el("layout-split-mode")?.addEventListener("change", (e) => {
      const on = !!e.target.checked;
      try {
        // 分体变体是可逆的编辑模式：首次启用时直接复制普通排列，避免
        // confirm() 在嵌入页面或自动化环境中被拦截后把状态回退为 false。
        const needsCopy = on && !hasVariantRows(state.selectedBase, state.selectedSubmode);
        if (needsCopy) {
          setVariantRows(
            state.selectedBase,
            state.selectedSubmode,
            deepClone(getRowsDockedRows(state.selectedBase, state.selectedSubmode))
          );
        }
        state.editingSplit = on;
        state.previewSplit = on;
         syncPreviewToolbarUi();
        ensureSelection();
        syncLayoutUiFromState();
        setStatus(
          "layout-json-status",
          on
            ? (needsCopy ? "已从普通排列创建分体布局并进入编辑" : "已进入分体布局编辑")
            : "已回到普通排列",
          "ok"
        );
      } catch (err) {
        // 复制或规范化失败时保持 UI 与内部状态一致，不留下半成品变体。
        state.editingSplit = false;
        state.previewSplit = false;
        e.target.checked = false;
        syncSplitModeCheckbox();
        setStatus("layout-json-status", `进入分体布局失败：${err.message}`, "err");
      }
    });
    const landscapeOverrideInput = el("layout-height-override-landscape");
    if (landscapeOverrideInput) {
      landscapeOverrideInput.addEventListener("change", (e) => {
        try {
          setHeightOverrideLandscape(state.selectedBase, state.selectedSubmode, e.target.value);
          syncLayoutUiFromState();
        } catch (err) {
          alert(err.message);
          renderSelectors();
        }
      });
    }
    el("layout-open-aux-bar").addEventListener("click", openAuxBarDialog);
    el("layout-aux-bar-position").addEventListener("change", updateAuxBarDialogFieldVisibility);
    const auxSizeRange = el("layout-aux-bar-size");
    auxSizeRange.addEventListener("input", () => {
      el("layout-aux-bar-size-value").textContent = `${auxSizeRange.value}%`;
    });
    el("layout-aux-bar-tab-count").addEventListener("input", (e) => {
      el("layout-aux-bar-tab-count-value").textContent = e.target.value;
    });
    el("layout-aux-bar-save").addEventListener("click", saveAuxBarDialog);
    el("layout-aux-bar-cancel").addEventListener("click", () => el("layout-aux-bar-dialog").close());
    el("layout-add-kind").addEventListener("change", syncAddDialogByKind);
    el("layout-add-dialog-save").addEventListener("click", () => {
      const kind = el("layout-add-kind").value;
      const name = el("layout-add-name").value;
      const source = el("layout-add-source").value;
      const ok = kind === "submode" || kind === "layer"
        ? addSubmodeWithName(kind === "layer" ? LAYER_SUBMODE_PREFIX + name.trim() : name, source)
        : addLayout(name, source);
      if (ok) el("layout-add-dialog").close();
    });
    el("layout-add-dialog-cancel").addEventListener("click", () => el("layout-add-dialog").close());
    el("layout-row-settings-save").addEventListener("click", saveLayoutRowSettings);
    el("layout-swipe-menu-origin").addEventListener("change", () => {
      el("layout-swipe-menu-swap").disabled = !["up", "down"].includes(el("layout-swipe-menu-origin").value);
    });
    el("layout-swipe-menu-swap").addEventListener("click", applySwipeMenu);
    el("layout-swipe-menu-close").addEventListener("click", () => el("layout-swipe-menu").close());
    el("layout-swipe-menu").addEventListener("close", () => { swipeMenuSession = null; });
    el("layout-key-swipe-menu").addEventListener("click", openFullKeySwipeMenu);
    el("layout-key-shared-letters").addEventListener("input", refreshSharedLettersHint);
    el("layout-row-settings-cancel").addEventListener("click", () => el("layout-row-settings-dialog").close());
    el("layout-row-settings-keep-together").addEventListener("change", () => {
      el("layout-row-settings-boundary").disabled = !!state.editingSplit && el("layout-row-settings-keep-together").checked;
    });
    el("layout-row-settings-dialog").addEventListener("close", () => { rowSettingsSession = null; });
    el("layout-open-gradient").addEventListener("click", openLayoutGradientDialog);
    el("layout-clear-colors").addEventListener("click", () => el("layout-clear-colors-dialog").showModal());
    el("layout-clear-colors-cancel").addEventListener("click", () => el("layout-clear-colors-dialog").close());
    el("layout-clear-colors-confirm").addEventListener("click", clearLayoutKeyColors);
    el("layout-gradient-anchor-add").addEventListener("click", addLayoutGradientAnchor);
    el("layout-gradient-cancel").addEventListener("click", () => el("layout-gradient-dialog").close());
    el("layout-gradient-apply").addEventListener("click", () => {
      try {
        applyLayoutGradientColors();
      } catch (err) {
        setStatus("layout-gradient-status", `应用失败：${err.message}`, "err");
      }
    });
    // layout-add-submode and layout-delete-submode controls removed from DOM; listeners omitted
    el("layout-reset").addEventListener("click", () => {
      state.layout = deepClone(state.initialLayout);
      state.layoutUppercaseLetters = state.initialLayoutUppercaseLetters;
      state.selectedBase = baseNames()[0] || "default";
      state.selectedSubmode = DEFAULT_SUBMODE;
      syncLayoutUiFromState();
    });
    el("layout-download-json").addEventListener("click", () => {
      downloadFile("TextKeyboardLayout.json", `${exportJsonOneKeyPerLine(normalizeLayoutObject(deepClone(state.layout)))}\n`);
    });
    el("layout-import-file").addEventListener("change", async (e) => {
      const file = e.target.files?.[0];
      if (!file) return;
      try {
        const target = state.imeLayoutId;
        const parsed = normalizeLayoutObject(JSON.parse(await file.text()));
        if (target !== state.imeLayoutId) throw new Error("当前键盘已切换，请重新选择导入文件");
        state.layout = parsed;
        state.selectedBase = baseNames()[0] || "default";
        state.selectedSubmode = DEFAULT_SUBMODE;
        syncLayoutUiFromState();
        setStatus("workspace-feedback", `已导入 ${file.name}`, "ok");
      } catch (err) {
        setStatus("layout-json-status", `导入失败：${err.message}`, "err");
        setStatus("workspace-feedback", `导入失败：${err.message}`, "err");
      } finally {
        e.target.value = "";
      }
    });
    if (typeof window.bindKeyEditorDialogEvents === "function") {
      window.bindKeyEditorDialogEvents({
        el,
        setStatus,
        keyDialogState,
        deleteKey,
        deleteAuxBarKey,
        updateDraftFromMainFields,
        updateKeyDialogFieldVisibility,
        saveLayoutKeyDialog,
        handleKeyDialogCancel,
        openDisplayTextDialog,
        openLabelsDialog,
        openMacroDialog,
        openColorsDialog,
        openComposeDialog,
        syncComposeMetaToParentDraft,
        clearComposeColorOverridesWhenInherited,
        refreshKeyDialogSummaries,
        clearComposeNested,
        openKeyJsonDialog,
        updateDisplayTextDialogVisibility,
        appendDisplayMapRow,
        saveDisplayTextDialog,
        saveLabelsDialog,
        saveMacroDialog,
        openMacroEventEditor,
        editGroupedSwipeLabel, refreshMacroSwipeGroups,
        addMacroEventStep,
        resetMacroStepDragState,
        saveMacroEventEditor,
        saveColorsDialog,
        saveKeyJsonDialog
      });
    } else {
      console.error("bindKeyEditorDialogEvents not loaded");
      setStatus("layout-json-status", "按键编辑模块加载失败，请刷新页面重试", "err");
    }
    const keyDialog = el("layout-key-dialog");
    if (keyDialog) {
      keyDialog.addEventListener("click", (ev) => {
        if (!state.layoutKeyDialogConsumeNextClick) return;
        state.layoutKeyDialogConsumeNextClick = false;
        ev.preventDefault();
        ev.stopPropagation();
      }, true);
      keyDialog.addEventListener("close", () => {
        state.layoutKeyDialogConsumeNextClick = false;
      });
    }
    const jsonCard = el("layout-json-card");
    if (jsonCard) {
      if (jsonCard.open) initLayoutJsonEditor();
      jsonCard.addEventListener("toggle", () => {
        if (!jsonCard.open) {
          syncJsonEditorHeight();
          return;
        }
        if (!state.layoutJsonEditor) {
          initLayoutJsonEditor().then(() => requestAnimationFrame(syncJsonEditorHeight));
        } else {
          requestAnimationFrame(syncJsonEditorHeight);
        }
      });
    }
    syncLayoutUiFromState();
  }

  function handlePrimaryAddLayout() {
    const sourceSelect = el("layout-add-source");
    const entries = allEntryKeys();
    sourceSelect.innerHTML = entries.map((k) => `<option value="${escapeAttr(k)}">${escapeHtml(entryDisplayName(k))}</option>`).join("");
    const csNode = el("layout-copy-source");
    sourceSelect.value = (csNode && csNode.value) || entryKey(state.selectedBase, state.selectedSubmode);
    el("layout-add-kind").value = "layout";
    el("layout-add-name").value = "";
    // text_editor 快捷入口：下拉下方提示用户可直接建 text_editor（app 侧同样是普通布局名）
    syncAddDialogByKind();
    setStatus("layout-add-status", "", "");
    el("layout-add-dialog").showModal();
  }

  function syncAddDialogByKind() {
    const kind = el("layout-add-kind").value;
    const isSubmode = kind === "submode";
    const isLayer = kind === "layer";
    const nameLabel = el("layout-add-name-label");
    const nameInput = el("layout-add-name");
    const sourceRow = el("layout-add-source-row");
    const prefixPreview = el("layout-add-prefix-preview");
    if (nameLabel) nameLabel.textContent = isLayer ? "层名称" : isSubmode ? "方案子布局名称" : "布局名称";
    if (nameInput) {
      nameInput.placeholder = isLayer ? "例如：数字、符号" : isSubmode ? "例如：wanxiang_t9" : "例如：rime、text_editor";
    }
    if (sourceRow) sourceRow.hidden = false;
    if (prefixPreview) {
      if (isSubmode || isLayer) {
        prefixPreview.hidden = false;
        prefixPreview.textContent = isLayer
          ? `创建 ${state.selectedBase} 的独立层。命名为“数字”时，输入法可自动用于数字输入框；用切层宏进入或返回。`
          : `创建 ${state.selectedBase} 的方案专用排列，名称请填写方案 ID 或方案显示名。`;
      } else {
        prefixPreview.hidden = true;
        prefixPreview.textContent = "";
      }
    }
    setStatus("layout-add-status", "", "");
  }

  function handlePrimaryDeleteLayout() {
    if (state.selectedBase === TEXT_EDITOR_LAYOUT_NAME) state.editingSplit = false;
    if (state.editingSplit && state.selectedBase !== TEXT_EDITOR_LAYOUT_NAME) {
      deleteLayout();
      return;
    }
    if (state.selectedSubmode !== DEFAULT_SUBMODE) {
      deleteSubmode();
      return;
    }
    deleteLayout();
  }

  function buildCrc32Table() {
    const table = new Uint32Array(256);
    for (let n = 0; n < 256; n++) {
      let c = n;
      for (let k = 0; k < 8; k++) c = (c & 1) ? (0xedb88320 ^ (c >>> 1)) : (c >>> 1);
      table[n] = c >>> 0;
    }
    return table;
  }

  function crc32(bytes) {
    let c = 0xffffffff;
    for (let i = 0; i < bytes.length; i++) c = crcTable[(c ^ bytes[i]) & 0xff] ^ (c >>> 8);
    return (c ^ 0xffffffff) >>> 0;
  }

  function bytesToBase64Url(bytes) {
    let binary = "";
    const step = 0x8000;
    for (let i = 0; i < bytes.length; i += step) {
      binary += String.fromCharCode.apply(null, bytes.subarray(i, i + step));
    }
    return btoa(binary).replace(/\+/g, "-").replace(/\//g, "_").replace(/=+$/g, "");
  }

  function base64UrlToBytes(text) {
    const b64 = text.replace(/-/g, "+").replace(/_/g, "/").padEnd(Math.ceil(text.length / 4) * 4, "=");
    const bin = atob(b64);
    const out = new Uint8Array(bin.length);
    for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
    return out;
  }

  function textToBase64Url(str) {
    return bytesToBase64Url(new TextEncoder().encode(str));
  }

  function randomHex(len) {
    const bytes = new Uint8Array(Math.ceil(len / 2));
    crypto.getRandomValues(bytes);
    return Array.from(bytes).map((x) => x.toString(16).padStart(2, "0")).join("").slice(0, len);
  }

  function buildTransferId(type, profile) {
    const base = `${type.toUpperCase()}${randomHex(11)}`;
    const p = (profile || "").trim();
    return p ? `${base}~${textToBase64Url(p)}` : base;
  }

  async function ensureWasm() {
    if (window.EditorLibraries) await window.EditorLibraries.ensure(["lzma", "qrgen"]);
    if (state.wasmReady) return;
    if (!window.lzma_wasm || typeof window.lzma_wasm.initWasm !== "function") {
      throw new Error("LZMA-Wasm 未加载");
    }
    if (!state.wasmInitPromise) {
      state.wasmInitPromise = window.lzma_wasm.initWasm()
        .then(() => {
          state.wasmReady = true;
        })
        .catch((err) => {
          state.wasmReady = false;
          state.wasmInitPromise = null;
          throw err;
        });
    }
    await state.wasmInitPromise;
  }

  function compressQrPayload(raw) {
    if (!window.lzma_wasm || typeof window.lzma_wasm.compress !== "function") {
      throw new Error("LZMA-Wasm 压缩器未加载");
    }
    const levels = [9, 6, 3, 1];
    let lastError = null;
    for (const level of levels) {
      try {
        const compressed = window.lzma_wasm.compress(raw, { format: "xz", level });
        if (!compressed || typeof compressed.length !== "number") {
          throw new Error("LZMA-Wasm 返回了无效压缩结果");
        }
        return compressed instanceof Uint8Array ? compressed : new Uint8Array(compressed);
      } catch (e) {
        lastError = e;
      }
    }
    const detail = lastError && lastError.message ? `：${lastError.message}` : "";
    throw new Error(`二维码数据压缩失败${detail}`);
  }

  async function encodeJsonToChunks(rawJson, profile, transferType = TRANSFER_TYPE_LAYOUT) {
    await ensureWasm();
    // 去除非必要空白字符再压缩
    let minifiedJson = rawJson;
    try {
      minifiedJson = JSON.stringify(JSON.parse(rawJson));
    } catch {}
    const raw = new TextEncoder().encode(minifiedJson);
    const compressed = compressQrPayload(raw);
    const crc = crc32(compressed);
    const transferId = buildTransferId(transferType, profile);
    // 限制每片最大不超过 MAX_CHUNK_BYTES，且尽量均匀分配
    const maxBytes = MAX_CHUNK_BYTES;
    let total = Math.ceil(compressed.length / maxBytes) || 1;
    // 使每片尽量均匀，且每片不超过 maxBytes
    let chunkSize = Math.ceil(compressed.length / total);
    if (chunkSize > maxBytes) chunkSize = maxBytes;
    const chunks = [];
    for (let i = 0; i < total; i++) {
      const start = i * chunkSize;
      const end = Math.min(start + chunkSize, compressed.length);
      chunks.push(`${MAGIC}|${transferId}|${i + 1}/${total}|${crc}|${bytesToBase64Url(compressed.slice(start, end))}`);
    }
    return { transferId, total, chunks };
  }

  function currentLayoutQrPayload() {
    const profile = (el("layout-profile").value || "").trim() || null;
    return {
      profile,
      json: `${prettyJson(normalizeLayoutObject(deepClone(state.layout)))}\n`
    };
  }

  async function generateLayoutQrBundle() {
    const payload = currentLayoutQrPayload();
    const bundle = await encodeJsonToChunks(payload.json, payload.profile, TRANSFER_TYPE_LAYOUT);
    return { ...bundle, profile: payload.profile };
  }

  function currentThemeQrPayload() {
    const theme = currentThemeEntry();
    if (themeHasResources(theme)) throw new Error("此主题含图片或集合包资源，请通过分享主题导出完整 ZIP");
    const themeJson = buildAppThemeDefinition(theme);
    const payload = {
      schema: "f5a-theme-qr-v1",
      theme: JSON.stringify(themeJson)
    };
    return { json: `${prettyJson(payload)}\n` };
  }

  async function generateThemeQrBundle() {
    const payload = currentThemeQrPayload();
    return await encodeJsonToChunks(payload.json, null, TRANSFER_TYPE_THEME);
  }

  function currentPopupQrPayload() {
    return { json: `${prettyJson(serializePopupEntries())}\n` };
  }

  async function generatePopupQrBundle() {
    const payload = currentPopupQrPayload();
    return await encodeJsonToChunks(payload.json, null, TRANSFER_TYPE_POPUP);
  }

  function displayProfile(profile) {
    return (profile || "").trim() || "default";
  }

  function extractProfileFromTransferId(transferId) {
    const idx = String(transferId || "").indexOf("~");
    if (idx < 0 || idx >= transferId.length - 1) return "";
    const encoded = transferId.slice(idx + 1);
    try {
      return new TextDecoder().decode(base64UrlToBytes(encoded)).trim();
    } catch (_) {
      return "";
    }
  }

  function buildChunkLabels(bundle, profile, transferType = TRANSFER_TYPE_LAYOUT) {
    const label = transferType === TRANSFER_TYPE_THEME
      ? "Theme"
      : transferType === TRANSFER_TYPE_POPUP
        ? "Popup"
        : transferType === TRANSFER_TYPE_ICON_THEME
          ? "IconTheme"
          : "Layout";
    const profilePart = transferType === TRANSFER_TYPE_LAYOUT ? ` · ${displayProfile(profile)}` : "";
    return bundle.chunks.map((_, i) => `${label}${profilePart} · Chunk ${i + 1}/${bundle.total} · ${bundle.transferId}`);
  }

  function makeQrCanvas(content, size) {
    const sourceSize = Math.max(size * 2, 1200);
    // qrcode-generator (MIT) renders the same plain black-on-white module grid.
    // Use its UTF-8 byte mode so non-ASCII content encodes like before.
    qrcode.stringToBytes = qrcode.stringToBytesFuncs["UTF-8"];
    const qr = qrcode(0, "M");
    qr.addData(content);
    qr.make();
    const moduleCount = qr.getModuleCount();
    const cellSize = Math.max(1, Math.floor(sourceSize / moduleCount));
    const qrSize = cellSize * moduleCount;
    const offset = Math.floor((sourceSize - qrSize) / 2);
    const canvas = document.createElement("canvas");
    canvas.width = sourceSize;
    canvas.height = sourceSize;
    const ctx = canvas.getContext("2d");
    ctx.fillStyle = "#ffffff";
    ctx.fillRect(0, 0, sourceSize, sourceSize);
    ctx.fillStyle = "#000000";
    for (let row = 0; row < moduleCount; row += 1) {
      for (let col = 0; col < moduleCount; col += 1) {
        if (qr.isDark(row, col)) {
          ctx.fillRect(offset + col * cellSize, offset + row * cellSize, cellSize, cellSize);
        }
      }
    }
    return cropQrCanvasToFill(canvas, size);
  }

  function cropQrCanvasToFill(source, targetSize) {
    const srcCtx = source.getContext("2d", { willReadFrequently: true });
    const image = srcCtx.getImageData(0, 0, source.width, source.height);
    const data = image.data;
    let minX = source.width;
    let minY = source.height;
    let maxX = -1;
    let maxY = -1;
    for (let y = 0; y < source.height; y++) {
      for (let x = 0; x < source.width; x++) {
        const offset = (y * source.width + x) * 4;
        if (data[offset + 3] > 0 && (data[offset] < 250 || data[offset + 1] < 250 || data[offset + 2] < 250)) {
          minX = Math.min(minX, x);
          minY = Math.min(minY, y);
          maxX = Math.max(maxX, x);
          maxY = Math.max(maxY, y);
        }
      }
    }

    const out = document.createElement("canvas");
    out.width = targetSize;
    out.height = targetSize;
    const outCtx = out.getContext("2d");
    outCtx.imageSmoothingEnabled = false;
    outCtx.fillStyle = "#ffffff";
    outCtx.fillRect(0, 0, targetSize, targetSize);

    if (maxX < minX || maxY < minY) return out;
    const quietZone = Math.max(8, Math.round(targetSize * 0.025));
    const cropWidth = maxX - minX + 1;
    const cropHeight = maxY - minY + 1;
    const cropSize = Math.max(cropWidth, cropHeight);
    const centerX = (minX + maxX) / 2;
    const centerY = (minY + maxY) / 2;
    const cropX = Math.max(0, Math.min(source.width - cropSize, Math.round(centerX - cropSize / 2)));
    const cropY = Math.max(0, Math.min(source.height - cropSize, Math.round(centerY - cropSize / 2)));
    const drawSize = targetSize - quietZone * 2;
    outCtx.drawImage(source, cropX, cropY, cropSize, cropSize, quietZone, quietZone, drawSize, drawSize);
    return out;
  }

  function drawRoundRect(ctx, x, y, w, h, r) {
    const radius = Math.min(r, w / 2, h / 2);
    ctx.beginPath();
    ctx.moveTo(x + radius, y);
    ctx.lineTo(x + w - radius, y);
    ctx.quadraticCurveTo(x + w, y, x + w, y + radius);
    ctx.lineTo(x + w, y + h - radius);
    ctx.quadraticCurveTo(x + w, y + h, x + w - radius, y + h);
    ctx.lineTo(x + radius, y + h);
    ctx.quadraticCurveTo(x, y + h, x, y + h - radius);
    ctx.lineTo(x, y + radius);
    ctx.quadraticCurveTo(x, y, x + radius, y);
    ctx.closePath();
  }

  function drawCenteredText(ctx, text, x, y, width, height, fontSize, color, weight = 600, minSize = 7, paddingScale = 1) {
    const value = String(text || "");
    ctx.fillStyle = color;
    ctx.textAlign = "center";
    ctx.textBaseline = "middle";
    let size = Math.min(fontSize, Math.max(minSize, Math.floor(width * 0.42)), Math.max(1, height - 4 * paddingScale));
    ctx.font = `${weight} ${size}px -apple-system, BlinkMacSystemFont, "Segoe UI", Arial, sans-serif`;
    while (size > minSize && ctx.measureText(value).width > width - 8 * paddingScale) {
      size -= 1;
      ctx.font = `${weight} ${size}px -apple-system, BlinkMacSystemFont, "Segoe UI", Arial, sans-serif`;
    }
    ctx.fillText(value, x + width / 2, y + height / 2);
  }

  function drawRightTopText(ctx, text, x, y, width, fontSize, color, weight = 500, minSize = 6, paddingScale = 1) {
    const value = String(text || "");
    if (!value) return;
    ctx.fillStyle = color;
    ctx.textAlign = "right";
    ctx.textBaseline = "top";
    let size = Math.min(fontSize, Math.max(minSize, Math.floor(width * 0.18)));
    ctx.font = `${weight} ${size}px -apple-system, BlinkMacSystemFont, "Segoe UI", Arial, sans-serif`;
    while (size > minSize && ctx.measureText(value).width > width - 8 * paddingScale) {
      size -= 1;
      ctx.font = `${weight} ${size}px -apple-system, BlinkMacSystemFont, "Segoe UI", Arial, sans-serif`;
    }
    ctx.fillText(value, x + width - 6 * paddingScale, y + 4 * paddingScale);
  }

  function loadImageForCanvas(url) {
    return new Promise((resolve, reject) => {
      if (!url) {
        resolve(null);
        return;
      }
      const img = new Image();
      img.onload = () => {
        state.themeImageMetaByUrl.set(url, {
          width: Number(img.naturalWidth || img.width || 0),
          height: Number(img.naturalHeight || img.height || 0)
        });
        requestAnimationFrame(() => {
          renderThemeList();
          renderThemeBackgroundEditor();
          applyPreviewThemeSurface();
        });
        resolve(img);
      };
      img.onerror = () => reject(new Error("主题背景图加载失败"));
      img.src = url;
    });
  }

  function drawCoverImage(ctx, image, width, height, rotation = 0) {
    const iw = Number(image?.naturalWidth || image?.width || 0);
    const ih = Number(image?.naturalHeight || image?.height || 0);
    if (!iw || !ih) return;
    const normalizedRotation = normalizeThemeBackgroundRotation(rotation);
    const rotated = normalizedRotation === 90 || normalizedRotation === 270;
    const sourceW = rotated ? ih : iw;
    const sourceH = rotated ? iw : ih;
    const scale = Math.max(width / sourceW, height / sourceH);
    const dw = iw * scale;
    const dh = ih * scale;
    ctx.save();
    ctx.translate(width / 2, height / 2);
    ctx.rotate((normalizedRotation * Math.PI) / 180);
    ctx.drawImage(image, -dw / 2, -dh / 2, dw, dh);
    ctx.restore();
  }

  function applyCanvasBackgroundImageAdjustments(ctx, width, height, spec) {
    const brightness = themeBackgroundBrightness(spec);
    if (brightness < 100) {
      ctx.fillStyle = `rgba(0, 0, 0, ${(100 - brightness) / 100})`;
      ctx.fillRect(0, 0, width, height);
    }
    const blur = themeBackgroundBlurRadius(spec);
    if (blur > 0) {
      ctx.fillStyle = `rgba(255, 255, 255, ${Math.min(0.18, blur / 160)})`;
      ctx.fillRect(0, 0, width, height);
    }
  }

  function canvasPreviewKeyIcon(key, geometry) {
    const spec = keyFaceSpec(key);
    if (spec) return { kind: "key-face", shape: spec.kind, sources: spec.slots.map(iconThemeValueForSlot),
      geometry, wide: previewWideKeyIcons, iconScale: iconThemeScaleForSlot(spec.slots[0]),
      isLetter: spec.slots.length > 1 || iconThemeLetterSlots.includes(spec.slots[0]) };
    const slot = effectiveIconSlotOf(key);
    const raw = iconThemeValueForSlot(slot);
    if (raw) {
      const scale = iconThemeScaleForSlot(slot);
      if (isLocalIconRef(raw)) return { kind: "url", value: raw, scale };
      if (isFileIconRef(raw)) {
        const themeName = currentIconThemeEntry()?.name || "";
        const cached = iconThemePreviewCache.get(iconPreviewCacheKey(themeName, slot, raw));
        return cached ? { kind: "url", value: cached, scale } : null;
      }
      if (isInlineXmlDrawableValue(raw)) return { kind: "svg", value: vectorDrawableToSvg(raw), scale };
      if (isInlineSvgValue(raw)) return { kind: "svg", value: raw, scale };
      return { kind: "text", value: raw };
    }
    const fallback = PREVIEW_SPECIAL_KEY_ICONS[key.type] ||
      (key.type === "LanguageKey" || key.type === "MiniSpaceKey" ? DEFAULT_ICON_SVGS[slot] : null);
    return fallback ? { kind: "svg", value: fallback } : null;
  }

  async function drawCanvasPreviewIcon(ctx, icon, x, y, width, height, size, foreground, cache) {
    if (icon?.kind === "key-face") {
      const face = Object.hasOwn(icon, "preparedFace") ? icon.preparedFace
        : await prepareKeyFace(icon.shape, icon.sources, icon.geometry, foreground, icon.wide, null, icon.iconScale, icon.isLetter);
      if (!face) return false;
      const unit = icon.geometry.unit;
      paintKeyFace(ctx, face, x + (width - face.width * unit) / 2, y + (height - face.height * unit) / 2, unit);
      return true;
    }
    if (!icon?.value) return false;
    if (icon.kind === "text") {
      drawCenteredText(ctx, icon.value, x, y, width, height, size, foreground, 600, 7);
      return true;
    }
    if (Number.isFinite(icon.scale)) size *= icon.scale;
    let url = icon.value;
    if (icon.kind === "svg") {
      let svg = icon.value;
      if (!/xmlns\s*=/.test(svg)) svg = svg.replace(/<svg/i, '<svg xmlns="http://www.w3.org/2000/svg"');
      if (!window.F5aToolbarPreview || window.F5aToolbarPreview.iconTintable(svg)) {
        svg = svg.replace(/currentColor/gi, foreground);
        if (!/\bfill\s*=/.test(svg)) svg = svg.replace(/<svg/i, `<svg fill="${foreground}"`);
      }
      url = `data:image/svg+xml;charset=utf-8,${encodeURIComponent(svg)}`;
    }
    try {
      if (!cache.has(url)) cache.set(url, new Promise((resolve, reject) => {
        const image = new Image();
        image.onload = () => resolve(image);
        image.onerror = () => reject(new Error("预览图标加载失败"));
        image.src = url;
      }));
      const image = await cache.get(url);
      const side = Math.max(1, Math.min(size, width, height));
      ctx.drawImage(image, x + (width - side) / 2, y + (height - side) / 2, side, side);
      return true;
    } catch (_) { return false; }
  }

  function resolveCanvasPreviewGeometry(targetWidth) {
    const landscape = resolvePreviewLandscape();
    const metrics = resolvePreviewMetrics(landscape);
    const padding = LONG_IMAGE_PREVIEW_PADDING;
    const width = Math.min(landscape ? LIVE_PREVIEW_SPLIT_MAX_WIDTH : LONG_IMAGE_PREVIEW_KEYBOARD_MAX_WIDTH,
      Math.max(1, targetWidth - padding * 2));
    const scale = width / metrics.maxWidth;
    const cfg = deepClone(state.themeAppSync);
    const split = state.selectedBase !== TEXT_EDITOR_LAYOUT_NAME && !!state.previewSplit;
    const sourceRows = split && !state.editingSplit
      ? getVariantRows(state.selectedBase, state.selectedSubmode) || getRowsDockedRows(state.selectedBase, state.selectedSubmode)
      : getRows();
    const rows = deepClone(sourceRows);
    const contentHeight = resolvePreviewContentHeight(rows, resolvePreviewHeightScale(metrics, landscape), width, metrics);
    const auxConfig = getAuxBarConfig();
    const auxKeys = deepClone(getAuxBarKeys());
    const gap = Math.min(0.6, Math.max(0.05, Number(cfg.splitGapPercent) / 100 || 0.2));
    const aux = resolveAuxBarPreviewGeometry(auxConfig, split, gap, contentHeight, scale);
    const verticalAux = auxConfig?.position === "left" || auxConfig?.position === "right";
    const auxWidth = verticalAux ? width * aux.sizePercent / 100 : width;
    const mainWidth = verticalAux ? width - auxWidth : width;
    const canvasX = (targetWidth - width) / 2;
    const toolbarHeight = state.previewKbToolbar !== false ? metrics.topBarHeight * scale : 0;
    const aboveHeight = auxConfig?.position === "above_preedit" ? 40 * scale : 0;
    const contentY = padding + toolbarHeight + aboveHeight;
    const mainX = canvasX + (auxConfig?.position === "left" ? auxWidth : 0);
    const mainY = contentY + (auxConfig?.position === "top" ? aux.height : 0);
    const hGap = Math.max(0, Number(cfg.keyHGap) || 0) * scale;
    const vGap = Math.max(0, Number(cfg.keyVGap) || 0) * scale;
    const keys = [];
    const themeKeyGroup = ({ Number: "number", NumberRow: "number-row", ExpandedCandidate: "candidate-navigation" })[state.selectedBase] || "text";
    const addCell = (sourceKey, slotX, slotY, slotWidth, slotHeight, auxiliary = false, address = "", extra = {}) => {
      const { key, appearanceKey } = resolvePreviewKey(sourceKey);
      const keyH = effectivePreviewKeyHeight(slotHeight, vGap);
      const action = appearanceKey.type === "ReturnKey" || appearanceKey.type === "LayoutSwitchKey" || appearanceKey.type === "LayerSwitchKey";
      const nativeLayout = resolvePreviewAltTextLayout(key, cfg.punctPos || "bottom", keyH, scale, appearanceKey);
      keys.push({ key: deepClone(key), appearanceKey: deepClone(appearanceKey), themeKeyAddress: address,
        placeholder: sourceKey.type === "PlaceholderKey", auxiliary,
        keyX: slotX + hGap, keyY: slotY + vGap, keyW: Math.max(1, slotWidth - hGap * 2), keyH,
        colors: resolvePreviewColorsForKey(appearanceKey), main: previewTitleFromObj(key), alt: keySubText(key),
        fontSize: previewMainFontMaxForKey(appearanceKey) * scale, icon: canvasPreviewKeyIcon(key,
          keyFaceGeometry(slotWidth - 2 * (key.type === "SpaceKey" && !cfg.borderEnabled ? Math.max(hGap, 10 * scale) : hGap),
            slotHeight, scale, keyFaceDensity())),
        punctPlacement: nativeLayout.mode, nativeLayout, labelHPadding: hGap,
        pill: cfg.borderEnabled ? !!cfg.gboardStyle && action
          : appearanceKey.type === "ReturnKey" || (!!cfg.gboardStyle && action),
        ...extra
      });
    };
    const percents = resolveRowHeightPercents(rows);
    let rowY = mainY;
    rows.forEach((row, rowIndex) => {
      const rowHeight = Math.max(1, Math.round(aux.mainHeight * percents[rowIndex] / 100));
      const workRow = split ? duplicateMiddleKeyForPreview(row) : row;
      const splitLayout = split ? resolveSplitRowLayout(workRow, gap, cfg.splitAlignHalves !== false, aux.keyAreaScale) : null;
      const widths = splitLayout ? splitLayout.widths : resolveRegularRowWidths(workRow);
      const side = metrics.sidePadding * scale;
      const availableWidth = Math.max(1, mainWidth - side * 2);
      const total = widths.reduce((sum, value) => sum + value, 0) + (splitLayout?.gapFracRendered || 0);
      let rowX = mainX + side + availableWidth * (1 - total) / 2;
      workRow.forEach((key, index) => {
        const slotWidth = availableWidth * widths[index];
        const sourceIndex = Number.isInteger(key.__dupOf) ? key.__dupOf : row.indexOf(key);
        addCell(key, rowX, rowY, slotWidth, rowHeight, false, `${themeKeyGroup}/${rowIndex + 1}/${sourceIndex + 1}`);
        rowX += slotWidth;
        if (splitLayout?.gapAfter === index) rowX += availableWidth * splitLayout.gapFracRendered;
      });
      rowY += rowHeight;
    });
    if (auxConfig) {
      if (verticalAux) {
        const auxX = auxConfig.position === "left" ? canvasX : canvasX + mainWidth;
        const model = resolveVerticalAuxBarPreview(auxConfig, auxKeys, rows.length, contentHeight);
        if (state.previewComposing) {
          const clipRect = { x: auxX, y: contentY, width: auxWidth, height: model.viewportHeight };
          model.tabs.forEach((text, index) => {
            const offsetY = index * model.tabHeight;
            if (offsetY >= model.viewportHeight) return;
            // 示例音节没有原配置键地址；保留自然项高度，由画布裁掉最后一项溢出。
            addCell({ type: "MacroKey", label: text, displayText: text }, auxX, contentY + offsetY,
              auxWidth, model.tabHeight, true, "", { auxSourceIndex: null, auxTabIndex: index, clipRect, icon: null });
          });
          if (model.pinnedPercent > 0) {
            const slotHeight = contentHeight * model.pinnedPercent / 100;
            const sourceIndex = model.lastIndex;
            addCell(model.keys[sourceIndex], auxX, contentY + contentHeight - slotHeight, auxWidth, slotHeight,
              true, `${themeKeyGroup}/aux/${sourceIndex + 1}`, { auxSourceIndex: sourceIndex });
          }
        } else {
          let auxY = contentY;
          model.keys.forEach((key, sourceIndex) => {
            const slotHeight = contentHeight * model.heightPercents[sourceIndex] / 100;
            addCell(key, auxX, auxY, auxWidth, slotHeight, true,
              `${themeKeyGroup}/aux/${sourceIndex + 1}`, { auxSourceIndex: sourceIndex });
            auxY += slotHeight;
          });
        }
      } else {
        const auxY = auxConfig.position === "top" ? contentY : auxConfig.position === "above_preedit"
          ? padding + toolbarHeight : contentY + aux.mainHeight;
        const slotHeight = auxConfig.position === "above_preedit" ? aboveHeight : aux.height;
        auxKeys.forEach((key, sourceIndex) => addCell(key, canvasX + width * sourceIndex / auxKeys.length, auxY,
          width / auxKeys.length, slotHeight, true, `${themeKeyGroup}/aux/${sourceIndex + 1}`, { auxSourceIndex: sourceIndex }));
      }
    }
    const notice = state.selectedBase === TEXT_EDITOR_LAYOUT_NAME ? "文本编辑栏示意：分享图不包含光标触控板"
      : state.activeTab === "tab-symbols" ? "分享图展示布局；符号面板请在网页预览中查看"
      : auxConfig?.position === "above_preedit" ? "上方辅助栏为位置示意，候选标签由输入法提供"
      : state.previewKbToolbarStatus ? "分享图展示键盘布局，状态区面板请在网页预览中查看" : "";
    const noticeHeight = notice ? 24 * scale : 0;
    const TB = window.F5aToolbarPreview;
    const toolbar = toolbarHeight && TB ? { metrics: TB.metricsFor(scale, toolbarHeight), colors: resolveToolbarPreviewColors(),
      buttons: [toolbarPreviewEdgeButton("toggle"), ...(toolbarPreviewButtons() || TB.KAWAII_BUTTONS), toolbarPreviewEdgeButton("hide")]
        .map(button => ({ ...button, active: resolveToolbarPreviewState().activeIds.includes(button.id), icon: toolbarPreviewIconFor(button) })) } : null;
    return { keys, scale, contentHeight, mainHeight: aux.mainHeight, width, toolbarHeight, canvasX, padding,
      height: Math.max(1, padding * 2 + toolbarHeight + aboveHeight + contentHeight + metrics.bottomPadding * scale + noticeHeight),
      keyRadius: (Number(cfg.keyRadius) || 0) * scale, borderEnabled: !!cfg.borderEnabled, borderOutline: !!cfg.borderOutline,
      notice, noticeHeight, toolbar };
  }

  async function drawCanvasPreviewToolbar(ctx, geometry, imageCache, theme) {
    const toolbar = geometry.toolbar;
    if (!toolbar) return;
    const { metrics: m, colors, buttons } = toolbar;
    const x = geometry.canvasX;
    const y = geometry.padding;
    const surfaceApi = window.F5aThemeSurfacePreview;
    await paintThemePreviewCanvas(ctx, theme, surfaceApi?.resolveSurfaceSpec(theme?.themeFields, "BAR"),
      { x, y, width: geometry.width, height: geometry.toolbarHeight, scale: geometry.scale }, () => {
        if (!geometry.borderEnabled) {
          ctx.fillStyle = colors.bar;
          ctx.fillRect(x, y, geometry.width, geometry.toolbarHeight);
        }
      });
    const groupX = x + m.margin + m.footprint + m.gap;
    const groupWidth = Math.max(1, geometry.width - 2 * (m.margin + m.footprint + m.gap));
    for (let index = 0; index < buttons.length; index++) {
      const edge = index === 0 || index === buttons.length - 1;
      const slotWidth = edge ? m.footprint : groupWidth / Math.max(1, buttons.length - 2);
      const slotX = index === 0 ? x + m.margin : index === buttons.length - 1
        ? x + geometry.width - m.margin - m.footprint : groupX + (index - 1) * slotWidth;
      ctx.save();
      ctx.beginPath();
      ctx.rect(slotX, y, slotWidth, geometry.toolbarHeight);
      ctx.clip();
      const button = buttons[index];
      const foreground = button.active && button.icon?.kind !== "text" ? colors.active : colors.icon;
      await paintThemePreviewCanvas(ctx, theme, surfaceApi?.resolveSurfaceSpec(theme?.themeFields, "TOOL"),
        { x: slotX, y, width: slotWidth, height: geometry.toolbarHeight, scale: geometry.scale }, () => {});
      if (button.active && button.icon?.kind === "text") {
        ctx.fillStyle = colors.activeSoft;
        drawRoundRect(ctx, slotX, y, slotWidth, geometry.toolbarHeight, 8 * geometry.scale); ctx.fill();
      }
      if (!(await drawCanvasPreviewIcon(ctx, button.icon, slotX, y, slotWidth, geometry.toolbarHeight, m.icon, foreground, imageCache))) {
        drawCenteredText(ctx, button.label, slotX, y, slotWidth, geometry.toolbarHeight, m.label, foreground, 500, 6);
      }
      ctx.restore();
    }
  }

  async function renderPreviewCanvas(targetWidth) {
    const geometry = resolveCanvasPreviewGeometry(targetWidth);
    const { height, keyRadius, borderEnabled, borderOutline, scale: scaleForCanvas } = geometry;
    const canvas = document.createElement("canvas");
    canvas.width = targetWidth;
    canvas.height = height;
    const ctx = canvas.getContext("2d");
    const keyboardColor = resolvePreviewSurfaceColor();
    const theme = deepClone(currentThemeEntry());
    const backgroundImage = themePreviewImage(theme);
    const sourceUrl = backgroundImage.url;
    let blurredBackgroundCanvas = null;
    if (sourceUrl) {
      if (backgroundImage.entry) backgroundImage.entry.users++;
      try {
        if (backgroundImage.ready) await backgroundImage.ready;
        const resolved = themePreviewImage(theme);
        if (resolved.error) throw new Error(resolved.error);
        const image = await loadImageForCanvas(resolved.url);
        const backgroundCanvas = document.createElement("canvas");
        backgroundCanvas.width = targetWidth;
        backgroundCanvas.height = height;
        const bgCtx = backgroundCanvas.getContext("2d");
        if (image) drawCoverImage(bgCtx, image, targetWidth, height, 0);
        applyCanvasBackgroundImageAdjustments(bgCtx, targetWidth, height, theme?.backgroundImageObject);
        blurredBackgroundCanvas = document.createElement("canvas");
        blurredBackgroundCanvas.width = targetWidth;
        blurredBackgroundCanvas.height = height;
        const blurCtx = blurredBackgroundCanvas.getContext("2d");
        blurCtx.filter = `blur(${themeBackgroundBlurRadius(theme?.backgroundImageObject)}px)`;
        blurCtx.drawImage(backgroundCanvas, 0, 0);
        blurCtx.filter = "none";
        ctx.drawImage(backgroundCanvas, 0, 0);
      } catch (_) {
        ctx.fillStyle = keyboardColor;
        ctx.fillRect(0, 0, targetWidth, height);
      } finally {
        if (backgroundImage.entry) backgroundImage.entry.users--;
        scheduleThemeCropPreviewPrune();
      }
    } else {
      ctx.fillStyle = keyboardColor;
      ctx.fillRect(0, 0, targetWidth, height);
    }
    ctx.strokeStyle = argbToCss(resolveThemeTokenColor("dividerColor"));
    ctx.lineWidth = 1;
    ctx.strokeRect(0.5, 0.5, targetWidth - 1, height - 1);

    const faceCells = geometry.keys.filter(cell => cell.icon?.kind === "key-face");
    const preparedFaces = await prepareKeyFaceBatch(faceCells.map(cell => ({
      ...cell.icon, kind: cell.icon.shape, color: cell.colors.iconCss || cell.colors.textCss, auxiliary: cell.auxiliary
    })));
    faceCells.forEach((cell, index) => { cell.icon.preparedFace = preparedFaces[index].face; });
    const imageCache = new Map();
    await drawCanvasPreviewToolbar(ctx, geometry, imageCache, theme);
    for (const cell of geometry.keys) {
        const { key, keyX, keyY, keyW, keyH, colors: previewColors, punctPlacement, pill } = cell;
        if (cell.placeholder) continue;
        ctx.save();
        if (cell.clipRect) {
          ctx.beginPath();
          ctx.rect(cell.clipRect.x, cell.clipRect.y, cell.clipRect.width, cell.clipRect.height);
          ctx.clip();
        }
        const bg = previewColors.backgroundCss;
        let renderedColors = previewColors;
        const drawBase = () => {
        ctx.save();
        ctx.fillStyle = bg;
        drawRoundRect(ctx, keyX, keyY, keyW, keyH, pill ? keyH / 2 : keyRadius);
        if (blurredBackgroundCanvas && themeBackgroundBlurRadius(theme?.backgroundImageObject) > 0) {
          ctx.save();
          ctx.clip();
          ctx.drawImage(blurredBackgroundCanvas, 0, 0);
          ctx.fillStyle = bg;
          ctx.globalAlpha = 0.58;
          ctx.fillRect(keyX, keyY, keyW, keyH);
          ctx.restore();
          ctx.globalAlpha = 1;
        } else {
          ctx.fill();
        }
        if (borderEnabled && !borderOutline) {
          ctx.beginPath();
          drawRoundRect(ctx, keyX, keyY + scaleForCanvas, keyW, keyH, pill ? keyH / 2 : keyRadius);
          ctx.fillStyle = previewColors.borderCss;
          ctx.fill();
          ctx.beginPath();
          drawRoundRect(ctx, keyX, keyY, keyW, keyH, pill ? keyH / 2 : keyRadius);
          ctx.fillStyle = bg;
          ctx.fill();
        }
        if (borderEnabled && borderOutline) {
          ctx.lineWidth = scaleForCanvas;
          ctx.strokeStyle = previewColors.borderCss;
          ctx.stroke();
        }
        ctx.restore();
        };
        const surfaceApi = window.F5aThemeSurfacePreview;
        const skin = surfaceApi?.resolveKeySpec(theme?.themeFields, { ...(cell.appearanceKey || key), keyAddress: cell.themeKeyAddress });
        const leftJoin = skin?.joinLeft ? cell.labelHPadding : 0;
        const rightJoin = skin?.joinRight ? cell.labelHPadding : 0;
        const surfaceResult = await paintThemePreviewCanvas(ctx, theme, skin,
          { x: keyX - leftJoin, y: keyY, width: keyW + leftJoin + rightJoin, height: keyH, scale: scaleForCanvas }, drawBase);
        if (surfaceResult?.selection.normal && skin?.baseSlot === "LETTER") {
          renderedColors = resolvePreviewColorsForKey({ ...(cell.appearanceKey || key), __previewHasLetterSurface: true });
          if (cell.icon?.kind === "key-face" && renderedColors.iconCss !== previewColors.iconCss) {
            const icon = cell.icon;
            icon.preparedFace = await prepareKeyFace(icon.shape, icon.sources, icon.geometry, renderedColors.iconCss, icon.wide, icon.preparedFace?.sourceSize, icon.iconScale, icon.isLetter);
          }
        }
        const fg = renderedColors.textCss;
        const drawMain = async (mainY = keyY, mainHeight = keyH) => {
          if (await drawCanvasPreviewIcon(ctx, cell.icon, keyX, mainY, keyW, mainHeight, 24 * scaleForCanvas, renderedColors.iconCss || fg, imageCache)) return;
          drawCenteredText(ctx, cell.main, keyX, mainY, keyW, mainHeight, cell.fontSize, fg, 600, 7 * scaleForCanvas, scaleForCanvas);
        };
        const altSize = 10.666667 * scaleForCanvas;
        const native = cell.nativeLayout;
        let mainHeight = native.moveMain ? Math.max(1, keyH - native.mainBottomInset) : keyH;
        const bottomLabel = native.moveMain && native.labels.find(label => label.position === "bottom-center");
        if (bottomLabel && surfaceResult?.labelPadding) {
          const padding = surfaceResult.labelPadding;
          const area = window.F5aThemePreviewBindings?.fitHint({ ...padding, left: padding.left - leftJoin, right: padding.right - rightJoin },
            { width: keyW, height: keyH, scale: scaleForCanvas, position: bottomLabel.position, labelHeight: native.labelHeight,
              topInset: bottomLabel.topInset, safeH: native.safeH, twoLabels: native.labels.length > 1, directional: !!(key.swipeUp || key.swipeDown) });
          if (area && !area.hidden) mainHeight = Math.max(1, area.top);
        }
        await drawMain(keyY, mainHeight);
        for (const label of native.labels) {
          const bottom = label.position.startsWith("bottom-");
          const left = label.position.endsWith("-left");
          const right = label.position.endsWith("-right");
          const xInset = left || right ? native.safeH : cell.labelHPadding;
          const padding = surfaceResult?.labelPadding;
          const hintArea = padding && window.F5aThemePreviewBindings?.fitHint({ ...padding, left: padding.left - leftJoin, right: padding.right - rightJoin },
            { width: keyW, height: keyH, scale: scaleForCanvas, position: label.position, labelHeight: native.labelHeight,
              topInset: label.topInset, safeH: native.safeH, twoLabels: native.labels.length > 1, directional: !!(key.swipeUp || key.swipeDown) });
          if (hintArea?.hidden) continue;
          const availableWidth = hintArea ? hintArea.width : Math.max(1, keyW - (left || right ? xInset : xInset * 2));
          ctx.save();
          ctx.font = `700 ${altSize}px -apple-system, BlinkMacSystemFont, "Segoe UI", Arial, sans-serif`;
          const size = Math.max(1, Math.min(altSize, hintArea?.height ?? altSize, altSize * availableWidth / Math.max(1, ctx.measureText(label.text).width)));
          ctx.font = `700 ${size}px -apple-system, BlinkMacSystemFont, "Segoe UI", Arial, sans-serif`;
          ctx.fillStyle = renderedColors.altTextCss;
          ctx.textAlign = left ? "left" : right ? "right" : "center";
          ctx.textBaseline = "middle";
          const labelY = hintArea ? keyY + hintArea.top + hintArea.height / 2 : bottom ? keyY + keyH - 2 * scaleForCanvas - native.labelHeight / 2
            : keyY + label.topInset + native.labelHeight / 2;
          const labelX = hintArea ? keyX + hintArea.left + (left ? 0 : right ? hintArea.width : hintArea.width / 2)
            : left ? keyX + xInset : right ? keyX + keyW - xInset : keyX + keyW / 2;
          ctx.fillText(label.text, labelX, labelY);
          ctx.restore();
        }
        ctx.restore();
    }
    if (geometry.notice) drawCenteredText(ctx, geometry.notice, 0, height - geometry.noticeHeight, targetWidth, geometry.noticeHeight,
      12 * scaleForCanvas, argbToCss(resolveThemeTokenColor("keyTextColor")), 500, 6);
    return canvas;
  }

  async function composeQrLongImage(bundle, profile, transferType = TRANSFER_TYPE_LAYOUT) {
    const labels = buildChunkLabels(bundle, profile, transferType);
    const pageHeight = LONG_IMAGE_PAGE_PADDING + LONG_IMAGE_QR_SIZE + LONG_IMAGE_TEXT_GAP + LONG_IMAGE_TEXT_SIZE + LONG_IMAGE_PAGE_PADDING;
    const width = LONG_IMAGE_QR_SIZE + LONG_IMAGE_PAGE_PADDING * 2;
    const previewCanvas = await renderPreviewCanvas(width);
    const previewSectionHeight = previewCanvas.height + LONG_IMAGE_PAGE_PADDING;
    const canvas = document.createElement("canvas");
    canvas.width = width;
    canvas.height = previewSectionHeight + pageHeight * bundle.chunks.length;
    const ctx = canvas.getContext("2d");
    ctx.fillStyle = "#ffffff";
    ctx.fillRect(0, 0, canvas.width, canvas.height);
    ctx.drawImage(previewCanvas, 0, 0, width, previewCanvas.height);

    ctx.fillStyle = "#000000";
    ctx.font = `700 ${LONG_IMAGE_TEXT_SIZE}px Arial, sans-serif`;
    ctx.textAlign = "left";
    ctx.textBaseline = "alphabetic";
    bundle.chunks.forEach((content, index) => {
      const top = previewSectionHeight + index * pageHeight;
      const qr = makeQrCanvas(content, LONG_IMAGE_QR_SIZE);
      ctx.drawImage(qr, LONG_IMAGE_PAGE_PADDING, top + LONG_IMAGE_PAGE_PADDING);
      ctx.fillText(labels[index], LONG_IMAGE_PAGE_PADDING, top + LONG_IMAGE_PAGE_PADDING + LONG_IMAGE_QR_SIZE + LONG_IMAGE_TEXT_GAP + LONG_IMAGE_TEXT_SIZE);
    });
    return canvas;
  }

  function canvasToPngBlob(canvas) {
    return new Promise((resolve, reject) => {
      canvas.toBlob((blob) => {
        if (blob) resolve(blob);
        else reject(new Error("无法生成 PNG"));
      }, "image/png");
    });
  }

  async function downloadQrLongImage(bundle, profile, transferType = TRANSFER_TYPE_LAYOUT) {
    const canvas = await composeQrLongImage(bundle, profile, transferType);
    const blob = await canvasToPngBlob(canvas);
    const prefix = transferType === TRANSFER_TYPE_THEME
      ? "text-keyboard-theme-qr"
      : transferType === TRANSFER_TYPE_POPUP
        ? "popup-preset-qr"
        : transferType === TRANSFER_TYPE_ICON_THEME
          ? "icon-theme-qr"
          : "text-keyboard-layout-qr";
    const fileName = `${prefix}-${Date.now()}.png`;
    downloadBlob(fileName, blob);
  }

  function parseQrChunkText(raw) {
    const text = String(raw || "").trim();
    const parts = text.split("|");
    if (parts.length < 5 || parts[0] !== MAGIC) return null;
    const transferId = parts[1] || "";
    const seq = parts[2] || "";
    const crcText = parts[3] || "";
    const payload = parts.slice(4).join("|");
    const slash = seq.indexOf("/");
    if (slash <= 0) return null;
    const index = Number(seq.slice(0, slash));
    const total = Number(seq.slice(slash + 1));
    const crc = Number(crcText);
    if (!/^[A-Z][0-9a-f]{11}(?:~[A-Za-z0-9_-]+)?$/i.test(transferId)) return null;
    if (!Number.isInteger(index) || !Number.isInteger(total) || index < 1 || total < 1 || index > total) return null;
    if (!Number.isInteger(crc) || crc < 0) return null;
    if (total > 512) return null;
    if (!payload) return null;
    if (!/^[A-Za-z0-9_-]+$/.test(payload)) return null;
    let payloadBytesLength = -1;
    try {
      payloadBytesLength = base64UrlToBytes(payload).length;
    } catch (_) {
      return null;
    }
    if (payloadBytesLength <= 0 || payloadBytesLength > MAX_CHUNK_BYTES_OF_APP) return null;
    return { transferId, index, total, crc, payload, text };
  }

  function normalizeQrChunkText(raw) {
    const text = String(raw || "").replace(/[\u0000-\u001f\u007f]/g, " ").trim();
    const idx = text.indexOf(`${MAGIC}|`);
    if (idx < 0) return "";
    const tail = text.slice(idx);
    // Keep the first token-like segment that starts with MAGIC.
    const token = tail.split(/\s+/)[0] || "";
    // Drop trailing non-base64url noise after payload.
    const parts = token.split("|");
    if (parts.length < 5) return token;
    const payload = parts.slice(4).join("|").replace(/[^A-Za-z0-9_-].*$/, "");
    return [parts[0], parts[1], parts[2], parts[3], payload].join("|");
  }

  function chunkGroupKey(chunk) {
    return `${chunk.transferId}|${chunk.crc}|${chunk.total}`;
  }

  function detectTransferType(transferId) {
    return String(transferId || "").charAt(0).toUpperCase();
  }

  function readFileAsImage(file) {
    if (!window.WebEditorQrImport) throw new Error("二维码导入模块未加载");
    return window.WebEditorQrImport.readFileAsImage(file);
  }

  async function decodeQrTextFromImage(image, onProgress) {
    if (!window.WebEditorQrImport) throw new Error("二维码导入模块未加载");
    return window.WebEditorQrImport.decodeQrTextFromImage(image, {
      magic: MAGIC,
      parseChunkText: parseQrChunkText,
      normalizeChunkText: normalizeQrChunkText,
      chunkGroupKey,
      onProgress
    });
  }

  async function decodeQrChunksToJson(chunkTexts, expectedType) {
    const parsed = chunkTexts.map(parseQrChunkText).filter(Boolean);
    if (!parsed.length) throw new Error("未识别到有效二维码分片");
    const typed = parsed.filter((chunk) => detectTransferType(chunk.transferId) === expectedType);
    if (!typed.length) {
      throw new Error(`二维码类型不匹配，当前导入仅支持类型 ${expectedType}`);
    }

    const byTransfer = new Map();
    typed.forEach((chunk) => {
      const key = chunkGroupKey(chunk);
      if (!byTransfer.has(key)) byTransfer.set(key, []);
      byTransfer.get(key).push(chunk);
    });

    // Prefer complete candidate sets; for ties, prefer better coverage ratio, then more unique chunks.
    let selected = null;
    byTransfer.forEach((list) => {
      const sample = list[0];
      const uniqueIndex = new Set(list.map((x) => x.index)).size;
      const complete = sample && uniqueIndex >= sample.total;
      const total = sample ? sample.total : 0;
      const coverage = total > 0 ? uniqueIndex / total : 0;
      if (!selected) {
        selected = { list, complete, uniqueIndex, total, coverage };
        return;
      }
      if (complete && !selected.complete) {
        selected = { list, complete, uniqueIndex, total, coverage };
        return;
      }
      if (complete === selected.complete) {
        if (coverage > selected.coverage) {
          selected = { list, complete, uniqueIndex, total, coverage };
          return;
        }
        if (coverage === selected.coverage && uniqueIndex > selected.uniqueIndex) {
          selected = { list, complete, uniqueIndex, total, coverage };
        }
      }
    });

    if (!selected) throw new Error("二维码分片为空");
    const chunks = selected.list;
    const transferId = chunks[0].transferId;
    const total = chunks[0].total;
    const expectedCrc = chunks[0].crc;
    const parts = new Array(total);

    chunks.forEach((chunk) => {
      if (chunk.transferId !== transferId || chunk.total !== total || chunk.crc !== expectedCrc) return;
      if (!parts[chunk.index - 1]) parts[chunk.index - 1] = chunk;
    });

    const missing = [];
    for (let i = 0; i < parts.length; i++) {
      if (!parts[i]) missing.push(i + 1);
    }
    if (missing.length) {
      throw new Error(`分片不完整，缺少 ${missing.join(", ")}（已识别 ${selected.uniqueIndex}/${total}）`);
    }

    const bytesList = parts.map((chunk) => base64UrlToBytes(chunk.payload));
    const totalLength = bytesList.reduce((sum, b) => sum + b.length, 0);
    const compressed = new Uint8Array(totalLength);
    let offset = 0;
    bytesList.forEach((b) => {
      compressed.set(b, offset);
      offset += b.length;
    });

    if (crc32(compressed) !== expectedCrc) throw new Error("分片校验失败（CRC 不匹配）");

    await ensureWasm();
    let raw;
    try {
      raw = window.lzma_wasm.decompress(compressed, { format: "xz" });
    } catch (_) {
      raw = window.lzma_wasm.decompress(compressed);
    }
    const text = new TextDecoder().decode(raw);
    return { text, transferId, total };
  }

  async function decodeLayoutFromQrChunks(chunkTexts) {
    const decoded = await decodeQrChunksToJson(chunkTexts, TRANSFER_TYPE_LAYOUT);
    const layout = normalizeLayoutObject(JSON.parse(decoded.text));
    return { layout, transferId: decoded.transferId, total: decoded.total };
  }

  async function decodeThemeFromQrChunks(chunkTexts) {
    const decoded = await decodeQrChunksToJson(chunkTexts, TRANSFER_TYPE_THEME);
    const raw = JSON.parse(decoded.text);
    if (raw && raw.schema && raw.schema !== "f5a-theme-qr-v1") {
      throw new Error(`不支持的主题二维码 schema：${raw.schema}`);
    }
    const themeData = normalizeImportedThemePayload(raw);
    return { themeData, transferId: decoded.transferId, total: decoded.total };
  }

  async function decodePopupFromQrChunks(chunkTexts) {
    const decoded = await decodeQrChunksToJson(chunkTexts, TRANSFER_TYPE_POPUP);
    const popupEntries = normalizePopupEntries(JSON.parse(decoded.text));
    return { popupEntries, transferId: decoded.transferId, total: decoded.total };
  }

  function inferMimeTypeByName(name) {
    const ext = String(name || "").split(".").pop()?.toLowerCase();
    if (ext === "jpg" || ext === "jpeg") return "image/jpeg";
    if (ext === "webp") return "image/webp";
    if (ext === "bmp") return "image/bmp";
    if (ext === "gif") return "image/gif";
    return "image/png";
  }

  function inferExtensionByMime(mime) {
    const normalized = String(mime || "").toLowerCase();
    if (normalized.includes("jpeg") || normalized.includes("jpg")) return "jpg";
    if (normalized.includes("webp")) return "webp";
    if (normalized.includes("bmp")) return "bmp";
    if (normalized.includes("gif")) return "gif";
    return "png";
  }

  function normalizeZipEntryPath(path) {
    return String(path || "").replace(/^\/+/, "").replace(/\\/g, "/");
  }

  function normalizeRelativeThemeAssetPath(path, fallbackName) {
    const fallback = String(fallbackName || "").trim() || "background.png";
    let raw = String(path || "").trim();
    if (!raw) return fallback;
    raw = raw.replace(/\\/g, "/").replace(/^file:\/*/i, "/");
    const filesMarker = "/files/";
    const filesIndex = raw.lastIndexOf(filesMarker);
    if (filesIndex >= 0) {
      raw = raw.slice(filesIndex + filesMarker.length);
    } else if (/^[A-Za-z]:\//.test(raw) || raw.startsWith("/") || raw.startsWith("content:")) {
      raw = raw.split("/").pop() || "";
    }
    raw = raw.replace(/^\.\/+/, "").replace(/^\/+/, "").split(/[?#]/)[0];
    raw = raw.replace(/^theme\//i, "");
    const parts = raw.split("/").map((part) => part.trim()).filter((part) => part && part !== "." && part !== "..");
    if (!parts.length) return fallback;
    const normalized = parts.join("/");
    return normalizeZipEntryPath(normalized || fallback) || fallback;
  }

  function buildThemeBackgroundSpecForLocalImage(theme, file) {
    const fallbackExt = String(file?.name || "").includes(".")
      ? String(file.name).split(".").pop().toLowerCase()
      : inferExtensionByMime(file?.type || "image/png");
    const ext = fallbackExt || "png";
    const safeThemeName = String(theme?.name || "theme").replace(/[\\/:*?"<>|]/g, "_") || "theme";
    const fallbackCropped = `${safeThemeName}/${safeThemeName}.cropped.${ext}`;
    const fallbackSrc = `${safeThemeName}/${safeThemeName}.src.${ext}`;
    const source = theme?.backgroundImageObject || null;
    let croppedFilePath = normalizeRelativeThemeAssetPath(source?.croppedFilePath, fallbackCropped);
    let srcFilePath = normalizeRelativeThemeAssetPath(source?.srcFilePath, fallbackSrc);
    if (croppedFilePath === srcFilePath) srcFilePath = fallbackSrc;
    return {
      croppedFilePath,
      srcFilePath,
      brightness: Number.isFinite(Number(source?.brightness)) ? Number(source.brightness) : 70,
      cropRect: source?.cropRect ?? null,
      cropRotation: Number.isFinite(Number(source?.cropRotation)) ? Number(source.cropRotation) : 0,
      blurRadius: Number.isFinite(Number(source?.blurRadius)) ? Number(source.blurRadius) : 10
    };
  }

  function buildThemeZipBackgroundSpec(theme, ext, baseName) {
    const source = theme && theme.backgroundImageObject ? theme.backgroundImageObject : null;
    const fallbackCropped = `${baseName}.cropped.${ext}`;
    const fallbackSrc = `${baseName}.src.${ext}`;
    const croppedFilePath = normalizeRelativeThemeAssetPath(source?.croppedFilePath, fallbackCropped);
    let srcFilePath = normalizeRelativeThemeAssetPath(source?.srcFilePath, fallbackSrc);
    if (srcFilePath === croppedFilePath) srcFilePath = fallbackSrc;
    return {
      croppedFilePath,
      srcFilePath,
      brightness: Number.isFinite(Number(source?.brightness)) ? Number(source.brightness) : 70,
      cropRect: source?.cropRect ?? null,
      cropRotation: Number.isFinite(Number(source?.cropRotation)) ? Number(source.cropRotation) : 0,
      blurRadius: Number.isFinite(Number(source?.blurRadius)) ? Number(source.blurRadius) : 0
    };
  }

  function themeHasBackground(theme) {
    return !!(theme && (theme.backgroundImageObject || (typeof theme.backgroundImage === "string" && theme.backgroundImage.trim())));
  }

  async function readThemeBackgroundBlob(theme) {
    if (!themeHasBackground(theme)) return null;
    const sourceUrl = theme.backgroundImage || resolveThemeAssetUrl(theme.backgroundImageObject);
    if (!sourceUrl) return null;
    const resp = await fetch(sourceUrl);
    if (!resp.ok) throw new Error("无法读取主题背景图片数据");
    return await resp.blob();
  }

  async function bakeThemeBackgroundCrop(sourceBlob, spec) {
    const sourceUrl = URL.createObjectURL(sourceBlob);
    try {
      const image = await loadImageForCanvas(sourceUrl);
      const width = image.naturalWidth || image.width;
      const height = image.naturalHeight || image.height;
      const requested = rectFromThemeCropRect(spec?.cropRect);
      const cropRect = requested ? clampCropRect({
        left: Math.round(requested.left), top: Math.round(requested.top),
        right: Math.round(requested.right), bottom: Math.round(requested.bottom)
      }, width, height) : { left: 0, top: 0, right: width, bottom: height };
      const cropWidth = cropRect.right - cropRect.left;
      const cropHeight = cropRect.bottom - cropRect.top;
      const rotation = normalizeThemeBackgroundRotation(spec?.cropRotation);
      const canvas = document.createElement("canvas");
      const swapsAxes = rotation === 90 || rotation === 270;
      canvas.width = swapsAxes ? cropHeight : cropWidth;
      canvas.height = swapsAxes ? cropWidth : cropHeight;
      const context = canvas.getContext("2d");
      if (!context) throw new Error("浏览器无法裁剪主题背景");
      context.translate(canvas.width / 2, canvas.height / 2);
      context.rotate(rotation * Math.PI / 180);
      context.drawImage(image, cropRect.left, cropRect.top, cropWidth, cropHeight,
        -cropWidth / 2, -cropHeight / 2, cropWidth, cropHeight);
      const blob = await new Promise((resolve, reject) => {
        canvas.toBlob((result) => result ? resolve(result) : reject(new Error("主题裁剪图片生成失败")), "image/png");
      });
      return { blob, cropRect: requested ? cropRect : null, rotation, width: canvas.width, height: canvas.height };
    } finally {
      URL.revokeObjectURL(sourceUrl);
      state.themeImageMetaByUrl.delete(sourceUrl);
    }
  }

  function safeThemeArchivePath(raw) {
    const path = String(raw || "").replace(/\\/g, "/");
    if (!path || path.startsWith("/") || /^[A-Za-z]:/.test(path) || /[\u0000-\u001f]/.test(path) || path.split("/").includes("..")) {
      throw new Error("ZIP 包含无效路径：" + raw);
    }
    const normalized = path.split("/").filter((part) => part && part !== ".").join("/");
    if (!normalized) throw new Error("ZIP 包含无效路径：" + raw);
    return normalized;
  }

  function themeArchiveAssetPath(theme, ref) {
    const path = safeThemeArchivePath(ref);
    const known = theme.themeArchive?.references?.[ref];
    if (known) return safeThemeArchivePath(known);
    const definition = theme.themeArchive?.definitionPath || "";
    const dir = definition.includes("/") ? definition.slice(0, definition.lastIndexOf("/")) : "";
    const localPath = dir ? dir + "/" + path : path;
    const candidates = [...new Set(theme.themeArchive?.manifest ? [localPath] : [path, localPath])]
      .filter((candidate) => Object.prototype.hasOwnProperty.call(theme.themeArchive?.assets || {}, candidate));
    if (candidates.length > 1) throw new Error("主题图片路径有歧义：" + ref);
    return candidates[0] || localPath;
  }

  function themeHasResources(theme) {
    return themeHasBackground(theme) || collectThemeSurfacePaths(theme?.themeFields).length > 0 || !!theme?.themeArchive;
  }

  async function readThemeArchiveAsset(theme, path) {
    const id = theme.themeArchive?.assets?.[path];
    const url = state.draftAssetById.get(id)?.url;
    if (!url) throw new Error("主题资源缺失，请重新导入完整包：" + path);
    const response = await fetch(url);
    if (!response.ok) throw new Error("无法读取主题资源：" + path);
    return response.blob();
  }

  async function buildThemeZipBlob(theme) {
    // Capture every variant before awaiting: a bundle always exports one consistent snapshot.
    const family = theme.themeArchive?.manifest
      ? state.themeCatalog.filter((item) => item.themeArchive?.id === theme.themeArchive.id)
      : [];
    const themes = deepClone(family.length ? family : (theme.bundleThemes || [theme]));
    if (themes.length === 2 && themes[0].isDark === themes[1].isDark) throw new Error("双模皮肤必须包含一浅一深两种配色");
    theme = themes.find((item) => item.id === theme.id) || themes[0];
    if (window.EditorLibraries) await window.EditorLibraries.ensure(["jszip"]);
    if (!window.JSZip) throw new Error("JSZip 未加载");
    const zip = new window.JSZip();
    const archive = theme.themeArchive;
    const written = new Map();
    const reserved = new Set(themes.flatMap((item) => [
      ...Object.keys(item.themeArchive?.assets || {}),
      item.themeArchive?.definitionPath || (item.name || "theme").replace(/[\\/:*?"<>|]/g, "_") + ".json"
    ]));
    const reserveBackgroundPath = (preferred) => {
      const path = safeThemeArchivePath(preferred);
      const dot = path.lastIndexOf(".");
      const stem = dot > path.lastIndexOf("/") ? path.slice(0, dot) : path;
      const extension = dot > path.lastIndexOf("/") ? path.slice(dot) : "";
      let candidate = path;
      let index = 1;
      // Legacy Android backgrounds resolve by basename, so generated names must also be globally unique.
      const occupiedNames = new Set([...reserved, ...written.keys()].map((name) => name.split("/").pop()));
      while (reserved.has(candidate) || written.has(candidate) || occupiedNames.has(candidate.split("/").pop())) {
        candidate = stem + ".generated-" + index++ + extension;
      }
      reserved.add(candidate);
      return candidate;
    };
    const write = (path, value) => {
      written.set(path, value);
      // Count exactly the files we budget; implicit directory entries can exceed the native 512-entry limit.
      zip.file(path, value, { createFolders: false });
    };
    // Keep every original file, including unknown attachments, with its exact bytes.
    for (const path of Object.keys(archive?.assets || {})) {
      write(safeThemeArchivePath(path), await readThemeArchiveAsset(theme, path));
    }
    for (const current of themes) {
      const baseName = (current.name || "theme").replace(/[\\/:*?"<>|]/g, "_");
      const definitionPath = safeThemeArchivePath(current.themeArchive?.definitionPath || baseName + ".json");
      const exportTheme = buildAppThemeDefinition(current);
      const exportReference = (path) => {
        if (!current.themeArchive?.manifest) return path;
        const directory = definitionPath.includes("/") ? definitionPath.slice(0, definitionPath.lastIndexOf("/") + 1) : "";
        if (!path.startsWith(directory)) throw new Error("集合包图片必须位于主题定义目录：" + path);
        return path.slice(directory.length);
      };
      for (const ref of collectThemeSurfacePaths(current.themeFields)) {
        const path = themeArchiveAssetPath(current, ref);
        if (path === definitionPath || path.toLowerCase().endsWith(".json")) throw new Error("主题贴图不能引用 JSON：" + ref);
        write(path, await readThemeArchiveAsset(current, path));
      }
      if (!current.themeArchive?.manifest) {
        // ThemeFilesManager resolves single-theme images against ZIP root, even when JSON is wrapped.
        if (exportTheme.surfaceImages) exportTheme.surfaceImages = Object.fromEntries(Object.entries(exportTheme.surfaceImages)
          .map(([slot, ref]) => [slot, themeArchiveAssetPath(current, ref)]));
        Object.values(exportTheme.keySurfaceImages || {}).forEach((images) => {
          for (const state of ["normal", "pressed"]) if (images[state] != null) images[state] = themeArchiveAssetPath(current, images[state]);
        });
      }
      if (themeHasBackground(current)) {
        const blob = await readThemeBackgroundBlob(current);
        if (!blob) throw new Error("主题背景资源缺失，请重新导入完整包");
        const ext = inferExtensionByMime(blob.type);
        const spec = buildThemeZipBackgroundSpec(current, ext, baseName);
        const original = current.themeArchive?.backgroundSpec;
        const unchangedSource = original && draftBackgroundAssetId(current) === current.themeArchive.backgroundSourceId;
        const unchangedCrop = unchangedSource && JSON.stringify(spec.cropRect) === JSON.stringify(original.cropRect) && spec.cropRotation === original.cropRotation;
        const sourcePath = unchangedSource ? themeArchiveAssetPath(current, original.srcFilePath)
          : reserveBackgroundPath(themeArchiveAssetPath(current, spec.srcFilePath));
        let cropPath;
        let croppedBlob;
        if (unchangedCrop) {
          cropPath = themeArchiveAssetPath(current, original.croppedFilePath);
          croppedBlob = await readThemeArchiveAsset(current, cropPath);
        } else {
          const cropped = await bakeThemeBackgroundCrop(blob, spec);
          const preferred = themeArchiveAssetPath(current, spec.croppedFilePath).replace(/\.[^/.]+$/, "") + ".png";
          cropPath = reserveBackgroundPath(preferred);
          spec.cropRect = cropped.cropRect;
          spec.cropRotation = cropped.rotation;
          croppedBlob = cropped.blob;
        }
        if ([cropPath, sourcePath].some((path) => path.toLowerCase().endsWith(".json"))) throw new Error("背景图片不能覆盖 JSON 配置");
        spec.croppedFilePath = exportReference(cropPath);
        spec.srcFilePath = exportReference(sourcePath);
        exportTheme.backgroundImage = { ...stripDraftBackgroundObject(current.backgroundImageObject), ...spec };
        if (!unchangedCrop || !written.has(cropPath)) write(cropPath, croppedBlob);
        if (!unchangedSource || !written.has(sourcePath)) write(sourcePath, blob);
      }
      write(definitionPath, prettyJson(exportTheme) + "\n");
    }
    const mb = 1024 * 1024;
    const limits = archive?.manifest ? { archive: 128, entry: 64, json: 4, total: 192 } : { archive: 16, entry: 16, json: 1, total: 32 };
    let total = 0;
    if (written.size > 512) throw new Error("主题 ZIP 的文件数量超限");
    for (const [path, value] of written) {
      const size = typeof value === "string" ? new TextEncoder().encode(value).length : value.size;
      const limit = path === "manifest.json" ? mb : (path.toLowerCase().endsWith(".json") ? limits.json : limits.entry) * mb;
      total += size;
      if (size > limit || total > limits.total * mb) throw new Error("主题 ZIP 的文件大小超限：" + path);
    }
    const result = await zip.generateAsync({ type: "blob" });
    if (result.size > limits.archive * mb) throw new Error("主题 ZIP 超过 " + limits.archive + " MB");
    return result;
  }

  async function exportThemeAsZip(theme) {
    const zipBlob = await buildThemeZipBlob(theme);
    const baseName = (theme.themeArchive?.manifest?.name || theme.name || "theme").replace(/[\\/:*?"<>|]/g, "_");
    downloadBlob(baseName + (theme.themeArchive?.manifest ? ".tgskin" : ".zip"), zipBlob);
  }

  async function decodeThemeFromZipFile(file) {
    if (window.EditorLibraries) await window.EditorLibraries.ensure(["jszip"]);
    if (!window.JSZip) throw new Error("JSZip 未加载");
    if (file.size > 128 * 1024 * 1024) throw new Error("主题集合包超过 128 MB");
    const zip = await window.JSZip.loadAsync(await file.arrayBuffer());
    const entries = Object.values(zip.files);
    const byPath = new Map();
    // Validate directory entries too; their payload and count are part of the budget.
    entries.forEach((entry) => {
      const path = safeThemeArchivePath(entry.unsafeOriginalName || entry.name);
      if (byPath.has(path)) throw new Error("ZIP 包含重复路径：" + path);
      byPath.set(path, entry);
    });
    const isBundle = byPath.has("manifest.json");
    const limits = isBundle ? { archive: 128, entry: 64, json: 4, total: 192 } : { archive: 16, entry: 16, json: 1, total: 32 };
    const mb = 1024 * 1024;
    if (file.size > limits.archive * mb) throw new Error("主题 ZIP 超过 " + limits.archive + " MB");
    if (entries.length > 512) throw new Error("主题 ZIP 的文件数量超限");
    let declaredBytes = 0;
    for (const [path, entry] of byPath) {
      const limit = path === "manifest.json" ? mb : (path.toLowerCase().endsWith(".json") ? limits.json : limits.entry) * mb;
      if ((entry._data?.uncompressedSize || 0) > limit) throw new Error("ZIP 文件过大：" + path);
      declaredBytes += entry._data?.uncompressedSize || 0;
    }
    if (declaredBytes > limits.total * mb) throw new Error("主题 ZIP 的解压大小超限");
    const staged = new Map();
    let actualBytes = 0;
    for (const [path, entry] of byPath) {
      const blob = await entry.async("blob");
      const limit = path === "manifest.json" ? mb : (path.toLowerCase().endsWith(".json") ? limits.json : limits.entry) * mb;
      actualBytes += blob.size;
      if (blob.size > limit || actualBytes > limits.total * mb) throw new Error("主题 ZIP 的解压大小超限：" + path);
      if (!entry.dir) staged.set(path, blob.type ? blob : new Blob([blob], { type: inferMimeTypeByName(path) }));
    }
    const readJson = async (ref) => {
      const path = safeThemeArchivePath(ref);
      const blob = staged.get(path);
      if (!blob) throw new Error("ZIP 缺少配置：" + path);
      return JSON.parse(await blob.text());
    };
    let manifest = null;
    let definitions;
    if (isBundle) {
      manifest = await readJson("manifest.json");
      if (manifest?.type !== "tigcitr_theme_bundle" || manifest.version !== 1) throw new Error("不支持此主题集合包版本");
      if (manifest.layout != null || manifest.soundSet != null) throw new Error("输入法当前不支持集合包内的布局或音效组件");
      if (typeof manifest.name !== "string" || !manifest.name.trim()) throw new Error("主题集合包缺少名称");
      [manifest.iconTheme, manifest.fontSet].filter((ref) => ref != null).forEach((ref) => {
        if (typeof ref !== "object" || Array.isArray(ref) || typeof ref.name !== "string" || typeof ref.entry !== "string" ||
          (ref.filesDir != null && typeof ref.filesDir !== "string")) throw new Error("集合包组件声明无效");
        safeThemeArchivePath(ref.entry);
      });
      definitions = [safeThemeArchivePath(manifest.themeEntry ?? "theme/theme.json")];
      const dark = manifest.darkThemeEntry || (staged.has("theme_dark/theme.json") ? "theme_dark/theme.json" : null);
      if (dark && dark !== definitions[0]) definitions.push(safeThemeArchivePath(dark));
      if (manifest.iconTheme != null) {
        const icon = await readJson(manifest.iconTheme.entry);
        if (!icon || !icon.icons || typeof icon.icons !== "object" || Array.isArray(icon.icons)) throw new Error("集合包图标配置无效");
        if (Object.values(icon.icons).some((value) => typeof value === "string" && value.startsWith("file:"))) {
          throw new Error("文件图标请使用图标主题 ZIP，当前输入法不支持在主题集合包内导入");
        }
      }
      if (manifest.fontSet != null) {
        const font = await readJson(manifest.fontSet.entry);
        if (!font || typeof font !== "object" || Array.isArray(font)) throw new Error("集合包字体配置无效");
        const fontPaths = [];
        const values = (value) => {
          if (typeof value !== "string" && typeof value !== "number" && !Array.isArray(value)) throw new Error("字体列表格式无效");
          return (Array.isArray(value) ? value : String(value).split(",")).map((v) => String(v).trim()).filter(Boolean);
        };
        const collect = (key, value) => {
          const names = values(value);
          if (key.endsWith("_size")) {
            if (names.length !== 1 || !Number.isFinite(Number(names[0])) || Number(names[0]) < 8 || Number(names[0]) > 72) throw new Error("字号须在8–72sp之间：" + key);
          } else fontPaths.push(...names);
        };
        for (const [key, value] of Object.entries(font)) {
          if (key === "faces" || key === "font_faces") {
            if (!Array.isArray(value) || value.length) throw new Error("当前输入法不支持集合包的字符字体规则");
          } else if (key === "facesEnabled" || key === "font_faces_enabled") {
            if (value === true || value === "true") throw new Error("当前输入法不支持集合包的字符字体规则");
          } else if (key === "fonts" || key === "sizes") {
            if (!value || typeof value !== "object" || Array.isArray(value)) throw new Error("字体列表格式无效");
            Object.entries(value).forEach(([role, names]) => {
              if (key === "sizes" && (Array.isArray(names) || typeof names === "object")) throw new Error("字号格式无效：" + role);
              collect(key === "sizes" ? role + "_size" : role, names);
            });
          } else collect(key, value);
        }
        const prefix = safeThemeArchivePath(manifest.fontSet.filesDir || "fonts/files");
        for (const name of fontPaths) {
          if (name.length > 200 || /[\\/:*?"<>|,\u0000-\u001f]/.test(name) || !/\.(ttf|otf|ttc|otc)$/i.test(name)) throw new Error("字体文件名无效：" + name);
          if (!staged.has(prefix + "/" + name)) throw new Error("集合包缺少字体文件：" + name);
        }
      }
    } else {
      definitions = [...staged.keys()].filter((path) => path.toLowerCase().endsWith(".json"));
      if (!definitions.length) throw new Error("ZIP 内未找到主题 JSON");
      if (definitions.length !== 1) throw new Error("ZIP 包含多个 JSON 文件；双模或集合包必须带原生 manifest.json，未导入任何主题");
    }
    const themes = [];
    for (const definitionPath of definitions) {
      const theme = normalizeImportedThemePayload(await readJson(definitionPath));
      const definitionDir = definitionPath.includes("/") ? definitionPath.slice(0, definitionPath.lastIndexOf("/")) : "";
      const refs = collectThemeSurfacePaths(theme.themeFields);
      if (theme.backgroundImageObject) refs.push(theme.backgroundImageObject.croppedFilePath, theme.backgroundImageObject.srcFilePath);
      const references = Object.fromEntries([...new Set(refs)].map((ref) => {
        const path = safeThemeArchivePath(ref);
        const localPath = definitionDir ? definitionDir + "/" + path : path;
        const candidates = [...new Set(isBundle ? [localPath] : [path, localPath])].filter((candidate) => staged.has(candidate));
        if (!candidates.length) throw new Error("ZIP 缺少主题引用的图片：" + path);
        if (candidates.length > 1) throw new Error("主题图片路径有歧义：" + path);
        if (candidates[0].toLowerCase().endsWith(".json")) throw new Error("主题图片不能引用 JSON：" + path);
        return [ref, candidates[0]];
      }));
      theme.themeArchive = { definitionPath, references, backgroundSpec: theme.backgroundImageObject ? deepClone(theme.backgroundImageObject) : null };
      themes.push(theme);
    }
    if (themes.length === 2 && themes[0].isDark === themes[1].isDark) throw new Error("双模皮肤必须包含一浅一深两种配色");
    // No document or draft mutation occurs until all variants and their components validate.
    const assets = Object.fromEntries([...staged].map(([path, blob]) => {
      const url = URL.createObjectURL(blob);
      registerDraftBackgroundAsset(url, blob, "theme-resource");
      return [path, state.draftAssetIdByUrl.get(url)];
    }));
    const archiveId = generateUuidString();
    for (const theme of themes) {
      Object.assign(theme.themeArchive, { id: archiveId, assets, manifest });
      if (theme.backgroundImageObject) {
        const sourceId = assets[theme.themeArchive.references[theme.backgroundImageObject.srcFilePath]];
        theme.backgroundImage = state.draftAssetById.get(sourceId).url;
        theme.themeArchive.backgroundSourceId = sourceId;
      }
    }
    return themes.length === 1 ? themes[0] : { ...themes[0], bundleThemes: themes };
  }

  async function importThemeFromQrLongImage(file) {
    if (!file) return;
    state.themeQr = { chunks: [], index: 0, transferId: "", themeSignature: "" };
    updateThemeQrUi();
    setStatus("theme-qr-meta", "正在读取主题二维码长图…", "");
    const image = await readFileAsImage(file);
    const chunkTexts = await decodeQrTextFromImage(image, (msg) => setStatus("theme-qr-meta", msg, ""));
    if (!chunkTexts.length) throw new Error("未识别到有效二维码分片，请确认长图完整清晰");
    setStatus("theme-qr-meta", "正在校验并解码主题分片…", "");
    const decoded = await decodeThemeFromQrChunks(chunkTexts);
    const ok = confirm(`确认导入二维码主题？\ntransferId=${decoded.transferId}\n分片数=${decoded.total}`);
    if (!ok) return;
    const imported = addImportedThemeEntry(decoded.themeData, "已导入二维码主题");
    setStatus("theme-qr-meta", `导入成功：${imported.name}（${decoded.total} 个分片）`, "ok");
  }

  async function importPopupFromQrLongImage(file) {
    if (!file) return;
    state.popupQr = { chunks: [], index: 0, transferId: "", popupSignature: "" };
    updatePopupQrUi();
    setStatus("popup-qr-meta", "正在读取弹出字符二维码长图…", "");
    const image = await readFileAsImage(file);
    const chunkTexts = await decodeQrTextFromImage(image, (msg) => setStatus("popup-qr-meta", msg, ""));
    if (!chunkTexts.length) throw new Error("未识别到有效二维码分片，请确认长图完整清晰");
    setStatus("popup-qr-meta", "正在校验并解码弹出字符分片…", "");
    const decoded = await decodePopupFromQrChunks(chunkTexts);
    const ok = confirm(`确认导入弹出字符映射？\ntransferId=${decoded.transferId}\n分片数=${decoded.total}\n当前映射将被覆盖。`);
    if (!ok) return;
    state.popupEntries = decoded.popupEntries;
    renderPopupEditor();
    syncPopupJsonFromState();
    state.popupQr = { chunks: [], index: 0, transferId: "", popupSignature: "" };
    updatePopupQrUi();
    setStatus("popup-editor-status", `已导入 ${Object.keys(decoded.popupEntries).length} 条映射`, "ok");
    setStatus("popup-qr-meta", `导入成功：${decoded.total} 个分片，transferId=${decoded.transferId}`, "ok");
  }

  async function importLayoutFromQrLongImage(file) {
    if (!file) return;
    state.qr = { chunks: [], index: 0, transferId: "", layoutSignature: "" };
    updateQrUi();
    setStatus("layout-qr-meta", "正在读取长图…", "");
    const image = await readFileAsImage(file);
    const chunkTexts = await decodeQrTextFromImage(image, (msg) => setStatus("layout-qr-meta", msg, ""));
    if (!chunkTexts.length) throw new Error("未识别到二维码分片，请确认长图完整清晰");
    setStatus("layout-qr-meta", "正在校验并解码分片…", "");
    const decoded = await decodeLayoutFromQrChunks(chunkTexts);

    const ok = confirm(`确认导入二维码布局？\ntransferId=${decoded.transferId}\n分片数=${decoded.total}\n当前布局将被覆盖。`);
    if (!ok) return;

    state.layout = decoded.layout;
    state.qr = { chunks: [], index: 0, transferId: "", layoutSignature: "" };
    el("layout-profile").value = extractProfileFromTransferId(decoded.transferId);
    ensureSelection();
    syncLayoutUiFromState();
    setStatus("layout-json-status", "已从二维码长图导入 JSON", "ok");
    setStatus("layout-qr-meta", `导入成功：${decoded.total} 个分片，transferId=${decoded.transferId}`, "ok");
  }

  function updateQrUi() {
    const isStale = state.qr.layoutSignature && state.qr.layoutSignature !== currentLayoutSignature();
    if (isStale) state.qr = { chunks: [], index: 0, transferId: "", layoutSignature: "" };
    const has = state.qr.chunks.length > 0;
    const canvas = el("layout-qr-canvas");
    const idx = el("layout-qr-index");
    if (idx) idx.textContent = `${has ? state.qr.index + 1 : 0} / ${state.qr.chunks.length}`;
    if (!canvas) return;
    // 自适应尺寸：最大为窗口宽高的80%，最小320，最大720
    const size = Math.max(320, Math.min(720, Math.floor(Math.min(window.innerWidth, window.innerHeight) * 0.8)));
    canvas.width = size;
    canvas.height = size;
    canvas.style.width = size + 'px';
    canvas.style.height = size + 'px';
    const ctx = canvas.getContext("2d");
    ctx.clearRect(0, 0, canvas.width, canvas.height);
    if (!has) return;
    const filled = makeQrCanvas(state.qr.chunks[state.qr.index], canvas.width);
    ctx.drawImage(filled, 0, 0);
  }

  function updateThemeQrUi() {
    const isStale = state.themeQr.themeSignature && state.themeQr.themeSignature !== currentThemeSignature();
    if (isStale) state.themeQr = { chunks: [], index: 0, transferId: "", themeSignature: "" };
    const has = state.themeQr.chunks.length > 0;
    const idx = el("theme-qr-index");
    if (idx) idx.textContent = `${has ? state.themeQr.index + 1 : 0} / ${state.themeQr.chunks.length}`;
    const canvas = el("theme-qr-canvas");
    if (!canvas) return;
    // 自适应尺寸：最大为窗口宽高的80%，最小320，最大720
    const size = Math.max(320, Math.min(720, Math.floor(Math.min(window.innerWidth, window.innerHeight) * 0.8)));
    canvas.width = size;
    canvas.height = size;
    canvas.style.width = size + 'px';
    canvas.style.height = size + 'px';
    const ctx = canvas.getContext("2d");
    ctx.clearRect(0, 0, canvas.width, canvas.height);
    if (!has) return;
    const filled = makeQrCanvas(state.themeQr.chunks[state.themeQr.index], canvas.width);
    ctx.drawImage(filled, 0, 0);
  }

  function updatePopupQrUi() {
    const isStale = state.popupQr.popupSignature && state.popupQr.popupSignature !== currentPopupSignature();
    if (isStale) state.popupQr = { chunks: [], index: 0, transferId: "", popupSignature: "" };
    const has = state.popupQr.chunks.length > 0;
    const idx = el("popup-qr-index");
    if (idx) idx.textContent = `${has ? state.popupQr.index + 1 : 0} / ${state.popupQr.chunks.length}`;
    const canvas = el("popup-qr-canvas");
    if (!canvas) return;
    // 自适应尺寸：最大为窗口宽高的80%，最小320，最大720
    const size = Math.max(320, Math.min(720, Math.floor(Math.min(window.innerWidth, window.innerHeight) * 0.8)));
    canvas.width = size;
    canvas.height = size;
    canvas.style.width = size + 'px';
    canvas.style.height = size + 'px';
    const ctx = canvas.getContext("2d");
    ctx.clearRect(0, 0, canvas.width, canvas.height);
    if (!has) return;
    const filled = makeQrCanvas(state.popupQr.chunks[state.popupQr.index], canvas.width);
    ctx.drawImage(filled, 0, 0);
  }

  function openThemeQrPreviewDialog() {
    const dialog = el("theme-qr-dialog");
    if (!dialog) return;
    if (!dialog.open) dialog.showModal();
  }

  function openPopupQrPreviewDialog() {
    const dialog = el("popup-qr-dialog");
    if (!dialog) return;
    if (!dialog.open) dialog.showModal();
  }

  function openLayoutQrPreviewDialog() {
    const dialog = el("layout-qr-dialog");
    if (!dialog) return;
    if (!dialog.open) dialog.showModal();
  }

  function setupQrActions() {
    el("layout-share-current").addEventListener("click", async () => {
      try {
        const bundle = await generateLayoutQrBundle();
        state.qr = { chunks: bundle.chunks, index: 0, transferId: bundle.transferId, layoutSignature: currentLayoutSignature() };
        setStatus("layout-qr-meta", `布局二维码：${bundle.total} 个分片，transferId=${bundle.transferId}`, "ok");
        updateQrUi();
        openLayoutQrPreviewDialog();
      } catch (e) {
        setStatus("layout-qr-meta", `布局分享失败：${e.message}`, "err");
      }
    });
    el("layout-download-qr-preview").addEventListener("click", async () => {
      if (!state.qr.chunks.length) {
        setStatus("layout-qr-meta", "请先分享布局生成二维码", "err");
        return;
      }
      try {
        const bundle = {
          chunks: state.qr.chunks.slice(),
          total: state.qr.chunks.length,
          transferId: state.qr.transferId,
          profile: el("layout-profile")?.value?.trim() || null
        };
        await downloadQrLongImage(bundle, bundle.profile);
        setStatus("layout-qr-meta", `已下载 PNG 长图：${bundle.total} 个分片，transferId=${bundle.transferId}`, "ok");
      } catch (e) {
        setStatus("layout-qr-meta", `长图导出失败：${e.message}`, "err");
      }
    });
    el("layout-import-qr-image").addEventListener("click", () => {
      const input = el("layout-import-qr-image-file");
      if (!input) return;
      input.value = "";
      input.click();
    });
    el("layout-import-qr-image-file").addEventListener("change", async (ev) => {
      const file = ev.target && ev.target.files ? ev.target.files[0] : null;
      if (!file) return;
      if (state.qrImportRunning) {
        setStatus("layout-qr-meta", "已有导入任务在进行，请稍后重试", "err");
        return;
      }
      state.qrImportRunning = true;
      try {
        await importLayoutFromQrLongImage(file);
      } catch (e) {
        setStatus("layout-qr-meta", `长图导入失败：${e.message}`, "err");
      } finally {
        state.qrImportRunning = false;
        const input = el("layout-import-qr-image-file");
        if (input) input.value = "";
      }
    });
    el("layout-prev-qr").addEventListener("click", () => {
      if (!state.qr.chunks.length) return;
      state.qr.index = (state.qr.index - 1 + state.qr.chunks.length) % state.qr.chunks.length;
      updateQrUi();
    });
    el("layout-next-qr").addEventListener("click", () => {
      if (!state.qr.chunks.length) return;
      state.qr.index = (state.qr.index + 1) % state.qr.chunks.length;
      updateQrUi();
    });
  }

  function setupThemeQrActions() {
    el("theme-share-current").addEventListener("click", async () => {
      try {
        const theme = currentThemeEntry();
        if (!theme) throw new Error("未找到当前主题");
        if (themeHasResources(theme)) {
          await exportThemeAsZip(theme);
          setStatus("theme-qr-meta", `已下载主题 ZIP：${theme.name}`, "ok");
          return;
        }
        const bundle = await generateThemeQrBundle();
        state.themeQr = {
          chunks: bundle.chunks,
          index: 0,
          transferId: bundle.transferId,
          themeSignature: currentThemeSignature()
        };
        setStatus("theme-qr-meta", `主题二维码：${bundle.total} 个分片，transferId=${bundle.transferId}`, "ok");
        updateThemeQrUi();
        openThemeQrPreviewDialog();
      } catch (e) {
        setStatus("theme-qr-meta", `主题分享失败：${e.message}`, "err");
      }
    });
    el("theme-download-qr-preview").addEventListener("click", async () => {
      if (!state.themeQr.chunks.length) {
        setStatus("theme-qr-meta", "请先生成主题二维码", "err");
        return;
      }
      try {
        const bundle = {
          chunks: state.themeQr.chunks.slice(),
          total: state.themeQr.chunks.length,
          transferId: state.themeQr.transferId
        };
        await downloadQrLongImage(bundle, null, TRANSFER_TYPE_THEME);
        setStatus("theme-qr-meta", `已下载主题二维码长图：${bundle.total} 个分片`, "ok");
      } catch (e) {
        setStatus("theme-qr-meta", `主题长图导出失败：${e.message}`, "err");
      }
    });
    el("theme-prev-qr").addEventListener("click", () => {
      if (!state.themeQr.chunks.length) return;
      state.themeQr.index = (state.themeQr.index - 1 + state.themeQr.chunks.length) % state.themeQr.chunks.length;
      updateThemeQrUi();
    });
    el("theme-next-qr").addEventListener("click", () => {
      if (!state.themeQr.chunks.length) return;
      state.themeQr.index = (state.themeQr.index + 1) % state.themeQr.chunks.length;
      updateThemeQrUi();
    });
  }

  function setupPopupQrActions() {
    el("popup-generate-qr").addEventListener("click", async () => {
      try {
        const bundle = await generatePopupQrBundle();
        state.popupQr = {
          chunks: bundle.chunks,
          index: 0,
          transferId: bundle.transferId,
          popupSignature: currentPopupSignature()
        };
        setStatus("popup-qr-meta", `弹出字符二维码：${bundle.total} 个分片，transferId=${bundle.transferId}`, "ok");
        updatePopupQrUi();
        openPopupQrPreviewDialog();
      } catch (e) {
        setStatus("popup-qr-meta", `生成失败：${e.message}`, "err");
      }
    });
    el("popup-download-qr-preview").addEventListener("click", async () => {
      if (!state.popupQr.chunks.length) {
        setStatus("popup-qr-meta", "请先生成弹出字符二维码", "err");
        return;
      }
      try {
        const bundle = {
          chunks: state.popupQr.chunks.slice(),
          total: state.popupQr.chunks.length,
          transferId: state.popupQr.transferId
        };
        await downloadQrLongImage(bundle, null, TRANSFER_TYPE_POPUP);
        setStatus("popup-qr-meta", `已下载弹出字符二维码长图：${bundle.total} 个分片`, "ok");
      } catch (e) {
        setStatus("popup-qr-meta", `长图导出失败：${e.message}`, "err");
      }
    });
    el("popup-prev-qr").addEventListener("click", () => {
      if (!state.popupQr.chunks.length) return;
      state.popupQr.index = (state.popupQr.index - 1 + state.popupQr.chunks.length) % state.popupQr.chunks.length;
      updatePopupQrUi();
    });
    el("popup-next-qr").addEventListener("click", () => {
      if (!state.popupQr.chunks.length) return;
      state.popupQr.index = (state.popupQr.index + 1) % state.popupQr.chunks.length;
      updatePopupQrUi();
    });
    el("popup-import-qr-image").addEventListener("click", () => {
      const input = el("popup-import-qr-image-file");
      if (!input) return;
      input.value = "";
      input.click();
    });
    el("popup-import-qr-image-file").addEventListener("change", async (ev) => {
      const file = ev.target && ev.target.files ? ev.target.files[0] : null;
      if (!file) return;
      if (state.popupImportRunning) {
        setStatus("popup-qr-meta", "已有导入任务在进行，请稍后重试", "err");
        return;
      }
      state.popupImportRunning = true;
      try {
        await importPopupFromQrLongImage(file);
      } catch (e) {
        setStatus("popup-qr-meta", `长图导入失败：${e.message}`, "err");
      } finally {
        state.popupImportRunning = false;
        const input = el("popup-import-qr-image-file");
        if (input) input.value = "";
      }
    });
  }

  function escapeHtml(s) {
    return String(s).replaceAll("&", "&amp;").replaceAll("<", "&lt;").replaceAll(">", "&gt;");
  }

  function escapeAttr(s) {
    return escapeHtml(s).replaceAll("\"", "&quot;");
  }

  function syncThemeAppSyncUiFromState() {
    el('theme-app-border-enabled').checked = !!state.themeAppSync.borderEnabled;
    el('theme-app-border-outline').checked = !!state.themeAppSync.borderOutline;
    el('theme-app-gboard-style').checked = !!state.themeAppSync.gboardStyle;
    el('theme-app-key-hgap').value = state.themeAppSync.keyHGap;
    el('theme-app-key-vgap').value = state.themeAppSync.keyVGap;
    el('theme-app-key-radius').value = state.themeAppSync.keyRadius;
    el('theme-app-punct-pos').value = state.themeAppSync.punctPos;
    syncAltLabelControls('theme-app');
    el('theme-app-border-outline').disabled = !state.themeAppSync.borderEnabled;
  }

  function syncAltLabelControls(prefix, disabled = false) {
    const cfg = state.themeAppSync;
    const fields = [["move-main-alt", "moveMainTextForAltLabel", true], ["alt-on-side", "altLabelOnSide", false], ["show-alt", "showKeyAltLabels", true]];
    fields.forEach(([suffix, prop, fallback]) => {
      const input = el(`${prefix}-${suffix}`);
      if (!input) return;
      input.checked = typeof cfg[prop] === "boolean" ? cfg[prop] : fallback;
      input.disabled = disabled;
    });
    const side = el(`${prefix}-alt-side`);
    if (side) { side.value = cfg.altLabelSide === "left" ? "left" : "right"; side.disabled = disabled || !cfg.altLabelOnSide; }
  }

  function readAltLabelControls(prefix) {
    const cfg = state.themeAppSync;
    [["move-main-alt", "moveMainTextForAltLabel"], ["alt-on-side", "altLabelOnSide"], ["show-alt", "showKeyAltLabels"]].forEach(([suffix, prop]) => {
      const input = el(`${prefix}-${suffix}`);
      if (input) cfg[prop] = !!input.checked;
    });
    const side = el(`${prefix}-alt-side`);
    if (side && ["left", "right"].includes(side.value)) cfg.altLabelSide = side.value;
  }

  function syncThemeAppSyncStateFromUi() {
    state.themeAppSync.borderEnabled = !!el('theme-app-border-enabled').checked;
    state.themeAppSync.borderOutline = state.themeAppSync.borderEnabled && !!el('theme-app-border-outline').checked;
    state.themeAppSync.gboardStyle = !!el('theme-app-gboard-style').checked;
    state.themeAppSync.keyHGap = Number(el('theme-app-key-hgap').value) || 0;
    state.themeAppSync.keyVGap = Number(el('theme-app-key-vgap').value) || 0;
    state.themeAppSync.keyRadius = Number(el('theme-app-key-radius').value) || 0;
    state.themeAppSync.punctPos = el('theme-app-punct-pos').value;
    readAltLabelControls('theme-app');
    syncThemeAppSyncUiFromState();
  }

  function setupThemeAppSyncUi() {
    [
      'theme-app-border-enabled',
      'theme-app-border-outline',
      'theme-app-gboard-style',
      'theme-app-key-hgap',
      'theme-app-key-vgap',
      'theme-app-key-radius',
      'theme-app-punct-pos',
      'theme-app-move-main-alt', 'theme-app-alt-on-side', 'theme-app-alt-side', 'theme-app-show-alt'
    ].forEach(id => {
      el(id).addEventListener('change', () => {
        syncThemeAppSyncStateFromUi();
         syncPreviewToolbarUi();
        renderLayoutPreview();
        syncSurfaceColorIndicator();
      });
    });
    syncThemeAppSyncUiFromState();
  }

  async function imeApiRequest(path, options = {}) {
    if (!IME_API_BASE) throw new Error("当前页面未配置 IME API 地址");
    const url = `${IME_API_BASE}${path}`;
    const requestHeaders = {
      ...(options.body instanceof Blob ? {} : { "Content-Type": "application/json" }),
      ...(options.headers || {})
    };
    const resp = await fetch(url, {
      cache: "no-store",
      ...options,
      headers: requestHeaders
    });
    if (!resp.ok) {
      const text = await resp.text().catch(() => "");
      let detail = "";
      try { const data = JSON.parse(text); detail = String(data.error || data.message || ""); } catch (_) {
        if (!/<(?:!doctype|html|body)\b/i.test(text)) detail = text.trim();
      }
      throw new Error(`${resp.status} ${resp.statusText}${detail ? `：${detail.slice(0, 200)}` : ""}`);
    }
    if (options.responseType === "blob") return await resp.blob();
    const contentType = String(resp.headers.get("content-type") || "").toLowerCase();
    if (contentType.includes("application/json")) return await resp.json();
    return {};
  }

  async function loadThemePackageFromIme(themeName) {
    const suffix = themeName ? `?name=${encodeURIComponent(themeName)}` : "";
    const blob = await imeApiRequest(`/api/v1/theme/package${suffix}`, {
      responseType: "blob",
      headers: { "Accept": "application/zip" }
    });
    const file = new File([blob], `${themeName || "theme"}.zip`, { type: blob.type || "application/zip" });
    return await decodeThemeFromZipFile(file);
  }

  async function enrichImeThemeDataWithPackage(themeData) {
    if (!themeData?.name) return themeData;
    try {
      const packaged = await loadThemePackageFromIme(themeData.name);
      return {
        ...themeData,
        themeArchive: packaged.themeArchive,
        themeFields: { ...themeData.themeFields, ...packaged.themeFields },
        colors: packaged.colors,
        backgroundImage: packaged.backgroundImage || "",
        backgroundImageObject: packaged.backgroundImageObject
      };
    } catch (error) {
      throw new Error(`读取主题「${themeData.name}」资源失败：${error.message}；当前主题库保持不变`);
    }
  }

  const keyboardRoleLabels = { CHINESE: "中文", ENGLISH: "英文", NUMBER: "数字", SYMBOL: "符号", FUNCTION: "功能" };
  let keyboardLibraryData = null;
  let rimeSchemaBindings = [];
  let selectedKeyboardLayoutId = "";
  let pendingImeLayoutLoad = null;
  let imeLayoutSaving = false;
  let imeLayoutSupportsUppercase = false;

  function keyboardLayoutLabel(layout) {
    const name = String(layout.name || layout.id || "");
    const alias = layout.alias && layout.alias !== name ? ` · ${layout.alias}` : "";
    return `${name}${alias}`;
  }

  function keyboardLibraryLayouts() {
    return Array.isArray(keyboardLibraryData?.layouts) ? keyboardLibraryData.layouts : [];
  }

  function keyboardLibraryGroups() {
    return keyboardLibraryLayouts()
      .filter(layout => layout.isGroup)
      .sort((a, b) => keyboardLayoutLabel(a).localeCompare(keyboardLayoutLabel(b), "zh"));
  }

  function keyboardGroupMemberIds(group) {
    const { mainId, englishId, numberId, symbolId } = group.companions || {};
    return [mainId || group.id, englishId, numberId, symbolId].filter(Boolean);
  }

  function renderImeLayoutControls() {
    const ready = !pendingImeLayoutLoad && !imeLayoutSaving
      && !!state.imeLayoutId && state.imeLayoutId === selectedKeyboardLayoutId;
    el("layout-ime-save").disabled = !ready;
    el("layout-ime-load").disabled = !IME_API_BASE || imeLayoutSaving;
    el("layout-keyboard-select").disabled = imeLayoutSaving;
    const uppercase = el("layout-uppercase-letters");
    el("layout-uppercase-row").hidden = !imeLayoutSupportsUppercase;
    uppercase.checked = state.layoutUppercaseLetters;
    uppercase.disabled = !ready;
    el("layout-reset").textContent = state.imeLayoutId ? "恢复已读取的布局" : "重置示例";
  }

  function renderKeyboardSelectors() {
    const select = el("layout-keyboard-select");
    if (keyboardLibraryData) {
      const groups = keyboardLibraryGroups();
      const memberIds = new Set(groups.flatMap(keyboardGroupMemberIds));
      const layouts = keyboardLibraryLayouts().filter(layout => !layout.isGroup || memberIds.has(layout.id));
      layouts.sort((a, b) => keyboardLayoutLabel(a).localeCompare(keyboardLayoutLabel(b), "zh"));
      if (!layouts.some(layout => layout.id === selectedKeyboardLayoutId) && !pendingImeLayoutLoad) {
        selectedKeyboardLayoutId = layouts.find(layout => layout.id === state.imeLayoutId)?.id || layouts[0]?.id || "";
      }
      select.innerHTML = Object.entries(keyboardRoleLabels).map(([role, label]) => {
        const entries = layouts.filter(layout => layout.role === role);
        if (!entries.length) return "";
        const options = entries.map(layout => `<option value="${escapeAttr(layout.id)}">${escapeHtml(keyboardLayoutLabel(layout))}</option>`);
        return `<optgroup label="${label}">${options.join("")}</optgroup>`;
      }).join("");
      select.value = selectedKeyboardLayoutId;
      el("keyboard-library-picker").hidden = !layouts.length;
      const usage = groups.filter(group => keyboardGroupMemberIds(group).includes(selectedKeyboardLayoutId));
      el("layout-keyboard-groups").textContent = usage.length
        ? `使用此键盘：${usage.map(keyboardLayoutLabel).join("、")}`
        : selectedKeyboardLayoutId ? "暂未被键盘组引用" : "";
      const exportSelect = el("keyboard-library-export-select");
      const previous = exportSelect.value;
      exportSelect.innerHTML = groups.map(group =>
        `<option value="${escapeAttr(group.id)}">${escapeHtml(keyboardLayoutLabel(group))}</option>`).join("");
      exportSelect.value = groups.find(group => group.id === previous)?.id || usage[0]?.id || groups[0]?.id || "";
      el("keyboard-library-transfer").hidden = false;
      el("keyboard-library-export-group").disabled = !groups.length;
    }
    renderImeLayoutControls();
  }

  async function loadKeyboardSelection(layoutId) {
    if (!layoutId) return;
    try {
      await loadLayoutFromIme(layoutId);
    } catch (e) {
      const previous = keyboardLibraryLayouts().find(layout => layout.id === state.imeLayoutId);
      const current = previous ? `，当前仍显示「${keyboardLayoutLabel(previous)}」` : "";
      reportLayoutImeResult(`读取失败${current}：${e.message}`, "err");
    }
  }

  function initKeyboardSelectors() {
    const select = el("layout-keyboard-select");
    select.addEventListener("change", () => { void loadKeyboardSelection(select.value); });
    el("layout-uppercase-letters").addEventListener("change", event => {
      state.layoutUppercaseLetters = event.target.checked;
      renderLayoutPreview();
      scheduleHistoryCommit();
    });
  }

  // 顶层「方案绑定」页：schemaId → 键盘组。
  function renderSchemaBindings() {
    const host = el("schema-binding-list");
    if (!host) return;
    const data = keyboardLibraryData;
    if (!data) return;
    const layouts = Array.isArray(data.layouts) ? data.layouts : [];
    const groups = layouts.filter((layout) => layout.isGroup);
    const baseSchemaBindings = Array.isArray(data.schemaBindings) ? data.schemaBindings : [];
    const mergedSchemaBindings = new Map();
    (Array.isArray(rimeSchemaBindings) ? rimeSchemaBindings : []).forEach((entry) => {
      if (entry && entry.schemaId) mergedSchemaBindings.set(entry.schemaId, entry);
    });
    baseSchemaBindings.forEach((entry) => {
      if (!entry || !entry.schemaId) return;
      const dynamicEntry = mergedSchemaBindings.get(entry.schemaId) || {};
      mergedSchemaBindings.set(entry.schemaId, {
        ...dynamicEntry,
        ...entry,
        label: entry.label || dynamicEntry.label || entry.schemaId
      });
    });
    const schemaBindings = Array.from(mergedSchemaBindings.values())
      .map((entry) => ({ ...entry, label: entry.label || entry.schemaId }));
    const groupById = new Map(groups.map((group) => [group.id, group]));
    host.innerHTML = "";
    if (!schemaBindings.length) {
      const hint = document.createElement("div");
      hint.className = "status";
      hint.textContent = "没有可绑定的输入方案。";
      host.appendChild(hint);
    }
    schemaBindings.forEach((entry) => {
      const row = document.createElement("div");
      row.className = "form-row form-inline";
      const label = document.createElement("label");
      label.textContent = `输入方案 ${entry.label || entry.schemaId}`;
      row.appendChild(label);
      const select = document.createElement("select");
      const effective = groupById.get(entry.effectiveGroupId);
      const fallback = document.createElement("option");
      fallback.value = "";
      fallback.textContent = `默认（${effective ? effective.name : "—"}）`;
      select.appendChild(fallback);
      groups.forEach((group) => {
        const option = document.createElement("option");
        option.value = group.id;
        option.textContent = keyboardLayoutLabel(group);
        select.appendChild(option);
      });
      select.value = entry.explicitGroupId || "";
      select.dataset.schemaId = entry.schemaId;
      select.addEventListener("change", async () => {
        try {
          setStatus("schema-binding-status", "正在保存方案绑定…", "");
          keyboardLibraryData = await imeApiRequest("/api/v1/keyboard/library/binding", {
            method: "PUT",
            body: JSON.stringify({ schema: entry.schemaId, layoutId: select.value || null })
          });
          renderSchemaBindings();
          setStatus("schema-binding-status", `已保存方案 ${entry.schemaId} 的键盘组绑定`, "ok");
        } catch (e) {
          setStatus("schema-binding-status", `保存方案绑定失败：${e.message}`, "err");
          renderSchemaBindings();
        }
      });
      row.appendChild(select);
      host.appendChild(row);
    });
  }

  async function refreshRimeSchemas() {
    try {
      const payload = await imeApiRequest("/api/v1/keyboard/schemes");
      rimeSchemaBindings = Array.isArray(payload.schemaBindings) ? payload.schemaBindings : [];
    } catch (_) {
      rimeSchemaBindings = [];
    }
  }

  async function refreshKeyboardLibrary() {
    keyboardLibraryData = await imeApiRequest("/api/v1/keyboard/library");
    await refreshRimeSchemas();
    renderSchemaBindings();
    renderKeyboardSelectors();
    return keyboardLibraryData;
  }
  function reportLayoutImeResult(message, mode, showInConnectionCard = true) {
    setStatus("layout-json-status", message, mode);
    setStatus("workspace-feedback", message, mode);
    if (showInConnectionCard) setStatus("layout-ime-feedback", message, mode);
  }

  async function loadLayoutFromIme(profileOverride = "", showInConnectionCard = true) {
    if (imeLayoutSaving) throw new Error("正在保存当前键盘");
    const profile = profileOverride || selectedKeyboardLayoutId;
    const query = profile ? `?profile=${encodeURIComponent(profile)}` : "";
    const request = {};
    pendingImeLayoutLoad = request;
    selectedKeyboardLayoutId = profile;
    renderKeyboardSelectors();
    reportLayoutImeResult("正在读取键盘…", "", showInConnectionCard);
    try {
      const payload = await imeApiRequest(`/api/v1/layout${query}`);
      if (pendingImeLayoutLoad !== request) return;
      const loadedId = payload?.profile;
      if (typeof loadedId !== "string" || !loadedId || (profile && loadedId !== profile)) {
        throw new Error("输入法返回了其他键盘，请刷新键盘库");
      }
      if (typeof payload.json !== "string") throw new Error("输入法没有返回布局");
      const layout = normalizeLayoutObject(JSON.parse(payload.json));
      if (!Object.hasOwn(layout, "default")) throw new Error("布局缺少默认键面");
      const switching = loadedId !== state.imeLayoutId;
      if (switching) layoutWorkspace?.suspend();
      state.layout = layout;
      state.initialLayout = deepClone(layout);
      state.imeLayoutId = loadedId;
      selectedKeyboardLayoutId = loadedId;
      imeLayoutSupportsUppercase = typeof payload.uppercaseLetters === "boolean";
      const catalogLayout = keyboardLibraryLayouts().find(entry => entry.id === loadedId);
      state.layoutUppercaseLetters = (payload.uppercaseLetters ?? catalogLayout?.uppercaseLetters) === true;
      state.initialLayoutUppercaseLetters = state.layoutUppercaseLetters;
      if (switching) {
        state.selectedBase = "default";
        state.selectedSubmode = DEFAULT_SUBMODE;
        state.editingSplit = false;
        state.previewSplit = false;
        restoreLayoutJsonDraft();
      }
      el("layout-profile").value = loadedId;
      syncLayoutUiFromState();
      reportLayoutImeResult("已从 IME 读取布局", "ok", showInConnectionCard);
    } catch (error) {
      if (pendingImeLayoutLoad === request) throw error;
    } finally {
      if (pendingImeLayoutLoad === request) {
        pendingImeLayoutLoad = null;
        renderKeyboardSelectors();
      }
    }
  }

  async function saveLayoutToIme() {
    const profile = state.imeLayoutId;
    if (pendingImeLayoutLoad || !profile || profile !== selectedKeyboardLayoutId) {
      throw new Error("请先成功读取要保存的键盘");
    }
    if (imeLayoutSaving) return;
    if (!Object.hasOwn(state.layout, "default") || baseNames().length !== 1) {
      throw new Error("当前只能保存一个键盘，请导入单键盘 JSON 或使用键盘库导入");
    }
    const { json } = currentLayoutQrPayload();
    const uppercaseLetters = state.layoutUppercaseLetters;
    const body = { profile, json };
    if (imeLayoutSupportsUppercase && uppercaseLetters !== state.initialLayoutUppercaseLetters) {
      body.uppercaseLetters = uppercaseLetters;
    }
    imeLayoutSaving = true;
    renderImeLayoutControls();
    try {
      const saved = await imeApiRequest("/api/v1/layout", { method: "PUT", body: JSON.stringify(body) });
      if (saved?.profile !== profile) throw new Error("输入法未确认保存当前键盘");
      state.initialLayout = JSON.parse(json);
      state.initialLayoutUppercaseLetters = saved.uppercaseLetters ?? uppercaseLetters;
      state.layoutUppercaseLetters = state.initialLayoutUppercaseLetters;
      renderLayoutPreview();
      reportLayoutImeResult(`布局已保存到 IME（${profile}）`, "ok");
    } finally {
      imeLayoutSaving = false;
      renderImeLayoutControls();
    }
  }

  async function loadThemePrefsFromIme() {
    const payload = await imeApiRequest("/api/v1/theme/prefs");
    if (payload && typeof payload === "object") {
      state.themeAppSync.borderEnabled = typeof payload.borderEnabled === "boolean" ? payload.borderEnabled : PREVIEW_KEY_BORDER_ENABLED;
      state.themeAppSync.borderOutline = typeof payload.borderOutline === "boolean" ? payload.borderOutline : false;
      state.themeAppSync.gboardStyle = typeof payload.gboardStyle === "boolean" ? payload.gboardStyle : false;
      state.themeAppSync.keyHGap = typeof payload.keyHGap === "number" ? payload.keyHGap : 2;
      state.themeAppSync.keyVGap = typeof payload.keyVGap === "number" ? payload.keyVGap : 3;
      state.themeAppSync.keyRadius = typeof payload.keyRadius === "number" ? payload.keyRadius : 12;
      state.themeAppSync.punctPos = typeof payload.punctPos === "string" ? payload.punctPos : "bottom";
      [["moveMainTextForAltLabel", true], ["altLabelOnSide", false], ["showKeyAltLabels", true]].forEach(([prop, fallback]) => {
        state.themeAppSync[prop] = typeof payload[prop] === "boolean" ? payload[prop] : fallback;
      });
      state.themeAppSync.altLabelSide = payload.altLabelSide === "left" ? "left" : "right";
      // 分体中缝宽度（app 端桥接若提供 splitGapPercent / splitAlignHalves 则同步；缺省保留本地值）
      if (typeof payload.splitGapPercent === "number") state.themeAppSync.splitGapPercent = payload.splitGapPercent;
      if (typeof payload.splitAlignHalves === "boolean") state.themeAppSync.splitAlignHalves = payload.splitAlignHalves;
      state.themeAppSync.previewMetrics = normalizePreviewMetrics(payload);
      syncThemeAppSyncUiFromState();
      syncPreviewToolbarUi();
      syncSurfaceColorIndicator();
      renderLayoutPreview();
    }
  }

  async function saveThemePrefsToIme() {
    await imeApiRequest("/api/v1/theme/prefs", {
      method: "PUT",
      body: JSON.stringify({
        borderEnabled: !!state.themeAppSync.borderEnabled,
        borderOutline: !!state.themeAppSync.borderOutline,
        gboardStyle: !!state.themeAppSync.gboardStyle,
        keyHGap: Number(state.themeAppSync.keyHGap) || 0,
        keyVGap: Number(state.themeAppSync.keyVGap) || 0,
        keyRadius: Number(state.themeAppSync.keyRadius) || 0,
        punctPos: state.themeAppSync.punctPos || "bottom",
        moveMainTextForAltLabel: state.themeAppSync.moveMainTextForAltLabel !== false,
        altLabelOnSide: !!state.themeAppSync.altLabelOnSide,
        altLabelSide: state.themeAppSync.altLabelSide === "left" ? "left" : "right",
        showKeyAltLabels: state.themeAppSync.showKeyAltLabels !== false,
        splitGapPercent: Math.round(Number(state.themeAppSync.splitGapPercent) || 20),
        splitAlignHalves: state.themeAppSync.splitAlignHalves !== false
      })
    });
  }
  async function loadThemeFromIme() {
    const payload = await imeApiRequest("/api/v1/theme");
    const themeList = Array.isArray(payload.themes) && payload.themes.length
      ? payload.themes
      : [payload.theme || payload];
    const builtinCatalog = createBuiltinThemeCatalog();
    const dedup = new Map();
    for (const item of themeList) {
      if (item?.builtin === true) continue;
      const normalized = normalizeImportedThemePayload(item);
      if (!normalized?.name) continue;
      if (dedup.has(normalized.name)) continue;
      const enriched = await enrichImeThemeDataWithPackage(normalized);
      dedup.set(enriched.name, enriched);
    }
    const customCatalog = Array.from(dedup.values()).map((themeData) => ({
      ...copyThemeCompatibilityState(themeData),
      id: `custom-${Math.random().toString(36).slice(2, 10)}`,
      name: themeData.name,
      imeOriginalName: themeData.name,
      builtin: false,
      isDark: !!themeData.isDark,
      colors: normalizeThemeColors(themeData.colors),
      backgroundImage: typeof themeData.backgroundImage === "string" ? themeData.backgroundImage : "",
      backgroundImageObject: themeData.backgroundImageObject ? deepClone(themeData.backgroundImageObject) : null
    }));
    state.themeCatalog = [...customCatalog, ...builtinCatalog];
    const activeName = String(payload.activeThemeName || "").trim();
    if (activeName) {
      const match = state.themeCatalog.find((item) => item.name === activeName);
      if (match) state.selectedThemeId = match.id;
    }
    if (!state.themeCatalog.find((item) => item.id === state.selectedThemeId)) {
      state.selectedThemeId = state.themeCatalog[0]?.id || "";
    }
    renderThemeList();
    renderThemeEditor();
    syncThemeJsonFromState();
    syncLayoutUiFromState();
    setStatus("theme-editor-status", `已从 IME 读取 ${customCatalog.length} 个自定义主题`, "ok");
  }

  async function saveThemeToIme() {
    const current = currentThemeEntry();
    if (!current || current.builtin) {
      throw new Error("内置主题不可直接保存到 IME，请先复制为自定义主题");
    }
    if (current.themeArchive?.manifest) {
      throw new Error("当前手机网页接口仅支持单主题 ZIP；请导出完整 .tgskin 包，再从手机主题页导入全部配色与组件");
    }
    const payload = buildAppThemeDefinition(current);
    const oldName = (typeof current.imeOriginalName === "string" && current.imeOriginalName !== current.name)
      ? current.imeOriginalName
      : "";
    if (themeHasResources(current)) {
      const zipBlob = await buildThemeZipBlob({
        ...current,
        colors: deepClone(current.colors),
        backgroundImageObject: current.backgroundImageObject ? deepClone(current.backgroundImageObject) : null
      });
      await imeApiRequest(`/api/v1/theme/package?name=${encodeURIComponent(current.name)}`, {
        method: "PUT",
        body: zipBlob,
        headers: { "Content-Type": "application/zip" }
      });
    } else {
      await imeApiRequest("/api/v1/theme", {
        method: "PUT",
        body: JSON.stringify({ theme: payload })
      });
    }
    if (oldName) {
      try {
        await imeApiRequest(`/api/v1/theme?name=${encodeURIComponent(oldName)}`, { method: "DELETE" });
      } catch (_) { /* best-effort: old theme data removal may not be supported */ }
      try {
        await imeApiRequest(`/api/v1/theme/package?name=${encodeURIComponent(oldName)}`, { method: "DELETE" });
      } catch (_) { /* best-effort: old package removal may not be supported */ }
    }
    // After save, record current name as the IME original name so that
    // subsequent rename+save can detect the old name and delete it.
    current.imeOriginalName = current.name;
    setStatus("theme-editor-status", `主题已保存到 IME：${payload.name || ""}`, "ok");
    setStatus("theme-qr-meta", `主题已保存到 IME：${payload.name || ""}`, "ok");
  }

  async function loadPopupFromIme() {
    const payload = await imeApiRequest("/api/v1/popup");
    const raw = typeof payload.json === "string" ? payload.json : "{}";
    state.popupEntries = normalizePopupEntries(JSON.parse(raw));
    renderPopupEditor();
    syncPopupJsonFromState();
    syncLayoutUiFromState();
    setStatus("popup-editor-status", `已从 IME 读取 ${Object.keys(state.popupEntries).length} 条映射`, "ok");
  }

  async function savePopupToIme() {
    const jsonText = `${prettyJson(state.popupEntries)}\n`;
    await imeApiRequest("/api/v1/popup", {
      method: "PUT",
      body: JSON.stringify({ json: jsonText })
    });
    setStatus("popup-editor-status", "弹出字符映射已保存到 IME", "ok");
  }

  function setupImeBridgeActions() {
    const hasApi = !!IME_API_BASE;
    [
      "layout-ime-load", "layout-ime-save",
      "theme-ime-load", "theme-ime-save",
      "popup-ime-load", "popup-ime-save",
      "icon-theme-ime-load", "icon-theme-ime-save",
      "keyboard-library-import-file", "keyboard-library-export-group"
    ].forEach((id) => {
      const node = el(id);
      if (node) node.disabled = !hasApi;
    });
    renderImeLayoutControls();
    if (!hasApi) return;
    el("layout-ime-load")?.addEventListener("click", async () => {
      try {
        await loadLayoutFromIme("", true);
      } catch (e) {
        reportLayoutImeResult(`读取失败：${e.message}`, "err");
      }
    });
    el("layout-ime-save")?.addEventListener("click", async () => {
      try {
        await saveLayoutToIme();
      } catch (e) {
        reportLayoutImeResult(`保存失败：${e.message}`, "err");
      }
    });
    el("schema-binding-refresh")?.addEventListener("click", async () => {
      try {
        await refreshKeyboardLibrary();
        setStatus("schema-binding-status", "方案绑定已刷新", "ok");
      } catch (e) {
        setStatus("schema-binding-status", `刷新方案绑定失败：${e.message}`, "err");
      }
    });
    el("keyboard-library-export-group")?.addEventListener("click", async () => {
      try {
        const groupId = el("keyboard-library-export-select").value;
        const group = keyboardLibraryGroups().find(candidate => candidate.id === groupId);
        if (!group) throw new Error("请选择要导出的键盘组");
        const payload = await imeApiRequest(`/api/v1/keyboard/library/export?group=${encodeURIComponent(groupId)}`);
        if (!payload || typeof payload.json !== "string" || !payload.json.trim()) throw new Error("导出内容为空");
        const safeName = String(payload.name || group.name || "keyboard-group")
          .replace(/[\\/:*?"<>|]+/g, " ")
          .replace(/\s+/g, " ")
          .trim() || "keyboard-group";
        downloadFile(`${safeName}.KeyboardLibrary.json`, payload.json.endsWith("\n") ? payload.json : `${payload.json}\n`);
        setStatus("keyboard-library-transfer-status", `已导出键盘组：${group.name}（${payload.layoutCount || 0} 个键盘）`, "ok");
      } catch (e) {
        setStatus("keyboard-library-transfer-status", `导出键盘组失败：${e.message}`, "err");
      }
    });
    el("keyboard-library-import-file")?.addEventListener("change", async (event) => {
      const input = event.target;
      const file = input?.files?.[0];
      if (!file) return;
      try {
        const text = await file.text();
        let parsed;
        try { parsed = JSON.parse(text); } catch (err) { throw new Error(`不是有效 JSON：${err.message}`); }
        const incoming = parsed && parsed.library && Array.isArray(parsed.library.layouts) ? parsed.library.layouts : null;
        if (!incoming) throw new Error("不是 KeyboardLibrary.json（需要 version 2 的 library.layouts）");
        if (!incoming.length) throw new Error("键盘库文件里没有键盘");
        const existingIds = new Set(keyboardLibraryLayouts().map((layout) => layout.id));
        const replaced = incoming.filter((layout) => existingIds.has(layout.id)).length;
        const added = incoming.length - replaced;
        const names = incoming.slice(0, 8).map((layout) => layout.name || layout.id).join("、");
        if (!confirm(`导入键盘库「${file.name}」？\n将新增 ${added} 个键盘、替换 ${replaced} 个同 id 键盘；其它键盘保持不变。\n${names}${incoming.length > 8 ? " …" : ""}`)) return;
        keyboardLibraryData = await imeApiRequest("/api/v1/keyboard/library/import", {
          method: "POST",
          body: JSON.stringify({ json: text })
        });
        renderSchemaBindings();
        const importedGroup = incoming.find((layout) => layout.role === "CHINESE" && layout.companions);
        renderKeyboardSelectors();
        const group = keyboardLibraryGroups().find(candidate => candidate.id === importedGroup?.id);
        if (group) el("keyboard-library-export-select").value = group.id;
        const keyboardId = group ? keyboardGroupMemberIds(group)[0] : selectedKeyboardLayoutId;
        if (keyboardId) await loadLayoutFromIme(keyboardId);
        setStatus("keyboard-library-transfer-status", `已导入键盘库：新增 ${added} 个、替换 ${replaced} 个键盘`, "ok");
      } catch (e) {
        setStatus("keyboard-library-transfer-status", `导入键盘库失败：${e.message}`, "err");
      } finally {
        if (input) input.value = "";
      }
    });
    el("theme-ime-load")?.addEventListener("click", async () => {
      try {
        await loadThemeFromIme();
        await loadThemePrefsFromIme();
      } catch (e) {
        setStatus("theme-editor-status", `读取失败：${e.message}`, "err");
      }
    });
    el("theme-ime-save")?.addEventListener("click", async () => {
      try {
        await saveThemeToIme();
        await saveThemePrefsToIme();
      } catch (e) {
        setStatus("theme-editor-status", `保存失败：${e.message}`, "err");
        setStatus("theme-qr-meta", `保存失败：${e.message}`, "err");
      }
    });
    el("popup-ime-load")?.addEventListener("click", async () => {
      try {
        await loadPopupFromIme();
      } catch (e) {
        setStatus("popup-editor-status", `读取失败：${e.message}`, "err");
      }
    });
    el("popup-ime-save")?.addEventListener("click", async () => {
      try {
        await savePopupToIme();
      } catch (e) {
        setStatus("popup-editor-status", `保存失败：${e.message}`, "err");
      }
    });
  }

  async function autoLoadImeDataOnStartup() {
    if (!IME_API_BASE) return;
    try {
      const meta = await imeApiRequest("/api/v1/meta");
      if (meta.server !== "f5a-ime-bridge" || meta.apiVersion !== 1) throw new Error("未连接输入法");
      state.imeBridgeConnected = true;
      if (!selectedKeyboardLayoutId && typeof meta.profile === "string") selectedKeyboardLayoutId = meta.profile;
    } catch (_) {
      setStatus("layout-qr-meta", "当前为本地编辑模式。可导入、编辑和导出文件；从输入法的网页编辑入口打开后可直接读写。", "");
      return;
    }
    try {
      await refreshKeyboardLibrary();
    } catch (e) {
      setStatus("layout-json-status", `自动读取 IME 键盘库失败：${e.message}`, "err");
    }
    try {
      await loadLayoutFromIme();
    } catch (e) {
      setStatus("layout-json-status", `自动读取 IME 布局失败：${e.message}`, "err");
    }
    try {
      await loadThemeFromIme();
      await loadThemePrefsFromIme();
    } catch (e) {
      setStatus("theme-editor-status", `自动读取 IME 主题失败：${e.message}`, "err");
    }
    try {
      await loadPopupFromIme();
    } catch (e) {
      setStatus("popup-editor-status", `自动读取 IME 弹出字符失败：${e.message}`, "err");
    }
    try {
      await loadIconThemeFromIme();
    } catch (e) {
      setStatus("icon-theme-editor-status", `自动读取 IME 图标主题失败：${e.message}`, "err");
    }
  }

  // ══════════════════════════════════════════════════════════════════
  // ── Icon Theme ──
  // ══════════════════════════════════════════════════════════════════

  // Blob previews are scoped by theme, slot, file reference, and IME reload generation.
  const iconThemePreviewCache = new Map();
  const iconThemePreviewRequests = new Map();
  let iconThemePreviewGeneration = 0;
  let iconPreviewFrame = null;
  function scheduleIconPreviewRefresh() {
    if (iconPreviewFrame !== null) return;
    iconPreviewFrame = requestAnimationFrame(() => {
      iconPreviewFrame = null;
      renderLayoutPreview();
    });
  }
  function iconPreviewCacheKey(themeName, slot, value) {
    return JSON.stringify([themeName, slot, value.trim(), iconThemePreviewGeneration]);
  }
  // Set of icon values that are local blob/data URIs (need upload on save)
  function isLocalIconRef(value) { return value && (value.startsWith("blob:") || value.startsWith("data:")); }
  function isFileIconRef(value) { return value && value.startsWith("file:"); }

  function currentIconThemeEntry() {
    return state.iconThemeCatalog.find((item) => item.id === state.selectedIconThemeId) || state.iconThemeCatalog[0];
  }

  function isCurrentIconThemeEditable() {
    return !!currentIconThemeEntry() && !currentIconThemeEntry().builtin;
  }

  function nextIconThemeName(baseName, excludeId) {
    const existed = new Set(state.iconThemeCatalog.filter((item) => item.id !== excludeId).map((item) => item.name));
    if (!existed.has(baseName)) return baseName;
    let i = 2;
    while (existed.has(`${baseName} ${i}`)) i++;
    return `${baseName} ${i}`;
  }

  function generateIconThemeUuid() {
    if (window.crypto && typeof window.crypto.randomUUID === "function") return window.crypto.randomUUID();
    const seed = `${Date.now().toString(16)}${Math.random().toString(16).slice(2, 10)}`;
    return `${seed.slice(0, 8)}-${seed.slice(8, 12)}-${seed.slice(12, 16)}-${seed.slice(16, 20)}-${seed.slice(20, 32)}`;
  }

  function iconThemeCatalogSignature() {
    try { return JSON.stringify(state.iconThemeCatalog); } catch (_) { return ""; }
  }

  function iconThemeHasChanges() {
    return iconThemeCatalogSignature() !== state.initialIconThemeCatalogSignature;
  }

  function updateIconThemeManageButtons(editable) {
    ["icon-theme-rename", "icon-theme-delete"].forEach((id) => {
      const btn = el(id); if (btn) btn.hidden = !editable;
    });
  }

  function inlineSvgSource(value) {
    if (typeof value !== "string") return null;
    const clean = value.trim().replace(/^svg:\s*/i, "")
      .replace(/^(?:(?:<\?xml[^>]*\?>|<!--[\s\S]*?-->|<!DOCTYPE[^>]*>)\s*)+/i, "");
    return /^<svg(?=[\s/>])/i.test(clean) ? clean : null;
  }

  function isInlineSvgValue(value) {
    return inlineSvgSource(value) !== null;
  }

  function isInlineXmlDrawableValue(value) {
    if (!value || typeof value !== "string") return false;
    if (isInlineSvgValue(value)) return false;
    if (isFileIconRef(value)) return false;
    if (isLocalIconRef(value)) return false;
    return value.trimStart().startsWith("<");
  }

  function vectorDrawableToSvg(xml) {
    // Convert Android VectorDrawable XML to inline SVG for browser preview.
    // Android fillColor/strokeColor values (#ffffff) are tint masks, not display colors,
    // so we map them to currentColor (or "none" for #00000000).
    if (!xml || typeof xml !== "string") return "";
    const clean = xml.trim()
      .replace(/^\uFEFF/, "")
      .replace(/^<\?xml[^>]*\?>\s*/i, "")
      .replace(/^<!--[\s\S]*?-->\s*/, "");
    if (!clean.toLowerCase().includes("<vector")) return "";

    const vpMatch = clean.match(/viewportWidth\s*=\s*"(\d+)"/i);
    const vpHeight = clean.match(/viewportHeight\s*=\s*"(\d+)"/i);
    const vw = vpMatch ? vpMatch[1] : "24";
    const vh = vpHeight ? vpHeight[1] : "24";

    // Recursive converter: parse <vector>/<group>/<path> structure
    function parseTag(input, pos) {
      let out = "";
      while (pos < input.length) {
        const tagStart = input.indexOf("<", pos);
        if (tagStart === -1) break;

        // Check for closing tag
        if (input[tagStart + 1] === "/") {
          const tagEnd = input.indexOf(">", tagStart);
          if (tagEnd === -1) break;
          const tagName = input.slice(tagStart + 2, tagEnd).trim().toLowerCase();
          if (tagName === "vector" || tagName === "group") {
            pos = tagEnd + 1;
            return { svg: out, nextPos: pos };
          }
          pos = tagEnd + 1;
          continue;
        }

        const tagEnd = input.indexOf(">", tagStart);
        if (tagEnd === -1) break;

        const tagContent = input.slice(tagStart, tagEnd + 1);
        const isSelfClosing = tagContent.endsWith("/>");
        const tagMatch = tagContent.match(/^<(\w+)\b([^>]*)\/?>$/is);
        if (!tagMatch) { pos = tagEnd + 1; continue; }

        const tagName = tagMatch[1].toLowerCase();
        const attrsStr = tagMatch[2];

        if (tagName === "path") {
          const dMatch = attrsStr.match(/android:pathData\s*=\s*"([^"]*)"/i);
          if (!dMatch) { pos = tagEnd + 1; continue; }

          const fillMatch = attrsStr.match(/android:fillColor\s*=\s*"([^"]*)"/i);
          const fillTypeMatch = attrsStr.match(/android:fillType\s*=\s*"([^"]*)"/i);
          const strokeMatch = attrsStr.match(/android:strokeColor\s*=\s*"([^"]*)"/i);
          const strokeWidthMatch = attrsStr.match(/android:strokeWidth\s*=\s*"([^"]*)"/i);
          const strokeLineCapMatch = attrsStr.match(/android:strokeLineCap\s*=\s*"([^"]*)"/i);

          let pathAttrs = ` d="${dMatch[1]}"`;

          if (fillMatch) {
            pathAttrs += fillMatch[1] === "#00000000" ? ` fill="none"` : ` fill="currentColor"`;
          } else {
            pathAttrs += ` fill="currentColor"`;
          }

          if (fillTypeMatch && fillTypeMatch[1].toLowerCase() === "evenodd") {
            pathAttrs += ` fill-rule="evenodd"`;
          }

          if (strokeMatch) {
            if (strokeMatch[1] !== "#00000000") {
              pathAttrs += ` stroke="currentColor"`;
            }
          }
          if (strokeWidthMatch) pathAttrs += ` stroke-width="${strokeWidthMatch[1]}"`;
          if (strokeLineCapMatch) pathAttrs += ` stroke-linecap="${strokeLineCapMatch[1]}"`;

          out += `<path${pathAttrs}/>`;
          pos = tagEnd + 1;
        } else if (tagName === "group") {
          // Parse group attributes for transform.
          // SVG applies transforms right-to-left, Android left-to-right.
          // So we reverse: Android "scaleX=0.5 translateX=12" → SVG translate(12,0) scale(0.5,0.5)
          let transformParts = [];
          const scaleX = attrsStr.match(/android:scaleX\s*=\s*"([^"]*)"/i);
          const scaleY = attrsStr.match(/android:scaleY\s*=\s*"([^"]*)"/i);
          const tx = attrsStr.match(/android:translateX\s*=\s*"([^"]*)"/i);
          const ty = attrsStr.match(/android:translateY\s*=\s*"([^"]*)"/i);
          // Push in reverse order: translate first (SVG left), scale last (SVG right)
          if (tx || ty) {
            transformParts.push(`translate(${tx ? tx[1] : "0"},${ty ? ty[1] : "0"})`);
          }
          if (scaleX || scaleY) {
            transformParts.push(`scale(${scaleX ? scaleX[1] : "1"},${scaleY ? scaleY[1] : "1"})`);
          }
          const transformStr = transformParts.length > 0 ? ` transform="${transformParts.join(" ")}"` : "";

          if (isSelfClosing) {
            pos = tagEnd + 1;
            continue;
          }

          const result = parseTag(input, tagEnd + 1);
          const children = result.svg;
          pos = result.nextPos;
          if (children.trim()) {
            out += `<g${transformStr}>${children}</g>`;
          }
        } else if (tagName === "vector") {
          // top-level <vector> — recurse into children
          if (isSelfClosing) { pos = tagEnd + 1; continue; }
          const result = parseTag(input, tagEnd + 1);
          out += result.svg;
          pos = result.nextPos;
        } else {
          pos = tagEnd + 1;
        }
      }
      return { svg: out, nextPos: pos };
    }

    const result = parseTag(clean, 0);
    if (!result.svg.trim()) return "";
    return `<svg viewBox="0 0 ${vw} ${vh}" width="20" height="20" xmlns="http://www.w3.org/2000/svg">${result.svg}</svg>`;
  }

  async function fetchIconFilePreview(themeName, slot, value) {
    if (!IME_API_BASE) return null;
    const cacheKey = iconPreviewCacheKey(themeName, slot, value);
    const cached = iconThemePreviewCache.get(cacheKey);
    if (cached) return cached;
    if (iconThemePreviewRequests.has(cacheKey)) return iconThemePreviewRequests.get(cacheKey);
    const generation = iconThemePreviewGeneration;
    const request = (async () => {
      try {
        const resp = await fetch(`${IME_API_BASE}/api/v1/icon-theme/preview?theme=${encodeURIComponent(themeName)}&slot=${encodeURIComponent(slot)}`);
        if (!resp.ok) return null;
        const blob = await resp.blob();
        if (generation !== iconThemePreviewGeneration) return null;
        const url = URL.createObjectURL(blob);
        iconThemePreviewCache.set(cacheKey, url);
        const current = currentIconThemeEntry();
        // A late response for an old theme/slot must not overwrite the current preview.
        if (current?.name === themeName && current.icons?.[slot]?.trim() === value.trim()) {
          refreshSlotPreviewInDom(slot, url);
          scheduleIconPreviewRefresh();
        }
        return url;
      } catch (_) { return null; }
      finally { iconThemePreviewRequests.delete(cacheKey); }
    })();
    iconThemePreviewRequests.set(cacheKey, request);
    return request;
  }

  function resolveIconSlotDisplayUrl(themeName, slot, value) {
    if (!value) return null;
    if (isLocalIconRef(value)) return value;
    if (isFileIconRef(value)) {
      const cacheKey = iconPreviewCacheKey(themeName, slot, value);
      const cached = iconThemePreviewCache.get(cacheKey);
      if (cached) return cached;
      // trigger async fetch and return null; caller should handle async update
      fetchIconFilePreview(themeName, slot, value);
      return null;
    }
    const svg = inlineSvgSource(value);
    if (svg) return "svg:" + svg;
    return null;
  }

  function refreshSlotPreviewInDom(slot, url) {
    const rows = document.querySelectorAll(`.icon-slot-row[data-slot="${CSS.escape(slot)}"]`);
    rows.forEach((row) => {
      const preview = row.querySelector(".icon-slot-custom-preview");
      if (preview) {
        preview.innerHTML = `<img src="${escapeAttr(url)}" alt="" style="max-width:100%;max-height:100%;object-fit:contain;">`;
      }
    });
  }

  function renderIconThemeSlotPreviewHtml(slot, value, themeName) {
    if (!value) return `<span style="color:var(--text-dim);font-size:11px;">--</span>`;
    if (isLocalIconRef(value)) {
      return `<img src="${escapeAttr(value)}" alt="" style="max-width:100%;max-height:100%;object-fit:contain;" data-slot-preview="${escapeAttr(slot)}">`;
    }
    if (isFileIconRef(value)) {
      const cacheKey = iconPreviewCacheKey(themeName, slot, value);
      const cached = iconThemePreviewCache.get(cacheKey);
      if (cached) {
        return `<img src="${escapeAttr(cached)}" alt="" style="max-width:100%;max-height:100%;object-fit:contain;">`;
      }
      // trigger async fetch
      if (IME_API_BASE) {
        fetchIconFilePreview(themeName, slot, value);
      }
      return `<span style="font-size:10px;color:var(--ok);" data-slot="${escapeAttr(slot)}" class="icon-file-placeholder">PNG</span>`;
    }
    if (isInlineSvgValue(value)) {
      return renderSvgPreviewHtml(value);
    }
    if (isInlineXmlDrawableValue(value)) {
      const svg = vectorDrawableToSvg(value);
      if (svg) return renderSvgPreviewHtml(svg);
      return `<span style="font-size:10px;color:var(--accent);">XML</span>`;
    }
    return `<span style="font-size:13px;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;">${escapeHtml(value.substring(0, 4))}</span>`;
  }

  function renderSvgPreviewHtml(svg) {
    // SVG 只作为图片加载：脚本、事件、foreignObject 都不能访问编辑器 DOM。
    // 不用正则「净化」后内联；原始文本仍保留在主题中供编辑与导出。
    const source = encodeURIComponent(inlineSvgSource(svg) || String(svg).trim());
    return `<img class="icon-svg-preview" data-svg-source="${escapeAttr(source)}" src="${escapeAttr(svgPreviewDataUrl(svg))}" alt="SVG 图标" style="width:100%;height:100%;object-fit:contain;">`;
  }

  function svgPreviewDataUrl(svg) {
    // 简写 SVG 原来由 HTML 补上命名空间、继承文字颜色；独立图片需显式提供。
    // 这里只补显示属性，安全隔离仍由 img 的图片加载上下文保证。
    const color = typeof getComputedStyle === "function"
      ? getComputedStyle(document.body).getPropertyValue("--text").trim() : "#e8ebf2";
    const preview = (inlineSvgSource(svg) || String(svg).trim()).replace(/<svg\b(?:"[^"]*"|'[^']*'|[^'">])*>/i, (tag) => {
      let attrs = "";
      if (!/\sxmlns\s*=/.test(tag)) attrs += ` xmlns="http://www.w3.org/2000/svg"`;
      if (!/\scolor\s*=/.test(tag)) attrs += ` color="${escapeAttr(color || "#e8ebf2")}"`;
      return tag.replace(/\s*\/?>$/, (end) => `${attrs}${end}`);
    });
    return `data:image/svg+xml;charset=utf-8,${encodeURIComponent(preview)}`;
  }

  function buildIconThemeThumbnailHtml(icons) {
    const svgSlots = iconThemeSlotsAll.filter((slot) => isInlineSvgValue(icons[slot]));
    const pngSlots = iconThemeSlotsAll.filter((slot) => isFileIconRef(icons[slot]) || isLocalIconRef(icons[slot]));
    const chosen = [...svgSlots, ...pngSlots].slice(0, 4);
    if (!chosen.length) return `<span style="color:var(--text-dim);font-size:11px;">无图标</span>`;
    return chosen.map((slot) => {
      const v = icons[slot];
      if (isInlineSvgValue(v)) return `<div class="icon-theme-card-preview-cell" title="${escapeAttr(slot)}">${renderSvgPreviewHtml(v)}</div>`;
      if (isFileIconRef(v) || isLocalIconRef(v)) return `<div class="icon-theme-card-preview-cell" title="${escapeAttr(slot)}"><span style="color:var(--ok);font-size:11px;">PNG</span></div>`;
      return `<div class="icon-theme-card-preview-cell" title="${escapeAttr(slot)}"><span style="color:var(--accent);font-size:11px;">✦</span></div>`;
    }).join("");
  }

  function filterIconThemeCatalog(catalog) {
    const query = String(state.iconThemeListFilter || "").trim().toLowerCase();
    return (catalog || []).filter((theme) => {
      if (!query) return true;
      const source = theme.builtin ? (String(theme.id).indexOf("app-icon-") === 0 ? "输入法内置" : "编辑器自带") : "自定义";
      return (String(theme.name || "") + " " + source).toLowerCase().indexOf(query) >= 0;
    });
  }

  function renderIconThemeList() {
    const root = el("icon-theme-list");
    if (!root) return;
    const visible = filterIconThemeCatalog(state.iconThemeCatalog);
    const hint = el("icon-theme-count-hint");
    if (hint) {
      const total = (state.iconThemeCatalog || []).length;
      hint.textContent = visible.length === total ? `${total} 个图标主题` : `匹配 ${visible.length} / ${total} 个图标主题`;
    }
    if (!visible.length) {
      root.innerHTML = `<div class="list-empty">没有匹配的图标主题。<button type="button" class="mini-button" data-icon-filter-reset>清除筛选</button></div>`;
      bindIconThemeFilterReset(root);
      updateIconThemeManageButtons(isCurrentIconThemeEditable());
      return;
    }
    root.innerHTML = visible.map((theme) => {
      const customCount = Object.keys(theme.icons || {}).filter((k) => (theme.icons[k] || "").trim()).length;
      const isBuiltin = !!theme.builtin;
      const isApp = String(theme.id).indexOf("app-icon-") === 0;
      const isActive = theme.id === state.selectedIconThemeId;
      const sourceLabel = isApp ? "输入法内置" : (isBuiltin ? "编辑器自带" : "自定义");
      return `<button type="button" class="icon-theme-card ${isActive ? "active" : ""}" data-icon-theme-id="${escapeAttr(theme.id)}" title="${escapeAttr(theme.name)}">
        <div class="icon-theme-card-preview">${buildIconThemeThumbnailHtml(theme.icons || {})}</div>
        <div class="icon-theme-card-name">${escapeHtml(theme.name)}</div>
        <div class="icon-theme-card-count">${sourceLabel} · ${customCount} 个自定义图标</div>
      </button>`;
    }).join("");
    root.querySelectorAll(".icon-theme-card").forEach((card) => {
      card.addEventListener("click", () => {
        const id = card.dataset.iconThemeId;
        if (!id) return;
        state.selectedIconThemeId = id;
        renderIconThemeEditor();
        syncIconThemeJsonFromState();
      });
    });
    bindIconThemeFilterReset(root);
    updateIconThemeManageButtons(isCurrentIconThemeEditable());
  }

  function bindIconThemeFilterReset(root) {
    const reset = root.querySelector("[data-icon-filter-reset]");
    if (!reset) return;
    reset.addEventListener("click", () => {
      state.iconThemeListFilter = "";
      const input = el("icon-theme-filter");
      if (input) input.value = "";
      renderIconThemeList();
    });
  }

  function bindIconThemeFilter() {
    const input = el("icon-theme-filter");
    if (!input) return;
    input.addEventListener("input", () => {
      state.iconThemeListFilter = input.value || "";
      renderIconThemeList();
    });
  }


  function renderIconThemeSlots() {
    const root = el("icon-theme-slots");
    if (!root) return;
    const theme = currentIconThemeEntry();
    if (!theme) return;
    const icons = theme.icons || {};
    const query = String(state.iconThemeSlotFilter || "").trim().toLowerCase();
    const matches = (slot) => !query
      || slot.toLowerCase().indexOf(query) >= 0
      || iconThemeSlotToDisplayName(slot).toLowerCase().indexOf(query) >= 0;
    const editable = isCurrentIconThemeEditable();
    let html = "";
    let shown = 0;
    iconThemeSlotSections.forEach((section) => {
      const slots = section.slots.filter(matches);
      if (!slots.length) return;
      shown += slots.length;
      const customizedCount = slots.filter((slot) => icons[slot] && icons[slot].trim()).length;
      html += `<div class="icon-slot-section-header">${escapeHtml(section.title)} — ${customizedCount} 个已自定义</div>`;
      slots.forEach((slot) => {
        const value = icons[slot] || "";
        const hasValue = !!value.trim();
        html += `<div class="icon-slot-row" data-slot="${escapeAttr(slot)}">
          <div class="icon-slot-builtin-icon">${getDefaultSlotPreviewHtml(slot)}</div>
          <div class="icon-slot-name">${escapeHtml(iconThemeSlotToDisplayName(slot))}<span class="icon-slot-id">${escapeHtml(slot)}</span></div>
          <div class="icon-slot-custom-preview">${renderIconThemeSlotPreviewHtml(slot, value, theme.name)}</div>
          <button type="button" class="icon-slot-edit-btn" data-slot="${escapeAttr(slot)}" ${!editable ? "disabled" : ""}>${hasValue ? "✎" : "+"}</button>
        </div>`;
      });
    });
    if (!shown) {
      html = `<div class="list-empty">没有匹配的图标槽位。<button type="button" class="mini-button" data-icon-slot-filter-reset>清除筛选</button></div>`;
    }
    root.innerHTML = html;
    const hint = el("icon-theme-slot-count-hint");
    if (hint) {
      hint.textContent = query
        ? `匹配 ${shown} / ${iconThemeSlotsAll.length} 个槽位`
        : `${iconThemeSlotsAll.length} 个槽位`;
    }
    const reset = root.querySelector("[data-icon-slot-filter-reset]");
    if (reset) reset.addEventListener("click", () => {
      state.iconThemeSlotFilter = "";
      const input = el("icon-theme-slot-filter");
      if (input) input.value = "";
      renderIconThemeSlots();
    });
    root.querySelectorAll(".icon-slot-edit-btn").forEach((btn) => {
      btn.addEventListener("click", () => {
        const slot = btn.dataset.slot;
        if (slot) showIconSlotDialog(slot);
      });
    });
  }

  function bindIconThemeSlotFilter() {
    const input = el("icon-theme-slot-filter");
    if (!input) return;
    input.addEventListener("input", () => {
      state.iconThemeSlotFilter = input.value || "";
      renderIconThemeSlots();
    });
  }

  // Simple SVG icons matching the app's built-in Material drawables (24dp viewBox)
  const DEFAULT_ICON_SVGS = {
    "keys.capslock.none": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" fill-rule="evenodd" d="M12 2L2 11.8c-1.107 1.107-0.516 2.885 1 2.885h3v5.815c0 0.748 0.752 1.5 1.5 1.5h9c0.749 0 1.5-0.752 1.5-1.5V14.685h3c1 0 2.1-1.785 1-2.885L12 2zm0 2.8L20 12.685h-4v7.315H8V12.685H4L12 4.8z"/></svg>`,
    "keys.capslock.once": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M12 2L2 11.8c-1.107 1.107-0.516 2.885 1 2.885h3v5.815c0 0.748 0.752 1.5 1.5 1.5h9c0.749 0 1.5-0.752 1.5-1.5V14.685h3c1 0 2.1-1.785 1-2.885L12 2z"/></svg>`,
    "keys.capslock.lock": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M12 0L2 9.8c-1.107 1.107-0.516 2.885 1 2.885h3v5.815C6 19.248 6.752 20 7.5 20h9c0.749 0 1.5-0.752 1.5-1.5V12.685h3c1 0 2.1-1.785 1-2.885L12 0z"/><rect x="6.6" y="22" width="10.8" height="2" rx="0.4" fill="currentColor"/></svg>`,
    "keys.backspace": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M22 3H7c-.69 0-1.23.35-1.59.88L0 12l5.41 8.11c.36.53.9.89 1.59.89h15c1.1 0 2-.9 2-2V5c0-1.1-.9-2-2-2zm-3 12.59L17.59 17 14 13.41 10.41 17 9 15.59 12.59 12 9 8.41 10.41 7 14 10.59 17.59 7 19 8.41 15.41 12 19 15.59z"/></svg>`,
    "keys.return.default": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M19 7v4H5.83l3.58-3.59L8 6l-6 6 6 6 1.41-1.41L5.83 13H21V7h-2z"/></svg>`,
    "keys.return.go": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M12 4l-1.41 1.41L16.17 11H4v2h12.17l-5.58 5.59L12 20l8-8-8-8z"/></svg>`,
    "keys.return.search": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M15.5 14h-.79l-.28-.27A6.47 6.47 0 0016 9.5 6.5 6.5 0 109.5 16c1.61 0 3.09-.59 4.23-1.57l.27.28v.79l5 4.99L20.49 19l-4.99-5zm-6 0C7.01 14 5 11.99 5 9.5S7.01 5 9.5 5 14 7.01 14 9.5 11.99 14 9.5 14z"/></svg>`,
    "keys.return.send": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M2.01 21L23 12 2.01 3 2 10l15 2-15 2 .01 7z"/></svg>`,
    "keys.return.next": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M11.59 7.41L15.17 11H1v2h14.17l-3.59 3.59L13 18l6-6-6-6-1.41 1.41zM20 6v12h2V6h-2z"/></svg>`,
    "keys.return.previous": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M11.41 16.59L7.83 13H22V11H7.83l3.59-3.59L10 6l-6 6 6 6zM3 18V6H1v12z"/></svg>`,
    "keys.return.done": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M9 16.17L4.83 12l-1.42 1.41L9 19 21 7l-1.41-1.41L9 16.17z"/></svg>`,
    "keys.language": "<svg viewBox=\"0 0 33.6 33.5\" width=\"20\" height=\"20\"><g transform=\"translate(-7.2 -7.3)\"><path fill=\"currentColor\" fill-opacity=\"0.45098039215686275\" d=\"M34.8,36c.5.6,1.2,1.1,2.2,1.5s2.2.8,3.8,1.1l-.9,2c-1.5-.4-2.8-.8-3.9-1.4-1-.5-1.8-1.2-2.5-2-.6.7-1.4,1.4-2.4,2-1.1.6-2.4,1.1-4,1.5l-.9-2c1.6-.3,2.9-.7,3.9-1.2.9-.4,1.6-1,2-1.5h-5.6v-1.9h1.5v-3.8h4.6v-1.1h1.9v1.1h4.6v3.8h1.5v1.9s-5.8,0-5.8,0ZM29.7,28.7h-3.3v-1.9h3.3v-1.1h2v1.1h3.3v-1.1h2v1.1h3.3v1.9h-3.3v.8h-2v-.8h-3.3v.8h-2v-.8ZM29.8,34.2h2.5v-1.8h-2.5v1.8ZM34.3,32.3v1.8h2.5v-1.8h-2.5Z\"/><path fill=\"currentColor\" d=\"M23,20h-6.5v5.7h-2.6v-5.7h-6.7v-9.3h6.7v-3.4h2.6v3.4h6.5v9.3ZM13.9,17.3v-4.2h-4v4.2h4ZM20.4,13.2h-3.9v4.2h3.9v-4.2Z\"/><path fill=\"currentColor\" fill-opacity=\"0.45098039215686275\" d=\"M36.3,10.6h-4.6c-.8,0-1.5.7-1.5,1.5s.7,1.5,1.5,1.5h3.9c1.2,0,2.1,1,2.1,2.1v.6h0v3.3c0,.8.7,1.5,1.5,1.5s1.5-.7,1.5-1.5v-4.5c0-2.4-2-4.5-4.5-4.5h.1Z\"/><path fill=\"currentColor\" fill-opacity=\"0.45098039215686275\" d=\"M13.3,40.8h4.6c.8,0,1.5-.7,1.5-1.5s-.7-1.5-1.5-1.5h-3.9c-1.2,0-2.1-1-2.1-2.1v-.6h0v-3.3c0-.8-.7-1.5-1.5-1.5s-1.5.7-1.5,1.5v4.5c0,2.4,2,4.5,4.5,4.5,0,0-.1,0-.1,0Z\"/></g></svg>",
    "keys.language_ascii": "<svg viewBox=\"0 0 33.6 33.5\" width=\"20\" height=\"20\"><g transform=\"translate(-7.2 -7.3)\"><g transform=\"translate(-21.153424658 -24.225333333) scale(1.082191781 1.226666667)\"><path fill=\"currentColor\" d=\"M34.8,36c.5.6,1.2,1.1,2.2,1.5s2.2.8,3.8,1.1l-.9,2c-1.5-.4-2.8-.8-3.9-1.4-1-.5-1.8-1.2-2.5-2-.6.7-1.4,1.4-2.4,2-1.1.6-2.4,1.1-4,1.5l-.9-2c1.6-.3,2.9-.7,3.9-1.2.9-.4,1.6-1,2-1.5h-5.6v-1.9h1.5v-3.8h4.6v-1.1h1.9v1.1h4.6v3.8h1.5v1.9s-5.8,0-5.8,0ZM29.7,28.7h-3.3v-1.9h3.3v-1.1h2v1.1h3.3v-1.1h2v1.1h3.3v1.9h-3.3v.8h-2v-.8h-3.3v.8h-2v-.8ZM29.8,34.2h2.5v-1.8h-2.5v1.8ZM34.3,32.3v1.8h2.5v-1.8h-2.5Z\"/></g><g transform=\"translate(19.546835443 19.748913043) scale(0.924050633 0.815217391)\"><path fill=\"currentColor\" fill-opacity=\"0.45098039215686275\" d=\"M23,20h-6.5v5.7h-2.6v-5.7h-6.7v-9.3h6.7v-3.4h2.6v3.4h6.5v9.3ZM13.9,17.3v-4.2h-4v4.2h4ZM20.4,13.2h-3.9v4.2h3.9v-4.2Z\"/></g><path fill=\"currentColor\" fill-opacity=\"0.45098039215686275\" d=\"M36.3,10.6h-4.6c-.8,0-1.5.7-1.5,1.5s.7,1.5,1.5,1.5h3.9c1.2,0,2.1,1,2.1,2.1v.6h0v3.3c0,.8.7,1.5,1.5,1.5s1.5-.7,1.5-1.5v-4.5c0-2.4-2-4.5-4.5-4.5h.1Z\"/><path fill=\"currentColor\" fill-opacity=\"0.45098039215686275\" d=\"M13.3,40.8h4.6c.8,0,1.5-.7,1.5-1.5s-.7-1.5-1.5-1.5h-3.9c-1.2,0-2.1-1-2.1-2.1v-.6h0v-3.3c0-.8-.7-1.5-1.5-1.5s-1.5.7-1.5,1.5v4.5c0,2.4,2,4.5,4.5,4.5,0,0-.1,0-.1,0Z\"/></g></svg>",
    "keys.quickphrase": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M6 17h3l2-4V7H5v6h3l-2 4zm8 0h3l2-4V7h-6v6h3l-2 4z"/></svg>`,
    "keys.space": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M18 9v4H6V9H4v6h16V9h-2z"/></svg>`,
    "keys.numpad": `<svg viewBox="0 0 24 24" width="20" height="20"><g fill="currentColor"><rect x="4" y="2" width="4" height="4" rx="1"/><rect x="10" y="2" width="4" height="4" rx="1"/><rect x="16" y="2" width="4" height="4" rx="1"/><rect x="4" y="8" width="4" height="4" rx="1"/><rect x="10" y="8" width="4" height="4" rx="1"/><rect x="16" y="8" width="4" height="4" rx="1"/><rect x="4" y="14" width="4" height="4" rx="1"/><rect x="10" y="14" width="4" height="4" rx="1"/><rect x="16" y="14" width="4" height="4" rx="1"/><rect x="4" y="20" width="4" height="4" rx="1"/><rect x="10" y="20" width="10" height="4" rx="1"/></g></svg>`,
    "keys.emoji": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M11.99 2C6.47 2 2 6.48 2 12s4.47 10 9.99 10C17.52 22 22 17.52 22 12S17.52 2 11.99 2zM12 20c-4.42 0-8-3.58-8-8s3.58-8 8-8 8 3.58 8 8-3.58 8-8 8zm3.5-9c.83 0 1.5-.67 1.5-1.5S16.33 8 15.5 8 14 8.67 14 9.5s.67 1.5 1.5 1.5zm-7 0c.83 0 1.5-.67 1.5-1.5S9.33 8 8.5 8 7 8.67 7 9.5 7.67 11 8.5 11zm3.5 6.5c2.33 0 4.31-1.46 5.11-3.5H6.89c.8 2.04 2.78 3.5 5.11 3.5z"/></svg>`,
    "keys.symbols": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M10 17c0 .55-.45 1-1 1s-1-.45-1-1 .45-1 1-1 1 .45 1 1zm-3-2c-.55 0-1-.45-1-1s.45-1 1-1 1 .45 1 1-.45 1-1 1zm5-0c-.55 0-1-.45-1-1s.45-1 1-1 1 .45 1 1-.45 1-1 1zm-3-3c-.55 0-1-.45-1-1s.45-1 1-1 1 .45 1 1-.45 1-1 1zm5-0c-.55 0-1-.45-1-1s.45-1 1-1 1 .45 1 1-.45 1-1 1zm-3-3.5c-.28 0-.5-.22-.5-.5s.22-.5.5-.5.5.22.5.5-.22.5-.5.5zM9.5 11c.28 0 .5-.22.5-.5s-.22-.5-.5-.5-.5.22-.5.5.22.5.5.5zM14.5 8c.28 0 .5-.22.5-.5s-.22-.5-.5-.5-.5.22-.5.5.22.5.5.5z"/></svg>`,
    "keys.unicode": `<svg viewBox="0 0 24 24" width="20" height="20"><text x="4" y="18" font-size="16" font-weight="bold" fill="currentColor">U</text></svg>`,
    "keys.pageup": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M7.41 15.41L12 10.83l4.59 4.58L18 14l-6-6-6 6 1.41 1.41z"/></svg>`,
    "keys.pagedown": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M7.41 8.59L12 13.17l4.59-4.58L18 10l-6 6-6-6 1.41-1.41z"/></svg>`,
    "keys.cursor_up": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M7.41 15.41L12 10.83l4.59 4.58L18 14l-6-6-6 6 1.41 1.41z"/></svg>`,
    "keys.cursor_down": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M7.41 8.59L12 13.17l4.59-4.58L18 10l-6 6-6-6 1.41-1.41z"/></svg>`,
    "keys.cursor_left": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M15.41 7.41L10.83 12l4.58 4.59L14 18l-6-6 6-6 1.41 1.41z"/></svg>`,
    "keys.cursor_right": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M8.59 16.59L13.17 12 8.59 7.41 10 6l6 6-6 6-1.41-1.41z"/></svg>`,
    "keys.home": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M18.41 16.59L13.82 12l4.59-4.59L17 6l-6 6 6 6 1.41-1.41zM6 6h2v12H6V6z"/></svg>`,
    "keys.end": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M5.59 7.41L10.18 12l-4.59 4.59L7 18l6-6-6-6-1.41 1.41zM16 6h2v12h-2V6z"/></svg>`,
    "toolbar.undo": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M12.5 8c-2.65 0-5.05.99-6.9 2.6L2 7v9h9l-3.62-3.62c1.39-1.16 3.16-1.88 5.12-1.88 3.54 0 6.55 2.31 7.6 5.5l2.37-.78C21.08 11.03 17.15 8 12.5 8z"/></svg>`,
    "toolbar.redo": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M18.4 10.6C16.55 8.99 14.15 8 11.5 8c-4.65 0-8.58 3.03-9.96 7.22L3.9 16c1.05-3.19 4.05-5.5 7.6-5.5 1.95 0 3.73.72 5.12 1.88L13 16h9V7l-3.6 3.6z"/></svg>`,
    "toolbar.cursor_move": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="m17,16 l4,-4L17,8Z M7,8 l-4,4 4,4z M8,3v2h3.0137V19H8v2h3.0137,2H16V19H13.0137V5H16V3h-2.9863,-2z"/></svg>`,
    "toolbar.floating_toggle": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M20,3L4,3c-1.1,0 -1.99,0.9 -1.99,2L2,15c0,1.1 0.9,2 2,2h16c1.1,0 2,-0.9 2,-2L22,5c0,-1.1 -0.9,-2 -2,-2zM11,6h2v2h-2L11,6zM11,9h2v2h-2v-2zM8,8h2v2L8,10L8,8zM8,11h2v2L8,13v-2zM7,13L5,13v-2h2v2zM7,10L5,10L5,8h2v2zM16,17L8,17v-2h8v2zM16,11h-2v-2h2v2zM16,8h-2L14,6h2v2zM19,11h-2v-2h2v2zM19,8h-2L17,6h2v2z"/><path fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" d="M4,20 L20,20"/></svg>`,
    "toolbar.clipboard": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M16 1H4c-1.1 0-2 .9-2 2v14h2V3h12V1zm3 4H8c-1.1 0-2 .9-2 2v14c0 1.1.9 2 2 2h11c1.1 0 2-.9 2-2V7c0-1.1-.9-2-2-2zm0 16H8V7h11v14z"/></svg>`,
    "toolbar.theme_toggle": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M7.5,2C5.71,3.15 4.5,5.18 4.5,7.5C4.5,9.82 5.71,11.85 7.53,13C4.46,13 2,10.54 2,7.5A5.5,5.5 0,0,1 7.5,2M19.07,3.5L20.5,4.93L4.93,20.5L3.5,19.07L19.07,3.5M12.89,5.93L11.41,5L9.97,6L10.39,4.3L9,3.24L10.75,3.12L11.33,1.47L12,3.1L13.73,3.13L12.38,4.26L12.89,5.93M9.59,9.54L8.43,8.81L7.31,9.59L7.65,8.27L6.56,7.44L7.92,7.35L8.37,6.06L8.88,7.33L10.24,7.36L9.19,8.23L9.59,9.54M19,13.5A5.5,5.5 0,0,1 13.5,19C12.28,19 11.15,18.6 10.24,17.93L17.93,10.24C18.6,11.15 19,12.28 19,13.5M14.6,20.08L17.37,18.93L17.13,22.28L14.6,20.08M18.93,17.38L20.08,14.61L22.28,17.15L18.93,17.38M20.08,12.42L18.94,9.64L22.28,9.88L20.08,12.42M9.63,18.93L12.4,20.08L9.87,22.27L9.63,18.93Z"/></svg>`,
    /* IconTheme.kt TOOLBAR_SLOTS 有 toolbar.random_theme,f5a 之前缺;用一个 24 viewBox 的简化「骰子 + 星」代次,不必照抄 App 的 512 viewBox 多 path。 */
    "toolbar.random_theme": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M5 3h14a2 2 0 0 1 2 2v14a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2zm0 2v14h14V5H5zm3 1.4a1.6 1.6 0 1 1 0 3.2 1.6 1.6 0 0 1 0-3.2zm8 0a1.6 1.6 0 1 1 0 3.2 1.6 1.6 0 0 1 0-3.2zm-4 4a1.6 1.6 0 1 1 0 3.2 1.6 1.6 0 0 1 0-3.2zm-4 4a1.6 1.6 0 1 1 0 3.2 1.6 1.6 0 0 1 0-3.2zm8 0a1.6 1.6 0 1 1 0 3.2 1.6 1.6 0 0 1 0-3.2z"/></svg>`,
    "toolbar.more": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M6 10c-1.1 0-2 .9-2 2s.9 2 2 2 2-.9 2-2-.9-2-2-2zm12 0c-1.1 0-2 .9-2 2s.9 2 2 2 2-.9 2-2-.9-2-2-2zm-6 0c-1.1 0-2 .9-2 2s.9 2 2 2 2-.9 2-2-.9-2-2-2z"/></svg>`,
    "toolbar.language_switch": "<svg viewBox=\"0 0 33.6 33.5\" width=\"20\" height=\"20\"><g transform=\"translate(-7.2 -7.3)\"><path fill=\"currentColor\" fill-opacity=\"0.45098039215686275\" d=\"M34.8,36c.5.6,1.2,1.1,2.2,1.5s2.2.8,3.8,1.1l-.9,2c-1.5-.4-2.8-.8-3.9-1.4-1-.5-1.8-1.2-2.5-2-.6.7-1.4,1.4-2.4,2-1.1.6-2.4,1.1-4,1.5l-.9-2c1.6-.3,2.9-.7,3.9-1.2.9-.4,1.6-1,2-1.5h-5.6v-1.9h1.5v-3.8h4.6v-1.1h1.9v1.1h4.6v3.8h1.5v1.9s-5.8,0-5.8,0ZM29.7,28.7h-3.3v-1.9h3.3v-1.1h2v1.1h3.3v-1.1h2v1.1h3.3v1.9h-3.3v.8h-2v-.8h-3.3v.8h-2v-.8ZM29.8,34.2h2.5v-1.8h-2.5v1.8ZM34.3,32.3v1.8h2.5v-1.8h-2.5Z\"/><path fill=\"currentColor\" d=\"M23,20h-6.5v5.7h-2.6v-5.7h-6.7v-9.3h6.7v-3.4h2.6v3.4h6.5v9.3ZM13.9,17.3v-4.2h-4v4.2h4ZM20.4,13.2h-3.9v4.2h3.9v-4.2Z\"/><path fill=\"currentColor\" fill-opacity=\"0.45098039215686275\" d=\"M36.3,10.6h-4.6c-.8,0-1.5.7-1.5,1.5s.7,1.5,1.5,1.5h3.9c1.2,0,2.1,1,2.1,2.1v.6h0v3.3c0,.8.7,1.5,1.5,1.5s1.5-.7,1.5-1.5v-4.5c0-2.4-2-4.5-4.5-4.5h.1Z\"/><path fill=\"currentColor\" fill-opacity=\"0.45098039215686275\" d=\"M13.3,40.8h4.6c.8,0,1.5-.7,1.5-1.5s-.7-1.5-1.5-1.5h-3.9c-1.2,0-2.1-1-2.1-2.1v-.6h0v-3.3c0-.8-.7-1.5-1.5-1.5s-1.5.7-1.5,1.5v4.5c0,2.4,2,4.5,4.5,4.5,0,0-.1,0-.1,0Z\"/></g></svg>",
    "toolbar.language_switch_ascii": "<svg viewBox=\"0 0 33.6 33.5\" width=\"20\" height=\"20\"><g transform=\"translate(-7.2 -7.3)\"><g transform=\"translate(-21.153424658 -24.225333333) scale(1.082191781 1.226666667)\"><path fill=\"currentColor\" d=\"M34.8,36c.5.6,1.2,1.1,2.2,1.5s2.2.8,3.8,1.1l-.9,2c-1.5-.4-2.8-.8-3.9-1.4-1-.5-1.8-1.2-2.5-2-.6.7-1.4,1.4-2.4,2-1.1.6-2.4,1.1-4,1.5l-.9-2c1.6-.3,2.9-.7,3.9-1.2.9-.4,1.6-1,2-1.5h-5.6v-1.9h1.5v-3.8h4.6v-1.1h1.9v1.1h4.6v3.8h1.5v1.9s-5.8,0-5.8,0ZM29.7,28.7h-3.3v-1.9h3.3v-1.1h2v1.1h3.3v-1.1h2v1.1h3.3v1.9h-3.3v.8h-2v-.8h-3.3v.8h-2v-.8ZM29.8,34.2h2.5v-1.8h-2.5v1.8ZM34.3,32.3v1.8h2.5v-1.8h-2.5Z\"/></g><g transform=\"translate(19.546835443 19.748913043) scale(0.924050633 0.815217391)\"><path fill=\"currentColor\" fill-opacity=\"0.45098039215686275\" d=\"M23,20h-6.5v5.7h-2.6v-5.7h-6.7v-9.3h6.7v-3.4h2.6v3.4h6.5v9.3ZM13.9,17.3v-4.2h-4v4.2h4ZM20.4,13.2h-3.9v4.2h3.9v-4.2Z\"/></g><path fill=\"currentColor\" fill-opacity=\"0.45098039215686275\" d=\"M36.3,10.6h-4.6c-.8,0-1.5.7-1.5,1.5s.7,1.5,1.5,1.5h3.9c1.2,0,2.1,1,2.1,2.1v.6h0v3.3c0,.8.7,1.5,1.5,1.5s1.5-.7,1.5-1.5v-4.5c0-2.4-2-4.5-4.5-4.5h.1Z\"/><path fill=\"currentColor\" fill-opacity=\"0.45098039215686275\" d=\"M13.3,40.8h4.6c.8,0,1.5-.7,1.5-1.5s-.7-1.5-1.5-1.5h-3.9c-1.2,0-2.1-1-2.1-2.1v-.6h0v-3.3c0-.8-.7-1.5-1.5-1.5s-1.5.7-1.5,1.5v4.5c0,2.4,2,4.5,4.5,4.5,0,0-.1,0-.1,0Z\"/></g></svg>",
    "toolbar.theme": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M12 22C6.49 22 2 17.51 2 12S6.49 2 12 2s10 4.04 10 9c0 3.31-2.69 6-6 6h-1.77c-.28 0-.5.22-.5.5 0 .12.05.23.13.33.41.47.64 1.06.64 1.67A2.5 2.5 0 0112 22zm0-18c-4.41 0-8 3.59-8 8s3.59 8 8 8c.28 0 .5-.22.5-.5a.54.54 0 00-.14-.35c-.41-.46-.63-1.05-.63-1.65a2.5 2.5 0 012.5-2.5H16c2.21 0 4-1.79 4-4 0-3.86-3.59-7-8-7z"/><circle cx="6.5" cy="11.5" r="1.5" fill="currentColor"/><circle cx="9.5" cy="7.5" r="1.5" fill="currentColor"/><circle cx="14.5" cy="7.5" r="1.5" fill="currentColor"/><circle cx="17.5" cy="11.5" r="1.5" fill="currentColor"/></svg>`,
    "toolbar.icon_theme": `<svg viewBox="0 0 24 24" width="20" height="20"><g transform="translate(0,0) scale(0.5)"><path fill="currentColor" d="M20,5L4,5c-1.1,0 -1.99,0.9 -1.99,2L2,17c0,1.1 0.9,2 2,2h16c1.1,0 2,-0.9 2,-2L22,7c0,-1.1 -0.9,-2 -2,-2zM11,8h2v2h-2L11,8zM11,11h2v2h-2v-2zM8,8h2v2L8,10L8,8zM8,11h2v2L8,13v-2zM7,13L5,13v-2h2v2zM7,10L5,10L5,8h2v2zM16,17L8,17v-2h8v2zM16,13h-2v-2h2v2zM16,10h-2L14,8h2v2zM19,13h-2v-2h2v2zM19,10h-2L17,8h2v2z"/></g><g transform="translate(12,0) scale(0.5)"><path fill="currentColor" d="M12,2C6.49,2 2,6.49 2,12s4.49,10 10,10c1.38,0 2.5,-1.12 2.5,-2.5c0,-0.61 -0.23,-1.2 -0.64,-1.67c-0.08,-0.1 -0.13,-0.21 -0.13,-0.33c0,-0.28 0.22,-0.5 0.5,-0.5H16c3.31,0 6,-2.69 6,-6C22,6.04 17.51,2 12,2zM17.5,13c-0.83,0 -1.5,-0.67 -1.5,-1.5c0,-0.83 0.67,-1.5 1.5,-1.5s1.5,0.67 1.5,1.5C19,12.33 18.33,13 17.5,13zM14.5,9C13.67,9 13,8.33 13,7.5C13,6.67 13.67,6 14.5,6S16,6.67 16,7.5C16,8.33 15.33,9 14.5,9zM5,11.5C5,10.67 5.67,10 6.5,10S8,10.67 8,11.5C8,12.33 7.33,13 6.5,13S5,12.33 5,11.5zM11,7.5C11,8.33 10.33,9 9.5,9S8,8.33 8,7.5C8,6.67 8.67,6 9.5,6S11,6.67 11,7.5z"/></g><g transform="translate(0,12) scale(0.5)"><path fill="currentColor" d="M12,1C10.7,1 9.5997,1.84 9.1797,3L5,3C3.9,3 3,3.9 3,5L3,20C3,21.1 3.9,22 5,22L19,22C20.1,22 21,21.1 21,20L21,5C21,3.9 20.1,3 19,3L14.8203,3C14.4003,1.84 13.3,1 12,1zM12,3A0.75,0.75 0,0 1,12.75 3.75A0.75,0.75 0,0 1,12 4.5A0.75,0.75 0,0 1,11.25 3.75A0.75,0.75 0,0 1,12 3zM5,5L7,5L7,7L17,7L17,5L19,5L19,20L5,20L5,5zM7,8.5L7,10.5L17,10.5L17,8.5L7,8.5zM7,12.5L7,14.5L17,14.5L17,12.5L7,12.5zM7,16.5L7,18.5L14,18.5L14,16.5L7,16.5z"/></g><g transform="translate(12,12) scale(0.5)"><path fill="currentColor" d="M12,15c1.66,0 2.99,-1.34 2.99,-3L15,6c0,-1.66 -1.34,-3 -3,-3S9,4.34 9,6v6c0,1.66 1.34,3 3,3zM17.3,12c0,3 -2.54,5.1 -5.3,5.1S6.7,15 6.7,12L5,12c0,3.42 2.72,6.23 6,6.72L11,22h2v-3.28c3.28,-0.48 6,-3.3 6,-6.72h-1.7z"/></g></svg>`,
    "toolbar.input_method_options": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M19.14 12.94c.04-.3.06-.61.06-.94 0-.32-.02-.64-.07-.94l2.03-1.58a.49.49 0 00.12-.61l-1.92-3.32a.49.49 0 00-.59-.22l-2.39.96c-.5-.38-1.03-.7-1.62-.94l-.36-2.54a.484.484 0 00-.48-.41h-3.84c-.24 0-.43.17-.47.41l-.36 2.54c-.59.24-1.13.57-1.62.94l-2.39-.96a.49.49 0 00-.59.22L2.74 8.87c-.12.21-.08.47.12.61l2.03 1.58c-.05.3-.07.62-.07.94s.02.64.07.94l-2.03 1.58a.49.49 0 00-.12.61l1.92 3.32c.12.22.37.29.59.22l2.39-.96c.5.38 1.03.7 1.62.94l.36 2.54c.05.24.24.41.48.41h3.84c.24 0 .44-.17.47-.41l.36-2.54c.59-.24 1.13-.56 1.62-.94l2.39.96c.22.08.47 0 .59-.22l1.92-3.32c.12-.22.07-.47-.12-.61l-2.01-1.58zM12 15.6c-1.98 0-3.6-1.62-3.6-3.6s1.62-3.6 3.6-3.6 3.6 1.62 3.6 3.6-1.62 3.6-3.6 3.6z"/></svg>`,
    "toolbar.rime_sync": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M12 4V1L8 5l4 4V6c3.31 0 6 2.69 6 6 0 1.01-.25 1.97-.7 2.8l1.46 1.46A7.93 7.93 0 0020 12c0-4.42-3.58-8-8-8zm0 14c-3.31 0-6-2.69-6-6 0-1.01.25-1.97.7-2.8L5.24 7.74A7.93 7.93 0 004 12c0 4.42 3.58 8 8 8v3l4-4-4-4v3z"/></svg>`,
    "toolbar.reload_config": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M12 4V1L8 5l4 4V6c3.31 0 6 2.69 6 6 0 1.01-.25 1.97-.7 2.8l1.46 1.46A7.93 7.93 0 0020 12c0-4.42-3.58-8-8-8zm0 14c-3.31 0-6-2.69-6-6 0-1.01.25-1.97.7-2.8L5.24 7.74A7.93 7.93 0 004 12c0 4.42 3.58 8 8 8v3l4-4-4-4v3z"/></svg>`,
    "toolbar.virtual_keyboard": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M20 5H4c-1.1 0-2 .9-2 2v10c0 1.1.9 2 2 2h16c1.1 0 2-.9 2-2V7c0-1.1-.9-2-2-2zm0 12H4V7h16v10zM9 8H7v2h2V8zm4 0h-2v2h2V8zm4 0h-2v2h2V8zm-8 4H7v2h2v-2zm4 0h-2v2h2v-2zm4 0h-2v2h2v-2z"/></svg>`,
    "toolbar.one_handed_keyboard": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M11.59 7.41L15.17 11H1v2h14.17l-3.59 3.59L13 18l6-6-6-6-1.41 1.41zM20 6v12h2V6h-2z"/></svg>`,
    "toolbar.browse_user_data": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M20 6h-8l-2-2H4c-1.1 0-2 .9-2 2v12c0 1.1.9 2 2 2h16c1.1 0 2-.9 2-2V8c0-1.1-.9-2-2-2zm0 12H4V6h5.17l2 2H20v10z"/></svg>`,
    "toolbar.settings_global": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M3 17v2h6v-2H3zM3 5v2h10V5H3zm10 16v-2h8v-2h-8v-2h-2v6h2zM7 9v2H3v2h4v2h2V9H7zm14 4v-2H11v2h10zm-6-4h2V7h4V5h-4V3h-2v6z"/></svg>`,
    "toolbar.settings_ime": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M11.99 2C6.47 2 2 6.48 2 12s4.47 10 9.99 10C17.52 22 22 17.52 22 12S17.52 2 11.99 2zm6.93 6h-2.95a15.65 15.65 0 00-1.38-3.56A8.03 8.03 0 0118.92 8zM12 4.04c.83 1.2 1.48 2.53 1.91 3.96h-3.82c.43-1.43 1.08-2.76 1.91-3.96zM4.26 14C4.1 13.36 4 12.69 4 12s.1-1.36.26-2h3.38c-.08.66-.14 1.32-.14 2s.06 1.34.14 2H4.26zm.82 2h2.95c.32 1.25.78 2.45 1.38 3.56A7.99 7.99 0 015.08 16z"/></svg>`,
    "toolbar.edit_layout": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M20 5H4c-1.1 0-2 .9-2 2v10c0 1.1.9 2 2 2h16c1.1 0 2-.9 2-2V7c0-1.1-.9-2-2-2zm0 12H4V7h16v10zM7 8H5v3h2V8zm3 0H8v3h2V8zm3 5h-2v3h2v-3zm3 0h-2v3h2v-3zm3 0h-2v3h2v-3z"/></svg>`,
    "toolbar.edit_fontset": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M9.93 13.5h4.14L12 7.98 9.93 13.5zM20 2H4c-1.1 0-2 .9-2 2v16c0 1.1.9 2 2 2h16c1.1 0 2-.9 2-2V4c0-1.1-.9-2-2-2zm-4.05 16.5l-1.14-3H9.17l-1.12 3H5.96l5.11-13h1.86l5.11 13h-2.09z"/></svg>`,
    /* App KeyboardPreviewUi.kt:653-670 的 toolbar_toggle 默认图标是 more_horiz(三个横点),不是下箭头。 */
    "system.toolbar_toggle": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M6 10c-1.1 0-2 .9-2 2s.9 2 2 2 2-.9 2-2-.9-2-2-2zm12 0c-1.1 0-2 .9-2 2s.9 2 2 2 2-.9 2-2-.9-2-2-2zm-6 0c-1.1 0-2 .9-2 2s.9 2 2 2 2-.9 2-2-.9-2-2-2z"/></svg>`,
    "system.hide_keyboard": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M7 10l5 5 5-5z"/></svg>`,
    "system.voice_input": `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M12 14c1.66 0 3-1.34 3-3V5c0-1.66-1.34-3-3-3S9 3.34 9 5v6c0 1.66 1.34 3 3 3zm-1-9c0-.55.45-1 1-1s1 .45 1 1v6c0 .55-.45 1-1 1s-1-.45-1-1V5zm6 6c0 2.76-2.24 5-5 5s-5-2.24-5-5H5c0 3.53 2.61 6.43 6 6.92V21h2v-3.08c3.39-.49 6-3.39 6-6.92h-2z"/></svg>`
  };

  // Google Material Symbols auto_awesome, as shipped by the App.
  // Copyright Google LLC; Apache-2.0, see licenses/material-symbols-LICENSE.txt.
  DEFAULT_ICON_SVGS['toolbar.ai_assistant'] = `<svg viewBox="0 0 24 24" width="20" height="20"><path fill="currentColor" d="M19,9 L17.75,6.25 15,5 17.75,3.75 19,1 20.25,3.75 23,5 20.25,6.25ZM19,23 L17.75,20.25 15,19 17.75,17.75 19,15 20.25,17.75 23,19 20.25,20.25ZM9,20 L6.5,14.5 1,12 6.5,9.5 9,4 11.5,9.5 17,12 11.5,14.5ZM9,15.15 L10,13 12.15,12 10,11 9,8.85 8,11 5.85,12 8,13ZM9,12Z"/></svg>`;

  function getDefaultSlotPreviewHtml(slot) {
    return DEFAULT_ICON_SVGS[slot] || `<svg viewBox="0 0 24 24" width="18" height="18"><circle cx="12" cy="12" r="8" fill="none" stroke="currentColor" stroke-width="2"/></svg>`;
  }

  function syncIconThemeMetadataUi() {
    const theme = currentIconThemeEntry();
    const meta = normalizeIconThemeMetadata(theme || {});
    const editable = isCurrentIconThemeEditable();
    for (const [id, value] of [["toolbar", meta.toolbarIconScale], ["key", meta.keyIconScale], ["space", meta.spaceIconScale]]) {
      const input = el("icon-theme-" + id + "-scale");
      if (input) { input.value = value === null ? "" : Math.round(value * 100); input.disabled = !editable; }
    }
    for (const category of ["function_keys", "letters", "toolbar", "system"]) {
      const input = el("icon-theme-enable-" + category);
      if (input) { input.checked = !meta.disabledCategories.includes(category); input.disabled = !editable; }
    }
  }

  function bindIconThemeMetadataUi() {
    for (const [id, field] of [["toolbar", "toolbarIconScale"], ["key", "keyIconScale"], ["space", "spaceIconScale"]]) {
      el("icon-theme-" + id + "-scale")?.addEventListener("change", event => {
        const theme = currentIconThemeEntry();
        if (!theme || !isCurrentIconThemeEditable()) return;
        const raw = event.target.value;
        theme[field] = id === "space" && raw === "" ? null : Math.min(200, Math.max(25, Number(raw) || 100)) / 100;
        syncIconThemeMetadataUi(); syncIconThemeJsonFromState(); scheduleIconPreviewRefresh();
      });
    }
    for (const category of ["function_keys", "letters", "toolbar", "system"]) {
      el("icon-theme-enable-" + category)?.addEventListener("change", event => {
        const theme = currentIconThemeEntry();
        if (!theme || !isCurrentIconThemeEditable()) return;
        const disabled = new Set(normalizeIconThemeMetadata(theme).disabledCategories);
        if (event.target.checked) disabled.delete(category); else disabled.add(category);
        theme.disabledCategories = [...disabled];
        syncIconThemeJsonFromState(); scheduleIconPreviewRefresh();
      });
    }
  }

  function renderIconThemeEditor() {
    syncIconThemeMetadataUi();
    scheduleIconPreviewRefresh();
    const editable = isCurrentIconThemeEditable();
    setIconThemeJsonEditable(editable);
    renderIconThemeList();
    renderIconThemeSlots();
    syncIconThemeJsonHeight();
    setStatus("icon-theme-editor-status", editable ? "" : "内置主题不可编辑，请先新建或导入主题", "");
  }

  function serializeCurrentIconTheme() {
    const theme = currentIconThemeEntry();
    return {
      name: theme.name, author: theme.author || "",
      version: theme.version || 1, thumbnailSvg: theme.thumbnailSvg || null,
      ...serializeIconThemeMetadata(theme),
      icons: deepClone(theme.icons || {})
    };
  }

  // 文件 / ZIP / 二维码使用 app 端 kotlinx @SerialName 名 thumbnail_svg；
  // REST 桥接（GET/PUT /api/v1/icon-theme）则用 thumbnailSvg，两条通道不要混
  function serializeIconThemeForAppFile(theme = currentIconThemeEntry()) {
    return {
      name: theme.name, author: theme.author || "",
      version: theme.version || 1, thumbnail_svg: theme.thumbnailSvg || null,
      ...serializeIconThemeMetadata(theme, true),
      icons: deepClone(theme.icons || {})
    };
  }

  // app 导出的文件用 thumbnail_svg，旧版网页导出用 thumbnailSvg，两者都认
  function readIconThemeThumbnail(parsed) {
    if (!parsed || typeof parsed !== "object") return null;
    return parsed.thumbnail_svg || parsed.thumbnailSvg || null;
  }

  function syncIconThemeJsonFromState() {
    scheduleIconPreviewRefresh();
    scheduleHistoryCommit();
    const text = `${prettyJson(serializeCurrentIconTheme())}\n`;
    const textarea = el("icon-theme-json");
    if (textarea) textarea.value = text;
    setStatus("icon-theme-json-status", "JSON 已同步", "ok");
  }

  function setIconThemeJsonEditable(editable) {
    const textarea = el("icon-theme-json");
    if (textarea) textarea.readOnly = !editable;
  }

  function syncIconThemeJsonHeight() {
    // 与弹出字符/主题 JSON 卡片同款：按主卡片实际高度撑满 JSON 编辑器，
    // 避免默认 textarea 高度太小看不清代码
    const jsonCard = el("icon-theme-json-card");
    if (!jsonCard || !jsonCard.open) return;
    const mainCard = document.querySelector(".icon-theme-main-card");
    let referenceCardHeight = Math.round(jsonCard.getBoundingClientRect().height || 0);
    if (mainCard) {
      const style = getComputedStyle(mainCard);
      const border =
        (Number.parseFloat(style.borderTopWidth || "0") || 0) +
        (Number.parseFloat(style.borderBottomWidth || "0") || 0);
      const scrollHeight = Math.round(mainCard.scrollHeight + border);
      const mainRectHeight = Math.round(mainCard.getBoundingClientRect().height || 0);
      referenceCardHeight = scrollHeight > 0 ? scrollHeight : (mainRectHeight > 0 ? mainRectHeight : referenceCardHeight);
      state.lastIconThemeJsonCardHeight = referenceCardHeight;
    }
    const summary = jsonCard.querySelector("summary");
    const status = el("icon-theme-json-status");
    const toolbar = jsonCard.querySelector(".toolbar");
    const cardStyle = getComputedStyle(jsonCard);
    const cardVerticalPadding =
      (Number.parseFloat(cardStyle.paddingTop || "0") || 0) +
      (Number.parseFloat(cardStyle.paddingBottom || "0") || 0);
    const natural = Math.floor(
      referenceCardHeight -
      cardVerticalPadding -
      (summary?.offsetHeight || 0) -
      (status?.offsetHeight || 0) -
      (toolbar?.offsetHeight || 0) -
      24
    );
    // 图标槽位网格很高，完全等高会让页面过长：跟随主卡片但不超过 85% 视口，超出部分编辑器内滚动
    const height = Math.min(natural, Math.max(420, Math.round(window.innerHeight * 0.85)));
    const textarea = el("icon-theme-json");
    if (textarea) {
      textarea.style.height = `${height}px`;
      textarea.style.maxHeight = `${height}px`;
      textarea.style.minHeight = "260px";
      textarea.style.width = "100%";
      textarea.style.overflow = "auto";
    }
  }

  let iconSlotDialogState = { slot: "", draftValue: "" };

  function showIconSlotDialog(slot) {
    const theme = currentIconThemeEntry();
    if (!theme || theme.builtin) return;
    const currentValue = (theme.icons && theme.icons[slot]) || "";
    iconSlotDialogState = { slot, draftValue: currentValue };
    const dialog = el("icon-slot-dialog");
    const title = el("icon-slot-dialog-title");
    if (title) title.textContent = `编辑图标 — ${iconThemeSlotToDisplayName(slot)}`;

    const builtinPreview = el("icon-slot-builtin-preview");
    if (builtinPreview)       builtinPreview.innerHTML = `<span style="font-size:28px;display:flex;align-items:center;justify-content:center;">${getDefaultSlotPreviewHtml(slot)}</span>`;

    const customPreview = el("icon-slot-custom-preview");
    if (customPreview) {
      const url = resolveIconSlotDisplayUrl(theme.name, slot, currentValue);
      if (!currentValue) {
        customPreview.innerHTML = `<span style="color:var(--text-dim);font-size:11px;">空</span>`;
      } else if (url && !url.startsWith("svg:")) {
        customPreview.innerHTML = `<img src="${escapeAttr(url)}" alt="" style="max-width:100%;max-height:100%;object-fit:contain;">`;
      } else if (url && url.startsWith("svg:")) {
        customPreview.innerHTML = renderSvgPreviewHtml(url.slice(4));
      } else {
        customPreview.innerHTML = renderIconThemeSlotPreviewHtml(slot, currentValue, theme.name);
      }
    }

    const supportsText = iconThemeSlotSupportsText(slot);
    const svgOnly = isIconThemeSvgOnlySlot(slot);
    const emojiRow = el("icon-slot-emoji-row");
    if (emojiRow) emojiRow.hidden = !supportsText;
    const acceptHint = el("icon-slot-file-hint");
    if (acceptHint) acceptHint.textContent = svgOnly ? "按键与文本编辑栏图标仅支持 SVG/XML" : "支持 SVG/XML/PNG";
    const fileButton = el("icon-slot-select-file");
    if (fileButton) fileButton.textContent = svgOnly ? "选择文件 (SVG/XML)" : "选择文件 (SVG/PNG/XML)";
    const emojiInput = el("icon-slot-emoji");
    if (emojiInput) {
      const isXml = isInlineSvgValue(currentValue) || isInlineXmlDrawableValue(currentValue);
      emojiInput.value = supportsText && !isXml && !isFileIconRef(currentValue) && !isLocalIconRef(currentValue) ? currentValue : "";
    }
    const svgRow = el("icon-slot-pasted-svg");
    if (svgRow) svgRow.hidden = false;
    const svgTextarea = el("icon-slot-svg-textarea");
    if (svgTextarea) svgTextarea.value = isInlineSvgValue(currentValue) || isInlineXmlDrawableValue(currentValue) ? currentValue : "";
    const fileInput = el("icon-slot-file-input");
    if (fileInput) fileInput.value = "";
    setStatus("icon-slot-status", "", "");
    if (!dialog.open) dialog.showModal();
  }

  function applyIconSlotChange(value) {
    const theme = currentIconThemeEntry();
    if (!theme || theme.builtin) return;
    const slot = iconSlotDialogState.slot;
    if (!slot) return;
    if (!theme.icons) theme.icons = {};
    const trimmed = value == null ? "" : value.trim();
    if (isIconThemeSvgOnlySlot(slot) && trimmed && !isInlineSvgValue(trimmed) && !isInlineXmlDrawableValue(trimmed)) {
      setStatus("icon-slot-status", "该槽位只接受内联 SVG/XML 图标", "err");
      return;
    }
    if (!trimmed) {
      delete theme.icons[slot];
    } else {
      theme.icons[slot] = trimmed;
    }
    iconSlotDialogState.draftValue = value || "";
    renderIconThemeSlots();
    renderIconThemeList();
    syncIconThemeJsonFromState();
    el("icon-slot-dialog").close();
    setStatus("icon-theme-editor-status", `已更新图标：${iconThemeSlotToDisplayName(slot)}`, "ok");
  }

  function handleIconSlotFileSelected(file) {
    if (!file) return;
    const slot = iconSlotDialogState.slot;
    const fileName = file.name.toLowerCase();
    const isSvg = fileName.endsWith(".svg") || file.type === "image/svg+xml";
    const isImage = file.type.startsWith("image/") && !isSvg;

    if (isIconThemeSvgOnlySlot(slot)) {
      // Keyboard keys and text editor buttons only support inline SVG/XML.
      const reader = new FileReader();
      reader.onload = () => {
        const text = reader.result;
        if (typeof text === "string" && text.trim().toLowerCase().includes("<svg")) {
          applyIconSlotChange(text.trim());
        } else if (typeof text === "string" && text.trim().toLowerCase().includes("<vector")) {
          applyIconSlotChange(text.trim());
        } else {
          setStatus("icon-slot-status", "按键与文本编辑栏图标仅支持 SVG 格式", "err");
        }
      };
      reader.onerror = () => setStatus("icon-slot-status", "文件读取失败", "err");
      reader.readAsText(file);
    } else {
      if (isImage) {
        // PNG/JPEG/WebP → store as data URI
        const reader = new FileReader();
        reader.onload = () => applyIconSlotChange(reader.result);
        reader.onerror = () => setStatus("icon-slot-status", "文件读取失败", "err");
        reader.readAsDataURL(file);
      } else {
        // SVG/XML → store as text
        const reader = new FileReader();
        reader.onload = () => {
          const text = reader.result;
          if (typeof text === "string" && (text.includes("<svg") || text.includes("<vector"))) {
            applyIconSlotChange(text.trim());
          } else {
            setStatus("icon-slot-status", "不支持的文件格式，仅支持 SVG/XML/PNG", "err");
          }
        };
        reader.onerror = () => setStatus("icon-slot-status", "文件读取失败", "err");
        reader.readAsText(file);
      }
    }
  }

  // ── IME Bridge ──

  async function loadIconThemeFromIme() {
    if (!IME_API_BASE) return;
    const data = await imeApiRequest("/api/v1/icon-theme");
    if (data && Array.isArray(data.themes)) {
      state.iconThemeBridgeMetadataSupported = data.capabilities?.iconThemeMetadata === true ||
        data.themes.some(raw => ["toolbarIconScale", "toolbar_icon_scale", "keyIconScale", "key_icon_scale", "disabledCategories", "disabled_categories"].some(key => Object.hasOwn(raw, key)));
      // Invalidate late responses as well as cached blobs when reloading from IME.
      iconThemePreviewGeneration++;
      iconThemePreviewCache.forEach(url => URL.revokeObjectURL(url));
      iconThemePreviewCache.clear();
      const themes = data.themes.map((raw) => ({
        id: raw.builtin ? "builtin-default" : `custom-${generateIconThemeUuid()}`,
        name: raw.name || "Untitled",
        author: raw.author || "",
        version: raw.version || 1,
        builtin: !!raw.builtin,
        ...normalizeIconThemeMetadata(raw),
        imeIconMetadataIncomplete: !state.iconThemeBridgeMetadataSupported,
        thumbnailSvg: raw.thumbnailSvg || null,
        icons: raw.icons || {}
      }));
      if (themes.length) {
        state.iconThemeCatalog = themes;
        const activeName = data.activeThemeName || themes[0]?.name || "Default";
        const activeTheme = themes.find((t) => t.name === activeName) || themes[0];
        state.selectedIconThemeId = activeTheme?.id || "builtin-default";
        renderIconThemeEditor();
        syncIconThemeJsonFromState();
        // Prefetch file previews for current theme
        const theme = currentIconThemeEntry();
        if (theme && theme.icons) {
          for (const [slot, value] of Object.entries(theme.icons)) {
            if (isFileIconRef(value)) fetchIconFilePreview(theme.name, slot, value);
          }
        }
        setStatus("icon-theme-editor-status", state.iconThemeBridgeMetadataSupported
          ? `已从 IME 读取 ${themes.length} 个图标主题`
          : `已读取 ${themes.length} 个图标主题。当前手机接口未提供图标缩放和分类设置；请在手机导出主题包后导入，以保留完整配置。`,
          state.iconThemeBridgeMetadataSupported ? "ok" : "warn");
      }
    }
  }

  async function saveIconThemeToIme() {
    if (!IME_API_BASE) return;
    const theme = currentIconThemeEntry();
    if (!theme || theme.builtin) {
      setStatus("icon-theme-editor-status", "请先选择或新建可编辑的主题", "err");
      return;
    }
    const metadata = normalizeIconThemeMetadata(theme);
    const hasExtendedSettings = metadata.toolbarIconScale !== 1 || metadata.keyIconScale !== 1 ||
      metadata.spaceIconScale !== null || metadata.disabledCategories.length > 0 || Object.keys(metadata.iconThemeExtra).length > 0;
    if (!state.iconThemeBridgeMetadataSupported && (theme.imeIconMetadataIncomplete || hasExtendedSettings)) {
      setStatus("icon-theme-editor-status", "当前手机接口不能完整保存图标缩放和分类设置。请导出 JSON 或 ZIP，再在手机导入。", "err");
      return;
    }
    // Collect local data URIs that need uploading as files
    const icons = theme.icons || {};
    const uploads = {};
    const cleanIcons = {};
    for (const [slot, value] of Object.entries(icons)) {
      if (!value) continue;
      if (isLocalIconRef(value)) {
        // Keep as data URI; server will extract base64 and save as file
        cleanIcons[slot] = value;
        uploads[slot] = value;
      } else {
        cleanIcons[slot] = value;
      }
    }
    const payload = {
      name: theme.name,
      author: theme.author || "",
      version: theme.version || 1,
      ...serializeIconThemeMetadata(theme),
      thumbnailSvg: theme.thumbnailSvg || null,
      icons: cleanIcons
    };
    if (Object.keys(uploads).length > 0) {
      payload._uploads = uploads;
    }
    await imeApiRequest("/api/v1/icon-theme", {
      method: "PUT",
      body: JSON.stringify(payload)
    });
    // After successful save, reload to get updated file refs
    await loadIconThemeFromIme();
    setStatus("icon-theme-editor-status", "图标主题已保存到 IME", "ok");
  }

  // ── ZIP Export (matching app structure) ──

  async function exportIconThemeAsZip() {
    const theme = currentIconThemeEntry();
    if (!theme) throw new Error("no theme selected");
    const zip = new JSZip();
    const safeName = theme.name.replace(/[\\/:*?"<>|]/g, "_") || "theme";

    // Prepare normalized icons for export: local data URIs → base64 files in ZIP
    const exportIcons = {};
    const fileEntries = []; // { slot, fileName, dataBase64, mime }

    for (const [slot, value] of Object.entries(theme.icons || {})) {
      if (!value) continue;
      if (isLocalIconRef(value)) {
        const match = value.match(/^data:([^;]+);base64,(.+)$/);
        if (match) {
          const mime = match[1];
          const ext = mime.includes("png") ? "png" : mime.includes("jpeg") ? "jpg" :
            mime.includes("svg") ? "svg" : mime.includes("webp") ? "webp" : "png";
          const fileName = `${slot.replace(/[^a-zA-Z0-9_-]/g, "_")}.${ext}`;
          exportIcons[slot] = `file:button_icons/${safeName}/${fileName}`;
          fileEntries.push({ fileName, dataBase64: match[2], ext });
        }
      } else if (isFileIconRef(value)) {
        // Try to fetch the file from IME and re-pack it
        const blobUrl = await fetchIconFilePreview(theme.name, slot, value);
        if (blobUrl) {
          try {
            const resp = await fetch(blobUrl);
            const blob = await resp.blob();
            const base64 = await new Promise((resolve) => {
              const reader = new FileReader();
              reader.onload = () => resolve(reader.result.split(",")[1]);
              reader.readAsDataURL(blob);
            });
            const ext = blob.type.includes("png") ? "png" : blob.type.includes("jpeg") ? "jpg" :
              blob.type.includes("svg") ? "svg" : blob.type.includes("webp") ? "webp" : "png";
            const fileName = value.replace("file:", "").split("/").pop() || `${slot.replace(/[^a-zA-Z0-9_-]/g, "_")}.${ext}`;
            exportIcons[slot] = `file:button_icons/${safeName}/${fileName}`;
            fileEntries.push({ fileName, dataBase64: base64, ext });
          } catch (_) { exportIcons[slot] = value; }
        } else {
          exportIcons[slot] = value;
        }
      } else {
        exportIcons[slot] = value;
      }
    }

    const exportTheme = serializeIconThemeForAppFile(theme);
    exportTheme.icons = exportIcons;

    // JSON entry
    zip.file(`${safeName}.json`, JSON.stringify(exportTheme, null, 2));

    // File entries under button_icons/<safeName>/
    for (const entry of fileEntries) {
      zip.file(`button_icons/${safeName}/${entry.fileName}`, entry.dataBase64, { base64: true });
    }

    const blob = await zip.generateAsync({ type: "blob" });
    downloadBlob(`${safeName}.icon-theme.zip`, blob);
    setStatus("icon-theme-editor-status", `已导出 ZIP：${safeName}.icon-theme.zip`, "ok");
  }

  // ── ZIP Import (matching app structure) ──

  async function importIconThemeFromZipFile(file) {
    if (window.EditorLibraries) await window.EditorLibraries.ensure(["jszip"]);
    if (file.size > 16 * 1024 * 1024) throw new Error("图标主题 ZIP 超过 16 MB");
    const zip = await JSZip.loadAsync(file);
    const entries = new Map();
    const definitions = [];
    let declaredBytes = 0;
    const normalizedPath = (raw) => {
      const path = String(raw).replace(/\\/g, "/");
      if (path.startsWith("/") || /^[A-Za-z]:/.test(path) || path.split("/").includes("..")) {
        throw new Error(`ZIP 包含无效路径：${raw}`);
      }
      return path.split("/").filter((part) => part && part !== ".").join("/");
    };
    zip.forEach((relativePath, zipEntry) => {
      if (zipEntry.dir) return;
      const path = normalizedPath(zipEntry.unsafeOriginalName || relativePath);
      if (entries.has(path)) throw new Error(`ZIP 包含重复路径：${path}`);
      entries.set(path, zipEntry);
      if (path.endsWith(".json")) definitions.push(path);
      const bytes = zipEntry._data?.uncompressedSize || 0;
      if (bytes > (path.endsWith(".json") ? 1024 * 1024 : 4 * 1024 * 1024)) throw new Error(`ZIP 文件过大：${path}`);
      declaredBytes += bytes;
    });
    if (entries.size > 256 || declaredBytes > 32 * 1024 * 1024) throw new Error("图标主题 ZIP 的文件数量或解压大小超限");
    if (!definitions.length) throw new Error("ZIP 中未找到 JSON 文件");
    if (definitions.length !== 1) throw new Error("ZIP 包含多个 JSON 文件,请仅保留一份图标主题定义");
    const definitionPath = definitions[0];
    const definitionDir = definitionPath.includes("/") ? definitionPath.slice(0, definitionPath.lastIndexOf("/")) : "";
    const jsonText = await entries.get(definitionPath).async("string");
    if (new TextEncoder().encode(jsonText).length > 1024 * 1024) throw new Error("图标主题 JSON 超过 1 MB");
    const parsed = JSON.parse(jsonText);
    if (!parsed || typeof parsed !== "object" || Array.isArray(parsed) || typeof parsed.name !== "string" || !parsed.name.trim()) {
      throw new Error("图标主题必须包含非空的 name");
    }
    if (parsed.icons != null && (typeof parsed.icons !== "object" || Array.isArray(parsed.icons))) throw new Error("icons 必须是槽位到图标文本的对象");
    const icons = {};
    if (parsed.icons && typeof parsed.icons === "object") {
      for (const [slot, value] of Object.entries(parsed.icons)) {
        if (typeof value !== "string") throw new Error(`槽位 ${slot} 的图标必须是字符串`);
        if (value.startsWith("file:")) {
          // 与 ButtonIconFile.toRelative 一样,旧绝对路径取最后一个 button_icons/ 段。
          // ZIP 导出使用完整相对路径,不能按文件名后缀猜测其他目录里的同名资源。
          const rawPath = value.slice("file:".length).replace(/\\/g, "/");
          const marker = rawPath.lastIndexOf("button_icons/");
          const refPath = normalizedPath(marker >= 0 ? rawPath.slice(marker) : rawPath);
          const candidates = [...new Set([refPath, definitionDir ? `${definitionDir}/${refPath}` : refPath])]
            .filter((path) => entries.has(path) && path !== definitionPath);
          if (!candidates.length) throw new Error(`ZIP 缺少槽位 ${slot} 引用的图片：${refPath}`);
          if (candidates.length > 1) throw new Error(`槽位 ${slot} 的图片路径有歧义：${refPath}`);
          const entry = entries.get(candidates[0]);
          const ext = refPath.split(".").pop()?.toLowerCase() || "png";
          if (ext === "xml") {
            icons[slot] = await entry.async("string");
          } else {
            const b64 = await entry.async("base64");
            if (b64.length * 3 / 4 > 4 * 1024 * 1024 + 2) throw new Error(`ZIP 图片超过 4 MB：${refPath}`);
            const mime = ext === "svg" ? "image/svg+xml" : ext === "jpg" || ext === "jpeg" ? "image/jpeg" : ext === "webp" ? "image/webp" : ext === "gif" ? "image/gif" : "image/png";
            icons[slot] = `data:${mime};base64,${b64}`;
          }
        } else {
          icons[slot] = value;
        }
      }
    }

    const theme = {
      id: `custom-${generateIconThemeUuid()}`,
      name: nextIconThemeName(parsed.name || "Imported"),
      author: parsed.author || "",
      version: parsed.version || 1,
      builtin: false,
      ...normalizeIconThemeMetadata(parsed),
      thumbnailSvg: readIconThemeThumbnail(parsed),
      icons
    };
    state.iconThemeCatalog.unshift(theme);
    state.selectedIconThemeId = theme.id;
    renderIconThemeEditor();
    syncIconThemeJsonFromState();
    return theme;
  }

  // ── QR Share ──
  // 与 app 端 IconThemeQrTransferCodec 对齐：schema "f5a-icon-theme-qr-v1"、
  // 载荷 iconTheme 为 kotlinx @SerialName 形式（thumbnail_svg），缩略图剥离（同 app）

  function currentIconThemeQrPayload() {
    const theme = serializeIconThemeForAppFile();
    delete theme.thumbnail_svg;
    const payload = {
      schema: "f5a-icon-theme-qr-v1",
      iconTheme: theme
    };
    return { json: `${prettyJson(payload)}\n` };
  }

  async function generateIconThemeQrBundle() {
    const payload = currentIconThemeQrPayload();
    return await encodeJsonToChunks(payload.json, null, TRANSFER_TYPE_ICON_THEME);
  }

  function buildImportedIconThemeEntry(parsed) {
    return {
      id: `custom-${generateIconThemeUuid()}`,
      name: nextIconThemeName(parsed.name || "Imported"),
      author: parsed.author || "",
      version: parsed.version || 1,
      builtin: false,
      ...normalizeIconThemeMetadata(parsed),
      thumbnailSvg: readIconThemeThumbnail(parsed),
      icons: deepClone(parsed.icons && typeof parsed.icons === "object" ? parsed.icons : {})
    };
  }

  async function decodeIconThemeFromQrChunks(chunkTexts) {
    const decoded = await decodeQrChunksToJson(chunkTexts, TRANSFER_TYPE_ICON_THEME);
    const raw = JSON.parse(decoded.text);
    if (raw && raw.schema && raw.schema !== "f5a-icon-theme-qr-v1") {
      throw new Error(`不支持的图标主题二维码 schema：${raw.schema}`);
    }
    const iconTheme = raw && typeof raw.iconTheme === "object" ? raw.iconTheme : null;
    if (!iconTheme) throw new Error("图标主题二维码载荷无效：缺少 iconTheme");
    return { themeData: iconTheme, transferId: decoded.transferId, total: decoded.total };
  }

  async function importIconThemeFromQrLongImage(file) {
    if (!file) return;
    state.iconThemeQr = { chunks: [], index: 0, transferId: "" };
    updateIconThemeQrUi();
    setStatus("icon-theme-qr-meta", "正在读取图标主题二维码长图…", "");
    const image = await readFileAsImage(file);
    const chunkTexts = await decodeQrTextFromImage(image, (msg) => setStatus("icon-theme-qr-meta", msg, ""));
    if (!chunkTexts.length) throw new Error("未识别到有效二维码分片，请确认长图完整清晰");
    setStatus("icon-theme-qr-meta", "正在校验并解码图标主题分片…", "");
    const decoded = await decodeIconThemeFromQrChunks(chunkTexts);
    const ok = confirm(`确认导入图标主题「${decoded.themeData.name || "Imported"}」？\ntransferId=${decoded.transferId}\n分片数=${decoded.total}`);
    if (!ok) return;
    const theme = buildImportedIconThemeEntry(decoded.themeData);
    state.iconThemeCatalog.unshift(theme);
    state.selectedIconThemeId = theme.id;
    renderIconThemeEditor();
    syncIconThemeJsonFromState();
    state.iconThemeQr = { chunks: [], index: 0, transferId: "" };
    updateIconThemeQrUi();
    setStatus("icon-theme-editor-status", `已导入图标主题：${theme.name}`, "ok");
    setStatus("icon-theme-qr-meta", `导入成功：${decoded.total} 个分片，transferId=${decoded.transferId}`, "ok");
  }

  function updateIconThemeQrUi() {
    const has = state.iconThemeQr.chunks.length > 0;
    const idx = el("icon-theme-qr-index");
    if (idx) idx.textContent = `${has ? state.iconThemeQr.index + 1 : 0} / ${state.iconThemeQr.chunks.length}`;
    const canvas = el("icon-theme-qr-canvas");
    if (!canvas) return;
    // 自适应尺寸：最大为窗口宽高的80%，最小320，最大720
    const size = Math.max(320, Math.min(720, Math.floor(Math.min(window.innerWidth, window.innerHeight) * 0.8)));
    canvas.width = size;
    canvas.height = size;
    canvas.style.width = size + 'px';
    canvas.style.height = size + 'px';
    const ctx = canvas.getContext("2d");
    ctx.clearRect(0, 0, canvas.width, canvas.height);
    if (!has) return;
    const filled = makeQrCanvas(state.iconThemeQr.chunks[state.iconThemeQr.index], canvas.width);
    ctx.drawImage(filled, 0, 0);
  }

  function openIconThemeQrPreviewDialog() {
    const dialog = el("icon-theme-qr-dialog");
    if (dialog && !dialog.open) dialog.showModal();
  }

  function setupIconThemeQrActions() {
    el("icon-theme-generate-qr").addEventListener("click", async () => {
      try {
        const bundle = await generateIconThemeQrBundle();
        state.iconThemeQr = {
          chunks: bundle.chunks,
          index: 0,
          transferId: bundle.transferId
        };
        setStatus("icon-theme-qr-meta", `图标主题二维码：${bundle.total} 个分片，transferId=${bundle.transferId}`, "ok");
        updateIconThemeQrUi();
        openIconThemeQrPreviewDialog();
      } catch (e) {
        setStatus("icon-theme-qr-meta", `生成失败：${e.message}`, "err");
      }
    });
    el("icon-theme-download-qr-preview").addEventListener("click", async () => {
      if (!state.iconThemeQr.chunks.length) {
        setStatus("icon-theme-qr-meta", "请先生成图标主题二维码", "err");
        return;
      }
      try {
        const bundle = {
          chunks: state.iconThemeQr.chunks.slice(),
          total: state.iconThemeQr.chunks.length,
          transferId: state.iconThemeQr.transferId
        };
        await downloadQrLongImage(bundle, null, TRANSFER_TYPE_ICON_THEME);
        setStatus("icon-theme-qr-meta", `已下载图标主题二维码长图：${bundle.total} 个分片`, "ok");
      } catch (e) {
        setStatus("icon-theme-qr-meta", `长图导出失败：${e.message}`, "err");
      }
    });
    el("icon-theme-prev-qr").addEventListener("click", () => {
      if (!state.iconThemeQr.chunks.length) return;
      state.iconThemeQr.index = (state.iconThemeQr.index - 1 + state.iconThemeQr.chunks.length) % state.iconThemeQr.chunks.length;
      updateIconThemeQrUi();
    });
    el("icon-theme-next-qr").addEventListener("click", () => {
      if (!state.iconThemeQr.chunks.length) return;
      state.iconThemeQr.index = (state.iconThemeQr.index + 1) % state.iconThemeQr.chunks.length;
      updateIconThemeQrUi();
    });
    el("icon-theme-import-qr-image").addEventListener("click", () => {
      const input = el("icon-theme-import-qr-image-file");
      if (!input) return;
      input.value = "";
      input.click();
    });
    el("icon-theme-import-qr-image-file").addEventListener("change", async (ev) => {
      const file = ev.target && ev.target.files ? ev.target.files[0] : null;
      if (!file) return;
      if (state.iconThemeImportRunning) {
        setStatus("icon-theme-qr-meta", "已有导入任务在进行，请稍后重试", "err");
        return;
      }
      state.iconThemeImportRunning = true;
      try {
        await importIconThemeFromQrLongImage(file);
      } catch (e) {
        setStatus("icon-theme-qr-meta", `导入失败：${e.message}`, "err");
      } finally {
        state.iconThemeImportRunning = false;
        const input = el("icon-theme-import-qr-image-file");
        if (input) input.value = "";
      }
    });
  }

  function initIconThemeTab() {
    bindIconThemeMetadataUi();
    el("icon-theme-create-new").addEventListener("click", () => {
      const id = `custom-${generateIconThemeUuid()}`;
      const name = nextIconThemeName("New Theme");
      const newTheme = { id, name, author: "", version: 1, builtin: false, thumbnailSvg: null, icons: {} };
      state.iconThemeCatalog.unshift(newTheme);
      state.selectedIconThemeId = id;
      renderIconThemeEditor();
      syncIconThemeJsonFromState();
      setStatus("icon-theme-editor-status", `已创建主题：${name}`, "ok");
    });

    el("icon-theme-rename").addEventListener("click", () => {
      const theme = currentIconThemeEntry();
      if (!theme || theme.builtin) return;
      const nextName = prompt("输入新名称", theme.name);
      if (nextName == null) return;
      const trimmed = nextName.trim();
      if (!trimmed) { setStatus("icon-theme-editor-status", "名称不能为空", "err"); return; }
      const resolved = nextIconThemeName(trimmed, theme.id);
      theme.name = resolved;
      renderIconThemeEditor();
      syncIconThemeJsonFromState();
      setStatus("icon-theme-editor-status", `已重命名：${resolved}`, "ok");
    });

    el("icon-theme-delete").addEventListener("click", () => {
      const theme = currentIconThemeEntry();
      if (!theme || theme.builtin) return;
      if (!confirm(`确认删除图标主题「${theme.name}」？`)) return;
      state.iconThemeCatalog = state.iconThemeCatalog.filter((item) => item.id !== theme.id);
      state.selectedIconThemeId = state.iconThemeCatalog[0]?.id || "builtin-default";
      renderIconThemeEditor();
      syncIconThemeJsonFromState();
      setStatus("icon-theme-editor-status", `已删除主题：${theme.name}`, "ok");
    });

    el("icon-theme-export-json").addEventListener("click", () => {
      const theme = currentIconThemeEntry();
      downloadFile(`${theme.name}.icon-theme.json`, `${prettyJson(serializeIconThemeForAppFile(theme))}\n`);
      setStatus("icon-theme-editor-status", `已导出 JSON：${theme.name}`, "ok");
    });

    el("icon-theme-import-json").addEventListener("click", () => {
      const input = el("icon-theme-import-json-file");
      if (input) { input.value = ""; input.click(); }
    });

    el("icon-theme-import-json-file").addEventListener("change", async (ev) => {
      const file = ev.target.files?.[0];
      if (!file) return;
      try {
        const text = await file.text();
        const parsed = JSON.parse(text);
        const theme = {
          id: `custom-${generateIconThemeUuid()}`, name: nextIconThemeName(parsed.name || "Imported"),
          author: parsed.author || "", version: parsed.version || 1, builtin: false,
          ...normalizeIconThemeMetadata(parsed),
      thumbnailSvg: readIconThemeThumbnail(parsed), icons: parsed.icons || {}
        };
        state.iconThemeCatalog.unshift(theme);
        state.selectedIconThemeId = theme.id;
        renderIconThemeEditor(); syncIconThemeJsonFromState();
        setStatus("icon-theme-editor-status", `已导入主题：${theme.name}`, "ok");
      } catch (e) { setStatus("icon-theme-editor-status", `导入失败：${e.message}`, "err"); }
      finally { ev.target.value = ""; }
    });

    el("icon-theme-import-shared").addEventListener("click", () => {
      const input = el("icon-theme-import-file");
      if (input) { input.value = ""; input.click(); }
    });

    el("icon-theme-import-file").addEventListener("change", async (ev) => {
      const file = ev.target.files?.[0];
      if (!file) return;
      try {
        const fileName = String(file.name || "").toLowerCase();
        const isZip = file.type === "application/zip" || fileName.endsWith(".zip");
        if (isZip) {
          await importIconThemeFromZipFile(file);
          setStatus("icon-theme-editor-status", `已导入 ZIP`, "ok");
        } else {
          const text = await file.text();
          let parsed;
          try { parsed = JSON.parse(text); } catch (_) { throw new Error("不是有效的 JSON 或 ZIP 文件"); }
          const theme = {
            id: `custom-${generateIconThemeUuid()}`, name: nextIconThemeName(parsed.name || "Imported"),
            author: parsed.author || "", version: parsed.version || 1, builtin: false,
            ...normalizeIconThemeMetadata(parsed),
            thumbnailSvg: readIconThemeThumbnail(parsed), icons: parsed.icons || {}
          };
          state.iconThemeCatalog.unshift(theme);
          state.selectedIconThemeId = theme.id;
          renderIconThemeEditor(); syncIconThemeJsonFromState();
          setStatus("icon-theme-editor-status", `已导入主题：${theme.name}`, "ok");
        }
      } catch (e) { setStatus("icon-theme-editor-status", `导入失败：${e.message}`, "err"); }
      finally { ev.target.value = ""; }
    });

    // IME buttons
    el("icon-theme-ime-load").addEventListener("click", async () => {
      try { await loadIconThemeFromIme(); } catch (e) { setStatus("icon-theme-editor-status", `读取失败：${e.message}`, "err"); }
    });
    el("icon-theme-ime-save").addEventListener("click", async () => {
      try { await saveIconThemeToIme(); } catch (e) { setStatus("icon-theme-editor-status", `保存失败：${e.message}`, "err"); }
    });

    // Export as ZIP (matching app structure)
    el("icon-theme-export-zip")?.addEventListener("click", async () => {
      try { await exportIconThemeAsZip(); } catch (e) { setStatus("icon-theme-editor-status", `ZIP 导出失败：${e.message}`, "err"); }
    });

    // Dialog buttons
    el("icon-slot-cancel").addEventListener("click", () => { el("icon-slot-dialog").close(); });
    el("icon-slot-save").addEventListener("click", () => {
      const slot = iconSlotDialogState.slot;
      if (!slot) return;
      const supportsText = iconThemeSlotSupportsText(slot);
      const emojiInput = el("icon-slot-emoji");
      const svgTextarea = el("icon-slot-svg-textarea");
      if (supportsText && emojiInput && emojiInput.value.trim()) {
        applyIconSlotChange(emojiInput.value.trim()); return;
      }
      if (svgTextarea && svgTextarea.value.trim()) {
        applyIconSlotChange(svgTextarea.value.trim()); return;
      }
      applyIconSlotChange("");
    });
    el("icon-slot-clear").addEventListener("click", () => { applyIconSlotChange(""); setStatus("icon-theme-editor-status", "已清除图标", "ok"); });
    el("icon-slot-select-file").addEventListener("click", () => {
      const input = el("icon-slot-file-input");
      if (input) input.click();
    });
    el("icon-slot-file-input").addEventListener("change", (ev) => {
      const file = ev.target.files?.[0];
      if (file) handleIconSlotFileSelected(file);
      ev.target.value = "";
    });

    renderIconThemeEditor();
    syncIconThemeJsonFromState();
    state.initialIconThemeCatalogSignature = iconThemeCatalogSignature();
  }

  // ════════════════════════════════════════════════════════════════
  // 便捷功能（借鉴 foxy-see-me）：站点主题切换 / 撤销重做 / 回到顶部 /
  // 预览工具条 / JSON 实时校验 / 草稿自动保存
  // ════════════════════════════════════════════════════════════════

  // ── 站点亮/暗主题三态切换 ──
  function setSiteTheme(mode) {
    try { localStorage.setItem(SITE_THEME_KEY, mode); } catch (_) {}
    applySiteThemeClass(mode);
    document.querySelectorAll(".site-theme-btn").forEach((btn) => {
      const active = btn.dataset.siteTheme === mode;
      btn.classList.toggle("active", active);
      btn.setAttribute("aria-pressed", active ? "true" : "false");
    });
  }

  function setupSiteThemeToggle() {
    let saved = "auto";
    try { saved = localStorage.getItem(SITE_THEME_KEY) || "auto"; } catch (_) {}
    if (!["auto", "light", "dark"].includes(saved)) saved = "auto";
    document.querySelectorAll(".site-theme-btn").forEach((btn) => {
      btn.addEventListener("click", () => setSiteTheme(btn.dataset.siteTheme));
    });
    setSiteTheme(saved);
  }

  // ── 撤销/重做 + 草稿自动保存 ──
  // 同一事件中的连续 UI 刷新合并成一次提交；异步导入从同步入口补记。
  // 撤销/重做前仍补记当前状态，确保未完成排程的修改也能恢复。
  const HISTORY_LIMIT = 100;
  const DRAFT_KEY = "f5a-editor-draft-v1";
  const history = { undoStack: [], redoStack: [], lastCommitted: "", restoring: false, started: false, scheduled: false };

  function currentHistorySnapshot() {
    try {
      return JSON.stringify({
        layout: state.layout || {},
        imeLayoutId: state.imeLayoutId,
        layoutUppercaseLetters: state.layoutUppercaseLetters,
        popup: state.popupEntries || {},
        symbols: window.F5aSymbolPanel?.snapshot?.(),
        themes: (state.themeCatalog || []).map((t) => ({
          ...copyThemeCompatibilityState(t),
          id: t.id, name: t.name, builtin: !!t.builtin, isDark: !!t.isDark,
          colors: t.colors, backgroundImage: t.backgroundImage && String(t.backgroundImage).startsWith("blob:") ? "" : t.backgroundImage,
          backgroundImageObject: stripDraftBackgroundObject(t.backgroundImageObject),
          backgroundAssetId: draftBackgroundAssetId(t),
          imeOriginalName: t.imeOriginalName || ""
        })),
        selectedThemeId: state.selectedThemeId,
        themeAppSync: state.themeAppSync,
        iconThemes: (state.iconThemeCatalog || []).map((t) => ({
          id: t.id, name: t.name, author: t.author || "", version: t.version || 1, builtin: !!t.builtin, icons: t.icons,
          ...normalizeIconThemeMetadata(t),
          imeIconMetadataIncomplete: !!t.imeIconMetadataIncomplete,
          thumbnailSvg: t.thumbnailSvg || null
        })),
        selectedIconThemeId: state.selectedIconThemeId,
        selectedBase: state.selectedBase,
        selectedSubmode: state.selectedSubmode,
        editingSplit: !!state.editingSplit,
        previewSplit: !!state.previewSplit
      });
    } catch (_) {
      return "";
    }
  }

  function stripDraftBackgroundObject(obj) {
    // blob: URL 刷新后失效，图片字节在 IndexedDB，快照用稳定 ID 引用。
    if (!obj || typeof obj !== "object") return null;
    const clone = deepClone(obj);
    delete clone.imageWidthHint;
    delete clone.imageHeightHint;
    return clone;
  }

  function updateUndoButtons() {
    const canUndo = history.undoStack.length > 0;
    const canRedo = history.redoStack.length > 0;
    [["top-undo", canUndo, `撤销 (Ctrl+Z)`], ["top-redo", canRedo, `重做 (Ctrl+Y)`],
     ["float-undo", canUndo, `撤销 (Ctrl+Z)`], ["float-redo", canRedo, `重做 (Ctrl+Y)`]]
      .forEach(([id, enabled, title]) => {
        const btn = el(id);
        if (!btn) return;
        btn.disabled = !enabled;
        btn.title = enabled
          ? title
          : (id.endsWith("undo") ? `没有可撤销的操作 (Ctrl+Z)` : `没有可重做的操作 (Ctrl+Y)`);
      });
  }

  function restoreSnapshot(raw, fromHistory = false) {
    let snap;
    try { snap = JSON.parse(raw); } catch (_) { return false; }
    if (!snap || typeof snap !== "object") return false;
    history.restoring = true;
    try {
      if ((snap.imeLayoutId || "") === state.imeLayoutId) {
        state.layout = snap.layout && typeof snap.layout === "object" ? snap.layout : state.layout;
        state.layoutUppercaseLetters = snap.layoutUppercaseLetters === true;
        if (snap.selectedBase && state.layout[snap.selectedBase]) {
          state.selectedBase = snap.selectedBase;
          state.selectedSubmode = snap.selectedSubmode && !isRows(state.layout[snap.selectedBase]) && state.layout[snap.selectedBase][snap.selectedSubmode]
            ? snap.selectedSubmode
            : submodeNames(state.selectedBase)[0] || DEFAULT_SUBMODE;
        }
        state.editingSplit = snap.editingSplit === true && hasVariantRows(state.selectedBase, state.selectedSubmode);
        state.previewSplit = typeof snap.previewSplit === "boolean" ? snap.previewSplit : state.editingSplit;
      }
      if (snap.popup && typeof snap.popup === "object") state.popupEntries = snap.popup;
      if (snap.symbols) window.F5aSymbolPanel?.restore?.(snap.symbols);
      if (Array.isArray(snap.themes)) {
        state.themeCatalog = snap.themes.map((t) => ({
          ...t,
          backgroundImage: state.draftAssetById.get(t.backgroundAssetId)?.url || t.backgroundImage || "",
          backgroundImageObject: t.backgroundImageObject || null
        }));
        state.themeCatalog.forEach((t) => registerThemeAssetForBackground(t.backgroundImageObject, t.backgroundImage));
        state.selectedThemeId = state.themeCatalog.some((t) => t.id === snap.selectedThemeId)
          ? snap.selectedThemeId
          : state.themeCatalog[0]?.id || state.selectedThemeId;
      }
      if (Array.isArray(snap.iconThemes)) {
        state.iconThemeCatalog = snap.iconThemes.map((t) => ({ ...t, ...normalizeIconThemeMetadata(t), thumbnailSvg: t.thumbnailSvg || null }));
        state.selectedIconThemeId = state.iconThemeCatalog.some((t) => t.id === snap.selectedIconThemeId)
          ? snap.selectedIconThemeId
          : state.iconThemeCatalog[0]?.id || state.selectedIconThemeId;
      }
      if (snap.themeAppSync && typeof snap.themeAppSync === "object") {
        state.themeAppSync = { ...state.themeAppSync, ...snap.themeAppSync };
      }
      syncThemeAppSyncUiFromState();
      saveLocalSplitPrefs();
      syncLayoutUiFromState(!fromHistory);
      renderThemeList();
      renderThemeEditor();
      syncThemeJsonFromState();
      renderPopupEditor();
      syncPopupJsonFromState();
      renderIconThemeEditor();
      syncIconThemeJsonFromState();
      syncPreviewToolbarUi();
    } finally {
      history.restoring = false;
    }
    return true;
  }

  function undo() {
    commitHistorySnapshot();
    if (!history.undoStack.length) return;
    const current = currentHistorySnapshot();
    const target = history.undoStack.at(-1);
    if (restoreSnapshot(target, true)) {
      history.undoStack.pop();
      history.redoStack.push(current);
      history.lastCommitted = currentHistorySnapshot();
      saveDraftNow();
      setStatus("layout-json-status", "已撤销上一次修改", "ok");
    }
    updateUndoButtons();
  }

  function redo() {
    commitHistorySnapshot();
    if (!history.redoStack.length) return;
    const current = currentHistorySnapshot();
    const target = history.redoStack.at(-1);
    if (restoreSnapshot(target, true)) {
      history.redoStack.pop();
      history.undoStack.push(current);
      history.lastCommitted = currentHistorySnapshot();
      saveDraftNow();
      setStatus("layout-json-status", "已重做", "ok");
    }
    updateUndoButtons();
  }

  function saveDraftNow() {
    const snapshot = currentHistorySnapshot();
    if (!snapshot) return false;
    try {
      localStorage.setItem(DRAFT_KEY, snapshot);
      updateDraftSaveStatus();
      return true;
    } catch (_) {
      setStatus("draft-save-status", "草稿保存失败：浏览器空间不足或禁止存储，请及时导出文件", "err");
      return false;
    }
  }

  // 旧版编辑器把「同步 App 主题配置」的默认值写成 3/4/6；App 的真实默认是
  // ThemePrefs 的 keyHorizontalMargin=2、keyVerticalMargin=3、keyRadius=12。
  // 三个值都还是旧默认才迁移，用户改过任意一项就原样保留。
  function migrateLegacyPreviewKeyDefaults(snap) {
    const sync = snap && snap.themeAppSync;
    if (!sync || typeof sync !== "object") return;
    if (Number(sync.keyHGap) === 3 && Number(sync.keyVGap) === 4 && Number(sync.keyRadius) === 6) {
      sync.keyHGap = 2;
      sync.keyVGap = 3;
      sync.keyRadius = 12;
    }
  }

  async function restoreDraftFromStorage() {
    let raw = "";
    try { raw = localStorage.getItem(DRAFT_KEY) || ""; } catch (_) { return false; }
    if (!raw) return false;
    let snap;
    try { snap = JSON.parse(raw); } catch (_) { return false; }
    if (!snap || typeof snap !== "object") return false;
    // 仅当草稿包含至少一份用户文档时才恢复，避免空草稿覆盖内置初始数据
    const hasContent = (snap.layout && Object.keys(snap.layout).length) || (Array.isArray(snap.themes) && snap.themes.some((t) => !t.builtin));
    if (!hasContent) return false;
    const assetIds = [...new Set((Array.isArray(snap.themes) ? snap.themes : []).flatMap(themeDraftAssetIds))];
    try {
      const assets = await window.F5aDraftAssets.load(assetIds);
      assets.forEach((blob, id) => {
        const url = URL.createObjectURL(blob);
        state.draftAssetById.set(id, { url, pending: false, error: "" });
        state.draftAssetIdByUrl.set(url, id);
      });
    } catch (error) {
      assetIds.forEach((id) => state.draftAssetById.set(id, { url: "", pending: false, error: error.message }));
    }
    migrateLegacyPreviewKeyDefaults(snap);
    raw = JSON.stringify(snap);
    const ok = restoreSnapshot(raw);
    if (ok) {
      history.lastCommitted = currentHistorySnapshot();
      setStatus("layout-json-status", "已恢复上次浏览器草稿（连接 IME 后将以 IME 数据为准）", "ok");
      updateDraftSaveStatus();
    }
    return ok;
  }

  function beginHistoryTracking() {
    history.lastCommitted = currentHistorySnapshot();
    history.started = true;
    updateUndoButtons();
    ["input", "change", "click", "drop", "pointerup"].forEach((type) => {
      document.addEventListener(type, scheduleHistoryCommit, true);
    });
    document.addEventListener("visibilitychange", () => {
      if (document.visibilityState === "hidden") { commitHistorySnapshot(); saveDraftNow(); }
    });
    window.addEventListener("pagehide", () => { commitHistorySnapshot(); saveDraftNow(); });
    window.addEventListener("beforeunload", () => saveDraftNow());
  }

  function scheduleHistoryCommit() {
    if (!history.started || history.restoring || history.scheduled) return;
    history.scheduled = true;
    queueMicrotask(() => {
      history.scheduled = false;
      commitHistorySnapshot();
    });
  }

  function commitHistorySnapshot() {
    if (!history.started || history.restoring) return;
    const snap = currentHistorySnapshot();
    if (!snap || snap === history.lastCommitted) return;
    history.undoStack.push(history.lastCommitted);
    if (history.undoStack.length > HISTORY_LIMIT) history.undoStack.shift();
    history.redoStack = [];
    history.lastCommitted = snap;
    updateUndoButtons();
    saveDraftNow();
  }

  function setupUndoRedo() {
    [["top-undo", undo], ["top-redo", redo], ["float-undo", undo], ["float-redo", redo]]
      .forEach(([id, fn]) => el(id)?.addEventListener("click", fn));
    document.addEventListener("keydown", (event) => {
      const target = event.target;
      const inField = target && (target.tagName === "INPUT" || target.tagName === "TEXTAREA" || target.tagName === "SELECT" || target.isContentEditable);
      if (inField) return;
      if ((event.ctrlKey || event.metaKey) && !event.altKey) {
        const key = event.key.toLowerCase();
        if (key === "z" && !event.shiftKey) { event.preventDefault(); undo(); return; }
        if (key === "y" || (key === "z" && event.shiftKey)) { event.preventDefault(); redo(); }
      }
    });
  }

  // ── 悬浮工具：回到顶部（滚动超过固定顶栏+预览区后出现）──
  const FLOAT_SHOW_AT = 200;
  function updateFloatTools() {
    const show = window.scrollY > FLOAT_SHOW_AT;
    const topBtn = el("float-top");
    if (topBtn) topBtn.hidden = !show;
    const undoGroup = el("float-undo-group");
    if (undoGroup) undoGroup.hidden = !show;
  }

  function setupFloatTools() {
    el("float-top")?.addEventListener("click", () => {
      window.scrollTo(0, 0);
      updateFloatTools();
    });
    window.addEventListener("scroll", updateFloatTools, { passive: true });
    updateFloatTools();
  }

  // ── 预览工具条（高度/圆角/间距/边框/提示）──
  const PREVIEW_HINTS_KEY = "f5a-editor-preview-hints";
  const PREVIEW_SPLIT_KEY = "f5a-editor-preview-split";
  function loadLocalSplitPrefs() {
    // 无 IME 连接时保留本地预览选择（有 IME 时以 /api/v1/theme/prefs 为准）
    try {
      const raw = JSON.parse(localStorage.getItem(PREVIEW_SPLIT_KEY) || "null");
      if (raw && typeof raw === "object") {
        if (Number.isFinite(Number(raw.gapPercent))) state.themeAppSync.splitGapPercent = Number(raw.gapPercent);
        if (typeof raw.alignHalves === "boolean") state.themeAppSync.splitAlignHalves = raw.alignHalves;
        if (typeof raw.previewSplit === "boolean") state.previewSplit = raw.previewSplit;
        if (typeof raw.gboardStyle === "boolean") state.themeAppSync.gboardStyle = raw.gboardStyle;
        if (typeof raw.kbToolbar === "boolean") state.previewKbToolbar = raw.kbToolbar;
        if (typeof raw.kbToolbarStatus === "boolean") state.previewKbToolbarStatus = raw.kbToolbarStatus;
        if (typeof raw.kbToolbarExtra === "string") state.previewKbToolbarExtra = raw.kbToolbarExtra;
        if (["auto", "portrait", "landscape"].includes(raw.orientation)) state.previewOrientation = raw.orientation;
        if (["sidebar", "bottom", "swan"].includes(raw.symbolStyle)) state.previewSymbolStyle = raw.symbolStyle;
      }
    } catch (_) {}
  }

  function saveLocalSplitPrefs() {
    try {
      localStorage.setItem(PREVIEW_SPLIT_KEY, JSON.stringify({
        gapPercent: Math.round(Number(state.themeAppSync.splitGapPercent) || 20),
        alignHalves: state.themeAppSync.splitAlignHalves !== false,
        previewSplit: !!state.previewSplit,
        gboardStyle: !!state.themeAppSync.gboardStyle,
        kbToolbar: !!state.previewKbToolbar,
        kbToolbarStatus: !!state.previewKbToolbarStatus,
        kbToolbarExtra: String(state.previewKbToolbarExtra || ""),
        orientation: state.previewOrientation,
        symbolStyle: state.previewSymbolStyle
      }));
    } catch (_) {}
  }

  // ── 键盘顶部工具栏预览(对照输入法的 KawaiiBar / StatusAreaWindow)──
  // 配色取自 ToolButton.kt：图标/文字 altKeyTextColor、激活 accentKeyBackgroundColor、
  // 文字按钮激活底 = 强调色 0x3f alpha（约 25%）；状态区取自 StatusAreaEntryUi.kt。
  function resolveToolbarPreviewColors() {
    const accent = (Number(resolveThemeTokenColor("accentKeyBackgroundColor")) || 0) >>> 0;
    const activeSoft = ((accent & 0x00ffffff) | (0x3f << 24)) >>> 0;
    return {
      bar: argbToCss(resolveThemeTokenColor("barColor")),
      icon: argbToCss(resolveThemeTokenColor("altKeyTextColor")),
      active: argbToCss(accent),
      activeSoft: argbToCss(activeSoft),
      panel: argbToCss(resolveThemeTokenColor("keyboardColor")),
      statusBg: argbToCss(resolveThemeTokenColor("barColor")),
      statusCircle: argbToCss(resolveThemeTokenColor("keyBackgroundColor")),
      statusActiveBg: argbToCss(resolveThemeTokenColor("genericActiveBackgroundColor")),
      statusFg: argbToCss(resolveThemeTokenColor("keyTextColor")),
      statusActiveFg: argbToCss(resolveThemeTokenColor("genericActiveForegroundColor")),
      statusLabel: argbToCss(resolveThemeTokenColor("keyTextColor"))
    };
  }

  // 预览是等比缩放的：画布宽 / 设备逻辑宽 = 本预览的 px/dp。
  // 工具栏 40dp、footprint 44dp、圆角与图标都乘这个比例，与按键用同一把尺子。
  function previewToolbarPxPerDp(previewMetrics, keyboardRenderWidth) {
    const metrics = previewMetrics || resolvePreviewMetrics();
    const width = Number(keyboardRenderWidth) > 0 ? Number(keyboardRenderWidth) : LIVE_PREVIEW_KEYBOARD_MAX_WIDTH;
    return Math.max(0.05, width / Math.max(1, Number(metrics?.maxWidth) || width));
  }

  // 图标来源与图标主题面板一致：内联 SVG → svg；本地 blob/data → url；
  // file: 走 fetchIconFilePreview 的缓存，请求完成后主动刷新当前主题预览；
  // 都没有则回落内置默认矢量（与 App 的 defaultIcon 对齐）。
  function resolveToolbarPreviewState() {
    const preview = state.previewToolbarStates || {};
    const activeIds = [];
    if (state.previewSplit) activeIds.push("split_keyboard");
    if (preview.floating) activeIds.push("floating_toggle");
    if (preview.oneHanded) activeIds.push("one_handed_keyboard");
    if (currentThemeEntry()?.isDark) activeIds.push("theme_toggle");
    return { activeIds, ascii: !!preview.ascii };
  }

  const toolbarDrawableSlots = {
    ic_baseline_undo_24: "toolbar.undo", ic_baseline_redo_24: "toolbar.redo", ic_cursor_move: "toolbar.cursor_move",
    ic_floating_toggle_24: "toolbar.floating_toggle", ic_split_keyboard_24: "toolbar.split_keyboard", ic_clipboard: "toolbar.clipboard",
    ic_baseline_tag_faces_24: "keys.emoji",
    ic_baseline_keyboard_voice_24: "system.voice_input", ic_baseline_more_horiz_24: "toolbar.more",
    ic_theme_light_dark_24: "toolbar.theme_toggle", ic_random_theme_24: "toolbar.random_theme",
    ic_language_switch_zh: "toolbar.language_switch", ic_language_switch_ascii: "toolbar.language_switch_ascii",
    ic_baseline_palette_24: "toolbar.theme", ic_icon_theme_24: "toolbar.icon_theme", ic_baseline_language_24: "toolbar.settings_ime",
    ic_baseline_keyboard_24: "toolbar.virtual_keyboard", ic_baseline_library_books_24: "toolbar.rime_schema_menu",
    ic_baseline_sync_24: "toolbar.rime_sync", ic_log_refresh_24: "toolbar.reload_config", ic_baseline_keyboard_tab_24: "toolbar.one_handed_keyboard",
    ic_baseline_tune_24: "toolbar.settings_global", ic_baseline_text_format_24: "toolbar.edit_fontset",
    ic_auto_awesome_24: "toolbar.ai_assistant", ic_baseline_code_24: "toolbar.js_tools",
    ic_baseline_arrow_drop_down_24: "system.hide_keyboard", ic_baseline_arrow_back_24: "system.back"
  };

  function toolbarPreviewIconFor(button) {
    if (!button) return null;
    const slot = button.slot || "toolbar." + button.id;
    const preview = resolveToolbarPreviewState();
    const slots = [];
    if (preview.activeIds.includes(button.id)) slots.push(slot + "_active");
    if (button.id === "language_switch" && preview.ascii) slots.push("toolbar.language_switch_ascii");
    slots.push(slot);
    const entry = currentIconThemeEntry();
    const fromValue = (raw, selectedSlot, scale) => {
      if (typeof raw !== "string" || !raw.trim()) return null;
      const value = raw.trim();
      const svg = inlineSvgSource(value) || (isInlineXmlDrawableValue(value) ? vectorDrawableToSvg(value) : null);
      if (svg) return { kind: "svg", value: svg, scale };
      if (isLocalIconRef(value)) return { kind: "url", value, scale };
      if (isFileIconRef(value)) {
        const cached = entry?.name ? iconThemePreviewCache.get(iconPreviewCacheKey(entry.name, selectedSlot, value)) : null;
        if (cached) return { kind: "url", value: cached, scale };
        if (entry?.name) fetchIconFilePreview(entry.name, selectedSlot, value).catch(() => {});
        return null;
      }
      return { kind: "text", value };
    };
    const configuredIcon = button.id === "language_switch" && preview.ascii ? button.iconAscii ?? button.icon : button.icon;
    const configured = typeof button.text === "string" && button.text.length ? { kind: "text", value: button.text }
      : typeof configuredIcon === "string" && isFileIconRef(configuredIcon) && entry?.icons?.[slot] === configuredIcon
        ? fromValue(configuredIcon, slot, 1)
      : toolbarDrawableSlots[configuredIcon] && DEFAULT_ICON_SVGS[toolbarDrawableSlots[configuredIcon]]
        ? { kind: "svg", value: DEFAULT_ICON_SVGS[toolbarDrawableSlots[configuredIcon]] } : null;
    if (slot.startsWith("system.") && configured) return configured;
    for (const candidate of slots) {
      const themed = fromValue(iconThemeValueForSlot(candidate), candidate, iconThemeScaleForSlot(candidate));
      if (themed) return themed;
    }
    if (configured) return configured;
    const fallbackSlot = button.id === "language_switch" && preview.ascii ? "toolbar.language_switch_ascii" : slot;
    const fallback = DEFAULT_ICON_SVGS[fallbackSlot];
    return fallback ? { kind: "svg", value: fallback } : null;
  }

  function toolbarPreviewButton(config, fallback = null) {
    const TB = window.F5aToolbarPreview;
    const known = (TB?.ALL_BUTTONS || []).concat(Object.values(TB?.SYSTEM_BUTTONS || {})).find(button => button.id === config?.id);
    const base = known || fallback || { id: config.id, slot: "toolbar." + config.id, label: config.id };
    const button = { ...base, ...config, label: config.label || base.label };
    if (Array.isArray(config.members)) button.members = config.members.map(member => toolbarPreviewButton(member));
    return button;
  }

  function setToolbarPreviewLayout(raw) {
    if (!raw || typeof raw !== "object" || !Array.isArray(raw.kawaiiBarButtons) || !Array.isArray(raw.statusAreaButtons)) {
      throw new Error("按钮配置必须包含 kawaiiBarButtons 和 statusAreaButtons 数组");
    }
    if (raw.kawaiiBarPosition != null && (!Number.isInteger(raw.kawaiiBarPosition) || raw.kawaiiBarPosition < 0 || raw.kawaiiBarPosition > 100)) throw new Error("工具栏位置必须是 0 到 100 的整数或 null");
    const flatten = buttons => buttons.flatMap(button => [button, ...(Array.isArray(button?.members) ? flatten(button.members) : [])]);
    const buttons = flatten(raw.kawaiiBarButtons.concat(raw.statusAreaButtons, [raw.toolbarToggleButton, raw.hideKeyboardButton].filter(value => value != null)));
    for (const button of buttons) {
      if (!button || typeof button !== "object" || typeof button.id !== "string" || !button.id.trim()) throw new Error("按钮必须有非空 id");
      if (button.members != null && !Array.isArray(button.members)) throw new Error("文件夹 members 必须是数组");
      if (button.tapFirst != null && typeof button.tapFirst !== "boolean") throw new Error("tapFirst 必须是布尔值");
      for (const field of ["icon", "iconAscii", "label", "text"]) {
        if (button[field] != null && typeof button[field] !== "string") throw new Error("按钮 " + button.id + " 的 " + field + " 必须是文字");
      }
    }
    state.previewButtonsLayout = deepClone(raw);
  }

  function toolbarPreviewButtons() {
    const TB = window.F5aToolbarPreview;
    if (!TB || !Array.isArray(TB.KAWAII_BUTTONS)) return undefined;
    const configured = state.previewButtonsLayout?.kawaiiBarButtons;
    const buttons = (Array.isArray(configured) ? configured.map(button => toolbarPreviewButton(button)) : TB.KAWAII_BUTTONS.slice())
      .filter(button => button.id !== "more");
    const extra = (TB.ALL_BUTTONS || []).find(button => button.id === state.previewKbToolbarExtra);
    if (extra && !buttons.some(button => button.id === extra.id)) buttons.push(extra);
    return buttons;
  }

  function toolbarPreviewStatusButtons() {
    const configured = state.previewButtonsLayout?.statusAreaButtons;
    return Array.isArray(configured) ? configured.map(button => toolbarPreviewButton(button)) : undefined;
  }

  function toolbarPreviewEdgeButton(edge) {
    const TB = window.F5aToolbarPreview;
    const fallback = edge === "toggle" ? TB.SYSTEM_BUTTONS.toggle : TB.SYSTEM_BUTTONS.hide;
    const configured = state.previewButtonsLayout?.[edge === "toggle" ? "toolbarToggleButton" : "hideKeyboardButton"];
    return configured ? toolbarPreviewButton(configured, fallback) : fallback;
  }

  function renderKeyboardToolbarPreviewHtml(previewMetrics, keyboardRenderWidth) {
    const TB = window.F5aToolbarPreview;
    if (!TB || state.previewKbToolbar === false) return "";
    const pxPerDp = previewToolbarPxPerDp(previewMetrics, keyboardRenderWidth);
    const heightDp = Number(previewMetrics?.topBarHeight) || 0;
    const html = TB.render({
      show: true,
      keyBorder: !!state.themeAppSync.borderEnabled,
      heightPx: heightDp > 0 ? Math.round(heightDp * pxPerDp) : 0,
      pxPerDp,
      colors: resolveToolbarPreviewColors(),
      iconFor: toolbarPreviewIconFor,
      buttons: toolbarPreviewButtons(),
      toggleButton: toolbarPreviewEdgeButton("toggle"), hideButton: toolbarPreviewEdgeButton("hide"),
      activeIds: resolveToolbarPreviewState().activeIds,
      position: state.previewButtonsLayout?.kawaiiBarPosition
    });
    return html ? `<div class="kb-tb-host">${html}</div>` : "";
  }

  function renderKeyboardStatusAreaPreviewHtml(previewMetrics, keyboardRenderWidth) {
    const TB = window.F5aToolbarPreview;
    if (!TB || typeof TB.renderStatusArea !== "function") return "";
    if (state.previewKbToolbar === false || !state.previewKbToolbarStatus) return "";
    const html = TB.renderStatusArea({
      keyBorder: !!state.themeAppSync.borderEnabled,
      heightPx: 0,
      pxPerDp: previewToolbarPxPerDp(previewMetrics, keyboardRenderWidth),
      colors: resolveToolbarPreviewColors(),
      iconFor: toolbarPreviewIconFor,
      statusButtons: toolbarPreviewStatusButtons(),
      activeIds: resolveToolbarPreviewState().activeIds
    });
    return html ? `<div class="kb-tb-host kb-tb-host-status">${html}</div>` : "";
  }

  function syncPreviewToolbarUi() {
    const symbolPanel = state.activeTab === "tab-symbols";
    const textEditor = state.selectedBase === TEXT_EDITOR_LAYOUT_NAME && state.activeTab !== "tab-symbols";
    const wide = el("preview-wide-key-icons");
    if (wide) { wide.checked = previewWideKeyIcons; wide.disabled = textEditor || symbolPanel; }
    syncAltLabelControls('pt', textEditor || symbolPanel);
    const orientation = el("pt-orientation");
    if (orientation) orientation.value = state.previewOrientation;
    const symbolStyle = el("pt-symbol-style");
    if (symbolStyle) symbolStyle.value = state.previewSymbolStyle;
    const symbolStyleCell = el("pt-symbol-style-cell");
    if (symbolStyleCell) symbolStyleCell.hidden = !symbolPanel;
    const symbolSearchCell = el("pt-symbol-search-cell");
    if (symbolSearchCell) symbolSearchCell.hidden = !symbolPanel || state.previewSymbolStyle !== "swan" || window.F5aSymbolPanel?.getState().kind === "symbols";
    const symbolSearch = el("pt-symbol-search");
    if (symbolSearch) symbolSearch.value = state.previewSymbolQuery;
    ["pt-height", "pt-corner", "pt-gap-h", "pt-gap-v", "pt-gboard-style", "pt-hints"].forEach((id) => {
      const input = el(id);
      if (input) input.disabled = textEditor;
    });
    const height = el("pt-height");
    if (height) height.value = getHeightOverride();
    const corner = el("pt-corner");
    if (corner) corner.value = state.themeAppSync.keyRadius;
    const gapH = el("pt-gap-h");
    if (gapH) gapH.value = state.themeAppSync.keyHGap;
    const gapV = el("pt-gap-v");
    if (gapV) gapV.value = state.themeAppSync.keyVGap;
    const border = el("pt-border");
    if (border) border.checked = !!state.themeAppSync.borderEnabled;
    const stroke = el("pt-stroke");
    if (stroke) {
      stroke.checked = !!state.themeAppSync.borderOutline;
      stroke.disabled = textEditor || !state.themeAppSync.borderEnabled;
    }
    const hints = el("pt-hints");
    if (hints) {
      let showHints = true;
      try { showHints = localStorage.getItem(PREVIEW_HINTS_KEY) !== "0"; } catch (_) {}
      hints.checked = showHints;
      state.previewShowHints = showHints;
      const legend = el("preview-hint-legend");
      if (legend) legend.hidden = textEditor || !showHints;
    }
    const gboard = el("pt-gboard-style");
    if (gboard) gboard.checked = !!state.themeAppSync.gboardStyle;
    const previewSplit = el("pt-split");
    if (previewSplit) { previewSplit.checked = !textEditor && !!state.previewSplit; previewSplit.disabled = textEditor || symbolPanel; }
    const composing = el("pt-composing");
    if (composing) { composing.checked = !textEditor && !!state.previewComposing; composing.disabled = textEditor || symbolPanel; }
    const shift = el("pt-shift");
    if (shift) { shift.checked = !textEditor && !!state.previewShift; shift.disabled = textEditor || symbolPanel; }
    const splitGap = el("pt-split-gap");
    const splitControlsEnabled = !textEditor && !symbolPanel && !!state.previewSplit;
    if (splitGap) {
      splitGap.value = Math.round(Number(state.themeAppSync.splitGapPercent) || 20);
      splitGap.disabled = !splitControlsEnabled;
    }
    const alignBox = el("pt-align-halves");
    if (alignBox) {
      alignBox.checked = state.themeAppSync.splitAlignHalves !== false;
      alignBox.disabled = !splitControlsEnabled;
    }
    const gapCell = el("pt-split-gap-cell");
    if (gapCell) gapCell.style.opacity = splitControlsEnabled ? "" : "0.45";
    const kbToolbar = el("pt-kb-toolbar");
    if (kbToolbar) { kbToolbar.checked = state.previewKbToolbar !== false; kbToolbar.disabled = textEditor; }
    const kbToolbarStatus = el("pt-kb-toolbar-status");
    if (kbToolbarStatus) {
      kbToolbarStatus.checked = state.previewKbToolbar !== false && !!state.previewKbToolbarStatus;
      kbToolbarStatus.disabled = textEditor || state.previewKbToolbar === false;
    }
    const kbToolbarStatusCell = el("pt-kb-toolbar-status-cell");
    if (kbToolbarStatusCell) kbToolbarStatusCell.style.opacity = (!textEditor && state.previewKbToolbar !== false) ? "" : "0.45";
    const extra = el("pt-kb-toolbar-extra");
    if (extra) {
      if (!extra.dataset.ready) {
        const TB = window.F5aToolbarPreview;
        const defaults = new Set((TB?.KAWAII_BUTTONS || []).map((button) => button.id));
        const options = ['<option value="">无</option>'].concat(
          ((TB?.ALL_BUTTONS || []).filter((button) => !defaults.has(button.id)))
            .map((button) => `<option value="${escapeAttr(button.id)}">${escapeHtml(button.label)}</option>`)
        );
        extra.innerHTML = options.join("");
        extra.dataset.ready = "1";
      }
      extra.value = state.previewKbToolbarExtra || "";
      extra.disabled = textEditor || state.previewKbToolbar === false;
    }
  }

  function setupPreviewToolbar() {
    el("preview-wide-key-icons")?.addEventListener("change", event => {
      previewWideKeyIcons = !!event.target.checked;
      try { localStorage.setItem(wideKeyFacePref, previewWideKeyIcons ? "1" : "0"); } catch (_) {}
      renderLayoutPreview();
    });
    ["pt-move-main-alt", "pt-alt-on-side", "pt-alt-side", "pt-show-alt"].forEach((id) => {
      el(id)?.addEventListener("change", () => {
        readAltLabelControls('pt');
        syncThemeAppSyncUiFromState();
        syncPreviewToolbarUi();
        renderLayoutPreview();
      });
    });
    [["pt-orientation", "previewOrientation", ["auto", "portrait", "landscape"]],
     ["pt-symbol-style", "previewSymbolStyle", ["sidebar", "bottom", "swan"]]].forEach(([id, prop, values]) => {
      el(id)?.addEventListener("change", (e) => {
        if (!values.includes(e.target.value)) return;
        state[prop] = e.target.value;
        saveLocalSplitPrefs();
        syncPreviewToolbarUi();
        renderLayoutPreview();
      });
    });
    el("pt-symbol-search")?.addEventListener("input", (e) => {
      state.previewSymbolQuery = e.target.value;
      renderLayoutPreview();
    });
    el("pt-height")?.addEventListener("change", (e) => {
      try {
        setHeightOverride(state.selectedBase, state.selectedSubmode, e.target.value);
        syncLayoutUiFromState();
      } catch (err) { alert(err.message); }
      syncPreviewToolbarUi();
    });
    const geom = [
      ["pt-corner", "keyRadius"], ["pt-gap-h", "keyHGap"], ["pt-gap-v", "keyVGap"]
    ];
    geom.forEach(([id, prop]) => {
      el(id)?.addEventListener("change", (e) => {
        const n = Math.max(0, Number(e.target.value) || 0);
        state.themeAppSync[prop] = n;
        syncThemeAppSyncUiFromState();
        renderLayoutPreview();
      });
    });
    el("pt-border")?.addEventListener("change", (e) => {
      state.themeAppSync.borderEnabled = !!e.target.checked;
      if (!e.target.checked) state.themeAppSync.borderOutline = false;
      syncThemeAppSyncUiFromState();
      renderLayoutPreview();
    });
    el("pt-stroke")?.addEventListener("change", (e) => {
      state.themeAppSync.borderOutline = !!e.target.checked;
      syncThemeAppSyncUiFromState();
      renderLayoutPreview();
    });
    el("pt-hints")?.addEventListener("change", (e) => {
      state.previewShowHints = !!e.target.checked;
      try { localStorage.setItem(PREVIEW_HINTS_KEY, e.target.checked ? "1" : "0"); } catch (_) {}
      const legend = el("preview-hint-legend");
      if (legend) legend.hidden = !state.previewShowHints;
      renderLayoutPreview();
    });
    el("pt-split")?.addEventListener("change", (e) => {
      state.previewSplit = !!e.target.checked;
      saveLocalSplitPrefs();
      syncPreviewToolbarUi();
      renderLayoutPreview();
    });
    el("pt-shift")?.addEventListener("change", (e) => {
      state.previewShift = !!e.target.checked;
      syncPreviewToolbarUi();
      renderLayoutPreview();
    });
    el("pt-composing")?.addEventListener("change", (e) => {
      state.previewComposing = !!e.target.checked;
      renderLayoutPreview();
    });
    el("pt-gboard-style")?.addEventListener("change", (e) => {
      state.themeAppSync.gboardStyle = !!e.target.checked;
      saveLocalSplitPrefs();
      syncThemeAppSyncUiFromState();
      syncPreviewToolbarUi();
      renderLayoutPreview();
    });
    el("pt-align-halves")?.addEventListener("change", (e) => {
      state.themeAppSync.splitAlignHalves = !!e.target.checked;
      saveLocalSplitPrefs();
      renderLayoutPreview();
    });
    el("pt-split-gap")?.addEventListener("change", (e) => {
      const n = Math.round(Number(e.target.value) || 20);
      state.themeAppSync.splitGapPercent = Math.min(60, Math.max(5, n));
      saveLocalSplitPrefs();
      renderLayoutPreview();
    });
    el("pt-kb-toolbar")?.addEventListener("change", (e) => {
      state.previewKbToolbar = !!e.target.checked;
      saveLocalSplitPrefs();
      syncPreviewToolbarUi();
      renderLayoutPreview();
    });
    el("pt-kb-toolbar-status")?.addEventListener("change", (e) => {
      state.previewKbToolbarStatus = !!e.target.checked;
      saveLocalSplitPrefs();
      syncPreviewToolbarUi();
      renderLayoutPreview();
    });
    for (const name of ["ascii", "floating", "oneHanded"]) {
      el("pt-toolbar-" + name)?.addEventListener("change", event => {
        state.previewToolbarStates = { ...(state.previewToolbarStates || {}), [name]: !!event.target.checked };
        renderLayoutPreview();
      });
    }
    el("pt-toolbar-config-load")?.addEventListener("click", () => el("pt-toolbar-config-file")?.click());
    el("pt-toolbar-config-file")?.addEventListener("change", async event => {
      const file = event.target.files?.[0];
      if (!file) return;
      try {
        setToolbarPreviewLayout(JSON.parse(await file.text()));
        state.previewKbToolbarExtra = "";
        setStatus("pt-toolbar-config-status", "已载入：" + file.name + "（仅预览）", "ok");
        syncPreviewToolbarUi(); renderLayoutPreview();
      } catch (error) { setStatus("pt-toolbar-config-status", "载入失败：" + error.message, "err"); }
      finally { event.target.value = ""; }
    });
    el("pt-toolbar-config-reset")?.addEventListener("click", () => {
      state.previewButtonsLayout = null;
      state.previewKbToolbarExtra = "";
      setStatus("pt-toolbar-config-status", "默认按钮配置", "");
      syncPreviewToolbarUi(); renderLayoutPreview();
    });
    el("pt-kb-toolbar-extra")?.addEventListener("change", (e) => {
      state.previewKbToolbarExtra = String(e.target.value || "");
      saveLocalSplitPrefs();
      renderLayoutPreview();
    });
    loadLocalSplitPrefs();
    syncThemeAppSyncUiFromState();
    syncPreviewToolbarUi();
    renderLayoutPreview();
  }

  // ── 预览按键按压反馈 ──
  function setupPreviewPressFeedback() {
    window.F5aPreviewRipple?.attach(el("layout-preview"), el("preview-ripple-mode"), () => {
      const colors = currentThemeEntry()?.colors || defaultThemeColors;
      return normalizeColorValue(colors.waterRippleColor) ?? ((computeWaterRippleFallback(colors) | 0xff000000) >>> 0);
    });
  }

  // ── JSON 实时校验（4 个 JSON 卡片共用）──
  const jsonCheckTimers = {};
  const JSON_PREFIXES = ["layout", "theme", "popup", "icon-theme"];

  function jsonIssuePanelId(prefix) { return `${prefix}-json-issues`; }

  function getJsonTextFor(prefix) {
    if (prefix === "layout") return getLayoutJsonText();
    if (prefix === "theme") return getThemeJsonText();
    if (prefix === "popup") return getPopupJsonText();
    return el("icon-theme-json")?.value ?? "";
  }

  function setJsonTextFor(prefix, text) {
    if (prefix === "layout") { setLayoutJsonText(text); applyLayoutJsonEditorInput(); return; }
    if (prefix === "theme") { setThemeJsonText(text); return; }
    if (prefix === "popup") { setPopupJsonText(text); return; }
    const ta = el("icon-theme-json");
    if (ta) ta.value = text;
  }

  function applyJsonTextFor(prefix) {
    if (prefix === "layout") { applyLayoutJsonEditorInput(); return; }
    if (prefix === "theme") { applyThemeJsonEditorInput(); return; }
    if (prefix === "popup") { applyPopupJsonEditorInput(); return; }
    applyIconThemeJsonInput();
  }

  function locateJsonIssue(prefix, pos) {
    if (prefix === "layout") {
      const editor = state.layoutJsonEditor;
      if (editor) {
        editor.dispatch({ selection: { anchor: pos, head: Math.min(pos + 40, editor.state.doc.length) } });
        editor.focus();
        return;
      }
    }
    if (prefix === "theme") {
      const editor = state.themeJsonEditor;
      if (editor) {
        editor.dispatch({ selection: { anchor: pos, head: Math.min(pos + 40, editor.state.doc.length) } });
        editor.focus();
        return;
      }
    }
    if (prefix === "popup") {
      const editor = state.popupJsonEditor;
      if (editor) {
        editor.dispatch({ selection: { anchor: pos, head: Math.min(pos + 40, editor.state.doc.length) } });
        editor.focus();
        return;
      }
    }
    const ta = el(`${prefix}-json`);
    if (!ta) return;
    ta.focus();
    ta.setSelectionRange(pos, Math.min(pos + 40, ta.value.length));
    try { ta.blur(); ta.focus(); } catch (_) {}
  }

  function renderJsonIssues(prefix, report, notice) {
    const panel = el(jsonIssuePanelId(prefix));
    if (!panel) return;
    if (!report) { panel.className = "json-issues"; panel.innerHTML = ""; return; }
    panel.className = "json-issues show";
    if (report.parseOk && !report.total) {
      // 语法正常时不展开面板：避免常驻横条挤占/遮挡编辑区，点击落空
      panel.className = "json-issues";
      panel.innerHTML = "";
      if (notice) setStatus(`${prefix}-json-status`, notice, "ok");
      return;
    }
    const errorMode = !report.parseOk;
    panel.classList.add(errorMode ? "error" : "warn");
    const issuesHtml = report.issues.map((issue) => {
      const firstPos = issue.positions?.[0];
      const loc = firstPos != null
        ? `<span class="json-issue-locatable" data-pos="${firstPos}" title="点击定位到第 ${issue.lines[0]} 行">第 ${issue.lines.slice(0, 5).join("、")}${issue.lines.length > 5 ? "…" : ""} 行 ×${issue.count}</span>`
        : "";
      return `<div class="json-issue-line"><span class="json-issue-main">• ${escapeHtml(issue.label)}：${loc}</span></div>`;
    }).join("");
    const parseErrorHtml = errorMode && report.parseError
      ? `<div class="json-issue-line"><span class="json-issue-main">✘ 解析失败：${escapeHtml(report.parseError)}</span></div>`
      : "";
    panel.innerHTML = `
      ${parseErrorHtml}${issuesHtml}
      <div class="json-issue-line">
        <span class="json-issue-main">${errorMode ? "可尝试自动修复常见问题" : `共 ${report.total} 处可自动修复`}</span>
        <span class="json-issue-actions">
          <button type="button" data-json-action="fix-apply">${prefix === "layout" ? "修复 JSON 草稿" : "修复并应用"}</button>
          ${prefix === "layout" ? "" : '<button type="button" data-json-action="fix-text">仅修复文本</button>'}
        </span>
      </div>
    `;
    panel.querySelectorAll(".json-issue-locatable").forEach((node) => {
      node.addEventListener("click", () => locateJsonIssue(prefix, Number(node.dataset.pos) || 0));
    });
    panel.querySelectorAll("button[data-json-action]").forEach((btn) => {
      btn.addEventListener("click", () => {
        const fresh = F5aJsonLint.inspectJsonText(getJsonTextFor(prefix));
        if (!fresh.changed) {
          setStatus(`${prefix}-json-status`, fresh.parseOk ? "没有可自动修复的问题" : "存在无法自动修复的结构错误", fresh.parseOk ? "ok" : "err");
          return;
        }
        if (btn.dataset.jsonAction === "fix-apply") {
          setJsonTextFor(prefix, fresh.fixedText);
          applyJsonTextFor(prefix);
          setStatus(`${prefix}-json-status`, prefix === "layout" ? "已修复 JSON 草稿（未应用）" : "已自动修复并应用", "ok");
          renderJsonIssues(prefix, F5aJsonLint.inspectJsonText(fresh.fixedText));
        } else {
          setJsonTextFor(prefix, fresh.fixedText);
          setStatus(`${prefix}-json-status`, "已修复文本（未应用）", "ok");
          renderJsonIssues(prefix, fresh);
        }
      });
    });
  }

  function checkJsonFor(prefix, notice) {
    const report = F5aJsonLint.inspectJsonText(getJsonTextFor(prefix));
    renderJsonIssues(prefix, report, notice);
    return report;
  }

  function scheduleJsonCheck(prefix) {
    clearTimeout(jsonCheckTimers[prefix]);
    jsonCheckTimers[prefix] = setTimeout(() => checkJsonFor(prefix), 300);
  }

  function setupJsonValidation() {
    JSON_PREFIXES.forEach((prefix) => {
      el(`${prefix}-json-check`)?.addEventListener("click", () => {
        const report = checkJsonFor(prefix);
        setStatus(`${prefix}-json-status`, report.parseOk && !report.total ? "JSON 语法正常" : `发现 ${report.total || 1} 处问题`, report.parseOk && !report.total ? "ok" : "err");
      });
      el(`${prefix}-json-fix`)?.addEventListener("click", () => {
        const fresh = F5aJsonLint.inspectJsonText(getJsonTextFor(prefix));
        if (!fresh.changed) {
          setStatus(`${prefix}-json-status`, "没有可自动修复的问题", "ok");
          return;
        }
        setJsonTextFor(prefix, fresh.fixedText);
        renderJsonIssues(prefix, fresh);
        setStatus(`${prefix}-json-status`, `已修复 ${fresh.total} 处问题（未应用）`, "ok");
      });
      el(`${prefix}-json-format`)?.addEventListener("click", () => {
        const fixed = F5aJsonLint.sanitizeJsonText(getJsonTextFor(prefix));
        try {
          const pretty = `${JSON.stringify(JSON.parse(fixed), null, 2)}\n`;
          setJsonTextFor(prefix, pretty);
          applyJsonTextFor(prefix);
          renderJsonIssues(prefix, F5aJsonLint.inspectJsonText(pretty));
          setStatus(`${prefix}-json-status`, prefix === "layout" ? "JSON 草稿已格式化（未应用）" : "已格式化并应用", "ok");
        } catch (e) {
          setStatus(`${prefix}-json-status`, `格式化失败：${e.message}`, "err");
        }
      });
      el(`${prefix}-json-copy`)?.addEventListener("click", async () => {
        const text = getJsonTextFor(prefix);
        try {
          await navigator.clipboard.writeText(text);
          setStatus(`${prefix}-json-status`, "已复制到剪贴板", "ok");
        } catch (_) {
          const ta = el(`${prefix}-json`);
          if (ta) {
            ta.select();
            document.execCommand("copy");
            setStatus(`${prefix}-json-status`, "已复制到剪贴板", "ok");
          }
        }
      });
    });
  }

  function applyIconThemeJsonInput() {
    const theme = currentIconThemeEntry();
    if (!theme || theme.builtin) {
      setStatus("icon-theme-json-status", "内置主题不可编辑", "err");
      return;
    }
    try {
      const parsed = JSON.parse(getJsonTextFor("icon-theme") || "{}");
      if (typeof parsed.name === "string" && parsed.name.trim()) theme.name = parsed.name.trim();
      if (typeof parsed.author === "string") theme.author = parsed.author;
      if (Number.isInteger(Number(parsed.version))) theme.version = Number(parsed.version);
      const thumb = readIconThemeThumbnail(parsed);
      if (thumb !== null || parsed.thumbnail_svg === null || parsed.thumbnailSvg === null) theme.thumbnailSvg = thumb;
      if (parsed.icons && typeof parsed.icons === "object") theme.icons = parsed.icons;
      Object.assign(theme, normalizeIconThemeMetadata(parsed));
      renderIconThemeEditor();
      syncIconThemeJsonFromState();
      setStatus("icon-theme-json-status", "JSON 已应用到当前图标主题", "ok");
    } catch (e) {
      setStatus("icon-theme-json-status", `JSON 无效：${e.message}`, "err");
    }
  }

  function setupJsonLiveValidation() {
    // 与既有的实时应用逻辑并行：每次 JSON 输入都排程一次语法检查
    const textareas = [
      ["icon-theme", el("icon-theme-json")]
    ];
    textareas.forEach(([prefix, ta]) => {
      ta?.addEventListener("input", () => scheduleJsonCheck(prefix));
    });
    // CodeMirror 系的三个编辑器由 apply*JsonEditorInput 驱动（见各自的 input 接线处调用 scheduleJsonCheck）
  }

  function setupUiConvenienceFeatures() {
    setupSiteThemeToggle();
    const options = document.querySelector(".site-options");
    if (options) {
      document.addEventListener("pointerdown", event => {
        if (options.open && !options.contains(event.target)) options.open = false;
      });
      options.addEventListener("keydown", event => {
        if (event.key !== "Escape") return;
        options.open = false;
        options.querySelector("summary").focus();
      });
    }
    setupUndoRedo();
    setupFloatTools();
    setupPreviewToolbar();
    setupPreviewPressFeedback();
    setupJsonValidation();
    setupJsonLiveValidation();
    // 顶栏新增动作区后可能换行，尺寸变化时同步 fixed 布局变量
    const topbar = document.querySelector(".topbar");
    if (topbar && window.ResizeObserver) {
      new ResizeObserver(() => scheduleEditorMeasurement(updateFixedChromeMetrics)).observe(topbar);
    }
  }

  const pendingEditorMeasurements = new Set();
  let editorMeasurementFrame = null;
  function scheduleEditorMeasurement(measure) {
    pendingEditorMeasurements.add(measure);
    if (editorMeasurementFrame !== null) return;
    editorMeasurementFrame = requestAnimationFrame(() => {
      editorMeasurementFrame = null;
      const measurements = [...pendingEditorMeasurements];
      pendingEditorMeasurements.clear();
      measurements.forEach(run => run());
    });
  }

  async function main() {
    await initializeBuiltinData();
    setupBeforeUnloadGuard();
    installThemeCropInteractions();
    initTabs();
    initLayoutTab();
    if (window.createLayoutWorkspace) {
      layoutWorkspace = window.createLayoutWorkspace({
        el, state, getRows, keyTypeCapabilities, keyTypeLabel, editorKeyLabel, alphabetMainForEditing,
        showSwipeMenu, equalLayoutValue,
        normalizeRowHeightKey, normalizeDraftForSaveByAppRules, setSplitRowDisabled,
        sync: syncLayoutUiFromState, openAdvanced: openKeyEditorDialog, renderPreview: renderLayoutPreview,
        hasSplitRows: () => !!getVariantRows(state.selectedBase, state.selectedSubmode)
      });
      renderLayoutPreview();
    }
    setupLayoutJsonDraftActions();
    initPreviewKeyEditing();
    initThemeTab();
    initPopupTab();
    initIconThemeTab();
    setupQrActions();
    setupThemeQrActions();
    setupPopupQrActions();
    setupIconThemeQrActions();
    setupThemeAppSyncUi();
    setupImeBridgeActions();
    setupUiConvenienceFeatures();
    await restoreDraftFromStorage();
    restoreLayoutJsonDraft();
    layoutWorkspace?.restore();
    beginHistoryTracking();
    window.F5aSymbolPanel?.setChangeListener?.(scheduleHistoryCommit);
    await autoLoadImeDataOnStartup();
    const previewPanel = document.querySelector(".keyboard-preview-panel");
    if (previewPanel) {
      previewPanel.addEventListener("toggle", () => {
        updateFixedChromeMetrics();
        syncJsonEditorHeight();
      });
    }
    const mobilePreviewCard = el("theme-preview-mobile-card");
    if (mobilePreviewCard) {
      mobilePreviewCard.addEventListener("toggle", () => {
        requestAnimationFrame(() => {
          updateFixedChromeMetrics();
          requestAnimationFrame(() => {
            syncPreviewBlurMaskGeometry();
            fitLayoutPreviewText();
          });
        });
      });
    }
    state.layoutHeightObserver = new ResizeObserver(() => scheduleEditorMeasurement(syncJsonEditorHeight));
    const mainCardEl = document.getElementById("layout-main-column-card") || document.querySelector(".layout-main-column-card");
    if (mainCardEl) state.layoutHeightObserver.observe(mainCardEl);
    state.themeHeightObserver = new ResizeObserver(() => scheduleEditorMeasurement(syncThemeJsonHeight));
    const themeMainCardEl = document.querySelector(".theme-main-card");
    if (themeMainCardEl) state.themeHeightObserver.observe(themeMainCardEl);
    state.popupHeightObserver = new ResizeObserver(() => scheduleEditorMeasurement(syncPopupJsonHeight));
    const popupMainCardEl = document.querySelector(".popup-main-card");
    if (popupMainCardEl) state.popupHeightObserver.observe(popupMainCardEl);
    state.iconThemeHeightObserver = new ResizeObserver(() => scheduleEditorMeasurement(syncIconThemeJsonHeight));
    const iconThemeMainCardEl = document.querySelector(".icon-theme-main-card");
    if (iconThemeMainCardEl) state.iconThemeHeightObserver.observe(iconThemeMainCardEl);
    window.addEventListener("resize", syncJsonEditorHeight);
    window.addEventListener("resize", syncThemeJsonHeight);
    window.addEventListener("resize", syncPopupJsonHeight);
    window.addEventListener("resize", syncIconThemeJsonHeight);
    window.addEventListener("resize", updateFixedChromeMetrics);
    window.addEventListener("resize", () => requestAnimationFrame(() => {
      renderLayoutPreview();
       syncThemeCardBlurMaskGeometry();
      syncPreviewBlurMaskGeometry();
      fitLayoutPreviewText();
    }));
    updateFixedChromeMetrics();
    // Move layout-preview-meta out of preview-shell to avoid zoom,
    // then position it on the same line as the summary via CSS.
    const meta = document.getElementById("layout-preview-meta");
    const panel = document.querySelector(".keyboard-preview-panel");
    if (meta && panel && meta.parentElement?.closest(".preview-shell")) {
      panel.appendChild(meta);
    }
    setStatus("layout-qr-meta", state.imeBridgeConnected
      ? `已连接输入法：${IME_API_BASE}`
      : "当前为本地编辑模式。可导入、编辑和导出文件；从输入法的网页编辑入口打开后可直接读写。", "");
    setStatus("theme-qr-meta", "点击“分享当前激活主题”可自动导出 ZIP 或二维码长图", "");
    setStatus("popup-qr-meta", "点击“生成二维码”可预览并下载弹出字符长图", "");
  }

  main();
})();
