#pragma once

// Writes fatal native signal details to Download/policeai.log.
#include <cstddef>
void InitializePoliceCrashLogger();
void SetPoliceCrashStage(int stage);
size_t RefreshPoliceCrashLoggerModuleRanges();
void ShutdownPoliceCrashLogger();
