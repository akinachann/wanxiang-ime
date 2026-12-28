/* SPDX-License-Identifier: GPL-3.0-or-later */
import Foundation

/// Import source files only. Never import another installation's identity,
/// input method preferences, synchronised snapshots or compiled user data.
enum SchemeImport {
  static func copy(from source: URL, to destination: URL) throws -> Int {
    let files = FileManager.default
    let root = source.resolvingSymlinksInPath().standardizedFileURL
    let target = destination.resolvingSymlinksInPath().standardizedFileURL
    guard root.path != "/", target.path != "/",
          !root.pathComponents.starts(with: target.pathComponents),
          !target.pathComponents.starts(with: root.pathComponents) else {
      throw CocoaError(.fileReadInvalidFileName)
    }
    let excluded: Set<String> = ["build", "sync", "user.yaml", "installation.yaml",
                                 "default.yaml", "default.custom.yaml", "squirrel.yaml", "squirrel.custom.yaml"]
    let allowed: Set<String> = ["yaml", "txt", "tsv", "lua", "json", "bin", "dlm",
                                "ico", "png", "jpg", "jpeg", "svg"]
    let keys: Set<URLResourceKey> = [.isDirectoryKey, .isRegularFileKey, .isSymbolicLinkKey]
    var pending = [(root, target)]
    var copies = [(URL, URL)]()
    var hasScheme = false
    while let (dir, output) = pending.popLast() {
      let entries = try files.contentsOfDirectory(at: dir, includingPropertiesForKeys: Array(keys),
                                                   options: [.skipsHiddenFiles])
      for url in entries {
        let name = url.lastPathComponent
        let lower = name.lowercased()
        if excluded.contains(lower) || lower.contains(".userdb") { continue }
        let attributes = try url.resourceValues(forKeys: keys)
        if attributes.isSymbolicLink == true { continue }
        let dest = output.appendingPathComponent(name)
        // Even a dangling link must not redirect the copy outside the target.
        if (try? files.destinationOfSymbolicLink(atPath: dest.path)) != nil {
          throw CocoaError(.fileWriteNoPermission)
        }
        var isDirectory: ObjCBool = false
        let exists = files.fileExists(atPath: dest.path, isDirectory: &isDirectory)
        if attributes.isDirectory == true {
          if exists && !isDirectory.boolValue { throw CocoaError(.fileWriteFileExists) }
          pending.append((url, dest))
        } else if attributes.isRegularFile == true && allowed.contains(url.pathExtension.lowercased()) {
          if dir == root && name.hasSuffix(".schema.yaml") { hasScheme = true }
          if !exists { copies.append((url, dest)) }
        }
      }
    }
    guard hasScheme else { throw CocoaError(.fileReadInvalidFileName) }
    for (input, output) in copies {
      try files.createDirectory(at: output.deletingLastPathComponent(), withIntermediateDirectories: true)
      try files.copyItem(at: input, to: output)
    }
    return copies.count
  }
}
