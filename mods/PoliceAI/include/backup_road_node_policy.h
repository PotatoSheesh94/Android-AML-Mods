#pragma once

namespace policeai
{
    // Keep response vehicles within the local streamed collision area.
    constexpr float kBackupRoadNodeMinDistanceSquared = 20.0f * 20.0f;
    constexpr float kBackupRoadNodeMaxDistanceSquared = 80.0f * 80.0f;
    constexpr float kBackupRoadNodeMaxHeightDifference = 14.0f;

    inline bool IsUsableBackupRoadNode(float distanceSquared, float heightDifference) noexcept
    {
        return distanceSquared >= kBackupRoadNodeMinDistanceSquared &&
            distanceSquared <= kBackupRoadNodeMaxDistanceSquared &&
            heightDifference <= kBackupRoadNodeMaxHeightDifference;
    }
}
