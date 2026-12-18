// Puts screenshots side by side with a caption each, for the before/after sheets of the reports (no external image library: AppKit only).
//   swiftc -O tools/compose_images.swift -o /tmp/compose_images && /tmp/compose_images out.png COLUMNS "caption=path.png" "caption=path.png" ...
import AppKit
let args = CommandLine.arguments
guard args.count >= 4, let columns = Int(args[2]), columns > 0 else { print("usage: compose_images out.png COLUMNS caption=path ..."); exit(2) }
var items: [(String, NSImage)] = []
for spec in args[3...] {
    guard let eq = spec.firstIndex(of: "=") else { continue }
    let caption = String(spec[..<eq]); let path = String(spec[spec.index(after: eq)...])
    guard let image = NSImage(contentsOfFile: path) else { print("cannot read \(path)"); exit(1) }
    items.append((caption, image))
}
let cell = items.map { $0.1.size }.reduce(CGSize.zero) { CGSize(width: max($0.width, $1.width), height: max($0.height, $1.height)) }
let margin: CGFloat = 24, captionHeight: CGFloat = 34
let rows = (items.count + columns - 1) / columns
let width = CGFloat(columns) * (cell.width + margin) + margin
let height = CGFloat(rows) * (cell.height + captionHeight + margin) + margin
let canvas = NSImage(size: CGSize(width: width, height: height))
canvas.lockFocus()
NSColor(white: 0.93, alpha: 1).setFill(); NSRect(x: 0, y: 0, width: width, height: height).fill()
let font = NSFont.systemFont(ofSize: 18, weight: .semibold)
for (i, item) in items.enumerated() {
    let column = i % columns, row = i / columns
    let x = margin + CGFloat(column) * (cell.width + margin)
    let top = height - margin - CGFloat(row) * (cell.height + captionHeight + margin)
    item.0.draw(at: NSPoint(x: x, y: top - 24), withAttributes: [.font: font, .foregroundColor: NSColor(white: 0.12, alpha: 1)])
    item.1.draw(in: NSRect(x: x, y: top - captionHeight - item.1.size.height, width: item.1.size.width, height: item.1.size.height))
}
canvas.unlockFocus()
guard let tiff = canvas.tiffRepresentation, let rep = NSBitmapImageRep(data: tiff), let png = rep.representation(using: .png, properties: [:]) else { exit(1) }
try png.write(to: URL(fileURLWithPath: args[1]))
print("wrote \(args[1]) (\(Int(width))x\(Int(height)))")
