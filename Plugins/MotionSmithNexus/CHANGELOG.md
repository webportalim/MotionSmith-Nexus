# Changelog — MotionSmith Nexus

## 0.2.0 — (unreleased)

### Added
- **Editor tools over MCP** (Codex, Claude Code, Gemini CLI): 35+ tools — scene/actor (spawn, transform, rename, property, attach), assets (search, references, duplicate, rename, save, dirty packages), Sequencer (create sequence, bind actor, keyframes, camera, camera cuts, playback range, key/summary readback), Blueprint (create, variable, function-call node, compile, summary), Material/Niagara summaries, Output Log errors, PIE start/stop.
- **Approval flow:** every write tool waits for **Approve / Reject** in the panel, with a before → after preview. Each approved change is one Undo step; a failed write never alters the user's previous undo history.
- **Automatic bridge:** starts with the Editor using Unreal's bundled Python; no separate Python install or PowerShell step.
- **Project Settings › Plugins › MotionSmith Nexus:** allowed content paths, bridge auto-start, Python path.
- **Gemini/Antigravity CLI** uses the isolated `agy` custom-agent adapter after explicit project MCP permission setup.
- **Prompt presets** (Code Review, Fix Compile Errors, Animate Selection, Set Up Camera Shot, …), editable via `Config/presets.json`.
- **Drag & drop context:** drop Content Browser assets or Outliner actors onto the panel; context is capped at 32 KB and trimmed safely.
- Conversation history (list, resume, rename, delete), provider status with login hints, model/effort selection, bridge log view, Output Log errors as context, context preview.
- **Task undo (T16):** task-scoped Editor transactions and saved-package backups, workspace file snapshots, and a per-task undo button with confirmation. Later Editor edits block undo; files changed after the task are skipped and reported. Undo requires Editor credentials.
- **PIE and automation (T17):** start/stop PIE and run automation tests asynchronously with a run ID and result polling. Test execution requires approval; interrupted or timed-out runs are reported as aborted.
- **Visual context (T18):** viewport and Sequencer frame PNG captures, MCP image results, and a viewport attachment button with thumbnails. Codex uses `--image`; Claude Code receives image content blocks. Only validated PNGs in `Saved/MotionSmithNexus/captures/` can be read.
- **Temporary chat lifecycle:** Editor shutdown and bridge restart clear conversation/job contents, provider conversation IDs, captures and recovery journals while preserving account login and preferences. Writes are never replayed automatically.

### Security
- Separate Editor and client credentials prevent agents from approving their own changes or invoking task undo (T21a S1).
- Gemini/Antigravity exposes only `view_file` and project Nexus MCP tools; file/shell mutation tools and inherited customizations are excluded. Permission bypass and implicit global configuration writes are disabled.

### Changed
- Repository layout: the plugin lives in `Plugins/MotionSmithNexus/` inside a test host project.

## 0.1.0
- Foundation: Slate panel, loopback bridge, Codex/Claude CLI adapters, browser relay extension, external connector protocol.
