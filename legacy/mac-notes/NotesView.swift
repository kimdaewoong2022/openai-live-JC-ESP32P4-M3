import AppKit
import SwiftUI
import UniformTypeIdentifiers

private let aqua = Color(red: 0.38, green: 0.93, blue: 0.87)
private let soft = Color(red: 0.65, green: 0.72, blue: 0.81)
private let ink = Color(red: 0.035, green: 0.060, blue: 0.115)
private let card = Color(red: 0.076, green: 0.108, blue: 0.17)
private let edge = Color.white.opacity(0.09)

private struct Wave: View {
    var body: some View {
        GeometryReader { box in
            let w = box.size.width
            HStack(spacing: w * 0.077) {
                ForEach(Array([0.28, 0.65, 0.97, 0.53, 0.78, 0.37].enumerated()), id: \.offset) { item in
                    Capsule().frame(width: w * 0.102, height: box.size.height * item.element)
                }
            }.frame(width: w, height: box.size.height)
        }
        .foregroundStyle(LinearGradient(colors: [aqua, .cyan], startPoint: .topLeading, endPoint: .bottomTrailing))
        .accessibilityHidden(true)
    }
}

private struct ActionStyle: ButtonStyle {
    var primary = false
    @Environment(\.isEnabled) var enabled
    func makeBody(configuration: Configuration) -> some View {
        configuration.label.font(.system(size: 13, weight: .semibold))
            .foregroundStyle(primary ? ink : Color.white)
            .padding(.horizontal, 13).frame(height: 34)
            .background(primary ? aqua : Color.white.opacity(0.085), in: RoundedRectangle(cornerRadius: 10))
            .opacity(!enabled ? 0.45 : configuration.isPressed ? 0.67 : 1)
            .contentShape(Rectangle())
    }
}

struct NotesView: View {
    @ObservedObject var receiver: Receiver
    let fixture: Bool
    @State private var full = false
    @State private var clearID: UUID?
    @State private var notice: String = ""
    @State private var noticeVersion = 0

    private var statusColor: Color {
        switch receiver.state {
        case .connected, .receiving: aqua
        case .error: .orange
        case .waiting, .offline, .paused: soft
        case .busy: .yellow
        }
    }
    private var header: some View {
        HStack(spacing: 10) {
            Wave().frame(width: 32, height: 26)
            Text("OpenAI Live").font(.system(size: 19, weight: .bold))
            Text(fixture ? "예시" : "대화 수신기").foregroundStyle(soft).font(.system(size: 14, weight: .medium))
            Spacer()
            HStack(spacing: 7) {
                Circle().fill(statusColor).frame(width: 7, height: 7)
                Text(receiver.state.title).font(.system(size: 12, weight: .semibold))
                    .foregroundStyle(statusColor)
            }
            .padding(.horizontal, 12).frame(height: 30)
            .background(statusColor.opacity(0.09), in: Capsule())
            let resume = receiver.paused || receiver.state == .error
            Button(action: receiver.toggle) {
                Label(resume ? "수신 시작" : "일시 정지", systemImage: resume ? "play.fill" : "pause.fill")
            }
            .buttonStyle(ActionStyle())
            .help(resume ? "보드 연결을 다시 시도합니다" : "USB 포트를 다른 프로그램에서 사용할 수 있게 합니다")
        }
    }

    private var waitingMessages: (String, String) {
        switch receiver.state {
        case .connected: ("대화를 받을 준비가 됐어요", "보드에서 대화를 종료한 뒤 ‘대화 내용 출력’을 누르세요.\n이 창에 요약과 전체 대화가 표시됩니다.")
        case .offline, .waiting: ("보드를 연결해 주세요", "보드의 USB2 단자와 Mac을 데이터 케이블로 연결하세요.\n연결되면 자동으로 대화 수신을 준비합니다.")
        case .busy: ("USB 포트를 사용 중입니다", "보드를 사용 중인 다른 프로그램을 닫아 주세요.\n포트가 비면 자동으로 다시 연결됩니다.")
        case .paused: ("수신을 잠시 멈췄어요", "USB 포트를 다른 프로그램에서 사용할 수 있습니다.\n다시 받으려면 ‘수신 시작’을 누르세요.")
        case .receiving: ("대화를 정리하고 있어요", "완료될 때까지 USB 케이블을 연결해 두세요.")
        case .error: ("대화를 받지 못했습니다", "앱이 프로젝트 폴더에 있는지 확인하고 ‘수신 시작’을 누르세요.\n보드에서 대화 내용을 다시 출력할 수 있습니다.")
        }
    }

    private var waiting: some View {
        VStack(spacing: 16) {
            Spacer()
            ZStack {
                Circle().stroke(aqua.opacity(0.09), lineWidth: 1).frame(width: 146,height: 146)
                Circle().stroke(aqua.opacity(0.19), lineWidth: 1).frame(width: 121,height: 121)
                Circle().fill(LinearGradient(colors: [aqua.opacity(0.16),.blue.opacity(0.08)],
                                              startPoint: .topLeading, endPoint: .bottomTrailing))
                    .frame(width: 98,height: 98)
                if receiver.state == .receiving {
                    ProgressView().controlSize(.large)
                } else {
                    Wave().frame(width: 53,height: 43)
                }
            }
            .background(RadialGradient(colors: [aqua.opacity(0.08), .clear],
                                       center: .center, startRadius: 30, endRadius: 155)
                .frame(width: 320,height: 320))
            Text(waitingMessages.0).font(.system(size: 25, weight: .bold))
            Text(waitingMessages.1).font(.system(size: 15)).foregroundStyle(soft)
                .lineSpacing(6).multilineTextAlignment(.center).fixedSize(horizontal: false, vertical: true)
            if receiver.state == .receiving, let progress = receiver.progress {
                ProgressView(value: progress).frame(width: 232).tint(aqua)
            }
            Spacer()
            Text(fixture ? "USB를 사용하지 않는 예시 화면" : "JC-ESP32P4-M3   ·   USB2")
                .font(.system(size: 11, weight: .medium, design: .monospaced))
                .foregroundStyle(soft).padding(.bottom, 24)
        }
        .frame(maxWidth: .infinity,maxHeight: .infinity)
        .background(card.opacity(0.55))
        .clipShape(RoundedRectangle(cornerRadius: 20))
        .overlay(RoundedRectangle(cornerRadius: 20).stroke(edge))
    }

    private func showNotice(_ text: String) {
        noticeVersion += 1
        let version = noticeVersion
        notice = text
        DispatchQueue.main.asyncAfter(deadline: .now()+2.4) {
            if version == noticeVersion { notice = "" }
        }
    }

    private func save(_ note: Note) {
        guard let window = NSApp.keyWindow else { return }
        let panel = NSSavePanel()
        let format = DateFormatter()
        format.locale = Locale(identifier: "en_US_POSIX")
        format.dateFormat = "yyyy-MM-dd_HHmmss"
        let title = full ? "전체 대화" : "대화 요약"
        let content = full ? note.transcript : note.summary
        panel.allowedContentTypes = [.plainText]
        panel.nameFieldStringValue = "\(title)_\(format.string(from: note.received)).txt"
        panel.title = "\(title) 저장"
        panel.beginSheetModal(for: window) { response in
            guard response == .OK, let url = panel.url else { return }
            do {
                try content.write(to: url, atomically: true, encoding: .utf8)
                showNotice("저장했습니다")
            } catch { showNotice("저장하지 못했습니다") }
        }
    }

    private func result(_ note: Note) -> some View {
        VStack(alignment: .leading, spacing: 14) {
            HStack(spacing: 14) {
                Text(note.received.formatted(.dateTime.year().month().day().hour().minute()
                    .locale(Locale(identifier: "ko_KR"))))
                Label(String(format: "%d:%02d", note.duration / 60, note.duration % 60), systemImage: "clock")
                Label("발화 \(note.turns)개", systemImage: "bubble.left.and.bubble.right")
                Spacer()
                Button { clearID = note.id } label: {
                    Label("지우기", systemImage: "trash").foregroundStyle(soft)
                }
                .buttonStyle(.plain)
            }
            .foregroundStyle(soft).font(.system(size: 13, weight: .medium))
            if note.partial {
                Label("보드에 남아 있는 대화 일부만 받았습니다.", systemImage: "exclamationmark.triangle")
                    .foregroundStyle(.orange).font(.system(size: 13,weight: .medium))
            }
            HStack(spacing: 10) {
                HStack(spacing: 3) {
                    ForEach([false,true],id:\.self) { isFull in
                        Button { full = isFull; notice = "" } label: {
                            Text(isFull ? "전체 대화" : "요약")
                                .frame(width: 91,height: 32)
                                .font(.system(size: 14,weight: .semibold))
                                .foregroundStyle(full == isFull ? Color.white : soft)
                                .background(full == isFull ? .white.opacity(0.15) : Color.clear,
                                            in: RoundedRectangle(cornerRadius: 9))
                        }.buttonStyle(.plain)
                    }
                }.padding(3).background(card,in: RoundedRectangle(cornerRadius: 11))
                Spacer()
                Button {
                    let pasteboard = NSPasteboard.general
                    pasteboard.clearContents()
                    let ok = pasteboard.setString(full ? note.transcript : note.summary, forType: .string)
                    showNotice(ok ? "복사했습니다" : "복사하지 못했습니다")
                } label: { Label("복사", systemImage: "doc.on.doc") }
                    .buttonStyle(ActionStyle()).help(full ? "전체 대화 복사" : "요약 복사")
                Button { save(note) } label: { Label("저장",systemImage:"square.and.arrow.down") }
                    .buttonStyle(ActionStyle(primary:true)).help(full ? "전체 대화 저장" : "요약 저장")
                    .keyboardShortcut("s")
            }
            NoteText(note: note, full: full)
                .id("\(note.id)-\(full)")
                .background(card)
                .clipShape(RoundedRectangle(cornerRadius: 16))
                .overlay(RoundedRectangle(cornerRadius: 16).stroke(edge))
                .frame(maxWidth: .infinity,maxHeight: .infinity)
        }
        .alert("Mac에서 이 대화를 지울까요?", isPresented: Binding(get: { clearID != nil },
                                                             set: { if !$0 { clearID = nil } })) {
            Button("취소", role: .cancel) {}
            Button("지우기", role: .destructive) {
                // Dismissal can reset the alert binding before this callback.
                // Only clear the note the user confirmed.
                if note.id == receiver.note?.id { receiver.clear() }
                clearID = nil
            }
        } message: {
            Text("직접 저장한 파일은 그대로 남습니다.")
        }
    }

    var body: some View {
        VStack(spacing: 18) {
            header
            if let note = receiver.note {
                result(note)
            } else {
                waiting
            }
            HStack {
                Label(receiver.note == nil ? "창을 닫아도 수신을 계속합니다" : "새 대화를 받으면 현재 내용이 바뀝니다",
                      systemImage: receiver.note == nil ? "macwindow" : "arrow.triangle.2.circlepath")
                Spacer()
                if !notice.isEmpty {
                    Text(notice).foregroundStyle(aqua)
                } else {
                    Label("자동 저장 안 함",systemImage:"lock")
                }
            }
            .font(.system(size:12,weight:.medium)).foregroundStyle(soft)
        }
        .padding(.horizontal, 26).padding(.top, 36).padding(.bottom, 19)
        .frame(minWidth: 590, minHeight: 475)
        .foregroundStyle(.white)
        .background(ink.ignoresSafeArea())
        .preferredColorScheme(.dark)
        .onChange(of: receiver.note?.id) { _,_ in full = false; notice = ""; clearID = nil }
    }
}

private struct NoteText: NSViewRepresentable {
    let note: Note
    let full: Bool

    func makeNSView(context: Context) -> NSScrollView {
        let scroll = NSTextView.scrollableTextView()
        scroll.drawsBackground = false
        let text = scroll.documentView as! NSTextView
        text.isEditable = false
        text.isSelectable = true
        text.drawsBackground = false
        text.textContainerInset = NSSize(width: 21,height: 20)
        text.allowsUndo = false
        text.isAutomaticLinkDetectionEnabled = false
        if #available(macOS 15.0, *) { text.writingToolsBehavior = .none }
        let paragraph = NSMutableParagraphStyle()
        paragraph.lineSpacing = 5
        paragraph.paragraphSpacing = 4
        let source = full ? note.transcript : note.summary
        let attributed = NSMutableAttributedString(string: source,attributes: [
            .font: NSFont.systemFont(ofSize: 16), .foregroundColor: NSColor(white:0.94,alpha:1),
            .paragraphStyle: paragraph])
        let pattern = full ? "^(나|AI)$" : "^(주요 대화|결정한 내용|할 일)$"
        let heading = try! NSRegularExpression(pattern: pattern,options: [.anchorsMatchLines])
        heading.enumerateMatches(in: source,range:NSRange(location:0,length:attributed.length)) { match,_,_ in
            guard let match else { return }
            let mine = full && (source as NSString).substring(with: match.range) == "나"
            attributed.addAttributes([.font:NSFont.systemFont(ofSize:full ? 14:18,weight:.bold),
                                      .foregroundColor: mine ? NSColor.systemBlue : NSColor(aqua)],range:match.range)
        }
        text.textStorage?.setAttributedString(attributed)
        return scroll
    }
    func updateNSView(_ scroll: NSScrollView, context: Context) {}
}
