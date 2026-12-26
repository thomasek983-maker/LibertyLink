// SPDX-License-Identifier: GPL-3.0-only
// Compiled with the exact CommunityAccount source and test-only session injection.
// Local URLProtocol only; this deliberately does not claim trusted network/GTA acceptance.
import Foundation
import Darwin

private final class AccountFixtureProtocol: URLProtocol {
    private static let lock = NSLock()
    private static var registration = false
    private static var directoryFailure = false
    private static var revokeProfile = false
    private static var registerCalls = 0
    private static var profileCalls = 0
    private static var password = "fixture old secret 123"
    private static let token = String(repeating: "a", count: 43)
    static func change(registration: Bool? = nil, directoryFailure: Bool? = nil, revokeProfile: Bool? = nil) {
        lock.lock(); defer { lock.unlock() }
        if let registration { self.registration = registration }
        if let directoryFailure { self.directoryFailure = directoryFailure }
        if let revokeProfile { self.revokeProfile = revokeProfile }
    }
    static var registrations: Int { lock.lock(); defer { lock.unlock() }; return registerCalls }
    static var profiles: Int { lock.lock(); defer { lock.unlock() }; return profileCalls }
    override class func canInit(with request: URLRequest) -> Bool { true }
    override class func canonicalRequest(for request: URLRequest) -> URLRequest { request }
    override func startLoading() {
        guard let url = request.url, url.scheme == "https", url.host == "fixture.invalid" else {
            fatalError("Fixture must intercept only its disposable destination")
        }
        let answer = Self.response(request)
        let data = try! JSONSerialization.data(withJSONObject: answer.1)
        let reply = HTTPURLResponse(url: url, statusCode: answer.0, httpVersion: "HTTP/1.1",
            headerFields: ["Content-Type":"application/json", "Content-Length":String(data.count)])!
        client?.urlProtocol(self, didReceive: reply, cacheStoragePolicy: .notAllowed)
        client?.urlProtocol(self, didLoad: data)
        client?.urlProtocolDidFinishLoading(self)
    }
    override func stopLoading() {}
    private static func payload(_ request: URLRequest) -> [String:String] {
        var data = request.httpBody ?? Data()
        if data.isEmpty, let stream = request.httpBodyStream {
            stream.open(); defer { stream.close() }
            var bytes = [UInt8](repeating: 0, count: 1024)
            let limit = bytes.count
            while true {
                let size = stream.read(&bytes,maxLength:limit)
                precondition(size >= 0)
                if size == 0 { break }
                data.append(contentsOf:bytes.prefix(size)); precondition(data.count <= 8192)
            }
        }
        return try! JSONDecoder().decode([String:String].self,from:data)
    }
    private static func response(_ request: URLRequest) -> (Int, [String:Any]) {
        lock.lock(); defer { lock.unlock() }
        let path = request.url!.path
        let bearer = request.value(forHTTPHeaderField: "Authorization")
        let authenticated = ["/v1/me","/v1/logout","/v1/logout-all","/v1/password"].contains(path)
        precondition(authenticated ? bearer == "Bearer " + token : bearer == nil, "wrong authorization scope")
        let method = request.httpMethod ?? "GET"
        switch path {
        case "/health":
            precondition(method == "GET")
            return (200,["status":"ok","service":"libertylink-community","version":1,"registrationOpen":registration])
        case "/v1/servers":
            precondition(method == "GET")
            if directoryFailure { return (401,["error":"test directory error"]) }
            let item: [String:Any] = ["id":"official-community","name":"Fixture","mode":"Freeroam",
                "description":"Fixture only","reason":"Entry closed","persistent":true,"campaign":false,
                "equalPlayerAccess":true,"playerOperators":false,"privilegedTrainer":false,
                "plannedActivities":["Jobs","Apartments","Garages","Racing","Minigames"],
                "maxPlayers":4,"online":true,"players":1,"joinable":false]
            return (200,["servers":[item]])
        case "/v1/login", "/v1/accounts":
            precondition(method == "POST")
            if path == "/v1/accounts" { registerCalls += 1; precondition(registration) }
            precondition(payload(request) == ["username":"FixtureUser","password":password])
            return (path == "/v1/accounts" ? 201 : 200,["account":["id":String(repeating:"a",count:32),"username":"FixtureUser"],
                "preferredMode":"Freeroam","token":token,"expiresIn":604800])
        case "/v1/me":
            if method == "GET" {
                return (200,["id":String(repeating:"a",count:32),"username":"FixtureUser","preferredMode":"Freeroam"])
            }
            precondition(method == "PATCH" && payload(request) == ["preferredMode":"Jobs"]); profileCalls += 1
            return revokeProfile ? (401,["error":"revoked"]) : (200,["preferredMode":"Jobs"])
        case "/v1/password":
            precondition(method == "POST" && payload(request) == ["currentPassword":password,"newPassword":"fixture new secret 456"])
            password = "fixture new secret 456"
            return (200,["signedOut":true])
        case "/v1/logout-all": precondition(method == "POST"); return (200,["signedOut":true])
        case "/v1/logout": precondition(method == "POST"); return (200,["ok":true])
        default: fatalError("Unexpected route: " + path)
        }
    }
}

@main struct MacCommunityAccountTest {
    @MainActor static func main() async {
        precondition(ProcessInfo.processInfo.environment["LL_COMMUNITY_ORIGIN"] == "https://fixture.invalid")
        let configuration = URLSessionConfiguration.ephemeral
        configuration.protocolClasses = [AccountFixtureProtocol.self]
        let session = URLSession(configuration: configuration)
        defer { session.invalidateAndCancel() }
        let account = CommunityAccount(testClient: session)
        account.username = "FixtureUser"
        await account.send("servers",cz:false)
        precondition(account.directoryVerified && !account.registrationOpen && account.directory.contains("ONLINE · Entry closed"))
        await account.send("accounts",password:"fixture old secret 123",cz:false)
        precondition(!account.signedIn && AccountFixtureProtocol.registrations == 0)
        await account.send("login",password:"fixture old secret 123",cz:false)
        precondition(account.signedIn && account.mode == "Freeroam")
        let signedInMessage = account.message
        AccountFixtureProtocol.change(directoryFailure:true)
        await account.send("servers",cz:false)
        precondition(!account.directoryVerified && !account.registrationOpen && account.signedIn && account.message == signedInMessage)
        account.mode = "Jobs"
        await account.send("me",cz:false)
        precondition(account.signedIn && AccountFixtureProtocol.profiles == 1)
        AccountFixtureProtocol.change(directoryFailure:false)
        await account.send("password",password:"fixture old secret 123",newPassword:"fixture new secret 456",cz:false)
        precondition(!account.signedIn)
        await account.send("login",password:"fixture new secret 456",cz:false)
        precondition(account.signedIn)
        await account.send("logout-all",cz:false)
        precondition(!account.signedIn)
        AccountFixtureProtocol.change(registration:true)
        await account.send("accounts",password:"fixture new secret 456",cz:false)
        precondition(account.signedIn && account.registrationOpen && AccountFixtureProtocol.registrations == 1)
        await account.send("logout",cz:false)
        precondition(!account.signedIn)
        await account.send("login",password:"fixture new secret 456",cz:false)
        account.mode = "Jobs"
        AccountFixtureProtocol.change(revokeProfile:true)
        await account.send("me",cz:false)
        precondition(!account.signedIn && account.message.contains("expired"))
        print("MAC COMMUNITY ACCOUNT FIXTURE PASSED: directory/account isolation, registration, login, preference, password, logout-all and authenticated revocation; no actual network or GTA")
    }
}
