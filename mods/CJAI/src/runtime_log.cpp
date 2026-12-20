#include "runtime_log.h"

#include <android/log.h>
#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <ctime>
#include <cstring>
#include <mutex>
#include <fcntl.h>
#include <unistd.h>

#include <mod/amlmod.h>
#include <mod/logger.h>

namespace
{
    constexpr size_t kPathCapacity = 512;
    constexpr size_t kLineCapacity = 1536;
    int gRuntimeLogFd = -1;
    std::mutex gRuntimeLogMutex;
    char gRuntimeLogPath[kPathCapacity] = {};

    bool WriteAll(const char* data, size_t length)
    {
        while (gRuntimeLogFd >= 0 && length > 0)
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

            const int writeError = errno;
            __android_log_print(ANDROID_LOG_ERROR, "CJ AI",
                                "Runtime log file write failed for %s: errno=%d",
                                gRuntimeLogPath, writeError);
            close(gRuntimeLogFd);
            gRuntimeLogFd = -1;
            return false;
        }
        return gRuntimeLogFd >= 0;
    }

    void WriteLineLocked(const char* message)
    {
        if (!message)
            message = "<null>";

        const std::time_t now = std::time(nullptr);
        std::tm localTime{};
        localtime_r(&now, &localTime);

        char line[kLineCapacity];
        const size_t prefixLength = std::strftime(
            line, sizeof(line), "%Y-%m-%d %H:%M:%S [CJ AI] ", &localTime);
        if (prefixLength == 0)
        {
            std::snprintf(line, sizeof(line), "[CJ AI] ");
        }

        const size_t actualPrefix = std::strlen(line);
        const size_t available = sizeof(line) - actualPrefix - 2;
        std::snprintf(line + actualPrefix, available + 1, "%s", message);
        size_t lineLength = std::strlen(line);
        if (lineLength == 0 || line[lineLength - 1] != '\n')
            line[lineLength++] = '\n';
        line[lineLength] = '\0';

        // Android logcat remains available if scoped storage or a path issue
        // prevents the persistent file from being written.
        __android_log_write(ANDROID_LOG_INFO, "CJ AI", line);

        if (gRuntimeLogFd >= 0)
        {
            if (WriteAll(line, lineLength))
                fsync(gRuntimeLogFd);
        }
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
        {
            __android_log_write(ANDROID_LOG_ERROR, "CJ AI",
                                "Runtime log initialization failed: AML interface is null.");
            return false;
        }

        const char* candidates[] = {
            aml->GetAndroidDataPath(),
            aml->GetDataPath(),
            aml->GetConfigPath()
        };

        int lastError = 0;
        for (const char* basePath : candidates)
        {
            if (!basePath || basePath[0] == '\0')
                continue;

            char path[kPathCapacity];
            const int length = std::snprintf(path, sizeof(path), "%s/cjai.log", basePath);
            if (length <= 0 || static_cast<size_t>(length) >= sizeof(path))
                continue;

            const int fd = open(path, O_CREAT | O_WRONLY | O_APPEND | O_CLOEXEC, 0600);
            if (fd < 0)
            {
                lastError = errno;
                continue;
            }

            gRuntimeLogFd = fd;
            std::snprintf(gRuntimeLogPath, sizeof(gRuntimeLogPath), "%s", path);
            WriteLineLocked("===== CJ AI session started =====");
            WriteLineLocked("Runtime log initialized. Normal startup and gameplay events follow.");
            __android_log_print(ANDROID_LOG_INFO, "CJ AI",
                                "Persistent runtime log path: %s", gRuntimeLogPath);
            if (logger)
                logger->Print(LogP_Info, "CJ AI runtime log: %s", gRuntimeLogPath);
            return true;
        }

        __android_log_print(ANDROID_LOG_ERROR, "CJ AI",
                            "Could not open cjai.log in AML data, Android data, or config paths. errno=%d",
                            lastError);
        if (logger)
            logger->Print(LogP_Error,
                          "CJ AI could not create cjai.log in AML data, Android data, or config paths. errno=%d",
                          lastError);
        return false;
    }

    void LogRuntime(const char* message)
    {
        // AML may not have finished publishing its interface or writable paths
        // when ON_MOD_LOAD first runs. Retry initialization on later events.
        // InitializeRuntimeLog owns the mutex, so call it before taking the
        // lock used by WriteLineLocked.
        if (gRuntimeLogFd < 0)
            InitializeRuntimeLog();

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
