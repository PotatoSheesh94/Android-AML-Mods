#include <cstdint>
#include <cstring>

#include <jni.h>
#include <mod/amlmod.h>
#include <mod/logger.h>

#include "police_ai_overlay_dex.h"

#if !defined(IAML_VER) || IAML_VER < 01050000
#error "Police AI requires AML headers with IAML_VER 1.5.0 or newer."
#endif

MYMOD(net.potatosheesh.policeai, Police AI, 0.1.0, PotatoSheesh)
NEEDGAME(com.rockstargames.gtasa)

BEGIN_DEPLIST()
    ADD_DEPENDENCY_VER(net.rusjj.aml, 1.5.0)
END_DEPLIST()

namespace
{
    constexpr const char* kGamePackage = "com.rockstargames.gtasa";
    constexpr const char* kGameVersion = "2.11.311";
    constexpr const char* kOverlayClass = "net.potatosheesh.policeai.PoliceAIOverlay";

    jobject gOverlay = nullptr;
    jobject gActivity = nullptr;

    void JNICALL OnPoliceAction(JNIEnv*, jclass, jint action)
    {
        // The UI is intentionally isolated from gameplay until the exact
        // 2.11.311 player-ped, task, group, dispatch, and audio interfaces
        // have been verified. Never take control of the local player here.
        logger->Info("Police AI UI action requested: %d. Gameplay backend is not enabled yet.", action);
        aml->ShowToast(false, "Police AI prototype: gameplay features are not active yet.");
    }

    void AttachOverlayOnUiThread(void*)
    {
        JNIEnv* env = aml->GetJNIEnvironment();
        if (!env || !gOverlay || !gActivity)
        {
            logger->Error("Could not attach Police AI controls. JNI references are unavailable.");
            return;
        }

        jclass overlayClass = env->GetObjectClass(gOverlay);
        if (!overlayClass)
        {
            logger->Error("Could not resolve Police AI overlay class.");
            return;
        }

        jmethodID attachMethod = env->GetMethodID(
            overlayClass,
            "attach",
            "(Landroid/app/Activity;)V");

        if (!attachMethod)
        {
            if (env->ExceptionCheck()) env->ExceptionClear();
            logger->Error("Could not resolve Police AI overlay attach method.");
            env->DeleteLocalRef(overlayClass);
            return;
        }

        env->CallVoidMethod(gOverlay, attachMethod, gActivity);
        if (env->ExceptionCheck())
        {
            env->ExceptionDescribe();
            env->ExceptionClear();
            logger->Error("Police AI overlay attachment failed.");
        }
        else
        {
            logger->Info("Police AI control panel attached.");
        }

        env->DeleteLocalRef(overlayClass);
    }

    bool ValidateTargetGame()
    {
        const char* packageName = aml->GetRealCurrentGame();
        if (!packageName || std::strcmp(packageName, kGamePackage) != 0)
        {
            logger->Error("Unsupported package. Police AI supports GTA SA Classic 2.11.311 only.");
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
            return false;
        }

        return true;
    }
}

ON_MOD_LOAD()
{
    logger->SetTag("Police AI");

    if (!ValidateTargetGame())
        return;

    JNIEnv* env = aml->GetJNIEnvironment();
    if (!env)
    {
        logger->Error("AML did not provide a JNI environment.");
        return;
    }

    jobject overlayLocal = aml->InjectSmaliDEX(
        PoliceAIOverlay_dex,
        PoliceAIOverlay_dex_len,
        kOverlayClass);

    if (!overlayLocal)
    {
        logger->Error("AML could not inject the Police AI overlay DEX.");
        return;
    }

    jclass overlayClass = env->GetObjectClass(overlayLocal);
    if (!overlayClass)
    {
        logger->Error("Could not get the injected Police AI overlay class.");
        return;
    }

    JNINativeMethod nativeMethods[] = {
        {
            const_cast<char*>("onPoliceAction"),
            const_cast<char*>("(I)V"),
            reinterpret_cast<void*>(OnPoliceAction)
        }
    };

    if (env->RegisterNatives(overlayClass, nativeMethods, 1) != JNI_OK)
    {
        if (env->ExceptionCheck()) env->ExceptionClear();
        logger->Error("Could not register Police AI callbacks.");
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

    gOverlay = env->NewGlobalRef(overlayLocal);
    gActivity = env->NewGlobalRef(activity);
    env->DeleteLocalRef(overlayClass);

    if (!gOverlay || !gActivity)
    {
        if (gOverlay) env->DeleteGlobalRef(gOverlay);
        if (gActivity) env->DeleteGlobalRef(gActivity);
        gOverlay = nullptr;
        gActivity = nullptr;
        logger->Error("Could not retain the Police AI UI references.");
        return;
    }

    if (!aml->PushToJavaUIThread(AttachOverlayOnUiThread, nullptr))
    {
        logger->Error("Could not schedule Police AI UI attachment.");
        return;
    }

    logger->Info("Police AI UI prototype initialized for GTA SA Classic 2.11.311.");
}

ON_MOD_UNLOAD()
{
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
}
