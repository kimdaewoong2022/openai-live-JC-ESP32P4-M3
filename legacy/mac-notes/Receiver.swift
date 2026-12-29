import Foundation
import Combine
import Darwin

struct Note {
    let summary: String, transcript: String
    let duration: Int, turns: Int, partial: Bool
    let received = Date()
    let id = UUID() // Reset scroll/selection even on a deliberate re-export.
}

enum Link: String, Decodable {
    case waiting, connected, busy, receiving, error, offline, paused
    var title: String {
        switch self {
        case .waiting, .offline: "USB 연결 대기"
        case .connected: "USB 연결됨"
        case .busy: "USB 사용 중"
        case .receiving: "받는 중"
        case .error: "수신 오류"
        case .paused: "수신 일시 정지"
        }
    }
}

private struct Event: Decodable {
    let event: String
    let state: Link?
    let progress: Double?
    let id: String?
    let summary: String?, transcript: String?
    let duration: Int?, turns: Int?, partial: Bool?

    func note() -> (String, Note)? {
        guard event == "notes", let id, (1...128).contains(id.utf8.count),
              id.utf8.allSatisfy({ (48...57).contains($0) || (65...70).contains($0) || (97...102).contains($0) }),
              let summary, !summary.isEmpty, let transcript, !transcript.isEmpty,
              let duration, duration >= 0, let turns, turns >= 0, let partial else { return nil }
        return (id, Note(summary: summary, transcript: transcript, duration: duration,
                         turns: turns, partial: partial))
    }
}

// Delimit bytes before decoding. A read can split a Hangul code point.
private func readEvents(_ output: FileHandle, dispatch: (Event) -> Void) {
    let decoder = JSONDecoder()
    let limit = 24 * 1024 * 1024
    var line = Data(), invalid = false
    var bytes = [UInt8](repeating: 0, count: 65536)
    while true {
        let count = Darwin.read(output.fileDescriptor, &bytes, 65536)
        if count < 0 && errno == EINTR { continue }
        guard count > 0 else { break }
        let block = bytes.prefix(count)
        var start = block.startIndex
        while start < block.endIndex {
            let end = block[start...].firstIndex(of: 10) ?? block.endIndex
            if line.count + end - start > limit { invalid = true }
            if !invalid { line.append(contentsOf: block[start..<end]) }
            if end == block.endIndex { break }
            if !invalid, !line.isEmpty, let event = try? decoder.decode(Event.self, from: line) {
                dispatch(event)
            }
            line.removeAll(keepingCapacity: false)
            invalid = false
            start = end + 1
        }
    }
}

@MainActor final class Receiver: ObservableObject {
    @Published private(set) var state: Link = .waiting
    @Published private(set) var progress: Double?
    @Published private(set) var note: Note?
    @Published private(set) var paused = false
    var show: (() -> Void)?
    private var child: Process?
    private var input: FileHandle?
    private var generation = 0
    private let fixture: Bool
    init(fixture: Bool = false) { self.fixture = fixture }

    func clear() { note = nil }

    func toggle() {
        if paused || state == .error {
            paused = false
            state = .waiting
            if child == nil { start() } else { stopChild() }
        } else {
            paused = true
            state = .paused
            stopChild()
        }
    }

    private func stopChild() {
        generation += 1
        progress = nil
        try? input?.close()
        input = nil
        if let child, child.isRunning { child.terminate() }
    }

    func stop() {
        paused = true
        stopChild()
    }

    func start() {
        guard child == nil, !paused else { return }
        let root = Bundle.main.bundleURL.deletingLastPathComponent()
        let process = Process()
        if fixture {
            process.executableURL = Bundle.main.executableURL
            process.arguments = ["--fixture-worker"]
            if CommandLine.arguments.contains("--self-test") {
                process.arguments?.append("--large")
            }
        } else {
            let python = root.appendingPathComponent(".venv/bin/python")
            guard FileManager.default.isExecutableFile(atPath: python.path),
                  FileManager.default.isReadableFile(atPath: root.appendingPathComponent("notes_receiver.py").path)
            else { state = .error; return }
            process.currentDirectoryURL = root
            process.executableURL = python
            process.arguments = ["-B", "-u", "notes_receiver.py", "--stdio"]
            var env = ProcessInfo.processInfo.environment.filter { !$0.key.hasPrefix("PYTHON") }
            env["PYTHONIOENCODING"] = "utf-8"
            env["PYTHONNOUSERSITE"] = "1"
            process.environment = env
        }
        let sink = Pipe(), source = Pipe()
        process.standardInput = sink
        process.standardOutput = source
        process.standardError = FileHandle.nullDevice
        do { try process.run() } catch { state = .error; return }
        generation += 1
        let token = generation
        child = process
        input = sink.fileHandleForWriting
        let output = source.fileHandleForReading
        DispatchQueue.global(qos: .userInitiated).async { [weak self] in
            readEvents(output) { event in
                DispatchQueue.main.async { [weak self] in self?.receive(event, token: token) }
            }
            try? output.close()
            process.waitUntilExit()
            DispatchQueue.main.async { [weak self] in
                guard let self else { return }
                self.child = nil
                self.input = nil
                if !self.paused {
                    if self.generation != token { self.start() }
                    else { self.state = .error }
                }
            }
        }
    }

    private func receive(_ event: Event, token: Int) {
        guard !paused, token == generation else { return }
        if event.event == "status", let state = event.state {
            self.state = state
            progress = event.progress.map { min(1, max(0, $0)) }
        } else if let (id, accepted) = event.note() {
            note = accepted
            state = .connected
            progress = nil
            // Acknowledge only after validation and delivery to the view model.
            do { try input?.write(contentsOf: Data("OK \(id)\n".utf8)) }
            catch { state = .error }
            show?()
        }
    }

    // These modes never launch the Python worker or enumerate serial ports.
    static func fixtureWorker() {
        func emit(_ event: [String: Any]) {
            let bytes = try! JSONSerialization.data(withJSONObject: event)
            FileHandle.standardOutput.write(bytes + Data([10]))
        }
        emit(["event":"status", "state":"connected"])
        usleep(250_000)
        emit(["event":"status", "state":"receiving", "progress":0.5])
        usleep(300_000)
        let padding = CommandLine.arguments.contains("--large") ? String(repeating: "안녕하세요.", count: 65536) : ""
        emit(["event":"notes", "id":"bad\nID", "duration":1, "partial":false,
              "turns":1, "summary":"sample", "transcript":"sample"])
        emit(["event":"notes", "id":"af1056", "duration":116, "partial":false, "turns":4,
              "summary":"주요 대화\n• 나　창가에서 키울 허브를 추천해 주세요.\n   AI　햇볕이 잘 드는 창가라면 바질이나 로즈메리가 좋습니다.\n• 나　물은 언제 주면 좋을까요?\n   AI　겉흙이 말랐을 때 물을 충분히 주세요.\n\n할 일\n• 주말에 화분과 바질 모종을 살게요.",
              "transcript":"나\n창가에서 키울 허브를 추천해 주세요.\n\nAI\n햇볕이 잘 드는 창가라면 바질이나 로즈메리가 좋습니다.\n\n나\n주말에 화분과 바질 모종을 살게요. 물은 언제 주면 좋을까요?\n\nAI\n겉흙이 말랐을 때 물을 충분히 주세요. 받침에 남은 물은 비워 주세요." + padding])
        guard readLine() == "OK af1056" else { exit(1) }
        emit(["event":"status", "state":"connected", "progress":1.0])
        _ = readLine()
    }

    static func verify() {
        var shown = 0
        let receiver = Receiver(fixture: true)
        receiver.show = { shown += 1 }
        func wait(_ condition: () -> Bool) {
            let limit = Date().addingTimeInterval(6)
            while !condition() && Date() < limit {
                RunLoop.current.run(until: Date().addingTimeInterval(0.02))
            }
            guard condition() else {
                print("Offline check failed", receiver.state, shown, receiver.progress ?? -1,
                      receiver.child?.isRunning ?? false)
                receiver.stop()
                exit(1)
            }
        }
        for round in 1...2 {
            if round == 1 { receiver.start() } else { receiver.toggle() }
            wait { shown == round && receiver.progress == 1 && receiver.note?.turns == 4 &&
                   (receiver.note?.transcript.utf8.count ?? 0) > 1_048_576 }
            receiver.clear()
            receiver.toggle()
            wait { receiver.child == nil && receiver.state == .paused && receiver.note == nil }
        }
        print("PASS: invalid ID rejected, 1 MiB+ UTF-8 fixture → model → acknowledgment, clear, pause and restart")
    }
}
