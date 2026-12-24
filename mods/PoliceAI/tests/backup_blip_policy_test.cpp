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
    return 0;
}
