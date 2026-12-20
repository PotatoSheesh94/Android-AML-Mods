#include "gang_interaction_policy.h"

#include <cassert>
#include <cstdint>

int main()
{
    using cjai::GangInteractionCandidate;
    using cjai::FindClosestGangInteractionCandidate;

    constexpr uintptr_t player = 1;
    constexpr int groveStreet = 8;

    const GangInteractionCandidate candidates[] = {
        {player, groveStreet, 100.0f, false, 20.0f},
        {2, 7, 100.0f, false, 18.0f},
        {3, groveStreet, 100.0f, false, 64.0f},
        {4, groveStreet, 0.0f, false, 25.0f},
        {5, groveStreet, 100.0f, true, 25.0f},
        {6, groveStreet, 100.0f, false, 9.0f},
        {7, groveStreet, 100.0f, false, 121.0f},
        {8, groveStreet, 100.0f, false, 36.0f},
        {9, groveStreet, 100.0f, false, 25.0f},
    };

    assert(FindClosestGangInteractionCandidate(
        candidates, 9, player, groveStreet, 16.0f, 100.0f) == 8);

    assert(FindClosestGangInteractionCandidate(
        candidates, 7, player, groveStreet, 16.0f, 100.0f) == 2);

    assert(FindClosestGangInteractionCandidate(
        nullptr, 9, player, groveStreet, 16.0f, 100.0f) == -1);

    assert(FindClosestGangInteractionCandidate(
        candidates, 9, 0, groveStreet, 16.0f, 100.0f) == -1);

    assert(FindClosestGangInteractionCandidate(
        candidates, 9, player, groveStreet, 100.0f, 16.0f) == -1);

    const GangInteractionCandidate noEligible[] = {
        {2, 7, 100.0f, false, 20.0f},
        {3, groveStreet, -1.0f, false, 20.0f},
        {4, groveStreet, 100.0f, true, 20.0f},
        {5, groveStreet, 100.0f, false, 101.0f},
    };
    assert(FindClosestGangInteractionCandidate(
        noEligible, 4, player, groveStreet, 16.0f, 100.0f) == -1);

    return 0;
}
