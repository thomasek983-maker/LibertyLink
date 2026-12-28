// SPDX-License-Identifier: GPL-3.0-only
// Explicit no-game executable fixture, use only generated loopback credentials.
import Foundation
#if os(Linux)
import Glibc
#else
import Darwin
#endif

private func llSetNonblocking(_ fd: Int32) throws {
    let old = fcntl(fd,F_GETFL)
    guard old >= 0, fcntl(fd,F_SETFL,old | O_NONBLOCK) == 0, fcntl(fd,F_SETFD,FD_CLOEXEC) == 0 else { throw LLFixtureFailure.unavailable }
}
private func llWaitFD(_ fd: Int32, _ event: Int16, _ until: LLFixtureDeadline) throws {
    while llFixtureNow() < until {
        let now=llFixtureNow(); if now>=until { break }
        var p = pollfd(fd:fd,events:event,revents:0)
        let ms = min(UInt64(1000),max(1,(until-now)/1_000_000))
        let result = poll(&p,1,Int32(ms))
        if result < 0 { if errno == EINTR { continue }; break }
        if result == 0 { continue }
        if p.revents & event != 0 { return }
        break
    }
    throw LLFixtureFailure.unavailable
}
private func llReadFD(_ fd: Int32, _ count: Int, _ until: LLFixtureDeadline) throws -> [UInt8] {
    guard (0...262_144).contains(count) else { throw LLFixtureFailure.invalid }
    var bytes = [UInt8](repeating:0,count:count), offset=0
    while offset<count {
        try llWaitFD(fd,Int16(POLLIN),until)
        let n = bytes.withUnsafeMutableBytes { raw in read(fd,raw.baseAddress!.advanced(by:offset),count-offset) }
        if n<0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) { continue }
        guard n>0 else { throw LLFixtureFailure.unavailable }; offset += n
    }; return bytes
}
private func llWriteFD(_ fd: Int32, _ bytes: [UInt8], _ until: LLFixtureDeadline) throws {
    var offset=0
    while offset<bytes.count {
        try llWaitFD(fd,Int16(POLLOUT),until)
        let n = bytes.withUnsafeBytes { raw in write(fd,raw.baseAddress!.advanced(by:offset),bytes.count-offset) }
        if n<0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) { continue }
        guard n>0 else { throw LLFixtureFailure.unavailable }; offset += n
    }
}
private final class LLFixtureFDChannel: LLFixtureChannel {
    let handle: FileHandle; private var closed=false
    init(_ handle:FileHandle)throws{self.handle=handle;try llSetNonblocking(handle.fileDescriptor)}
    func readExactly(_ count:Int,until:LLFixtureDeadline)throws->[UInt8]{guard !closed else{throw LLFixtureFailure.unavailable};return try llReadFD(handle.fileDescriptor,count,until)}
    func write(_ bytes:[UInt8],until:LLFixtureDeadline)throws{guard !closed else{throw LLFixtureFailure.unavailable};try llWriteFD(handle.fileDescriptor,bytes,until)}
    func close(){if !closed{closed=true;try? handle.close()}}
    deinit{close()}
}

#if os(Linux)
// Only this portable executable uses an OpenSSL subprocess. Apple execution
// exclusively uses the actual Network/Security channel under test.
private final class LLFixtureOpenSSLChannel: LLFixtureChannel {
    private let process=Process(), outbound=Pipe(), inbound=Pipe()
    private var closed=false
    init(port:UInt16,pem:String)throws{
        guard port>=1024 else {throw LLFixtureFailure.invalid}
        process.executableURL=URL(fileURLWithPath:"/usr/bin/openssl")
        process.arguments=["s_client","-quiet","-no_ign_eof","-nocommands","-tls1_3","-verify_return_error","-verify_ip","127.0.0.1",
                           "-CAfile",pem,"-no-CApath","-no-CAstore","-connect","127.0.0.1:\(port)"]
        process.environment=["PATH":"/usr/bin:/bin"]
        process.standardInput=outbound;process.standardOutput=inbound;process.standardError=FileHandle.nullDevice
        try process.run()
        do{try llSetNonblocking(outbound.fileHandleForWriting.fileDescriptor);try llSetNonblocking(inbound.fileHandleForReading.fileDescriptor)}
        catch{close();throw error}
    }
    func readExactly(_ count:Int,until:LLFixtureDeadline)throws->[UInt8]{guard !closed else {throw LLFixtureFailure.unavailable};return try llReadFD(inbound.fileHandleForReading.fileDescriptor,count,until)}
    func write(_ bytes:[UInt8],until:LLFixtureDeadline)throws{guard !closed else {throw LLFixtureFailure.unavailable};try llWriteFD(outbound.fileHandleForWriting.fileDescriptor,bytes,until)}
    func close(){if !closed{closed=true;try? outbound.fileHandleForWriting.close();try? inbound.fileHandleForReading.close();if process.isRunning{process.terminate()};process.waitUntilExit()}}
    deinit{close()}
}
#endif

private func llRunNative(_ path:String,transport:LLFixtureTransport,rendered:Bool,profileEnv:[String:String]?=nil)throws{
    var fd:[Int32]=[-1,-1]
#if os(Linux)
    let stream=Int32(SOCK_STREAM.rawValue)
#else
    let stream=SOCK_STREAM
#endif
    guard socketpair(AF_UNIX,stream,0,&fd)==0 else {throw LLFixtureFailure.unavailable}
    let parent=FileHandle(fileDescriptor:fd[0],closeOnDealloc:true), inherited=FileHandle(fileDescriptor:fd[1],closeOnDealloc:true)
    let channel=try LLFixtureFDChannel(parent)
    // The parent end is close-on-exec. Process duplicates the child endpoint to
    // stdin/stdout only. No reusable listening socket, credential or game path.
    try llSetNonblocking(fd[1])
    let flags=fcntl(fd[1],F_GETFL)
    guard flags>=0,fcntl(fd[1],F_SETFL,flags & ~O_NONBLOCK)==0 else {throw LLFixtureFailure.unavailable}
    let child=Process()
    child.executableURL=URL(fileURLWithPath:path)
    child.arguments=[String(getpid())]+(rendered ? ["rendered"] : [])
    child.environment=profileEnv ?? ["PATH":"/usr/bin:/bin"]
    child.standardInput=inherited;child.standardOutput=inherited
    // The test child has no account/bearer or user data. Its rendered-mode
    // diagnostics are typed op/status/assertion categories only.
    child.standardError=rendered ? FileHandle.standardError : FileHandle.nullDevice
    try child.run();try inherited.close()
    defer{channel.close();if child.isRunning{child.terminate()};child.waitUntilExit()}
    do { try llFixtureServeNative(transport:transport,child:channel,rendered:rendered) }
    catch LLFixtureFailure.unavailable where transport.sceneOnly { /* exact child exit below */ }
    let end=llFixtureNow()+3_000_000_000
    while child.isRunning && llFixtureNow()<end{Thread.sleep(forTimeInterval:0.01)}
    guard !child.isRunning,child.terminationStatus==0 else {throw LLFixtureFailure.refused}
}

@main struct LLFixtureExecutable {
    static func main(){
        signal(SIGPIPE,SIG_IGN)
        do {let scene=try run();print(scene ? "PASS Swift CWS2 inherited scene worker" : "PASS real Swift account HTTPS + LCT1 TLS B/T + generation-bound CID2 inherited native child; virtual claim/garage transfer and no raw-pose rewards")}
        catch {
            if let category=error as? LLFixtureFailure {fputs("Swift Community fixture refused: \(category)\n",stderr)}
            else {fputs("Swift Community fixture refused (external error)\n",stderr)}
            exit(2)
        }
    }
    private static func run()throws->Bool{
        let args=CommandLine.arguments
        let rendered=args.count==7&&args[6]=="--rendered"
        let sceneOnly=args.count==7&&args[6]=="--scene"
        guard (args.count==6||rendered||sceneOnly),let api=UInt16(args[1]),let relay=UInt16(args[2]),api>=1024,relay>=1024,api != relay,
              let account=readLine(),let bearer=readLine(),llFixtureOpaque(bearer),llFixtureID(account,.ownership) else {throw LLFixtureFailure.invalid}
#if os(macOS)
        let der=try Data(contentsOf:URL(fileURLWithPath:args[3]),options:.mappedIfSafe)
        let (auth,transport)=try llMacCommunityFixture(accountID:account,bearer:bearer,apiPort:api,transportPort:relay,certificateDER:der,sceneOnly:sceneOnly)
#elseif os(Linux)
        let auth=try LLFixtureAccountSession(accountID:account,bearer:bearer,apiPort:api){_ in try LLFixtureOpenSSLChannel(port:api,pem:args[4])}
        let transport=LLFixtureTransport(session:auth,connect:{_ in try LLFixtureOpenSSLChannel(port:relay,pem:args[4])},sceneOnly:sceneOnly)
#else
        throw LLFixtureFailure.unavailable
#endif
        defer{auth.invalidate();transport.cancel()}
        let first=try transport.join(),pose=try LLFixturePose(x:0,y:0,z:0)
        if sceneOnly {
            let fm=FileManager.default
            let temp=fm.temporaryDirectory.resolvingSymlinksInPath().appendingPathComponent("ll-mac-scene-"+UUID().uuidString.lowercased(),isDirectory:true)
            try fm.createDirectory(at:temp,withIntermediateDirectories:false,attributes:[.posixPermissions:0o700])
            defer { try? fm.removeItem(at:temp) } // only our unique synthetic test root
            let source=temp.appendingPathComponent("fictional-story",isDirectory:true)
            let base=temp.appendingPathComponent("private",isDirectory:true)
            try fm.createDirectory(at:source,withIntermediateDirectories:false,attributes:[.posixPermissions:0o700])
            let prepared=try MacCommunityProfile.prepare(accountID:account,sourceDataHome:source,protectionRoot:base,baseEnvironment:[:])
            let env=try prepared.validatedProbeEnvironment(currentAccountID:account)
            try llRunNative(args[5],transport:transport,rendered:false,profileEnv:env)
            return true
        }
        _ = try transport.pose(pose)
        let view=try LLFixtureCommand(.properties)
        let initial=try transport.domain(view)
        guard initial.status == .ok, case let .properties(state)?=initial.value else {throw LLFixtureFailure.refused}
        if !state.vehicles.isEmpty {
            guard state.revision==2,state.garage?.id=="garage-a",state.vehicles.count==1,
                  state.vehicles[0].modelID=="model-a",state.vehicles[0].modelAvailable==false else {throw LLFixtureFailure.refused}
        }
        // Explicit R rotates the identity before a native child is admitted.
        let next=try transport.reconnect()
        guard next.epoch==first.epoch,next.generation>first.generation else {throw LLFixtureFailure.stale}
        Thread.sleep(forTimeInterval:0.32)
        try llRunNative(args[5],transport:transport,rendered:rendered)
        return false
    }
}
