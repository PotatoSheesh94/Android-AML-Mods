#include "gang_interaction_policy.h"

#include <cassert>
#include <cstdint>

int main()
{
    using cjai::GangInteractionCandidate;
    using cjai::FindClosestGangInteractionCandidate;

    constexpr uintptr_t player = 1;
    constexpr int groveStreet = 8;
    constexpr int gameCreated = 1;

    const GangInteractionCandidate candidates[] = {
        {player, groveStreet, gameCreated, 100.0f, false, 20.0f},
        {2, 7, gameCreated, 100.0f, false, 18.0f},
        {3, groveStreet, gameCreated, 100.0f, false, 64.0f},
        {4, groveStreet, gameCreated, 0.0f, false, 25.0f},
        {5, groveStreet, gameCreated, 100.0f, true, 25.0f},
        {6, groveStreet, gameCreated, 100.0f, false, 9.0f},
        {7, groveStreet, gameCreated, 100.0f, false, 121.0f},
        {8, groveStreet, 2, 100.0f, false, 25.0f},
        {9, groveStreet, gameCreated, 100.0f, false, 36.0f},
        {10, groveStreet, gameCreated, 100.0f, false, 25.0f},
    };

    assert(FindClosestGangInteractionCandidate(
        candidates, 10, player, groveStreet, gameCreated, 16.0f, 100.0f) == 9);

    assert(FindClosestGangInteractionCandidate(
        candidates, 7, player, groveStreet, gameCreated, 16.0f, 100.0f) == 2);

    assert(FindClosestGangInteractionCandidate(
        nullptr, 10, player, groveStreet, gameCreated, 16.0f, 100.0f) == -1);

    assert(FindClosestGangInteractionCandidate(
        candidates, 10, 0, groveStreet, gameCreated, 16.0f, 100.0f) == -1);

    assert(FindClosestGangInteractionCandidate(
        candidates, 10, player, groveStreet, gameCreated, 100.0f, 16.0f) == -1);

    const GangInteractionCandidate rangeBoundaries[] = {
        {11, groveStreet, gameCreated, 100.0f, false, 1.0f},
        {12, groveStreet, gameCreated, 100.0f, false, 324.0f},
        {13, groveStreet, gameCreated, 100.0f, false, 324.1f},
        {14, groveStreet, gameCreated, 100.0f, false, 0.9f},
    };
    assert(FindClosestGangInteractionCandidate(
        rangeBoundaries, 4, player, groveStreet, gameCreated, 1.0f, 324.0f) == 0);
    assert(FindClosestGangInteractionCandidate(
        rangeBoundaries + 1, 3, player, groveStreet, gameCreated, 1.0f, 324.0f) == 0);

    const GangInteractionCandidate noEligible[] = {
        {2, 7, gameCreated, 100.0f, false, 20.0f},
        {3, groveStreet, gameCreated, -1.0f, false, 20.0f},
        {4, groveStreet, gameCreated, 100.0f, true, 20.0f},
        {5, groveStreet, 2, 100.0f, false, 20.0f},
        {6, groveStreet, gameCreated, 100.0f, false, 101.0f},
    };
    assert(FindClosestGangInteractionCandidate(
        noEligible, 5, player, groveStreet, gameCreated, 16.0f, 100.0f) == -1);

    return 0;
}
