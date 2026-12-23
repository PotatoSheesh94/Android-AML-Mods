#pragma once

#include <cstddef>

// The current stage and SCM opcode are recorded if a native signal interrupts
// Police AI. Values are intentionally small so they fit in sig_atomic_t.
enum PoliceCrashStage : int
{
    POLICE_CRASH_STAGE_IDLE = 0,
    POLICE_CRASH_STAGE_SCRIPT_OPCODE = 1,
    POLICE_CRASH_STAGE_NATIVE_DECISION_MAKER = 2,
    POLICE_CRASH_STAGE_PLAYER_ENUMERATION = 3,
    POLICE_CRASH_STAGE_SHARED_SQUADS = 4,
    POLICE_CRASH_STAGE_COLLISION_SUPPRESSION = 5,
    POLICE_CRASH_STAGE_OBJECT_RENDER = 6,
    POLICE_CRASH_STAGE_VEHICLE_UPGRADE = 7,
    POLICE_CRASH_STAGE_TASK_RECORD_SCAN = 8
};

int SetPoliceCrashContext(int stage, unsigned int opcode = 0);
void RestorePoliceCrashContext(int previous);
void InitializePoliceCrashLogger();
size_t RefreshPoliceCrashLoggerModuleRanges();
void ShutdownPoliceCrashLogger();
