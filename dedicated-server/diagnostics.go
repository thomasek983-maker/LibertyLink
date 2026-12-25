// SPDX-License-Identifier: GPL-3.0-only
package main

import (
 "crypto/rand"
 "encoding/json"
 "flag"
 "fmt"
 "net"
 "os"
 "time"
)

type PortDiagnostic struct {
 OK bool `json:"ok"`
 LatencyMS int64 `json:"latencyMs"`
 Error string `json:"error,omitempty"`
}
type NetworkDiagnostic struct {
 Protocol string `json:"protocol"`
 GamePort PortDiagnostic `json:"gamePort"`
 DiscoveryPort PortDiagnostic `json:"discoveryPort"`
 Success bool `json:"success"`
 Recommendations []string `json:"recommendations,omitempty"`
}

func probeGamePort(target string, port, timeoutMS int) PortDiagnostic {
 c,err:=net.DialUDP("udp4",nil,&net.UDPAddr{IP:net.ParseIP(target).To4(),Port:port})
 if err!=nil{return PortDiagnostic{Error:"Could not create UDP socket: "+err.Error()}}
 defer c.Close()
 q:=make([]byte,24);copy(q,"LLN3PING")
 if _,err=rand.Read(q[8:]);err!=nil{return PortDiagnostic{Error:"Could not create handshake nonce"}}
 started:=time.Now()
 _=c.SetDeadline(started.Add(time.Duration(timeoutMS)*time.Millisecond))
 if _,err=c.Write(q);err!=nil{return PortDiagnostic{Error:"UDP 27890 send failed: "+err.Error()}}
 b:=make([]byte,64);n,err:=c.Read(b)
 elapsed:=time.Since(started).Milliseconds()
 if err!=nil{return PortDiagnostic{LatencyMS:elapsed,Error:"No UDP 27890 handshake response. Check that the host is running and its firewall allows UDP 27890."}}
 if n!=24||string(b[:8])!="LLN3PONG"||string(b[8:24])!=string(q[8:24]){
  return PortDiagnostic{LatencyMS:elapsed,Error:"The game port answered with an invalid or incompatible LLN3 handshake."}
 }
 return PortDiagnostic{OK:true,LatencyMS:elapsed}
}

func probeDiscoveryPort(target string, gamePort, discoveryPort, timeoutMS int) PortDiagnostic {
 c,err:=net.ListenUDP("udp4",&net.UDPAddr{IP:net.IPv4zero})
 if err!=nil{return PortDiagnostic{Error:"Could not create discovery UDP socket: "+err.Error()}}
 defer c.Close()
 q:=make([]byte,24);copy(q,ndQuery)
 if _,err=rand.Read(q[8:]);err!=nil{return PortDiagnostic{Error:"Could not create discovery nonce"}}
 started:=time.Now()
 _=c.SetDeadline(started.Add(time.Duration(timeoutMS)*time.Millisecond))
 if _,err=c.WriteToUDP(q,&net.UDPAddr{IP:net.ParseIP(target).To4(),Port:discoveryPort});err!=nil{
  return PortDiagnostic{Error:"UDP discovery request failed: "+err.Error()}
 }
 b:=make([]byte,128);n,peer,err:=c.ReadFromUDP(b)
 elapsed:=time.Since(started).Milliseconds()
 if err!=nil{return PortDiagnostic{LatencyMS:elapsed,Error:"No UDP 27891 discovery response. Allow UDP 27891 through the host firewall and check that LAN discovery is enabled."}}
 s,ok:=parseDiscovered(b[:n],q,peer.IP,time.Since(started))
 if !ok{return PortDiagnostic{LatencyMS:elapsed,Error:"Discovery response is invalid or uses an incompatible protocol. Both players need the same LibertyLink protocol."}}
 if s.Port!=gamePort{return PortDiagnostic{LatencyMS:elapsed,Error:fmt.Sprintf("Discovery advertises game port %d, but the selected server uses %d.",s.Port,gamePort)}}
 return PortDiagnostic{OK:true,LatencyMS:elapsed}
}

func diagnose(args []string) error {
 fs:=flag.NewFlagSet("diagnose",flag.ContinueOnError)
 target:=fs.String("target","","private IPv4 address of the selected host")
 port:=fs.Int("port",nativePort,"game UDP port")
 discovery:=fs.Int("discovery-port",nativeDiscoveryPort,"discovery UDP port")
 timeout:=fs.Int("timeout-ms",1200,"timeout for each handshake")
 if err:=fs.Parse(args);err!=nil{return err}
 if !localIP(*target)||*port<1024||*port>65535||*discovery<1024||*discovery>65535||*port==*discovery||*timeout<100||*timeout>5000{
  return fmt.Errorf("invalid diagnose arguments: use a private IPv4, distinct UDP ports 1024-65535 and timeout 100-5000 ms")
 }
 report:=NetworkDiagnostic{Protocol:"LLN3"}
 report.GamePort=probeGamePort(*target,*port,*timeout)
 report.DiscoveryPort=probeDiscoveryPort(*target,*port,*discovery,*timeout)
 report.Success=report.GamePort.OK&&report.DiscoveryPort.OK
 if !report.GamePort.OK{report.Recommendations=append(report.Recommendations,"Start the LibertyLink host and allow inbound UDP 27890 in the host firewall.")}
 if !report.DiscoveryPort.OK{report.Recommendations=append(report.Recommendations,"Allow UDP 27891 in the host firewall; this is separate from the game port.")}
 return json.NewEncoder(os.Stdout).Encode(report)
}
