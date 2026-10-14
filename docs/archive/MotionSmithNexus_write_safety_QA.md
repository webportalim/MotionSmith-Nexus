# MotionSmith Nexus — Write safety hardening / targeted QA

Source snapshot: user-uploaded `Source.zip` (2026-10-12); 3 modified files, no Bridge/Executor changes.

## Changes

- `save_assets`: `packages` is now required and must be a non-empty array of explicit asset/package paths. No blanket dirty-package enumeration. Every requested path is checked against `UNexusSettings::AllowedContentPaths` with exact path-segment boundaries, and against disallowed system roots. Invalid/disallowed/unloaded paths reject the **entire** call before saving. Preview is read-only. `only_if_dirty` is preserved (default true); on save failure `success=false` and no `saved_packages` success claim is made. On uncertain partial writes the response includes attempted and still-dirty paths.
- `set_actor_property`: actor must be in the active editor world, and instance property must be editable and not `EditConst`, `DisableEditOnInstance`, deprecated, transient, instanced-ref, or a static array. Both Preview and Execute parse value in isolated FProperty-owned storage and validate parser consumption; invalid input does not touch the object or transaction. Valid execution copies the prepared value, posts the edit notification, and reports readback.

## Behavior change

The old implicit `save_assets {}` or `save_assets {"packages":[]}` *save all dirty* shortcut is deliberately removed. Agent flow: call `get_dirty_packages` first, select explicit paths within AllowedContentPaths, submit `save_assets` with those package paths and obtain approval. Tests expecting implicit bulk save must change; do not relax this invariant.

## Required Windows + UE 5.8 acceptance (not executed in this environment)

1. Close Unreal Editor. Apply patch or replace the 3 files and run `Build.bat UnrealEditor Win64 Development -Project=... -WaitMutex`. Build must be warning-free.
2. Run bridge tests (`python -m unittest discover -s Plugins/MotionSmithNexus/Bridge -p test_bridge.py`) and the existing `Scripts/e2e_scenario.py`, `Scripts/live_tool_tests.py` with the Editor open. If scripts use bulk save, update fixtures to pass a package list, not code.
3. Set AllowedContentPaths to `/Game/NexusTests`. `save_assets` without `packages` and with `packages:[]` must fail. An attempt to save `/Game/NexusTestsOther/X` or `/Game/Elsewhere/X` must fail; no write or approval should succeed. Mixed valid + invalid packages must fail **without saving valid** package. Check both preview and execution.
4. With a loaded dirty `/Game/NexusTests/...` package, preview must list **only it** and be read-only; approved save succeeds, `saved_packages` contains the target, and `get_dirty_packages` no longer lists it. Repeating with default `only_if_dirty=true` returns 0 saved. Simulate a SavePackages failure (e.g. unwritable test target or denied source-control checkout): expect `success=false`, `save_successful=false`, and no claimed saved_packages; partial failures explicitly flagged.
5. Pick a disposable placed Actor and an actual EditAnywhere instance property visible in Details. `set_actor_property` Preview shows a canonical proposed value and does not mutate it. Approved change succeeds and readback matches; one Ctrl+Z reverts. Test nonexistent Actor; CDO/different-world target; read-only property; malformed numeric/struct value; trailing junk; `null` and `[]`. These must fail without modifying Actor or changing existing Undo history.
6. Re-run T05 panel visual checks after hardening, then T06 real provider integration test when approved.

## Acceptance state

- Offline checks: ZIP integrity and original file manifest; patch applies to the supplied original snapshot; static source invariants.
- UE 5.8 UBT compile, live Editor calls, bridge test suite, and runtime save-failure injection: **NOT RUN** (Windows + project + running Editor unavailable here).
- Do not mark this as live-accepted in QUEUE.md until Codex completes those tests and documentation sync.
