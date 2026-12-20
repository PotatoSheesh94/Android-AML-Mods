#include "game_backend.h"

#include "ai_controller.h"
#include "vehicle_threat.h"
#include "navigation_math.h"
#include "crash_diagnostics.h"

#include <atomic>
#include <cstddef>
#include <cmath>
#include <cstdint>
#include <ctime>

#include <mod/amlmod.h>
#include <mod/logger.h>

namespace
{
    using FindPlayerPedFn = void* (*)(int playerId);
    using GetPadFn = void* (*)(int padNumber);
    using GetWalkAxisFn = int16_t (*)(void* pad);
    using GetSprintFn = bool (*)(void* pad, int sprintType);
    using TaskNewFn = void* (*)(size_t size);
    using JumpConstructorFn = void (*)(void* task, int forceClimb);
    using FindActiveTaskFn = void* (*)(const void* taskManager, int taskType);
    using SetTaskFn = void (*)(void* taskManager, void* task, int priority, bool forceNewTask);
    using VehicleCollisionScanFn = void (*)(void* scanner, const void* ped, void** entities, int count);
#if defined(__aarch64__)
    struct NodeAddress { uint16_t area, node; };
#endif

    constexpr size_t kEntityMatrixOffset = 0x18;
    constexpr size_t kEntityPlacementOffset = 0x08;
    constexpr size_t kPhysicalMoveSpeedOffset = 0x68;
    constexpr size_t kPedIntelligenceOffset = 0x538;
    constexpr size_t kPedHealthOffset = 0x6AC;
    constexpr size_t kPedVehicleOffset = 0x708;
    constexpr size_t kPedFlagsOffset = 0x585;
    constexpr size_t kTaskManagerOffset = 0x08;

    constexpr int kTaskSimpleJump = 210;
    constexpr int kTaskComplexJump = 211;
    constexpr size_t kTaskComplexJumpArm64Size = 0x40;
    constexpr int kPhysicalResponsePriority = 0;
#if defined(__aarch64__)
    constexpr size_t kPathAreaNodesOffset = 0x1008;
    constexpr size_t kPathTotalNodesOffset = 0x1FC8;
    constexpr size_t kPathVehicleNodesOffset = 0x20E8;
    constexpr size_t kPathNodeSize = 0x28;
    constexpr size_t kPathNodePositionOffset = 0x10;
    constexpr size_t kPathNodeWaterFlagsOffset = 0x20;
    constexpr uint8_t kPathNodeWaterFlag = 0x80;
    constexpr uint8_t kPedestrianPathType = 1;
    constexpr size_t kPathAreaCount = 72;
    // Match SA:COOP's verified 1000-node DoPathSearch output capacity.
    constexpr size_t kMaxPathNodes = 1000;
    constexpr size_t kMaxDestinationCandidates = 128;
    constexpr uint64_t kNavigationRefreshMs = 90;
    constexpr uint64_t kWalkDurationMinMs = 3500;
    constexpr uint64_t kWalkDurationRangeMs = 4500;
    constexpr uint64_t kJogDurationMinMs = 2800;
    constexpr uint64_t kJogDurationRangeMs = 4200;
    constexpr uint64_t kSprintDurationMinMs = 1500;
    constexpr uint64_t kSprintDurationRangeMs = 1700;
    constexpr uint64_t kSprintRecoveryMinMs = 9000;
    constexpr uint64_t kSprintRecoveryRangeMs = 7000;
    constexpr uint64_t kNavigationReplanMs = 18000;
    constexpr float kDestinationMinDistance = 12.0f;
    constexpr float kDestinationMaxDistance = 42.0f;
    constexpr float kWaypointReachDistance = 2.4f;
    constexpr NodeAddress kNoNode{0xFFFF, 0xFFFF};
#endif
    constexpr float kPredictionHorizonSeconds = 2.5f;
    constexpr float kVehicleSafetyRadius = 2.2f;
    constexpr uint64_t kDodgeInputDurationMs = 650;
    constexpr uint64_t kJumpCooldownMs = 1800;

    struct Vector3 { float x, y, z; };
#if defined(__aarch64__)
    static_assert(sizeof(NodeAddress) == 4, "GTA CNodeAddress must remain two 16-bit fields");
    static_assert(sizeof(Vector3) == 12, "GTA CVector must remain three 32-bit floats");
    using FindClosestPedNodeFn = NodeAddress (*)(void*, Vector3, uint8_t, float, bool, bool, bool, bool, bool);
    using PedPathSearchFn = void (*)(void*, uint8_t, Vector3, NodeAddress, Vector3,
                                     NodeAddress*, int16_t*, int, float*, float,
                                     NodeAddress*, float, bool, NodeAddress, bool, bool);
#endif

    FindPlayerPedFn gFindPlayerPed = nullptr;
    GetPadFn gGetPad = nullptr;
    GetWalkAxisFn gOriginalWalkLeftRight = nullptr;
    GetWalkAxisFn gOriginalWalkUpDown = nullptr;
    GetSprintFn gOriginalGetSprint = nullptr;
    TaskNewFn gTaskNew = nullptr;
    JumpConstructorFn gJumpConstructor = nullptr;
    FindActiveTaskFn gFindActiveTask = nullptr;
    SetTaskFn gSetTask = nullptr;
    VehicleCollisionScanFn gOriginalVehicleCollisionScan = nullptr;
    const uint8_t* gCutsceneRunning = nullptr;
#if defined(__aarch64__)
    uint8_t* gPathFind = nullptr;
    uint8_t* gCamera = nullptr;
    FindClosestPedNodeFn gFindClosestPedNode = nullptr;
    PedPathSearchFn gPedPathSearch = nullptr;
    struct NavigationState
    {
        Vector3 points[kMaxPathNodes]{};
        int count = 0;
        int next = 0;
        Vector3 destination{};
        uint64_t lastPlanMs = 0;
        uint64_t lastAttemptMs = 0;
        uint64_t lastUpdateMs = 0;
        uint64_t idleUntilMs = 0;
        uint64_t lastFailureLogMs = 0;
        uint64_t locomotionUntilMs = 0;
        uint64_t sprintCooldownUntilMs = 0;
        uint8_t locomotionMode = 0; // 0 walk, 1 light jog, 2 sprint
        float inputMagnitude = 0.5f;
        uint32_t randomState = 0xA341316Cu;
        bool ready = false;
    } gNavigation;
    std::atomic<int16_t> gNavigationLeftRight{0};
    std::atomic<int16_t> gNavigationUpDown{0};
    std::atomic<bool> gNavigationSprint{false};
#endif

    std::atomic<bool> gReady{false};
    std::atomic<bool> gVehicleAvoidanceReady{false};
    std::atomic<int16_t> gDodgeStick{0};
    std::atomic<uint64_t> gDodgeUntilMs{0};
    std::atomic<uint64_t> gLastJumpMs{0};

    uint64_t MonotonicMilliseconds()
    {
        timespec ts{};
        if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
            return 0;
        return static_cast<uint64_t>(ts.tv_sec) * 1000ULL
             + static_cast<uint64_t>(ts.tv_nsec / 1000000ULL);
    }

    template <typename T>
    T ReadField(const void* object, size_t offset)
    {
        if (!object)
            return T{};
        const auto* bytes = static_cast<const uint8_t*>(object);
        return *reinterpret_cast<const T*>(bytes + offset);
    }

    Vector3 EntityPosition(const void* entity)
    {
        void* matrix = ReadField<void*>(entity, kEntityMatrixOffset);
        if (matrix)
        {
            const auto* bytes = static_cast<const uint8_t*>(matrix);
            return *reinterpret_cast<const Vector3*>(bytes + 0x30);
        }
        return ReadField<Vector3>(entity, kEntityPlacementOffset);
    }

    Vector3 EntityMoveSpeed(const void* entity)
    {
        return ReadField<Vector3>(entity, kPhysicalMoveSpeedOffset);
    }

#if defined(__aarch64__)
    void ClearPedestrianNavigation()
    {
        gNavigation.ready = false;
        gNavigation.count = 0;
        gNavigation.next = 0;
        gNavigation.lastPlanMs = 0;
        gNavigation.lastAttemptMs = 0;
        gNavigation.idleUntilMs = 0;
        gNavigation.locomotionUntilMs = 0;
        gNavigation.sprintCooldownUntilMs = 0;
        gNavigation.locomotionMode = 0;
        gNavigation.inputMagnitude = 0.5f;
        gNavigationSprint.store(false, std::memory_order_release);
        gNavigationLeftRight.store(0, std::memory_order_release);
        gNavigationUpDown.store(0, std::memory_order_release);
    }
#endif

    bool IsAutonomousPlayerPad(void* pad)
    {
        if (!gReady.load(std::memory_order_acquire)
            || !pad || !gFindPlayerPed || !gGetPad)
            return false;
        if (cjai::GetState() != cjai::State::Requested)
        {
#if defined(__aarch64__)
            ClearPedestrianNavigation();
#endif
            return false;
        }
        void* ped = gFindPlayerPed(-1);
        if (!ped || pad != gGetPad(0))
            return false;
#if defined(__aarch64__)
        if (ReadField<float>(ped, kPedHealthOffset) <= 0.0f
            || ReadField<void*>(ped, kPedVehicleOffset)
            || (gCutsceneRunning && *gCutsceneRunning != 0U))
        {
            ClearPedestrianNavigation();
            return false;
        }
#endif
        return true;
    }

#if defined(__aarch64__)
    uint32_t NextNavigationRandom()
    {
        uint32_t x = gNavigation.randomState;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        gNavigation.randomState = x ? x : 0xA341316Cu;
        return gNavigation.randomState;
    }

    void EndSprintCooldown(uint64_t now)
    {
        if (gNavigation.locomotionMode == 2)
            gNavigation.sprintCooldownUntilMs = now + kSprintRecoveryMinMs
                + (NextNavigationRandom() % kSprintRecoveryRangeMs);
        gNavigation.locomotionMode = 0;
        gNavigation.locomotionUntilMs = 0;
        gNavigationSprint.store(false, std::memory_order_release);
    }

    void LogNavigationFailure(uint64_t now, const char* message)
    {
        if (logger && (gNavigation.lastFailureLogMs == 0
            || now < gNavigation.lastFailureLogMs
            || now - gNavigation.lastFailureLogMs >= 10000))
        {
            logger->Print(LogP_Warn, "%s", message);
            gNavigation.lastFailureLogMs = now;
        }
    }

    uint8_t* PathAreaNodes(uint32_t area)
    {
        if (!gPathFind || area >= kPathAreaCount)
            return nullptr;
        return ReadField<uint8_t*>(gPathFind, kPathAreaNodesOffset + area * sizeof(void*));
    }

    bool PathNodePosition(NodeAddress address, Vector3& out)
    {
        if (address.area >= kPathAreaCount)
            return false;
        uint8_t* nodes = PathAreaNodes(address.area);
        if (!nodes)
            return false;
        const uint32_t total = ReadField<uint32_t>(gPathFind, kPathTotalNodesOffset + address.area * sizeof(uint32_t));
        if (address.node >= total)
            return false;
        const uint8_t* node = nodes + static_cast<size_t>(address.node) * kPathNodeSize;
        out.x = static_cast<float>(ReadField<int16_t>(node, kPathNodePositionOffset)) / 8.0f;
        out.y = static_cast<float>(ReadField<int16_t>(node, kPathNodePositionOffset + 2)) / 8.0f;
        out.z = static_cast<float>(ReadField<int16_t>(node, kPathNodePositionOffset + 4)) / 8.0f;
        return std::isfinite(out.x) && std::isfinite(out.y) && std::isfinite(out.z);
    }

    bool IsPedestrianNode(NodeAddress address, Vector3& position)
    {
        if (address.area >= kPathAreaCount)
            return false;
        uint8_t* nodes = PathAreaNodes(address.area);
        if (!nodes)
            return false;
        const uint32_t total = ReadField<uint32_t>(gPathFind, kPathTotalNodesOffset + address.area * sizeof(uint32_t));
        const uint32_t vehicles = ReadField<uint32_t>(gPathFind, kPathVehicleNodesOffset + address.area * sizeof(uint32_t));
        if (vehicles > total || address.node < vehicles || address.node >= total)
            return false;
        const uint8_t* node = nodes + static_cast<size_t>(address.node) * kPathNodeSize;
        if ((node[kPathNodeWaterFlagsOffset] & kPathNodeWaterFlag) != 0)
            return false;
        return PathNodePosition(address, position);
    }

    bool PlanPedestrianRoute(const Vector3& origin, uint64_t now)
    {
        if (!gPathFind || !gFindClosestPedNode || !gPedPathSearch)
            return false;

        cjai::SetCrashStage(10);
        NodeAddress start = gFindClosestPedNode(
            gPathFind, origin, kPedestrianPathType, 80.0f,
            false, false, false, false, false);
        Vector3 startPosition{};
        if (!IsPedestrianNode(start, startPosition))
            return false;
        const float startDx = startPosition.x - origin.x;
        const float startDy = startPosition.y - origin.y;
        if (startDx * startDx + startDy * startDy > 6400.0f)
            return false;

        struct Candidate
        {
            NodeAddress address;
            Vector3 position;
        };
        Candidate candidates[kMaxDestinationCandidates]{};
        size_t candidateCount = 0;
        uint32_t seen = 0;

        for (uint32_t area = 0; area < kPathAreaCount; ++area)
        {
            // Keep exterior and interior routes separate. Interior node areas are 64 through 71.
            if ((start.area >= 64 && area != start.area) || (start.area < 64 && area >= 64))
                continue;
            uint8_t* nodes = PathAreaNodes(area);
            if (!nodes)
                continue;
            const uint32_t total = ReadField<uint32_t>(gPathFind, kPathTotalNodesOffset + area * sizeof(uint32_t));
            const uint32_t vehicles = ReadField<uint32_t>(gPathFind, kPathVehicleNodesOffset + area * sizeof(uint32_t));
            if (vehicles >= total || total > 20000)
                continue;

            for (uint32_t index = vehicles; index < total; ++index)
            {
                const uint8_t* node = nodes + static_cast<size_t>(index) * kPathNodeSize;
                if ((node[kPathNodeWaterFlagsOffset] & kPathNodeWaterFlag) != 0)
                    continue;

                Vector3 position{};
                if (!PathNodePosition({static_cast<uint16_t>(area), static_cast<uint16_t>(index)}, position))
                    continue;

                const float dx = position.x - origin.x;
                const float dy = position.y - origin.y;
                const float dz = position.z - origin.z;
                const float distanceSquared = dx * dx + dy * dy;
                if (distanceSquared < kDestinationMinDistance * kDestinationMinDistance
                    || distanceSquared > kDestinationMaxDistance * kDestinationMaxDistance
                    || std::fabs(dz) > 3.0f)
                    continue;

                ++seen;
                Candidate candidate{{static_cast<uint16_t>(area), static_cast<uint16_t>(index)}, position};
                if (candidateCount < kMaxDestinationCandidates)
                    candidates[candidateCount++] = candidate;
                else
                {
                    const uint32_t slot = NextNavigationRandom() % seen;
                    if (slot < kMaxDestinationCandidates)
                        candidates[slot] = candidate;
                }
            }
        }

        if (candidateCount == 0)
        {
            LogNavigationFailure(now, "No loaded pedestrian nodes are available near CJ. Waiting for the game to load a route area.");
            return false;
        }

        NodeAddress routeNodes[kMaxPathNodes]{};
        for (size_t attempt = 0; attempt < 12; ++attempt)
        {
            const Candidate& candidate = candidates[NextNavigationRandom() % candidateCount];
            int16_t count = 0;
            float routeDistance = 0.0f;
            NodeAddress targetHint = candidate.address;
            cjai::SetCrashStage(11);
            gPedPathSearch(
                gPathFind, kPedestrianPathType, origin, start, candidate.position,
                routeNodes, &count, static_cast<int>(kMaxPathNodes), &routeDistance,
                999999.0f, &targetHint, 999999.0f, false, kNoNode, false, false);

            if (count < 2 || count > static_cast<int16_t>(kMaxPathNodes)
                || !std::isfinite(routeDistance) || routeDistance <= 0.0f)
                continue;

            Vector3 points[kMaxPathNodes]{};
            bool valid = true;
            for (int i = 0; i < count; ++i)
            {
                if (!IsPedestrianNode(routeNodes[i], points[i]))
                {
                    valid = false;
                    break;
                }
            }
            if (!valid)
                continue;

            for (int i = 0; i < count; ++i)
                gNavigation.points[i] = points[i];
            gNavigation.count = count;
            gNavigation.next = 0;
            gNavigation.destination = candidate.position;
            gNavigation.lastPlanMs = now;
            gNavigation.locomotionUntilMs = 0;
            gNavigation.ready = true;
            if (logger)
                logger->Info("CJ AI pedestrian route planned: %d nodes, %.1f metres.", count, routeDistance);
            return true;
        }
        LogNavigationFailure(now, "Pedestrian nodes are loaded, but GTA could not build a connected route. CJ AI is waiting.");
        return false;
    }

    void UpdateLocomotion(uint64_t now, float remainingDistance)
    {
        const uint8_t previousMode = gNavigation.locomotionMode;
        const bool firstSelection = gNavigation.locomotionUntilMs == 0;
        if (gNavigation.locomotionMode == 2 && remainingDistance < 8.0f)
        {
            EndSprintCooldown(now);
            gNavigation.locomotionMode = 1;
            gNavigation.locomotionUntilMs = now + 1800ULL;
        }
        else if (gNavigation.locomotionUntilMs == 0 || now >= gNavigation.locomotionUntilMs)
        {
            if (gNavigation.locomotionMode == 2)
                gNavigation.sprintCooldownUntilMs = now + kSprintRecoveryMinMs
                    + (NextNavigationRandom() % kSprintRecoveryRangeMs);

            const bool canSprint = now >= gNavigation.sprintCooldownUntilMs
                && remainingDistance >= 18.0f
                && (NextNavigationRandom() % 100U) < 18U;
            if (canSprint)
            {
                gNavigation.locomotionMode = 2;
                gNavigation.locomotionUntilMs = now + kSprintDurationMinMs
                    + (NextNavigationRandom() % kSprintDurationRangeMs);
            }
            else if ((NextNavigationRandom() % 100U) < 48U)
            {
                gNavigation.locomotionMode = 0;
                gNavigation.locomotionUntilMs = now + kWalkDurationMinMs
                    + (NextNavigationRandom() % kWalkDurationRangeMs);
            }
            else
            {
                gNavigation.locomotionMode = 1;
                gNavigation.locomotionUntilMs = now + kJogDurationMinMs
                    + (NextNavigationRandom() % kJogDurationRangeMs);
            }
        }

        if (firstSelection || gNavigation.locomotionMode != previousMode)
        {
            switch (gNavigation.locomotionMode)
            {
                case 2:
                    gNavigation.inputMagnitude = 1.0f;
                    break;
                case 1:
                    gNavigation.inputMagnitude = 0.76f
                        + static_cast<float>(NextNavigationRandom() % 13U) / 100.0f;
                    break;
                default:
                    gNavigation.inputMagnitude = 0.43f
                        + static_cast<float>(NextNavigationRandom() % 16U) / 100.0f;
                    break;
            }
        }
        gNavigationSprint.store(gNavigation.locomotionMode == 2 && remainingDistance >= 8.0f,
                                std::memory_order_release);
    }

    void UpdatePedestrianNavigation(uint64_t now)
    {
        cjai::SetCrashStage(12);
        if (now >= gNavigation.lastUpdateMs
            && now - gNavigation.lastUpdateMs < kNavigationRefreshMs)
            return;
        gNavigation.lastUpdateMs = now;

        void* ped = gFindPlayerPed ? gFindPlayerPed(-1) : nullptr;
        if (!ped || !gCamera)
        {
            gNavigation.ready = false;
            gNavigationSprint.store(false, std::memory_order_release);
            gNavigationLeftRight.store(0, std::memory_order_release);
            gNavigationUpDown.store(0, std::memory_order_release);
            return;
        }

        const Vector3 position = EntityPosition(ped);
        const bool failedPlanCooldown = !gNavigation.ready && gNavigation.lastAttemptMs != 0
            && now >= gNavigation.lastAttemptMs && now - gNavigation.lastAttemptMs < 1500;
        const bool idlePause = !gNavigation.ready && now < gNavigation.idleUntilMs;
        const bool needsPlan = (!gNavigation.ready && !failedPlanCooldown && !idlePause)
            || (gNavigation.ready && (gNavigation.next >= gNavigation.count
            || (now >= gNavigation.lastPlanMs && now - gNavigation.lastPlanMs > kNavigationReplanMs)));

        if (needsPlan)
        {
            gNavigation.lastAttemptMs = now;
            if (!PlanPedestrianRoute(position, now))
            {
                EndSprintCooldown(now);
                gNavigation.ready = false;
                gNavigationSprint.store(false, std::memory_order_release);
                gNavigationLeftRight.store(0, std::memory_order_release);
                gNavigationUpDown.store(0, std::memory_order_release);
                return;
            }
        }

        if (!gNavigation.ready)
        {
            gNavigationSprint.store(false, std::memory_order_release);
            gNavigationLeftRight.store(0, std::memory_order_release);
            gNavigationUpDown.store(0, std::memory_order_release);
            return;
        }

        while (gNavigation.next < gNavigation.count)
        {
            const Vector3& waypoint = gNavigation.points[gNavigation.next];
            const float dx = waypoint.x - position.x;
            const float dy = waypoint.y - position.y;
            if (dx * dx + dy * dy > kWaypointReachDistance * kWaypointReachDistance)
                break;
            ++gNavigation.next;
        }

        if (gNavigation.next >= gNavigation.count)
        {
            EndSprintCooldown(now);
            gNavigation.ready = false;
            gNavigation.idleUntilMs = now + 1200ULL + (NextNavigationRandom() % 2400ULL);
            gNavigationSprint.store(false, std::memory_order_release);
            gNavigation.locomotionUntilMs = 0;
            gNavigationLeftRight.store(0, std::memory_order_release);
            gNavigationUpDown.store(0, std::memory_order_release);
            return;
        }

        const Vector3& waypoint = gNavigation.points[gNavigation.next];
        const float dx = waypoint.x - position.x;
        const float dy = waypoint.y - position.y;
        const float length = std::sqrt(dx * dx + dy * dy);
        float remainingRouteDistance = length;
        for (int i = gNavigation.next + 1; i < gNavigation.count; ++i)
        {
            const Vector3& previous = gNavigation.points[i - 1];
            const Vector3& next = gNavigation.points[i];
            remainingRouteDistance += std::hypot(next.x - previous.x, next.y - previous.y);
        }
        UpdateLocomotion(now, remainingRouteDistance);
        if (!std::isfinite(length) || length < 0.01f)
        {
            gNavigationSprint.store(false, std::memory_order_release);
            gNavigationLeftRight.store(0, std::memory_order_release);
            gNavigationUpDown.store(0, std::memory_order_release);
            return;
        }

        const Vector3 cameraRight = ReadField<Vector3>(gCamera, 0x970);
        const Vector3 cameraForward = ReadField<Vector3>(gCamera, 0x980);
        const cjai::NavigationAxes axes = cjai::CalculateNavigationAxes(
            {dx / length, dy / length},
            {cameraRight.x, cameraRight.y},
            {cameraForward.x, cameraForward.y},
            gNavigation.inputMagnitude);
        gNavigationLeftRight.store(axes.leftRight, std::memory_order_release);
        gNavigationUpDown.store(axes.upDown, std::memory_order_release);
    }
#endif

    int16_t AutonomousLeftRight()
    {
        const uint64_t now = MonotonicMilliseconds();
        if (now < gDodgeUntilMs.load(std::memory_order_acquire))
            return gDodgeStick.load(std::memory_order_acquire);
#if defined(__aarch64__)
        UpdatePedestrianNavigation(now);
        return gNavigationLeftRight.load(std::memory_order_acquire);
#else
        return 0;
#endif
    }

    int16_t AutonomousUpDown()
    {
#if defined(__aarch64__)
        UpdatePedestrianNavigation(MonotonicMilliseconds());
        return gNavigationUpDown.load(std::memory_order_acquire);
#else
        return 0;
#endif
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

    bool OnGetSprint(void* pad, int sprintType)
    {
        cjai::SetCrashStage(14);
        if (IsAutonomousPlayerPad(pad))
        {
#if defined(__aarch64__)
            if (MonotonicMilliseconds() < gDodgeUntilMs.load(std::memory_order_acquire))
                return false;
            return gNavigationSprint.load(std::memory_order_acquire);
#else
            return false;
#endif
        }
        return gOriginalGetSprint ? gOriginalGetSprint(pad, sprintType) : false;
    }

#if defined(__aarch64__)
    bool IsPlayerEligibleForEvasion(const void* ped)
    {
        if (!ped || !gFindPlayerPed || gFindPlayerPed(-1) != ped)
            return false;
        if (ReadField<float>(ped, kPedHealthOffset) <= 0.0f)
            return false;
        const uint8_t flags = ReadField<uint8_t>(ped, kPedFlagsOffset);
        if ((flags & 0x03U) != 0U || ReadField<void*>(ped, kPedVehicleOffset))
            return false;
        if (gCutsceneRunning && *gCutsceneRunning != 0U)
            return false;
        return true;
    }

    int16_t LocalDodgeDirection(const void* ped,
                                const cjai::VehicleThreatInput& input,
                                int dodgeSide)
    {
        const float lateralX = -input.relativeVelocity.y * static_cast<float>(dodgeSide);
        const float lateralY = input.relativeVelocity.x * static_cast<float>(dodgeSide);
        void* matrix = ReadField<void*>(ped, kEntityMatrixOffset);
        if (!matrix)
            return dodgeSide > 0 ? 100 : -100;
        const auto* bytes = static_cast<const uint8_t*>(matrix);
        const Vector3 right = *reinterpret_cast<const Vector3*>(bytes);
        const float projection = lateralX * right.x + lateralY * right.y;
        return projection >= 0.0f ? 100 : -100;
    }

    void TryIssueJumpTask(void* ped, uint64_t now)
    {
        if (!gTaskNew || !gJumpConstructor || !gFindActiveTask || !gSetTask)
            return;
        const uint64_t lastJump = gLastJumpMs.load(std::memory_order_acquire);
        if (now >= lastJump && now - lastJump < kJumpCooldownMs)
            return;
        void* intelligence = ReadField<void*>(ped, kPedIntelligenceOffset);
        if (!intelligence)
            return;
        auto* taskManager = static_cast<uint8_t*>(intelligence) + kTaskManagerOffset;
        if (gFindActiveTask(taskManager, kTaskComplexJump)
            || gFindActiveTask(taskManager, kTaskSimpleJump))
            return;
        void* task = gTaskNew(kTaskComplexJumpArm64Size);
        if (!task)
            return;
        gJumpConstructor(task, 0);
        gSetTask(taskManager, task, kPhysicalResponsePriority, false);
        gLastJumpMs.store(now, std::memory_order_release);
    }

    void OnVehicleCollisionScan(void* scanner, const void* ped, void** entities, int count)
    {
        if (gOriginalVehicleCollisionScan)
            gOriginalVehicleCollisionScan(scanner, ped, entities, count);

        if (!gReady.load(std::memory_order_acquire)
            || !gVehicleAvoidanceReady.load(std::memory_order_acquire)
            || cjai::GetState() != cjai::State::Requested
            || !IsPlayerEligibleForEvasion(ped)
            || !entities || count <= 0)
            return;

        if (count > 16)
            count = 16;

        const Vector3 pedPosition = EntityPosition(ped);
        const Vector3 pedSpeed = EntityMoveSpeed(ped);
        bool foundThreat = false;
        float bestDistance = kVehicleSafetyRadius;
        cjai::VehicleThreatInput bestInput{};
        cjai::VehicleThreat bestThreat{false, 0.0f, 0.0f, 1};

        for (int i = 0; i < count; ++i)
        {
            const void* vehicle = entities[i];
            if (!vehicle)
                continue;
            const Vector3 vehiclePosition = EntityPosition(vehicle);
            const Vector3 vehicleSpeed = EntityMoveSpeed(vehicle);
            cjai::VehicleThreatInput input{
                {vehiclePosition.x - pedPosition.x, vehiclePosition.y - pedPosition.y},
                {(vehicleSpeed.x - pedSpeed.x) * 50.0f,
                 (vehicleSpeed.y - pedSpeed.y) * 50.0f},
                kPredictionHorizonSeconds,
                kVehicleSafetyRadius
            };
            const cjai::VehicleThreat threat = cjai::EvaluateVehicleThreat(input);
            if (threat.imminent && threat.closestDistance <= bestDistance)
            {
                foundThreat = true;
                bestDistance = threat.closestDistance;
                bestInput = input;
                bestThreat = threat;
            }
        }

        if (!foundThreat)
            return;

        const uint64_t now = MonotonicMilliseconds();
        gDodgeStick.store(LocalDodgeDirection(ped, bestInput, bestThreat.dodgeSide),
                          std::memory_order_release);
        gDodgeUntilMs.store(now + kDodgeInputDurationMs, std::memory_order_release);
        TryIssueJumpTask(const_cast<void*>(ped), now);
    }

    void InstallVehicleAvoidanceHook(uintptr_t gameLibrary)
    {
        const uintptr_t scannerAddress = aml->GetSym(
            gameLibrary,
            "_ZN33CVehiclePotentialCollisionScanner38ScanForVehiclePotentialCollisionEventsERK4CPedPP7CEntityi");
        void* scanner = reinterpret_cast<void*>(scannerAddress);
        if (!scanner)
        {
            logger->Print(LogP_Warn, "Vehicle collision scanner is not exported. Pedestrian path navigation remains active without vehicle evasion.");
            return;
        }

        gTaskNew = reinterpret_cast<TaskNewFn>(aml->GetSym(gameLibrary, "_ZN5CTasknwEm"));
        gJumpConstructor = reinterpret_cast<JumpConstructorFn>(
            aml->GetSym(gameLibrary, "_ZN16CTaskComplexJumpC2Ei"));
        gFindActiveTask = reinterpret_cast<FindActiveTaskFn>(
            aml->GetSym(gameLibrary, "_ZNK12CTaskManager20FindActiveTaskByTypeEi"));
        gSetTask = reinterpret_cast<SetTaskFn>(
            aml->GetSym(gameLibrary, "_ZN12CTaskManager7SetTaskEP5CTaskib"));

        if (!aml->Hook(scanner, reinterpret_cast<void*>(&OnVehicleCollisionScan),
                       reinterpret_cast<void**>(&gOriginalVehicleCollisionScan))
            || !gOriginalVehicleCollisionScan)
        {
            logger->Print(LogP_Warn, "Could not hook the 2.11.311 vehicle collision scanner. CJ AI will keep basic wandering only.");
            return;
        }

        gVehicleAvoidanceReady.store(true, std::memory_order_release);
        if (gTaskNew && gJumpConstructor && gFindActiveTask && gSetTask)
            logger->Info("2.11.311 vehicle prediction and evasive jump tasks are available.");
        else
            logger->Print(LogP_Warn, "Vehicle prediction is active, but jump-task symbols are incomplete. Lateral evasion only.");
    }
#endif

    bool ResolveGameFunctions(uintptr_t gameLibrary)
    {
        if (!aml || !gameLibrary)
            return false;

        gFindPlayerPed = reinterpret_cast<FindPlayerPedFn>(
            aml->GetSym(gameLibrary, "_Z13FindPlayerPedi"));
        gCutsceneRunning = reinterpret_cast<const uint8_t*>(
            aml->GetSym(gameLibrary, "_ZN12CCutsceneMgr10ms_runningE"));
        gGetPad = reinterpret_cast<GetPadFn>(
            aml->GetSym(gameLibrary, "_ZN4CPad6GetPadEi"));
        void* walkLeftRight = reinterpret_cast<void*>(
            aml->GetSym(gameLibrary, "_ZN4CPad19GetPedWalkLeftRightEv"));
        void* walkUpDown = reinterpret_cast<void*>(
            aml->GetSym(gameLibrary, "_ZN4CPad16GetPedWalkUpDownEv"));
        void* getSprint = reinterpret_cast<void*>(
            aml->GetSym(gameLibrary, "_ZN4CPad9GetSprintEi"));
#if defined(__aarch64__)
        gPathFind = reinterpret_cast<uint8_t*>(aml->GetSym(gameLibrary, "ThePaths"));
        gCamera = reinterpret_cast<uint8_t*>(aml->GetSym(gameLibrary, "TheCamera"));
        gFindClosestPedNode = reinterpret_cast<FindClosestPedNodeFn>(
            aml->GetSym(gameLibrary, "_ZN9CPathFind22FindNodeClosestToCoorsE7CVectorhfbbbbb"));
        gPedPathSearch = reinterpret_cast<PedPathSearchFn>(
            aml->GetSym(gameLibrary, "_ZN9CPathFind12DoPathSearchEh7CVector12CNodeAddressS0_PS1_PsiPffS2_fbS1_bb"));
#endif

#if defined(__aarch64__)
        if (!gPathFind || !gCamera || !gCutsceneRunning || !gFindClosestPedNode || !gPedPathSearch)
        {
            logger->Error("2.11.311 pedestrian pathfinding symbols are incomplete. CJ AI will remain disabled.");
            return false;
        }
#endif
        if (!gFindPlayerPed || !gGetPad || !walkLeftRight || !walkUpDown || !getSprint)
        {
            logger->Error("2.11.311 gameplay symbols are incomplete. Required player, pad, or sprint accessors were not exported.");
            return false;
        }

        if (!aml->Hook(walkLeftRight, reinterpret_cast<void*>(&OnGetPedWalkLeftRight),
                       reinterpret_cast<void**>(&gOriginalWalkLeftRight)))
        {
            logger->Error("Could not hook the 2.11.311 left-right pad accessor.");
            return false;
        }
        if (!aml->Hook(walkUpDown, reinterpret_cast<void*>(&OnGetPedWalkUpDown),
                       reinterpret_cast<void**>(&gOriginalWalkUpDown)))
        {
            logger->Error("Could not hook the 2.11.311 up-down pad accessor.");
            return false;
        }
        if (!gOriginalWalkLeftRight || !gOriginalWalkUpDown)
        {
            logger->Error("A movement pad accessor hook is missing its original function. Controller disabled.");
            return false;
        }

        if (!aml->Hook(getSprint, reinterpret_cast<void*>(&OnGetSprint),
                       reinterpret_cast<void**>(&gOriginalGetSprint))
            || !gOriginalGetSprint)
        {
            logger->Error("Could not hook the 2.11.311 sprint accessor. Natural walk, jog, and run control is unavailable.");
            return false;
        }

#if defined(__aarch64__)
        // Keep the experimental collision-scanner hook disabled until its runtime ABI and
        // entity/task access are verified in a live 2.11.311 session. Navigation remains active.
        logger->Print(LogP_Warn, "Vehicle evasion is temporarily disabled for crash isolation. Pedestrian navigation remains active.");
#endif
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
#if defined(__aarch64__)
        logger->Info("GTA SA 2.11.311 pedestrian pathfinding initialized from loaded pedestrian nodes.");
#endif
        logger->Info("GTA SA 2.11.311 gameplay input hooks initialized.");
        return true;
    }

    void ShutdownGameBackend()
    {
        gReady.store(false, std::memory_order_release);
        gVehicleAvoidanceReady.store(false, std::memory_order_release);
        cjai::RequestStop();
    }
}
