// Prints the CGWindowID of the first on-screen window owned by the requested process.
// Used only to capture the Ergaster window (never the whole screen): screencapture -l <id> out.png
// Layer 0 is a normal window; layer 3 the floating level the application takes when it is asked for an exact size (LAB_UX_SIZE, src/platform/macos.m).
import CoreGraphics
import Foundation
let needle = CommandLine.arguments.count > 1 ? CommandLine.arguments[1].lowercased() : "ergaster"
// Optional second argument: the process id of the application; the window must belong to exactly that process.
let wantedPid = CommandLine.arguments.count > 2 ? Int(CommandLine.arguments[2]) : nil
let list = CGWindowListCopyWindowInfo([.optionOnScreenOnly, .excludeDesktopElements], kCGNullWindowID) as? [[String: Any]] ?? []
for window in list {
    let owner = (window[kCGWindowOwnerName as String] as? String ?? "").lowercased()
    let layer = window[kCGWindowLayer as String] as? Int ?? 1
    let bounds = window[kCGWindowBounds as String] as? [String: Any] ?? [:]
    let width = bounds["Width"] as? Double ?? 0
    let pid = window[kCGWindowOwnerPID as String] as? Int ?? 0
    // Finder uses the bundle name. The executable launched from a checkout is still lab.
    let matches = owner == needle || (needle == "ergaster" && owner == "lab")
    if matches && (layer == 0 || layer == 3) && width > 200 && (wantedPid == nil || wantedPid == pid) {
        print(window[kCGWindowNumber as String] as? Int ?? 0)
        break
    }
}
