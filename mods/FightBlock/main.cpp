#include <cstdio>
#include <cstring>
#include <mod/amlmod.h>
#include <mod/logger.h>

#if !defined(IAML_VER) || IAML_VER < 01050000
#error "FightBlock requires the pinned AML 1.5.0 development headers."
#endif

MYMOD(net.potatosheesh.fightblock, FightBlock, 0.1.0, PotatoSheesh)
NEEDGAME(com.rockstargames.gtasa)

BEGIN_DEPLIST()
    ADD_DEPENDENCY_VER(net.rusjj.aml, 1.2.1)
END_DEPLIST()

static bool HasJniException(JNIEnv* env)
{
    if(!env->ExceptionCheck())
        return false;

    env->ExceptionClear();
    return true;
}

// Use AML interface methods available since AML 1.2.1.
// GetAppVersionName() was added after 1.2.1, so avoid calling it through
// a newer IAML vtable when an older supported runtime is installed.
static bool GetInstalledGameVersion(char* output, size_t outputSize)
{
    if(!output || outputSize < 2 || !aml)
        return false;

    output[0] = '\0';

    JNIEnv* env = aml->GetJNIEnvironment();
    if(!env)
        return false;

    jobject context = aml->GetAppContextObject();
    if(!context)
        return false;

    jclass contextClass = nullptr;
    jobject packageManager = nullptr;
    jclass packageManagerClass = nullptr;
    jstring packageName = nullptr;
    jobject packageInfo = nullptr;
    jclass packageInfoClass = nullptr;
    jstring versionName = nullptr;
    const char* versionChars = nullptr;
    bool success = false;

    do
    {
        contextClass = env->GetObjectClass(context);
        if(!contextClass || HasJniException(env))
            break;

        jmethodID getPackageManager = env->GetMethodID(
            contextClass,
            "getPackageManager",
            "()Landroid/content/pm/PackageManager;");
        if(!getPackageManager || HasJniException(env))
            break;

        packageManager = env->CallObjectMethod(context, getPackageManager);
        if(!packageManager || HasJniException(env))
            break;

        packageManagerClass = env->GetObjectClass(packageManager);
        if(!packageManagerClass || HasJniException(env))
            break;

        jmethodID getPackageInfo = env->GetMethodID(
            packageManagerClass,
            "getPackageInfo",
            "(Ljava/lang/String;I)Landroid/content/pm/PackageInfo;");
        if(!getPackageInfo || HasJniException(env))
            break;

        packageName = env->NewStringUTF("com.rockstargames.gtasa");
        if(!packageName || HasJniException(env))
            break;

        packageInfo = env->CallObjectMethod(packageManager, getPackageInfo, packageName, 0);
        if(!packageInfo || HasJniException(env))
            break;

        packageInfoClass = env->GetObjectClass(packageInfo);
        if(!packageInfoClass || HasJniException(env))
            break;

        jfieldID versionNameField = env->GetFieldID(
            packageInfoClass,
            "versionName",
            "Ljava/lang/String;");
        if(!versionNameField || HasJniException(env))
            break;

        versionName = static_cast<jstring>(env->GetObjectField(packageInfo, versionNameField));
        if(!versionName || HasJniException(env))
            break;

        versionChars = env->GetStringUTFChars(versionName, nullptr);
        if(!versionChars || HasJniException(env))
            break;

        std::snprintf(output, outputSize, "%s", versionChars);
        success = output[0] != '\0';
    }
    while(false);

    if(versionChars)
        env->ReleaseStringUTFChars(versionName, versionChars);
    if(versionName) env->DeleteLocalRef(versionName);
    if(packageInfoClass) env->DeleteLocalRef(packageInfoClass);
    if(packageInfo) env->DeleteLocalRef(packageInfo);
    if(packageName) env->DeleteLocalRef(packageName);
    if(packageManagerClass) env->DeleteLocalRef(packageManagerClass);
    if(packageManager) env->DeleteLocalRef(packageManager);
    if(contextClass) env->DeleteLocalRef(contextClass);

    return success;
}

ON_MOD_LOAD()
{
    logger->SetTag("FightBlock");

    const char* packageName = aml->GetRealCurrentGame();
    if(!packageName || std::strcmp(packageName, "com.rockstargames.gtasa") != 0)
    {
        logger->Error("Unsupported game package. FightBlock will remain inactive.");
        return;
    }

    char versionName[64] = {};
    if(!GetInstalledGameVersion(versionName, sizeof(versionName)))
    {
        logger->Error("Could not read the installed GTA SA version. FightBlock will remain inactive.");
        return;
    }

    if(std::strcmp(versionName, "2.11.311") != 0)
    {
        logger->Error("Unsupported GTA SA version. Expected 2.11.311, detected: %s", versionName);
        return;
    }

    uintptr_t gameLibrary = aml->GetLib("libGTASA.so");
    if(!gameLibrary)
        gameLibrary = aml->GetLib("libGame.so");

    if(!gameLibrary)
    {
        logger->Error("GTA SA game library was not found. FightBlock will remain inactive.");
        return;
    }

    logger->Info("AML interface initialized for GTA SA 2.11.311.");
    logger->Info("Game library detected. No game hooks are installed in this scaffold yet.");
}
