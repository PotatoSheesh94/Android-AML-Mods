#pragma once

namespace policeai
{
    // Keep collision damage attribution checks live, but only clear an officer's
    // queued on-foot reaction once while the same attribution remains active.
    constexpr bool ShouldClearCollisionRetaliationTasks(bool damageDetected, bool alreadyCleared)
    {
        return damageDetected && !alreadyCleared;
    }
}
