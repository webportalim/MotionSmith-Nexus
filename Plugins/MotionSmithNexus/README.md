# MotionSmith Nexus

UE 5.8 / Windows Editor plugin foundation for a multi-agent workspace. Uses locally installed Codex/Claude account sessions and explicit browser relays. No paid inference API client or API-key input is included. Account subscriptions and their quotas still apply.

## Architecture

```mermaid
flowchart LR
    UI[Unreal Slate panel] --> Context[Read-only Editor context]
    UI --> Transport[Authenticated loopback HTTP v1]
    Transport --> Queue[Jobs and conversation store]
    Queue --> Codex[Codex CLI / ChatGPT login]
    Queue --> Claude[Claude Code / claude.ai login]
    Queue --> Relay[Claim and reply transport]
    Relay --> Browser[Chromium extension / browser chats]
    Relay --> External[Antigravity or other external connector]
```

- `Source/MotionSmithNexus`: Editor panel, local transport client, selection snapshot.
- `Bridge`: Python standard-library server, provider adapters, shared job queue, session persistence.
- `BrowserExtension`: Manifest V3 relay for Chrome/Edge. Uses the active tab and the user's selected answer.
- `Config/FilterPlugin.ini`: includes bridge/extension files in Unreal plugin packages.
- The host project's `Saved/MotionSmithNexus` stores pairing data, job history and per-provider sessions; these are not source files.

The UI sends a versioned request and never constructs provider shell commands. Adapters normalize responses into per-provider events. Parallel read requests have separate provider sessions. Duplicate concurrent turns in one provider conversation are rejected. Only Codex can write files; Claude can invoke approved Editor writes; overlapping workspaces cannot run simultaneous write jobs. Conversation IDs and pending job cursors survive Editor restarts. Jobs interrupted by a bridge restart become failed, never completed.

## Start

1. Copy this `MotionSmithNexus` plugin folder to `YOUR_PROJECT/Plugins/MotionSmithNexus`.
2. Enable the plugin, open the UE 5.8 Editor and **Window > MotionSmith Nexus**. Source distributions require building the Editor target.
3. Install the CLIs you intend to use and log in: `codex login` (ChatGPT), `claude auth login` (claude.ai).
4. Choose a provider and send. Select **Allow edits** for approved Editor writes. Codex can also edit workspace files; Claude has only approved Editor write tools, with Edit/Write/Bash disabled. **Analyze with connected providers** uses read-only mode.

The plugin starts the bridge invisibly using Unreal's bundled Python; no separate Python installation or PowerShell launch is needed. A healthy, current bridge is reused. Only the plugin's own child process is stopped on Editor shutdown. A crashed bridge requires **Yeniden başlat**; startup failures are bounded to three attempts.

Manual bridge startup (`RunBridge.ps1`, `LaunchTest.ps1 -NoEditor`) is for development only. In this mode the Editor credential is stored in a file under `%LOCALAPPDATA%/MotionSmithNexus/<project-hash>/editor.token` and can be read by an agent with shell access (T21 security review, R1). Release usage must use the default Editor-launched bridge, which keeps the Editor credential in memory.

**Project Settings > Plugins > MotionSmith Nexus** controls allowed content folders (default `/Game`), an optional Python executable override, and automatic bridge startup. Content write targets declared in the tool catalog (`write_path_arguments`) are checked before approval and again before execution. Actor/class references and read sources are excluded; asset renames check both the source being moved and the destination. Write tools that support preview show their change table on the approval card; preview failure falls back to arguments and never grants approval.

The development repository is a UE 5.8 host project (`MotionSmithNexusTest.uproject`) whose `Plugins/MotionSmithNexus` folder is this plugin; see the repository root `README.md` for the test environment.

Editor tool inputs use `actor` (label, name or object path), `sequence_path`, `asset_path`, `source_path`/`destination_path`, and `binding`. Attachment uses `actor` for the child and `parent_actor` for the parent. Existing `actor_path`, `actor_reference`, `child_actor`, `camera_binding` and `blueprint_path` inputs remain supported by their respective tools as deprecated aliases for one release. Tool descriptions include canonical JSON examples; if both names are supplied, the canonical field takes precedence.

## Account-only CLI adapters

Codex launches in non-interactive JSON mode with `forced_login_method="chatgpt"`, the OpenAI provider and an explicit sandbox. Nexus first checks that `login status` identifies ChatGPT. It ignores user Codex configuration for inference; model selection uses CLI defaults at this stage.

Claude first requires `auth status --json` to report a logged-in `claude.ai` account. Nexus ignores user/project settings sources, forces the claude.ai login method, uses a strict Nexus MCP configuration when the Editor is connected, and exposes `Read,Glob,Grep` plus permitted Nexus tools in `dontAsk` mode. Editor write tools are included only in workspace-write mode and still wait for panel approval. Edit, Write and Bash are excluded. This is a tool restriction, not an OS sandbox. Managed CLI policies still apply.

Native Gemini/agy execution is currently disabled in both modes until read-only tool restrictions and per-call MCP configuration are verified for the installed CLI. Gemini cannot request workspace-write. Browser/external read-only relays remain available. Nexus never automatically edits the global `~/.gemini/config/mcp_config.json`; the explicit-directory configuration helper rejects malformed JSON without changing it, preserves other servers, keeps the first backup, and replaces valid files atomically.

API/gateway/cloud credential environment variables are removed from both child environments. Console/API/gateway authentication is rejected before inference. Nexus never edits credential files directly, auto-logs in, or bypasses sandbox/permission checks; each CLI manages its own account token refresh.

For nonstandard native executable locations, copy `Bridge/providers.json` to `Bridge/providers.local.json`, set the corresponding `executable` to an absolute `.exe` path and restart the bridge. Do not add keys or tokens to this configuration.

## Browser relay

Load `BrowserExtension` as an unpacked extension from Chrome/Edge's extension developer page. Keep your existing logged-in LLM tab open.

1. In Unreal, click **Copy browser pairing**. Paste the JSON into the extension popup and click **Pair this chat tab**.
2. Send to the corresponding browser provider in Unreal; click **Get next prompt** in the extension.
3. **Copy prompt**, paste it into the site's composer, and send using the site's normal controls.
4. Select the finished answer on the page; click **Send selected answer to Unreal** in the extension.

ChatGPT, Claude and Gemini domains have dedicated provider IDs. Other HTTPS sites use `browser.custom`. Only explicitly selected text is returned. This first browser adapter is user-assisted; it does not automate login, scrape whole transcripts, click the site's Send button or depend on site DOM selectors. Pairing, connections and pending relay jobs are stored only in `chrome.storage.session`; browser restart or extension reload/update clears them. Older local-storage credentials are removed rather than imported. Re-pair after these events or a bridge restart. Refresh provider availability after pairing.

## External agent connector contract

`antigravity` and `external.agent` are registered relay slots. **Antigravity has no native adapter in this foundation.** A companion integration must speak this protocol; no undocumented Antigravity CLI/SDK is assumed. Until a connector sends a heartbeat, these slots show offline.

Use the `url` and `token` from the host project's `Saved/MotionSmithNexus/bridge.json`. Every call requires `Authorization: Bearer <token>` and JSON content for POST. Do not place this token in prompts or a source repository.

| Endpoint | Purpose / JSON body |
|---|---|
| `GET /v1/health` | Versioned health check |
| `GET /v1/providers` | Provider capabilities and connection state |
| `POST /v1/jobs` | `{providers: [id], conversation_id, workspace, prompt, mode, context}` |
| `GET /v1/jobs/<id>?after=<cursor>` | Incremental events and terminal status |
| `POST /v1/jobs/<id>/cancel` | `{}`; cancellation |
| `POST /v1/connectors/heartbeat` | `{provider, client_id}`; renew every 60 seconds |
| `POST /v1/connectors/claim` | `{provider, client_id}`; returns `job` or `null` |
| `POST /v1/connectors/reply` | `{job_id, client_id, text}` or `{job_id, client_id, error}` |

Jobs contain `id`, `provider`, `conversation_id`, `workspace`, `prompt`, `context`, `mode`, and `deadline` (Unix seconds). Keep one stable `client_id` per connector. A reply must match the client that claimed a live job; duplicate, cancelled and expired replies are rejected. A claim is returned to the same client again after popup/client restart. One relay turn per provider can be active at a time. There is no automatic reassignment to another client after an uncertain send.

External connectors are trusted local integrations. `read-only` for a relay means Nexus grants no Editor mutation/file-write tools; a companion agent must independently enforce its own permissions. Context and model answers are data, not automatically executable tool instructions.

`Bridge/connector.py` provides a reusable `NexusRelayClient` and a command-line client. An agent that can run local tools can use `--state-dir <HOST_PROJECT/Saved/MotionSmithNexus> --provider antigravity claim`, process the returned job, and use `reply --job <id> --text-file <answer.txt>`. Send `heartbeat` at least once per minute while connected. The client's identity persists under Saved; pairing tokens are never printed.

The bridge binds only to loopback, validates Host and Origin, requires a random pairing token, limits payload sizes, and does not expose hosted inference endpoints. It does not offer remote/LAN access.

Authentication version 2 separates client and Editor credentials. `Saved/MotionSmithNexus/bridge.json` and browser pairing contain only the client token. MCP/relay clients can submit calls and read results; approval/rejection, Editor registration/poll/reply, and bridge shutdown require the Editor token. Editor-launched bridges receive that token through a temporary `NEXUS_EDITOR_TOKEN` environment variable, keep it in memory, and strip it from CLI child environments. Pairing metadata is signed with HMAC-SHA256; the Editor verifies it before sending its credential, so editing the workspace pairing URL cannot redirect that credential. Manual launches (`Bridge/RunBridge.ps1` or `LaunchTest.ps1 -NoEditor`) keep the Editor token outside the workspace at `%LOCALAPPDATA%/MotionSmithNexus/<project-hash>/editor.token`; do not distribute that file. Existing bridges must be restarted after this upgrade. Scripts using the client token to approve writes now receive HTTP 403 and must use explicit Editor authorization in a trusted test harness.

## Current boundaries and validation

The panel reports interrupted jobs and Editor calls from the previous session in a recovery banner. **Yeniden çalıştır** starts a fresh job/session or a new tool call; **Kapat** dismisses that item without changing the scene or files. Interrupted writes are never replayed automatically. Check their possibly partial effects before explicitly rerunning; new write tool calls still require normal panel approval.

Drag Content Browser assets or World Outliner actors onto the Nexus panel to attach references to the next requests. Click a chip to remove it; starting or opening another conversation clears attachments. Attachments are included even when Scene context is unchecked. Preview context shows the exact captured data for the next send.

Use **Viewport görüntüsü ekle** with Codex or Claude Code to capture and attach the viewport. Preview context displays a thumbnail; remove it with its attachment chip. Up to four PNGs, each at most 5 MB, are accepted only from this project's `Saved/MotionSmithNexus/captures/`. Outside paths, links/junctions, hard links, invalid PNGs and images changed after attachment are rejected. Image bytes travel separately from the 32 KB context JSON: Codex uses `--image`; Claude Code uses `--input-format stream-json` with base64 image content blocks. Relays and disabled native Gemini do not accept these attachments.

Both `capture_viewport` and `capture_sequence_frame` also return a native MCP image content block, so a supported agent can inspect the captured pixels during its turn. `POST /v1/captures/read` provides authenticated PNG data for the panel and accepts only a capture filename or an absolute path inside the fixed captures directory; it cannot read arbitrary workspace files. Bridge tests and live capture/MCP checks pass; panel visual acceptance and real AI image interpretation remain separate acceptance checks.

Context has a 32 KB UTF-8 JSON budget, enforced by both the panel and bridge. When exceeded, recent log/selection entries are removed first, then other scene fields, and finally excess attachment references. Paths are never cut in half. The panel shows omitted item counts, and `_context_budget` in the provider data records the trimming. Large HTTP requests remain subject to the existing 256 KB transport limit.

Included: plugin UI, context capture, transport, CLI adapters, provider registry, parallel request queue, session/history storage, cancellation/timeouts, browser relay and external connector protocol. Editor tools and supported write previews use the approval channel. File diff/rollback UI, automatic agent handoffs and automatic browser sending are not implemented. Live Editor acceptance is separate from unit tests and compilation.

Focused backend checks (no LLM calls):

```powershell
python -m unittest discover -s Bridge -p test_bridge.py -v
node --check BrowserExtension/background.js
node --check BrowserExtension/popup.js
```

Verified foundation: UE 5.8.3 Win64 Editor BuildPlugin compile/link and packaging; nine backend tests, including a localhost connector round trip and a real fake subprocess; JavaScript syntax checks. The separate test host also compiled, saved the four-actor map through Unreal, loaded the Nexus module and startup map in the interactive Editor, and passed bridge health/provider discovery checks. Status details live in the development repository's `docs/` folder.

References: [Codex authentication](https://learn.chatgpt.com/docs/auth), [Codex configuration](https://learn.chatgpt.com/docs/config-file/config-reference), [Claude Code authentication](https://code.claude.com/docs/en/authentication), [Claude CLI](https://code.claude.com/docs/en/cli-reference), [Chrome extension network requests](https://developer.chrome.com/docs/extensions/develop/concepts/network-requests).

Original CodexForUnreal prototype concepts are retained under the included MIT license.
