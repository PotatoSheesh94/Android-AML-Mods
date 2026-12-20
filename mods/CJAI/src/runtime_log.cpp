#include "runtime_log.h"

#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <ctime>
#include <mutex>
#include <fcntl.h>
#include <unistd.h>

#include <mod/amlmod.h>
#include <mod/logger.h>

namespace
{
    constexpr size_t kPathCapacity = 512;
    int gRuntimeLogFd = -1;
    std::mutex gRuntimeLogMutex;

    void WriteAll(const char* data, size_t length)
    {
        while (length > 0)
        {
            const ssize_t written = write(gRuntimeLogFd, data, length);
            if (written > 0)
            {
                data += written;
                length -= static_cast<size_t>(written);
                continue;
            }
            if (written < 0 && errno == EINTR)
                continue;
            break;
        }
    }

    void WriteLineLocked(const char* message)
    {
        if (gRuntimeLogFd < 0)
            return;

        const std::time_t now = std::time(nullptr);
        std::tm localTime{};
        localtime_r(&now, &localTime);
        char timestamp[32];
        const size_t timestampLength =
            std::strftime(timestamp, sizeof(timestamp), "%Y-%m-%d %H:%M:%S", &localTime);
        if (timestampLength > 0)
            WriteAll(timestamp, timestampLength);
        WriteAll(" [CJ AI] ", 9);

        if (!message)
            message = "<null>";
        size_t length = 0;
        while (message[length] != '\0')
            ++length;
        WriteAll(message, length);
        if (length == 0 || message[length - 1] != '\n')
            WriteAll("\n", 1);
        fsync(gRuntimeLogFd);
    }
}

namespace cjai
{
    bool InitializeRuntimeLog()
    {
        std::lock_guard<std::mutex> lock(gRuntimeLogMutex);
        if (gRuntimeLogFd >= 0)
            return true;
        if (!aml)
            return false;

        const char* basePath = aml->GetAndroidDataPath();
        if (!basePath || basePath[0] == '\0')
            basePath = aml->GetDataPath();
        if (!basePath || basePath[0] == '\0')
            basePath = aml->GetConfigPath();
        if (!basePath || basePath[0] == '\0')
            return false;

        char path[kPathCapacity];
        const int length = std::snprintf(path, sizeof(path), "%s/cjai.log", basePath);
        if (length <= 0 || static_cast<size_t>(length) >= sizeof(path))
            return false;

        gRuntimeLogFd = open(path, O_CREAT | O_WRONLY | O_APPEND | O_CLOEXEC, 0600);
        if (gRuntimeLogFd < 0)
            return false;

        WriteLineLocked("===== CJ AI session started =====");
        WriteLineLocked("Runtime log initialized. This file records normal startup and gameplay events, not crash dumps.");
        if (logger)
            logger->Print(LogP_Info, "CJ AI runtime log: %s", path);
        return true;
    }

    void LogRuntime(const char* message)
    {
        std::lock_guard<std::mutex> lock(gRuntimeLogMutex);
        WriteLineLocked(message);
    }

    void LogRuntimef(const char* format, ...)
    {
        if (!format)
            return;
        char message[1024];
        va_list args;
        va_start(args, format);
        std::vsnprintf(message, sizeof(message), format, args);
        va_end(args);
        LogRuntime(message);
    }

    void ShutdownRuntimeLog()
    {
        std::lock_guard<std::mutex> lock(gRuntimeLogMutex);
        if (gRuntimeLogFd >= 0)
        {
            WriteLineLocked("===== CJ AI session ended =====");
            close(gRuntimeLogFd);
            gRuntimeLogFd = -1;
        }
    }
}
