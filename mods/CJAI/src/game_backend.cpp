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
    using UpdatePadsFn = void (*)();

    FindPlayerPedFn gFindPlayerPed = nullptr;
    GetPadFn gGetPad = nullptr;
    UpdatePadsFn gOriginalUpdatePads = nullptr;

    std::atomic<bool> gReady{false};

    // 2.11.311 ARM64 libGame.so layout, confirmed by the game's exported
    // CPad::GetPad and CPad::UpdatePads symbols. NewState begins at CPad+0.
    // LeftStickX and LeftStickY are the first two signed 16-bit fields.
    constexpr int kLeftStickXIndex = 0;
    constexpr int kLeftStickYIndex = 1;

    uint64_t MonotonicMilliseconds()
    {
        timespec ts{};
        if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
            return 0;

        return static_cast<uint64_t>(ts.tv_sec) * 1000ULL
             + static_cast<uint64_t>(ts.tv_nsec / 1000000ULL);
    }

    void OnUpdatePads()
    {
        if (gOriginalUpdatePads)
            gOriginalUpdatePads();

        if (!gReady.load(std::memory_order_acquire)
            || cjai::GetState() != cjai::State::Requested)
            return;

        if (!gFindPlayerPed || !gGetPad || !gFindPlayerPed(-1))
            return;

        void* pad = gGetPad(0);
        if (!pad)
            return;

        // The game rebuilds NewState during UpdatePads. Apply autonomous
        // movement after the original routine so the game consumes our axes
        // during this frame's player-control update.
        auto* axes = static_cast<int16_t*>(pad);
        const uint64_t now = MonotonicMilliseconds();
        const uint64_t phase = (now / 4200ULL) % 4ULL;

        // A slow changing heading produces a wandering walk instead of
        // holding one direction forever. Periodic pauses imitate NPC idle
        // behavior and keep the character from sprinting continuously.
        const bool idle = (now % 24000ULL) >= 19000ULL;
        axes[kLeftStickXIndex] = idle ? 0 : ((phase == 0 || phase == 3) ? 34 : -34);
        axes[kLeftStickYIndex] = idle ? 0 : -104;
    }

    bool ResolveGameFunctions(uintptr_t gameLibrary)
    {
        if (!aml || !gameLibrary)
            return false;

        // These are the exact exported C++ symbols in GTA SA Classic 2.11.311
        // libGame.so. No 2.10 offsets or libGTASA compatibility addresses used.
        gFindPlayerPed = reinterpret_cast<FindPlayerPedFn>(
            aml->GetSym(gameLibrary, "_Z13FindPlayerPedi"));
        gGetPad = reinterpret_cast<GetPadFn>(
            aml->GetSym(gameLibrary, "_ZN4CPad6GetPadEi"));

        void* updatePads = reinterpret_cast<void*>(
            aml->GetSym(gameLibrary, "_ZN4CPad10UpdatePadsEv"));

        if (!gFindPlayerPed || !gGetPad || !updatePads)
        {
            logger->Error("2.11.311 gameplay symbols are incomplete. Required player and pad symbols were not exported.");
            return false;
        }

        if (!aml->Hook(updatePads,
                       reinterpret_cast<void*>(&OnUpdatePads),
                       reinterpret_cast<void**>(&gOriginalUpdatePads)))
        {
            logger->Error("Could not hook CPad::UpdatePads for the 2.11.311 gameplay controller.");
            return false;
        }

        if (!gOriginalUpdatePads)
        {
            logger->Error("CPad::UpdatePads hook installed without an original function. Controller disabled.");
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
        logger->Info("GTA SA 2.11.311 gameplay input backend initialized.");
        return true;
    }

    void ShutdownGameBackend()
    {
        // AML's standard Hook API does not return a removable hook handle.
        // Keep the hook installed but make its callback inert before unload.
        gReady.store(false, std::memory_order_release);
        cjai::RequestStop();
    }
}
