#include "crash_diagnostics.h"

#include <atomic>
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <unistd.h>

#include <mod/amlmod.h>
#include <mod/logger.h>

namespace
{
    constexpr size_t kCrashPathCapacity = 512;
    int gCrashLogFd = -1;
    std::atomic<uint32_t> gCrashStage{0};
    std::atomic<bool> gCrashAiEnabled{false};

    void WriteAll(const char* data, size_t length)
    {
        if (gCrashLogFd < 0 || !data)
            return;

        while (length > 0)
        {
            const ssize_t written = write(gCrashLogFd, data, length);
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

    void WriteText(const char* value)
    {
        if (!value)
            value = "<unknown>";
        size_t length = 0;
        while (value[length] != '\0')
            ++length;
        WriteAll(value, length);
    }

    void WriteUnsigned(uint64_t value, unsigned int base)
    {
        char buffer[32];
        size_t position = sizeof(buffer);
        const char* digits = "0123456789ABCDEF";
        do
        {
            buffer[--position] = digits[value % base];
            value /= base;
        } while (value != 0 && position > 0);
        WriteAll(buffer + position, sizeof(buffer) - position);
    }

    void WriteHex(const char* label, uint64_t value)
    {
        WriteText(label);
        WriteText("0x");
        WriteUnsigned(value, 16);
        WriteText("\n");
    }

    void WriteDecimal(const char* label, int value)
    {
        WriteText(label);
        if (value < 0)
        {
            WriteText("-");
            WriteUnsigned(static_cast<uint64_t>(-static_cast<int64_t>(value)), 10);
        }
        else
        {
            WriteUnsigned(static_cast<uint64_t>(value), 10);
        }
        WriteText("\n");
    }

    const char* StageName(uint32_t stage)
    {
        switch (stage)
        {
            case 1: return "mod-load";
            case 2: return "target-validation";
            case 3: return "backend-initialization";
            case 4: return "overlay-initialization";
            case 5: return "ai-enabled";
            case 6: return "ai-stopped";
            case 7: return "backend-ready";
            case 10: return "pedestrian-node-lookup";
            case 11: return "native-pedestrian-path-search";
            case 12: return "navigation-update";
            case 14: return "legacy-sprint-input-hook";
            case 19: return "player-ped-process-control";
            case 20: return "native-wander-task-allocation";
            case 21: return "native-wander-task-constructor";
            case 22: return "native-wander-task-install";
            case 23: return "native-wander-task-running";
            default: return "unknown";
        }
    }
}

namespace cjai
{
    bool InitializeCrashDiagnostics()
    {
        if (gCrashLogFd >= 0)
            return true;
        if (!aml)
            return false;

        const char* basePath = aml->GetAndroidDataPath();
        if (!basePath || basePath[0] == '\0')
            basePath = aml->GetDataPath();
        if (!basePath || basePath[0] == '\0')
            basePath = aml->GetConfigPath();
        if (!basePath || basePath[0] == '\0')
        {
            if (logger)
                logger->Print(LogP_Warn, "Crash diagnostics could not resolve an app-private data directory.");
            return false;
        }

        char path[kCrashPathCapacity];
        const int length = std::snprintf(path, sizeof(path), "%s/cjai_crash.log", basePath);
        if (length <= 0 || static_cast<size_t>(length) >= sizeof(path))
        {
            if (logger)
                logger->Print(LogP_Warn, "Crash diagnostics path is too long.");
            return false;
        }

        gCrashLogFd = open(path, O_CREAT | O_WRONLY | O_APPEND | O_CLOEXEC, 0600);
        if (gCrashLogFd < 0)
        {
            if (logger)
                logger->Print(LogP_Warn, "Could not open CJ AI crash log in the app-private data directory.");
            return false;
        }

        if (logger)
            logger->Print(LogP_Info, "CJ AI crash log: %s", path);
        return true;
    }

    void SetCrashStage(uint32_t stage)
    {
        gCrashStage.store(stage, std::memory_order_relaxed);
    }

    void SetCrashAiEnabled(bool enabled)
    {
        gCrashAiEnabled.store(enabled, std::memory_order_relaxed);
    }

    void WriteCrashReport(const char* library, int signalNumber, int signalCode,
                          uintptr_t libraryBase, const mcontext_t* context)
    {
        if (gCrashLogFd < 0)
            return;

        WriteText("\n===== CJ AI FATAL CRASH =====\n");
        WriteText("Library: ");
        WriteText(library);
        WriteText("\n");
        WriteDecimal("Signal: ", signalNumber);
        WriteDecimal("Signal code: ", signalCode);
        WriteHex("Library base: ", static_cast<uint64_t>(libraryBase));
        WriteText("Last CJ AI stage: ");
        WriteText(StageName(gCrashStage.load(std::memory_order_relaxed)));
        WriteText("\nCJ AI enabled: ");
        WriteText(gCrashAiEnabled.load(std::memory_order_relaxed) ? "yes\n" : "no\n");

        if (!context)
        {
            WriteText("Register context: unavailable\n");
        }
#if defined(__aarch64__)
        else
        {
            WriteHex("Fault address: ", static_cast<uint64_t>(context->fault_address));
            WriteHex("PC: ", static_cast<uint64_t>(context->pc));
            WriteHex("SP: ", static_cast<uint64_t>(context->sp));
            WriteHex("PSTATE: ", static_cast<uint64_t>(context->pstate));
            WriteHex("LR: ", static_cast<uint64_t>(context->regs[30]));
            WriteHex("FP: ", static_cast<uint64_t>(context->regs[29]));
            for (unsigned int i = 0; i < 8; ++i)
            {
                WriteText("X");
                WriteUnsigned(i, 10);
                WriteText(": ");
                WriteText("0x");
                WriteUnsigned(static_cast<uint64_t>(context->regs[i]), 16);
                WriteText("\n");
            }
        }
#else
        else
        {
            WriteText("Register context: available but not decoded for this ABI\n");
        }
#endif
        WriteText("===== END CJ AI CRASH =====\n");
    }
}
