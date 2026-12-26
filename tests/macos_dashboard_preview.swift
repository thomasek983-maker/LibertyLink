// SPDX-License-Identifier: GPL-3.0-only
// Compiled only with -D LL_DASHBOARD_PREVIEW, never packaged as the launcher.
// Render actual SwiftUI layout with isolated synthetic account/relay data.
import Foundation
import SwiftUI
import AppKit
import CoreGraphics

// Measure only the central viewport. Sidebar/header/footer and the synthetic
// tag cannot satisfy acceptance. Reject a uniform screen, panel-only screen,
// or a lone heading with no meaningful page body. The same thresholds are
// mirrored in the standalone stdlib PNG checker.
private struct PreviewContentMetrics {
    let samples: Int, bright: Int, detailColors: Int, populatedBands: Int
    let variance: Double
    let placeholderYellow: Int, longestPlaceholderRun: Int
    var passed: Bool {
        samples > 0 && bright >= max(60, samples * 15 / 10_000) &&
            detailColors >= 12 && populatedBands >= 3 && variance >= 0.0008 &&
            (placeholderYellow < 100 || longestPlaceholderRun < 16)
    }
}
private func contentMetrics(_ image: CGImage) throws -> PreviewContentMetrics {
    let w = image.width, h = image.height
    guard w >= 880, h >= 620, w <= 4096, h <= 4096,
          let space = CGColorSpace(name: CGColorSpace.sRGB) else { throw CocoaError(.fileReadCorruptFile) }
    var pixels = [UInt8](repeating: 0, count: w*h*4)
    let rendered = pixels.withUnsafeMutableBytes { bytes -> Bool in
        guard let context = CGContext(data: bytes.baseAddress, width: w, height: h, bitsPerComponent: 8,
                bytesPerRow: w*4, space: space, bitmapInfo: CGBitmapInfo.byteOrder32Big.rawValue | CGImageAlphaInfo.premultipliedLast.rawValue) else { return false }
        context.draw(image, in: CGRect(x: 0, y: 0, width: CGFloat(w), height: CGFloat(h))); return true
    }
    guard rendered else { throw CocoaError(.fileReadCorruptFile) }
    let y0 = 100, y1 = h-90
    var n=0, bright=0, sum=0.0, squared=0.0, colors=Set<Int>()
    var rows = [Int](repeating:0,count:5)
    var placeholderYellow=0, longestPlaceholderRun=0
    for y in stride(from:y0,to:y1,by:2) {
        var yellowRun=0
        for x in stride(from:236,to:w-20,by:2) {
            let i = (y*w+x)*4
            let r=Int(pixels[i]), g=Int(pixels[i+1]), b=Int(pixels[i+2])
            // AppKit's forbidden-view marker is a broad saturated #FFCC00
            // rectangle, unlike the launcher's muted gold brand #F4BD4E.
            if r >= 253 && (202...206).contains(g) && b <= 3 {
                placeholderYellow += 1; yellowRun += 1
                longestPlaceholderRun = max(longestPlaceholderRun,yellowRun)
            } else { yellowRun = 0 }
            let light = Double(r+g+b)/765.0
            n += 1; sum += light; squared += light*light
            colors.insert((r/8)*1024+(g/8)*32+b/8)
            if light >= 0.40 {
                bright += 1; rows[min(4,(y-y0)*5/(y1-y0))] += 1
            }
        }
    }
    guard n>0 else { throw CocoaError(.fileReadCorruptFile) }
    let mean=sum/Double(n)
    return PreviewContentMetrics(samples:n,bright:bright,detailColors:colors.count,
        populatedBands:rows.filter{$0>=12}.count,variance:max(0,squared/Double(n)-mean*mean),
        placeholderYellow:placeholderYellow,longestPlaceholderRun:longestPlaceholderRun)
}
private func verifyMainContent(_ image: CGImage, name: String) throws {
    let m=try contentMetrics(image)
    print("Main content \(name): \(m.bright)/\(m.samples) bright, \(m.detailColors) color bins, \(m.populatedBands)/5 bands, variance \(m.variance), placeholder yellow \(m.placeholderYellow), run \(m.longestPlaceholderRun)")
    guard m.passed else { throw NSError(domain:"LibertyLink.DashboardPreview",code:1,
        userInfo:[NSLocalizedDescriptionKey:"Blank, incomplete or unsupported field rendering: "+name]) }
}

@main struct MacDashboardPreview {
    @MainActor static func main() throws {
        if CommandLine.arguments.count == 3 && CommandLine.arguments[1] == "--verify" {
            let file=URL(fileURLWithPath:CommandLine.arguments[2])
            guard let bitmap=NSBitmapImageRep(data:try Data(contentsOf:file)),let image=bitmap.cgImage else {
                throw CocoaError(.fileReadCorruptFile)
            }
            try verifyMainContent(image,name:file.lastPathComponent); return
        }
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
            try verifyMainContent(image,name:name)
            try data.write(to:output.appendingPathComponent(name),options:.atomic)
            print("Rendered synthetic real dashboard: \(name) \(image.width)x\(image.height)")
        }
    }
}
