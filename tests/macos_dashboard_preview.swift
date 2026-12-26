// SPDX-License-Identifier: GPL-3.0-only
// Compiled only with -D LL_DASHBOARD_PREVIEW, never packaged as the launcher.
// Render actual SwiftUI layout with isolated synthetic account/relay data.
import Foundation
import SwiftUI
import AppKit

@main struct MacDashboardPreview {
    @MainActor static func main() throws {
        guard CommandLine.arguments.count == 2 else { throw CocoaError(.fileWriteInvalidFileName) }
        let output = URL(fileURLWithPath: CommandLine.arguments[1],isDirectory:true)
        try FileManager.default.createDirectory(at:output,withIntermediateDirectories:true)
        let scratch = output.appendingPathComponent("fixture-"+UUID().uuidString,isDirectory:true)
        try FileManager.default.createDirectory(at:scratch,withIntermediateDirectories:false,
                                                attributes:[.posixPermissions:0o700])
        defer { try? FileManager.default.removeItem(at:scratch) }
        let fixtures: [(MacDashboardPreviewState,String,CGFloat,CGFloat,String)] = [
            (.ready,"en",1280,800,"servers-en.png"),
            (.setup,"cs",1280,800,"setup-cs.png"),
            (.empty,"en",940,700,"empty-en-compact.png"),
            (.host,"cs",1280,800,"host-cs.png")
        ]
        for (state,language,width,height,name) in fixtures {
            let view=LibertyLinkDashboard(preview:state,language:language,directory:scratch)
                .frame(width:width,height:height).environment(\.colorScheme,.dark)
            let renderer=ImageRenderer(content:view)
            renderer.proposedSize=ProposedViewSize(width:width,height:height)
            renderer.scale=1
            guard let image=renderer.cgImage, image.width==Int(width), image.height==Int(height),
                  let data=NSBitmapImageRep(cgImage:image).representation(using:.png,properties:[:]), data.count>4096 else {
                throw CocoaError(.fileWriteUnknown)
            }
            try data.write(to:output.appendingPathComponent(name),options:.atomic)
            print("Rendered synthetic real dashboard: \\(name) \\(image.width)x\\(image.height)")
        }
    }
}
