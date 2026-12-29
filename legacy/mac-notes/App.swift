import AppKit
import SwiftUI

@main @MainActor
final class LiveNotesApp: NSObject, NSApplicationDelegate, NSWindowDelegate {
    private var mainWindow: NSWindow!
    private var receiver: Receiver!
    private let fixture = CommandLine.arguments.contains("--fixture") || CommandLine.arguments.contains("--demo")

    static func main() {
        signal(SIGPIPE, SIG_IGN)
        if CommandLine.arguments.contains("--fixture-worker") { Receiver.fixtureWorker(); return }
        if CommandLine.arguments.contains("--self-test") { Receiver.verify(); return }
        let app = NSApplication.shared
        let delegate = LiveNotesApp()
        app.delegate = delegate
        app.setActivationPolicy(.regular)
        withExtendedLifetime(delegate) { app.run() }
    }

    func applicationDidFinishLaunching(_ notification: Notification) {
        if let id = Bundle.main.bundleIdentifier,
           let other = NSRunningApplication.runningApplications(withBundleIdentifier: id)
                .first(where: { $0.processIdentifier != getpid() }) {
            other.activate(options: [.activateAllWindows])
            NSApp.terminate(nil)
            return
        }

        receiver = Receiver(fixture: fixture)
        receiver.show = { [weak self] in self?.present() }
        NSApp.appearance = NSAppearance(named: .darkAqua)
        mainWindow = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 780, height: 665),
                              styleMask: [.titled, .fullSizeContentView, .closable, .miniaturizable, .resizable],
                              backing: .buffered, defer: false)
        mainWindow.title = "OpenAI Live · 대화 수신기"
        mainWindow.titleVisibility = .hidden
        mainWindow.titlebarAppearsTransparent = true
        mainWindow.isMovableByWindowBackground = true
        mainWindow.isReleasedWhenClosed = false
        mainWindow.isRestorable = false
        mainWindow.delegate = self
        mainWindow.contentView = NSHostingView(rootView: NotesView(receiver: receiver, fixture: fixture))
        mainWindow.setContentSize(NSSize(width: 780, height: 665))
        mainWindow.minSize = NSSize(width: 610, height: 510)
        mainWindow.center()
        setupMenu()
        present()
        receiver.start()
    }

    private func setupMenu() {
        let bar = NSMenu()
        func menu(_ title: String) -> NSMenu {
            let item = NSMenuItem()
            let list = NSMenu(title: title)
            bar.addItem(item)
            item.submenu = list
            return list
        }
        let app = menu("대화 수신기")
        app.addItem(withTitle: "대화 수신기 가리기", action: #selector(NSApplication.hide(_:)), keyEquivalent: "h")
        app.addItem(.separator())
        app.addItem(withTitle: "대화 수신기 종료", action: #selector(NSApplication.terminate(_:)), keyEquivalent: "q")
        let edit = menu("편집")
        edit.addItem(withTitle: "복사", action: #selector(NSText.copy(_:)), keyEquivalent: "c")
        edit.addItem(withTitle: "모두 선택", action: #selector(NSText.selectAll(_:)), keyEquivalent: "a")
        let window = menu("윈도우")
        window.addItem(withTitle: "대화 수신기 보기", action: #selector(present), keyEquivalent: "1").target = self
        window.addItem(withTitle: "최소화", action: #selector(NSWindow.performMiniaturize(_:)), keyEquivalent: "m")
        window.addItem(withTitle: "창 닫기", action: #selector(NSWindow.performClose(_:)), keyEquivalent: "w")
        NSApp.mainMenu = bar
    }

    @objc private func present() {
        NSApp.unhide(nil)
        if mainWindow.isMiniaturized { mainWindow.deminiaturize(nil) }
        mainWindow.makeKeyAndOrderFront(nil)
        NSApp.activate()
    }

    func windowShouldClose(_ sender: NSWindow) -> Bool {
        sender.orderOut(nil) // Keep the receiver listening until explicit pause or quit.
        return false
    }

    func applicationShouldHandleReopen(_ sender: NSApplication, hasVisibleWindows flag: Bool) -> Bool {
        present()
        return false
    }
    func applicationWillTerminate(_ notification: Notification) { receiver?.stop() }
}
