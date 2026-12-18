<div align="center">

<img src="Plugins/MotionSmithNexus/Resources/Icon128.png" width="128" height="128" alt="MotionSmith Nexus Logo" />

# MotionSmith Nexus
### AI Pair Programming & Multi-Agent MCP Workflow for Unreal Engine 5.8 & 5.9

[![Unreal Engine](https://img.shields.io/badge/Unreal%20Engine-5.8%20%7C%205.9-313131?logo=unrealengine&logoColor=white)](https://www.unrealengine.com/)
[![Platform](https://img.shields.io/badge/Platform-Windows%20x64-blue.svg)](https://microsoft.com/windows)
[![Release](https://img.shields.io/badge/Free%20Plugin-v0.2.0-success.svg)](Plugin/)
[![License](https://img.shields.io/badge/License-MIT-orange.svg)](LICENSE)
[![Website](https://img.shields.io/badge/Website-MotionSmith%20Nexus-purple.svg)](https://www.motionsmithai.com/p/motionsmith-nexus.html)

**MotionSmith Nexus** is a **free, open-source** Unreal Engine 5.8 & 5.9 editor plugin that connects your local AI coding tools (**Codex CLI**, **Claude Code**, **Gemini / Antigravity CLI**) directly to the Unreal Editor via Model Context Protocol (MCP) — secure, human-in-the-loop, privacy-first, and zero API keys required.

[Free Downloads (`Plugin/`)](Plugin/) • [Official Website & Documentation](https://www.motionsmithai.com/p/motionsmith-nexus.html) • [Installation Guide](#-installation--quick-start) • [Key Features](#-key-features) • [Architecture](#-architecture)

---

</div>

## 🌟 Key Features

* 🔐 **Zero API Keys & 100% Local (Privacy-First):** No third-party API keys, subscriptions, or cloud servers. Nexus bridges directly to your locally authenticated developer CLI sessions (`codex login`, `claude auth login`, `agy login`). Everything runs on `127.0.0.1` loopback.
* 🛡️ **Human Approval Flow:** Every write and scene mutation tool (`spawn_actor`, `set_transform`, `create_blueprint`, etc.) pauses on an approval card in the Slate panel. No modifications take place until you inspect the diff and click **Approve**.
* 🛠️ **35+ Built-in Unreal Editor MCP Tools:**
  * **Scene & Actor:** Spawn actors, modify transforms, rename, attach/detach hierarchy, query current selection.
  * **Asset Management:** Asset search, dependency references, duplication, renaming, saving, and dirty package audits.
  * **Cinematics & Sequencer:** Create LevelSequences, bind actors, set transform keyframes, create CineCameraActor with camera cuts, and inspect channel curves.
  * **Blueprint & Graph:** Create Blueprints, add variables and function-call nodes, trigger compilation, and inspect compiler errors.
  * **Visual & Diagnostics:** Capture viewport and Sequencer frames to PNG, inspect Material parameters, and audit Niagara particle systems.
  * **Testing & PIE:** Start/stop Play-in-Editor (PIE) and run Unreal automation tests asynchronously.
* ↩️ **Guaranteed Task Undo:** Approved write operations are grouped into transactional steps. If an action fails or isn't what you wanted, single-step Undo (or standard Ctrl+Z) cleanly reverts changes without polluting history.
* 📸 **Visual Context:** Attach active editor viewports and Sequencer frames with real-time thumbnail previews directly to your prompts.
* 🎯 **Dynamic Prompt Presets:** 10 pre-configured engineering presets (Code Review, Fix Compile Errors, Optimize Level, Camera Setup, etc.) loaded dynamically from JSON at runtime.
* ⚙️ **Project Settings Integration:** Easily configure allowed content paths (`/Game`), HTTP timeouts, and context budgets under `Project Settings > Plugins > MotionSmith Nexus`.

---

## 🏗️ Architecture

Nexus operates asynchronously so the Unreal game thread is never frozen during AI inference or tool execution:

```mermaid
flowchart TD
    Editor[Unreal Editor 5.8] <--> SlatePanel[SNexusPanel / Slate UI]
    SlatePanel <--> BridgeClient[FNexusBridgeClient / HTTP v1]
    BridgeClient <--> Loopback[127.0.0.1 Loopback Bridge / Python 3]
    Loopback <--> MCPServer[Nexus MCP Server / 35+ Tools]
    MCPServer <--> Executor[C++ FNexusEditorToolExecutor]
    Executor <--> Engine[Engine / Sequencer / Blueprints / PIE]
    Loopback <--> Codex[Codex CLI / ChatGPT]
    Loopback <--> Claude[Claude Code / Claude.ai]
    Loopback <--> Gemini[Gemini & Antigravity CLI]
```

* **Bundled Python Runtime:** No separate Python installation needed; the bridge daemon launches automatically using Unreal Engine's bundled Python 3 environment.
* **Privilege Separation:** Client/relay tokens and Editor-only tokens are cryptographically isolated. Outside callers cannot bypass human approval or write to unauthorized directories.

---

## 🚀 Installation & Quick Start

### Method A: Free Pre-built Release (Recommended)
1. Download the free pre-built package for your engine version from the [`Plugin/`](Plugin/) folder:
   * **Unreal Engine 5.9:** [`Plugin/MotionSmithNexus-0.2.0-UE5.9-Win64.zip`](Plugin/MotionSmithNexus-0.2.0-UE5.9-Win64.zip)
   * **Unreal Engine 5.8:** [`Plugin/MotionSmithNexus-0.2.0-UE5.8-Win64.zip`](Plugin/MotionSmithNexus-0.2.0-UE5.8-Win64.zip)
   * **Source Only:** [`Plugin/MotionSmithNexus-0.2.0-Source.zip`](Plugin/MotionSmithNexus-0.2.0-Source.zip)
2. Extract the `MotionSmithNexus` folder directly into your project's `Plugins/` directory (or `<Engine>/Engine/Plugins/Marketplace/MotionSmithNexus`):
   ```text
   YourProject/
   └── Plugins/
       └── MotionSmithNexus/
           ├── Binaries/
           ├── Bridge/
           ├── Config/
           ├── Resources/
           ├── Source/
           └── MotionSmithNexus.uplugin
   ```
3. Open Unreal Editor 5.8.
4. Go to **Window > MotionSmith Nexus**. The bridge will start automatically and show `BRIDGE ONLINE`.

### Method B: Build from Source
```powershell
git clone https://github.com/webportalim/MotionSmith-Nexus.git
cd MotionSmith-Nexus
# Build the plugin package for Win64:
& "C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\RunUAT.bat" BuildPlugin -Plugin="$PWD\Plugins\MotionSmithNexus\MotionSmithNexus.uplugin" -Package="$PWD\dist\MotionSmithNexus" -TargetPlatforms=Win64 -Rocket
```

---

## 💻 CLI Prerequisites

MotionSmith Nexus connects to your existing locally authenticated developer CLIs:

* **Codex (ChatGPT):** `codex login`
* **Claude Code:** `claude auth login`
* **Gemini / Antigravity:** `agy auth login` or `gemini auth login`

Once authenticated, providers are automatically detected and become available in the Nexus panel.

---

## 📁 Repository Structure

```text
├── Config/                      # Host project configuration
├── Content/                     # Test maps and test assets
├── Plugins/
│   └── MotionSmithNexus/        # Distributed Unreal Engine Plugin
│       ├── Binaries/            # Compiled Win64 binaries (.dll, .modules)
│       ├── Bridge/              # Local Python loopback bridge and MCP server
│       ├── Config/              # presets.json and FilterPlugin.ini
│       ├── Resources/           # Plugin icon (Icon128.png)
│       ├── Source/              # Slate panel, C++ MCP Tool Executor and tools
│       └── MotionSmithNexus.uplugin
├── dist/                        # Fab and Win64 release archives
├── docs/                        # Architecture decisions (ADR), audits, checklists
└── LaunchTest.ps1               # Test environment launcher
```

---

## 🔒 Security & Safety Boundaries

1. **Path Sandboxing:** AI agents are restricted to declared content paths (default: `/Game`). Any attempt to modify engine or operating system files is strictly rejected.
2. **Ephemeral Chat Lifecycle:** When Unreal Editor closes or the bridge restarts, chat transcripts and temporary prompts are wiped; credentials remain securely isolated.
3. **Destructive Tool Protection:** Operations such as `delete_actor` and `delete_asset` require explicit human approval via Unreal Project Settings.

---

## 👤 Author & License

* **Author:** Sertan Koc ([MotionSmith](https://www.motionsmithai.com))
* **Website & Guide:** [https://www.motionsmithai.com/p/motionsmith-nexus.html](https://www.motionsmithai.com/p/motionsmith-nexus.html)
* **License:** Licensed under the [MIT License](LICENSE).
