#include "police_crash_logger.h"

#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdint>
#include <fcntl.h>
#include <link.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <unistd.h>
#include <ucontext.h>

namespace
{
    constexpr int kFatalSignals[] = {SIGSEGV, SIGABRT, SIGBUS, SIGILL, SIGFPE};
    constexpr const char* kLogPaths[] = {
        "/storage/emulated/0/Download/policeai_crash.log",
        "/sdcard/Download/policeai_crash.log"
    };

    int g_crashLogFd = -1;
    struct sigaction g_previousActions[NSIG]{};
    volatile sig_atomic_t g_installed[NSIG]{};
    volatile sig_atomic_t g_handlingCrash = 0;
    std::atomic<sig_atomic_t> g_crashContext{0};
    static_assert(std::atomic<sig_atomic_t>::is_always_lock_free,
        "Crash context must remain lock-free for signal-handler reads.");

    void AppendText(char* output, size_t capacity, size_t& length, const char* value);
    void AppendUnsigned(char* output, size_t capacity, size_t& length, uint64_t value, unsigned base);

    struct ModuleRange { uintptr_t start=0; uintptr_t end=0; uintptr_t imageBase=0; char name[96]{}; };
    ModuleRange g_modules[1024]{};
    size_t g_moduleCount=0;

    int CollectModuleRanges(dl_phdr_info* info, size_t, void*)
    {
        if (!info || g_moduleCount >= sizeof(g_modules)/sizeof(g_modules[0])) return 0;
        uintptr_t start=~(uintptr_t)0, end=0;
        for (ElfW(Half) i=0; i<info->dlpi_phnum; ++i) {
            const ElfW(Phdr)& h=info->dlpi_phdr[i];
            if (h.p_type!=PT_LOAD || h.p_memsz==0) continue;
            const uintptr_t a=(uintptr_t)info->dlpi_addr+(uintptr_t)h.p_vaddr;
            const uintptr_t b=a+(uintptr_t)h.p_memsz;
            if (a<start) start=a;
            if (b>end) end=b;
        }
        if (start>=end) return 0;
        ModuleRange& m=g_modules[g_moduleCount++];
        m.start=start; m.end=end; m.imageBase=(uintptr_t)info->dlpi_addr;
        const char* path=info->dlpi_name;
        if (!path || !*path) path="<main>";
        const char* name=path;
        for (const char* p=path; *p; ++p) if (*p=='/') name=p+1;
        size_t n=0;
        while (name[n] && n+1<sizeof(m.name)) { m.name[n]=name[n]; ++n; }
        m.name[n]='\0';
        return 0;
    }

    void AppendModuleAddress(char* out,size_t cap,size_t& len,uintptr_t address,const char* label)
    {
        AppendText(out,cap,len,label);
        for (size_t i=0;i<g_moduleCount;++i) {
            const ModuleRange& m=g_modules[i];
            if (address<m.start || address>=m.end) continue;
            AppendText(out,cap,len,m.name);
            AppendText(out,cap,len,"+0x");
            AppendUnsigned(out,cap,len,(uint64_t)(address-m.imageBase),16);
            return;
        }
        AppendText(out,cap,len,"<unmapped>");
    }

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
        if (g_handlingCrash)
            _exit(128 + signalNumber);
        g_handlingCrash = 1;

        if (g_crashLogFd >= 0)
        {
            char line[1024];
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
            uintptr_t fp = 0;
#if defined(__aarch64__)
            uintptr_t argumentRegisters[9]{};
#endif
#if defined(__arm__)
            uintptr_t argumentRegisters[4]{};
#endif
            if (context)
            {
                const ucontext_t* uc = static_cast<const ucontext_t*>(context);
#if defined(__aarch64__)
                pc = (uintptr_t)uc->uc_mcontext.pc;
                lr = (uintptr_t)uc->uc_mcontext.regs[30];
                sp = (uintptr_t)uc->uc_mcontext.sp;
                fp = (uintptr_t)uc->uc_mcontext.regs[29];
                for (size_t i = 0; i < sizeof(argumentRegisters) / sizeof(argumentRegisters[0]); ++i)
                    argumentRegisters[i] = (uintptr_t)uc->uc_mcontext.regs[i];
#elif defined(__arm__)
                pc = (uintptr_t)uc->uc_mcontext.arm_pc;
                lr = (uintptr_t)uc->uc_mcontext.arm_lr;
                sp = (uintptr_t)uc->uc_mcontext.arm_sp;
                fp = (uintptr_t)uc->uc_mcontext.arm_fp;
                argumentRegisters[0] = (uintptr_t)uc->uc_mcontext.arm_r0;
                argumentRegisters[1] = (uintptr_t)uc->uc_mcontext.arm_r1;
                argumentRegisters[2] = (uintptr_t)uc->uc_mcontext.arm_r2;
                argumentRegisters[3] = (uintptr_t)uc->uc_mcontext.arm_r3;
#endif
            }
            AppendText(line, sizeof(line), length, " pc=0x");
            AppendUnsigned(line, sizeof(line), length, (uint64_t)pc, 16);
            AppendText(line, sizeof(line), length, " lr=0x");
            AppendUnsigned(line, sizeof(line), length, (uint64_t)lr, 16);
            AppendText(line, sizeof(line), length, " sp=0x");
            AppendUnsigned(line, sizeof(line), length, (uint64_t)sp, 16);
            AppendText(line, sizeof(line), length, " fp=0x");
            AppendUnsigned(line, sizeof(line), length, (uint64_t)fp, 16);
#if defined(__aarch64__) || defined(__arm__)
            for (size_t i = 0; i < sizeof(argumentRegisters) / sizeof(argumentRegisters[0]); ++i)
            {
#if defined(__aarch64__)
                AppendText(line, sizeof(line), length, " x");
#else
                AppendText(line, sizeof(line), length, " r");
#endif
                AppendUnsigned(line, sizeof(line), length, (uint64_t)i, 10);
                AppendText(line, sizeof(line), length, "=0x");
                AppendUnsigned(line, sizeof(line), length, (uint64_t)argumentRegisters[i], 16);
            }
#endif
            AppendModuleAddress(line, sizeof(line), length, pc, " pc_image=");
            AppendModuleAddress(line, sizeof(line), length, lr, " lr_image=");
            const unsigned int crashContext = (unsigned int)g_crashContext.load(std::memory_order_relaxed);
            const unsigned int crashStage = (crashContext >> 16) & 0xFFu;
            const unsigned int scriptOpcode = crashContext & 0xFFFFu;
            AppendText(line, sizeof(line), length, " crash_stage=");
            switch (crashStage)
            {
                case 1: AppendText(line, sizeof(line), length, "script_opcode"); break;
                case 2: AppendText(line, sizeof(line), length, "native_decision_maker"); break;
                case 3: AppendText(line, sizeof(line), length, "player_enumeration"); break;
                case 4: AppendText(line, sizeof(line), length, "shared_squads"); break;
                case 5: AppendText(line, sizeof(line), length, "collision_suppression"); break;
                case 6: AppendText(line, sizeof(line), length, "object_render"); break;
                case 7: AppendText(line, sizeof(line), length, "vehicle_upgrade"); break;
                case 8: AppendText(line, sizeof(line), length, "task_record_scan"); break;
                default: AppendText(line, sizeof(line), length, "idle_or_other"); break;
            }
            AppendText(line, sizeof(line), length, " script_opcode=0x");
            AppendUnsigned(line, sizeof(line), length, scriptOpcode, 16);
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
                previous.sa_sigaction(signalNumber, info, context);
            else
                previous.sa_handler(signalNumber);
        }

        _exit(128 + signalNumber);
    }
}

int SetPoliceCrashContext(int stage, unsigned int opcode)
{
    const sig_atomic_t encoded = (sig_atomic_t)((((unsigned int)stage & 0xFFu) << 16) |
        (opcode & 0xFFFFu));
    return (int)g_crashContext.exchange(encoded, std::memory_order_relaxed);
}

void RestorePoliceCrashContext(int previous)
{
    g_crashContext.store((sig_atomic_t)previous, std::memory_order_relaxed);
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

    dl_iterate_phdr(CollectModuleRanges, nullptr);

    static const char ready[] = "INFO: native crash signal logger installed. Fatal reports append to Download/policeai_crash.log.\n";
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

size_t RefreshPoliceCrashLoggerModuleRanges()
{
    g_moduleCount = 0;
    dl_iterate_phdr(CollectModuleRanges, nullptr);
    return g_moduleCount;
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
