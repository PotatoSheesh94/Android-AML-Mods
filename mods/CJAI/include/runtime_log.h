#pragma once

namespace cjai
{
    bool InitializeRuntimeLog();
    void LogRuntime(const char* message);
    void LogRuntimef(const char* format, ...);
    void ShutdownRuntimeLog();
}
