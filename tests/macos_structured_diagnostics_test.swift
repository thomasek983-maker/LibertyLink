// SPDX-License-Identifier: GPL-3.0-only
import Foundation
import Darwin

private let privateRepo = Data(#"{"id":1510728080,"full_name":"thomasek983-maker/LibertyLink","private":true,"visibility":"private"}"#.utf8)
private let fakeSecret = "ghp_FAKE_SYNTHETIC_ABC123"
private let fakeIP = "192.168.77.42"
private let fakePath = "/Users/FakePlayer/Library/Application Support/SaveGame/SGTA400"

private actor MockTransport: MacPrivateGitHubTransport {
    var repo: Data?
    var deliver = false
    var gets = 0
    var posts = 0
    var payloads = [Data]()
    init(repo: Data? = privateRepo, deliver: Bool = false) { self.repo = repo; self.deliver = deliver }
    func setDeliver(_ value: Bool) { deliver = value }
    func values() -> (Int, Int, [Data]) { (gets, posts, payloads) }
    func getRepository() async -> Data? { gets += 1; return repo }
    func postIssue(_ json: Data) async -> Bool { posts += 1; payloads.append(json); return deliver }
}

private actor BlockingTransport: MacPrivateGitHubTransport {
    var gets = 0
    var posts = 0
    func counts() -> (Int, Int) { (gets, posts) }
    func getRepository() async -> Data? {
        gets += 1
        do { try await Task.sleep(nanoseconds: 60_000_000_000); return privateRepo }
        catch { return nil }
    }
    func postIssue(_ json: Data) async -> Bool { posts += 1; return true }
}

private func check(_ condition: Bool, _ why: String) {
    if !condition { fatalError(why) }
}

private func safeIssue(_ data: Data) throws {
    let payload = String(data: data, encoding: .utf8) ?? ""
    for secret in [fakeSecret, fakeIP, fakePath, "FakePlayer", "SGTA400", "ABCDEF12", "f_00ABCDEF", "FATAL:", "guest memory fault", "terminationStatus", "exit status", "11"] {
        check(!payload.contains(secret), "Unapproved information escaped schema: \(secret)")
    }
    let decoded = try JSONSerialization.jsonObject(with: data) as? [String: String]
    check(decoded.map { Set($0.keys) == Set(["title","body"]) } == true, "Issue must contain only type-generated title and body")
    check(decoded?["body"]?.contains("Build: 0.4.0-rc.6") == true && decoded?["body"]?.contains("Module-relative offset: n/a") == true,
        "Expected launcher build and missing offset")
}

@main struct Fixture {
    @MainActor static func main() async throws {
        let root = FileManager.default.temporaryDirectory.appendingPathComponent("ll-mac-structured-fixture-" + UUID().uuidString)
        try FileManager.default.createDirectory(at: root, withIntermediateDirectories: false)
        defer { try? FileManager.default.removeItem(at: root) }
        var now = Date(timeIntervalSince1970: 1798156800)
        let fake = MockTransport()
        let folder = root.appendingPathComponent("queue")
        var queue = MacStructuredReportQueue(directory: folder, sink: MacPrivateGitHubSink(transport: fake), clock: { now })
        queue.reportFailure(.preflight)
        await queue.tick()
        var values = await fake.values()
        check(!queue.enabled && queue.count == 0 && values.0 == 0 && values.1 == 0, "Default OFF must not collect or transmit")
        check(queue.setEnabled(true), "Opt-in")
        queue.reportFailure(.preflight); queue.reportFailure(.preflight)
        check(queue.count == 1, "Pending dedup")
        await queue.tick(); await queue.tick()
        values = await fake.values()
        check(values.0 == 1 && values.1 == 1 && queue.count == 1, "Offline event and backoff")
        now = now.addingTimeInterval(60)
        await fake.setDeliver(true)
        await queue.tick()
        check(queue.count == 0, "Due retry not delivered")
        queue = MacStructuredReportQueue(directory: folder, sink: MacPrivateGitHubSink(transport: fake), clock: { now })
        check(queue.enabled, "Opt-in not persisted")
        queue.reportFailure(.preflight); await queue.tick()
        values = await fake.values()
        check(values.1 == 2, "Delivered dedup after restart")

        // Actual, benign Process failure: only the typed class, never the numerical status.
        let child = Process()
        child.executableURL = URL(fileURLWithPath: "/usr/bin/false")
        child.standardOutput = FileHandle.nullDevice; child.standardError = FileHandle.nullDevice
        try child.run(); child.waitUntilExit()
        let failed = MacReportEvent.nativeTermination(reason: child.terminationReason, status: child.terminationStatus)
        check(failed?.code == .unexpectedExit, "Benign nonzero process did not produce typed observation")
        if let failed { queue.enqueue(failed) }
        check(MacReportEvent.nativeTermination(reason: .exit, status: 0) == nil &&
            MacReportEvent.nativeTermination(reason: .uncaughtSignal, status: SIGTERM) == nil &&
            MacReportEvent.nativeTermination(reason: .uncaughtSignal, status: SIGKILL) == nil, "Normal/user stops must not report")
        let crashed = MacReportEvent.nativeTermination(reason: .uncaughtSignal, status: SIGSEGV)
        check(crashed?.code == .signalSegmentation, "Known signal not mapped")
        if let crashed { queue.enqueue(crashed) }

        let fault = MacNativeFaultObserver()
        fault.consume(Data("\(fakeSecret) \(fakeIP) \(fakePath)\nFATAL: SIGBUS: guest memory fault at guest ABCDEF12 \(fakeSecret)\n".utf8))
        check(!fault.observedGuestMemorySigbus, "Malformed line classified as guest fault")
        fault.consume(Data("FATAL: SIGBUS: guest memory ".utf8))
        fault.consume(Data("fault at guest ABCDEF12\r\n".utf8))
        check(fault.observedGuestMemorySigbus, "Exact fragmented fatal marker was not detected")
        check(MacReportEvent.nativeTermination(reason: .exit, status: 0, guestMemorySigbus: true) == nil,
            "An observed marker on a normal exit is not a crash")
        let typedGuest = MacReportEvent.nativeTermination(reason: .exit, status: 4, guestMemorySigbus: true)
        check(typedGuest?.code == .guestMemorySigbus && typedGuest?.offset == 0, "Typed guest SIGBUS event missing or claimed an offset")
        if let typedGuest { queue.enqueue(typedGuest) }
        fault.disable(); fault.consume(Data("FATAL: SIGBUS: guest memory fault at guest ABCDEF12\n".utf8))
        check(!fault.observedGuestMemorySigbus, "Opt-out must stop observer")
        check(queue.count == 3, "Distinct typed failure queue")
        await queue.tick(); await queue.tick(); await queue.tick()
        check(queue.count == 0, "Typed reports didn't drain")
        values = await fake.values()
        check(values.1 == 5, "Unexpected number of mock POSTs")
        for payload in values.2 { try safeIssue(payload) }

        let queueFile = folder.appendingPathComponent("structured-diagnostic-queue.json")
        let saved = try String(contentsOf: queueFile, encoding: .utf8)
        for secret in [fakeSecret, fakeIP, fakePath, "ABCDEF12", "f_00ABCDEF", "FATAL:"] {
            check(!saved.contains(secret), "Raw input persisted")
        }
        check(queue.setEnabled(false) && !FileManager.default.fileExists(atPath: queueFile.path), "Opt-out failed to clear queue")
        queue.reportFailure(.gameLaunch); await queue.tick()
        values = await fake.values(); check(values.1 == 5, "Opt-out permitted transmission")

        let text = String(data: privateRepo, encoding: .utf8)!
        for wrong in [nil, Data("{}".utf8), Data("[]".utf8),
                      Data(text.replacingOccurrences(of: "\"private\":true", with: "\"private\":false").utf8),
                      Data(text.replacingOccurrences(of: "1510728080", with: "111").utf8),
                      Data(text.replacingOccurrences(of: "LibertyLink", with: "Other").utf8),
                      Data(text.replacingOccurrences(of: "\"visibility\":\"private\"", with: "\"visibility\":\"internal\"").utf8)] {
            let denied = MockTransport(repo: wrong, deliver: true)
            let result = await MacPrivateGitHubSink(transport: denied).send(.failure(.preflight))
            let counts = await denied.values()
            check(result == .blocked && counts.0 == 1 && counts.1 == 0, "Unverified destination reached POST")
        }

        // macOS's finite vocabulary has fewer than 24 valid unique event types.
        // Confirm persistence rejects arbitrary schema/unknown raw field before sending.
        let badFolder = root.appendingPathComponent("tampered")
        let denied = MockTransport(deliver: true)
        var tampered = MacStructuredReportQueue(directory: badFolder, sink: MacPrivateGitHubSink(transport: denied), clock: { now })
        check(tampered.setEnabled(true), "Tampered fixture opt-in")
        tampered.reportFailure(.preflight)
        let path = badFolder.appendingPathComponent("structured-diagnostic-queue.json")
        let original = try String(contentsOf: path, encoding: .utf8)
        try String(original.dropLast()) .appending(",\"raw\":\"\(fakeSecret)\"}").write(to: path, atomically: true, encoding: .utf8)
        tampered = MacStructuredReportQueue(directory: badFolder, sink: MacPrivateGitHubSink(transport: denied), clock: { now })
        await tampered.tick()
        let deniedValues = await denied.values()
        check(tampered.count == 0 && deniedValues.1 == 0, "Tampered queue reached sink")

        let blocker = BlockingTransport()
        let cancelling = MacStructuredReportQueue(directory: root.appendingPathComponent("cancel"), sink: MacPrivateGitHubSink(transport: blocker), clock: { now })
        check(cancelling.setEnabled(true), "Cancel fixture opt-in")
        cancelling.reportFailure(.saveSnapshot)
        let task = Task { await cancelling.tick() }
        for _ in 0..<100 {
            if (await blocker.counts()).0 > 0 { break }
            try await Task.sleep(nanoseconds: 20_000_000)
        }
        check((await blocker.counts()).0 == 1, "Cancellation test never reached GET")
        check(cancelling.setEnabled(false), "Cancellation opt-out")
        await task.value
        check((await blocker.counts()).1 == 0 && cancelling.count == 0 && !cancelling.enabled, "In-flight opt-out failed")
        print("macOS structured diagnostic queue: default off, typed process termination, guest SIGBUS observation, no raw data, private destination, retry, dedup and opt-out passed; mock sink, no live upload.")
    }
}

