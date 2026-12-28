/* SPDX-License-Identifier: GPL-3.0-or-later */
import AppKit
import SwiftUI

struct SettingsFontPicker: View {
  @Binding var selected: String
  @Environment(\.dismiss) private var dismiss
  @State private var search = ""
  @State private var order: [String]
  private let families = NSFontManager.shared.availableFontFamilies.sorted()

  init(selected: Binding<String>) {
    _selected = selected
    var seen = Set<String>()
    let names = selected.wrappedValue.split(separator: ",").map { $0.trimmingCharacters(in: .whitespaces) }
    _order = State(initialValue: names.filter { !$0.isEmpty && seen.insert($0.lowercased()).inserted })
  }

  var body: some View {
    VStack(alignment: .leading, spacing: 12) {
      Text("字体与备用顺序").font(.title2.weight(.semibold))
      Text("从上到下依次尝试。拖动列表或用箭头调整顺序。").foregroundStyle(.secondary)
      List {
        ForEach(order, id: \.self) { family in
          HStack {
            Text(family).lineLimit(1)
            Spacer()
            Button { move(family, first: true) } label: { Image(systemName: "arrow.up.to.line") }
              .help("设为首选").disabled(family == order.first)
            Button { move(family, by: -1) } label: { Image(systemName: "chevron.up") }
              .help("上移").disabled(family == order.first)
            Button { move(family, by: 1) } label: { Image(systemName: "chevron.down") }
              .help("下移").disabled(family == order.last)
            Button { order.removeAll { $0 == family } } label: { Image(systemName: "minus.circle") }.help("移除")
          }
          .buttonStyle(.borderless)
        }
        .onMove { order.move(fromOffsets: $0, toOffset: $1) }
      }.frame(height: 114)
      TextField("搜索本机字体", text: $search).textFieldStyle(.roundedBorder)
      List(families.filter { search.isEmpty || $0.localizedCaseInsensitiveContains(search) }, id: \.self) { family in
        let added = order.contains { $0.caseInsensitiveCompare(family) == .orderedSame }
        Button { order.append(family) } label: {
          HStack {
            Text(family)
            Spacer()
            Text("万象 Hello world 🙂").font(.custom(family, size: 15))
            Image(systemName: added ? "checkmark" : "plus.circle")
          }.contentShape(Rectangle())
        }.buttonStyle(.plain).disabled(added)
      }
      HStack {
        Spacer()
        Button("取消") { dismiss() }.keyboardShortcut(.cancelAction)
        Button("确定") {
          selected = order.joined(separator: ", ")
          dismiss()
        }.keyboardShortcut(.defaultAction)
      }
    }.padding(18).frame(width: 520, height: 500)
  }

  private func move(_ family: String, by delta: Int = 0, first: Bool = false) {
    guard let index = order.firstIndex(of: family) else { return }
    let target = first ? 0 : index + delta
    guard order.indices.contains(target) else { return }
    order.remove(at: index)
    order.insert(family, at: target)
  }
}

struct RunningApplicationPicker: View {
  @Binding var selected: String
  @Environment(\.dismiss) private var dismiss
  @State private var apps: [Scheme] = []
  @State private var search = ""

  var body: some View {
    VStack(spacing: 12) {
      HStack {
        TextField("搜索应用名称或标识", text: $search)
        Button("刷新", action: refresh)
      }
      List(apps.filter {
        search.isEmpty || $0.name.localizedCaseInsensitiveContains(search) || $0.id.localizedCaseInsensitiveContains(search)
      }) { app in
        Button {
          selected = app.id
          dismiss()
        } label: {
          VStack(alignment: .leading) {
            Text(app.name)
            Text(app.id).font(.caption).foregroundStyle(.secondary)
          }.frame(maxWidth: .infinity, alignment: .leading).contentShape(Rectangle())
        }.buttonStyle(.plain)
      }
      HStack {
        Spacer()
        Button("取消") { dismiss() }.keyboardShortcut(.cancelAction)
      }
    }
    .padding(16).frame(width: 460, height: 400)
    .onAppear(perform: refresh)
  }

  private func refresh() {
    var seen = Set<String>()
    apps = NSWorkspace.shared.runningApplications.compactMap { app -> Scheme? in
      guard app.activationPolicy == .regular, let id = app.bundleIdentifier, id != Bundle.main.bundleIdentifier,
            !id.isEmpty, !id.contains("/"), seen.insert(id).inserted else { return nil }
      return Scheme(id: id, name: app.localizedName ?? id)
    }.sorted { $0.name.localizedStandardCompare($1.name) == .orderedAscending }
  }
}
