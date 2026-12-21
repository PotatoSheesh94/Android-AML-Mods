#pragma once

namespace cjai
{
    bool InitializeRuntimeLog();
    void AdoptRuntimeLogFd(int fd, const char* path);
    void LogRuntime(const char* message);
    void LogRuntimef(const char* format, ...);
    void ShutdownRuntimeLog();
}
