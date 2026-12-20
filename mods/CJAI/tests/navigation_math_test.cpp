#include "navigation_math.h"

#include <cassert>
#include <cmath>
#include <limits>

int main()
{
    using cjai::CalculateNavigationAxes;

    // Camera faces north. A target north is forward in GTA's negative up/down convention.
    auto forward = CalculateNavigationAxes({0.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, 1.0f});
    assert(forward.leftRight == 0);
    assert(forward.upDown == -127);

    // Target east is right.
    auto right = CalculateNavigationAxes({1.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, 1.0f});
    assert(right.leftRight == 127);
    assert(right.upDown == 0);

    // Target south is backward.
    auto backward = CalculateNavigationAxes({0.0f, -1.0f}, {1.0f, 0.0f}, {0.0f, 1.0f});
    assert(backward.upDown == 127);

    // A rotated camera changes the input axes but not the desired world direction.
    constexpr float halfRoot = 0.70710678118f;
    auto rotated = CalculateNavigationAxes(
        {0.0f, 1.0f},
        {halfRoot, -halfRoot},
        {halfRoot, halfRoot});
    assert(rotated.leftRight == -89);
    assert(rotated.upDown == -89);

    // Partial stick magnitude preserves analog walking speed.
    auto walking = CalculateNavigationAxes(
        {0.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, 1.0f}, 0.5f);
    assert(walking.leftRight == 0);
    assert(walking.upDown == -63);

    // Light jogging uses a stronger analog input than walking.
    auto jogging = CalculateNavigationAxes(
        {0.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, 1.0f}, 0.82f);
    assert(jogging.upDown == -104);

    // Sprint uses the full analog input. The native sprint button is handled by the game backend.
    auto sprinting = CalculateNavigationAxes(
        {0.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, 1.0f}, 1.0f);
    assert(sprinting.upDown == -127);

    // Input magnitude is clamped to the physical stick range.
    auto clamped = CalculateNavigationAxes(
        {0.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, 1.0f}, 2.0f);
    assert(clamped.upDown == -127);

    // Invalid or zero vectors fail closed.
    auto invalid = CalculateNavigationAxes(
        {0.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, 1.0f});
    assert(invalid.leftRight == 0 && invalid.upDown == 0);

    auto nonFinite = CalculateNavigationAxes(
        {std::numeric_limits<float>::quiet_NaN(), 1.0f},
        {1.0f, 0.0f}, {0.0f, 1.0f});
    assert(nonFinite.leftRight == 0 && nonFinite.upDown == 0);

    return 0;
}
