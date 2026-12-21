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
            std::snprintf(line, sizeof(line), "[CJ AI] ");

        const size_t actualPrefix = std::strlen(line);
        const size_t available = sizeof(line) - actualPrefix - 2;
        std::snprintf(line + actualPrefix, available + 1, "%s", message);
        size_t lineLength = std::strlen(line);
        if (lineLength == 0 || line[lineLength - 1] != '\n')
            line[lineLength++] = '\n';
        line[lineLength] = '\0';

        __android_log_write(ANDROID_LOG_INFO, "CJ AI", line);
        if (gRuntimeLogFd >= 0 && WriteAll(line, lineLength))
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
            WriteLineLocked("Private runtime log initialized. Waiting for public Downloads access.");
            __android_log_print(ANDROID_LOG_INFO, "CJ AI",
                                "Private runtime log path: %s", gRuntimeLogPath);
            if (logger)
                logger->Print(LogP_Info, "CJ AI private runtime log: %s", gRuntimeLogPath);
            return true;
        }

        __android_log_print(ANDROID_LOG_ERROR, "CJ AI",
                            "Could not open private cjai.log in AML data or config paths. errno=%d",
                            lastError);
        if (logger)
            logger->Print(LogP_Error,
                          "CJ AI could not create private cjai.log. errno=%d", lastError);
        return false;
    }

    void AdoptRuntimeLogFd(int fd, const char* path)
    {
        if (fd < 0)
        {
            __android_log_write(ANDROID_LOG_ERROR, "CJ AI",
                                "Downloads log descriptor was invalid. Keeping the private log.");
            return;
        }

        std::lock_guard<std::mutex> lock(gRuntimeLogMutex);
        if (gRuntimeLogFd >= 0)
            close(gRuntimeLogFd);
        gRuntimeLogFd = fd;
        std::snprintf(gRuntimeLogPath, sizeof(gRuntimeLogPath), "%s",
                      path ? path : "/storage/emulated/0/Download/cjai.log");
        WriteLineLocked("===== CJ AI public Downloads log initialized =====");
        WriteLineLocked("CJ AI is now saving readable diagnostics to the shared Downloads folder.");
        __android_log_print(ANDROID_LOG_INFO, "CJ AI",
                            "Public runtime log path: %s", gRuntimeLogPath);
        if (logger)
            logger->Print(LogP_Info, "CJ AI runtime log is saving to %s", gRuntimeLogPath);
    }

    void LogRuntime(const char* message)
    {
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
