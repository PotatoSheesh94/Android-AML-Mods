#include "game_backend.h"

#include "ai_controller.h"
#include "crash_diagnostics.h"
#include "runtime_log.h"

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
    using WanderStandardConstructorFn = void (*)(void* task, int moveState,
                                                 uint8_t direction, bool wanderSensibly);
    using GangWanderConstructorFn = void (*)(void* task, int moveState,
                                              uint8_t direction, uint32_t scanTime,
                                              bool wanderSensibly, float targetRadius);
    using SetTaskFn = void (*)(void* taskManager, void* task,
                               int priority, bool forceNewTask);

    constexpr size_t kPedIntelligenceOffset = 0x538;
    constexpr size_t kPedModelIndexOffset = 0x32;
    constexpr size_t kGangWanderTaskSize = 0x38;
    constexpr uint16_t kFam2ModelId = 106;

    constexpr size_t kTaskManagerOffset = 0x08;
    constexpr size_t kPedHealthOffset = 0x6AC;
    constexpr size_t kPedVehicleOffset = 0x708;
    constexpr size_t kPrimaryTaskSlot = 3;
    constexpr size_t kWanderTaskSize = 0x40;
    constexpr int kPedMoveWalk = 4;

    FindPlayerPedFn gFindPlayerPed = nullptr;
    PedIntelligenceProcessFn gOriginalPedIntelligenceProcess = nullptr;
    TaskNewFn gTaskNew = nullptr;
    WanderStandardConstructorFn gWanderStandardConstructor = nullptr;
    GangWanderConstructorFn gGangWanderConstructor = nullptr;
    SetTaskFn gSetTask = nullptr;
    void* gWanderStandardVtable = nullptr;
    void* gGangWanderVtable = nullptr;
    const uint8_t* gCutsceneRunning = nullptr;

    void* gWanderTask = nullptr;
    void* gWanderPed = nullptr;
    bool gWanderStarted = false;
    bool gWanderSuppressed = false;
    bool gCutscenePaused = false;
    bool gAllocationWarningLogged = false;
    bool gProcessHookLogged = false;
    bool gPlayerProcessLogged = false;
    bool gTaskRetryWarningLogged = false;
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
            cjai::LogRuntime("Native AI task stopped. Manual control restored.");
        }

        gWanderTask = nullptr;
        gWanderPed = nullptr;
    }

    bool StartNativeWander(void* ped)
    {
        if (!ped || !gTaskNew || !gSetTask)
            return false;

        void* intelligence = PedIntelligence(ped);
        void* taskManager = TaskManager(intelligence);
        if (!taskManager)
        {
            if (!gTaskRetryWarningLogged)
                cjai::LogRuntime("WARNING: CJ AI found the player ped, but its task manager is null.");
            gTaskRetryWarningLogged = true;
            return false;
        }

        const bool useGangWander =
            ReadField<uint16_t>(ped, kPedModelIndexOffset) == kFam2ModelId &&
            gGangWanderConstructor && gGangWanderVtable;
        if (!useGangWander && (!gWanderStandardConstructor || !gWanderStandardVtable))
        {
            if (!gTaskRetryWarningLogged)
                cjai::LogRuntime("WARNING: No compatible native task constructor is available for the current player model.");
            gTaskRetryWarningLogged = true;
            return false;
        }

        cjai::SetCrashStage(20);
        const size_t taskSize = useGangWander ? kGangWanderTaskSize : kWanderTaskSize;
        void* task = gTaskNew(taskSize);
        if (!task)
        {
            if (!gAllocationWarningLogged)
            {
                if (logger)
                    logger->Print(LogP_Warn, "GTA could not allocate a native wander task. CJ AI will retry shortly.");
                cjai::LogRuntime("WARNING: GTA task allocator returned null. AI will retry after a delay.");
            }
            gAllocationWarningLogged = true;
            return false;
        }

        std::memset(task, 0, taskSize);
        cjai::SetCrashStage(21);
        if (useGangWander)
        {
            // Match the native task assigned to ordinary Grove Street gang peds.
            // This is the regular gang-ped wander task, not a leadership task.
            gGangWanderConstructor(task, kPedMoveWalk, 0, 5000, true, 0.5f);
            *reinterpret_cast<void**>(task) =
                static_cast<uint8_t*>(gGangWanderVtable) + 16;
        }
        else
        {
            gWanderStandardConstructor(task, kPedMoveWalk, 0, true);
            *reinterpret_cast<void**>(task) =
                static_cast<uint8_t*>(gWanderStandardVtable) + 16;
        }

        cjai::SetCrashStage(22);
        gSetTask(taskManager, task, static_cast<int>(kPrimaryTaskSlot), false);
        if (CurrentPrimaryTask(taskManager) != task)
        {
            if (logger)
                logger->Print(LogP_Warn, "GTA did not accept the native wander task. CJ AI will not override another task.");
            cjai::LogRuntime("WARNING: GTA rejected the native AI task. Existing task was preserved.");
            gWanderTask = nullptr;
            gWanderPed = nullptr;
            gWanderSuppressed = true;
            gWanderStarted = true;
            return false;
        }

        gWanderTask = task;
        gWanderPed = ped;
        gWanderIsgang leader = startgang leader;
        gAllocationWarningLogged = false;
        gTaskRetryFrames = 0;
        gWanderStarted = true;
        gTaskRetryWarningLogged = false;
        cjai::SetCrashStage(23);
        cjai::LogRuntime(useGangWander ? "FAM2 native ordinary gang-member wander task installed." : "Native standard pedestrian wander task installed.");
        if (logger)
        {
            if (useGangWander)
                logger->Info("CJ AI started GTA's native ordinary Grove Street gang-member wander task. No gang leadership or recruitment behavior is used.");
            else
                logger->Info("CJ AI started GTA's native standard wander task. Camera and player movement input are untouched.");
        }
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
                cjai::LogRuntime("AI yielded to a higher-priority GTA task and will not override it.");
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
        if (!gProcessHookLogged && intelligence)
        {
            gProcessHookLogged = true;
            cjai::LogRuntime("CPedIntelligence::Process hook is receiving game-thread calls.");
        }
        if (gReady.load(std::memory_order_acquire) && intelligence && gFindPlayerPed)
        {
            // CPedIntelligence::Process runs on the game thread for each ped.
            // Compare its owner with CJ so this hook does not steer ambient peds.
            void* ped = gFindPlayerPed(-1);
            if (ped && PedIntelligence(ped) == intelligence)
            {
                if (!gPlayerProcessLogged)
                {
                    gPlayerProcessLogged = true;
                    cjai::LogRuntime("CJ player intelligence matched. Native AI update loop is active.");
                }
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
        cjai::LogRuntime("ERROR: Native pedestrian backend requires arm64-v8a.");
        return false;
#else
        const uintptr_t gameLibrary = aml ? aml->GetLib("libGame.so") : 0;
        if (!gameLibrary)
        {
            logger->Error("GTA SA 2.11.311 libGame.so was not found.");
            cjai::LogRuntime("ERROR: Backend could not find libGame.so.");
            return false;
        }

        gFindPlayerPed = reinterpret_cast<FindPlayerPedFn>(
            aml->GetSym(gameLibrary, "_Z13FindPlayerPedi"));
        gCutsceneRunning = reinterpret_cast<const uint8_t*>(
            aml->GetSym(gameLibrary, "_ZN12CCutsceneMgr10ms_runningE"));
        gTaskNew = reinterpret_cast<TaskNewFn>(
            aml->GetSym(gameLibrary, "_ZN5CTasknwEm"));
        // The game's constructor uses eMoveState (an enum), not a plain int.
        // Its C++ mangled name therefore encodes 10eMoveState even though both
        // types use the same ARM64 calling convention. Keep older ABI spellings
        // as fallbacks for compatible game builds.
        const char* wanderConstructorSymbol = nullptr;
        const char* wanderConstructorCandidates[] = {
            "_ZN26CTaskComplexWanderStandardC2E10eMoveStatehb",
            "_ZN26CTaskComplexWanderStandardC1E10eMoveStatehb",
            "_ZN26CTaskComplexWanderStandardC2Eihb",
            "_ZN26CTaskComplexWanderStandardC1Eihb"
        };
        for (const char* candidate : wanderConstructorCandidates)
        {
            void* symbol = reinterpret_cast<void*>(aml->GetSym(gameLibrary, candidate));
            if (symbol)
            {
                gWanderStandardConstructor =
                    reinterpret_cast<WanderStandardConstructorFn>(symbol);
                wanderConstructorSymbol = candidate;
                break;
            }
        }
        cjai::LogRuntimef("Wander constructor lookup: %s",
            wanderConstructorSymbol ? wanderConstructorSymbol : "no supported constructor symbol found");
        gWanderStandardVtable = reinterpret_cast<void*>(
            aml->GetSym(gameLibrary, "_ZTV26CTaskComplexWanderStandard"));
        gSetTask = reinterpret_cast<SetTaskFn>(
            aml->GetSym(gameLibrary, "_ZN12CTaskManager7SetTaskEP5CTaskib"));

        const char* gangWanderConstructorSymbol = nullptr;
        const char* gangWanderConstructorCandidates[] = {
            "_ZN22CTaskComplexWanderGangC2E10eMoveStatejhbf",
            "_ZN22CTaskComplexWanderGangC1E10eMoveStatejhbf",
            "_ZN22CTaskComplexWanderGangC2Eihjbf",
            "_ZN22CTaskComplexWanderGangC1Eihjbf"
        };
        for (const char* candidate : gangWanderConstructorCandidates)
        {
            void* symbol = reinterpret_cast<void*>(aml->GetSym(gameLibrary, candidate));
            if (symbol)
            {
                gGangWanderConstructor = reinterpret_cast<GangWanderConstructorFn>(symbol);
                gangWanderConstructorSymbol = candidate;
                break;
            }
        }
        gGangWanderVtable = reinterpret_cast<void*>(
            aml->GetSym(gameLibrary, "_ZTV22CTaskComplexWanderGang"));
        cjai::LogRuntimef("FAM2 ordinary gang-wander constructor lookup: %s",
            gangWanderConstructorSymbol ? gangWanderConstructorSymbol : "no supported constructor symbol found");

        void* intelligenceProcess = reinterpret_cast<void*>(
            aml->GetSym(gameLibrary, "_ZN16CPedIntelligence7ProcessEv"));

        cjai::LogRuntimef("Required symbols: player=%s allocator=%s wander_ctor=%s wander_vtable=%s set_task=%s intelligence_process=%s",
            gFindPlayerPed ? "OK" : "MISSING", gTaskNew ? "OK" : "MISSING",
            gWanderStandardConstructor ? "OK" : "MISSING", gWanderStandardVtable ? "OK" : "MISSING",
            gSetTask ? "OK" : "MISSING", intelligenceProcess ? "OK" : "MISSING");
        cjai::LogRuntimef("Optional safety symbol: cutscene_state=%s",
            gCutsceneRunning ? "OK" : "MISSING (cutscene pause unavailable)");
        cjai::LogRuntimef("FAM2 ordinary gang-wander symbols: ctor=%s vtable=%s",
            gGangWanderConstructor ? "OK" : "MISSING",
            gGangWanderVtable ? "OK" : "MISSING");

        // FAM2 uses CTaskComplexWanderGang, the ordinary gang-ped wander task.
        // It does not require a player group and never assigns gang leadership.
        const bool fam2TaskAvailable = gGangWanderConstructor && gGangWanderVtable;
        const bool standardWanderAvailable =
            gWanderStandardConstructor && gWanderStandardVtable;

        if (!gFindPlayerPed || !gTaskNew || !gSetTask || !intelligenceProcess ||
            (!standardWanderAvailable && !fam2TaskAvailable))
        {
            logger->Error("Required native pedestrian task symbols are incomplete. CJ AI remains disabled.");
            cjai::LogRuntime("ERROR: No supported native task constructor is available for this build.");
            return false;
        }

        // The cutscene flag is a safety enhancement, not a dependency of the
        // native task backend. SA:COOP also treats this exported global as
        // optional. UpdateNativeWander already null-checks it before reading.
        // Do not disable all autonomous control just because this one global
        // is absent from the active libGame symbol table.
        if (!gCutsceneRunning)
        {
            logger->Print(LogP_Warn, "CJ AI could not resolve the optional cutscene flag. Native task control will use GTA task ownership checks.");
            cjai::LogRuntime("WARNING: Optional cutscene flag missing. Backend can continue without direct cutscene-state polling.");
        }

        if (!aml->Hook(intelligenceProcess,
                       reinterpret_cast<void*>(&OnPedIntelligenceProcess),
                       reinterpret_cast<void**>(&gOriginalPedIntelligenceProcess))
            || !gOriginalPedIntelligenceProcess)
        {
            logger->Error("Could not hook CPedIntelligence::Process for safe game-thread task control.");
            cjai::LogRuntime("ERROR: CPedIntelligence::Process hook installation failed.");
            return false;
        }

        gReady.store(true, std::memory_order_release);
        logger->Info("GTA 2.11.311 native pedestrian task backend initialized. CPedIntelligence hook avoids SA:COOP's CPlayerPed controller hook.");
        cjai::LogRuntime("Backend ready. CPedIntelligence::Process hook installed for local CJ only.");
        if (fam2TaskAvailable)
        {
            logger->Info("FAM2 ordinary Grove Street gang-member wander task is available.");
            cjai::LogRuntime("FAM2 ordinary gang-member task support is available. No gang group is required.");
        }
        else if (standardWanderAvailable)
        {
            logger->Print(LogP_Warn, "FAM2 gang-wander task symbols unavailable. CJ AI will use standard native wandering.");
            cjai::LogRuntime("WARNING: FAM2 gang-wander task unavailable. Standard wandering fallback remains available.");
        }
        else
        {
            logger->Print(LogP_Warn, "No compatible native wander task is available.");
            cjai::LogRuntime("WARNING: No supported native wander task is available.");
        }
        return true;
#endif
    }

    void ShutdownGameBackend()
    {
        RequestStop();
        gReady.store(false, std::memory_order_release);
    }
}
