# Vendored DSP headers

Copied from `apps/physical-drummer/firmware/physical-drummer/` in the
FM Vibe Apps tree (the VIBE FM firmware app), Apache-2.0 — see the
repo-root `LICENSE`.

Headers copied **verbatim**: `envelope.h`, `karplus.h`, `modal.h`,
`body_models.h`, `cymbal_bank.h`, `reverb.h`, `pd_geometry.h`,
`presets.h`.

Headers with deliberate, minimal modifications for plugin use:

- `physical_drummer.h` — every engine entry point gained a
  `PDEngine *` first parameter (forward-declared). The firmware API
  (no instance argument) is otherwise unchanged.
- `physical_drummer_impl.h` — the firmware keeps engine state in
  file-scope globals (`g_sr`, `g_voices`, …) because the device runs
  exactly one instance. The plugin moves all mutable globals into a
  `PDEngine` struct and threads it through the static helpers, so a
  DAW can run several plugin instances per process. No DSP math was
  changed; a golden-render comparison against the original header
  (same note sequence, all programs/kinds/designers) produced an
  identical hash. One local variable in `voice_sample` was renamed
  `e` → `envv` to avoid colliding with the new parameter name.
- `pd_math.h` — the two `pd_zero*` helpers use `__declspec(noinline)`
  under MSVC (which has no `__attribute__`); behaviour unchanged.

`patch_manager.h` / `patch_manager.c` / `patch_migration.*` from the
firmware are **not** vendored: they depend on the VIBE store
(`vibe.h`). The parts this plugin needs (struct layout, checksum,
range cleaning, migration steps) are reimplemented in
`src/pd_patch.c` in lockstep with the firmware definitions; the file
offsets are pinned by compile-time assertions in `pd_patch.h`.
