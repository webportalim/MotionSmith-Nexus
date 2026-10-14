# Changelog — MotionSmith Nexus

## 0.2.0 — (unreleased)

### Added
- **Editor tools over MCP** (Codex, Claude Code, Gemini CLI): 35+ tools — scene/actor (spawn, transform, rename, property, attach), assets (search, references, duplicate, rename, save, dirty packages), Sequencer (create sequence, bind actor, keyframes, camera, camera cuts, playback range, key/summary readback), Blueprint (create, variable, function-call node, compile, summary), Material/Niagara summaries, Output Log errors, PIE start/stop.
- **Approval flow:** every write tool waits for **Approve / Reject** in the panel, with a before → after preview. Each approved change is one Undo step; a failed write never alters the user's previous undo history.
- **Automatic bridge:** starts with the Editor using Unreal's bundled Python; no separate Python install or PowerShell step.
- **Project Settings › Plugins › MotionSmith Nexus:** allowed content paths, bridge auto-start, Python path.
- **Gemini CLI** provider (account login only).
- **Prompt presets** (Code Review, Fix Compile Errors, Animate Selection, Set Up Camera Shot, …), editable via `Config/presets.json`.
- **Drag & drop context:** drop Content Browser assets or Outliner actors onto the panel; context is capped at 32 KB and trimmed safely.
- Conversation history (list, resume, rename, delete), provider status with login hints, model/effort selection, bridge log view, Output Log errors as context, context preview.

### Security
- Separate Editor and client credentials so agents cannot approve their own changes *(T21a — verify before release)*.
- Gemini runs without permission bypass; file writes limited to sandboxed providers *(T21a — verify before release)*.

### Changed
- Repository layout: the plugin lives in `Plugins/MotionSmithNexus/` inside a test host project.

## 0.1.0
- Foundation: Slate panel, loopback bridge, Codex/Claude CLI adapters, browser relay extension, external connector protocol.
