// SPDX-License-Identifier: GPL-3.0-only
// Compiled with exactly the Foundation-only MacDashboardPolicy source.
import Foundation

@main struct PolicyTests {
    static func main() {
        for ip in ["10.1.2.3","127.0.0.1","172.16.0.1","172.31.255.255","192.168.1.1","169.254.1.1","100.64.2.1","100.127.0.1"] {
            precondition(MacDashboardPolicy.privateIPv4(ip),ip)
        }
        for ip in ["8.8.8.8","144.24.204.196","172.15.1.1","172.32.0.1","100.63.0.1","100.128.0.1","192.168.001.1",
                   " 10.1.2.3","10.1.2.3 ","10.1.2","10.1.2.256","::1","localhost","10..2.3","10.1.2.+3","0.0.0.0"] {
            precondition(!MacDashboardPolicy.privateIPv4(ip),ip)
        }
        for port in ["1024","27890","65535"] { precondition(MacDashboardPolicy.port(port) != nil) }
        for port in ["0","1023","65536","+27890"," 27890","027890","-1",""] { precondition(MacDashboardPolicy.port(port) == nil) }
        precondition(MacDashboardPolicy.interface("100.64.0.1"))
        precondition(!MacDashboardPolicy.interface("127.0.0.1") && !MacDashboardPolicy.interface("169.254.1.1"))
        precondition(MacDashboardPolicy.server(ip:"192.168.0.1",port:27890,players:4,cap:4,ping:18))
        precondition(!MacDashboardPolicy.server(ip:"192.168.0.1",port:27890,players:5,cap:4,ping:18))
        precondition(!MacDashboardPolicy.server(ip:"192.168.0.1",port:27890,players:1,cap:4,ping:-1))
        func join(busy:Bool=false, running:Bool=false, installed:Bool=true, current:Bool=true, game:String="fixture",
                  host:String="10.0.0.1", port:String="27890", nick:Bool=true, iface:Bool=true,
                  stale:Bool=false, own:String="", phase:MacHostPhase = .idle) -> MacJoinBlock? {
            MacDashboardPolicy.joinBlock(busy:busy,gameRunning:running,installed:installed,current:current,
                game:game,host:host,port:port,nicknameValid:nick,interfaceReady:iface,stale:stale,hostedEndpoint:own,phase:phase)
        }
        precondition(join() == nil)
        precondition(join(busy:true) == .busy)
        precondition(join(running:true) == .gameRunning)
        precondition(join(installed:false) == .setupRequired && join(game:"") == .setupRequired)
        precondition(join(current:false) == .outdated)
        precondition(join(host:"8.8.8.8") == .invalidEndpoint && join(port:"9") == .invalidEndpoint)
        precondition(join(nick:false) == .invalidNickname)
        precondition(join(iface:false) == .interfaceRequired)
        precondition(join(stale:true) == .staleSelection)
        precondition(join(own:"10.0.0.1:27890",phase:.verifying) == .hostNotReady)
        precondition(join(own:"10.0.0.1:27890",phase:.unverified) == .hostNotReady)
        precondition(join(own:"10.0.0.1:27890",phase:.stopping) == .hostNotReady)
        precondition(join(own:"10.0.0.1:27890",phase:.verified) == nil)
        precondition(join(own:"10.0.0.2:27890",phase:.verifying) == nil)
        func host(busy:Bool=false,game:Bool=false,running:Bool=false,iface:Bool=true,bind:String="10.0.0.1",port:String="27890",phase:MacHostPhase = .idle)->Bool {
            MacDashboardPolicy.canHost(busy:busy,gameRunning:game,running:running,interfaceReady:iface,bind:bind,port:port,phase:phase)
        }
        precondition(MacDashboardPolicy.lanName("Friends-LAN_2"))
        let wire = #"[{"ip":"10.0.0.2","port":27890,"players":1,"cap":4,"pingMs":18,"name":"Friends LAN"},{"ip":"10.0.0.3","port":27890,"players":2,"cap":4,"pingMs":20},{"ip":"10.0.0.4","port":27890,"players":0,"cap":4,"pingMs":12,"name":"unsafe/name"}]"#
        let rows = try! JSONDecoder().decode([LANServer].self,from:Data(wire.utf8))
        precondition(rows.count==3 && rows[0].advertisedName=="Friends LAN" && rows[1].advertisedName==nil && rows[2].advertisedName==nil)

        for bad in ["", " leading", "trailing-", "bad/name", "bad\nname", "Příliš", String(repeating:"a",count:33)] { precondition(!MacDashboardPolicy.lanName(bad)) }
        precondition(host())
        precondition(!host(busy:true) && !host(game:true) && !host(running:true) && !host(iface:false))
        precondition(!host(bind:"127.0.0.1") && !host(port:"1023") && !host(port:"27891") && !host(phase:.stopping))
        print("PASS exact Mac LAN UI policy: private endpoints, discovery rows, join prerequisites, stale selection, host state")
    }
}
