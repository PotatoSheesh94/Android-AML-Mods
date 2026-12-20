# CJ AI

CJ AI is a separate GTA San Andreas mod inside the general-purpose Android AML Mods repository.

## Target

- Game: Grand Theft Auto: San Andreas Classic for Android
- Package: `com.rockstargames.gtasa`
- Requested game version: `2.11.311`
- AML API headers: pinned repository snapshot with `IAML_VER 01050000`
- Build ABIs: `armeabi-v7a` and `arm64-v8a`

## User interface

The mod adds two in-game Android UI buttons:

- **CJ AI** sends an enable request to the native controller.
- **STOP AI** cancels the request and returns control to the player.

Touchscreen input outside these two buttons is detected on touch-down and sends an immediate stop request. The touch listener returns `false` so the touch is passed through to the game. Physical controller and keyboard input detection is not implemented yet.

The buttons are attached to the current game Activity. They are not AML text overlays because AML documents that overlay text allows touches to pass through it.

## Current implementation status

This is the first UI and native integration milestone. It validates the game package and version, injects the button UI through AML's documented DEX injection API, and receives button and touchscreen-override callbacks in native code.

**Autonomous gameplay is not implemented yet.** The current game-version SDK does not provide verified CJ task, movement, combat, vehicle, or mission-state function addresses for 2.11.311. The enable button therefore reports that the gameplay controller is not ready instead of writing to guessed addresses or pretending CJ is being controlled.

The touchscreen override is implemented in the UI layer, but it still needs testing inside the actual game. It is not yet a substitute for verified game-input hooks.

## Planned controller behavior

1. Free-roam wandering and idle behavior
2. Obstacle-aware movement
3. Threat detection and autonomous combat
4. Defensive blocking and dodging
5. Vehicle entry and autonomous driving
6. Physical controller and keyboard manual-input override
7. Mission-state safety gate that disables autonomous control during missions

Mission automation is explicitly out of scope.

## Safety and compatibility

- Reject unsupported package names and game versions.
- Do not reuse GTA SA 2.10 offsets for 2.11.311.
- Do not install unverified hooks.
- Stop autonomous control immediately when the player requests manual control.
- Keep mission automation disabled.
- Native CI compilation does not prove that the UI or gameplay works on the user's device.

## Build output

GitHub Actions builds the native library and generates the embedded DEX UI. The resulting artifact is named `cjai-<abi>`.
