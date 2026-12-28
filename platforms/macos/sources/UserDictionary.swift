/* SPDX-License-Identifier: GPL-3.0-or-later */
import Foundation

enum DictionaryAction: String, CaseIterable {
  case backup = "备份"
  case restore = "恢复"
  case exportFile = "导出"
  case importFile = "导入"
}

enum UserDictionary {
  static var syncDirectory: URL? {
    var buffer = [CChar](repeating: 0, count: 8192)
    rime_get_api_stdbool().pointee.get_sync_dir_s(&buffer, buffer.count)
    let path = String(cString: buffer)
    return path.hasPrefix("/") ? URL(fileURLWithPath: path, isDirectory: true) : nil
  }

  // Inspect names only. Opening a live LevelDB from the settings window would
  // compete for the input session's lock.
  static func names(in root: URL) -> [String] {
    let keys: Set<URLResourceKey> = [.isDirectoryKey, .isSymbolicLinkKey]
    guard let files = try? FileManager.default.contentsOfDirectory(
      at: root, includingPropertiesForKeys: Array(keys), options: [.skipsHiddenFiles]
    ) else { return [] }
    return files.compactMap { file -> String? in
      guard file.pathExtension == "userdb", let attrs = try? file.resourceValues(forKeys: keys),
            attrs.isDirectory == true, attrs.isSymbolicLink != true else { return nil }
      return file.deletingPathExtension().lastPathComponent
    }.sorted()
  }

  // Only call after the owner has released sessions and suspended new ones.
  static func perform(_ action: DictionaryAction, name: String, file: URL?) -> Bool {
    guard !name.isEmpty, !name.hasPrefix("."), !name.contains("/"), !name.contains("\\"),
          let levers = WanxiangLevers(rime_get_api_stdbool())?.pointee else { return false }
    if action == .backup { return file == nil && levers.backup_user_dict(name) }
    guard let file, file.isFileURL, file.lastPathComponent == name + ".userdb.tsv" else { return false }
    let manager = FileManager.default
    if action == .exportFile {
      let folder = file.deletingLastPathComponent().appendingPathComponent(".wanxiang-\(UUID().uuidString)")
      do {
        try manager.createDirectory(at: folder, withIntermediateDirectories: false,
                                    attributes: [.posixPermissions: 0o700])
        defer { try? manager.removeItem(at: folder) }
        let temp = folder.appendingPathComponent(file.lastPathComponent)
        guard levers.export_user_dict(name, temp.path) >= 0 else { return false }
        // FileManager refuses to replace a destination that already exists.
        try manager.moveItem(at: temp, to: file)
        return true
      } catch { return false }
    }
    guard let attrs = try? file.resourceValues(forKeys: [.isRegularFileKey, .isSymbolicLinkKey]),
          attrs.isRegularFile == true, attrs.isSymbolicLink != true else { return false }
    if action == .importFile { return levers.import_user_dict(name, file.path) >= 0 }
    // The native restore API also checks the sync root and all path components.
    return levers.restore_user_dict(file.path)
  }
}
