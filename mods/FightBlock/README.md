# FightBlock

AndroidModLoader plugin for GTA San Andreas Classic Android 2.11.311.

## Controls
- A floating **HOLD TO BLOCK** button appears near the lower-right corner.
- Keep it pressed to request the game's native melee block input.
- Releasing the button restores the game's normal block input.
- Touch cancellation also releases the block state.

## Technical implementation
FightBlock resolves the exported \`CPad::GetBlock()\` symbol from \`libGame.so\` and hooks it through AML. While the button is held, the hook returns the pressed state. Otherwise it calls the original function.

The touchscreen control is an injected Java view. Its ACTION_DOWN event enables blocking, while ACTION_UP, ACTION_CANCEL, and ACTION_OUTSIDE release it.

The public GTA SA 2.11.311 Android source tree contains a CPad::GetBlock hook wrapper and melee data with BLOCK and ABLOCK entries. This supports the input route used here. It does not replace live testing on the target device.

## Compatibility
- Package: \`com.rockstargames.gtasa\`
- Version name: \`2.11.311\`
- Game library: \`libGame.so\`
- AML runtime minimum: 1.4.0
- Pinned development headers: IAML 1.5.0
- ABIs: armeabi-v7a and arm64-v8a

The mod stays inactive if the required library, exported symbol, or hook is unavailable. It does not use guessed offsets or GTA SA 2.10 addresses. Modified APKs may strip or rename symbols. CI compilation alone cannot prove live gameplay behavior.

## Research references

- [2.11.311 Android CPad input wrapper](https://github.com/byDozor/GTA_2.11.311/blob/XS/app/src/main/cpp/samp/game/pad.cpp) includes a \`CPad::GetBlock\` hook wrapper and demonstrates returning a held block state.
- [2.11.311 melee data](https://github.com/byDozor/GTA_2.11.311/blob/XS/app/src/main/assets/data/melee.dat) documents the \`BLOCK\` flag and \`ABLOCK\` block timing data.
- [2.11.311 ped definitions](https://github.com/byDozor/GTA_2.11.311/blob/XS/app/src/main/cpp/samp/game/Entity/CPedGTA.h) contains the fighting-style definitions.

These source references support the chosen input route and defensive animation data. They do not prove that every modified APK retains the expected exported symbol.
