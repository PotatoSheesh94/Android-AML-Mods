#pragma once

#include <cstdint>
#include <signal.h>

namespace cjai
{
    bool InitializeCrashDiagnostics();
    void SetCrashStage(uint32_t stage);
    void SetCrashAiEnabled(bool enabled);
    void WriteCrashReport(const char* library, int signalNumber, int signalCode,
                          uintptr_t libraryBase, const mcontext_t* context);
}
