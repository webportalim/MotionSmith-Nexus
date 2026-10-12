# MotionSmith Nexus — development repository

This repository is a UE 5.8 **host project** used to develop and test the MotionSmith Nexus Editor plugin.

```
MotionSmithNexusTest.uproject   test host (content-only)
Content/  Config/               NexusTest map, LS_NexusTest sequence
LaunchTest.ps1                  starts/refreshes the local bridge and opens the test Editor
Plugins/MotionSmithNexus/       THE PLUGIN — the folder that ships to users
docs/                           roadmap, features, architecture, decisions, phase checklists
```

- Plugin usage, protocol and security notes: [Plugins/MotionSmithNexus/README.md](Plugins/MotionSmithNexus/README.md)
- Roadmap and current status: [docs/ROADMAP.md](docs/ROADMAP.md)

## Test environment

Run `LaunchTest.ps1` from PowerShell. It starts the hidden local bridge (restarting it if bridge code is newer than the running instance), checks its authenticated health endpoint and opens the Editor. `-NoEditor` prepares only the bridge; `-EngineRoot` and `-PythonPath` override executable locations. Open **Window > MotionSmith Nexus**. Starting the environment sends no LLM prompt.

The `NexusTest` map contains a floor, `Nexus_TestCube`, `Nexus_TestSphere` and a directional light. `/Game/Cinematics/LS_NexusTest` (30 fps, 0–120) is used for Sequencer tool tests. Bridge state and logs live under `Saved/MotionSmithNexus`.

## Build and checks (no LLM calls)

```powershell
& "C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" UnrealEditor Win64 Development "-Project=$PWD\MotionSmithNexusTest.uproject" -WaitMutex
python -m unittest discover -s Plugins/MotionSmithNexus/Bridge -p test_bridge.py -v
node --check Plugins/MotionSmithNexus/BrowserExtension/background.js
node --check Plugins/MotionSmithNexus/BrowserExtension/popup.js
```

The test host has no C++ module, so the plugin is built with the `UnrealEditor` target into `Plugins/MotionSmithNexus/Binaries`.
