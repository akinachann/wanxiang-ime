//
//  Based on Squirrel's Main.swift, created by Leo Liu on 5/10/24.
//  SPDX-License-Identifier: GPL-3.0-or-later
//

import AppKit
import InputMethodKit

@main
struct WanxiangApp {
  static let name = "万象拼音"
  static let id = "org.wanxiang.inputmethod.Wanxiang"
  static let version = Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String ?? ""
  static let appDir = Bundle.main.bundleURL
  static let sharedDir = Bundle.main.sharedSupportURL!
  static let defaultUserDir = FileManager.default.homeDirectoryForCurrentUser.appendingPathComponent("Library/Wanxiang", isDirectory: true)
  static let directoryKey = "WanxiangUserDirectory"

  static func validUserDir(_ url: URL) -> Bool {
    let manager = FileManager.default
    let dir = url.resolvingSymlinksInPath().standardizedFileURL
    var isDirectory: ObjCBool = false
    return url.isFileURL && dir.path != "/" && !dir.pathComponents.starts(with: appDir.pathComponents) &&
      manager.fileExists(atPath: dir.path, isDirectory: &isDirectory) && isDirectory.boolValue &&
      manager.isReadableFile(atPath: dir.path) && manager.isWritableFile(atPath: dir.path)
  }

  // Pin all live sessions, logging, sync and downloads to one root. Never
  // switch an active engine to another directory under an open userdb.
  static let userDir: URL = {
    guard let path = UserDefaults.standard.string(forKey: directoryKey), path.hasPrefix("/") else { return defaultUserDir }
    let url = URL(fileURLWithPath: path, isDirectory: true)
    return validUserDir(url) ? url : defaultUserDir
  }()
  static let logDir = userDir.appendingPathComponent("log", isDirectory: true)
  static let releases = URL(string: "https://github.com/amzxyz/wanxiang-ime/releases")!
  static let builds = URL(string: "https://github.com/amzxyz/wanxiang-ime/actions/workflows/macos-build.yml")!

  static let reloadNotification = Notification.Name(id + ".reload")
  static let syncNotification = Notification.Name(id + ".sync")
  static let preferencesNotification = Notification.Name(id + ".preferences")

  static func isInputSource(_ inputSourceID: String) -> Bool {
    inputSourceID == id || inputSourceID.hasPrefix(id + ".")
  }

  static func setUpRime(user: URL, logs: URL) throws {
    for directory in [user, logs] {
      try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
    }
    // Relative OpenCC paths are resolved from the bundled scheme directory.
    guard FileManager.default.changeCurrentDirectoryPath(sharedDir.path) else {
      throw CocoaError(.fileNoSuchFile)
    }
    WanxiangSetup(rime_get_api_stdbool(), sharedDir.path, user.path, logs.path, version)
  }

  @MainActor static func main() {
    switch CommandLine.arguments.dropFirst().first {
    case "--register-input-source":
      exit(TISRegisterInputSource(appDir as CFURL) == noErr ? 0 : 1)
    case "--enable-input-source":
      SquirrelInstaller().enable()
      return
    case "--quit":
      NSRunningApplication.runningApplications(withBundleIdentifier: id)
        .filter { $0.processIdentifier != ProcessInfo.processInfo.processIdentifier }.forEach { $0.terminate() }
      return
    case "--reload", "--sync", "--settings":
      let action = CommandLine.arguments[1]
      let notice = action == "--reload" ? reloadNotification :
        action == "--sync" ? syncNotification : preferencesNotification
      DistributedNotificationCenter.default().postNotificationName(notice, object: nil, userInfo: nil, deliverImmediately: true)
      return
    case "--verify-install":
      do {
        try InstallationCheck.run()
        return
      } catch {
        FileHandle.standardError.write(Data("Wanxiang verification failed: \(error)\n".utf8))
        exit(1)
      }
    default:
      break
    }

    autoreleasepool {
      guard Bundle.main.bundleIdentifier == id,
            let connection = Bundle.main.object(forInfoDictionaryKey: "InputMethodConnectionName") as? String else {
        fatalError("Invalid Wanxiang input method bundle")
      }
      let app = NSApplication.shared
      let delegate = SquirrelApplicationDelegate()
      let server = IMKServer(name: connection, bundleIdentifier: id)
      app.delegate = delegate
      app.setActivationPolicy(.accessory)
      do {
        try delegate.setupRime()
        delegate.startRime(fullCheck: false)
        delegate.loadSettings()
      } catch {
        NSLog("Cannot initialize Wanxiang: %@", String(describing: error))
        return
      }
      withExtendedLifetime((server, delegate)) { app.run() }
      delegate.shutdownRime()
    }
  }
}
