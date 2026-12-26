package main
import("encoding/binary";"errors";"math";"net";"testing";"time";"sync/atomic";"bytes")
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
func TestNativeServerRelay(t *testing.T) {
	relay, err := net.ListenUDP("udp4", &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1)})
	if err != nil {
		t.Fatal(err)
	}
	done := make(chan error, 1)
	go func() { done <- nativeServe(relay) }()
	t.Cleanup(func() {
		relay.Close()
		if err := <-done; !errors.Is(err, net.ErrClosed) {
			t.Errorf("relay shutdown: %v", err)
		}
	})
	dial := func() *net.UDPConn {
		conn, err := net.DialUDP("udp4", nil, relay.LocalAddr().(*net.UDPAddr))
		if err != nil {
			t.Fatal(err)
		}
		t.Cleanup(func() { conn.Close() })
		return conn
	}
	a, b := dial(), dial()
	const aID, bID = 100, 200
	send := func(conn *net.UDPConn, packet []byte) {
		t.Helper()
		if _, err := conn.Write(packet); err != nil {
			t.Fatal(err)
		}
	}
	read := func(conn *net.UDPConn) []byte {
		t.Helper()
		var buf [1200]byte
		n, err := conn.Read(buf[:])
		if err != nil {
			t.Fatal(err)
		}
		return buf[:n]
	}
	deadline := func(conn *net.UDPConn) {
		t.Helper()
		if err := conn.SetReadDeadline(time.Now().Add(2 * time.Second)); err != nil {
			t.Fatal(err)
		}
	}
	receive := func(conn *net.UDPConn, recipient uint64, wantPoses map[uint64]uint32, wantRecords map[uint64]float32) map[uint64]WorldEntity {
		t.Helper()
		deadline(conn)
		seenPoses := make(map[uint64]uint32)
		newest := make(map[uint64]WorldEntity)
		var newestSeq uint32
		snapshots := 0
		for {
			packet := read(conn)
			if validNativePacket(packet, nativeDown) {
				id := binary.BigEndian.Uint64(packet[8:16])
				seq := binary.BigEndian.Uint32(packet[16:20])
				_, duplicate := seenPoses[id]
				if want, ok := wantPoses[id]; !ok || seq != want || duplicate {
					t.Fatalf("unexpected pose for peer %d at sequence %d", id, seq)
				}
				seenPoses[id] = seq
			} else {
				if len(packet) < worldHeaderSize || string(packet[:8]) != worldSnapshotMagic || binary.BigEndian.Uint64(packet[8:16]) != recipient {
					t.Fatalf("unexpected relay datagram (%d bytes)", len(packet))
				}
				count := int(binary.BigEndian.Uint16(packet[20:22]))
				if count > worldMaxRecords || len(packet) != worldHeaderSize+count*worldRecordSize ||
					binary.BigEndian.Uint16(packet[22:24]) != 0 || binary.BigEndian.Uint16(packet[24:26]) != 1 {
					t.Fatal("invalid single-chunk snapshot")
				}
				records := make(map[uint64]WorldEntity, count)
				for j := 0; j < count; j++ {
					offset := worldHeaderSize + j*worldRecordSize
					rec, ok := decodeWorldRecord(packet[offset : offset+worldRecordSize])
					if !ok { t.Fatal("invalid snapshot record") }
					records[rec.ID] = rec
				}
				seq := binary.BigEndian.Uint32(packet[16:20])
				if snapshots == 0 || nativeNewer(seq, newestSeq) { newest, newestSeq = records, seq }
				snapshots++
			}
			if snapshots > 0 && len(seenPoses) == len(wantPoses) {
				matches := true
				for id, x := range wantRecords { if e, ok := newest[id]; !ok || e.X != x { matches = false; break } }
				if matches { return newest }
			}
		}
	}
	checkPosition := func(records map[uint64]WorldEntity, id uint64, want float32) {
		t.Helper()
		if entity, ok := records[id]; !ok || entity.X != want {
			t.Fatalf("world entity %d: got %+v, want position %v", id, entity, want)
		}
	}

	send(a, sampleNative(aID, 1, 10))
	receive(a, aID, map[uint64]uint32{aID: 1}, nil)
	send(b, sampleNative(bID, 1, 15))
	receive(b, bID, map[uint64]uint32{aID: 1, bID: 1}, nil)
	receive(a, aID, nil, nil)

	entityA := WorldEntity{ID: aID, Owner: aID, Kind: worldPlayer, Op: worldSpawn, Model: 1, X: 10}
	entityB := WorldEntity{ID: bID, Owner: bID, Kind: worldPlayer, Op: worldSpawn, Model: 2, X: 15}
	send(a, sampleWorldUp(aID, 10, 0, 1, entityA))
	checkPosition(receive(a, aID, nil, map[uint64]float32{aID:10}), aID, 10)
	checkPosition(receive(b, bID, nil, map[uint64]float32{aID:10}), aID, 10)

	// The relay limits pose updates from each peer to one per 15 ms.
	time.Sleep(25 * time.Millisecond)
	sent := make(chan error, 1)
	go func() {
		_, err := b.Write(sampleWorldUp(bID, 20, 0, 1, entityB))
		sent <- err
	}()
	send(a, sampleNative(aID, 2, 11))
	if err := <-sent; err != nil {
		t.Fatal(err)
	}
	poses := map[uint64]uint32{aID: 2, bID: 1}
	for _, state := range []map[uint64]WorldEntity{receive(a, aID, poses, map[uint64]float32{aID:10,bID:15}), receive(b, bID, nil, map[uint64]float32{aID:10,bID:15})} {
		checkPosition(state, aID, 10)
		checkPosition(state, bID, 15)
	}

	// A malformed higher sequence must neither affect the world nor advance
	// its sequence. The preceding LLN3 pose must not allow an older LLW1 update.
	entityA.Op = worldUpdate
	entityA.X = 30
	send(a, sampleWorldUp(aID, 100, 0, 0, entityA))
	send(a, sampleWorldUp(aID, 9, 0, 1, entityA))
	time.Sleep(25 * time.Millisecond)
	send(a, sampleNative(aID, 1, 999))
	ping := append([]byte("LLN3PING"), []byte("0123456789abcdef")...)
	send(a, ping)
	deadline(a)
	for {
		reply := read(a)
		if bytes.Equal(reply, append([]byte("LLN3PONG"), ping[8:]...)) { break }
		if len(reply) < worldHeaderSize || string(reply[:8]) != worldSnapshotMagic {
			t.Fatalf("relay replied to malformed or stale data (%d bytes)", len(reply))
		}
		for offset:=worldHeaderSize; offset+worldRecordSize<=len(reply); offset+=worldRecordSize {
			record,ok:=decodeWorldRecord(reply[offset:offset+worldRecordSize])
			if !ok || (record.ID==aID && record.X!=10) { t.Fatal("malformed world update changed state") }
		}
	}

	entityA.X = 12
	send(a, sampleWorldUp(aID, 11, 0, 1, entityA))
	checkPosition(receive(a, aID, nil, map[uint64]float32{aID:12}), aID, 12)
	checkPosition(receive(b, bID, nil, map[uint64]float32{aID:12}), aID, 12)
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

func TestNicknamePacketAndAuthority(t *testing.T) {
 now:=time.Now()
 peers:=map[string]nativePeer{"a":{id:7,seen:now},"b":{id:8,seen:now}}
 frame:=nicknamePacket(7,"Martin-7","LLP1NAMU")
 if len(frame)!=nicknamePacketSize{t.Fatal("valid nickname not encoded")}
 if id,name,ok:=parseNickname(frame,"LLP1NAMU");!ok||id!=7||name!="Martin-7"{t.Fatal("nickname roundtrip failed")}
 if applyNickname(peers,"b",frame,now){t.Fatal("foreign nickname accepted")}
 if applyNickname(peers,"unknown",frame,now){t.Fatal("unregistered endpoint accepted")}
 if !applyNickname(peers,"a",frame,now)||peers["a"].nickname!="Martin-7"{t.Fatal("owner nickname rejected")}
 if applyNickname(peers,"a",nicknamePacket(7,"new","LLP1NAMU"),now){t.Fatal("rate limit missing")}
 if !applyNickname(peers,"a",nicknamePacket(7,"new","LLP1NAMU"),now.Add(time.Second)){t.Fatal("valid periodic update rejected")}
 if applyNickname(peers,"a",frame,now.Add(4*time.Second)){t.Fatal("expired peer accepted")}
 for _,bad:=range []string{"~r~", "a\n", " trailing ", "1234567890123456789012345"}{
  if validNickname(bad)||nicknamePacket(7,bad,"LLP1NAMU")!=nil{t.Fatalf("invalid nickname accepted: %q",bad)}
 }
 invalid:=append([]byte(nil),frame...);invalid[40]=1
 if _,_,ok:=parseNickname(invalid,"LLP1NAMU");ok{t.Fatal("nonzero padding accepted")}
 if _,_,ok:=parseNickname(frame[:len(frame)-1],"LLP1NAMU");ok{t.Fatal("short packet accepted")}
 if _,name,ok:=parseNickname(nicknamePacket(7,"","LLP1NAMU"),"LLP1NAMU");!ok||name!=""{t.Fatal("blank nickname fallback rejected")}
}

func TestHostStoryAuthority(t *testing.T){
 now:=time.Now();hostIP:=net.IPv4(192,168,0,10)
 local:=nativePeer{id:1,address:&net.UDPAddr{IP:hostIP},seen:now}
 remote:=nativePeer{id:2,address:&net.UDPAddr{IP:net.IPv4(192,168,0,11)},seen:now}
 var h storyHost
 if updateStoryHost(&h,hostIP,remote,2,true,now){t.Fatal("remote client elected itself host")}
 if !updateStoryHost(&h,hostIP,local,1,false,now)||h.id!=1||h.active||h.epoch!=1{t.Fatal("host state rejected")}
 if updateStoryHost(&h,hostIP,local,1,true,now){t.Fatal("rate limit missing")}
 if !updateStoryHost(&h,hostIP,local,1,true,now.Add(time.Second))||!h.active||h.epoch!=2{t.Fatal("mission edge lost")}
 if updateStoryHost(&h,hostIP,local,99,false,now.Add(time.Second)){t.Fatal("foreign ID accepted")}
 packet:=storyStatePacket(h)
 if string(packet[:8])!="LLS1DN00"||binary.BigEndian.Uint64(packet[8:16])!=1||binary.BigEndian.Uint32(packet[16:20])!=2||packet[20]!=1{t.Fatal("bad host snapshot")}
 up:=make([]byte,storyPacketSize);copy(up,"LLS1UP00");binary.BigEndian.PutUint64(up[8:16],1);up[16]=1
 if id,active,ok:=parseStoryUp(up);!ok||id!=1||!active{t.Fatal("story sample rejected")}
 up[23]=1;if _,_,ok:=parseStoryUp(up);ok{t.Fatal("invalid reserved field accepted")}
}

func TestHostStoryExpirationAndReplacement(t *testing.T) {
 now := time.Now()
 local := net.IPv4(127, 0, 0, 1)
 first := nativePeer{id:1, address:&net.UDPAddr{IP:local, Port:30001}, seen:now}
 peers := map[string]nativePeer{first.address.String():first}
 var host storyHost
 if !updateStoryHost(&host,local,first,first.id,true,now) {
  t.Fatal("host sample rejected")
 }
 expireStoryHost(&host,peers,now.Add(time.Second))
 if host.id!=first.id || host.epoch!=1 { t.Fatal("live host was expired") }
 delete(peers,first.address.String())
 expireStoryHost(&host,peers,now.Add(2*time.Second))
 if host.id!=0 || host.active || host.epoch!=2 { t.Fatal("missing versioned host removal") }
 expireStoryHost(&host,peers,now.Add(3*time.Second))
 if host.epoch!=2 { t.Fatal("repeated expiration advanced the epoch") }

 replacement := nativePeer{id:2, address:first.address, seen:now.Add(3*time.Second)}
 peers[first.address.String()] = replacement
 if !updateStoryHost(&host,local,replacement,replacement.id,false,replacement.seen) ||
  host.id!=replacement.id || host.active || host.epoch!=3 {
  t.Fatal("replacement host was not assigned a newer epoch")
 }
 expireStoryHost(&host,peers,replacement.seen.Add(nativeTTL+time.Millisecond))
 if host.id!=0 || host.epoch!=4 { t.Fatal("an expired story heartbeat remained active") }
}

func TestHostWaypointAuthority(t *testing.T){
 now:=time.Now();host:=storyHost{id:1,seen:now};p:=nativePeer{id:1,seen:now}
 var w hostWaypoint;in:=hostWaypoint{id:1,seq:1,present:true,x:10,y:20,z:30}
 decoded,ok:=parseWaypoint(waypointPacket(in,"LLS2UP00"),"LLS2UP00");if !ok||decoded!=in{t.Fatal("waypoint codec")}
 if applyHostWaypoint(&w,in,host,nativePeer{id:2,seen:now},now){t.Fatal("guest waypoint accepted")}
 if !applyHostWaypoint(&w,in,host,p,now)||!w.present{t.Fatal("host waypoint rejected")}
 if applyHostWaypoint(&w,in,host,p,now.Add(time.Second)){t.Fatal("replay accepted")}
 clear:=hostWaypoint{id:1,seq:2}
 if !applyHostWaypoint(&w,clear,host,p,now.Add(time.Second))||w.present{t.Fatal("waypoint removal lost")}
 invalid:=in;invalid.x=float32(math.NaN());if _,ok:=parseWaypoint(waypointPacket(invalid,"LLS2UP00"),"LLS2UP00");ok{t.Fatal("NaN accepted")}
 flag:=waypointPacket(in,"LLS2UP00");flag[21]=1;if _,ok:=parseWaypoint(flag,"LLS2UP00");ok{t.Fatal("reserved bytes accepted")}
}

func TestSequencedStoryUplinkRejectsReorderingAndLegacyDowngrade(t *testing.T) {
 now:=time.Now()
 local:=net.IPv4(192,168,1,1)
 p:=nativePeer{id:1,address:&net.UDPAddr{IP:local,Port:12345},seen:now}
 var host storyHost
 if !applyStorySample(&host,local,&p,1,false,0,false,now){t.Fatal("legacy fallback must work")}
 if !applyStorySample(&host,local,&p,1,true,10,true,now.Add(time.Millisecond)){t.Fatal("first sequenced sample must supersede racing legacy")}
 if host.epoch!=2||!host.active||p.storySeq!=10||!p.storySeqSeen{t.Fatal("sequenced host state not recorded")}
 if applyStorySample(&host,local,&p,1,false,9,true,now.Add(time.Second))||applyStorySample(&host,local,&p,1,false,10,true,now.Add(time.Second)){t.Fatal("old/duplicate sample accepted")}
 if applyStorySample(&host,local,&p,1,false,0,false,now.Add(time.Second)){t.Fatal("legacy downgrade accepted")}
 if !applyStorySample(&host,local,&p,1,false,11,true,now.Add(time.Second))||host.active||host.epoch!=3{t.Fatal("new mission edge lost")}
 if applyStorySample(&host,local,&p,1,true,12,true,now.Add(time.Second+time.Millisecond)){t.Fatal("rate limit missing")}
 if applyStorySample(&host,local,&p,1,false,12,true,now.Add(time.Second+30*time.Millisecond)){t.Fatal("ordinary heartbeat rate limit missing")}
 p.seen=now.Add(5*time.Second);peers:=map[string]nativePeer{p.address.String():p}
 expireStoryHost(&host,peers,p.seen)
 if host.id!=0||host.epoch!=4{t.Fatal("expired state not cleared")}
 if applyStorySample(&host,local,&p,1,true,10,true,p.seen)||host.id!=0{t.Fatal("expired state revived by stale sequence")}
 if !applyStorySample(&host,local,&p,1,true,12,true,p.seen)||host.id!=1||host.epoch!=5{t.Fatal("fresh state after expiry rejected")}
 remote:=nativePeer{id:2,address:&net.UDPAddr{IP:net.IPv4(192,168,1,2),Port:12345},seen:p.seen}
 if applyStorySample(&host,local,&remote,2,false,99,true,p.seen){t.Fatal("remote elected itself host")}
 p.storySeq=0xffffffff;p.storySeqReceived=p.seen.Add(-time.Second)
 if !applyStorySample(&host,local,&p,1,false,0,true,p.seen)||host.active{t.Fatal("sequence wrap rejected")}
 if applyStorySample(&host,local,&p,1,true,0xffffffff,true,p.seen.Add(time.Second)){t.Fatal("pre-wrap sequence accepted")}
}
func TestSequencedStoryUplinkFormat(t *testing.T) {
 b:=make([]byte,storyPacketSize);copy(b,"LLS1UP01");binary.BigEndian.PutUint64(b[8:16],2);b[16]=1;binary.BigEndian.PutUint32(b[17:21],0x12345678)
 if id,active,seq,ok:=parseStorySequencedUp(b);!ok||id!=2||!active||seq!=0x12345678{t.Fatal("valid sequenced story rejected")}
 if _,_,ok:=parseStoryUp(b);ok{t.Fatal("sequenced magic interpreted as legacy")}
 b[23]=1;if _,_,_,ok:=parseStorySequencedUp(b);ok{t.Fatal("reserved field accepted")}
 b[23]=0;b[16]=2;if _,_,_,ok:=parseStorySequencedUp(b);ok{t.Fatal("invalid active accepted")}
 b[16]=1;clear(b[8:16]);if _,_,_,ok:=parseStorySequencedUp(b);ok{t.Fatal("zero ID accepted")}
}

func TestSequencedStoryRelayRoundTrip(t *testing.T) {
 relay,err:=net.ListenUDP("udp4",&net.UDPAddr{IP:net.IPv4(127,0,0,1)})
 if err!=nil{t.Fatal(err)}
 done:=make(chan error,1);go func(){done<-nativeServe(relay)}()
 t.Cleanup(func(){relay.Close();if e:=<-done;!errors.Is(e,net.ErrClosed){t.Errorf("relay shutdown: %v",e)}})
 conn,err:=net.DialUDP("udp4",nil,relay.LocalAddr().(*net.UDPAddr));if err!=nil{t.Fatal(err)}
 defer conn.Close()
 const id=101
 if _,e:=conn.Write(sampleNative(id,1,1));e!=nil{t.Fatal(e)}
 if e:=conn.SetReadDeadline(time.Now().Add(2*time.Second));e!=nil{t.Fatal(e)}
 var buf [1200]byte
 for {
  n,e:=conn.Read(buf[:]);if e!=nil{t.Fatal(e)}
  if validNativePacket(buf[:n],nativeDown){break}
 }
 transmit:=func(magic string,seq uint32,active bool,wantEpoch uint32,wantActive bool){
  t.Helper();b:=make([]byte,storyPacketSize);copy(b,magic);binary.BigEndian.PutUint64(b[8:16],id);if active{b[16]=1};binary.BigEndian.PutUint32(b[17:21],seq)
  if _,e:=conn.Write(b);e!=nil{t.Fatal(e)};if e:=conn.SetReadDeadline(time.Now().Add(2*time.Second));e!=nil{t.Fatal(e)}
  for {
   n,e:=conn.Read(buf[:]);if e!=nil{t.Fatal(e)}
   if n!=storyPacketSize||string(buf[:8])!="LLS1DN00"{continue}
   if binary.BigEndian.Uint64(buf[8:16])!=id||binary.BigEndian.Uint32(buf[16:20])!=wantEpoch||(buf[20]==1)!=wantActive{t.Fatalf("unexpected host state %x",buf[:n])}
   return
  }
 }
 transmit("LLS1UP00",0,false,1,false)
 transmit("LLS1UP01",7,true,2,true)
 transmit("LLS1UP00",0,false,2,true)
 transmit("LLS1UP01",6,false,2,true)
 time.Sleep(260*time.Millisecond)
 transmit("LLS1UP01",8,false,3,false)
 transmit("LLS1UP01",7,true,3,false)
 // A real transition can occur before the ordinary heartbeat interval.
 time.Sleep(30*time.Millisecond)
 transmit("LLS1UP01",9,true,4,true)
 transmit("LLS1UP01",8,false,4,true)
}

func TestObservedMissionCandidateAuthorityAndLifetime(t *testing.T) {
 now:=time.Now();addr:=&net.UDPAddr{IP:net.IPv4(127,0,0,1),Port:12345}
 p:=nativePeer{id:1,address:addr,seen:now}
 h:=storyHost{id:1,epoch:2,active:true,seen:now,endpoint:addr.String()}
 var m hostMissionCandidate
 if !applyMissionCandidate(&m,h,p,missionCandidateSample{1,2,7,2},now)||m.candidate!=2||m.revision!=1{t.Fatal("host observation rejected")}
 guest:=nativePeer{id:2,address:&net.UDPAddr{IP:net.IPv4(127,0,0,1),Port:23456},seen:now}
 if applyMissionCandidate(&m,h,guest,missionCandidateSample{2,2,8,3},now.Add(time.Second)){t.Fatal("guest overwrote candidate")}
 if applyMissionCandidate(&m,h,p,missionCandidateSample{1,1,8,3},now.Add(time.Second))||applyMissionCandidate(&m,h,p,missionCandidateSample{1,2,6,3},now.Add(time.Second)){t.Fatal("stale epoch/sequence accepted")}
 syncMissionCandidate(&m,h,now.Add(nativeTTL+time.Millisecond))
 if m.candidate!=0||m.revision!=2||!m.sequenceSeen{t.Fatal("candidate expiration must preserve uplink watermark")}
 p.seen=now.Add(4*time.Second);h.seen=p.seen
 if applyMissionCandidate(&m,h,p,missionCandidateSample{1,2,6,3},p.seen){t.Fatal("expired candidate replayed")}
 if !applyMissionCandidate(&m,h,p,missionCandidateSample{1,2,8,3},p.seen)||m.candidate!=3||m.revision!=3{t.Fatal("fresh candidate rejected")}
 h.active=false;h.epoch++;syncMissionCandidate(&m,h,p.seen)
 if m.id!=0||m.candidate!=0{t.Fatal("mission candidate survived mission exit")}
}
func TestObservedMissionCandidatePacket(t *testing.T) {
 b:=make([]byte,missionCandidateSize);copy(b,"LLS3UP00");binary.BigEndian.PutUint64(b[8:16],1);binary.BigEndian.PutUint32(b[16:20],2);binary.BigEndian.PutUint32(b[20:24],3);b[24]=14
 if value,ok:=parseMissionCandidate(b);!ok||value.id!=1||value.epoch!=2||value.seq!=3||value.candidate!=14{t.Fatal("valid candidate rejected")}
 b[24]=maxMissionCandidate+1;if _,ok:=parseMissionCandidate(b);ok{t.Fatal("unknown candidate accepted")}
 b[24]=14;b[31]=1;if _,ok:=parseMissionCandidate(b);ok{t.Fatal("reserved bytes accepted")}
 b[31]=0;clear(b[16:20]);if _,ok:=parseMissionCandidate(b);ok{t.Fatal("zero epoch accepted")}
 down:=missionCandidatePacket(hostMissionCandidate{id:1,epoch:2,revision:4,candidate:2})
 if string(down[:8])!="LLS3DN00"||binary.BigEndian.Uint32(down[20:24])!=4||down[24]!=2{t.Fatal("downlink invalid")}
}

func TestObservedMissionCandidateActualRelay(t *testing.T) {
 relay,err:=net.ListenUDP("udp4",&net.UDPAddr{IP:net.IPv4(127,0,0,1)})
 if err!=nil{t.Fatal(err)}
 done:=make(chan error,1);go func(){done<-nativeServe(relay)}()
 t.Cleanup(func(){relay.Close();if e:=<-done;!errors.Is(e,net.ErrClosed){t.Errorf("relay shutdown: %v",e)}})
 readMagic:=func(conn *net.UDPConn,magic string)[]byte{
  t.Helper();if e:=conn.SetReadDeadline(time.Now().Add(2*time.Second));e!=nil{t.Fatal(e)}
  var buf [1200]byte;for{n,e:=conn.Read(buf[:]);if e!=nil{t.Fatal(e)};if n>=8&&string(buf[:8])==magic{return append([]byte{},buf[:n]...)}}
 }
 dial:=func(id uint64)*net.UDPConn{
  conn,e:=net.DialUDP("udp4",nil,relay.LocalAddr().(*net.UDPAddr));if e!=nil{t.Fatal(e)}
  t.Cleanup(func(){conn.Close()});if _,e=conn.Write(sampleNative(id,1,1));e!=nil{t.Fatal(e)}
  readMagic(conn,nativeDown);return conn
 }
 host,guest:=dial(1),dial(2)
 uplink:=make([]byte,storyPacketSize);copy(uplink,"LLS1UP01");binary.BigEndian.PutUint64(uplink[8:16],1);uplink[16]=1;binary.BigEndian.PutUint32(uplink[17:21],1)
 if _,e:=host.Write(uplink);e!=nil{t.Fatal(e)};state:=readMagic(host,"LLS1DN00");epoch:=binary.BigEndian.Uint32(state[16:20])
 send:=func(conn *net.UDPConn,id uint64,seq uint32,candidate byte,want byte){
  t.Helper();b:=make([]byte,missionCandidateSize);copy(b,"LLS3UP00");binary.BigEndian.PutUint64(b[8:16],id);binary.BigEndian.PutUint32(b[16:20],epoch);binary.BigEndian.PutUint32(b[20:24],seq);b[24]=candidate
  if _,e:=conn.Write(b);e!=nil{t.Fatal(e)};reply:=readMagic(conn,"LLS3DN00");if reply[24]!=want{t.Fatalf("candidate got %d want %d",reply[24],want)}
 }
 send(host,1,1,2,2)
 send(guest,2,1,3,2)
 send(host,1,0,3,2)
 time.Sleep(260*time.Millisecond);uplink[16]=0;binary.BigEndian.PutUint32(uplink[17:21],2)
 if _,e:=host.Write(uplink);e!=nil{t.Fatal(e)};readMagic(host,"LLS1DN00");send(guest,2,2,0,0)
}

func TestEnvironmentHostAuthorityAndExpiry(t *testing.T){
 now:=time.Now();addr:=&net.UDPAddr{IP:net.IPv4(127,0,0,1),Port:9931}
 h:=storyHost{id:7,epoch:3,endpoint:addr.String(),seen:now}
 p:=nativePeer{id:7,address:addr,seen:now};guest:=nativePeer{id:8,address:&net.UDPAddr{IP:net.IPv4(127,0,0,1),Port:9932},seen:now}
 v:=environmentState{};sample:=environmentState{id:7,epoch:3,seq:1,present:true,hour:23,minute:59,weather:4}
 b:=environmentPacket(sample,"LLS4UP00");decoded,ok:=parseEnvironment(b,"LLS4UP00");if !ok||decoded!=sample{t.Fatal("environment codec")}
 if !applyEnvironment(&v,h,p,sample,now)||!v.present{t.Fatal("host rejected")}
 guestSample:=sample;guestSample.id=8;if applyEnvironment(&v,h,guest,guestSample,now.Add(time.Second)){t.Fatal("guest accepted")}
 if applyEnvironment(&v,h,p,sample,now.Add(time.Second)){t.Fatal("duplicate accepted")}
 stale:=sample;stale.epoch=2;stale.seq=2;if applyEnvironment(&v,h,p,stale,now.Add(time.Second)){t.Fatal("stale epoch accepted")}
 late:=now.Add(4*time.Second);h.seen=late;p.seen=late;syncEnvironment(&v,h,late);if v.present||!v.sequenceSeen{t.Fatal("expiry watermark")}
 if applyEnvironment(&v,h,p,sample,late){t.Fatal("expired sample replayed")}
 sample.seq=2;if !applyEnvironment(&v,h,p,sample,late){t.Fatal("fresh sample rejected")}
 h.active=true;h.epoch++;syncEnvironment(&v,h,late);if v.present{t.Fatal("mission retained environment")}
 sample.epoch=h.epoch;sample.seq=3;if applyEnvironment(&v,h,p,sample,late){t.Fatal("mission publish accepted")}
 b[25]=24;if _,ok:=parseEnvironment(b,"LLS4UP00");ok{t.Fatal("invalid hour accepted")}
}

func TestEnvironmentActualRelay(t *testing.T) {
 relay,err:=net.ListenUDP("udp4",&net.UDPAddr{IP:net.IPv4(127,0,0,1)})
 if err!=nil{t.Fatal(err)}
 done:=make(chan error,1);go func(){done<-nativeServe(relay)}()
 t.Cleanup(func(){relay.Close();if e:=<-done;!errors.Is(e,net.ErrClosed){t.Errorf("relay shutdown: %v",e)}})
 readMagic:=func(conn *net.UDPConn,magic string)[]byte{
  t.Helper();if e:=conn.SetReadDeadline(time.Now().Add(2*time.Second));e!=nil{t.Fatal(e)}
  var buf [1200]byte;for{n,e:=conn.Read(buf[:]);if e!=nil{t.Fatal(e)};if n>=8&&string(buf[:8])==magic{return append([]byte{},buf[:n]...)}}
 }
 dial:=func(id uint64)*net.UDPConn{
  conn,e:=net.DialUDP("udp4",nil,relay.LocalAddr().(*net.UDPAddr));if e!=nil{t.Fatal(e)}
  t.Cleanup(func(){conn.Close()});if _,e=conn.Write(sampleNative(id,1,1));e!=nil{t.Fatal(e)}
  readMagic(conn,nativeDown);return conn
 }
 host,guest:=dial(1),dial(2)
 uplink:=make([]byte,storyPacketSize);copy(uplink,"LLS1UP01");binary.BigEndian.PutUint64(uplink[8:16],1);binary.BigEndian.PutUint32(uplink[17:21],1)
 if _,e:=host.Write(uplink);e!=nil{t.Fatal(e)};state:=readMagic(host,"LLS1DN00");epoch:=binary.BigEndian.Uint32(state[16:20])
 send:=func(conn *net.UDPConn,sample environmentState,want bool,hour byte){
  t.Helper();if _,e:=conn.Write(environmentPacket(sample,"LLS4UP00"));e!=nil{t.Fatal(e)}
  reply,ok:=parseEnvironment(readMagic(conn,"LLS4DN00"),"LLS4DN00");if !ok||reply.present!=want||(want&&reply.hour!=hour){t.Fatalf("environment reply %+v",reply)}
 }
 v:=environmentState{id:1,epoch:epoch,seq:1,present:true,hour:10,minute:2,weather:4}
 send(host,v,true,10)
 poll:=v;poll.id=2;poll.hour=15;send(guest,poll,true,10)
 // A guest cannot withdraw the host state; a host can explicitly withdraw
 // on a local interior/cutscene transition BEFORE the normal upload cadence.
 guestClear:=environmentState{id:2,epoch:epoch,seq:2};send(guest,guestClear,true,10)
 clear:=environmentState{id:1,epoch:epoch,seq:2};send(host,clear,false,0);send(guest,poll,false,0)
 send(host,v,false,0) // delayed old present packet cannot revive the environment
 time.Sleep(260*time.Millisecond);v.seq=3;v.hour=11;send(host,v,true,11);send(guest,poll,true,11)
 time.Sleep(260*time.Millisecond);uplink[16]=1;binary.BigEndian.PutUint32(uplink[17:21],2)
 if _,e:=host.Write(uplink);e!=nil{t.Fatal(e)};state=readMagic(host,"LLS1DN00");poll.epoch=binary.BigEndian.Uint32(state[16:20]);send(guest,poll,false,0)
}

func TestPassengerCachedClaimsClearedOnDriverExitOrExpiry(t *testing.T) {
 frame:=func(id,driver uint64,model,seat uint32)nativePeer {
  p:=nativePeer{id:id,seq:7}
  copy(p.data[:],sampleNative(id,7,float32(id)))
  binary.BigEndian.PutUint32(p.data[36:40],model)
  binary.BigEndian.PutUint64(p.data[40:48],driver)
  binary.BigEndian.PutUint32(p.data[48:52],seat)
  return p
 }
 driver:=frame(1,1,2,0)
 oldPassenger:=frame(2,1,2,1)
 otherDriver:=frame(4,4,3,0)
 otherPassenger:=frame(5,4,3,2)
 peers:=map[string]nativePeer{"driver":driver,"old":oldPassenger,"other":otherDriver,"otherPassenger":otherPassenger}
 clearOrphanPassengerClaims(peers)
 valid:=peers["old"];if _,_,seat:=vehicle(valid.data[:]);seat!=1{t.Fatal("valid seat cleared")}
 // Driver leaves, later re-enters exactly the same model. The cached
 // old passenger must not survive the observed exit; a new peer can claim it.
 exited:=frame(1,0,0,0);peers["driver"]=exited
 clearOrphanPassengerClaims(peers)
 cleared:=peers["old"]
 if car,owner,seat:=vehicle(cleared.data[:]);car!=0||owner!=0||seat!=0{t.Fatal("orphan cache retained")}
 if cleared.seq!=oldPassenger.seq||!bytes.Equal(cleared.data[:36],oldPassenger.data[:36]){t.Fatal("relay rewrote player pose or sequence")}
 if !cleared.seatResetRequired||cleared.seatOwner!=1{t.Fatal("orphan not retired until passenger reset")}
 peers["driver"]=driver
 newcomer:=frame(3,1,2,1);acceptPassenger(&newcomer,peers)
 if _,_,seat:=vehicle(newcomer.data[:]);seat!=1{t.Fatal("new legitimate seat denied after exit/re-entry")}
 peers["new"]=newcomer
 delete(peers,"driver");clearOrphanPassengerClaims(peers)
 p:=peers["new"];if car,_,seat:=vehicle(p.data[:]);car!=0||seat!=0{t.Fatal("expired driver retained passenger")}
 if !p.seatResetRequired||p.seatOwner!=1{t.Fatal("expired driver did not retire seat claim")}
 other:=peers["otherPassenger"];if _,_,seat:=vehicle(other.data[:]);seat!=2{t.Fatal("unrelated car was affected")}
}

func TestPassengerSeatReclaimedAfterObservedDriverExitUDP(t *testing.T) {
 relay,err:=net.ListenUDP("udp4",&net.UDPAddr{IP:net.IPv4(127,0,0,1)})
 if err!=nil{t.Fatal(err)}
 done:=make(chan error,1)
 go func(){done<-nativeServe(relay)}()
 defer func(){relay.Close();<-done}()
 dial:=func()*net.UDPConn{
  p,err:=net.DialUDP("udp4",nil,relay.LocalAddr().(*net.UDPAddr));if err!=nil{t.Fatal(err)}
  t.Cleanup(func(){p.Close()});return p
 }
 driver,oldGuest,newGuest:=dial(),dial(),dial()
 pose:=func(id uint64,seq uint32,model uint32,owner uint64,seat uint32)[]byte{
  b:=sampleNative(id,seq,10)
  binary.BigEndian.PutUint32(b[36:40],model);binary.BigEndian.PutUint64(b[40:48],owner);binary.BigEndian.PutUint32(b[48:52],seat)
  return b
 }
 sendWait:=func(p *net.UDPConn,packet []byte,wantSeat uint32) {
  t.Helper()
  if _,err:=p.Write(packet);err!=nil{t.Fatal(err)}
  _=p.SetReadDeadline(time.Now().Add(time.Second))
  var buf [1200]byte
  for {
   n,err:=p.Read(buf[:]);if err!=nil{t.Fatal(err)}
   b:=buf[:n]
   if !validNativePacket(b,nativeDown)||binary.BigEndian.Uint64(b[8:16])!=binary.BigEndian.Uint64(packet[8:16])||binary.BigEndian.Uint32(b[16:20])!=binary.BigEndian.Uint32(packet[16:20]){continue}
   if _,_,seat:=vehicle(b);seat!=wantSeat{t.Fatalf("got seat %d, want %d",seat,wantSeat)}
   return
  }
 }
 sendWait(driver,pose(1,1,2,1,0),0)
 sendWait(oldGuest,pose(2,1,2,1,1),1)
 time.Sleep(25*time.Millisecond)
 sendWait(driver,pose(1,2,0,0,0),0)
 time.Sleep(25*time.Millisecond)
 sendWait(driver,pose(1,3,2,1,0),0)
 // A delayed observation from the old guest's stale replica must not reclaim
 // an identically modeled replacement vehicle before the guest has stepped out.
 sendWait(oldGuest,pose(2,2,2,1,1),0)
 // The old guest is still registered (nativeTTL is 3 sec) but its previous
 // seat was invalidated by the driver's exit. The new guest can claim it.
 sendWait(newGuest,pose(3,1,2,1,1),1)
 time.Sleep(25*time.Millisecond)
 sendWait(newGuest,pose(3,2,0,0,0),0)
 // No on-foot observation from the old guest yet: even when the seat is free,
 // the old replica cannot turn an orphaned claim into real boarding.
 sendWait(oldGuest,pose(2,3,2,1,1),0)
 time.Sleep(25*time.Millisecond)
 sendWait(oldGuest,pose(2,4,0,0,0),0)
 time.Sleep(25*time.Millisecond)
 sendWait(oldGuest,pose(2,5,2,1,1),1)
}

func TestMissionCueHostAuthorityAcrossMissionEnd(t *testing.T) {
 now:=time.Now();addr:=&net.UDPAddr{IP:net.IPv4(127,0,0,1),Port:10000}
 host:=storyHost{id:17,epoch:4,active:false,seen:now,endpoint:addr.String()}
 owner:=nativePeer{id:17,address:addr,seen:now}
 guest:=nativePeer{id:18,address:&net.UDPAddr{IP:net.IPv4(127,0,0,1),Port:10001},seen:now}
 var state hostMissionCue
 if !applyMissionCue(&state,host,owner,missionCueSample{17,4,1,cuePlaying},now)||state.status!=cuePlaying{t.Fatal("valid post-mission presentation rejected")}
 if applyMissionCue(&state,host,guest,missionCueSample{18,4,2,cueIdle},now.Add(time.Second)){t.Fatal("guest changed host cue")}
 if applyMissionCue(&state,host,owner,missionCueSample{17,4,1,cueIdle},now.Add(time.Second)){t.Fatal("replay changed cue")}
 later:=now.Add(nativeTTL+time.Millisecond);syncMissionCue(&state,host,later)
 if state.status!=cueUnknown||state.revision!=2{t.Fatal("cue did not expire")}
 owner.seen=later;host.seen=later
 if applyMissionCue(&state,host,owner,missionCueSample{17,4,1,cuePlaying},later){t.Fatal("stale cue revived")}
 if !applyMissionCue(&state,host,owner,missionCueSample{17,4,2,cueIdle},later){t.Fatal("fresh cue rejected")}
 host.epoch=5;syncMissionCue(&state,host,later)
 if state.status!=cueUnknown||state.epoch!=5||state.sequenceSeen{t.Fatal("cue leaked across story epoch")}
 if applyMissionCue(&state,host,owner,missionCueSample{17,4,9,cuePlaying},later){t.Fatal("old epoch accepted")}
 down:=missionCuePacket(hostMissionCue{id:17,epoch:5,revision:1,status:cuePlaying})
 if len(down)!=missionCueSize||string(down[:8])!="LLS5DN00"||down[24]!=2{t.Fatal("cue downlink invalid")}
 up:=append([]byte(nil),down...);copy(up,"LLS5UP00")
 if p,ok:=parseMissionCue(up);!ok||p.id!=17||p.epoch!=5||p.status!=cuePlaying{t.Fatal("cue packet rejected")}
 up[24]=3;if _,ok:=parseMissionCue(up);ok{t.Fatal("invalid status accepted")}
 up[24]=2;up[31]=1;if _,ok:=parseMissionCue(up);ok{t.Fatal("reserved field accepted")}
}

func TestMissionCueActualRelay(t *testing.T) {
 relay,err:=net.ListenUDP("udp4",&net.UDPAddr{IP:net.IPv4(127,0,0,1)})
 if err!=nil{t.Fatal(err)}
 done:=make(chan error,1);go func(){done<-nativeServe(relay)}()
 defer func(){relay.Close();<-done}()
 dial:=func()*net.UDPConn{
  p,err:=net.DialUDP("udp4",nil,relay.LocalAddr().(*net.UDPAddr));if err!=nil{t.Fatal(err)}
  t.Cleanup(func(){p.Close()});return p
 }
 host,guest:=dial(),dial()
 readMagic:=func(p *net.UDPConn,magic string)[]byte{
  t.Helper();_ = p.SetReadDeadline(time.Now().Add(2*time.Second))
  for {var b [1200]byte;n,err:=p.Read(b[:]);if err!=nil{t.Fatal(err)};if n>=8&&string(b[:8])==magic{return b[:n]}}
 }
 send:=func(p *net.UDPConn,b []byte){t.Helper();if _,err:=p.Write(b);err!=nil{t.Fatal(err)}}
 send(host,sampleNative(1,1,1));readMagic(host,nativeDown)
 send(guest,sampleNative(2,1,2));readMagic(guest,nativeDown)
 uplink:=make([]byte,storyPacketSize);copy(uplink,"LLS1UP01");binary.BigEndian.PutUint64(uplink[8:16],1);binary.BigEndian.PutUint32(uplink[17:21],1)
 send(host,uplink);state:=readMagic(host,"LLS1DN00");epoch:=binary.BigEndian.Uint32(state[16:20])
 sample:=func(id uint64,seq uint32,status byte)[]byte{b:=make([]byte,missionCueSize);copy(b,"LLS5UP00");binary.BigEndian.PutUint64(b[8:16],id);binary.BigEndian.PutUint32(b[16:20],epoch);binary.BigEndian.PutUint32(b[20:24],seq);b[24]=status;return b}
 send(host,sample(1,1,cuePlaying));if b:=readMagic(host,"LLS5DN00");b[24]!=cuePlaying{t.Fatal("host cue not echoed")}
 send(guest,sample(2,1,cueIdle));if b:=readMagic(guest,"LLS5DN00");b[24]!=cuePlaying{t.Fatal("guest wrote cue instead of polling")}
 send(host,sample(1,1,cueIdle));if b:=readMagic(host,"LLS5DN00");b[24]!=cuePlaying{t.Fatal("replay overwrote presentation")}
}
