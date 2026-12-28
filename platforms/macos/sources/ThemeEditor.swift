/* SPDX-License-Identifier: GPL-3.0-or-later */
import AppKit
import SwiftUI

enum ThemeColor: String, CaseIterable, Identifiable {
  case background = "back_color"
  case candidate = "candidate_text_color"
  case selectedBackground = "hilited_candidate_back_color"
  case selectedCandidate = "hilited_candidate_text_color"
  case label = "label_color"
  case selectedLabel = "hilited_candidate_label_color"
  case comment = "comment_text_color"
  case selectedComment = "hilited_comment_text_color"
  case preedit = "text_color"
  case selectedPreedit = "hilited_text_color"
  case preeditBackground = "preedit_back_color"
  case selectedPreeditBackground = "hilited_back_color"
  case candidateBackground = "candidate_back_color"
  case border = "border_color"
  case accent = "accent_text_color"
  case warning = "warning_text_color"

  func color(in theme: SquirrelTheme) -> NSColor {
    switch self {
    case .background: return theme.backgroundColor
    case .candidate: return theme.attrs[.foregroundColor] as? NSColor ?? .labelColor
    case .selectedBackground: return theme.highlightedBackColor ?? .clear
    case .selectedCandidate: return theme.highlightedAttrs[.foregroundColor] as? NSColor ?? .labelColor
    case .label: return theme.labelAttrs[.foregroundColor] as? NSColor ?? .secondaryLabelColor
    case .selectedLabel: return theme.labelHighlightedAttrs[.foregroundColor] as? NSColor ?? .secondaryLabelColor
    case .comment: return theme.commentAttrs[.foregroundColor] as? NSColor ?? .secondaryLabelColor
    case .selectedComment: return theme.commentHighlightedAttrs[.foregroundColor] as? NSColor ?? .secondaryLabelColor
    case .preedit: return theme.preeditAttrs[.foregroundColor] as? NSColor ?? .labelColor
    case .selectedPreedit: return theme.preeditHighlightedAttrs[.foregroundColor] as? NSColor ?? .labelColor
    case .preeditBackground: return theme.preeditBackgroundColor ?? .clear
    case .selectedPreeditBackground: return theme.highlightedPreeditColor ?? .clear
    case .candidateBackground: return theme.candidateBackColor ?? .clear
    case .border: return theme.borderColor ?? .clear
    case .accent: return theme.accentCommentTextColor ?? .controlAccentColor
    case .warning: return theme.warningCommentTextColor ?? .systemOrange
    }
  }

  static func encode(_ color: NSColor, in space: NSColorSpace) -> RimePreferences.AppearanceValue? {
    guard let color = color.usingColorSpace(space) else { return nil }
    let channels = [color.alphaComponent, color.blueComponent, color.greenComponent, color.redComponent]
      .map { Int((min(1, max(0, $0)) * 255).rounded()) }
    return .text(String(format: "0x%02x%02x%02x%02x", channels[0], channels[1], channels[2], channels[3]))
  }

  var id: String { rawValue }
  var name: String {
    switch self {
    case .background: return "窗口背景"
    case .candidate: return "候选文字"
    case .selectedBackground: return "高亮背景"
    case .selectedCandidate: return "高亮文字"
    case .label: return "候选序号"
    case .selectedLabel: return "高亮序号"
    case .comment: return "注释文字"
    case .selectedComment: return "高亮注释"
    case .preedit: return "预编辑文字"
    case .selectedPreedit: return "选中预编辑文字"
    case .preeditBackground: return "预编辑背景"
    case .selectedPreeditBackground: return "选中预编辑背景"
    case .candidateBackground: return "候选背景"
    case .border: return "边框"
    case .accent: return "强调注释"
    case .warning: return "警示注释"
    }
  }
}

struct CandidateThemeDraft: Identifiable {
  static let prefix = "wanxiang_theme_"

  let id: String
  let source: String
  let dark: Bool
  let originalName: String
  var name: String
  var colors: [String: RimePreferences.AppearanceValue] = [:]

  var isExisting: Bool { id == source }
  var hasChanges: Bool { !isExisting || name.trimmingCharacters(in: .whitespacesAndNewlines) != originalName || !colors.isEmpty }

  init(theme: Scheme, dark: Bool, copy: Bool) {
    self.source = theme.id
    self.dark = dark
    id = copy ? Self.prefix + UUID().uuidString.lowercased().replacingOccurrences(of: "-", with: "") : theme.id
    let name = copy ? "\(theme.name) · 副本" : theme.name
    self.name = name
    originalName = name
  }
}

struct CandidatePreview: View {
  let theme: SquirrelTheme

  var body: some View {
    CandidateSample(theme: theme)
      .frame(maxWidth: .infinity)
      .frame(height: theme.vertical ? 175 : theme.linear ? 94 : 140)
      .clipped()
      .allowsHitTesting(false)
      .accessibilityElement(children: .ignore)
      .accessibilityLabel("候选预览，万象拼音，Hello world，万象")
  }
}

private struct CandidateSample: NSViewRepresentable {
  let theme: SquirrelTheme

  func makeNSView(context: Context) -> SampleCanvas { SampleCanvas(frame: .zero) }
  func updateNSView(_ canvas: SampleCanvas, context: Context) { canvas.apply(theme) }
}

// Keep preview rendering inside the settings window. Never open an IMK panel
// or bind its click handlers to a live typing session.
private final class SampleCanvas: NSView {
  private let content = NSView()
  private let sample = SquirrelView(frame: .zero)
  private let backdrop = NSVisualEffectView()
  private var lastSize = NSSize.zero

  override init(frame frameRect: NSRect) {
    super.init(frame: frameRect)
    addSubview(content)
    backdrop.blendingMode = .withinWindow
    backdrop.material = .hudWindow
    backdrop.wantsLayer = true
    backdrop.layer?.mask = sample.shape
    content.addSubview(backdrop)
    content.addSubview(sample)
    content.addSubview(sample.textView)
  }

  required init?(coder: NSCoder) { return nil }

  func apply(_ theme: SquirrelTheme) {
    sample.lightTheme = theme
    sample.darkTheme = theme
    appearance = NSAppearance(named: theme.isDark ? .darkAqua : .aqua)
    backdrop.isHidden = !theme.translucency
    content.alphaValue = theme.alpha
    lastSize = .zero
    needsLayout = true
  }

  override func layout() {
    super.layout()
    guard bounds.width > 0, bounds.height > 0, lastSize != bounds.size else { return }
    lastSize = bounds.size
    let theme = sample.currentTheme
    sample.textView.textContainerInset = theme.edgeInset
    let width = max(190, theme.vertical ? bounds.height : bounds.width - 2 * theme.edgeInset.width - theme.pagingOffset)
    sample.render(preedit: "wan xiang", selection: NSRange(location: 4, length: 5),
                  candidates: ["万象拼音", "Hello world 🙂", "万象"], comments: ["wàn xiàng", "", "wàn xiàng"],
                  labels: ["1", "2", "3"], highlighted: 0, reversed: theme.vertical && !theme.linear && theme.verticalLeftToRight, page: 0, lastPage: false,
                  size: NSSize(width: width, height: .greatestFiniteMagnitude))
    let rect = sample.contentRect
    let w = max(1, ceil(rect.width + theme.edgeInset.width * 2 + theme.pagingOffset))
    let h = max(1, ceil(rect.height + theme.edgeInset.height * 2))
    let size = theme.vertical ? NSSize(width: h, height: w) : NSSize(width: w, height: h)
    let scale = min(1, min(bounds.width / size.width, bounds.height / size.height))
    content.boundsRotation = 0
    content.frame = NSRect(x: (bounds.width - size.width * scale) / 2, y: (bounds.height - size.height * scale) / 2,
                           width: size.width * scale, height: size.height * scale)
    content.bounds = NSRect(origin: .zero, size: size)
    if theme.vertical {
      content.boundsRotation = -90
      content.setBoundsOrigin(NSPoint(x: 0, y: size.width))
    }
    sample.frame = content.bounds
    backdrop.frame = content.bounds
    var frame = content.bounds
    frame.origin.x += theme.pagingOffset
    frame.size.width = max(1, frame.width - theme.pagingOffset)
    sample.textView.frame = frame
    sample.textView.setBoundsOrigin(.zero)
  }
}

struct CandidateThemeEditor: View {
  @ObservedObject var model: SettingsWindow
  @State var draft: CandidateThemeDraft
  @State private var saveFailed = false
  @Environment(\.dismiss) private var dismiss
  @Environment(\.colorScheme) private var colorScheme

  var body: some View {
    let theme = model.preview(scheme: draft.source, dark: draft.dark, colors: draft.colors)
    let chrome = WanxiangGetSettingsColors(colorScheme == .dark)
    VStack(alignment: .leading, spacing: 0) {
      Text(draft.isExisting ? "编辑主题" : "新建主题").font(.title2.weight(.semibold))
        .padding(.horizontal, 24).padding(.top, 18)
      CandidatePreview(theme: theme)
        .padding(.horizontal, 24).padding(.vertical, 14)
      Divider()
      Form {
        TextField("主题名称", text: $draft.name)
        Section("候选配色") {
          ForEach(ThemeColor.allCases) { field in
            ColorPicker(field.name, selection: Binding(
              get: { Color(nsColor: field.color(in: theme)) },
              set: { setColor($0, for: field) }
            ), supportsOpacity: true)
          }
        }
      }
      .formStyle(.grouped)
      Divider()
      HStack {
        if saveFailed {
          Text(model.message).font(.caption).foregroundStyle(settingsGray(chrome.muted))
        }
        Spacer()
        Button("取消") { dismiss() }.keyboardShortcut(.cancelAction)
        Button("保存") {
          if model.save(theme: draft) { dismiss() }
          else { saveFailed = true }
        }
        .buttonStyle(SettingsPrimaryButton(palette: chrome))
        .keyboardShortcut(.defaultAction)
        .disabled(!draft.hasChanges || draft.name.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty || model.busy)
      }
      .padding(16)
    }
    .frame(width: 560, height: 635)
    .background(settingsGray(chrome.surface))
    .foregroundStyle(settingsGray(chrome.ink))
  }

  private func setColor(_ value: Color, for field: ThemeColor) {
    if let color = ThemeColor.encode(NSColor(value), in: model.colorSpace(for: draft.source)) {
      draft.colors[field.rawValue] = color
    }
  }
}
