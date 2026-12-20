#include "game_backend.h"

#include "ai_controller.h"

#include <atomic>
#include <cstdint>
#include <ctime>

#include <mod/amlmod.h>
#include <mod/logger.h>

namespace
{
    using FindPlayerPedFn = void* (*)(int playerId);
    using GetPadFn = void* (*)(int padNumber);
    using GetWalkAxisFn = int16_t (*)(void* pad);

    FindPlayerPedFn gFindPlayerPed = nullptr;
    GetPadFn gGetPad = nullptr;
    GetWalkAxisFn gOriginalWalkLeftRight = nullptr;
    GetWalkAxisFn gOriginalWalkUpDown = nullptr;

    std::atomic<bool> gReady{false};

    uint64_t MonotonicMilliseconds()
    {
        timespec ts{};
        if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
            return 0;

        return static_cast<uint64_t>(ts.tv_sec) * 1000ULL
             + static_cast<uint64_t>(ts.tv_nsec / 1000000ULL);
    }

    bool IsAutonomousPlayerPad(void* pad)
    {
        if (!gReady.load(std::memory_order_acquire)
            || cjai::GetState() != cjai::State::Requested
            || !pad || !gFindPlayerPed || !gGetPad)
            return false;

        if (!gFindPlayerPed(-1))
            return false;

        // GetPad(0) is the local player's pad. Leave every other pad and
        // every non-player call on the game's original input path.
        return pad == gGetPad(0);
    }

    int16_t AutonomousLeftRight()
    {
        const uint64_t now = MonotonicMilliseconds();
        const uint64_t phase = (now / 4200ULL) % 4ULL;
        const bool idle = (now % 24000ULL) >= 19000ULL;
        return idle ? 0 : ((phase == 0 || phase == 3) ? 34 : -34);
    }

    int16_t AutonomousUpDown()
    {
        const uint64_t now = MonotonicMilliseconds();
        const bool idle = (now % 24000ULL) >= 19000ULL;
        return idle ? 0 : -104;
    }

    int16_t OnGetPedWalkLeftRight(void* pad)
    {
        if (IsAutonomousPlayerPad(pad))
            return AutonomousLeftRight();

        return gOriginalWalkLeftRight ? gOriginalWalkLeftRight(pad) : 0;
    }

    int16_t OnGetPedWalkUpDown(void* pad)
    {
        if (IsAutonomousPlayerPad(pad))
            return AutonomousUpDown();

        return gOriginalWalkUpDown ? gOriginalWalkUpDown(pad) : 0;
    }

    bool ResolveGameFunctions(uintptr_t gameLibrary)
    {
        if (!aml || !gameLibrary)
            return false;

        // These exported symbols and signatures are used by the 2.11.311
        // ARM64 SA:COOP source. Resolve them from this game's libGame.so.
        gFindPlayerPed = reinterpret_cast<FindPlayerPedFn>(
            aml->GetSym(gameLibrary, "_Z13FindPlayerPedi"));
        gGetPad = reinterpret_cast<GetPadFn>(
            aml->GetSym(gameLibrary, "_ZN4CPad6GetPadEi"));

        void* walkLeftRight = reinterpret_cast<void*>(
            aml->GetSym(gameLibrary, "_ZN4CPad19GetPedWalkLeftRightEv"));
        void* walkUpDown = reinterpret_cast<void*>(
            aml->GetSym(gameLibrary, "_ZN4CPad16GetPedWalkUpDownEv"));

        if (!gFindPlayerPed || !gGetPad || !walkLeftRight || !walkUpDown)
        {
            logger->Error("2.11.311 gameplay symbols are incomplete. Required player and pad accessors were not exported.");
            return false;
        }

        if (!aml->Hook(walkLeftRight,
                       reinterpret_cast<void*>(&OnGetPedWalkLeftRight),
                       reinterpret_cast<void**>(&gOriginalWalkLeftRight)))
        {
            logger->Error("Could not hook the 2.11.311 left-right pad accessor.");
            return false;
        }

        if (!aml->Hook(walkUpDown,
                       reinterpret_cast<void*>(&OnGetPedWalkUpDown),
                       reinterpret_cast<void**>(&gOriginalWalkUpDown)))
        {
            logger->Error("Could not hook the 2.11.311 up-down pad accessor.");
            return false;
        }

        if (!gOriginalWalkLeftRight || !gOriginalWalkUpDown)
        {
            logger->Error("A pad accessor hook is missing its original function. Controller disabled.");
            return false;
        }

        return true;
    }
}

namespace cjai
{
    bool InitializeGameBackend()
    {
        if (gReady.load(std::memory_order_acquire))
            return true;

        const uintptr_t gameLibrary = aml ? aml->GetLib("libGame.so") : 0;
        if (!gameLibrary)
        {
            logger->Error("GTA SA 2.11.311 libGame.so was not found.");
            return false;
        }

        if (!ResolveGameFunctions(gameLibrary))
            return false;

        gReady.store(true, std::memory_order_release);
        logger->Info("GTA SA 2.11.311 gameplay input hooks initialized.");
        return true;
    }

    void ShutdownGameBackend()
    {
        // AML's standard Hook API does not return a removable hook handle.
        // Keep both hooks installed but make their callbacks inert before unload.
        gReady.store(false, std::memory_order_release);
        cjai::RequestStop();
    }
}
