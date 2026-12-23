# Police AI native crash investigation

Target: GTA San Andreas Android 2.11.311 ARM64  
Reference binary: `sampzone/GTA_2.11.311`, branch `XS`, `app/src/main/jniLibs/arm64-v8a/libGame.so`  
ELF Build ID: `84a3af6e60203efe45dc9f06b77ce5ca9e9dacc9`

The reference binary Build ID matches the 2.11.311 ARM64 Build ID expected by Police AI. Crash addresses below were mapped against this binary, not against PC GTA SA offsets.

## Crash A: vehicle upgrade atomic creation

- Reported PC: `libGame.so+0x6e55b0`
- Native function: `CVehicle::CreateUpgradeAtomic`
- Function-relative offset: `+0x64`
- Fault address: `0x8`
- Faulting instruction: `ldr x25, [x0, #0x8]`
- Immediately before the fault, the function calls the model-info virtual `CreateInstance()` method. The return value in `x0` is null, and the next instruction dereferences it.

The ARM64 `CAtomicModelInfo::CreateInstance()` implementation returns null when its source RenderWare instance at model-info offset `0x40` is absent. `CDamageAtomicModelInfo::CreateInstance()` selects offset `0x40` or `0x48` depending on `m_bCreateDamagedVersion`. The native vehicle upgrade function does not check the returned pointer before dereferencing it.

The AML guard checks the exact virtual method in the model-info vtable and the corresponding source RenderWare pointer. It skips the upgrade atomic when the source instance is not loaded. This can omit a missing vehicle-upgrade visual instead of crashing. Unknown model-info implementations are passed through unchanged.

## Crash B: object rendering

- Reported PC: `libGame.so+0x53b838`
- Native function: `CObject::Render`
- Function-relative offset: `+0x80`
- Fault address: `0x0`
- Faulting instruction: `ldrb w9, [x8]`
- The function loaded `x8` from the object at offset `0x20`, then dereferenced it without a null check.

The AML guard checks that pointer before calling the original renderer. If it is null, it skips rendering that invalid/uninitialized object for the frame. The guard is installed only on the verified ARM64 target because the field offset is not assumed to match ARMv7.

## Other source-level safety fixes

- Ped handles are re-resolved and generation-checked immediately before calling `CPed::SetPedDefaultDecisionMaker`. No ped pointer is retained across SCM interpreter calls for these call sites.
- Collision attribution remains checked every game-thread update, but on-foot retaliation task cleanup is edge-triggered. Repeated `0687` task clearing and decision-maker resets are avoided while the same attribution remains active.
- The native crash logger records ARM64 `x0-x8`, frame pointer, PC, LR, and SP. ARM32 records `r0-r3`, frame pointer, PC, LR, and SP. Previous SA_SIGINFO handlers receive the original signal context.

## Attribution limits

The repeated collision-suppression messages immediately before Crash B are preceding activity, not evidence that collision handling caused the crash. The PC maps to `CObject::Render`, and the failing dereference is the object's RenderWare pointer at `+0x20`. The collision path's default-decision-maker call is kept edge-triggered and handle-validated, but it is not the mapped faulting function.

These two crashes are confirmed to be null dereferences in the listed native functions. The logs do not prove that Police AI created the invalid game objects or vehicle-upgrade model. SA:COOP, streaming timing, another mod, or normal game-world content may be involved. The AML guards are defensive mitigations, not proof of the original source of the invalid state.

The crash logger now records the active Police AI stage and SCM opcode, and the render/vehicle-upgrade hooks mark their own execution stages. It also appends fatal reports to a separate `Download/policeai_crash.log` file so a later Police AI session cannot truncate the previous crash report.

The guards use offsets and symbols verified from the exact ARM64 Build ID above. They are not installed on ARMv7.
