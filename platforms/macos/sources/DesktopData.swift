// SPDX-License-Identifier: GPL-3.0-or-later
import Foundation

struct ResourceCatalog: Decodable {
  struct Target: Decodable, Identifiable {
    let scheme, title, kind, symbol, label, warning: String
    var id: String { scheme + ":" + kind + ":" + symbol }
    var displayName: String { title + " · " + (label == symbol ? symbol : label + "  " + symbol) }
    var suffix: String { kind == "DICTIONARY" ? ".dict.yaml" : kind == "REWRITE" ? ".txt" : ".yaml" }
  }

  struct Asset: Decodable, Identifiable {
    let kind, file: String
    var id: String { kind + ":" + file }
  }

  struct Binding: Decodable, Identifiable {
    let kind, symbol, file: String
    let enabled: Bool
    var id: String { kind + ":" + symbol + ":" + file }
  }

  var targets: [Target] = []
  var assets: [Asset] = []
  var bindings: [Binding] = []
}

struct RemoteSettings: Codable {
  var scheme = "https"
  var host = ""
  var port = 5006
  var folder = "home/rime-sync"
  var account = ""
  var enabled = false
  var mode = 0
  var minutes = 0
  var password: String?
}

enum DesktopData {
  struct Failure: LocalizedError {
    let errorDescription: String?
    init(_ message: String) { errorDescription = message }
  }

  private static func decode(_ ptr: UnsafeMutablePointer<CChar>?) throws -> Data {
    guard let ptr else { throw Failure("无法读取操作结果") }
    defer { free(ptr) }
    let data = Data(bytes: ptr, count: strlen(ptr))
    if let result = try JSONSerialization.jsonObject(with: data) as? [String: Any],
       let message = result["error"] as? String { throw Failure(message) }
    return data
  }

  static func downloadModel(_ path: String, progress: Progress) throws {
    try withExtendedLifetime(progress) {
      let context = Unmanaged.passUnretained(progress).toOpaque()
      _ = try decode(WXDownloadModel(path, { percent, context in
        guard let context else { return }
        Unmanaged<Progress>.fromOpaque(context).takeUnretainedValue().completedUnitCount = Int64(percent)
      }, context))
    }
  }

  static func library(_ path: String) throws -> ResourceCatalog {
    let data = try decode(WanxiangResources(path, #"{"action":"list"}"#, false))
    return try JSONDecoder().decode(ResourceCatalog.self, from: data)
  }

  static func apply(_ path: String, request: String) throws {
    _ = try decode(WanxiangResources(path, request, true))
  }

  static func relocate(_ path: String, to folder: String, id: String) throws {
    _ = try decode(WanxiangChangeLocation(path, folder, id))
  }

  static func options(_ path: String) throws -> RemoteSettings {
    let data = try decode(WXWebDAV(path, "load", "{}"))
    if data == Data("{}".utf8) { return RemoteSettings() }
    return try JSONDecoder().decode(RemoteSettings.self, from: data)
  }

  static func configure(_ path: String, settings: RemoteSettings, test: Bool) throws {
    let request = String(decoding: try JSONEncoder().encode(settings), as: UTF8.self)
    let action = test ? "test" : (settings.enabled ? "save" : "disable")
    _ = try decode(WXWebDAV(path, action, request))
  }

  static func transfer(_ path: String) throws -> (Int, Int) {
    let data = try decode(WXWebDAV(path, "sync", "{}"))
    let result = try JSONDecoder().decode([String: Int].self, from: data)
    return (result["uploaded"] ?? 0, result["downloaded"] ?? 0)
  }
}
