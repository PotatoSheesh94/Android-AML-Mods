# Shared code

This area is reserved for utilities that are genuinely reusable across multiple AML mods.

Keep mod-specific behavior inside each directory under `mods/`. Shared code must not introduce a hard dependency between otherwise independent mods.

The `include/` and `src/` directories will be populated when the first reusable utility is added.
