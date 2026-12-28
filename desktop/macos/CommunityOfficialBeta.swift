// SPDX-License-Identifier: GPL-3.0-only
// Actual official endpoint, using the system TLS trust store and a signed-in
// account. No caller-selected IP, self-signed certificate or LAN fallback.
#if os(macOS)
import Foundation

private final class LLNoOfficialBetaRedirect:NSObject,URLSessionTaskDelegate {
    func urlSession(_ session:URLSession,task:URLSessionTask,willPerformHTTPRedirection response:HTTPURLResponse,
                    newRequest request:URLRequest,completionHandler:@escaping(URLRequest?)->Void){completionHandler(nil)}
}
final class LLOfficialBetaAccount:LLFixtureSession,@unchecked Sendable {
    static let origin=URL(string:"https://144.24.204.196")!
    private let accountID:String
    private let lock=NSLock()
    private var bearer:String?
    private let client:URLSession
    init(accountID:String,bearer:String,origin:URL)throws{
        guard origin==Self.origin,llFixtureID(accountID,.ownership),llFixtureOpaque(bearer) else{throw LLFixtureFailure.invalid}
        self.accountID=accountID;self.bearer=bearer
        let config=URLSessionConfiguration.ephemeral
        config.httpShouldSetCookies=false;config.urlCache=nil;config.timeoutIntervalForResource=8
        self.client=URLSession(configuration:config,delegate:LLNoOfficialBetaRedirect(),delegateQueue:nil)
    }
    var current:Bool {lock.lock();defer{lock.unlock()};return bearer != nil}
    func invalidate(){lock.lock();bearer=nil;lock.unlock();client.invalidateAndCancel()}
    private func credential()throws->String{lock.lock();defer{lock.unlock()};guard let bearer else{throw LLFixtureFailure.refused};return bearer}
    private func request(path:String,body:Data?,until:LLFixtureDeadline)throws->[UInt8]{
        guard !Thread.isMainThread,until>llFixtureNow(),path=="me"||path=="entry" else{throw LLFixtureFailure.refused}
        let token=try credential()
        var request=URLRequest(url:Self.origin.appendingPathComponent("v1").appendingPathComponent(path))
        request.httpMethod=body==nil ? "GET":"POST"
        request.setValue("Bearer "+token,forHTTPHeaderField:"Authorization")
        request.setValue("application/json",forHTTPHeaderField:"Accept")
        request.setValue("no-store",forHTTPHeaderField:"Cache-Control")
        if let body{request.setValue("application/json",forHTTPHeaderField:"Content-Type");request.httpBody=body}
        // All waiting occurs on the dedicated native transport worker.
        let result=LLBetaResponse()
        let task=Task {
            do {
                let (stream,response)=try await self.client.bytes(for:request)
                guard let http=response as? HTTPURLResponse,http.statusCode==200,
                      http.mimeType?.lowercased()=="application/json",http.expectedContentLength<=4096 else{throw LLFixtureFailure.refused}
                var bytes=[UInt8]();for try await b in stream {guard bytes.count<4096 else{throw LLFixtureFailure.invalid};bytes.append(b)}
                result.finish(.success(bytes))
            }catch{result.finish(.failure(error))}
        }
        guard let value=result.wait(until) else{task.cancel();invalidate();throw LLFixtureFailure.unavailable}
        let bytes=try value.get();guard current,try credential()==token else{throw LLFixtureFailure.refused};return bytes
    }
    func issue(challenge:String,previous:String?,until:LLFixtureDeadline)throws->[UInt8]{
        guard llFixtureOpaque(challenge),previous.map(llFixtureOpaque) ?? true else{throw LLFixtureFailure.invalid}
        do {
            try llFixtureValidateAccount(request(path:"me",body:nil,until:until),expectedID:accountID)
            let fields:[String:Any]=["version":1,"server":"official-community","context":"Community","mode":"Freeroam",
                                     "challenge":challenge,"previous":previous.map{$0 as Any} ?? NSNull()]
            let data=try request(path:"entry",body:JSONSerialization.data(withJSONObject:fields),until:until)
            _=try llFixtureEntryTicket(data,challenge:challenge,previous:previous)
            return data
        } catch { invalidate();throw LLFixtureFailure.refused }
    }
    func makeTransport()->LLFixtureTransport{
        LLFixtureTransport(session:self,connect:{until in
            try LLFixtureMacTLSChannel(port:9443,certificateDER:nil,until:until,officialBeta:true)
        },sceneOnly:true)
    }
}
private final class LLBetaResponse:@unchecked Sendable{
    private let lock=NSLock(),signal=DispatchSemaphore(value:0)
    private var value:Result<[UInt8],Error>?
    func finish(_ new:Result<[UInt8],Error>){lock.lock();value=new;lock.unlock();signal.signal()}
    func wait(_ deadline:UInt64)->Result<[UInt8],Error>?{
        guard signal.wait(timeout:DispatchTime(uptimeNanoseconds:deadline)) == .success else{return nil}
        lock.lock();defer{lock.unlock()};return value
    }
}
#endif
