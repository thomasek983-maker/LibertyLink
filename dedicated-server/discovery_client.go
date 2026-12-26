// SPDX-License-Identifier: GPL-3.0-only
package main
import (
 "bytes"
 "encoding/binary"
 "flag"
 "fmt"
 "net"
 "os"
 "sort"
 "time"
)
type InterfaceAddress struct {
 Name string `json:"name"`
 IP string `json:"ip"`
}
type DiscoveredServer struct {
 IP string `json:"ip"`
 Port int `json:"port"`
 Players int `json:"players"`
 Cap int `json:"cap"`
 PingMS int64 `json:"pingMs"`
 Name string `json:"name,omitempty"`
}
func interfaceAddresses()([]InterfaceAddress,[]net.IP){
 addresses:=[]InterfaceAddress{}
 targets:=[]net.IP{net.IPv4bcast,net.IPv4(127,0,0,1)}
 interfaces,_:=net.Interfaces()
 for _,i:=range interfaces{
  if i.Flags&net.FlagUp==0||i.Flags&net.FlagLoopback!=0{continue}
  addrs,_:=i.Addrs()
  for _,a:=range addrs{
   n,ok:=a.(*net.IPNet);if !ok{continue}
   ip:=n.IP.To4();if ip==nil||!localIP(ip.String())||ip.IsLoopback()||ip.IsLinkLocalUnicast(){continue}
   addresses=append(addresses,InterfaceAddress{i.Name,ip.String()})
   ones,bits:=n.Mask.Size()
   if i.Flags&net.FlagBroadcast!=0&&bits==32&&ones>0&&ones<31{
    broadcast:=make(net.IP,4)
    for j:=0;j<4;j++{broadcast[j]=ip[j]|^n.Mask[j]}
    targets=append(targets,broadcast)
   }
  }
 }
 sort.SliceStable(addresses,func(i,j int)bool{
  a,b:=net.ParseIP(addresses[i].IP).To4(),net.ParseIP(addresses[j].IP).To4()
  rank:=func(ip net.IP)int{if ip[0]==192&&ip[1]==168{return 0};if ip[0]==10||ip[0]==172{return 1};if ip[0]==100{return 2};return 3}
  return rank(a)<rank(b)
 })
 // Keep loopback as a discovery target, never as a selectable Host LAN interface.
 return addresses,targets
}
func parseDiscovered(b,q []byte,peer net.IP,elapsed time.Duration)(DiscoveredServer,bool){
 var out DiscoveredServer
 if len(b)!=32||len(q)!=24||string(b[:8])!=ndReply||string(q[:8])!=ndQuery||!bytes.Equal(b[8:24],q[8:24]){return out,false}
 return parseDiscoveryEndpoint(b,peer,elapsed)
}
func parseDiscoveryEndpoint(b []byte,peer net.IP,elapsed time.Duration)(DiscoveredServer,bool){
 var out DiscoveredServer
 if len(b)<32{return out,false}
 ip:=net.IP(b[24:28]);port:=int(binary.BigEndian.Uint16(b[28:30]))
 if !localIP(ip.String())||!localIP(peer.String())||port<1024||int(b[31])!=nativeCap||b[30]>b[31]{return out,false}
 // Prefer the actual sender's address. A server may respond through a
 // different interface than the address on which its game socket listens.
 // The advertised endpoint is authoritative; loopback may never be advertised remotely.
 if ip.IsLoopback()&&!peer.IsLoopback(){return out,false}
 return DiscoveredServer{IP:ip.String(),Port:port,Players:int(b[30]),Cap:int(b[31]),PingMS:elapsed.Milliseconds()},true
}
func discover(args []string)error{
 fs:=flag.NewFlagSet("discover",flag.ContinueOnError)
 target:=fs.String("target","","optional private IPv4 to probe (including virtual LAN)")
 port:=fs.Int("discovery-port",nativeDiscoveryPort,"discovery UDP port")
 timeout:=fs.Int("timeout-ms",1300,"scan deadline")
 if e:=fs.Parse(args);e!=nil{return e}
 if *port<1024||*port>65535||*timeout<100||*timeout>5000{return fmt.Errorf("invalid discovery parameters")}
 _,targets:=interfaceAddresses()
 if *target!=""{if !localIP(*target){return fmt.Errorf("target must be private IPv4")};targets=append(targets,net.ParseIP(*target).To4())}
 c,e:=net.ListenUDP("udp4",&net.UDPAddr{IP:net.IPv4zero});if e!=nil{return e};defer c.Close()
 return scanDiscovered(c,targets,*port,time.Duration(*timeout)*time.Millisecond,os.Stdout)
}
