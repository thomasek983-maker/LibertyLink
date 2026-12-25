package jobs

import (
	"errors"
	"math"
	"sync"
	"testing"
	"time"
)

const (
	hostID    PlayerID = 1
	driverID  PlayerID = 2
	otherID   PlayerID = 3
	driver2ID PlayerID = 4
)

var endpoints = map[PlayerID]string{
	hostID:    "192.168.1.10:27890",
	driverID:  "192.168.1.11:27890",
	otherID:   "192.168.1.12:27890",
	driver2ID: "192.168.1.13:27890",
}

func actor(id PlayerID) Actor { return Actor{ID: id, Endpoint: endpoints[id]} }

// harness drives an engine with a fake, monotonically advancing clock and
// per-driver sample sequences.
type harness struct {
	t   *testing.T
	e   *Engine
	now time.Time
	seq map[PlayerID]uint32
}

func newHarness(t *testing.T) *harness {
	t.Helper()
	e, err := NewEngine(Config{})
	if err != nil {
		t.Fatalf("NewEngine: %v", err)
	}
	h := &harness{
		t:   t,
		e:   e,
		now: time.Date(2026, 12, 25, 23, 0, 0, 0, time.UTC),
		seq: make(map[PlayerID]uint32),
	}
	for _, reg := range []struct {
		id   PlayerID
		host bool
	}{{hostID, true}, {driverID, false}, {otherID, false}, {driver2ID, false}} {
		if _, err := e.RegisterPlayer(reg.id, endpoints[reg.id], reg.host, h.now); err != nil {
			t.Fatalf("RegisterPlayer(%d): %v", reg.id, err)
		}
	}
	if _, err := e.SetModeActive(true, h.now); err != nil {
		t.Fatal(err)
	}
	return h
}

func (h *harness) advance(d time.Duration) { h.now = h.now.Add(d) }

// sample builds a fresh sample at the harness clock with the next sequence.
func (h *harness) sample(id PlayerID, pos Vec3) PositionSample {
	h.seq[id]++
	kind := KindTaxi
	for _, j := range h.e.Jobs() {
		if j.State.Active() && j.DriverID == id {
			kind = j.Kind
			break
		}
	}
	return PositionSample{Pos: pos, SampledAt: h.now, Seq: h.seq[id], VehicleID: uint64(id) + 100, VehicleKind: kind}
}

// standard route: pickup (100,0,0), destination (1100,0,0), 1000 m, 5 min.
func standardRequest(id JobID, kind Kind, assigned PlayerID) CreateJobRequest {
	return CreateJobRequest{
		ID:   id,
		Kind: kind,
		Route: Route{
			Pickup:      Vec3{X: 100},
			Destination: Vec3{X: 1100},
		},
		TimeLimit:      5 * time.Minute,
		AssignedDriver: assigned,
	}
}

func (h *harness) create(id JobID, kind Kind, assigned PlayerID) {
	h.t.Helper()
	if _, err := h.e.CreateJob(actor(hostID), standardRequest(id, kind, assigned), h.now); err != nil {
		h.t.Fatalf("CreateJob(%d): %v", id, err)
	}
}

func (h *harness) accept(driver PlayerID, id JobID, pos Vec3) []Event {
	h.t.Helper()
	sample := h.sample(driver, pos)
	j, _ := h.e.Job(id)
	sample.VehicleKind = j.Kind
	events, err := h.e.AcceptJob(actor(driver), id, sample, h.now)
	if err != nil {
		h.t.Fatalf("AcceptJob(%d by %d): %v", id, driver, err)
	}
	return events
}

// report advances the clock by travel, then reports pos as a fresh sample.
func (h *harness) report(driver PlayerID, id JobID, pos Vec3, travel time.Duration) []Event {
	h.t.Helper()
	h.advance(travel)
	events, err := h.e.ReportPosition(actor(driver), id, h.sample(driver, pos), h.now)
	if err != nil {
		h.t.Fatalf("ReportPosition(%d by %d at %+v): %v", id, driver, pos, err)
	}
	return events
}

func (h *harness) complete(a Actor, id JobID, now time.Time) ([]Event, error) {
	h.e.mu.Lock()
	j := h.e.jobs[id]
	var sample PositionSample
	if j != nil {
		sample = PositionSample{Pos: j.lastPos, SampledAt: j.lastSampleAt, Seq: j.lastSeq, VehicleID: j.vehicleID, VehicleKind: j.req.Kind}
	}
	h.e.mu.Unlock()
	return h.e.CompleteJob(a, id, sample, now)
}

func (h *harness) state(id JobID) State {
	h.t.Helper()
	j, ok := h.e.Job(id)
	if !ok {
		h.t.Fatalf("job %d not found", id)
	}
	return j.State
}

func (h *harness) wantState(id JobID, want State) {
	h.t.Helper()
	if got := h.state(id); got != want {
		h.t.Fatalf("job %d state = %s, want %s", id, got, want)
	}
}

func wantErr(t *testing.T, err, target error) {
	t.Helper()
	if !errors.Is(err, target) {
		t.Fatalf("err = %v, want %v", err, target)
	}
}

func hasEvent(events []Event, typ EventType, id JobID) bool {
	for _, ev := range events {
		if ev.Type == typ && ev.JobID == id {
			return true
		}
	}
	return false
}

// driveStandard runs the standard route to ReadyToComplete: 10 s to the
// pickup, 20 s to the destination (both at plausible speeds).
func (h *harness) driveStandard(driver PlayerID, id JobID) {
	h.t.Helper()
	h.accept(driver, id, Vec3{})
	h.report(driver, id, Vec3{X: 100}, 10*time.Second)
	h.wantState(id, StateToDestination)
	h.report(driver, id, Vec3{X: 1100}, 20*time.Second)
	h.wantState(id, StateReadyToComplete)
}

func TestTaxiHappyPathAndScoring(t *testing.T) {
	h := newHarness(t)
	h.create(1, KindTaxi, driverID)
	h.driveStandard(driverID, 1)

	events, err := h.complete(actor(driverID), 1, h.now)
	if err != nil {
		t.Fatalf("CompleteJob: %v", err)
	}
	h.wantState(1, StateCompleted)
	// Elapsed 30 s of 300 s: base 100 + distance 500 + bonus 180 = 780.
	if !hasEvent(events, EventJobCompleted, 1) {
		t.Fatalf("no completion event in %v", events)
	}
	j, _ := h.e.Job(1)
	if j.Score.Total != 780 || j.Score.Base != 100 ||
		j.Score.Distance != 500 || j.Score.TimeBonus != 180 {
		t.Fatalf("score = %+v, want total 780 (100+500+180)", j.Score)
	}
	board := h.e.Scoreboard()
	if board[0].PlayerID != driverID || board[0].Points != 780 || board[0].Completed != 1 {
		t.Fatalf("scoreboard head = %+v", board[0])
	}
}

func TestCargoMultiplier(t *testing.T) {
	h := newHarness(t)
	h.create(1, KindCargo, driverID)
	h.driveStandard(driverID, 1)
	if _, err := h.complete(actor(driverID), 1, h.now); err != nil {
		t.Fatalf("CompleteJob: %v", err)
	}
	j, _ := h.e.Job(1)
	if j.Score.Total != 975 { // 780 * 1.25
		t.Fatalf("cargo total = %d, want 975", j.Score.Total)
	}
}

func TestAcceptAtPickupCountsImmediately(t *testing.T) {
	h := newHarness(t)
	h.create(1, KindTaxi, 0)
	events := h.accept(driverID, 1, Vec3{X: 105}) // within 8 m radius
	h.wantState(1, StateToDestination)
	if !hasEvent(events, EventCheckpointReached, 1) {
		t.Fatalf("no pickup event in %v", events)
	}
}

func TestWrongRoles(t *testing.T) {
	h := newHarness(t)
	// Only the host creates.
	_, err := h.e.CreateJob(actor(driverID), standardRequest(1, KindTaxi, 0), h.now)
	wantErr(t, err, ErrNotHost)

	h.create(1, KindTaxi, driverID)
	// Assigned job cannot be taken by someone else.
	_, err = h.e.AcceptJob(actor(otherID), 1, h.sample(otherID, Vec3{}), h.now)
	wantErr(t, err, ErrWrongRole)

	h.accept(driverID, 1, Vec3{})
	// Only the driver reports position / completes / aborts.
	_, err = h.e.ReportPosition(actor(otherID), 1, h.sample(otherID, Vec3{X: 50}), h.now)
	wantErr(t, err, ErrWrongRole)
	_, err = h.complete(actor(otherID), 1, h.now)
	wantErr(t, err, ErrWrongRole)
	_, err = h.e.AbortJob(actor(hostID), 1, h.now) // host cancels instead
	wantErr(t, err, ErrWrongRole)
	// Only the host cancels / resets scores.
	_, err = h.e.CancelJob(actor(driverID), 1, h.now)
	wantErr(t, err, ErrNotHost)
	_, err = h.e.ResetScores(actor(driverID), h.now)
	wantErr(t, err, ErrNotHost)
	h.wantState(1, StateToPickup)
}

func TestForeignEndpointAndIdentity(t *testing.T) {
	h := newHarness(t)
	h.create(1, KindTaxi, 0)

	// Driver's ID from someone else's endpoint: rejected at the boundary.
	spoof := Actor{ID: driverID, Endpoint: endpoints[otherID]}
	_, err := h.e.AcceptJob(spoof, 1, h.sample(driverID, Vec3{}), h.now)
	wantErr(t, err, ErrEndpointMismatch)

	// Unknown identity entirely.
	_, err = h.e.AcceptJob(Actor{ID: 99, Endpoint: "10.0.0.9:1"}, 1,
		PositionSample{SampledAt: h.now, Seq: 1}, h.now)
	wantErr(t, err, ErrUnknownPlayer)

	// Empty endpoint never authenticates.
	_, err = h.e.AcceptJob(Actor{ID: driverID}, 1, h.sample(driverID, Vec3{}), h.now)
	wantErr(t, err, ErrEndpointMismatch)

	h.accept(driverID, 1, Vec3{})
	// Spoofed position mid-job does not move the job.
	h.advance(10 * time.Second)
	_, err = h.e.ReportPosition(spoof, 1,
		PositionSample{Pos: Vec3{X: 100}, SampledAt: h.now, Seq: 99, VehicleID: uint64(driverID) + 100, VehicleKind: KindTaxi}, h.now)
	wantErr(t, err, ErrEndpointMismatch)
	h.wantState(1, StateToPickup)

	// After an adapter-verified rebind the new endpoint works, the old not.
	if _, err := h.e.RebindEndpoint(driverID, "192.168.1.11:40000", h.now); err != nil {
		t.Fatalf("RebindEndpoint: %v", err)
	}
	_, err = h.e.ReportPosition(actor(driverID), 1, h.sample(driverID, Vec3{X: 100}), h.now)
	wantErr(t, err, ErrEndpointMismatch)
	rebound := Actor{ID: driverID, Endpoint: "192.168.1.11:40000"}
	if _, err := h.e.ReportPosition(rebound, 1, h.sample(driverID, Vec3{X: 100}), h.now); err != nil {
		t.Fatalf("ReportPosition after rebind: %v", err)
	}
	h.wantState(1, StateToDestination)
}

func TestStaleFutureAndInvalidPositions(t *testing.T) {
	h := newHarness(t)
	h.create(1, KindTaxi, driverID)
	h.accept(driverID, 1, Vec3{})
	h.advance(10 * time.Second)

	stale := PositionSample{Pos: Vec3{X: 100}, SampledAt: h.now.Add(-3 * time.Second), Seq: 50, VehicleID: uint64(driverID) + 100, VehicleKind: KindTaxi}
	_, err := h.e.ReportPosition(actor(driverID), 1, stale, h.now)
	wantErr(t, err, ErrStalePosition)

	future := PositionSample{Pos: Vec3{X: 100}, SampledAt: h.now.Add(time.Second), Seq: 51, VehicleID: uint64(driverID) + 100, VehicleKind: KindTaxi}
	_, err = h.e.ReportPosition(actor(driverID), 1, future, h.now)
	wantErr(t, err, ErrFuturePosition)

	nan := PositionSample{Pos: Vec3{X: math.NaN()}, SampledAt: h.now, Seq: 52, VehicleID: uint64(driverID) + 100, VehicleKind: KindTaxi}
	_, err = h.e.ReportPosition(actor(driverID), 1, nan, h.now)
	wantErr(t, err, ErrInvalidPosition)

	outside := PositionSample{Pos: Vec3{X: 20000}, SampledAt: h.now, Seq: 53, VehicleID: uint64(driverID) + 100, VehicleKind: KindTaxi}
	_, err = h.e.ReportPosition(actor(driverID), 1, outside, h.now)
	wantErr(t, err, ErrInvalidPosition)

	h.wantState(1, StateToPickup)
	// A fresh honest sample still works after the rejections.
	h.report(driverID, 1, Vec3{X: 100}, 0)
	h.wantState(1, StateToDestination)
}

func TestPositionJumpRejectedAndRecovers(t *testing.T) {
	h := newHarness(t)
	h.create(1, KindTaxi, driverID)
	h.accept(driverID, 1, Vec3{})
	h.advance(time.Second)
	// 1000 m in 1 s is a teleport, not driving.
	_, err := h.e.ReportPosition(actor(driverID), 1,
		PositionSample{Pos: Vec3{X: 1000}, SampledAt: h.now, Seq: 7, VehicleID: uint64(driverID) + 100, VehicleKind: KindTaxi}, h.now)
	wantErr(t, err, ErrPositionJump)
	h.wantState(1, StateToPickup)
	j, _ := h.e.Job(1)
	if j.LastPosition != (Vec3{}) {
		t.Fatalf("baseline moved on rejected jump: %+v", j.LastPosition)
	}
	// The same sequence with a plausible position is accepted afterwards.
	if _, err := h.e.ReportPosition(actor(driverID), 1,
		PositionSample{Pos: Vec3{X: 80}, SampledAt: h.now, Seq: 7, VehicleID: uint64(driverID) + 100, VehicleKind: KindTaxi}, h.now); err != nil {
		t.Fatalf("recovery sample: %v", err)
	}
	h.seq[driverID] = 7 // keep the harness counter in sync with manual seqs
	h.report(driverID, 1, Vec3{X: 100}, time.Second)
	h.wantState(1, StateToDestination)
}

func TestCheckpointCannotBeSkipped(t *testing.T) {
	h := newHarness(t)
	h.create(1, KindTaxi, driverID)
	// Driver starts standing at the destination: no progress, no completion.
	h.accept(driverID, 1, Vec3{X: 1100})
	h.wantState(1, StateToPickup)
	_, err := h.complete(actor(driverID), 1, h.now)
	wantErr(t, err, ErrInvalidState)

	// Drive to the pickup first, then back to the destination.
	h.report(driverID, 1, Vec3{X: 100}, 20*time.Second)
	h.wantState(1, StateToDestination)
	_, err = h.complete(actor(driverID), 1, h.now)
	wantErr(t, err, ErrInvalidState)
	h.report(driverID, 1, Vec3{X: 1100}, 20*time.Second)
	h.wantState(1, StateReadyToComplete)
	if _, err := h.complete(actor(driverID), 1, h.now); err != nil {
		t.Fatalf("CompleteJob: %v", err)
	}
}

func TestLeavingDestinationAndStaleCompletion(t *testing.T) {
	h := newHarness(t)
	h.create(1, KindTaxi, driverID)
	h.driveStandard(driverID, 1)

	// Leaving the radius before completing demotes the job.
	events := h.report(driverID, 1, Vec3{X: 1150}, 2*time.Second)
	h.wantState(1, StateToDestination)
	if !hasEvent(events, EventDestinationLeft, 1) {
		t.Fatalf("no destination-left event in %v", events)
	}
	h.report(driverID, 1, Vec3{X: 1100}, 2*time.Second)
	h.wantState(1, StateReadyToComplete)

	// Completion needs a fresh last position.
	h.advance(3 * time.Second)
	_, err := h.complete(actor(driverID), 1, h.now)
	wantErr(t, err, ErrStalePosition)
	h.report(driverID, 1, Vec3{X: 1100}, 0)
	if _, err := h.complete(actor(driverID), 1, h.now); err != nil {
		t.Fatalf("CompleteJob after fresh report: %v", err)
	}
}

func TestDriverDisconnectAbortsAndReconnectDoesNotResume(t *testing.T) {
	h := newHarness(t)
	// Give the driver some score first.
	h.create(1, KindTaxi, driverID)
	h.driveStandard(driverID, 1)
	if _, err := h.complete(actor(driverID), 1, h.now); err != nil {
		t.Fatal(err)
	}

	h.create(2, KindCargo, driverID)
	h.accept(driverID, 2, Vec3{X: 1100})
	h.report(driverID, 2, Vec3{X: 100}, 20*time.Second)

	events, err := h.e.PlayerDisconnected(driverID, h.now)
	if err != nil {
		t.Fatalf("PlayerDisconnected: %v", err)
	}
	h.wantState(2, StateAborted)
	if !hasEvent(events, EventJobAborted, 2) {
		t.Fatalf("no abort event in %v", events)
	}
	// Calls from the offline identity are rejected.
	_, err = h.e.ReportPosition(actor(driverID), 2, h.sample(driverID, Vec3{X: 200}), h.now)
	wantErr(t, err, ErrPlayerOffline)

	// Reconnect (new endpoint): score kept, job stays aborted.
	if _, err := h.e.RegisterPlayer(driverID, "192.168.1.11:50000", false, h.now); err != nil {
		t.Fatalf("reconnect: %v", err)
	}
	h.wantState(2, StateAborted)
	board := h.e.Scoreboard()
	if board[0].PlayerID != driverID || board[0].Points != 780 {
		t.Fatalf("score after reconnect = %+v", board[0])
	}
	// Disconnecting again is idempotent.
	if _, err := h.e.PlayerDisconnected(driverID, h.now); err != nil {
		t.Fatal(err)
	}
	if _, err := h.e.PlayerDisconnected(driverID, h.now); err != nil {
		t.Fatalf("second disconnect: %v", err)
	}
}

func TestHostDisconnectEndsMode(t *testing.T) {
	h := newHarness(t)
	h.create(1, KindTaxi, driverID)
	h.accept(driverID, 1, Vec3{})
	h.create(2, KindTaxi, 0) // open offer

	events, err := h.e.PlayerDisconnected(hostID, h.now)
	if err != nil {
		t.Fatal(err)
	}
	h.wantState(2, StateCancelled)
	if !hasEvent(events, EventJobCancelled, 2) {
		t.Fatalf("no cancel event in %v", events)
	}
	h.wantState(1, StateAborted)
	_, err = h.complete(actor(driverID), 1, h.now)
	wantErr(t, err, ErrModeInactive)
	if _, err := h.e.SetHost(otherID, h.now); err != nil {
		t.Fatal(err)
	}
	_, err = h.e.CreateJob(actor(otherID), standardRequest(3, KindCargo, 0), h.now)
	wantErr(t, err, ErrModeInactive)
	if _, err := h.e.SetModeActive(true, h.now); err != nil {
		t.Fatal(err)
	}
	if _, err := h.e.CreateJob(actor(otherID), standardRequest(3, KindCargo, 0), h.now); err != nil {
		t.Fatalf("CreateJob by new host: %v", err)
	}
}

func TestAbortAndCancel(t *testing.T) {
	h := newHarness(t)
	h.create(1, KindTaxi, driverID)
	h.accept(driverID, 1, Vec3{})
	events, err := h.e.AbortJob(actor(driverID), 1, h.now)
	if err != nil {
		t.Fatal(err)
	}
	h.wantState(1, StateAborted)
	if !hasEvent(events, EventJobAborted, 1) {
		t.Fatalf("no abort event in %v", events)
	}
	// Terminal: no completion, no position progress.
	_, err = h.complete(actor(driverID), 1, h.now)
	wantErr(t, err, ErrInvalidState)
	_, err = h.e.ReportPosition(actor(driverID), 1, h.sample(driverID, Vec3{X: 100}), h.now)
	wantErr(t, err, ErrInvalidState)

	h.create(2, KindCargo, driverID)
	h.accept(driverID, 2, Vec3{})
	if _, err := h.e.CancelJob(actor(hostID), 2, h.now); err != nil {
		t.Fatal(err)
	}
	h.wantState(2, StateCancelled)
	if board := h.e.Scoreboard(); board[0].Points != 0 {
		t.Fatalf("points awarded for aborted/cancelled jobs: %+v", board)
	}
}

func TestParallelJobsAndDriverBusy(t *testing.T) {
	h := newHarness(t)
	h.create(1, KindTaxi, driverID)
	h.create(2, KindCargo, driver2ID)
	h.create(3, KindTaxi, 0)
	h.accept(driverID, 1, Vec3{})
	h.accept(driver2ID, 2, Vec3{})

	// One active job per driver, even for an open offer.
	_, err := h.e.AcceptJob(actor(driverID), 3, h.sample(driverID, Vec3{}), h.now)
	wantErr(t, err, ErrDriverBusy)

	// Both drivers progress independently on the same clock.
	h.report(driverID, 1, Vec3{X: 100}, 10*time.Second)
	h.report(driver2ID, 2, Vec3{X: 100}, 0)
	h.wantState(1, StateToDestination)
	h.wantState(2, StateToDestination)
	h.report(driver2ID, 2, Vec3{X: 1100}, 20*time.Second)
	h.wantState(2, StateReadyToComplete)
	h.wantState(1, StateToDestination)
	if _, err := h.complete(actor(driver2ID), 2, h.now); err != nil {
		t.Fatal(err)
	}
	h.report(driverID, 1, Vec3{X: 1100}, 0)
	if _, err := h.complete(actor(driverID), 1, h.now); err != nil {
		t.Fatal(err)
	}
	board := h.e.Scoreboard()
	if board[0].PlayerID != driver2ID { // cargo multiplier wins
		t.Fatalf("scoreboard = %+v", board)
	}
	// The open offer is still there for whoever is free now.
	h.accept(driverID, 3, Vec3{X: 1100})
	h.wantState(3, StateToPickup)
}

func TestRetriesAreIdempotent(t *testing.T) {
	h := newHarness(t)
	req := standardRequest(1, KindTaxi, driverID)
	if _, err := h.e.CreateJob(actor(hostID), req, h.now); err != nil {
		t.Fatal(err)
	}
	events, err := h.e.CreateJob(actor(hostID), req, h.now) // identical retry
	if err != nil || len(events) != 0 {
		t.Fatalf("duplicate create: events=%v err=%v", events, err)
	}
	conflict := req
	conflict.TimeLimit = time.Minute
	_, err = h.e.CreateJob(actor(hostID), conflict, h.now)
	wantErr(t, err, ErrJobConflict)

	h.accept(driverID, 1, Vec3{})
	events, err = h.e.AcceptJob(actor(driverID), 1, h.sample(driverID, Vec3{}), h.now)
	if err != nil || len(events) != 0 {
		t.Fatalf("duplicate accept: events=%v err=%v", events, err)
	}

	// Exact position retry is ignored; an older sequence is rejected.
	h.advance(10 * time.Second)
	sample := h.sample(driverID, Vec3{X: 100})
	if _, err := h.e.ReportPosition(actor(driverID), 1, sample, h.now); err != nil {
		t.Fatal(err)
	}
	events, err = h.e.ReportPosition(actor(driverID), 1, sample, h.now)
	if err != nil || len(events) != 0 {
		t.Fatalf("duplicate sample: events=%v err=%v", events, err)
	}
	older := sample
	older.Seq--
	older.Pos = Vec3{X: 90}
	_, err = h.e.ReportPosition(actor(driverID), 1, older, h.now)
	wantErr(t, err, ErrOutOfOrderSample)

	h.report(driverID, 1, Vec3{X: 1100}, 20*time.Second)
	if _, err := h.complete(actor(driverID), 1, h.now); err != nil {
		t.Fatal(err)
	}
	events, err = h.complete(actor(driverID), 1, h.now) // retry
	if err != nil || len(events) != 0 {
		t.Fatalf("duplicate complete: events=%v err=%v", events, err)
	}
	if board := h.e.Scoreboard(); board[0].Points != 780 || board[0].Completed != 1 {
		t.Fatalf("double points on retry: %+v", board[0])
	}

	// Duplicate abort/cancel are no-ops too.
	h.create(2, KindTaxi, driverID)
	h.accept(driverID, 2, Vec3{X: 1100})
	if _, err := h.e.AbortJob(actor(driverID), 2, h.now); err != nil {
		t.Fatal(err)
	}
	if _, err := h.e.AbortJob(actor(driverID), 2, h.now); err != nil {
		t.Fatalf("duplicate abort: %v", err)
	}
	h.create(3, KindTaxi, 0)
	if _, err := h.e.CancelJob(actor(hostID), 3, h.now); err != nil {
		t.Fatal(err)
	}
	if _, err := h.e.CancelJob(actor(hostID), 3, h.now); err != nil {
		t.Fatalf("duplicate cancel: %v", err)
	}
}

func TestTimeouts(t *testing.T) {
	h := newHarness(t)
	// Offer expiry via Tick.
	h.create(1, KindTaxi, 0)
	h.advance(61 * time.Second)
	events, err := h.e.Tick(h.now)
	if err != nil {
		t.Fatal(err)
	}
	h.wantState(1, StateExpired)
	if !hasEvent(events, EventJobExpired, 1) {
		t.Fatalf("no expiry event in %v", events)
	}
	_, err = h.e.AcceptJob(actor(driverID), 1, h.sample(driverID, Vec3{}), h.now)
	wantErr(t, err, ErrJobExpired)

	// Mission timeout noticed lazily by a late completion attempt.
	h.create(2, KindTaxi, driverID)
	h.driveStandard(driverID, 2)
	h.advance(5 * time.Minute) // past the deadline
	events, err = h.complete(actor(driverID), 2, h.now)
	wantErr(t, err, ErrJobExpired)
	h.wantState(2, StateExpired)
	if !hasEvent(events, EventJobExpired, 2) {
		t.Fatalf("lazy expiry event missing in %v", events)
	}
	if board := h.e.Scoreboard(); board[0].Points != 0 {
		t.Fatalf("points for timed-out job: %+v", board)
	}

	// Exactly at the deadline the job is still completable.
	h.create(3, KindTaxi, driverID)
	h.accept(driverID, 3, Vec3{})
	h.report(driverID, 3, Vec3{X: 100}, 10*time.Second)
	h.report(driverID, 3, Vec3{X: 1100}, 20*time.Second)
	h.advance(270 * time.Second) // now == deadline
	h.report(driverID, 3, Vec3{X: 1100}, 0)
	if _, err := h.complete(actor(driverID), 3, h.now); err != nil {
		t.Fatalf("complete at deadline: %v", err)
	}
	j, _ := h.e.Job(3)
	if j.Score.TimeBonus != 0 {
		t.Fatalf("time bonus at deadline = %d, want 0", j.Score.TimeBonus)
	}
}

func TestCreateValidation(t *testing.T) {
	h := newHarness(t)
	cases := []struct {
		name string
		mut  func(*CreateJobRequest)
	}{
		{"zero id", func(r *CreateJobRequest) { r.ID = 0 }},
		{"bad kind", func(r *CreateJobRequest) { r.Kind = Kind(9) }},
		{"route too short", func(r *CreateJobRequest) { r.Route.Destination = Vec3{X: 120} }},
		{"radius too small", func(r *CreateJobRequest) { r.Route.RadiusM = 1 }},
		{"radius too big", func(r *CreateJobRequest) { r.Route.RadiusM = 100 }},
		{"limit too short", func(r *CreateJobRequest) { r.TimeLimit = 10 * time.Second }},
		{"limit too long", func(r *CreateJobRequest) { r.TimeLimit = time.Hour }},
		{"infeasible limit", func(r *CreateJobRequest) {
			r.Route.Destination = Vec3{X: 4100} // 4000 m in 30 s
			r.TimeLimit = 30 * time.Second
		}},
		{"assigned unknown", func(r *CreateJobRequest) { r.AssignedDriver = 99 }},
		{"pickup outside world", func(r *CreateJobRequest) { r.Route.Pickup = Vec3{X: 50000} }},
	}
	for i, tc := range cases {
		req := standardRequest(JobID(100+i), KindTaxi, 0)
		tc.mut(&req)
		if _, err := h.e.CreateJob(actor(hostID), req, h.now); !errors.Is(err, ErrInvalidJob) {
			t.Errorf("%s: err = %v, want ErrInvalidJob", tc.name, err)
		}
	}
	// A custom radius inside the bounds is honoured.
	req := standardRequest(200, KindTaxi, driverID)
	req.Route.RadiusM = 20
	if _, err := h.e.CreateJob(actor(hostID), req, h.now); err != nil {
		t.Fatal(err)
	}
	h.accept(driverID, 200, Vec3{X: 85}) // 15 m from pickup, inside 20 m
	h.wantState(200, StateToDestination)
}

func TestSessionLimitsAndClock(t *testing.T) {
	h := newHarness(t)
	// Session already has 4 players.
	_, err := h.e.RegisterPlayer(5, "192.168.1.14:27890", false, h.now)
	wantErr(t, err, ErrSessionFull)
	// A second host is refused while the first is connected.
	_, err = h.e.RegisterPlayer(otherID, endpoints[otherID], true, h.now)
	wantErr(t, err, ErrHostExists)
	// The clock must not go backwards.
	_, err = h.e.Tick(h.now.Add(-time.Second))
	wantErr(t, err, ErrClockRegression)
	// Unknown job lookups.
	_, err = h.complete(actor(driverID), 4242, h.now)
	wantErr(t, err, ErrJobNotFound)
	if _, ok := h.e.Job(4242); ok {
		t.Fatal("phantom job found")
	}
}

func TestResetScores(t *testing.T) {
	h := newHarness(t)
	h.create(1, KindTaxi, driverID)
	h.driveStandard(driverID, 1)
	if _, err := h.complete(actor(driverID), 1, h.now); err != nil {
		t.Fatal(err)
	}
	if _, err := h.e.ResetScores(actor(hostID), h.now); err != nil {
		t.Fatal(err)
	}
	for _, row := range h.e.Scoreboard() {
		if row.Points != 0 || row.Completed != 0 {
			t.Fatalf("scoreboard not reset: %+v", row)
		}
	}
}

func TestConcurrentUse(t *testing.T) {
	h := newHarness(t)
	h.create(1, KindTaxi, driverID)
	h.create(2, KindCargo, driver2ID)
	h.accept(driverID, 1, Vec3{})
	h.accept(driver2ID, 2, Vec3{})

	// Parallel position streams for two drivers plus concurrent readers.
	// Each goroutine uses its own fixed timeline step so the shared fake
	// clock only moves forward in lockstep rounds.
	var wg sync.WaitGroup
	pairs := []struct {
		driver PlayerID
		job    JobID
	}{{driverID, 1}, {driver2ID, 2}}
	for round := 0; round < 20; round++ {
		h.advance(time.Second)
		now := h.now
		x := float64(round+1) * 50 // 50 m/s; pickup at round 1, then outbound
		seq := uint32(round + 2)   // accept consumed sequence 1
		for _, pair := range pairs {
			wg.Add(1)
			go func(driver PlayerID, job JobID) {
				defer wg.Done()
				_, _ = h.e.ReportPosition(actor(driver), job,
					PositionSample{Pos: Vec3{X: x}, SampledAt: now, Seq: seq, VehicleID: uint64(driver) + 100, VehicleKind: map[PlayerID]Kind{driverID: KindTaxi, driver2ID: KindCargo}[driver]}, now)
			}(pair.driver, pair.job)
		}
		wg.Add(1)
		go func() {
			defer wg.Done()
			_ = h.e.Scoreboard()
			_ = h.e.Jobs()
		}()
		wg.Wait()
	}
	// Both drivers passed through the pickup radius and are heading to
	// the destination; what matters here is race-freedom and consistent
	// snapshots under parallel load.
	h.wantState(1, StateToDestination)
	h.wantState(2, StateToDestination)
}

func TestConfigValidation(t *testing.T) {
	if _, err := NewEngine(Config{MaxPlayers: -1}); !errors.Is(err, ErrInvalidConfig) {
		t.Fatalf("err = %v, want ErrInvalidConfig", err)
	}
	if _, err := NewEngine(Config{CheckpointRadiusM: 100}); !errors.Is(err, ErrInvalidConfig) {
		t.Fatalf("err = %v, want ErrInvalidConfig", err)
	}
	e, err := NewEngine(Config{MaxPlayers: 2})
	if err != nil {
		t.Fatal(err)
	}
	if e.Config().MaxPlayers != 2 || e.Config().CheckpointRadiusM != 8 {
		t.Fatalf("effective config = %+v", e.Config())
	}
}
