// SPDX-License-Identifier: GPL-3.0-only
import Foundation
@main struct NativeManifestTest {
    static func main() throws {
        let fm = FileManager.default
        let root = URL(fileURLWithPath: CommandLine.arguments[1]).standardizedFileURL.resolvingSymlinksInPath()
        let app = root.appendingPathComponent("Synthetic.app")
        let marker = app.appendingPathComponent("Contents/Resources/LibertyLink-Version.txt")
        let exe = app.appendingPathComponent("Contents/MacOS/gtaiv")
        let receipt = root.appendingPathComponent("LibertyLink-Native-Receipt.txt")
        let manifest = root.appendingPathComponent("NATIVE-MANIFEST")
        for path in [marker, exe] {try fm.createDirectory(at: path.deletingLastPathComponent(), withIntermediateDirectories: true)}
        let prefix="LibertyLink=0.4.0\nProtocol=LLN3\nAdapterRevision=1.0-dev.1\n"
        let a=prefix+"MacAdapterSHA256="+String(repeating:"a",count:64)+"\n"
        let b=prefix+"MacAdapterSHA256="+String(repeating:"b",count:64)+"\n"
        func put(_ text: String, _ path: URL) throws { try text.write(to: path, atomically: true, encoding: .utf8) }
        func digest() throws -> Data {
            let p=Process(), pipe=Pipe()
            p.executableURL=URL(fileURLWithPath:"/usr/bin/shasum")
            p.arguments=["-a","256",exe.path];p.standardOutput=pipe
            try p.run();let data=pipe.fileHandleForReading.readDataToEndOfFile();p.waitUntilExit()
            precondition(p.terminationStatus==0);return data
        }
        try put(a,manifest);try put(a,marker);try put("synthetic-executable-no-launch",exe)
        try fm.setAttributes([.posixPermissions: 0o700], ofItemAtPath: exe.path)
        let actual=try digest()
        let hash=String(data:actual,encoding:.utf8)!.split(separator:" ").first!
        try put(a+"MacBinarySHA256="+hash+"\n",receipt)
        let valid=MacNativeManifest.evidence(app:app,root:root)!
        precondition(MacNativeManifest.verifiedDigest(actual,for:valid))
        precondition(MacNativeManifest.stillCurrent(valid,pointer:app,root:root))
        precondition(!MacNativeManifest.stillCurrent(valid,pointer:root.appendingPathComponent("Other.app"),root:root))
        precondition(!MacNativeManifest.stillCurrent(valid,pointer:nil,root:root))
        try put(prefix,marker)
        precondition(MacNativeManifest.evidence(app:app,root:root)==nil)
        try put(b,marker)
        precondition(MacNativeManifest.evidence(app:app,root:root)==nil)
        try put(a,marker)
        try put(b+"MacBinarySHA256="+hash+"\n",receipt)
        precondition(MacNativeManifest.evidence(app:app,root:root)==nil)
        try put(a+"MacBinarySHA256="+String(repeating:"0",count:64)+"\n",receipt)
        let wrong=MacNativeManifest.evidence(app:app,root:root)!
        precondition(!MacNativeManifest.verifiedDigest(actual,for:wrong))
        try put(a+"MacBinarySHA256="+hash+"\n",receipt)
        try put("changed synthetic executable",exe)
        try fm.setAttributes([.posixPermissions: 0o700], ofItemAtPath: exe.path)
        precondition(!MacNativeManifest.stillCurrent(valid,pointer:app,root:root))
        let changed=MacNativeManifest.evidence(app:app,root:root)!
        let changedDigest=try digest()
        precondition(!MacNativeManifest.verifiedDigest(changedDigest,for:changed))
        precondition(!MacNativeManifest.matches(marker:a+a,expected:a+a))
        precondition(!MacNativeManifest.matches(marker:prefix,expected:prefix))
        precondition(MacNativeManifest.matches(marker:a,expected:a))
        precondition(!MacNativeManifest.matches(marker:a,expected:b))
        let new=a.replacingOccurrences(of:"0.4.0",with:"1.0.0")
        precondition(MacNativeManifest.matches(marker:new,expected:new))
        precondition(!MacNativeManifest.matches(marker:a.replacingOccurrences(of:"LLN3",with:"LAN"),expected:a.replacingOccurrences(of:"LLN3",with:"LAN")))
        precondition(!MacNativeManifest.matches(marker:a,expected:new))
        print("MAC NATIVE SOURCE AND BINARY WITNESS FIXTURE PASS; no game launch")
    }
}
