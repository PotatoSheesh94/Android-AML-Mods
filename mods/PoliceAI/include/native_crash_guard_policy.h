#pragma once

namespace policeai
{
    constexpr bool ShouldRenderObjectWithRwInstance(bool objectAvailable, bool rwObjectAvailable)
    {
        return objectAvailable && rwObjectAvailable;
    }

    constexpr bool ShouldCreateVehicleUpgradeAtomic(bool vehicleAvailable, bool modelInfoAvailable,
        bool sourceRwObjectAvailable)
    {
        return vehicleAvailable && modelInfoAvailable && sourceRwObjectAvailable;
    }
}
