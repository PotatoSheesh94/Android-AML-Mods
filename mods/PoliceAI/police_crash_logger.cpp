#include "police_crash_logger.h"

#include <cerrno>
#include <csignal>
#include <cstdint>
#include <fcntl.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <unistd.h>
#include <ucontext.h>

namespace
{
    constexpr int kFatalSignals[] = {SIGSEGV, SIGABRT, SIGBUS, SIGILL, SIGFPE};
    constexpr const char* kLogPaths[] = {
        "/storage/emulated/0/Download/policeai.log",
        "/sdcard/Download/policeai.log"
    };

    int g_crashLogFd = -1;
    struct sigaction g_previousActions[NSIG]{};
    volatile sig_atomic_t g_installed[NSIG]{};

    void AppendText(char* output, size_t capacity, size_t& length, const char* value)
    {
        if (!value)
            return;
        while (*value && length + 1 < capacity)
            output[length++] = *value++;
    }

    void AppendUnsigned(char* output, size_t capacity, size_t& length, uint64_t value, unsigned base)
    {
        char digits[24];
        size_t count = 0;
        do
        {
            const unsigned digit = (unsigned)(value % base);
            digits[count++] = (char)(digit < 10 ? '0' + digit : 'a' + digit - 10);
            value /= base;
        } while (value && count < sizeof(digits));

        while (count && length + 1 < capacity)
            output[length++] = digits[--count];
    }

    void WriteAll(int fd, const char* data, size_t size)
    {
        while (size)
        {
            const ssize_t written = write(fd, data, size);
            if (written > 0)
            {
                data += written;
                size -= (size_t)written;
                continue;
            }
            if (written < 0 && errno == EINTR)
                continue;
            break;
        }
    }

    void PoliceFatalSignalHandler(int signalNumber, siginfo_t* info, void* context)
    {
        if (g_crashLogFd >= 0)
        {
            char line[320];
            size_t length = 0;
            AppendText(line, sizeof(line), length, "FATAL: native crash captured. signal=");
            AppendUnsigned(line, sizeof(line), length, (uint64_t)signalNumber, 10);
            AppendText(line, sizeof(line), length, " code=");
            AppendUnsigned(line, sizeof(line), length,
                info ? (uint64_t)(uint32_t)info->si_code : 0, 10);
            AppendText(line, sizeof(line), length, " fault_address=0x");
            AppendUnsigned(line, sizeof(line), length,
                info ? (uint64_t)(uintptr_t)info->si_addr : 0, 16);
            uintptr_t pc = 0;
            uintptr_t lr = 0;
            uintptr_t sp = 0;
            if (context)
            {
                const ucontext_t* uc = static_cast<const ucontext_t*>(context);
#if defined(__aarch64__)
                pc = (uintptr_t)uc->uc_mcontext.pc;
                lr = (uintptr_t)uc->uc_mcontext.regs[30];
                sp = (uintptr_t)uc->uc_mcontext.sp;
#elif defined(__arm__)
                pc = (uintptr_t)uc->uc_mcontext.arm_pc;
                lr = (uintptr_t)uc->uc_mcontext.arm_lr;
                sp = (uintptr_t)uc->uc_mcontext.arm_sp;
#endif
            }
            AppendText(line, sizeof(line), length, " pc=0x");
            AppendUnsigned(line, sizeof(line), length, (uint64_t)pc, 16);
            AppendText(line, sizeof(line), length, " lr=0x");
            AppendUnsigned(line, sizeof(line), length, (uint64_t)lr, 16);
            AppendText(line, sizeof(line), length, " sp=0x");
            AppendUnsigned(line, sizeof(line), length, (uint64_t)sp, 16);
            AppendText(line, sizeof(line), length, " pid=");
            AppendUnsigned(line, sizeof(line), length, (uint64_t)getpid(), 10);
            AppendText(line, sizeof(line), length, " tid=");
            AppendUnsigned(line, sizeof(line), length,
                (uint64_t)syscall(SYS_gettid), 10);
            AppendText(line, sizeof(line), length, "\n");
            WriteAll(g_crashLogFd, line, length);
            fsync(g_crashLogFd);
        }

        if (signalNumber > 0 && signalNumber < NSIG && g_installed[signalNumber])
        {
            const struct sigaction previous = g_previousActions[signalNumber];
            g_installed[signalNumber] = false;
            sigaction(signalNumber, &previous, nullptr);

            if (previous.sa_handler == SIG_IGN || previous.sa_handler == SIG_DFL)
            {
                sigset_t unblocked;
                sigemptyset(&unblocked);
                sigaddset(&unblocked, signalNumber);
                sigprocmask(SIG_UNBLOCK, &unblocked, nullptr);
                raise(signalNumber);
                _exit(128 + signalNumber);
            }

            if (previous.sa_flags & SA_SIGINFO)
                previous.sa_sigaction(signalNumber, info, nullptr);
            else
                previous.sa_handler(signalNumber);
        }

        _exit(128 + signalNumber);
    }
}

void InitializePoliceCrashLogger()
{
    if (g_crashLogFd >= 0)
        return;

    for (const char* path : kLogPaths)
    {
        g_crashLogFd = open(path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
        if (g_crashLogFd >= 0)
            break;
    }

    if (g_crashLogFd < 0)
        return;

    static const char ready[] = "INFO: native crash signal logger installed.\n";
    WriteAll(g_crashLogFd, ready, sizeof(ready) - 1);

    struct sigaction action{};
    sigemptyset(&action.sa_mask);
    action.sa_sigaction = PoliceFatalSignalHandler;
    action.sa_flags = SA_SIGINFO;

    for (int signalNumber : kFatalSignals)
    {
        if (sigaction(signalNumber, nullptr, &g_previousActions[signalNumber]) != 0)
            continue;
        if (sigaction(signalNumber, &action, nullptr) == 0)
            g_installed[signalNumber] = true;
    }
}

void ShutdownPoliceCrashLogger()
{
    for (int signalNumber : kFatalSignals)
    {
        if (g_installed[signalNumber])
        {
            sigaction(signalNumber, &g_previousActions[signalNumber], nullptr);
            g_installed[signalNumber] = false;
        }
    }

    if (g_crashLogFd >= 0)
    {
        close(g_crashLogFd);
        g_crashLogFd = -1;
    }
}
