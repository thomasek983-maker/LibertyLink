package jobs

import (
	"math"
	"testing"
	"time"
)

func TestAuditModeGateAndHostTransfer(t *testing.T) {
	h := newHarness(t)
	_, err := h.e.SetModeActive(false, h.now)
	if err != nil {
		t.Fatal(err)
	}
	_, err = h.e.CreateJob(actor(hostID), standardRequest(1, KindTaxi, driverID), h.now)
	wantErr(t, err, ErrModeInactive)
	_, err = h.e.SetModeActive(true, h.now)
	if err != nil {
		t.Fatal(err)
	}
	h.create(1, KindTaxi, driverID)
	h.accept(driverID, 1, Vec3{X: 100})
	h.create(2, KindCargo, 0)
	ev, err := h.e.SetModeActive(false, h.now)
	if err != nil || len(ev) != 2 {
		t.Fatalf("mode exit got %v %v", ev, err)
	}
	h.wantState(1, StateAborted)
	h.wantState(2, StateCancelled)
	ev, err = h.e.SetModeActive(false, h.now)
	if err != nil || len(ev) != 0 {
		t.Fatalf("duplicate mode exit got %v %v", ev, err)
	}
	_, err = h.e.SetModeActive(true, h.now)
	if err != nil {
		t.Fatal(err)
	}
	_, err = h.e.AcceptJob(actor(driverID), 1, h.sample(driverID, Vec3{X: 100}), h.now)
	wantErr(t, err, ErrInvalidState)
	h.create(3, KindTaxi, driverID)
	h.accept(driverID, 3, Vec3{X: 100})
	ev, err = h.e.SetHost(otherID, h.now)
	if err != nil || len(ev) != 1 || ev[0].Reason != ReasonHostChanged {
		t.Fatalf("transfer: %.v %v", ev, err)
	}
	h.wantState(3, StateAborted)
	_, err = h.e.CreateJob(actor(otherID), standardRequest(4, KindTaxi, 0), h.now)
	wantErr(t, err, ErrModeInactive)
	_, err = h.e.SetModeActive(true, h.now)
	if err != nil {
		t.Fatal(err)
	}
	_, err = h.e.CreateJob(actor(hostID), standardRequest(4, KindTaxi, 0), h.now)
	wantErr(t, err, ErrNotHost)
}

func TestAuditCapacityFiniteConfigAndEndpointUniqueness(t *testing.T) {
	for _, cfg := range []Config{{MaxJobs: 1025}, {MaxPlayers: 5}, {MaxCheckpointRadiusM: math.NaN()}, {MinRouteDistanceM: math.Inf(1)}, {TaxiMultiplier: math.Inf(1)}, {BasePoints: 2_000_000, TaxiMultiplier: .01, CargoMultiplier: .01}, {MaxSpeedMps: 91}, {MaxPositionAge: 3 * time.Second}} {
		_, err := NewEngine(cfg)
		wantErr(t, err, ErrInvalidConfig)
	}
	e, err := NewEngine(Config{MaxJobs: 1})
	if err != nil {
		t.Fatal(err)
	}
	now := time.Unix(100, 0)
	_, err = e.SetModeActive(true, now)
	wantErr(t, err, ErrNotHost)
	_, err = e.RegisterPlayer(hostID, endpoints[hostID], true, now)
	if err != nil {
		t.Fatal(err)
	}
	_, err = e.RegisterPlayer(otherID, endpoints[hostID], false, now)
	wantErr(t, err, ErrEndpointMismatch)
	_, err = e.RegisterPlayer(driverID, endpoints[driverID], false, now)
	if err != nil {
		t.Fatal(err)
	}
	_, err = e.RebindEndpoint(driverID, endpoints[hostID], now)
	wantErr(t, err, ErrEndpointMismatch)
	_, err = e.CreateJob(actor(hostID), standardRequest(1, KindTaxi, driverID), now)
	wantErr(t, err, ErrModeInactive)
	_, err = e.SetModeActive(true, now)
	if err != nil {
		t.Fatal(err)
	}
	req := standardRequest(1, KindTaxi, driverID)
	_, err = e.CreateJob(actor(hostID), req, now)
	if err != nil {
		t.Fatal(err)
	}
	_, err = e.CancelJob(actor(hostID), 1, now)
	if err != nil {
		t.Fatal(err)
	}
	_, err = e.CreateJob(actor(hostID), req, now)
	if err != nil {
		t.Fatal(err)
	}
	_, err = e.CreateJob(actor(hostID), standardRequest(2, KindTaxi, 0), now)
	wantErr(t, err, ErrJobCapacity)
	if len(e.Jobs()) != 1 {
		t.Fatal("unbounded job history")
	}
}

func TestAuditVerifiedVehicleAndPoseBudget(t *testing.T) {
	h := newHarness(t)
	h.create(1, KindTaxi, driverID)
	x := h.sample(driverID, Vec3{})
	x.VehicleID = 0
	_, err := h.e.AcceptJob(actor(driverID), 1, x, h.now)
	wantErr(t, err, ErrVehicleMismatch)
	x.VehicleID = 102
	x.VehicleKind = KindCargo
	_, err = h.e.AcceptJob(actor(driverID), 1, x, h.now)
	wantErr(t, err, ErrVehicleMismatch)
	x.VehicleKind = KindTaxi
	_, err = h.e.AcceptJob(actor(driverID), 1, x, h.now)
	if err != nil {
		t.Fatal(err)
	}
	// New sequences at the same timestamp do not move the baseline.
	y := h.sample(driverID, Vec3{X: 1})
	_, err = h.e.ReportPosition(actor(driverID), 1, y, h.now)
	wantErr(t, err, ErrOutOfOrderSample)
	// Consume the burst slack, then try three rapid increments. Only the
	// first can be accepted; subsequent movement budget cannot accumulate.
	h.advance(time.Millisecond)
	y = h.sample(driverID, Vec3{X: 15})
	_, err = h.e.ReportPosition(actor(driverID), 1, y, h.now)
	if err != nil {
		t.Fatal(err)
	}
	for i := 0; i < 3; i++ {
		h.advance(time.Millisecond)
		z := h.sample(driverID, Vec3{X: 29})
		_, err = h.e.ReportPosition(actor(driverID), 1, z, h.now)
		wantErr(t, err, ErrPositionJump)
	}
	j, _ := h.e.Job(1)
	if j.LastPosition.X != 15 {
		t.Fatal("rejected samples advanced baseline")
	}
	// Same sequence and position but different timestamp never refreshes.
	y.SampledAt = h.now
	_, err = h.e.ReportPosition(actor(driverID), 1, y, h.now)
	wantErr(t, err, ErrOutOfOrderSample)
	// Vehicle swap isn't valid progress.
	h.advance(time.Second)
	z := h.sample(driverID, Vec3{X: 100})
	z.VehicleID = 999
	_, err = h.e.ReportPosition(actor(driverID), 1, z, h.now)
	wantErr(t, err, ErrVehicleMismatch)
	ev, err := h.e.InvalidateDriver(driverID, h.now)
	if err != nil || len(ev) != 1 || ev[0].Reason != ReasonDriverLostVehicle {
		t.Fatalf("vehicle lost: %v %v", ev, err)
	}
	h.wantState(1, StateAborted)
}

func TestAuditCompletionRequiresLatestVerifiedDriverPose(t *testing.T) {
	h := newHarness(t)
	h.create(1, KindTaxi, driverID)
	h.driveStandard(driverID, 1)
	h.e.mu.Lock()
	j := h.e.jobs[1]
	p := PositionSample{Pos: j.lastPos, SampledAt: j.lastSampleAt, Seq: j.lastSeq, VehicleID: j.vehicleID, VehicleKind: j.req.Kind}
	h.e.mu.Unlock()
	wrong := p
	wrong.VehicleID++
	_, err := h.e.CompleteJob(actor(driverID), 1, wrong, h.now)
	wantErr(t, err, ErrVehicleMismatch)
	wrong = p
	wrong.Seq--
	_, err = h.e.CompleteJob(actor(driverID), 1, wrong, h.now)
	wantErr(t, err, ErrOutOfOrderSample)
	h.wantState(1, StateReadyToComplete)
	_, err = h.e.CompleteJob(actor(driverID), 1, p, h.now)
	if err != nil {
		t.Fatal(err)
	}
	_, err = h.e.SetModeActive(false, h.now)
	if err != nil {
		t.Fatal(err)
	}
	ev, err := h.e.CompleteJob(actor(driverID), 1, p, h.now)
	if err != nil || len(ev) != 0 {
		t.Fatalf("idempotent completion got %v %v", ev, err)
	}
	if board := h.e.Scoreboard(); board[0].Completed != 1 {
		t.Fatal("duplicate completion awarded points")
	}
}
