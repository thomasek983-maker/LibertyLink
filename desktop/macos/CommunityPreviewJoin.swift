// SPDX-License-Identifier: GPL-3.0-only
// Launcher side of docs/COMMUNITY-MAC-JOIN.md. NOT compiled into the app and
// NOT able to start or admit a game: see that document for what is missing.
import Foundation
#if os(macOS)
import Darwin

enum LLPreviewJoinFailure: Error, Equatable { case refused, io, identity, timeout, ended }
/// Why the server refused a ticket. Only these two decide between `j` and `r`.
enum LLPreviewRefusal { case none, conflict, forbidden, other }
/// One signed-in account for the whole game run. `refusal` describes the last
/// `issue` only and is `none` before and after a success; a 409 or 403 must not invalidate the account.
protocol LLPreviewAccount: LLFixtureSession { var accountID: String { get }; var refusal: LLPreviewRefusal { get } }

enum LLPreviewDescriptor {
    static let windowMs: UInt64 = 5 * 60 * 1000
    static func encode(socket: String, launcher: pid_t, created: UInt64, deadlineMs: UInt64) throws -> [UInt8] {
        let name = Array(socket.utf8)
        guard name.count == 38, name.starts(with: Array("llct1-".utf8)),
              name.dropFirst(6).allSatisfy({ (48...57).contains($0) || (97...102).contains($0) }),
              launcher > 0, created > 0, deadlineMs > 0 else { throw LLPreviewJoinFailure.refused }
        func little(_ value: UInt64, _ count: Int) -> [UInt8] { (0..<count).map { UInt8(truncatingIfNeeded: value >> (8 * UInt64($0))) } }
        return Array("LCP1".utf8) + little(UInt64(launcher), 4) + little(created, 8) + little(deadlineMs, 8) + name + [0, 0]
    }
}

/// Connected socket as the channel type the existing CWS2 server code uses.
final class LLPreviewGameChannel: LLFixtureChannel {
    private let lock = NSLock()
    private var fd: Int32
    init(adopting fd: Int32) throws {
        self.fd = fd
        var on: Int32 = 1
        guard fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK) != -1, fcntl(fd, F_SETFD, FD_CLOEXEC) != -1,
              setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, socklen_t(MemoryLayout<Int32>.size)) == 0 else { close(); throw LLPreviewJoinFailure.io }
    }
    deinit { close() }
    func close() { lock.lock(); let old = fd; fd = -1; lock.unlock(); if old >= 0 { Darwin.close(old) } }
    private var handle: Int32 { lock.lock(); defer { lock.unlock() }; return fd }
    /// The kernel, not the descriptor, says who connected.
    func requirePeer(_ expected: pid_t) throws {
        var uid: uid_t = 0, gid: gid_t = 0, pid: pid_t = 0
        var size = socklen_t(MemoryLayout<pid_t>.size)
        guard expected > 0, getpeereid(handle, &uid, &gid) == 0, uid == geteuid(),
              getsockopt(handle, SOL_LOCAL, LOCAL_PEERPID, &pid, &size) == 0, pid == expected else { throw LLPreviewJoinFailure.identity }
    }
    private func ready(_ events: Int32, _ until: LLFixtureDeadline) throws {
        while true {
            let now = llFixtureNow()
            guard now < until else { throw LLPreviewJoinFailure.timeout }
            let current = handle
            guard current >= 0 else { throw LLPreviewJoinFailure.ended }
            var item = pollfd(fd: current, events: Int16(events), revents: 0)
            let got = poll(&item, 1, Int32(min(200, (until - now) / 1_000_000 + 1)))
            if got < 0 && errno != EINTR { throw LLPreviewJoinFailure.io }
            // A closed peer can still have a buffered `Q`: try to read it.
            if got > 0 { return }
        }
    }
    func readExactly(_ count: Int, until: LLFixtureDeadline) throws -> [UInt8] {
        guard (0...4096).contains(count) else { throw LLPreviewJoinFailure.refused }
        var out = [UInt8](repeating: 0, count: count), at = 0
        while at < count {
            try ready(POLLIN, until)
            let start = at, n = out.withUnsafeMutableBytes { recv(handle, $0.baseAddress!.advanced(by: start), count - start, 0) }
            if n < 0 && (errno == EINTR || errno == EAGAIN) { continue }
            guard n > 0 else { throw LLPreviewJoinFailure.ended }
            at += n
        }
        return out
    }
    func write(_ bytes: [UInt8], until: LLFixtureDeadline) throws {
        var at = 0
        while at < bytes.count {
            try ready(POLLOUT, until)
            let start = at, n = bytes.withUnsafeBytes { send(handle, $0.baseAddress!.advanced(by: start), bytes.count - start, 0) }
            if n < 0 && (errno == EINTR || errno == EAGAIN) { continue }
            guard n > 0 else { throw LLPreviewJoinFailure.ended }
            at += n
        }
    }
}

/// Private directory with one descriptor and one one-use socket at a time.
final class LLPreviewHandoff {
    let directory: String
    private var listener: Int32 = -1
    private var socketPath: String?
    init() throws {
        // The one-use game profile must stay empty, so this is not inside it.
        // Darwin's per-user temporary directory keeps the path short enough.
        var base = [CChar](repeating: 0, count: Int(PATH_MAX))
        let length = confstr(_CS_DARWIN_USER_TEMP_DIR, &base, base.count)
        guard length > 1, length <= base.count, let real = realpath(base, nil) else { throw LLPreviewJoinFailure.io }
        defer { free(real) }
        var pattern = Array((String(cString: real) + "/llj.XXXXXX").utf8CString)
        guard mkdtemp(&pattern) != nil else { throw LLPreviewJoinFailure.io }
        directory = String(cString: pattern)
        var info = stat()
        guard lstat(directory, &info) == 0, info.st_uid == geteuid(), info.st_mode & S_IFMT == S_IFDIR, info.st_mode & 0o777 == 0o700,
              directory.utf8.count + 1 + 38 < MemoryLayout.size(ofValue: sockaddr_un().sun_path) else { rmdir(directory); throw LLPreviewJoinFailure.identity }
    }
    deinit { withdraw(); rmdir(directory) }
    /// Ends the current offer. A game that already connected is not affected.
    func withdraw() {
        unlink(directory + "/descriptor")
        if let path = socketPath { unlink(path) }
        socketPath = nil
        if listener >= 0 { Darwin.close(listener) }
        listener = -1
    }
    func offer() throws {
        withdraw()
        let name = "llct1-" + UUID().uuidString.replacingOccurrences(of: "-", with: "").lowercased()
        let path = directory + "/" + name
        listener = socket(AF_UNIX, SOCK_STREAM, 0)
        guard listener >= 0, fcntl(listener, F_SETFD, FD_CLOEXEC) != -1, fcntl(listener, F_SETFL, O_NONBLOCK) != -1 else { withdraw(); throw LLPreviewJoinFailure.io }
        var address = sockaddr_un()
        address.sun_family = sa_family_t(AF_UNIX)
        address.sun_len = UInt8(MemoryLayout<sockaddr_un>.size)
        withUnsafeMutableBytes(of: &address.sun_path) { $0.copyBytes(from: Array(path.utf8) + [0]) }
        let fd = listener
        let bound = withUnsafePointer(to: &address) { $0.withMemoryRebound(to: sockaddr.self, capacity: 1) { Darwin.bind(fd, $0, socklen_t(MemoryLayout<sockaddr_un>.size)) } }
        guard bound == 0 else { withdraw(); throw LLPreviewJoinFailure.io }
        socketPath = path
        guard chmod(path, 0o600) == 0, listen(fd, 1) == 0 else { withdraw(); throw LLPreviewJoinFailure.io }
        // The socket accepts before the descriptor names it; rename is atomic.
        let bytes = try LLPreviewDescriptor.encode(socket: name, launcher: getpid(), created: UInt64(max(1, time(nil))),
                                                   deadlineMs: llFixtureNow() / 1_000_000 + LLPreviewDescriptor.windowMs)
        let fresh = directory + "/descriptor.new"
        unlink(fresh)
        let file = open(fresh, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0o600)
        guard file >= 0 else { withdraw(); throw LLPreviewJoinFailure.io }
        let wrote = bytes.withUnsafeBytes { Darwin.write(file, $0.baseAddress!, bytes.count) }
        Darwin.close(file)
        guard wrote == bytes.count, rename(fresh, directory + "/descriptor") == 0 else { unlink(fresh); withdraw(); throw LLPreviewJoinFailure.io }
    }
    /// The one connection of this offer, or nil when `running` turns false or
    /// the offer expires. Anyone but the expected game ends the offer.
    func accept(game: pid_t, running: () -> Bool) throws -> LLPreviewGameChannel? {
        let until = llFixtureNow() + (LLPreviewDescriptor.windowMs - 1000) * 1_000_000
        while running() && llFixtureNow() < until {
            var item = pollfd(fd: listener, events: Int16(POLLIN), revents: 0)
            let got = poll(&item, 1, 200)
            if got < 0 && errno != EINTR { throw LLPreviewJoinFailure.io }
            guard got > 0 else { continue }
            let fd = Darwin.accept(listener, nil, nil)
            if fd < 0 { if errno == EAGAIN || errno == EINTR || errno == ECONNABORTED { continue }; throw LLPreviewJoinFailure.io }
            withdraw()
            let channel = try LLPreviewGameChannel(adopting: fd)
            try channel.requirePeer(game)
            return channel
        }
        withdraw()
        return nil
    }
}

final class LLPreviewJoin {
    enum End: Equatable { case left, interrupted }
    private let account: LLPreviewAccount
    private let pinned: String
    private let makeTransport: () -> LLFixtureTransport
    private var transport: LLFixtureTransport
    private var resumable = false
    let handoff: LLPreviewHandoff
    private init(account: LLPreviewAccount, handoff: LLPreviewHandoff, makeTransport: @escaping () -> LLFixtureTransport) {
        self.account = account; pinned = account.accountID; self.handoff = handoff
        self.makeTransport = makeTransport; transport = makeTransport()
    }
    /// The only way in. The one-use profile must still be this account's own,
    /// untouched and empty; its unchanged rules decide, nothing here relaxes them.
    static func begin(account: LLPreviewAccount, profile: MacCommunityProfile, makeTransport: @escaping () -> LLFixtureTransport) throws -> LLPreviewJoin {
        guard account.current, profile.belongs(to: account.accountID) else { throw LLPreviewJoinFailure.refused }
        _ = try profile.validatedProbeEnvironment(currentAccountID: account.accountID)
        return LLPreviewJoin(account: account, handoff: try LLPreviewHandoff(), makeTransport: makeTransport)
    }
    private func requireAccount() throws {
        guard account.current, account.accountID == pinned else { transport.cancel(); throw LLPreviewJoinFailure.refused }
    }
    /// One admission. Exactly one `j` or `r` per server connection.
    private func admit(running: () -> Bool) throws {
        let patience = llFixtureNow() + 95 * 1_000_000_000 // server binding lives 90 s
        while true {
            try requireAccount()
            guard running() else { throw LLPreviewJoinFailure.ended }
            do {
                if resumable { _ = try transport.reconnect() } else { _ = try transport.join() }
                resumable = true
                return
            } catch {
                try requireAccount()
                // `unavailable`: the binding was sent once without an answer and
                // is spent. 403: the server no longer knows it. Otherwise (no
                // network, for example) the same binding is still good.
                let spent = (error as? LLFixtureFailure) == .unavailable || account.refusal == .forbidden
                if resumable && spent { resumable = false; transport.cancel(); transport = makeTransport(); continue }
                if !resumable { transport.cancel(); transport = makeTransport() }
                guard llFixtureNow() < patience else { throw LLPreviewJoinFailure.timeout }
            }
            for _ in 0..<25 where running() { Thread.sleep(forTimeInterval: 0.2) }
        }
    }
    /// CWS2 until the game leaves or something breaks. `Q` always reaches the
    /// server before the connection goes; without it the binding is kept.
    private func serve(_ game: LLPreviewGameChannel) throws -> End {
        let key = try transport.claimNative()
        var left = false
        defer { game.close(); if !left { try? transport.releaseNative(key) } }
        func quit() -> End { left = true; resumable = false; try? transport.quit(); transport = makeTransport(); return .left }
        func soon(_ ms: UInt64) -> LLFixtureDeadline { llFixtureNow() + ms * 1_000_000 }
        do {
            try game.write(Array("CWS2".utf8) + key.wire, until: soon(2000))
            while true {
                try requireAccount()
                let op = try game.readExactly(1, until: soon(8000))[0]
                let reply: [UInt8]
                switch op {
                case 81: return quit()
                case 80:
                    var reader = LLFixtureReader(try game.readExactly(12, until: soon(2000)))
                    let pose = try LLFixturePose.read(&reader)
                    guard reader.done else { throw LLFixtureFailure.invalid }
                    reply = try transport.nativePose(pose, key: key)
                case 87: reply = try transport.nativeScene(key: key)
                default: throw LLFixtureFailure.invalid
                }
                do { try game.write(reply, until: soon(2000)) } catch {
                    // The game stopped waiting. Its farewell may be buffered.
                    if let last = try? game.readExactly(1, until: soon(100)), last[0] == 81 { return quit() }
                    throw error
                }
            }
        } catch { try requireAccount(); return .interrupted }
    }
    /// Dedicated worker, never the main thread. Returns when the game is gone.
    func run(game: pid_t, status: (End) -> Void) throws {
        precondition(!Thread.isMainThread)
        // Signal 0 checks existence only.
        let running = { kill(game, 0) == 0 || errno == EPERM }
        defer { handoff.withdraw(); if resumable { try? transport.quit() }; transport.cancel() }
        while running() {
            try requireAccount()
            try handoff.offer()
            guard let channel = try handoff.accept(game: game, running: running) else { continue }
            defer { channel.close() }
            // The client waits 35 s for the greeting; the wait for an old
            // binding can be longer, and then it simply finds the next offer.
            try admit(running: running)
            status(try serve(channel))
        }
    }
}
#endif
