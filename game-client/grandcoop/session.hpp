// SPDX-License-Identifier: MIT
// Copyright (c) 2026 BreadChaser. The wiring, state ingestion, tick order and
// population handling follow GrandCoopIV commit 04eabbbec111,
// src/client/world_sync.hpp; see third_party/grandcoopiv/LICENSE. Adapted for
// LibertyLink: no sockets, cutscenes, hot reload, telemetry or HUD, and only
// density is used on local population. The AmbientWorldPruner is never called.
#pragma once

#include "remote_player_sync.hpp"
#include "ped_sync_helper.hpp"
#include "vehicle_sync_helper.hpp"

#include <memory>

namespace gciv {

class Session {
public:
    explicit Session(NativeHost& host) : host_(host) {
        VehicleSyncHelper::Hooks v;
        v.allocNetId = [this] { return nextNetId_++; };
        v.collectAnchors = [this](auto& out) { Anchors(out); };
        v.hasRemotePlayers = [this] { return !players_.Players().empty(); };
        v.suppressExplosionAt = [](float, float, float, uint32_t) {};
        v.isRemotePlayerPed = [this](iv::Ped ped) {
            for (const auto& kv : players_.Players()) if (ped && kv.second.ped == ped) return true;
            return false;
        };
        v.ejectSeatedPartnerPeds = [this](iv::Vehicle car) {
            peds_.EjectPedsFromVehicle(car);
            for (auto& kv : players_.Players()) {
                if (iv::DoesCharExist(kv.second.ped) && iv::IsCharInCar(kv.second.ped, car)) players_.DestroyVisuals(kv.second);
            }
        };
        v.getHostVehNetId = [this] {
            const auto* host = Host();
            return host && (host->state.flags & PF_IN_VEHICLE) ? host->state.vehNetId : 0u;
        };
        v.getHostVehicleState = [this](bool& in, uint32_t& net, int8_t& seat, uint32_t& at) {
            const auto* host = Host();
            if (!host || !host->hasState) return false;
            in = (host->state.flags & PF_IN_VEHICLE) != 0;
            net = host->state.vehNetId;
            seat = host->state.seatIndex;
            at = host->lastStateMs;
            return true;
        };
        v.notifyToast = [](const std::string&) {};
        v.deepCounters = &counters_;
        cars_.Configure(std::move(v));

        PedSyncHelper::Hooks p;
        p.allocNetId = [this] { return nextNetId_++; };
        p.collectAnchors = [this](auto& out) { Anchors(out); };
        p.collectRemotePeds = [this](auto& keep) { players_.CollectReservedPeds(keep); };
        p.netIdForHostVehHandle = [this](iv::Vehicle car) { return cars_.NetIdForHostHandle(car); };
        p.vehicleByNetId = [this](uint32_t net) { return cars_.GetLocalVehicleByNetId(net, false); };
        p.getHostPed = [this]() -> iv::Ped { const auto* host = Host(); return host ? host->ped : 0; };
        p.deepCounters = &counters_;
        peds_.Configure(std::move(p));

        RemotePlayerSync::Hooks r;
        r.getLocalVehicleByNetId = [this](uint32_t net, bool isHost) { return VehicleFor(net, isHost); };
        r.cutsceneActive = [this] { return cutscene_; };
        r.freePedPoolSlot = [this] {
            float x = 0, y = 0, z = 0;
            iv::GetCharCoordinates(iv::GetLocalPlayerPed(), &x, &y, &z);
            return peds_.EvictLowestPriorityPartnerPed(x, y, z);
        };
        r.deepCounters = &counters_;
        players_.Configure(std::move(r));
    }

    NetClient net;
    // Lets an adapter supply a car it already owns (host world mirror).
    std::function<iv::Vehicle(uint32_t)> externalVehicle;

    // world_sync.hpp OnPlayerState.
    void OnPlayerState(const PlayerStatePayload& in, const std::string& name, uint32_t sequence, uint32_t nowMs) {
        Use();
        if (in.playerId == 0 || in.playerId == net.local_id) return;
        if (!policy::WireSanitizer::IsValidWorldPos(in.posX, in.posY, in.posZ)) return;
        PlayerStatePayload sp = in;
        if (!policy::WireSanitizer::IsValidVelocity(sp.velX, sp.velY, sp.velZ)) sp.velX = sp.velY = sp.velZ = 0.0f;
        sp.heading = policy::WireSanitizer::SanitizeFinite(sp.heading, 0.0f, -360.0f, 360.0f);
        sp.aimX = policy::WireSanitizer::SanitizeFinite(sp.aimX, 0.0f, -12000.0f, 12000.0f);
        sp.aimY = policy::WireSanitizer::SanitizeFinite(sp.aimY, 0.0f, -12000.0f, 12000.0f);
        sp.aimZ = policy::WireSanitizer::SanitizeFinite(sp.aimZ, 0.0f, -500.0f, 4000.0f);
        auto& rp = players_.Players()[sp.playerId];
        if (!rp.stateSequence.Accept(sequence)) return;
        rp.playerId = sp.playerId;
        if (!name.empty()) rp.username = name;
        else if (rp.username.empty()) rp.username = "Player " + std::to_string(sp.playerId);
        rp.isHost = net.host_id != 0 && sp.playerId == net.host_id;
        if (rp.hasState && policy::RemoteAnimPolicy::ShouldResetPlayerPose(rp.state, sp, rp.poses.teleportSnapDist)) rp.poses.Clear();
        rp.state = sp;
        rp.hasState = true;
        rp.lastStateMs = nowMs;
        rp.episode = sp.episode;
        ext::RemotePlayerPose pose{};
        pose.posX = sp.posX; pose.posY = sp.posY; pose.posZ = sp.posZ;
        pose.velX = sp.velX; pose.velY = sp.velY; pose.velZ = sp.velZ;
        pose.heading = sp.heading;
        rp.poses.Push(pose, nowMs);
    }
    void RemovePlayer(uint32_t id) {
        Use();
        auto it = players_.Players().find(id);
        if (it == players_.Players().end()) return;
        players_.DestroyVisuals(it->second);
        players_.Players().erase(it);
    }
    void OnPedBatch(const PedBatchPayload& batch, uint32_t source, uint32_t sequence, uint32_t nowMs) {
        Use();
        if (!net.IsHost()) peds_.OnPedBatch(batch, source, sequence, nowMs, cutscene_);
    }
    void OnVehicleBatch(const VehicleBatchPayload& batch, uint32_t source, uint32_t nowMs) {
        Use();
        cars_.OnVehicleBatch(batch, source, net.local_id, net.host_id, net.IsHost(), nowMs, cutscene_);
    }
    void OnText(const char* text, uint32_t nowMs) {
        Use();
        if (!net.IsHost() && std::strncmp(text, "@SYS:", 5) == 0) peds_.OnGone(text + 5, nowMs);
    }

    void SetCutscene(bool active) { cutscene_ = active; }
    // Partner only and reversible: asks the game not to add local traffic and
    // pedestrians. Nothing that already exists is removed.
    void SetQuietPopulation(bool quiet) {
        Use();
        if (!quiet && quiet_) Density(1.0f);
        quiet_ = quiet;
    }

    // Script thread, once per frame, with a verified local player.
    void Tick(uint32_t nowMs, float dt, bool players, bool world) {
        Use();
        const iv::Ped me = iv::GetLocalPlayerPed();
        if (!net.IsConnected() || !iv::DoesCharExist(me)) return;
        const bool isHost = net.IsHost();
        if (players) players_.Update(nowMs, dt, me, studio_, net, isHost, false);
        if (!world) return;
        if (isHost) {
            peds_.PollHostTrackedPedShots(nowMs);
            if (nowMs - lastVehicles_ >= 66) { lastVehicles_ = nowMs; cars_.SendHostVehicleBatch(nowMs, me, net); }
            if (nowMs - lastPeds_ >= 66) { lastPeds_ = nowMs; peds_.SendHostPedBatch(nowMs, me, net); }
        } else {
            if (quiet_) Density(0.0f);
            peds_.UpdatePartnerSyncedPeds(nowMs, dt, me, net, players_.HasPendingModelLoad());
        }
        cars_.UpdateSyncedVehiclesKinematics(nowMs, dt, me, net, isHost, players_.HasPendingModelLoad());
    }
    // Takes back only what this session created.
    void Clear() {
        Use();
        players_.Cleanup();
        peds_.ResetAll();
        cars_.ResetAll();
        if (quiet_) Density(1.0f);
        quiet_ = false;
    }

    const std::unordered_map<uint32_t, RemotePlayer>& Players() const { return players_.Players(); }
    VehicleSyncHelper& Vehicles() { Use(); return cars_; }
    PedSyncHelper& Peds() { Use(); return peds_; }

private:
    void Use() { IVHooks::Instance().SetHost(&host_); }
    const RemotePlayer* Host() const { return players_.GetHost(net.IsHost()); }
    iv::Vehicle VehicleFor(uint32_t netId, bool isHost) const {
        if (const auto car = cars_.GetLocalVehicleByNetId(netId, isHost)) return car;
        return externalVehicle ? externalVehicle(netId) : 0;
    }
    void Anchors(std::vector<policy::EntityPriorityRanker::PlayerAnchor>& out) const {
        for (const auto& kv : players_.Players()) if (kv.second.hasState) out.push_back({kv.second.state.posX, kv.second.state.posY, kv.second.state.posZ});
    }
    static void Density(float value) {
        iv::SetCarDensityMultiplier(value);
        iv::SetRandomCarDensityMultiplier(value);
        iv::SetParkedCarDensityMultiplier(value);
        iv::SetPedDensityMultiplier(value);
        iv::SetScenarioPedDensityMultiplier(value, value);
    }

    NativeHost& host_;
    RemotePlayerSync players_;
    PedSyncHelper peds_;
    VehicleSyncHelper cars_;
    CharStudio studio_;
    telem::DeepCounters counters_;
    uint32_t nextNetId_ = 1000, lastVehicles_ = 0, lastPeds_ = 0;
    bool cutscene_ = false, quiet_ = false;
};

} // namespace gciv
