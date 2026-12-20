#include <cstring>
#include <mod/amlmod.h>
#include <mod/logger.h>

#if !defined(IAML_VER) || IAML_VER < 01050000
#error "FightBlock requires AML headers with IAML_VER 1.5.0 or newer."
#endif

MYMOD(net.potatosheesh.fightblock, FightBlock, 0.1.0, PotatoSheesh)
NEEDGAME(com.rockstargames.gtasa)

ON_MOD_LOAD()
{
    logger->SetTag("FightBlock");

    const char* packageName = aml->GetRealCurrentGame();
    if(!packageName || std::strcmp(packageName, "com.rockstargames.gtasa") != 0)
    {
        logger->Error("Unsupported game package. FightBlock will remain inactive.");
        return;
    }

    const char* versionName = aml->GetAppVersionName();
    if(!versionName || std::strcmp(versionName, "2.11.311") != 0)
    {
        logger->Error("Unsupported GTA SA version. Expected 2.11.311, detected: %s",
                      versionName ? versionName : "<unknown>");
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
