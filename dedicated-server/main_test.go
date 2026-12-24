package main
import("encoding/binary";"math";"net";"testing";"time";"sync/atomic";"bytes")
func sampleNative(id uint64,seq uint32,x float32)[]byte{
 b:=make([]byte,nativePacket);copy(b,nativeUp)
 binary.BigEndian.PutUint64(b[8:16],id);binary.BigEndian.PutUint32(b[16:20],seq);binary.BigEndian.PutUint32(b[20:24],math.Float32bits(x));return b
}
func TestNativePacketValidation(t *testing.T){
 b:=sampleNative(1,1,100);if !validNativePacket(b,nativeUp){t.Fatal("valid pose rejected")}
 for _,x:=range []float32{10001,float32(math.NaN()),float32(math.Inf(1))}{if validNativePacket(sampleNative(1,1,x),nativeUp){t.Fatal("invalid pose accepted")}}
 if validNativePacket(sampleNative(0,1,0),nativeUp)||validNativePacket(b[:39],nativeUp)||validNativePacket(b,nativeDown){t.Fatal("invalid frame accepted")}
 bad:=sampleNative(1,1,1);binary.BigEndian.PutUint32(bad[36:],13);if validNativePacket(bad,nativeUp){t.Fatal("unknown model accepted")}
 if !nativeNewer(0,0xffffffff)||nativeNewer(7,7)||nativeNewer(6,7){t.Fatal("sequence comparison")}
}
func TestNativeServerRelay(t *testing.T){
 c,e:=net.ListenUDP("udp4",&net.UDPAddr{IP:net.IPv4(127,0,0,1)});if e!=nil{t.Fatal(e)}
 done:=make(chan error,1);go func(){done<-nativeServe(c)}();defer func(){c.Close();<-done}()
 dial:=func()*net.UDPConn{p,e:=net.DialUDP("udp4",nil,c.LocalAddr().(*net.UDPAddr));if e!=nil{t.Fatal(e)};t.Cleanup(func(){p.Close()});return p}
 a,b:=dial(),dial()
 read:=func(p *net.UDPConn)[]byte{t.Helper();p.SetReadDeadline(time.Now().Add(time.Second));r:=make([]byte,128);n,e:=p.Read(r);if e!=nil{t.Fatal(e)};if !validNativePacket(r[:n],nativeDown){t.Fatal("bad relay")};return r[:n]}
 a.Write(sampleNative(100,1,123));r:=read(a);if binary.BigEndian.Uint64(r[8:16])!=100{t.Fatal("missing ack")}
 b.Write(sampleNative(200,1,456));ids:=map[uint64]bool{}
 for i:=0;i<2;i++{r=read(b);ids[binary.BigEndian.Uint64(r[8:16])]=true}
 if !ids[100]||!ids[200]{t.Fatal(ids)}
 time.Sleep(25*time.Millisecond);a.Write(sampleNative(100,2,321));ids=map[uint64]bool{}
 for i:=0;i<2;i++{r=read(a);ids[binary.BigEndian.Uint64(r[8:16])]=true}
 if !ids[100]||!ids[200]{t.Fatal(ids)}
 a.Write(sampleNative(100,1,999));a.SetReadDeadline(time.Now().Add(80*time.Millisecond));if _,e:=a.Read(make([]byte,128));e==nil{t.Fatal("replay accepted")}
}
func TestNativeDiscovery(t *testing.T){
 c,e:=net.ListenUDP("udp4",&net.UDPAddr{IP:net.IPv4(127,0,0,1)});if e!=nil{t.Fatal(e)};defer c.Close()
 var count atomic.Int32;count.Store(2);go nativeDiscoveryServe(c,net.IPv4(127,0,0,1),27890,&count)
 p,e:=net.DialUDP("udp4",nil,c.LocalAddr().(*net.UDPAddr));if e!=nil{t.Fatal(e)};defer p.Close()
 q:=append([]byte(ndQuery),make([]byte,16)...);p.SetDeadline(time.Now().Add(time.Second));if _,e=p.Write(q);e!=nil{t.Fatal(e)}
 b:=make([]byte,64);n,e:=p.Read(b);if e!=nil{t.Fatal(e)}
 if n!=32||string(b[:8])!=ndReply||!bytes.Equal(b[8:24],q[8:])||binary.BigEndian.Uint16(b[28:30])!=27890||b[30]!=2||b[31]!=4{t.Fatal("bad discovery reply")}
 if nativeDiscoveryReply(q[:23],net.IPv4(127,0,0,1),27890,2)!=nil{t.Fatal("truncated discovery accepted")}
 if !localIP("100.64.0.1")||localIP("100.128.0.1"){t.Fatal("CGNAT validation")}
}

func TestPassengerAuthority(t *testing.T){
 frame:=func(id,owner uint64,seat uint32)nativePeer{
  p:=nativePeer{id:id}
  copy(p.data[:],sampleNative(id,1,123))
  binary.BigEndian.PutUint32(p.data[36:40],2)
  binary.BigEndian.PutUint64(p.data[40:48],owner)
  binary.BigEndian.PutUint32(p.data[48:52],seat)
  return p
 }
 d:=frame(1,1,0);a:=frame(2,1,1);b:=frame(3,1,1)
 if !validNativePacket(d.data[:],nativeUp)||!validNativePacket(a.data[:],nativeUp){t.Fatal("valid driver/passenger rejected")}
 peers:=map[string]nativePeer{"driver":d}
 acceptPassenger(&a,peers)
 if _,_,seat:=vehicle(a.data[:]);seat!=1{t.Fatal("valid seat denied")}
 peers["a"]=a;acceptPassenger(&b,peers)
 if car,owner,seat:=vehicle(b.data[:]);car!=0||owner!=0||seat!=0{t.Fatal("duplicate seat accepted")}
 delete(peers,"driver");acceptPassenger(&a,peers)
 if car,_,_:=vehicle(a.data[:]);car!=0{t.Fatal("missing driver accepted")}
 bad:=frame(3,1,0)
 if validNativePacket(bad.data[:],nativeUp){t.Fatal("invalid owner accepted")}
}
