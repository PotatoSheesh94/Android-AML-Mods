#include <cassert>
#include "../include/swat_rappel_policy.h"

int main()
{
    using namespace policeai;

    assert(IsSwatRappelPositionSafe(100.0f, 30.0f));
    assert(!IsSwatRappelReady(100.0f, 30.0f, 0.5f, 0.2f,
        kSwatRappelRequiredHoverMs - 1));
    assert(IsSwatRappelReady(100.0f, 30.0f, 0.5f, 0.2f,
        kSwatRappelRequiredHoverMs));

    assert(!IsSwatRappelReady(100.0f, 30.0f,
        kSwatRappelMaxHorizontalSpeed + 0.1f, 0.2f, 5000));
    assert(!IsSwatRappelReady(100.0f, 30.0f,
        0.5f, kSwatRappelMaxVerticalSpeed + 0.1f, 5000));

    assert(!IsSwatRappelReady(kSwatRappelMaxHorizontalDistanceSquared + 1.0f,
        30.0f, 0.5f, 0.2f, 5000));
    assert(!IsSwatRappelReady(100.0f, kSwatRappelMinAltitude - 1.0f,
        0.5f, 0.2f, 5000));
    assert(!IsSwatRappelReady(100.0f, kSwatRappelMaxAltitude + 1.0f,
        0.5f, 0.2f, 5000));

    assert(IsSwatRappelReady(kSwatRappelMaxHorizontalDistanceSquared,
        kSwatRappelMinAltitude, kSwatRappelMaxHorizontalSpeed,
        kSwatRappelMaxVerticalSpeed, kSwatRappelRequiredHoverMs));
    return 0;
}
