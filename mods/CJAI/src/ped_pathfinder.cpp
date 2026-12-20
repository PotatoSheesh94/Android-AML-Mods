#include "ped_pathfinder.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>

#if defined(__aarch64__)
#include <mod/amlmod.h>
#endif

namespace cjai
{
#if defined(__aarch64__)
    namespace
    {
        struct GameVector
        {
            float x;
            float y;
            float z;
        };

        struct NodeAddress
        {
            uint16_t area;
            uint16_t node;
        };

        using FindClosestNodeFn = NodeAddress (*)(
            void*, GameVector, uint8_t, float, bool, bool, bool, bool, bool);
        using DoPathSearchFn = void (*)(
            void*, uint8_t, GameVector, NodeAddress, GameVector,
            NodeAddress*, int16_t*, int, float*, float,
            NodeAddress*, float, bool, NodeAddress, bool, bool);

        constexpr uint8_t kPedestrianPathType = 1;
        constexpr size_t kAreaNodePointersOffset = 0x1008;
        constexpr size_t kAreaNodeCountsOffset = 0x1FC8;
        constexpr size_t kAreaCount = 72;
        constexpr size_t kNodeSize = 0x28;
        constexpr size_t kNodePositionOffset = 0x10;
        constexpr size_t kMaxRouteNodes = 128;
        constexpr float kCoordinateScale = 8.0f;
        constexpr NodeAddress kNoNode{0xFFFF, 0xFFFF};

        template <typename T>
        T ReadValue(const uint8_t* base, size_t offset)
        {
            T value{};
            if (base)
                std::memcpy(&value, base + offset, sizeof(T));
            return value;
        }

        const uint8_t* GetNode(const uint8_t* paths, NodeAddress address)
        {
            if (!paths || address.area >= kAreaCount)
                return nullptr;

            const uint8_t* areaNodes = ReadValue<const uint8_t*>(
                paths, kAreaNodePointersOffset + static_cast<size_t>(address.area) * sizeof(uintptr_t));
            const uint32_t count = ReadValue<uint32_t>(
                paths, kAreaNodeCountsOffset + static_cast<size_t>(address.area) * sizeof(uint32_t));
            if (!areaNodes || address.node >= count)
                return nullptr;

            return areaNodes + static_cast<size_t>(address.node) * kNodeSize;
        }

        bool DecodeNodePosition(const uint8_t* paths, NodeAddress address, NavPoint& out)
        {
            const uint8_t* node = GetNode(paths, address);
            if (!node)
                return false;

            const int16_t x = ReadValue<int16_t>(node, kNodePositionOffset);
            const int16_t y = ReadValue<int16_t>(node, kNodePositionOffset + sizeof(int16_t));
            out = {static_cast<float>(x) / kCoordinateScale,
                   static_cast<float>(y) / kCoordinateScale};
            return std::isfinite(out.x) && std::isfinite(out.y);
        }
    }
#endif

    bool PedPathfinder::Initialize(uintptr_t gameLibrary)
    {
        paths_ = 0;
        closestNode_ = 0;
        pathSearch_ = 0;
#if defined(__aarch64__)
        if (!aml || !gameLibrary)
            return false;

        paths_ = aml->GetSym(gameLibrary, "ThePaths");
        closestNode_ = aml->GetSym(
            gameLibrary, "_ZN9CPathFind22FindNodeClosestToCoorsE7CVectorhfbbbbb");
        pathSearch_ = aml->GetSym(
            gameLibrary, "_ZN9CPathFind12DoPathSearchEh7CVector12CNodeAddressS0_PS1_PsiPffS2_fbS1_bb");
        return IsAvailable();
#else
        (void)gameLibrary;
        return false;
#endif
    }

    bool PedPathfinder::IsAvailable() const
    {
#if defined(__aarch64__)
        return paths_ != 0 && closestNode_ != 0 && pathSearch_ != 0;
#else
        return false;
#endif
    }

    bool PedPathfinder::FindRoute(NavPoint origin,
                                  NavPoint destination,
                                  float maxDistance,
                                  std::vector<NavPoint>& route) const
    {
        route.clear();
#if defined(__aarch64__)
        if (!IsAvailable() || !std::isfinite(origin.x) || !std::isfinite(origin.y)
            || !std::isfinite(destination.x) || !std::isfinite(destination.y)
            || !std::isfinite(maxDistance) || maxDistance <= 0.0f)
            return false;

        static_assert(sizeof(NodeAddress) == 4, "Unexpected CNodeAddress layout");
        const GameVector from{origin.x, origin.y, 0.0f};
        const GameVector to{destination.x, destination.y, 0.0f};
        auto closestNode = reinterpret_cast<FindClosestNodeFn>(closestNode_);
        auto doPathSearch = reinterpret_cast<DoPathSearchFn>(pathSearch_);

        const NodeAddress start = closestNode(
            reinterpret_cast<void*>(paths_), from, kPedestrianPathType, maxDistance,
            false, false, false, false, false);
        if (!GetNode(reinterpret_cast<const uint8_t*>(paths_), start))
            return false;

        const NodeAddress end = closestNode(
            reinterpret_cast<void*>(paths_), to, kPedestrianPathType, maxDistance,
            false, false, false, false, false);
        if (!GetNode(reinterpret_cast<const uint8_t*>(paths_), end))
            return false;

        NodeAddress found[kMaxRouteNodes]{};
        int16_t count = 0;
        float distance = 0.0f;
        NodeAddress resolvedEnd = end;
        doPathSearch(
            reinterpret_cast<void*>(paths_), kPedestrianPathType, from, start, to,
            found, &count, static_cast<int>(kMaxRouteNodes), &distance, maxDistance,
            &resolvedEnd, maxDistance, false, kNoNode, false, false);

        if (count <= 0 || static_cast<size_t>(count) > kMaxRouteNodes
            || !std::isfinite(distance))
            return false;

        route.reserve(static_cast<size_t>(count));
        for (int16_t i = 0; i < count; ++i)
        {
            NavPoint point{};
            if (!DecodeNodePosition(reinterpret_cast<const uint8_t*>(paths_), found[i], point))
            {
                route.clear();
                return false;
            }
            route.push_back(point);
        }
        return route.size() >= 2;
#else
        (void)origin;
        (void)destination;
        (void)maxDistance;
        return false;
#endif
    }
}
