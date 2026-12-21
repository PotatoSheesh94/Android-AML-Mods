#pragma once

// Writes fatal native signal details to Download/policeai.log.
#include <cstddef>
void InitializePoliceCrashLogger();
size_t RefreshPoliceCrashLoggerModuleRanges();
void ShutdownPoliceCrashLogger();
