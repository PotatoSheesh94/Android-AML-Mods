#include "service_siren_policy.h"

#include <cassert>
#include <cstdint>

int main() {
    using policeai::GetServiceSirenPhase;

    auto phase = GetServiceSirenPhase(0);
    assert(phase.cycleIndex == 0 && phase.phaseMs == 0 && !phase.fastTone);

    phase = GetServiceSirenPhase(2999);
    assert(!phase.fastTone);
    phase = GetServiceSirenPhase(3000);
    assert(phase.fastTone);
    phase = GetServiceSirenPhase(4099);
    assert(phase.fastTone);
    phase = GetServiceSirenPhase(4100);
    assert(!phase.fastTone);
    phase = GetServiceSirenPhase(5199);
    assert(phase.cycleIndex == 0 && !phase.fastTone);

    phase = GetServiceSirenPhase(5200);
    assert(phase.cycleIndex == 1 && phase.phaseMs == 0 && !phase.fastTone);
    phase = GetServiceSirenPhase(8200);
    assert(phase.cycleIndex == 1 && phase.fastTone);
    phase = GetServiceSirenPhase(9300);
    assert(phase.cycleIndex == 1 && !phase.fastTone);

    return 0;
}
