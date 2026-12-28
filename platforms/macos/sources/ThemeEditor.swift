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
    VStack(alignment: .leading, spacing: 7) {
      Text("wan xiang")
        .font(sampleFont(theme.preeditFont))
        .foregroundStyle(ink(theme.preeditHighlightedAttrs))
        .background(Color(nsColor: theme.highlightedPreeditColor ?? theme.preeditBackgroundColor ?? .clear))
        .padding(.horizontal, 5)
      if theme.linear && !theme.vertical {
        ViewThatFits(in: .horizontal) {
          HStack(spacing: 7) { examples }
          VStack(alignment: .leading, spacing: 4) { examples }
        }
      } else {
        VStack(alignment: .leading, spacing: 4) { examples }
      }
    }
    .padding(9)
    .background(Color(nsColor: theme.backgroundColor), in: RoundedRectangle(cornerRadius: max(0, theme.cornerRadius)))
    .overlay {
      RoundedRectangle(cornerRadius: max(0, theme.cornerRadius))
        .stroke(Color(nsColor: theme.borderColor ?? .separatorColor), lineWidth: 1)
    }
    .opacity(theme.alpha)
    .accessibilityLabel("候选预览")
  }

  private var examples: some View {
    Group {
      row("1", "万象拼音", "wàn xiàng", selected: true)
      row("2", "Hello world 🙂", "", selected: false)
      row("3", "万象", "wàn xiàng", selected: false)
    }
  }

  private func row(_ number: String, _ candidate: String, _ note: String, selected: Bool) -> some View {
    let attrs = selected ? theme.highlightedAttrs : theme.attrs
    let label = selected ? theme.labelHighlightedAttrs : theme.labelAttrs
    let comment = selected ? theme.commentHighlightedAttrs : theme.commentAttrs
    return HStack(spacing: 6) {
      Text(number).font(sampleFont(theme.labelFont)).foregroundStyle(ink(label))
      Text(candidate).font(sampleFont(theme.font)).foregroundStyle(ink(attrs))
      if !note.isEmpty { Text(note).font(sampleFont(theme.commentFont)).foregroundStyle(ink(comment)) }
    }
    .lineLimit(1)
    .padding(.horizontal, 6)
    .padding(.vertical, 4)
    .background(Color(nsColor: (selected ? theme.highlightedBackColor : theme.candidateBackColor) ?? .clear),
                in: RoundedRectangle(cornerRadius: max(0, theme.hilitedCornerRadius)))
  }

  private func sampleFont(_ font: NSFont) -> Font {
    .custom(font.fontName, size: font.pointSize)
  }

  private func ink(_ attributes: [NSAttributedString.Key: Any]) -> Color {
    Color(nsColor: attributes[.foregroundColor] as? NSColor ?? .labelColor)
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
