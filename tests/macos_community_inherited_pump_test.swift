// Standalone no-game bridge test: exact Tom inherited socketpair / Swift LCT1.
import Foundation
import Darwin

private enum Failure:Error {case io,timeout,protocolError,child}
private func check(_ p:Bool){if !p{fatalError("inherited pump fixture assertion")}}
private func until(_ seconds:UInt64)->UInt64{DispatchTime.now().uptimeNanoseconds+seconds*1_000_000_000}
private func waitfd(_ fd:Int32,_ events:Int16,_ deadline:UInt64)throws {
    while true {
        let now=DispatchTime.now().uptimeNanoseconds;guard now<deadline else{throw Failure.timeout}
        var p=pollfd(fd:fd,events:events,revents:0);let n=poll(&p,1,Int32(min(1000,(deadline-now+999_999)/1_000_000)))
        if n<0&&errno==EINTR{continue};if n<0{throw Failure.io};if n==0{continue}
        if p.revents & events != 0{return};if events == Int16(POLLIN) && p.revents & Int16(POLLHUP) != 0 {return};throw Failure.io
    }
}
private func exact(_ fd:Int32,_ data:inout [UInt8],_ sending:Bool,_ deadline:UInt64)throws {
    guard !data.isEmpty,data.count<=122 else{throw Failure.protocolError};var offset=0
    while offset<data.count{
        try waitfd(fd,sending ? Int16(POLLOUT):Int16(POLLIN),deadline)
        let left=data.count-offset
        let n=data.withUnsafeMutableBytes{ b in sending ? Darwin.send(fd,b.baseAddress!.advanced(by:offset),left,0) : Darwin.recv(fd,b.baseAddress!.advanced(by:offset),left,0) }
        if n<0&&(errno==EINTR||errno==EAGAIN||errno==EWOULDBLOCK){continue}
        guard n>0,n<=left else{throw Failure.io};offset+=n
    }
}
private func expectEOF(_ fd:Int32,_ deadline:UInt64)throws{
    while true{try waitfd(fd,Int16(POLLIN),deadline);var b:UInt8=0;let n=Darwin.recv(fd,&b,1,0)
        if n<0&&(errno==EINTR||errno==EAGAIN||errno==EWOULDBLOCK){continue};guard n==0 else{throw Failure.protocolError};return}
}
private func appendKey(_ key:LCT1PeerKey,_ bytes:inout [UInt8]){bytes.append(contentsOf:key.epoch);for s in stride(from:56,through:0,by:-8){bytes.append(UInt8(truncatingIfNeeded:key.generation>>s))}}
private func appendWord(_ value:UInt32,_ bytes:inout [UInt8]){for s in [24,16,8,0]{bytes.append(UInt8(truncatingIfNeeded:value>>s))}}
private func word(_ p:[UInt8],_ i:Int)->UInt32{(0..<4).reduce(0){($0<<8)|UInt32(p[i+$1])}}

/// The child is only the exact reviewed no-game probe fixture executable.
/// CLOEXEC_DEFAULT plus explicit dup2 to fd9 grants precisely one inherited end.
private func spawnChild(_ exe:URL,_ env:[String:String],_ parentFD:Int32,_ childFD:Int32)throws->pid_t {
    let source=fcntl(childFD,F_DUPFD_CLOEXEC,10);guard source>=10 else{throw Failure.io};defer{Darwin.close(source)}
    var actions:posix_spawn_file_actions_t?;var attr:posix_spawnattr_t?
    guard posix_spawn_file_actions_init(&actions)==0 else{throw Failure.io};defer{posix_spawn_file_actions_destroy(&actions)}
    guard posix_spawnattr_init(&attr)==0 else{throw Failure.io};defer{posix_spawnattr_destroy(&attr)}
    guard posix_spawnattr_setflags(&attr,Int16(POSIX_SPAWN_CLOEXEC_DEFAULT))==0,
          posix_spawn_file_actions_addclose(&actions,parentFD)==0,
          posix_spawn_file_actions_addclose(&actions,childFD)==0,
          posix_spawn_file_actions_adddup2(&actions,source,9)==0,
          posix_spawn_file_actions_addclose(&actions,source)==0 else{throw Failure.io}
    for fd:Int32 in [0,1,2]{guard posix_spawn_file_actions_addopen(&actions,fd,"/dev/null",O_RDWR,0)==0 else{throw Failure.io}}
    var argv:[UnsafeMutablePointer<CChar>?]=[exe.path,"9",String(getpid()),"gen-normal"].map{strdup($0)}+[nil]
    var envp:[UnsafeMutablePointer<CChar>?]=env.sorted(by:{$0.key<$1.key}).map{strdup("\($0.key)=\($0.value)")}+[nil]
    defer{for s in argv{free(s)};for s in envp{free(s)}}
    guard argv.dropLast().allSatisfy({$0 != nil}),envp.dropLast().allSatisfy({$0 != nil}) else{throw Failure.io}
    var pid:pid_t=0
    let result=argv.withUnsafeMutableBufferPointer{ av in envp.withUnsafeMutableBufferPointer{ ep in posix_spawn(&pid,exe.path,&actions,&attr,av.baseAddress!,ep.baseAddress!) }}
    guard result==0,pid>0 else{throw Failure.child};return pid
}
private func reaped(_ pid:pid_t,_ deadline:UInt64)async throws {
    while DispatchTime.now().uptimeNanoseconds<deadline{var status:Int32=0;let r=waitpid(pid,&status,WNOHANG)
        if r==pid{guard status==0 else{throw Failure.child};return};if r<0&&errno != EINTR{throw Failure.child};try await Task.sleep(nanoseconds:10_000_000)}
    throw Failure.timeout
}
private func cleanChild(_ pid:pid_t){if pid<=0{return};var status:Int32=0;let r=waitpid(pid,&status,WNOHANG);if r==0{kill(pid,SIGKILL);_ = waitpid(pid,&status,0)}}
private func mock(_ account:UInt8)->LCT1EntryCallback {
    { challenge,_ in var b=Data(base64Encoded:challenge.replacingOccurrences(of:"-",with:"+").replacingOccurrences(of:"_",with:"/")+"=")!;b[0]=account;return b.base64EncodedString().replacingOccurrences(of:"+",with:"-").replacingOccurrences(of:"/",with:"_").replacingOccurrences(of:"=",with:"") }
}
@main struct Fixture {
    static func main()async throws{
        let args=CommandLine.arguments,exe=URL(fileURLWithPath:CommandLine.arguments[4]),fm=FileManager.default
        let anchor=try Data(contentsOf:URL(fileURLWithPath:args[1])),port=UInt16(args[2])!,root=fm.temporaryDirectory.resolvingSymlinksInPath().appendingPathComponent("ll-inherited-probe-"+UUID().uuidString)
        try fm.createDirectory(at:root,withIntermediateDirectories:false,attributes:[.posixPermissions:0o700]);defer{try? fm.removeItem(at:root)}
        let story=root.appendingPathComponent("fake-story"),save=story.appendingPathComponent("gtaiv",isDirectory:true)
        try fm.createDirectory(at:save,withIntermediateDirectories:true);let marker=save.appendingPathComponent("disposable-save"),expected=Data("unchanged synthetic save".utf8);try expected.write(to:marker)
        try fm.setAttributes([.posixPermissions:0o000],ofItemAtPath:marker.path);check(access(marker.path,R_OK) != 0)
        let profile=try MacCommunityProfile.prepare(accountID:String(repeating:"a",count:32),sourceDataHome:story,protectionRoot:root.appendingPathComponent("protected"),baseEnvironment:["LL_MP_FAKE_TOKEN":"must not inherit","HOME":story.path])
        let a=try CommunityLCT1Test(port:port,testAnchorDER:anchor,mode:.generation,entry:mock(1)),b=try CommunityLCT1Test(port:port,testAnchorDER:anchor,mode:.generation,entry:mock(2))
        let witness=try await a.admitGeneration(),own=try await b.admitGeneration()
        var fds=[Int32](repeating:-1,count:2);guard socketpair(AF_UNIX,SOCK_STREAM,0,&fds)==0 else{throw Failure.io}
        var child=fds[1],pid:pid_t=0;let local=fds[0];defer{Darwin.close(local);if child>=0{Darwin.close(child)};cleanChild(pid)}
        do{
            for fd in fds{guard fcntl(fd,F_SETFD,FD_CLOEXEC)==0 else{throw Failure.io}}
            guard fcntl(local,F_SETFL,fcntl(local,F_GETFL)|O_NONBLOCK)==0 else{throw Failure.io};var yes:Int32=1;guard setsockopt(local,SOL_SOCKET,SO_NOSIGPIPE,&yes,socklen_t(MemoryLayout<Int32>.size))==0 else{throw Failure.io}
            pid=try spawnChild(exe,try profile.validatedProbeEnvironment(currentAccountID:String(repeating:"a",count:32)),local,child);Darwin.close(child);child = -1
            var greeting=Array("CIP2".utf8);appendKey(own,&greeting);try exact(local,&greeting,true,until(2))
            var p=[UInt8](repeating:0,count:13);try exact(local,&p,false,until(10));check(p[0]==80)
            let x=Float(bitPattern:word(p,1)),y=Float(bitPattern:word(p,5)),z=Float(bitPattern:word(p,9));check(x==1&&y==2&&z==3)
            check(try await a.sampleGeneration(x:7,y:2,z:3).isEmpty)
            guard await b.generationAdmission()==own else{throw Failure.protocolError}
            let rows=try await b.sampleGeneration(x:x,y:y,z:z);check(rows==[LCT1GenerationSample(peer:witness,sequence:1,x:7,y:2,z:3)])
            guard await b.generationAdmission()==own else{throw Failure.protocolError}
            var answer=[UInt8(84),UInt8(rows.count)];for r in rows{appendKey(r.peer,&answer);appendWord(r.sequence,&answer);for v in [r.x,r.y,r.z]{appendWord(v.bitPattern,&answer)}}
            try exact(local,&answer,true,until(2))
            // Tom pump intentionally closes inherited socket, no native Q. Authenticate successful child exit
            // before classifying it as normal; either way no in-place reconnect or fallback.
            try expectEOF(local,until(4));try await reaped(pid,until(4));pid=0
            try await b.quit();try await a.quit();check(await b.generationSnapshot().isEmpty)
            check(access(marker.path,R_OK) != 0);try fm.setAttributes([.posixPermissions:0o600],ofItemAtPath:marker.path);check(try Data(contentsOf:marker)==expected)
            print("Swift CIP2 -> exact Tom inherited native mailbox/pump -> EOF/remote Q PASS (synthetic only)")
        }catch{await b.terminateForPipeFailure();try? await a.quit();throw error}
    }
}
