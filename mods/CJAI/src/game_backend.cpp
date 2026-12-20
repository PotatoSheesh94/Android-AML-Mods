#include "game_backend.h"

#include "ai_controller.h"
#include "crash_diagnostics.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include <mod/amlmod.h>
#include <mod/logger.h>

namespace
{
    using FindPlayerPedFn = void* (*)(int playerId);
    using PedIntelligenceProcessFn = void (*)(void* intelligence);
    using TaskNewFn = void* (*)(size_t size);
    using WanderGangConstructorFn = void (*)(void* task, int moveState,
                                             uint8_t direction, int scanTime,
                                             bool wanderSensibly, float targetRadius);
    using SetTaskFn = void (*)(void* taskManager, void* task,
                               int priority, bool forceNewTask);

    constexpr size_t kPedIntelligenceOffset = 0x538;\n    constexpr size_t kPedModelIndexOffset = 0x22;\n    constexpr uint16_t kFam2ModelId = 106;
    constexpr size_t kTaskManagerOffset = 0x08;
    constexpr size_t kPedHealthOffset = 0x6AC;
    constexpr size_t kPedVehicleOffset = 0x708;
    constexpr size_t kPrimaryTaskSlot = 3;
    constexpr size_t kWanderTaskSize = 0x40;
    constexpr int kPedMoveWalk = 4;

    FindPlayerPedFn gFindPlayerPed = nullptr;
    PedIntelligenceProcessFn gOriginalPedIntelligenceProcess = nullptr;
    TaskNewFn gTaskNew = nullptr;
    WanderGangConstructorFn gWanderGangConstructor = nullptr;
    SetTaskFn gSetTask = nullptr;
    void* gWanderGangVtable = nullptr;
    const uint8_t* gCutsceneRunning = nullptr;

    void* gWanderTask = nullptr;
    void* gWanderPed = nullptr;
    bool gWanderStarted = false;
    bool gWanderSuppressed = false;
    bool gCutscenePaused = false;
    bool gAllocationWarningLogged = false;
    uint32_t gTaskRetryFrames = 0;
    std::atomic<bool> gReady{false};

    template <typename T>
    T ReadField(const void* object, size_t offset)
    {
        if (!object)
            return T{};
        const auto* bytes = static_cast<const uint8_t*>(object);
        return *reinterpret_cast<const T*>(bytes + offset);
    }

    void* PedIntelligence(void* ped)
    {
        return ReadField<void*>(ped, kPedIntelligenceOffset);
    }

    void* TaskManager(void* intelligence)
    {
        if (!intelligence)
            return nullptr;
        return static_cast<uint8_t*>(intelligence) + kTaskManagerOffset;
    }

    void* CurrentPrimaryTask(void* taskManager)
    {
        return ReadField<void*>(taskManager, kPrimaryTaskSlot * sizeof(void*));
    }

    bool IsPlayerEligibleForWander(void* ped)
    {
        if (!ped || ReadField<float>(ped, kPedHealthOffset) <= 0.0f)
            return false;
        if (ReadField<void*>(ped, kPedVehicleOffset))
            return false;
        return true;
    }

    void ClearOurWanderTask(void* ped)
    {
        if (!ped || !gWanderTask || gWanderPed != ped || !gSetTask)
        {
            gWanderTask = nullptr;
            gWanderPed = nullptr;
            return;
        }

        void* intelligence = PedIntelligence(ped);
        void* taskManager = TaskManager(intelligence);
        if (taskManager && CurrentPrimaryTask(taskManager) == gWanderTask)
        {
            // Clear only our primary task. GTA's default player-on-foot task and
            // secondary tasks remain intact, so normal manual controls resume.
            gSetTask(taskManager, nullptr, static_cast<int>(kPrimaryTaskSlot), false);
            if (logger)
                logger->Info("CJ AI native Grove Street wander task stopped. Manual player control restored.");
        }

        gWanderTask = nullptr;
        gWanderPed = nullptr;
    }

    bool StartNativeWander(void* ped)
    {
        if (!ped || !gTaskNew || !gWanderGangConstructor || !gWanderGangVtable || !gSetTask)
            return false;

        void* intelligence = PedIntelligence(ped);
        void* taskManager = TaskManager(intelligence);
        if (!taskManager)
            return false;

        cjai::SetCrashStage(20);
        void* task = gTaskNew(kWanderTaskSize);
        if (!task)
        {
            if (!gAllocationWarningLogged && logger)
                logger->Print(LogP_Warn, "GTA could not allocate a native wander task. CJ AI will retry shortly.");
            gAllocationWarningLogged = true;
            return false;
        }

        std::memset(task, 0, kWanderTaskSize);
        cjai::SetCrashStage(21);
        // FAM2 is model 106, a Grove Street Families member. Use GTA's own
        // gang wander task so its gang-specific ambient scan and interactions
        // are handled by the game rather than simulated with custom animations.
        const uint16_t modelId = ReadField<uint16_t>(ped, kPedModelIndexOffset);
        if (modelId == kFam2ModelId)
        {
            gWanderGangConstructor(task, kPedMoveWalk, 0, 5000, true, 0.5f);
            *reinterpret_cast<void**>(task) =
                static_cast<uint8_t*>(gWanderGangVtable) + 16;
        }
        else
        {
            // Other player skins retain the stable standard native wander task.
            // The constructor is selected during backend initialization.
            gWanderGangConstructor(task, kPedMoveWalk, 0, 5000, true, 0.5f);
            *reinterpret_cast<void**>(task) =
                static_cast<uint8_t*>(gWanderGangVtable) + 16;
        }

        cjai::SetCrashStage(22);
        gSetTask(taskManager, task, static_cast<int>(kPrimaryTaskSlot), false);
        if (CurrentPrimaryTask(taskManager) != task)
        {
            if (logger)
                logger->Print(LogP_Warn, "GTA did not accept the native wander task. CJ AI will not override another task.");
            gWanderTask = nullptr;
            gWanderPed = nullptr;
            gWanderSuppressed = true;
            gWanderStarted = true;
            return false;
        }

        gWanderTask = task;
        gWanderPed = ped;
        gAllocationWarningLogged = false;
        gTaskRetryFrames = 0;
        gWanderStarted = true;
        cjai::SetCrashStage(23);
        if (logger)
            logger->Info("CJ AI started GTA's native gang wander task. Camera and player movement input are untouched.");
        return true;
    }

    void UpdateNativeWander(void* ped)
    {
        const cjai::State state = cjai::GetState();
        if (state != cjai::State::Requested)
        {
            ClearOurWanderTask(ped);
            gWanderStarted = false;
            gWanderSuppressed = false;
            gCutscenePaused = false;
            gTaskRetryFrames = 0;
            gAllocationWarningLogged = false;
            cjai::SetCrashAiEnabled(false);
            return;
        }

        cjai::SetCrashAiEnabled(true);

        if (gWanderPed && gWanderPed != ped)
        {
            // A respawn or player-ped replacement invalidates the old task owner.
            // Do not dereference the old ped or its task after the replacement.
            gWanderTask = nullptr;
            gWanderPed = nullptr;
            gWanderStarted = false;
            gWanderSuppressed = false;
        }

        // Let story cutscenes own the player task. Resume native wandering when
        // the cutscene ends if the wander task was displaced by the cutscene.
        if (gCutsceneRunning && *gCutsceneRunning != 0U)
        {
            gCutscenePaused = true;
            return;
        }

        if (gCutscenePaused)
        {
            gCutscenePaused = false;
            if (gWanderTask && gWanderPed == ped)
            {
                void* taskManager = TaskManager(PedIntelligence(ped));
                if (!taskManager || CurrentPrimaryTask(taskManager) != gWanderTask)
                {
                    gWanderTask = nullptr;
                    gWanderPed = nullptr;
                    gWanderStarted = false;
                }
            }
        }

        // GTA owns vehicle entry and death. Drop our task reference while those
        // states are active, then restart wandering after CJ returns on foot.
        if (!IsPlayerEligibleForWander(ped))
        {
            ClearOurWanderTask(ped);
            gWanderStarted = false;
            gWanderSuppressed = false;
            gTaskRetryFrames = 0;
            return;
        }

        if (gWanderTask && gWanderPed == ped)
        {
            void* taskManager = TaskManager(PedIntelligence(ped));
            void* currentTask = taskManager ? CurrentPrimaryTask(taskManager) : nullptr;
            if (currentTask == gWanderTask)
                return;

            gWanderTask = nullptr;
            gWanderPed = nullptr;
            if (!currentTask)
            {
                // GTA returned to its default player task, for example after
                // vehicle use. It is safe to start wandering again on foot.
                gWanderStarted = false;
                gWanderSuppressed = false;
            }
            else
            {
                // A mission or another native event still owns the primary slot.
                // Respect it instead of repeatedly forcing wandering over it.
                gWanderSuppressed = true;
                gWanderStarted = true;
                if (logger)
                    logger->Info("CJ AI yielded to a native GTA task that took control of the player.");
            }
        }

        if (!gWanderStarted && !gWanderSuppressed)
        {
            if (gTaskRetryFrames > 0)
                --gTaskRetryFrames;
            else if (!StartNativeWander(ped))
                gTaskRetryFrames = 90;
        }
    }

    void OnPedIntelligenceProcess(void* intelligence)
    {
        if (gReady.load(std::memory_order_acquire) && intelligence && gFindPlayerPed)
        {
            // CPedIntelligence::Process runs on the game thread for each ped.
            // Compare its owner with CJ so this hook does not steer ambient peds.
            void* ped = gFindPlayerPed(-1);
            if (ped && PedIntelligence(ped) == intelligence)
            {
                cjai::SetCrashStage(19);
                UpdateNativeWander(ped);
            }
        }

        if (gOriginalPedIntelligenceProcess)
            gOriginalPedIntelligenceProcess(intelligence);
    }
}

namespace cjai
{
    bool InitializeGameBackend()
    {
        if (gReady.load(std::memory_order_acquire))
            return true;

#if !defined(__aarch64__)
        if (logger)
            logger->Error("CJ AI native pedestrian tasks require the arm64-v8a GTA SA 2.11.311 game.");
        return false;
#else
        const uintptr_t gameLibrary = aml ? aml->GetLib("libGame.so") : 0;
        if (!gameLibrary)
        {
            logger->Error("GTA SA 2.11.311 libGame.so was not found.");
            return false;
        }

        gFindPlayerPed = reinterpret_cast<FindPlayerPedFn>(
            aml->GetSym(gameLibrary, "_Z13FindPlayerPedi"));
        gCutsceneRunning = reinterpret_cast<const uint8_t*>(
            aml->GetSym(gameLibrary, "_ZN12CCutsceneMgr10ms_runningE"));
        gTaskNew = reinterpret_cast<TaskNewFn>(
            aml->GetSym(gameLibrary, "_ZN5CTasknwEm"));
        gWanderGangConstructor = reinterpret_cast<WanderGangConstructorFn>(
            aml->GetSym(gameLibrary, "_ZN23CTaskComplexWanderGangC2Eihibf"));
        gWanderGangVtable = reinterpret_cast<void*>(
            aml->GetSym(gameLibrary, "_ZTV23CTaskComplexWanderGang"));
        gSetTask = reinterpret_cast<SetTaskFn>(
            aml->GetSym(gameLibrary, "_ZN12CTaskManager7SetTaskEP5CTaskib"));

        void* intelligenceProcess = reinterpret_cast<void*>(
            aml->GetSym(gameLibrary, "_ZN16CPedIntelligence7ProcessEv"));

        if (!gFindPlayerPed || !gCutsceneRunning || !gTaskNew
            || !gWanderGangConstructor || !gWanderGangVtable || !gSetTask
            || !intelligenceProcess)
        {
            logger->Error("Required 2.11.311 native pedestrian task symbols are incomplete. CJ AI remains disabled.");
            return false;
        }

        if (!aml->Hook(intelligenceProcess,
                       reinterpret_cast<void*>(&OnPedIntelligenceProcess),
                       reinterpret_cast<void**>(&gOriginalPedIntelligenceProcess))
            || !gOriginalPedIntelligenceProcess)
        {
            logger->Error("Could not hook CPedIntelligence::Process for safe game-thread task control.");
            return false;
        }

        gReady.store(true, std::memory_order_release);
        logger->Info("GTA 2.11.311 native pedestrian task backend initialized. CPedIntelligence hook avoids SA:COOP's CPlayerPed controller hook.");
        return true;
#endif
    }

    void ShutdownGameBackend()
    {
        RequestStop();
        gReady.store(false, std::memory_order_release);
    }
}
