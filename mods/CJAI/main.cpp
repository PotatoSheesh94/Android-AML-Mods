#include <atomic>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <elf.h>
#include <link.h>

#include <jni.h>
#include <mod/amlmod.h>
#include <mod/logger.h>

#include "ai_controller.h"
#include "game_backend.h"
#include "crash_diagnostics.h"
#include "runtime_log.h"
#include "cj_ai_overlay_dex.h"

#if !defined(IAML_VER) || IAML_VER < 01050000
#error "CJ AI requires AML headers with IAML_VER 1.5.0 or newer."
#endif

MYMOD(net.potatosheesh.cjai, CJ AI, 0.2.0, PotatoSheesh)
NEEDGAME(com.rockstargames.gtasa)

BEGIN_DEPLIST()
    ADD_DEPENDENCY_VER(net.rusjj.aml, 1.5.0)
END_DEPLIST()

namespace
{
    constexpr const char* kGamePackage = "com.rockstargames.gtasa";
    constexpr const char* kGameVersion = "2.11.311";
    constexpr const char* kOverlayClass = "net.potatosheesh.cjai.CJAIOverlay";

    jobject gOverlay = nullptr;
    jobject gActivity = nullptr;

    void JNICALL OnAiButtonPressed(JNIEnv*, jclass, jboolean enabled)
    {
        if (enabled == JNI_TRUE)
        {
            cjai::SetCrashAiEnabled(true);
            cjai::SetCrashStage(5);
            cjai::RequestEnable();
            cjai::LogRuntime("AI enable requested from the in-game overlay.");
            if (cjai::IsGameplayBackendReady())
            {
                logger->Info("CJ AI enabled. Autonomous wandering is active.");
                aml->ShowToast(false, "CJ AI enabled.");
            }
            else
            {
                logger->Print(LogP_Warn, "CJ AI requested but the 2.11.311 gameplay backend is unavailable.");
                aml->ShowToast(false, "CJ AI backend is unavailable.");
            }
        }
        else
        {
            cjai::SetCrashAiEnabled(false);
            cjai::SetCrashStage(6);
            cjai::RequestStop();
            cjai::LogRuntime("AI stop requested from the in-game overlay.");
            logger->Info("CJ AI stopped. Manual control requested.");
            aml->ShowToast(false, "CJ AI stopped.");
        }
    }

    void JNICALL OnRideWithGroveButtonPressed(JNIEnv*, jclass, jboolean enabled)
    {
        const bool rideEnabled = enabled == JNI_TRUE;
        cjai::SetRideWithGroveEnabled(rideEnabled);
        aml->ShowToast(false, rideEnabled
            ? "Ride with Grove Street enabled."
            : "Ride with Grove Street disabled.");
    }

    void JNICALL OnCigaretteButtonPressed(JNIEnv*, jclass, jboolean enabled)
    {
        const bool propEnabled = enabled == JNI_TRUE;
        cjai::SetGangCigaretteEnabled(propEnabled);
        aml->ShowToast(false, propEnabled
            ? "CJ cigarette prop enabled."
            : "CJ cigarette prop disabled.");
    }

    void JNICALL OnBeerButtonPressed(JNIEnv*, jclass, jboolean enabled)
    {
        const bool propEnabled = enabled == JNI_TRUE;
        cjai::SetGangBeerEnabled(propEnabled);
        aml->ShowToast(false, propEnabled
            ? "CJ beer prop enabled."
            : "CJ beer prop disabled.");
    }

    void JNICALL OnManualControlButtonPressed(JNIEnv*, jclass, jboolean enabled)
    {
        const bool manualEnabled = enabled == JNI_TRUE;
        cjai::SetManualControlEnabled(manualEnabled);
        aml->ShowToast(false, manualEnabled
            ? "Manual player control enabled."
            : "FAM2 autonomous movement enabled.");
    }

    void JNICALL OnGangActionButtonPressed(JNIEnv*, jclass, jint action)
    {
        if (action < 1 || action > 6)
            return;
        if (cjai::GetState() != cjai::State::Requested)
        {
            aml->ShowToast(false, "Enable CJ AI first.");
            return;
        }
        cjai::RequestGangAction(static_cast<cjai::GangAction>(action));
        const char* message = action == 1 ? "Greet a nearby Grove Street member."
            : action == 2 ? "Start a Grove Street conversation."
            : action == 3 ? "Show Grove Street gang signs."
            : action == 4 ? "Smoke using the enabled cigar option."
            : action == 5 ? "Drink using the enabled beer option."
                          : "Move beside a nearby Grove Street group.";
        aml->ShowToast(false, message);
    }

    void JNICALL OnGangMovementButtonPressed(JNIEnv*, jclass, jint movement)
    {
        if (movement < 0 || movement > 2)
            return;
        if (cjai::GetState() != cjai::State::Requested)
        {
            aml->ShowToast(false, "Enable CJ AI first.");
            return;
        }
        cjai::RequestGangMovement(static_cast<cjai::GangMovement>(movement));
        aml->ShowToast(false, movement == 1
            ? "FAM2 movement set to run."
            : movement == 2 ? "FAM2 movement set to wander."
                            : "FAM2 movement set to walk.");
    }

    void JNICALL OnJoinGroupButtonPressed(JNIEnv*, jclass)
    {
        if (cjai::GetState() != cjai::State::Requested)
        {
            aml->ShowToast(false, "Enable CJ AI first.");
            return;
        }
        cjai::RequestGangGroupJoin();
        aml->ShowToast(false, "Searching for a nearby Grove Street group.");
    }

    void JNICALL OnLeaveGroupButtonPressed(JNIEnv*, jclass)
    {
        cjai::RequestGangGroupLeave();
        aml->ShowToast(false, "Leaving the Grove Street group.");
    }

    void AttachOverlayOnUiThread(void*)
    {
        JNIEnv* env = aml->GetJNIEnvironment();
        if (!env || !gOverlay || !gActivity)
        {
            logger->Error("Could not attach CJ AI controls. JNI references are unavailable.");
            cjai::LogRuntime("ERROR: Overlay attach failed because JNI references are unavailable.");
            return;
        }

        jclass overlayClass = env->GetObjectClass(gOverlay);
        if (!overlayClass)
        {
            logger->Error("Could not resolve CJ AI overlay class.");
            return;
        }

        jmethodID attachMethod = env->GetMethodID(
            overlayClass,
            "attach",
            "(Landroid/app/Activity;)V");

        if (!attachMethod)
        {
            if (env->ExceptionCheck()) env->ExceptionClear();
            logger->Error("Could not resolve CJ AI overlay attach method.");
            env->DeleteLocalRef(overlayClass);
            return;
        }

        env->CallVoidMethod(gOverlay, attachMethod, gActivity);
        if (env->ExceptionCheck())
        {
            env->ExceptionDescribe();
            env->ExceptionClear();
            logger->Error("CJ AI overlay attachment failed.");
        }
        else
        {
            logger->Info("CJ AI control buttons attached.");
            cjai::LogRuntime("In-game CJ AI controls attached successfully.");
        }

        env->DeleteLocalRef(overlayClass);
    }

    struct GameBuildIdCheck
    {
        bool libraryFound = false;
        bool buildIdFound = false;
        bool matches = false;
        uint8_t actual[20]{};
    };

    constexpr uint8_t kExpectedGameBuildId[20] = {
        0x84, 0xa3, 0xaf, 0x6e, 0x60, 0x20, 0x3e, 0xfe, 0x45, 0xdc,
        0x9f, 0x06, 0xb7, 0x7c, 0xe5, 0xca, 0x9e, 0x9d, 0xac, 0xc9
    };

    int InspectLoadedGameLibrary(dl_phdr_info* info, size_t, void* opaque)
    {
        auto* check = static_cast<GameBuildIdCheck*>(opaque);
        const char* path = info ? info->dlpi_name : nullptr;
        if (!path)
            return 0;

        const char* fileName = std::strrchr(path, '/');
        fileName = fileName ? fileName + 1 : path;
        if (std::strcmp(fileName, "libGame.so") != 0)
            return 0;

        check->libraryFound = true;
        for (ElfW(Half) i = 0; i < info->dlpi_phnum; ++i)
        {
            const ElfW(Phdr)& header = info->dlpi_phdr[i];
            if (header.p_type != PT_NOTE || header.p_memsz < 12)
                continue;

            const uint8_t* cursor = reinterpret_cast<const uint8_t*>(
                static_cast<uintptr_t>(info->dlpi_addr) + header.p_vaddr);
            const uint8_t* end = cursor + header.p_memsz;
            while (cursor <= end && static_cast<size_t>(end - cursor) >= 12)
            {
                uint32_t nameSize = 0;
                uint32_t descriptionSize = 0;
                uint32_t noteType = 0;
                std::memcpy(&nameSize, cursor, sizeof(nameSize));
                std::memcpy(&descriptionSize, cursor + 4, sizeof(descriptionSize));
                std::memcpy(&noteType, cursor + 8, sizeof(noteType));

                const uint8_t* name = cursor + 12;
                const size_t alignedNameSize = (static_cast<size_t>(nameSize) + 3U) & ~size_t(3U);
                if (alignedNameSize > static_cast<size_t>(end - name))
                    break;

                const uint8_t* description = name + alignedNameSize;
                if (descriptionSize > static_cast<size_t>(end - description))
                    break;

                if (noteType == NT_GNU_BUILD_ID && nameSize == 4
                    && std::memcmp(name, "GNU", 4) == 0)
                {
                    check->buildIdFound = true;
                    if (descriptionSize == sizeof(check->actual))
                    {
                        std::memcpy(check->actual, description, sizeof(check->actual));
                        check->matches = std::memcmp(
                            check->actual, kExpectedGameBuildId, sizeof(check->actual)) == 0;
                    }
                    return 1;
                }

                const size_t alignedDescriptionSize =
                    (static_cast<size_t>(descriptionSize) + 3U) & ~size_t(3U);
                if (alignedDescriptionSize > static_cast<size_t>(end - description))
                    break;
                cursor = description + alignedDescriptionSize;
            }
        }
        return 1;
    }

    bool ValidateGameLibraryBuildId()
    {
        GameBuildIdCheck check{};
        dl_iterate_phdr(InspectLoadedGameLibrary, &check);
        if (check.libraryFound && check.buildIdFound && check.matches)
        {
            cjai::LogRuntime("Verified libGame.so GNU Build ID for GTA SA 2.11.311.");
            return true;
        }

        char actual[41]{};
        if (check.buildIdFound)
        {
            for (size_t i = 0; i < sizeof(check.actual); ++i)
                std::snprintf(actual + i * 2, 3, "%02x", check.actual[i]);
        }
        cjai::LogRuntimef(
            "ERROR: libGame.so build identity rejected. library=%s build_id=%s expected=84a3af6e60203efe45dc9f06b77ce5ca9e9dacc9",
            check.libraryFound ? "found" : "missing",
            check.buildIdFound ? actual : "missing");
        return false;
    }

    bool ValidateTargetGame()
    {
        const char* packageName = aml->GetRealCurrentGame();
        if (!packageName || std::strcmp(packageName, kGamePackage) != 0)
        {
            logger->Error("Unsupported package. CJ AI supports only GTA SA Classic 2.11.311.");
            cjai::LogRuntimef("ERROR: Unsupported package: %s", packageName ? packageName : "<unknown>");
            return false;
        }

        const char* versionName = aml->GetAppVersionName();
        if (!versionName || std::strcmp(versionName, kGameVersion) != 0)
        {
            logger->Error("Unsupported GTA SA version. Expected %s, detected %s.",
                          kGameVersion,
                          versionName ? versionName : "<unknown>");
            return false;
        }

        if (!aml->GetLib("libGame.so"))
        {
            logger->Error("GTA SA 2.11.311 libGame.so was not found.");
            cjai::LogRuntime("ERROR: GTA SA 2.11.311 libGame.so was not found.");
            return false;
        }

        if (!ValidateGameLibraryBuildId())
        {
            logger->Error("Unsupported libGame.so build. CJ AI requires the verified GTA SA 2.11.311 binary.");
            return false;
        }

        return true;
    }
}

ON_MOD_LOAD()
{
    logger->SetTag("CJ AI");
    cjai::SetCrashStage(1);
    const bool runtimeLogReady = cjai::InitializeRuntimeLog();
    if (!runtimeLogReady)
        logger->Print(LogP_Warn, "CJ AI persistent log is not ready yet. It will retry on subsequent runtime events.");
    cjai::LogRuntime("CJ AI mod load callback entered.");
    cjai::InitializeCrashDiagnostics();
    cjai::SetCrashStage(2);

    if (!ValidateTargetGame())
    {
        cjai::LogRuntime("ERROR: Target game validation failed. Gameplay initialization aborted.");
        return;
    }
    cjai::LogRuntime("Target game validated: GTA SA Classic 2.11.311.");

    cjai::SetCrashStage(4);
    JNIEnv* env = aml->GetJNIEnvironment();
    if (!env)
    {
        logger->Error("AML did not provide a JNI environment.");
        return;
    }

    jobject overlayLocal = aml->InjectSmaliDEX(
        CJAIOverlay_dex,
        CJAIOverlay_dex_len,
        kOverlayClass);

    if (!overlayLocal)
    {
        logger->Error("AML could not inject the CJ AI overlay DEX.");
        return;
    }

    jclass overlayClass = env->GetObjectClass(overlayLocal);
    if (!overlayClass)
    {
        logger->Error("Could not get the injected CJ AI overlay class.");
        return;
    }

    JNINativeMethod nativeMethods[] = {
        {
            const_cast<char*>("onAiButtonPressed"),
            const_cast<char*>("(Z)V"),
            reinterpret_cast<void*>(OnAiButtonPressed)
        },
        {
            const_cast<char*>("onRideWithGroveButtonPressed"),
            const_cast<char*>("(Z)V"),
            reinterpret_cast<void*>(OnRideWithGroveButtonPressed)
        },
        {
            const_cast<char*>("onCigaretteButtonPressed"),
            const_cast<char*>("(Z)V"),
            reinterpret_cast<void*>(OnCigaretteButtonPressed)
        },
        {
            const_cast<char*>("onBeerButtonPressed"),
            const_cast<char*>("(Z)V"),
            reinterpret_cast<void*>(OnBeerButtonPressed)
        },
        {
            const_cast<char*>("onManualControlButtonPressed"),
            const_cast<char*>("(Z)V"),
            reinterpret_cast<void*>(OnManualControlButtonPressed)
        },
        {
            const_cast<char*>("onGangActionButtonPressed"),
            const_cast<char*>("(I)V"),
            reinterpret_cast<void*>(OnGangActionButtonPressed)
        },
        {
            const_cast<char*>("onGangMovementButtonPressed"),
            const_cast<char*>("(I)V"),
            reinterpret_cast<void*>(OnGangMovementButtonPressed)
        },
        {
            const_cast<char*>("onJoinGroupButtonPressed"),
            const_cast<char*>("()V"),
            reinterpret_cast<void*>(OnJoinGroupButtonPressed)
        },
        {
            const_cast<char*>("onLeaveGroupButtonPressed"),
            const_cast<char*>("()V"),
            reinterpret_cast<void*>(OnLeaveGroupButtonPressed)
        }
    };

    if (env->RegisterNatives(overlayClass, nativeMethods, 9) != JNI_OK)
    {
        if (env->ExceptionCheck()) env->ExceptionClear();
        logger->Error("Could not register CJ AI button callbacks.");
        env->DeleteLocalRef(overlayClass);
        return;
    }

    jobject activity = aml->GetCurrentActivity();
    if (!activity)
    {
        logger->Error("Could not find the current GTA SA Activity.");
        env->DeleteLocalRef(overlayClass);
        return;
    }

    // Android 10+ blocks arbitrary native writes to shared storage. Ask the
    // injected Java helper to create/reopen Download/cjai.log via MediaStore,
    // then transfer ownership of its descriptor to the native logger.
    jmethodID openLogMethod = env->GetStaticMethodID(
        overlayClass,
        "openLogFile",
        "(Landroid/app/Activity;)I");
    if (openLogMethod)
    {
        const jint logFd = env->CallStaticIntMethod(overlayClass, openLogMethod, activity);
        if (env->ExceptionCheck())
        {
            env->ExceptionDescribe();
            env->ExceptionClear();
            cjai::LogRuntime("WARNING: MediaStore log initialization threw an exception. Private log remains active.");
        }
        else if (logFd >= 0)
        {
            cjai::AdoptRuntimeLogFd(
                static_cast<int>(logFd),
                "/storage/emulated/0/Download/cjai.log");
        }
        else
        {
            cjai::LogRuntime("WARNING: Could not open Download/cjai.log through MediaStore. Private log remains active.");
        }
    }
    else
    {
        if (env->ExceptionCheck()) env->ExceptionClear();
        cjai::LogRuntime("WARNING: Download log helper is unavailable. Private log remains active.");
    }

    // Connect the shared Downloads log before gameplay initialization so
    // symbol-resolution and ABI failures are visible in /Download/cjai.log.
#if defined(__aarch64__)
    cjai::LogRuntimef("Native process ABI: arm64-v8a (%zu-bit).", sizeof(void*) * 8U);
#elif defined(__arm__)
    cjai::LogRuntimef("Native process ABI: armeabi-v7a (%zu-bit).", sizeof(void*) * 8U);
#else
    cjai::LogRuntimef("Native process ABI: unknown (%zu-bit).", sizeof(void*) * 8U);
#endif

    cjai::SetCrashStage(3);
    if (!cjai::InitializeGameBackend())
    {
        cjai::SetGameplayBackendReady(false);
        cjai::LogRuntime("ERROR: Gameplay backend initialization failed. See backend diagnostics above.");
        logger->Print(LogP_Warn, "CJ AI UI will load, but autonomous control is unavailable.");
    }
    else
    {
        cjai::SetGameplayBackendReady(true);
        cjai::LogRuntime("Gameplay backend initialized successfully and is ready.");
        cjai::SetCrashStage(7);
    }

    gOverlay = env->NewGlobalRef(overlayLocal);
    gActivity = env->NewGlobalRef(activity);

    env->DeleteLocalRef(overlayClass);

    if (!gOverlay || !gActivity)
    {
        if (gOverlay) env->DeleteGlobalRef(gOverlay);
        if (gActivity) env->DeleteGlobalRef(gActivity);
        gOverlay = nullptr;
        gActivity = nullptr;
        logger->Error("Could not retain the CJ AI UI references.");
        return;
    }

    if (!aml->PushToJavaUIThread(AttachOverlayOnUiThread, nullptr))
    {
        logger->Error("Could not schedule CJ AI UI attachment on Android's UI thread.");
        return;
    }

    logger->Info("CJ AI initialized for GTA SA Classic 2.11.311.");
    cjai::LogRuntime("CJ AI initialization completed.");
}

ON_MOD_UNLOAD()
{
    cjai::LogRuntime("CJ AI mod unload callback entered.");
    cjai::ShutdownGameBackend();

    JNIEnv* env = aml ? aml->GetJNIEnvironment() : nullptr;
    if (env && gOverlay && gActivity)
    {
        jclass overlayClass = env->GetObjectClass(gOverlay);
        if (overlayClass)
        {
            jmethodID detachMethod = env->GetMethodID(
                overlayClass,
                "detach",
                "(Landroid/app/Activity;)V");

            if (detachMethod)
            {
                env->CallVoidMethod(gOverlay, detachMethod, gActivity);
                if (env->ExceptionCheck()) env->ExceptionClear();
            }
            else if (env->ExceptionCheck())
            {
                env->ExceptionClear();
            }
            env->DeleteLocalRef(overlayClass);
        }

        env->DeleteGlobalRef(gOverlay);
        env->DeleteGlobalRef(gActivity);
    }

    gOverlay = nullptr;
    gActivity = nullptr;
    cjai::LogRuntime("Overlay detached and mod unload cleanup completed.");
    cjai::ShutdownRuntimeLog();
}

ON_GAME_CRASH()
{
    cjai::WriteCrashReport(library, sig, code, libaddr, mcontext);
}
