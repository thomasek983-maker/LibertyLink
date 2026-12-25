// SPDX-License-Identifier: GPL-3.0-only
import Foundation
import Darwin

// Same schema-1 finite vocabulary as the Windows reporter. macOS observes the
// actual native process termination reason/status; never infer a stack offset.
enum MacReportBuild: String, Codable { case development1 = "1.0-dev.1" }
enum MacReportPlatform: String, Codable { case macOS }
enum MacReportPhase: String, Codable {
    case moduleMaintenance = "ModuleMaintenance", preflight = "Preflight", saveSnapshot = "SaveSnapshot",
         gameLaunch = "GameLaunch", networkDiscovery = "NetworkDiscovery", relayVerification = "RelayVerification",
         nativeRuntime = "NativeRuntime"
}
enum MacReportCode: String, Codable {
    case operationFailed = "OperationFailed", unexpectedExit = "NativeUnexpectedExitObserved",
         signalAbort = "NativeSignalAbort", signalIllegal = "NativeSignalIllegalInstruction",
         signalBus = "NativeSignalBusError", signalSegmentation = "NativeSignalSegmentationFault",
         signalArithmetic = "NativeSignalFloatingPointException", unexpectedSignal = "NativeUnexpectedSignalObserved",
         guestMemorySigbus = "NativeGuestMemorySigbusObserved"
}
enum MacReportModule: String, Codable { case none = "None" }

struct MacReportEvent: Codable, Equatable, Sendable {
    let build: MacReportBuild
    let platform: MacReportPlatform
    let phase: MacReportPhase
    let code: MacReportCode
    let module: MacReportModule
    let offset: UInt32

    init(phase: MacReportPhase, code: MacReportCode) {
        build = .development1; platform = .macOS; self.phase = phase; self.code = code; module = .none; offset = 0
    }

    var valid: Bool {
        module == .none && offset == 0 &&
        (code == .operationFailed ? phase != .nativeRuntime : phase == .nativeRuntime)
    }

    static func failure(_ phase: MacReportPhase) -> Self { .init(phase: phase, code: .operationFailed) }

    // Exit 0 and normal user/process stops aren't crash telemetry. Unknown nonzero
    // statuses are collapsed to one enum; no exit code or signal number is uploaded.
    static func nativeTermination(reason: Process.TerminationReason, status: Int32, guestMemorySigbus: Bool = false) -> Self? {
        switch reason {
        case .exit:
            return status == 0 ? nil : .init(phase: .nativeRuntime, code: guestMemorySigbus ? .guestMemorySigbus : .unexpectedExit)
        case .uncaughtSignal:
            let code: MacReportCode
            switch status {
            case SIGTERM, SIGINT, SIGHUP, SIGKILL: return nil
            case SIGABRT: code = .signalAbort
            case SIGILL: code = .signalIllegal
            case SIGBUS: code = .signalBus
            case SIGSEGV: code = .signalSegmentation
            case SIGFPE: code = .signalArithmetic
            default: code = .unexpectedSignal
            }
            return .init(phase: .nativeRuntime, code: guestMemorySigbus ? .guestMemorySigbus : code)
        @unknown default:
            return nil
        }
    }

    var issueBody: String {
        "Automatic structured diagnostic (schema 1). Native process termination is an observation, not a root-cause diagnosis.\n\n" +
        "Build: \(build.rawValue)\nPlatform: \(platform.rawValue)\nPhase: \(phase.rawValue)\nCode: \(code.rawValue)\nModule: None\nModule-relative offset: n/a"
    }
}

// Optional typed native fatal observation from the launcher pipe, not a file reader.
// Keep only a finite grammar state and boolean, no raw bytes. Unknown/malformed
// lines are discarded; no guest address, symbol, host address or raw line is queued.
final class MacNativeFaultObserver: @unchecked Sendable {
    private let lock = NSLock()
    private var matchedPrefix = 0, digits = 0
    private var possible = true, hadCR = false, enabled = true
    private var seen = false
    private static let prefix = Array("FATAL: SIGBUS: guest memory fault at guest ".utf8)

    func disable() {
        lock.lock(); defer { lock.unlock() }; enabled = false; seen = false
    }

    func consume(_ data: Data) {
        lock.lock(); defer { lock.unlock() }
        guard enabled, !seen else { return }
        let prefix = Self.prefix
        for byte in data {
            if byte == 10 {
                if possible && matchedPrefix == prefix.count && digits == 8 {
                    seen = true; return
                }
                possible = true; matchedPrefix = 0; digits = 0; hadCR = false
            } else if possible {
                // Incremental exact grammar, without retaining any bytes from the log.
                if matchedPrefix < prefix.count {
                    if byte == prefix[matchedPrefix] { matchedPrefix += 1 } else { possible = false }
                } else if digits < 8 {
                    if (48...57).contains(byte) || (65...70).contains(byte) || (97...102).contains(byte) { digits += 1 }
                    else { possible = false }
                } else if byte == 13 && !hadCR { hadCR = true }
                else { possible = false }
            }
        }
    }

    var observedGuestMemorySigbus: Bool {
        lock.lock(); defer { lock.unlock() }; return enabled && seen
    }
}

enum MacSinkResult: Sendable { case delivered, retry, blocked }
protocol MacReportSink: Sendable { func send(_ event: MacReportEvent) async -> MacSinkResult }
protocol MacPrivateGitHubTransport: Sendable {
    func getRepository() async -> Data?
    func postIssue(_ json: Data) async -> Bool
}

struct MacPrivateGitHubSink: MacReportSink {
    static let repository = "thomasek983-maker/LibertyLink"
    static let repositoryID: Int64 = 1510728080
    let transport: any MacPrivateGitHubTransport

    private struct Repository: Decodable {
        let id: Int64
        let full_name: String
        let isPrivate: Bool
        let visibility: String
        enum CodingKeys: String, CodingKey { case id, full_name, isPrivate = "private", visibility }
    }
    private struct Issue: Encodable { let title: String; let body: String }

    static func isAllowedDestination(_ data: Data?) -> Bool {
        guard let data, data.count <= 8192, let repo = try? JSONDecoder().decode(Repository.self, from: data) else { return false }
        return repo.id == repositoryID && repo.full_name.caseInsensitiveCompare(repository) == .orderedSame &&
            repo.isPrivate && repo.visibility == "private"
    }

    func send(_ event: MacReportEvent) async -> MacSinkResult {
        guard event.valid, !Task.isCancelled else { return .blocked }
        let repo = await transport.getRepository()
        guard Self.isAllowedDestination(repo), !Task.isCancelled else { return .blocked }
        let issue = Issue(title: "Automatic diagnostic: \(event.platform.rawValue) \(event.phase.rawValue) \(event.code.rawValue) None+0", body: event.issueBody)
        guard let body = try? JSONEncoder().encode(issue), body.count <= 2048 else { return .blocked }
        return await transport.postIssue(body) ? .delivered : .retry
    }
}

// Existing installed GitHub CLI credentials stay inside gh. Only fixed absolute
// locations/endpoints are used, not PATH lookup, a shell, or an exposed auth token.
struct MacInstalledGhTransport: MacPrivateGitHubTransport {
    static var available: Bool { executable() != nil }
    private static func executable() -> URL? {
        for path in ["/opt/homebrew/bin/gh", "/usr/local/bin/gh"] {
            guard FileManager.default.isExecutableFile(atPath: path) else { continue }
            let url = URL(fileURLWithPath: path).resolvingSymlinksInPath()
            let cellar = path.hasPrefix("/opt/homebrew/") ? "/opt/homebrew/Cellar/gh/" : "/usr/local/Cellar/gh/"
            if url.path == path || (url.path.hasPrefix(cellar) && url.path.hasSuffix("/bin/gh")) { return url }
        }
        return nil
    }

    private static func call(post: Bool, input: Data? = nil) async -> Data? {
        guard !Task.isCancelled, let executable = executable() else { return nil }
        let operation = MacGhInvocation()
        let args = ["api", "--hostname", "github.com", "--method", post ? "POST" : "GET",
                    "repos/" + MacPrivateGitHubSink.repository + (post ? "/issues" : ""),
                    "--jq", post ? ".id" : "{id, full_name, private, visibility}"] + (post ? ["--input", "-"] : [])
        return await withTaskCancellationHandler(operation: {
            await Task.detached(priority: .utility) { operation.run(executable: executable, arguments: args, input: input) }.value
        }, onCancel: { operation.cancel() })
    }

    func getRepository() async -> Data? { await Self.call(post: false) }
    func postIssue(_ json: Data) async -> Bool {
        guard !Task.isCancelled, let data = await Self.call(post: true, input: json),
              let text = String(data: data, encoding: .utf8),
              let id = Int64(text.trimmingCharacters(in: .whitespacesAndNewlines)), id > 0 else { return false }
        return true
    }
}

private final class MacGhInvocation: @unchecked Sendable {
    private let lock = NSLock()
    private var child: Process?
    private var cancelled = false

    func cancel() {
        lock.lock(); defer { lock.unlock() }
        cancelled = true
        // The process is ours and is only killed when still running; do not touch any game or server process.
        if let child, child.isRunning { _ = Darwin.kill(child.processIdentifier, SIGKILL) }
    }

    func run(executable: URL, arguments: [String], input: Data?) -> Data? {
        let p = Process(), stdout = Pipe(), stdin = Pipe()
        // A missing login or early CLI exit must never SIGPIPE the launcher.
        guard fcntl(stdin.fileHandleForWriting.fileDescriptor, F_SETNOSIGPIPE, 1) != -1 else { return nil }
        p.executableURL = executable; p.arguments = arguments
        p.standardOutput = stdout; p.standardInput = stdin; p.standardError = FileHandle.nullDevice
        var env = ProcessInfo.processInfo.environment
        for key in ["GH_TOKEN", "GITHUB_TOKEN", "GH_ENTERPRISE_TOKEN", "GITHUB_ENTERPRISE_TOKEN",
                    "GH_HOST", "GH_REPO", "GH_CONFIG_DIR", "GH_DEBUG", "GH_FORCE_TTY", "GH_BROWSER", "BROWSER", "PAGER", "GH_PAGER"] {
            env.removeValue(forKey: key)
        }
        env["GH_PROMPT_DISABLED"] = "1"; env["GH_NO_UPDATE_NOTIFIER"] = "1"; env["GH_NO_EXTENSION_UPDATE_NOTIFIER"] = "1"
        p.environment = env

        lock.lock()
        if cancelled { lock.unlock(); return nil }
        child = p
        do { try p.run() } catch { child = nil; lock.unlock(); return nil }
        lock.unlock()
        let deadline = DispatchWorkItem { [weak self] in self?.cancel() }
        DispatchQueue.global(qos: .utility).asyncAfter(deadline: .now() + 15, execute: deadline)
        defer { deadline.cancel(); lock.lock(); child = nil; lock.unlock() }
        do {
            if let input { try stdin.fileHandleForWriting.write(contentsOf: input) }
            try stdin.fileHandleForWriting.close()
            var result = Data()
            while let chunk = try stdout.fileHandleForReading.read(upToCount: 1024), !chunk.isEmpty {
                guard result.count + chunk.count <= 8192 else { cancel(); p.waitUntilExit(); return nil }
                result.append(chunk)
            }
            p.waitUntilExit()
            lock.lock(); let ok = !cancelled && p.terminationReason == .exit && p.terminationStatus == 0; lock.unlock()
            return ok ? result : nil
        } catch { cancel(); p.waitUntilExit(); return nil }
    }
}

private struct MacPendingReport: Codable, Equatable {
    let event: MacReportEvent
    var attempts: Int
    var due: TimeInterval
}
private struct MacReportQueueState: Codable {
    let pending: [MacPendingReport]
    let delivered: [MacReportEvent]
}

// Main-actor state and small, bounded local writes; process I/O is detached.
// The queue is platform-neutral data only. No raw native log is even opened.
@MainActor final class MacStructuredReportQueue {
    static let maximumPending = 24, maximumDelivered = 64
    private static let maximumBytes = 32768
    private let directory: URL
    private let file: URL
    private let consent: URL
    private let sink: any MacReportSink
    private let clock: () -> Date
    private var pending = [MacPendingReport]()
    private var delivered = [MacReportEvent]()
    private var inFlight: Task<MacSinkResult, Never>?
    private var generation: UInt64 = 0
    private(set) var enabled = false
    var count: Int { pending.count }

    init(directory: URL, sink: any MacReportSink, clock: @escaping () -> Date = Date.init) {
        self.directory = directory
        file = directory.appendingPathComponent("structured-diagnostic-queue.json")
        consent = directory.appendingPathComponent("structured-diagnostics.enabled")
        self.sink = sink; self.clock = clock
        enabled = hasConsent()
        if enabled { load() } else { removeRegular(file) }
    }

    private func regular(_ url: URL) -> Bool {
        guard let attrs = try? url.resourceValues(forKeys: [.isRegularFileKey, .isSymbolicLinkKey]) else { return false }
        return attrs.isRegularFile == true && attrs.isSymbolicLink != true
    }

    private func safeDirectory() -> Bool {
        guard let attrs = try? directory.resourceValues(forKeys: [.isDirectoryKey, .isSymbolicLinkKey]) else { return false }
        return attrs.isDirectory == true && attrs.isSymbolicLink != true
    }

    private func readBounded(_ url: URL, max: Int) -> Data? {
        guard regular(url), let handle = try? FileHandle(forReadingFrom: url) else { return nil }
        defer { try? handle.close() }
        guard let data = try? handle.read(upToCount: max + 1), data.count <= max else { return nil }
        return data
    }

    private func hasConsent() -> Bool {
        guard safeDirectory(), let data = readBounded(consent, max: 1) else { return false }
        return data == Data([1])
    }

    private func removeRegular(_ url: URL) { if regular(url) { try? FileManager.default.removeItem(at: url) } }

    private func writePrivate(_ data: Data, to target: URL) -> Bool {
        do {
            try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
            guard safeDirectory(), (try? target.resourceValues(forKeys: [.isSymbolicLinkKey]).isSymbolicLink) != true else { return false }
            try data.write(to: target, options: .atomic)
            try FileManager.default.setAttributes([.posixPermissions: 0o600], ofItemAtPath: target.path)
            return true
        } catch { return false }
    }

    private func clearConsent() -> Bool {
        do {
            let resource = try consent.resourceValues(forKeys: [.isRegularFileKey, .isSymbolicLinkKey])
            guard resource.isRegularFile == true, resource.isSymbolicLink != true else { return false }
            try FileManager.default.removeItem(at: consent); return true
        } catch let error as NSError {
            if error.domain == NSCocoaErrorDomain && (error.code == NSFileNoSuchFileError || error.code == NSFileReadNoSuchFileError) { return true }
            return regular(consent) && writePrivate(Data([0]), to: consent)
        }
    }

    private func load() {
        guard regular(file), let attrs = try? file.resourceValues(forKeys: [.fileSizeKey]),
              let size = attrs.fileSize, size <= Self.maximumBytes,
              let data = readBounded(file, max: Self.maximumBytes),
              let object = try? JSONSerialization.jsonObject(with: data) as? [String: Any],
              Set(object.keys) == Set(["pending", "delivered"]),
              let rawPending = object["pending"] as? [[String: Any]], let rawDelivered = object["delivered"] as? [[String: Any]],
              rawPending.count <= Self.maximumPending, rawDelivered.count <= Self.maximumDelivered else { return }
        let eventKeys = Set(["build", "platform", "phase", "code", "module", "offset"])
        guard rawDelivered.allSatisfy({Set($0.keys) == eventKeys}),
              rawPending.allSatisfy({ row in Set(row.keys) == Set(["event", "attempts", "due"]) &&
                  (row["event"] as? [String: Any]).map { Set($0.keys) == eventKeys } == true }),
              let state = try? JSONDecoder().decode(MacReportQueueState.self, from: data) else { return }
        for event in state.delivered where event.valid && !delivered.contains(event) { delivered.append(event) }
        let latestDue = clock().addingTimeInterval(1800).timeIntervalSince1970
        for report in state.pending where report.event.valid && (0...12).contains(report.attempts) &&
            report.due.isFinite && report.due >= 0 && !delivered.contains(report.event) &&
            !pending.contains(where: { $0.event == report.event }) {
            var item = report; item.due = min(item.due, latestDue); pending.append(item)
        }
    }

    private func save() -> Bool {
        guard let data = try? JSONEncoder().encode(MacReportQueueState(pending: pending, delivered: delivered)),
              data.count <= Self.maximumBytes else { return false }
        return writePrivate(data, to: file)
    }

    @discardableResult func setEnabled(_ value: Bool) -> Bool {
        if enabled == value { return true }
        if value {
            guard writePrivate(Data([1]), to: consent) else { _ = clearConsent(); return false }
            enabled = true; return true
        }
        enabled = false; generation &+= 1; inFlight?.cancel(); pending.removeAll(); delivered.removeAll()
        let cleared = clearConsent(); removeRegular(file); return cleared
    }

    @discardableResult func enqueue(_ event: MacReportEvent) -> Bool {
        guard enabled, event.valid, pending.count < Self.maximumPending, !delivered.contains(event),
              !pending.contains(where: { $0.event == event }) else { return false }
        pending.append(.init(event: event, attempts: 0, due: clock().timeIntervalSince1970))
        guard save() else { pending.removeLast(); return false }
        return true
    }

    func reportFailure(_ phase: MacReportPhase) { enqueue(.failure(phase)) }

    func tick() async {
        guard enabled, inFlight == nil,
             let next = pending.first(where: { $0.due <= clock().timeIntervalSince1970 }) else { return }
        let startedGeneration = generation
        let task = Task { await sink.send(next.event) }
        inFlight = task
        let result = await task.value
        inFlight = nil
        guard enabled, generation == startedGeneration, !task.isCancelled, let index = pending.firstIndex(of: next) else { return }
        switch result {
        case .delivered:
            pending.remove(at: index); delivered.append(next.event)
            if delivered.count > Self.maximumDelivered { delivered.removeFirst() }
        case .retry, .blocked:
            let attempts = min(12, next.attempts + 1)
            let minutes = result == .blocked ? 30 : min(30, 1 << (min(6, attempts) - 1))
            pending[index].attempts = attempts; pending[index].due = clock().addingTimeInterval(Double(minutes * 60)).timeIntervalSince1970
        }
        if !save() {
            enabled = false; generation &+= 1; _ = clearConsent(); removeRegular(file)
            pending.removeAll(); delivered.removeAll()
        }
    }

    func cancelWork() { generation &+= 1; inFlight?.cancel() }
}

