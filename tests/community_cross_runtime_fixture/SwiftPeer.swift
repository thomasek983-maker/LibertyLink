// SPDX-License-Identifier: GPL-3.0-only
// Test wrapper around the real Swift Community fixture transport. Same
// portable Linux OpenSSL channel pattern used by macos_community_transport_fixture.swift.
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

private func output(_ line:String) { print(line); fflush(stdout) }
private func key(_ k:LLFixturePeer)->String {
    k.epoch.map{String(format:"%02x",$0)}.joined()+" "+String(k.generation)
}
private func property(_ r:LLFixtureDomainReply)throws {
    if let value = r.value {
        guard case .properties(let p)=value else{throw LLFixtureFailure.invalid}
        output("PROPERTIES \(r.status.rawValue) \(p.revision) \(p.apartment?.id ?? "-") \(p.garage?.id ?? "-") \(p.vehicles.count)")
    }else{output("PROPERTIES \(r.status.rawValue)")}
}
private func activity(_ r:LLFixtureDomainReply)throws {
    var active=0
    if let value=r.value {
        guard case .activity(let a)=value else{throw LLFixtureFailure.invalid}
        if case .active = a{active=1}
    };output("ACTIVITY \(r.status.rawValue) \(active)")
}
@main struct CrossRuntimeSwiftPeer {
    static func main() {
        signal(SIGPIPE,SIG_IGN)
        do { try run() }
        catch { fputs("Swift cross-runtime fixture refused\n",stderr);exit(2) }
    }
    static func run()throws {
        let args=CommandLine.arguments
        guard args.count==5,let api=UInt16(args[1]),let relay=UInt16(args[2]),api>=1024,relay>=1024,api != relay,
              let account=readLine(),let bearer=readLine(),llFixtureOpaque(bearer),llFixtureID(account,.ownership) else{throw LLFixtureFailure.invalid}
#if os(macOS)
        let der=try Data(contentsOf:URL(fileURLWithPath:args[4]),options:.mappedIfSafe)
        let (auth,transport)=try llMacCommunityFixture(accountID:account,bearer:bearer,apiPort:api,transportPort:relay,certificateDER:der)
#elseif os(Linux)
        let auth=try LLFixtureAccountSession(accountID:account,bearer:bearer,apiPort:api){_ in try LLFixtureOpenSSLChannel(port:api,pem:args[3])}
        let transport=LLFixtureTransport(session:auth,connect:{_ in try LLFixtureOpenSSLChannel(port:relay,pem:args[3])})
#else
        throw LLFixtureFailure.unavailable
#endif
        defer{ auth.invalidate();transport.cancel() }
        output("READY "+key(try transport.join()))
        for _ in 0..<150 {
            guard let line=readLine(),line.utf8.count<=128 else{throw LLFixtureFailure.invalid}
            let p=line.split(separator:" ").map(String.init)
            switch(p.first,p.count) {
            case ("POSE",4):
                guard let x=Float(p[1]),let y=Float(p[2]),let z=Float(p[3]) else{throw LLFixtureFailure.invalid}
                let frames=try transport.pose(LLFixturePose(x:x,y:y,z:z))
                let rows=frames.map{ s in key(s.peer)+" "+String(s.sequence)+" "+String(s.pose.x)+" "+String(s.pose.y)+" "+String(s.pose.z) }
                output("SAMPLES "+String(frames.count)+(rows.isEmpty ? "" : " "+rows.joined(separator:" ")))
            case ("PROPERTIES",1):
                try property(transport.domain(LLFixtureCommand(.properties)))
            case ("CATALOG",1):
                let r=try transport.domain(LLFixtureCommand(.catalog))
                if let value=r.value {
                    guard case .catalog(let c)=value else{throw LLFixtureFailure.invalid}
                    output("CATALOG \(r.status.rawValue) \(c.apartments.count) \(c.garages.count)")
                }else{output("CATALOG \(r.status.rawValue) 0 0")}
            case ("CLAIM",3):
                guard let rev=UInt64(p[1]) else{throw LLFixtureFailure.invalid}
                try property(transport.domain(LLFixtureCommand(.claimApartment,revision:rev,id:p[2])))
            case ("ROUTES",1):
                let r=try transport.domain(LLFixtureCommand(.routes))
                if let value=r.value {
                    guard case .routes(let routes)=value else{throw LLFixtureFailure.invalid}
                    output("ROUTES \(r.status.rawValue) \(routes.count)")
                }else{output("ROUTES \(r.status.rawValue) 0")}
            case ("ACTIVITY",1):
                try activity(transport.domain(LLFixtureCommand(.status)))
            case ("START",2):
                try activity(transport.domain(LLFixtureCommand(.start,id:p[1])))
            case ("PROFILE",1):
                let r=try transport.domain(LLFixtureCommand(.profile))
                if let value=r.value {
                    guard case .profile(let p)=value else{throw LLFixtureFailure.invalid}
                    output("PROFILE \(r.status.rawValue) \(p.descriptivePoints) \(p.completions)")
                }else{output("PROFILE \(r.status.rawValue) 0 0")}
            case ("RECONNECT",1):
                output("READY "+key(try transport.reconnect()))
            case ("QUIT",1):
                try transport.quit();output("QUIT");return
            default:throw LLFixtureFailure.invalid
            }
        }
        throw LLFixtureFailure.invalid
    }
}
