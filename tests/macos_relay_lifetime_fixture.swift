// SPDX-License-Identifier: GPL-3.0-only
import Foundation

@main struct RelayLifetimeFixture {
    static func main() throws {
        let args = CommandLine.arguments
        precondition(args.count == 5)
        let p = Process()
        p.executableURL = URL(fileURLWithPath: args[1])
        p.arguments = ["--bind", "127.0.0.1", "--port", args[2], "--discovery-port", args[3], "--parent-pipe"]
        p.standardOutput = FileHandle.nullDevice
        p.standardError = FileHandle.nullDevice
        var lifetime: MacRelayLifetime? = try MacRelayLifetime(process: p)
        do { try p.run() }
        catch {
            lifetime?.stop(); lifetime = nil
            print("launch-failed"); fflush(stdout)
            return
        }
        // Launch an unrelated game surrogate after the relay. It must not inherit
        // the writer or keep the relay listening when the launcher stops it.
        let unrelated = Process()
        if args[4] == "stop" || args[4] == "drop" {
            unrelated.executableURL = URL(fileURLWithPath: "/bin/sleep")
            unrelated.arguments = ["10"]
            unrelated.standardInput = FileHandle.nullDevice
            unrelated.standardOutput = FileHandle.nullDevice
            unrelated.standardError = FileHandle.nullDevice
            try unrelated.run()
        }
        defer { if unrelated.isRunning { unrelated.terminate(); unrelated.waitUntilExit() } }
        print("pid=\(p.processIdentifier)"); fflush(stdout)
        if args[4] == "wait" {
            p.waitUntilExit()
            lifetime?.stop() // actual launcher termination path
        } else if args[4] == "drop" {
            _ = readLine()
            lifetime = nil // owner deinit, Process retains its Pipe
            p.waitUntilExit()
        } else {
            _ = readLine()
            lifetime?.stop()
            lifetime?.stop() // idempotent
            p.waitUntilExit()
        }
        if args[4] == "stop" || args[4] == "drop" { precondition(unrelated.isRunning) }
        print("status=\(p.terminationStatus)"); fflush(stdout)
    }
}
