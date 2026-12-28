#pragma once

#include <cstddef>
#include <cstdint>

namespace policeai
{
    enum class TacticalOfficerRole : uint8_t
    {
        Driver,
        Advance,
        Flank,
        Perimeter,
        Patrol
    };

    inline TacticalOfficerRole SelectTacticalOfficerRole(
        std::size_t squadIndex, bool currentlyDriving) noexcept
    {
        if (currentlyDriving)
            return TacticalOfficerRole::Driver;
        switch (squadIndex % 4)
        {
            case 0: return TacticalOfficerRole::Advance;
            case 1: return TacticalOfficerRole::Flank;
            case 2: return TacticalOfficerRole::Perimeter;
            default: return TacticalOfficerRole::Patrol;
        }
    }

    struct TacticalOffset
    {
        float x;
        float y;
    };

    // Compact diamond formation keeps military officers around the protected
    // player without stacking every soldier on the same follow coordinate.
    inline TacticalOffset SelectMilitaryFormationOffset(std::size_t slot) noexcept
    {
        switch (slot % 8)
        {
            case 0: return {-3.5f, -5.0f};
            case 1: return { 3.5f, -5.0f};
            case 2: return {-6.0f, -1.0f};
            case 3: return { 6.0f, -1.0f};
            case 4: return {-3.5f,  4.0f};
            case 5: return { 3.5f,  4.0f};
            case 6: return {-8.0f, -5.0f};
            default:return { 8.0f, -5.0f};
        }
    }

    constexpr uint64_t kDistantSquadRecoveryScanIntervalMs = 1500;
    constexpr uint64_t kMissingOfficerGraceMs = 15000;
    constexpr uint64_t kTacticalPositionRefreshMs = 4500;
    constexpr uint64_t kAreaSecureQuietPeriodMs = 10000;

    inline bool ShouldRunDistantSquadRecoveryScan(
        uint64_t nowMs, uint64_t lastScanAtMs) noexcept
    {
        return lastScanAtMs == 0 || nowMs < lastScanAtMs ||
            nowMs - lastScanAtMs >= kDistantSquadRecoveryScanIntervalMs;
    }

    inline bool ShouldRetainTemporarilyMissingOfficer(
        uint64_t nowMs, uint64_t firstMissingAtMs) noexcept
    {
        return firstMissingAtMs == 0 || nowMs < firstMissingAtMs ||
            nowMs - firstMissingAtMs < kMissingOfficerGraceMs;
    }

    inline bool ShouldRefreshTacticalPosition(
        uint64_t nowMs, uint64_t lastIssuedAtMs,
        bool targetChanged, bool positionChanged) noexcept
    {
        if (targetChanged || positionChanged || lastIssuedAtMs == 0 ||
            nowMs < lastIssuedAtMs)
            return true;
        return nowMs - lastIssuedAtMs >= kTacticalPositionRefreshMs;
    }

    inline bool ShouldMarkAreaSecured(
        bool hasActiveThreat, uint64_t nowMs,
        uint64_t lastThreatAtMs) noexcept
    {
        return !hasActiveThreat && lastThreatAtMs != 0 &&
            nowMs >= lastThreatAtMs &&
            nowMs - lastThreatAtMs >= kAreaSecureQuietPeriodMs;
    }

    inline bool ShouldRequestNearbySquadReinforcement(
        bool hasActiveThreat, bool squadAlreadyResponding,
        bool reinforcementAlreadyQueued, uint64_t nowMs,
        uint64_t lastReinforcementAtMs, uint64_t cooldownMs) noexcept
    {
        if (!hasActiveThreat || squadAlreadyResponding ||
            reinforcementAlreadyQueued)
            return false;
        return lastReinforcementAtMs == 0 || nowMs < lastReinforcementAtMs ||
            nowMs - lastReinforcementAtMs >= cooldownMs;
    }

    constexpr uint64_t kMissingResponseVehicleGraceMs = 3000;
    inline bool ShouldReplaceMissingGroundVehicle(
        uint64_t nowMs, uint64_t missingSinceMs,
        bool playerNearLastPosition, bool responseAlreadyArrived,
        bool isAirOrWaterVehicle) noexcept
    {
        return missingSinceMs != 0 && nowMs >= missingSinceMs &&
            nowMs - missingSinceMs >= kMissingResponseVehicleGraceMs &&
            playerNearLastPosition && !responseAlreadyArrived &&
            !isAirOrWaterVehicle;
    }

    inline bool ShouldReplaceMissingAirSupport(
        uint64_t nowMs, uint64_t missingSinceMs,
        bool playerNearLastPosition, bool helicopterLeaving) noexcept
    {
        return missingSinceMs != 0 && nowMs >= missingSinceMs &&
            nowMs - missingSinceMs >= kMissingResponseVehicleGraceMs &&
            playerNearLastPosition && !helicopterLeaving;
    }
}
