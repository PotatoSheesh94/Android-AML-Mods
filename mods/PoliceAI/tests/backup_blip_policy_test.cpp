#include <cassert>
#include "backup_blip_policy.h"

int main()
{
    // All managed police and backup officer models must be visible on radar.
    for (int model = 280; model <= 287; ++model)
        assert(policeai::IsBackupOfficerBlipModel(model));

    assert(!policeai::IsBackupOfficerBlipModel(279));
    assert(!policeai::IsBackupOfficerBlipModel(288));
    assert(!policeai::IsBackupOfficerBlipModel(599));

    // Sheriff officers and Motor Division officers must both be tracked.
    assert(policeai::IsBackupOfficerBlipModel(283));
    assert(policeai::IsBackupOfficerBlipModel(284));

    // The Predator is a managed response vehicle and needs its own radar blip.
    assert(policeai::IsBackupVehicleBlipModel(430));
    assert(!policeai::IsBackupVehicleBlipModel(596));
    assert(!policeai::IsBackupVehicleBlipModel(599));
    return 0;
}
