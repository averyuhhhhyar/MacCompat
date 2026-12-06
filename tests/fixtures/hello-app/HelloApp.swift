// SPDX-License-Identifier: GPL-3.0-or-later
import Cocoa

final class AppDelegate: NSObject, NSApplicationDelegate {
    private var window: NSWindow!

    func applicationDidFinishLaunching(_ notification: Notification) {
        window = NSWindow(
            contentRect: NSRect(x: 200, y: 200, width: 300, height: 150),
            styleMask: [.titled, .closable, .miniaturizable],
            backing: .buffered,
            defer: false
        )
        window.isReleasedWhenClosed = false
        window.title = "Hello App"

        let button = NSButton(frame: NSRect(x: 90, y: 55, width: 120, height: 32))
        button.title = "Say Hello"
        button.target = self
        button.action = #selector(sayHello(_:))

        window.contentView?.addSubview(button)
        window.makeKeyAndOrderFront(nil)
    }

    @objc func sayHello(_ sender: Any?) {
        let alert = NSAlert()
        alert.messageText = "Hello, World!"
        alert.informativeText = "Click OK to return to Hello App."
        alert.addButton(withTitle: "OK")
        alert.runModal()
    }

    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool {
        return true
    }
}

let app = NSApplication.shared
let delegate = AppDelegate()
app.delegate = delegate
app.setActivationPolicy(.regular)
app.run()
