# Compatibility policy

## FightBlock
- Game: GTA San Andreas Classic Android 2.11.311
- Package: \`com.rockstargames.gtasa\`
- Native library: \`libGame.so\`
- AML runtime minimum: 1.4.0 for DEX injection and UI-thread attachment
- Development headers: \`IAML_VER 01050000\`
- CI ABIs: \`armeabi-v7a\` and \`arm64-v8a\`
- Game input hook: exported \`CPad::GetBlock()\` symbol, resolved at runtime

## CJ AI
- Game: GTA San Andreas Classic Android 2.11.311
- Package: \`com.rockstargames.gtasa\`
- AML runtime minimum: 1.5.0
- Development headers: \`IAML_VER 01050000\`
- CI ABIs: \`armeabi-v7a\` and \`arm64-v8a\`
- Autonomous gameplay remains a prototype. Mission automation is not implemented.

## Compatibility notes
The version string does not identify the APK's ABI or native-library hash. Modified APKs may package different libraries even when they report 2.11.311. FightBlock resolves a named function at runtime and fails safely if the export is missing. It does not fall back to unverified offsets.

CI verifies source structure, Java-to-DEX generation, and native compilation. Actual symbol availability, AML loading, overlay behavior, and in-game blocking require device testing.
