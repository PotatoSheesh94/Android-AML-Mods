#pragma once

#include <cstdint>

namespace policeai {

constexpr uint64_t kServiceSirenCycleMs = 5200;
constexpr uint64_t kServiceSirenFastStartMs = 3000;
constexpr uint64_t kServiceSirenFastDurationMs = 1100;

struct ServiceSirenPhase {
    uint64_t cycleIndex = 0;
    uint64_t phaseMs = 0;
    bool fastTone = false;
};

constexpr ServiceSirenPhase GetServiceSirenPhase(uint64_t elapsedMs) {
    const uint64_t cycleIndex = elapsedMs / kServiceSirenCycleMs;
    const uint64_t phaseMs = elapsedMs % kServiceSirenCycleMs;
    return {
        cycleIndex,
        phaseMs,
        phaseMs >= kServiceSirenFastStartMs &&
            phaseMs < kServiceSirenFastStartMs + kServiceSirenFastDurationMs
    };
}

}  // namespace policeai
