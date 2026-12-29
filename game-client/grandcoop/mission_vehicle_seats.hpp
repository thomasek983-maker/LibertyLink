// SPDX-License-Identifier: MIT
// Copyright (c) 2026 BreadChaser. Taken from GrandCoopIV commit 04eabbbec111,
// src/client/mission_vehicle_seats.hpp; see third_party/grandcoopiv/LICENSE.
// Left out: native detours and the script-thread address. Without them the
// host never reserves a mission seat, so Claims() is always empty.
#pragma once

#include "../shared/mission_seat_policy.hpp"
#include "../shared/sync_policies.hpp"
#include "iv_natives.hpp"
#include "net_client.hpp"

#include <algorithm>
#include <array>
#include <unordered_map>

namespace gciv {

class MissionVehicleSeats {
public:
    static MissionVehicleSeats& Instance() {
        static MissionVehicleSeats seats;
        return seats;
    }

    uint16_t ReceivedClaims(uint32_t netId, uint32_t nowMs) const {
        const auto it = receivedClaims_.find(netId);
        if (it == receivedClaims_.end() || nowMs - it->second.receivedMs >= 2200u) return 0;
        return it->second.mask;
    }

    uint16_t Claims(iv::Vehicle vehicle, uint32_t nowMs) const {
        auto it = claims_.find(vehicle);
        if (it == claims_.end()) return 0;
        uint16_t result = 0;
        for (int i = 0; i < 9; ++i) {
            if (policy::MissionSeatPolicy::IsActive(it->second.requestedAt[i], nowMs)) result |= 1u << i;
        }
        return result;
    }

    static iv::Ped Occupant(iv::Vehicle vehicle, int seat) {
        iv::Ped ped = 0;
        if (seat == -1) iv::GetDriverOfCar(vehicle, &ped);
        else if (seat >= 0 && seat < 8) iv::GetCharInCarPassengerSeat(vehicle, static_cast<uint32_t>(seat), &ped);
        return ped;
    }

    static int SeatOf(iv::Vehicle vehicle, iv::Ped ped) {
        using Seat = policy::MissionSeatPolicy;
        if (Occupant(vehicle, Seat::kDriver) == ped) return Seat::kDriver;
        for (uint32_t seat = 0; seat < PassengerCount(vehicle); ++seat) {
            if (Occupant(vehicle, static_cast<int>(seat)) == ped) return static_cast<int>(seat);
        }
        return Seat::kNoSeat;
    }

    static void YieldSeat(iv::Ped ped, iv::Vehicle vehicle, uint16_t blocked) {
        using Seat = policy::MissionSeatPolicy;
        const uint32_t count = PassengerCount(vehicle);
        for (uint32_t seat = 0; seat < count; ++seat) {
            if (!iv::IsCarPassengerSeatFree(vehicle, seat)) blocked |= Seat::SeatBit(static_cast<int>(seat));
        }
        const int alternate = Seat::AlternatePassenger(count, blocked);
        iv::ClearCharTasks(ped);
        if (alternate >= 0) {
            iv::WarpCharIntoCarAsPassenger(ped, vehicle, static_cast<uint32_t>(alternate));
            if (Occupant(vehicle, alternate) == ped) return;
        }
        if (!iv::IsCharInCar(ped, vehicle)) return;
        float x = 0, y = 0, z = 0;
        iv::GetOffsetFromCarInWorldCoords(vehicle, 2.5f, 0.0f, 0.4f, &x, &y, &z);
        iv::WarpCharFromCarToCoord(ped, x, y, policy::PedVerticalSyncPolicy::CenterZToFeetZ(z));
    }

private:
    static uint32_t PassengerCount(iv::Vehicle vehicle) {
        uint32_t count = 0;
        iv::GetMaximumNumberOfPassengers(vehicle, &count);
        return std::min(count, 8u);
    }


    struct Reservation {
        std::array<uint32_t, 9> requestedAt{};
    };
    struct RemoteReservation {
        uint16_t mask = 0;
        uint32_t receivedMs = 0;
    };
    std::unordered_map<iv::Vehicle, Reservation> claims_;
    std::unordered_map<uint32_t, RemoteReservation> receivedClaims_;
};

} // namespace gciv
