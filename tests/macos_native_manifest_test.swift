// SPDX-License-Identifier: GPL-3.0-only
import Foundation
@main struct NativeManifestTest {
    static func main() {
        let prefix="LibertyLink=0.4.0\nProtocol=LLN3\nAdapterRevision=1.0-dev.1\n"
        let a=prefix+"MacAdapterSHA256="+String(repeating:"a",count:64)+"\n"
        let b=prefix+"MacAdapterSHA256="+String(repeating:"b",count:64)+"\n"
        precondition(MacNativeManifest.matches(marker:a,expected:a))
        precondition(!MacNativeManifest.matches(marker:a,expected:b),"Old exact adapter source must not match by version alone")
        precondition(!MacNativeManifest.matches(marker:prefix,expected:a),"Legacy revision-only marker must prompt rebuild")
        precondition(!MacNativeManifest.matches(marker:prefix,expected:prefix))
        precondition(!MacNativeManifest.matches(marker:a+a,expected:a+a))
        precondition(!MacNativeManifest.matches(marker:a.replacingOccurrences(of:"LLN3",with:"LAN"),expected:a.replacingOccurrences(of:"LLN3",with:"LAN")))
        let newVersion=a.replacingOccurrences(of:"LibertyLink=0.4.0",with:"LibertyLink=1.0.0")
        precondition(MacNativeManifest.matches(marker:newVersion,expected:newVersion),"Version must derive from verified manifest, not hardcoded historical version")
        precondition(!MacNativeManifest.matches(marker:a,expected:newVersion))
        print("MAC NATIVE SOURCE MANIFEST MATCHER PASSED (no game or save access)")
    }
}
