// Test-only, deliberately excluded from app packaging; no game process hookup.
import Foundation
import Darwin

enum CIP1Failure: Error, Equatable { case io, timeout, identity, malformed, child }

private func deadline(_ seconds: UInt64) -> UInt64 { DispatchTime.now().uptimeNanoseconds + seconds * 1_000_000_000 }
private func waitFD(_ fd: Int32, _ events: Int16, _ until: UInt64) throws {
    while true {
        let now = DispatchTime.now().uptimeNanoseconds
        guard now < until else { throw CIP1Failure.timeout }
        var p = pollfd(fd:fd, events:events, revents:0)
        let ms = Int32(min(1000, (until-now+999_999)/1_000_000))
        let n = poll(&p,1,ms)
        if n < 0 && errno == EINTR { continue }
        if n < 0 { throw CIP1Failure.io }
        if n == 0 { continue }
        if p.revents & events != 0 { return }
        throw CIP1Failure.io
    }
}
private func setupFD(_ fd:Int32) throws {
    guard fcntl(fd,F_SETFL,fcntl(fd,F_GETFL)|O_NONBLOCK) != -1,
          fcntl(fd,F_SETFD,FD_CLOEXEC) != -1 else { throw CIP1Failure.io }
    var on:Int32=1
    guard setsockopt(fd,SOL_SOCKET,SO_NOSIGPIPE,&on,socklen_t(MemoryLayout<Int32>.size)) == 0 else { throw CIP1Failure.io }
}
private func exact(_ fd:Int32, _ data:inout [UInt8], write:Bool, until:UInt64) throws {
    guard !data.isEmpty, data.count <= 122 else { throw CIP1Failure.malformed }
    var at=0
    while at<data.count {
        try waitFD(fd,write ? Int16(POLLOUT):Int16(POLLIN),until)
        let remaining=data.count-at
        let n=data.withUnsafeMutableBytes { raw in
            write ? Darwin.send(fd,raw.baseAddress!.advanced(by:at),remaining,0) : Darwin.recv(fd,raw.baseAddress!.advanced(by:at),remaining,0)
        }
        if n<0 && (errno==EINTR || errno==EAGAIN || errno==EWOULDBLOCK) { continue }
        guard n>0,n<=remaining else { throw CIP1Failure.io }; at+=n
    }
}
private func peer(_ fd:Int32, expected:pid_t) throws {
    var uid:uid_t=0,gid:gid_t=0,pid:pid_t=0
    var size=socklen_t(MemoryLayout<pid_t>.size)
    guard expected > 0, getpeereid(fd,&uid,&gid)==0, uid==geteuid(),
          getsockopt(fd,SOL_LOCAL,LOCAL_PEERPID,&pid,&size)==0,
          size==socklen_t(MemoryLayout<pid_t>.size),pid==expected else { throw CIP1Failure.identity }
}
private func unixAddress(_ path:String) throws -> sockaddr_un {
    var a=sockaddr_un(); a.sun_family=sa_family_t(AF_UNIX)
    let bytes=Array(path.utf8)+[0]
    guard bytes.count <= MemoryLayout.size(ofValue:a.sun_path) else { throw CIP1Failure.io }
    withUnsafeMutableBytes(of:&a.sun_path) { $0.copyBytes(from:bytes) }
    a.sun_len=UInt8(MemoryLayout<sockaddr_un>.size)
    return a
}
private func word(_ b:[UInt8],_ at:Int)->UInt32 { (0..<4).reduce(0){($0<<8)|UInt32(b[at+$1])} }
private func put(_ v:UInt32,_ b:inout [UInt8]) { for n in [24,16,8,0] { b.append(UInt8(truncatingIfNeeded:v>>n)) } }

/// The executable is an explicitly selected and trusted disposable test fixture.
/// No production use, game process, or user account is supported.
struct CommunityNativePipeTest {
    static func run(client:CommunityLCT1Test, executable:URL, mode:String="normal", generationWire:Bool=false) async throws {
        let admitted = generationWire ? await client.generationAdmission() : nil
        if generationWire && admitted == nil { await client.terminateForPipeFailure();throw CIP1Failure.identity }
        var pattern=Array("/tmp/llcip1.XXXXXX".utf8CString)
        guard let dir=pattern.withUnsafeMutableBufferPointer({ p in mkdtemp(p.baseAddress!).map { String(cString:$0) } }) else { await client.terminateForPipeFailure(); throw CIP1Failure.io }
        let path=dir+"/s"; var listener:Int32 = -1; var connection:Int32 = -1
        let child=Process()
        defer {
            if connection>=0 { Darwin.close(connection) }; if listener>=0 { Darwin.close(listener) }
            unlink(path); rmdir(dir)
            if child.isRunning { child.terminate() }
        }
        do {
            var st=stat()
            guard lstat(dir,&st)==0,st.st_uid==geteuid(),st.st_mode & 0o777==0o700,st.st_mode & S_IFMT==S_IFDIR else { throw CIP1Failure.identity }
            listener=socket(AF_UNIX,SOCK_STREAM,0); guard listener>=0 else { throw CIP1Failure.io }
            try setupFD(listener)
            var addr=try unixAddress(path)
            let bound=withUnsafePointer(to:&addr){$0.withMemoryRebound(to:sockaddr.self,capacity:1){Darwin.bind(listener,$0,socklen_t(MemoryLayout<sockaddr_un>.size))}}
            guard bound==0,chmod(path,0o600)==0,listen(listener,1)==0 else { throw CIP1Failure.io }
            child.executableURL=executable; child.arguments=[path,String(getpid()),mode]
            // Neither process environment nor argv carries any session, account, ticket or binding.
            child.environment=[:]; child.standardInput=FileHandle.nullDevice; child.standardOutput=FileHandle.nullDevice; child.standardError=FileHandle.nullDevice
            try child.run()
            try waitFD(listener,Int16(POLLIN),deadline(3))
            connection=accept(listener,nil,nil); guard connection>=0 else { throw CIP1Failure.io }
            try setupFD(connection); try peer(connection,expected:child.processIdentifier)
            Darwin.close(listener); listener = -1; unlink(path) // no subsequent connections
            var greeting=Array((generationWire ? "CIP2" : "CIP1").utf8)
            if let admitted {
                guard await client.generationAdmission()==admitted else { throw CIP1Failure.identity }
                greeting.append(contentsOf:admitted.epoch)
                for shift in stride(from:56,through:0,by:-8){greeting.append(UInt8(truncatingIfNeeded:admitted.generation>>shift))}
            }
            try exact(connection,&greeting,write:true,until:deadline(2))
            while true {
                let until=deadline(3);var op=[UInt8](repeating:0,count:1)
                try exact(connection,&op,write:false,until:until)
                if let admitted { guard await client.generationAdmission()==admitted else {throw CIP1Failure.identity} }
                if op[0]==81 {
                    try await client.quit()
                    Darwin.close(connection); connection = -1
                    let exitDeadline=deadline(2)
                    while child.isRunning && DispatchTime.now().uptimeNanoseconds<exitDeadline { try await Task.sleep(nanoseconds:20_000_000) }
                    guard !child.isRunning,child.terminationStatus==0 else { throw CIP1Failure.child }
                    return
                }
                guard op[0]==80 else { throw CIP1Failure.malformed }
                var body=[UInt8](repeating:0,count:12);try exact(connection,&body,write:false,until:until)
                let x=Float(bitPattern:word(body,0)), y=Float(bitPattern:word(body,4)), z=Float(bitPattern:word(body,8))
                guard [x,y,z].allSatisfy({$0.isFinite && abs($0)<=100000}) else { throw CIP1Failure.malformed }
                var answer:[UInt8]
                if let admitted {
                    let samples=try await client.sampleGeneration(x:x,y:y,z:z)
                    guard await client.generationAdmission()==admitted,samples.count<=3 else { throw CIP1Failure.identity }
                    answer=[84,UInt8(samples.count)]
                    for s in samples {
                        answer.append(contentsOf:s.peer.epoch)
                        for shift in stride(from:56,through:0,by:-8){answer.append(UInt8(truncatingIfNeeded:s.peer.generation>>shift))}
                        put(s.sequence,&answer);for p in [s.x,s.y,s.z]{put(p.bitPattern,&answer)}
                    }
                } else {
                    let samples=try await client.sample(x:x,y:y,z:z)
                    guard samples.count<=3 else { throw CIP1Failure.malformed }
                    answer=[83,UInt8(samples.count)]
                    for s in samples { answer.append(s.slot);put(s.sequence,&answer); for p in [s.x,s.y,s.z] {put(p.bitPattern,&answer)} }
                }
                try exact(connection,&answer,write:true,until:deadline(2))
            }
        } catch { await client.terminateForPipeFailure(); throw error }
    }
}
