package main
import("net";"testing";"time";"sync/atomic";"bytes")
func TestDiscoverResponse(t *testing.T){
 q:=append([]byte(ndQuery),bytes.Repeat([]byte{9},16)...)
 b:=nativeDiscoveryReply(q,net.IPv4(192,168,1,73),27890,2)
 s,ok:=parseDiscovered(b,q,net.IPv4(192,168,1,73),12*time.Millisecond)
 if !ok||s.IP!="192.168.1.73"||s.Port!=27890||s.Players!=2||s.Cap!=4||s.PingMS!=12{t.Fatal(s,ok)}
 b[8]^=1;if _,ok:=parseDiscovered(b,q,net.IPv4(192,168,1,73),0);ok{t.Fatal("nonce mismatch accepted")}
 b=nativeDiscoveryReply(q,net.IPv4(127,0,0,1),27890,1)
 if _,ok:=parseDiscovered(b,q,net.IPv4(192,168,1,73),0);ok{t.Fatal("remote loopback accepted")}
}
func TestDirectDiscovery(t *testing.T){
 c,e:=net.ListenUDP("udp4",&net.UDPAddr{IP:net.IPv4(127,0,0,1)});if e!=nil{t.Fatal(e)};defer c.Close()
 var count atomic.Int32;count.Store(1);go nativeDiscoveryServe(c,net.IPv4(127,0,0,1),27890,&count)
 // Direct discovery must work without broadcasting or adding a public address.
 p,e:=net.DialUDP("udp4",nil,c.LocalAddr().(*net.UDPAddr));if e!=nil{t.Fatal(e)};defer p.Close()
 q:=append([]byte(ndQuery),bytes.Repeat([]byte{7},16)...);p.SetDeadline(time.Now().Add(time.Second));p.Write(q)
 b:=make([]byte,64);n,e:=p.Read(b);if e!=nil{t.Fatal(e)}
 if s,ok:=parseDiscovered(b[:n],q,net.IPv4(127,0,0,1),0);!ok||s.Players!=1{t.Fatal(s,ok)}
}
