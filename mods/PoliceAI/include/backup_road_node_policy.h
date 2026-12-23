#pragma once

namespace policeai
{
    constexpr float kBackupRoadNodeMinDistanceSquared = 90.0f * 90.0f;
    constexpr float kBackupRoadNodeMaxDistanceSquared = 260.0f * 260.0f;
    constexpr float kBackupRoadNodeMaxHeightDifference = 14.0f;

    inline bool IsUsableBackupRoadNode(float distanceSquared, float heightDifference) noexcept
    {
        return distanceSquared >= kBackupRoadNodeMinDistanceSquared &&
            distanceSquared <= kBackupRoadNodeMaxDistanceSquared &&
            heightDifference <= kBackupRoadNodeMaxHeightDifference;
    }
}
