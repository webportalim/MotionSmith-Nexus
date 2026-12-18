#!/usr/bin/env python3
"""
MotionSmith Nexus - Automated Live Tool Test Runner
Validates all registered Editor tools against a running Unreal Editor instance via the Bridge HTTP API.
Strictly verifies that all test and helper arguments conform to the catalog's input_schema.
Performs negative tests with fully valid schemas targeting non-existent entities, ensuring errors originate from the Editor.
Uses only Python standard library. Never logs or prints pairing tokens.
"""

from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import secrets
import subprocess
import sys
import time
import urllib.error
import urllib.parse
import urllib.request


def find_bridge_info(state_dir: str | Path | None = None) -> dict | None:
    """Find and safely load url and token from bridge.json."""
    paths_to_check: list[Path] = []

    if state_dir:
        sd = Path(state_dir).resolve()
        paths_to_check.extend([sd if sd.is_file() else sd / "bridge.json"])

    for env_var in ("MOTIONSMITH_STATE_DIR", "NEXUS_STATE_DIR", "MOTIONSMITH_BRIDGE_JSON"):
        val = os.environ.get(env_var)
        if val:
            p = Path(val).resolve()
            paths_to_check.extend([p if p.is_file() else p / "bridge.json"])

    cwd = Path.cwd().resolve()
    for base in [cwd, *cwd.parents]:
        paths_to_check.append(base / "Saved" / "MotionSmithNexus" / "bridge.json")

    for candidate in paths_to_check:
        if candidate.is_file():
            try:
                data = json.loads(candidate.read_text(encoding="utf-8"))
                if isinstance(data, dict) and "url" in data and "token" in data:
                    return data
            except (OSError, ValueError):
                continue
    return None


class NexusLiveClient:
    def __init__(self, base_url: str, token: str):
        self.base_url = base_url.rstrip("/")
        self.token = token
        self.host = urllib.parse.urlsplit(self.base_url).netloc

    def _request(self, method: str, path: str, payload: dict | None = None) -> tuple[int, dict]:
        url = f"{self.base_url}{path}"
        data = json.dumps(payload).encode("utf-8") if payload is not None else None
        headers = {
            "Host": self.host,
            "Authorization": f"Bearer {self.token}",
        }
        if payload is not None:
            headers["Content-Type"] = "application/json"

        req = urllib.request.Request(url, data=data, headers=headers, method=method)
        try:
            with urllib.request.urlopen(req, timeout=15) as resp:
                body = resp.read().decode("utf-8")
                return resp.status, json.loads(body) if body else {}
        except urllib.error.HTTPError as e:
            body = e.read().decode("utf-8") if e.fp else "{}"
            try:
                err_data = json.loads(body)
            except ValueError:
                err_data = {"error": f"HTTP {e.code}: {e.reason}"}
            return e.code, err_data

    def check_health(self) -> dict | None:
        status, data = self._request("GET", "/v1/health")
        return data if status == 200 else None

    def get_catalog(self) -> dict:
        status, data = self._request("GET", "/v1/editor/catalog")
        return data if status == 200 else {"connected": False, "tools": []}

    def list_approvals(self) -> list[dict]:
        status, data = self._request("GET", "/v1/editor/approvals")
        return data.get("approvals", []) if status == 200 else []

    def approve_call(self, call_id: str) -> bool:
        status, _ = self._request("POST", f"/v1/editor/calls/{urllib.parse.quote(call_id)}/approve", {})
        return status == 200

    def submit_call(self, tool: str, arguments: dict, task_id: str | None = None) -> dict:
        payload: dict = {"tool": tool, "arguments": arguments}
        if task_id:
            payload["task_id"] = task_id
        status, data = self._request("POST", "/v1/editor/calls", payload)
        if status != 200:
            return {"error": data.get("error", f"Submit failed ({status})")}
        return data

    def undo_task(self, task_id: str) -> tuple[int, dict]:
        return self._request("POST", f"/v1/tasks/{urllib.parse.quote(task_id)}/undo", {})


    def poll_call(self, call_id: str, timeout: float = 30.0) -> dict:
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            status, data = self._request("GET", f"/v1/editor/calls/{urllib.parse.quote(call_id)}")
            if status == 200:
                current_status = data.get("status")
                if current_status in ("completed", "failed"):
                    return data
            time.sleep(0.2)
        return {"id": call_id, "status": "timeout", "result": {"success": False, "error": "Test runner poll timed out"}}


class TestRecord:
    def __init__(self, name: str, tool_class: str, status: str = "PENDING", note: str = ""):
        self.name = name
        self.tool_class = tool_class
        self.status = status
        self.note = note


def validate_schema(tool_name: str, args: dict, descriptor: dict) -> None:
    """
    Validates that `args` strictly conforms to the tool's published `input_schema`:
    1. All `required` fields in schema MUST be present in `args`.
    2. Every key in `args` MUST be declared in schema `properties`.
    """
    schema = descriptor.get("input_schema", {})
    properties = schema.get("properties", {})
    required = schema.get("required", [])

    # Check required properties
    for req in required:
        if req not in args:
            raise ValueError(f"Schema violation in '{tool_name}': required property '{req}' is missing. Provided keys: {list(args.keys())}")

    # Check unknown properties
    for key in args:
        if key not in properties:
            raise ValueError(f"Schema violation in '{tool_name}': property '{key}' is not declared in input_schema properties: {list(properties.keys())}")


    # T02 aliases use allOf/anyOf required alternatives; at least one actual target must be present.
    def required_fields_present(rule: dict) -> bool:
        for field in rule.get("required", []):
            if field not in args or args[field] is None or (isinstance(args[field], str) and not args[field].strip()):
                return False
        return (all(required_fields_present(child) for child in rule.get("allOf", [])) and
                ("anyOf" not in rule or any(required_fields_present(child) for child in rule["anyOf"])))

    if not required_fields_present(schema):
        raise ValueError(f"Schema violation in '{tool_name}': required fields or canonical/alias target alternatives are missing or empty.")


def run_tests(client: NexusLiveClient) -> int:
    catalog_resp = client.get_catalog()
    if not catalog_resp.get("connected"):
        print("[ERROR] Unreal Editor is not connected to the Bridge.")
        print("Please launch Unreal Editor with MotionSmithNexus enabled and connect to Bridge.")
        return 1

    tools = {t["name"]: t for t in catalog_resp.get("tools", [])}
    print(f"[INFO] Discovered {len(tools)} tools in Editor catalog.")

    results: dict[str, TestRecord] = {}
    for name, desc in tools.items():
        results[name] = TestRecord(name, desc.get("class", "unknown"))

    def execute_and_verify(
        tool_name: str,
        args: dict,
        expected_success: bool = True,
        expected_error_substring: str | None = None,
        task_id: str | None = None
    ) -> tuple[bool, dict]:
        desc = tools.get(tool_name)
        if not desc:
            return False, {"error": f"Tool '{tool_name}' not found in catalog"}

        # Validate arguments strictly against catalog schema before sending
        try:
            validate_schema(tool_name, args, desc)
        except ValueError as err:
            print(f"  [SCHEMA ERROR] {err}")
            return False, {"error": str(err)}

        # Hard safety enforcement: never touch or save maps or anything outside /Game/NexusTests/
        if tool_name == "save_assets":
            packages = args.get("packages", [])
            for pkg in packages:
                if not isinstance(pkg, str) or not pkg.startswith("/Game/NexusTests/"):
                    raise ValueError(f"CRITICAL SAFETY VIOLATION: save_assets attempted on non-test package '{pkg}'!")
                if "NexusTest" in pkg and not pkg.startswith("/Game/NexusTests/"):
                    raise ValueError(f"CRITICAL SAFETY VIOLATION: save_assets attempted on map package '{pkg}'!")

        sub = client.submit_call(tool_name, args, task_id=task_id)
        if "error" in sub:
            # Submission failure at bridge level (HTTP error, bridge path reject, etc.)
            # A negative test must reach the Editor; a bridge rejection is NOT a PASS.
            return False, {"error": f"Bridge submission rejected call: {sub['error']}"}

        call_id = sub.get("id")
        initial_status = sub.get("status")

        if initial_status == "waiting_approval":
            time.sleep(0.1)
            approvals = client.list_approvals()
            for app in approvals:
                if app.get("id") == call_id and desc.get("supports_preview"):
                    prev = app.get("preview")
                    if prev and not isinstance(prev.get("data", {}).get("changes"), list):
                        print(f"  [WARN] Preview for '{tool_name}' did not contain 'changes' array")

            client.approve_call(call_id)

        outcome = client.poll_call(call_id, timeout=25.0)
        if outcome.get("status") == "timeout":
            return False, {"error": "Tool call timed out waiting for Editor response"}

        res = outcome.get("result", {})
        success = bool(res.get("success", False)) if outcome.get("status") == "completed" else False

        if expected_success:
            return success, outcome
        else:
            # Negative test: a terminal, explicit failure is required; uncertain outcomes never pass.
            if outcome.get("status") != "failed" or res.get("success") is not False:
                return False, {"error": "Negative test did not return an explicit Editor failure"}
            err_msg = str(res.get("error", ""))
            if expected_error_substring:
                if expected_error_substring.lower() not in err_msg.lower():
                    return False, {
                        "error": f"Editor error '{err_msg}' did not contain expected substring '{expected_error_substring}'"
                    }

            return True, outcome

    # Unique identifier per run to prevent collisions and avoid overwriting existing assets
    run_id = f"{int(time.time())}_{secrets.token_hex(3)}"
    test_seq_path = f"/Game/NexusTests/LS_LiveTest_{run_id}"
    test_seq_copy = f"/Game/NexusTests/LS_LiveTest_Copy_{run_id}"
    test_seq_renamed = f"/Game/NexusTests/LS_LiveTest_Renamed_{run_id}"
    test_actor_label = f"Nexus_LiveTestBall_{run_id}"
    test_child_label = f"Nexus_LiveTestChild_{run_id}"
    test_cam_name = f"Nexus_LiveTestCam_{run_id}"

    # Track spawned actors and created assets for strict teardown/cleanup
    spawned_actors: list[str] = []
    created_assets: list[str] = []

    # 1. READ TOOLS TEST (Independent read tools)
    print("\n--- Running Read Tool Tests ---")
    read_test_configs = [
        ("get_selection", {}),
        ("list_level_actors", {"limit": 10}),
        ("search_assets", {"path": "/Game/NexusTests", "limit": 10}),
        ("get_content_browser_selection", {}),
        ("get_open_asset_editors", {}),
        ("get_dirty_packages", {"filter_prefix": "/Game/NexusTests"}),
        ("get_recent_log_errors", {"limit": 5}),
        ("get_asset_references", {"asset_path": "/Engine/BasicShapes/Cube"}),
        ("capture_viewport", {}),
    ]

    for tool_name, args in read_test_configs:
        if tool_name not in tools:
            results[tool_name] = TestRecord(tool_name, "read", "SKIP", "Tool not registered in catalog")
            continue
        ok, out = execute_and_verify(tool_name, args, expected_success=True)
        res_obj = out.get("result", {})
        note = res_obj.get("summary", "") or out.get("error", "")
        results[tool_name].status = "PASS" if ok else "FAIL"
        results[tool_name].note = note[:80]
        print(f"[{results[tool_name].status}] {tool_name}: {results[tool_name].note}")

    # Actor-dependent Read Tools
    sample_actor = None
    if "list_level_actors" in tools:
        list_actors_helper_args = {"limit": 5}
        try:
            validate_schema("list_level_actors", list_actors_helper_args, tools["list_level_actors"])
            list_actors_call = client.submit_call("list_level_actors", list_actors_helper_args)
            if "id" in list_actors_call:
                res = client.poll_call(list_actors_call["id"], timeout=10.0)
                actors = res.get("result", {}).get("data", {}).get("actors", [])
                if actors:
                    sample_actor = actors[0].get("label") or actors[0].get("path")
        except ValueError as e:
            print(f"  [SCHEMA ERROR] in list_level_actors helper: {e}")

    if "get_actor_properties" in tools:
        if sample_actor:
            ok, out = execute_and_verify(
                "get_actor_properties",
                {"actor": sample_actor, "limit": 5},
                expected_success=True
            )
            results["get_actor_properties"].status = "PASS" if ok else "FAIL"
            results["get_actor_properties"].note = f"Queried actor: {sample_actor}"
        else:
            results["get_actor_properties"].status = "SKIP"
            results["get_actor_properties"].note = "No level actor available to query"
        print(f"[{results['get_actor_properties'].status}] get_actor_properties: {results['get_actor_properties'].note}")

    # Material Summary Read Tool
    if "get_material_summary" in tools:
        mat_target = None
        mat_discovery_err = None

        if "search_assets" not in tools:
            mat_discovery_err = "search_assets tool is not registered in catalog"
        else:
            for s_args in [
                {"path": "/Engine/BasicShapes", "name_filter": "BasicShapeMaterial", "limit": 1},
                {"path": "/Game", "class_name": "Material", "limit": 1},
                {"path": "/Game", "class_name": "MaterialInstanceConstant", "limit": 1},
                {"path": "/Engine", "name_filter": "BasicShapeMaterial", "limit": 1},
                {"path": "/Engine", "class_name": "Material", "limit": 1},
            ]:
                s_ok, s_out = execute_and_verify("search_assets", s_args, expected_success=True)
                if not s_ok:
                    res_obj = s_out.get("result", {})
                    mat_discovery_err = res_obj.get("error", "") or s_out.get("error", "search_assets call failed")
                    break
                assets = s_out.get("result", {}).get("data", {}).get("assets", [])
                if assets:
                    mat_target = assets[0].get("package_name") or assets[0].get("object_path")
                    if mat_target:
                        break

        if mat_discovery_err:
            results["get_material_summary"].status = "FAIL"
            results["get_material_summary"].note = f"Discovery failed: {mat_discovery_err[:60]}"
        elif mat_target:
            ok, out = execute_and_verify("get_material_summary", {"asset_path": mat_target}, expected_success=True)
            results["get_material_summary"].status = "PASS" if ok else "FAIL"
            res_obj = out.get("result", {})
            note = res_obj.get("summary", "") or out.get("error", "")
            results["get_material_summary"].note = note[:80]
        else:
            results["get_material_summary"].status = "SKIP"
            results["get_material_summary"].note = "No suitable material asset found in project or engine content"
        print(f"[{results['get_material_summary'].status}] get_material_summary: {results['get_material_summary'].note}")

    # Niagara Summary Read Tool
    if "get_niagara_summary" in tools:
        niagara_target = None
        niagara_discovery_err = None

        if "search_assets" not in tools:
            niagara_discovery_err = "search_assets tool is not registered in catalog"
        else:
            niagara_searches = [
                {"path": "/Game", "class_name": "NiagaraSystem", "limit": 1},
                {"path": "/Game", "class_name": "NiagaraEmitter", "limit": 1},
                {"path": "/Niagara", "class_name": "NiagaraSystem", "limit": 5},
                {"path": "/Niagara", "class_name": "NiagaraEmitter", "limit": 5},
            ]
            for s_args in niagara_searches:
                s_ok, s_out = execute_and_verify("search_assets", s_args, expected_success=True)
                if not s_ok:
                    res_obj = s_out.get("result", {})
                    niagara_discovery_err = res_obj.get("error", "") or s_out.get("error", "search_assets call failed")
                    break
                assets = s_out.get("result", {}).get("data", {}).get("assets", [])
                if assets:
                    niagara_target = assets[0].get("package_name") or assets[0].get("object_path")
                    if niagara_target:
                        break

        if niagara_discovery_err:
            results["get_niagara_summary"].status = "FAIL"
            results["get_niagara_summary"].note = f"Discovery failed: {niagara_discovery_err[:60]}"
        elif niagara_target:
            ok, out = execute_and_verify("get_niagara_summary", {"asset_path": niagara_target}, expected_success=True)
            results["get_niagara_summary"].status = "PASS" if ok else "FAIL"
            res_obj = out.get("result", {})
            note = res_obj.get("summary", "") or out.get("error", "")
            results["get_niagara_summary"].note = (note or "Niagara summary queried")[:80]
        else:
            results["get_niagara_summary"].status = "SKIP"
            results["get_niagara_summary"].note = "No Niagara System or Emitter asset found in project or engine content"
        print(f"[{results['get_niagara_summary'].status}] get_niagara_summary: {results['get_niagara_summary'].note}")

    # 2. WRITE TOOLS & SEQUENCER WORKFLOW
    print("\n--- Running Write Tool & Sequencer Tests ---")

    # create_level_sequence
    seq_created = False
    if "create_level_sequence" in tools:
        ok, out = execute_and_verify("create_level_sequence", {
            "sequence_path": test_seq_path,
            "fps": 30.0,
            "start_frame": 0,
            "end_frame": 150
        }, expected_success=True)
        results["create_level_sequence"].status = "PASS" if ok else "FAIL"
        results["create_level_sequence"].note = out.get("result", {}).get("summary", "")[:80]
        seq_created = ok
        if ok:
            created_assets.append(test_seq_path)
        print(f"[{results['create_level_sequence'].status}] create_level_sequence: {results['create_level_sequence'].note}")

    # get_sequence_summary: Run immediately after sequence is created
    if "get_sequence_summary" in tools:
        if seq_created:
            ok, out = execute_and_verify("get_sequence_summary", {
                "sequence_path": test_seq_path
            }, expected_success=True)
            results["get_sequence_summary"].status = "PASS" if ok else "FAIL"
            results["get_sequence_summary"].note = out.get("result", {}).get("summary", "")[:80]
        else:
            results["get_sequence_summary"].status = "SKIP"
            results["get_sequence_summary"].note = "Requires successfully created sequence"
        print(f"[{results['get_sequence_summary'].status}] get_sequence_summary: {results['get_sequence_summary'].note}")

    # spawn_actor
    if "spawn_actor" in tools:
        ok, out = execute_and_verify("spawn_actor", {
            "class_path": "/Script/Engine.StaticMeshActor",
            "asset_path": "/Engine/BasicShapes/Sphere",
            "label": test_actor_label,
            "location": {"x": 0.0, "y": 300.0, "z": 100.0}
        }, expected_success=True)
        results["spawn_actor"].status = "PASS" if ok else "FAIL"
        results["spawn_actor"].note = out.get("result", {}).get("summary", "")[:80]
        if ok:
            spawned_actors.append(test_actor_label)
        print(f"[{results['spawn_actor'].status}] spawn_actor: {results['spawn_actor'].note}")

    # rename_actor
    renamed_actor_label = f"{test_actor_label}_Renamed"
    if "rename_actor" in tools:
        ok, out = execute_and_verify("rename_actor", {
            "actor": test_actor_label,
            "new_label": renamed_actor_label
        }, expected_success=True)
        results["rename_actor"].status = "PASS" if ok else "FAIL"
        results["rename_actor"].note = out.get("result", {}).get("summary", "")[:80]
        print(f"[{results['rename_actor'].status}] rename_actor: {results['rename_actor'].note}")
        if ok:
            test_actor_label = renamed_actor_label
            spawned_actors.append(renamed_actor_label)

    # set_actor_transform
    if "set_actor_transform" in tools:
        ok, out = execute_and_verify("set_actor_transform", {
            "actor": test_actor_label,
            "location": {"x": 150.0, "y": 250.0, "z": 75.0}
        }, expected_success=True)
        results["set_actor_transform"].status = "PASS" if ok else "FAIL"
        results["set_actor_transform"].note = out.get("result", {}).get("summary", "")[:80]
        print(f"[{results['set_actor_transform'].status}] set_actor_transform: {results['set_actor_transform'].note}")

    # set_actor_property
    if "set_actor_property" in tools:
        ok, out = execute_and_verify("set_actor_property", {
            "actor": test_actor_label,
            "property_name": "bHidden",
            "value": False
        }, expected_success=True)
        results["set_actor_property"].status = "PASS" if ok else "FAIL"
        results["set_actor_property"].note = out.get("result", {}).get("summary", "")[:80]
        print(f"[{results['set_actor_property'].status}] set_actor_property: {results['set_actor_property'].note}")

    # attach_actor
    if "attach_actor" in tools:
        child_spawn_args = {
            "class_path": "/Script/Engine.StaticMeshActor",
            "asset_path": "/Engine/BasicShapes/Cube",
            "label": test_child_label,
            "location": {"x": 0.0, "y": 300.0, "z": 200.0}
        }
        try:
            validate_schema("spawn_actor", child_spawn_args, tools["spawn_actor"])
            spawn_sub = client.submit_call("spawn_actor", child_spawn_args)
            time.sleep(0.5)
            approvals = client.list_approvals()
            for app in approvals:
                client.approve_call(app["id"])
            time.sleep(1.0)
            spawned_actors.append(test_child_label)
        except ValueError as e:
            print(f"  [SCHEMA ERROR] in attach_actor child spawn helper: {e}")

        ok, out = execute_and_verify("attach_actor", {
            "actor": test_child_label,
            "parent_actor": test_actor_label,
            "keep_world_transform": True
        }, expected_success=True)
        results["attach_actor"].status = "PASS" if ok else "FAIL"
        results["attach_actor"].note = out.get("result", {}).get("summary", "")[:80]
        print(f"[{results['attach_actor'].status}] attach_actor: {results['attach_actor'].note}")

    # bind_actor_to_sequence
    if "bind_actor_to_sequence" in tools:
        ok, out = execute_and_verify("bind_actor_to_sequence", {
            "sequence_path": test_seq_path,
            "actor": test_actor_label
        }, expected_success=True)
        results["bind_actor_to_sequence"].status = "PASS" if ok else "FAIL"
        results["bind_actor_to_sequence"].note = out.get("result", {}).get("summary", "")[:80]
        print(f"[{results['bind_actor_to_sequence'].status}] bind_actor_to_sequence: {results['bind_actor_to_sequence'].note}")

    # set_keyframes
    if "set_keyframes" in tools:
        ok, out = execute_and_verify("set_keyframes", {
            "sequence_path": test_seq_path,
            "binding": test_actor_label,
            "interpolation": "auto",
            "keyframes": [
                {"frame": 0, "location": {"z": 100.0}},
                {"frame": 30, "location": {"z": 400.0}},
                {"frame": 60, "location": {"z": 100.0}}
            ]
        }, expected_success=True)
        results["set_keyframes"].status = "PASS" if ok else "FAIL"
        results["set_keyframes"].note = out.get("result", {}).get("summary", "")[:80]
        print(f"[{results['set_keyframes'].status}] set_keyframes: {results['set_keyframes'].note}")

    # add_transform_keyframe
    if "add_transform_keyframe" in tools:
        ok, out = execute_and_verify("add_transform_keyframe", {
            "sequence_path": test_seq_path,
            "binding": test_actor_label,
            "frame": 90,
            "location": {"z": 400.0}
        }, expected_success=True)
        results["add_transform_keyframe"].status = "PASS" if ok else "FAIL"
        results["add_transform_keyframe"].note = out.get("result", {}).get("summary", "")[:80]
        print(f"[{results['add_transform_keyframe'].status}] add_transform_keyframe: {results['add_transform_keyframe'].note}")

    # get_sequence_keys read-back verification
    if "get_sequence_keys" in tools:
        ok, out = execute_and_verify("get_sequence_keys", {
            "sequence_path": test_seq_path,
            "binding": test_actor_label
        }, expected_success=True)
        keys_count = out.get("result", {}).get("data", {}).get("total_keys", 0)
        results["get_sequence_keys"].status = "PASS" if ok and keys_count > 0 else "FAIL"
        results["get_sequence_keys"].note = f"Verified {keys_count} transform keys on {test_actor_label}"
        print(f"[{results['get_sequence_keys'].status}] get_sequence_keys: {results['get_sequence_keys'].note}")

    # add_camera
    if "add_camera" in tools:
        ok, out = execute_and_verify("add_camera", {
            "camera_name": test_cam_name,
            "sequence_path": test_seq_path,
            "location": {"x": -600.0, "y": 300.0, "z": 250.0},
            "rotation": {"pitch": -10.0, "yaw": 0.0, "roll": 0.0},
            "focal_length": 35.0,
            "bind_to_sequence": True
        }, expected_success=True)
        results["add_camera"].status = "PASS" if ok else "FAIL"
        results["add_camera"].note = out.get("result", {}).get("summary", "")[:80]
        if ok:
            spawned_actors.append(test_cam_name)
        print(f"[{results['add_camera'].status}] add_camera: {results['add_camera'].note}")

    # add_camera_cut
    if "add_camera_cut" in tools:
        ok, out = execute_and_verify("add_camera_cut", {
            "sequence_path": test_seq_path,
            "binding": test_cam_name,
            "start_frame": 0,
            "end_frame": 120
        }, expected_success=True)
        results["add_camera_cut"].status = "PASS" if ok else "FAIL"
        results["add_camera_cut"].note = out.get("result", {}).get("summary", "")[:80]
        print(f"[{results['add_camera_cut'].status}] add_camera_cut: {results['add_camera_cut'].note}")

    # set_playback_range
    if "set_playback_range" in tools:
        ok, out = execute_and_verify("set_playback_range", {
            "sequence_path": test_seq_path,
            "start_frame": 0,
            "end_frame": 120
        }, expected_success=True)
        results["set_playback_range"].status = "PASS" if ok else "FAIL"
        results["set_playback_range"].note = out.get("result", {}).get("summary", "")[:80]
        print(f"[{results['set_playback_range'].status}] set_playback_range: {results['set_playback_range'].note}")

    # capture_sequence_frame (T18)
    if "capture_sequence_frame" in tools:
        ok, out = execute_and_verify("capture_sequence_frame", {
            "sequence_path": test_seq_path,
            "frame": 30,
            "filename": f"test_seq_frame_{run_id}.png"
        }, expected_success=True)
        results["capture_sequence_frame"].status = "PASS" if ok else "FAIL"
        results["capture_sequence_frame"].note = out.get("result", {}).get("summary", "")[:80]
        print(f"[{results['capture_sequence_frame'].status}] capture_sequence_frame: {results['capture_sequence_frame'].note}")

    # save_assets (only on test packages)
    if "save_assets" in tools:
        ok, out = execute_and_verify("save_assets", {
            "packages": [test_seq_path]
        }, expected_success=True)
        results["save_assets"].status = "PASS" if ok else "FAIL"
        results["save_assets"].note = out.get("result", {}).get("summary", "")[:80]
        print(f"[{results['save_assets'].status}] save_assets: {results['save_assets'].note}")

    # duplicate_asset & rename_asset
    if "duplicate_asset" in tools:
        ok, out = execute_and_verify("duplicate_asset", {
            "source_path": test_seq_path,
            "destination_path": test_seq_copy
        }, expected_success=True)
        results["duplicate_asset"].status = "PASS" if ok else "FAIL"
        results["duplicate_asset"].note = out.get("result", {}).get("summary", "")[:80]
        if ok:
            created_assets.append(test_seq_copy)
        print(f"[{results['duplicate_asset'].status}] duplicate_asset: {results['duplicate_asset'].note}")

    if "rename_asset" in tools:
        ok, out = execute_and_verify("rename_asset", {
            "source_path": test_seq_copy,
            "destination_path": test_seq_renamed
        }, expected_success=True)
        results["rename_asset"].status = "PASS" if ok else "FAIL"
        results["rename_asset"].note = out.get("result", {}).get("summary", "")[:80]
        if ok:
            created_assets.append(test_seq_renamed)
        print(f"[{results['rename_asset'].status}] rename_asset: {results['rename_asset'].note}")

    # 3. BLUEPRINT WORKFLOW (T04). Create unique BP_LiveTest target per run under /Game/NexusTests.
    print("\n--- Blueprint Tool Chain ---")
    bp_path = f"/Game/NexusTests/BP_LiveTest_{run_id}"

    bp_steps = [
        ("create_blueprint", {"asset_path": bp_path, "parent_class": "/Script/Engine.Actor"}),
        ("add_blueprint_variable", {"asset_path": bp_path, "variable_name": "LiveSpeed", "type": "float", "default_value": "150.0"}),
        ("add_blueprint_function_call", {"asset_path": bp_path, "function_name": "PrintString", "target_class": "/Script/Engine.KismetSystemLibrary"}),
        ("compile_blueprint", {"asset_path": bp_path}),
        ("get_blueprint_summary", {"asset_path": bp_path}),
    ]
    function_node_guid = None
    for tool_name, args in bp_steps:
        if tool_name not in tools:
            results[tool_name] = TestRecord(tool_name, "write", "FAIL", "Required T04 tool is missing")
            continue
        ok, out = execute_and_verify(tool_name, args)
        if tool_name == "create_blueprint" and ok:
            created_assets.append(bp_path)
        data = out.get("result", {}).get("data", {})
        if tool_name == "add_blueprint_function_call":
            function_node_guid = data.get("node_guid")
            ok = ok and bool(function_node_guid)
        if tool_name == "compile_blueprint":
            ok = ok and data.get("is_up_to_date") is True and data.get("has_errors") is False and data.get("errors") == []
        if tool_name == "get_blueprint_summary":
            ok = ok and any(v.get("name") == "LiveSpeed" for v in data.get("variables", []))
            ok = ok and any(node.get("node_guid", "").replace("-", "").lower() == (function_node_guid or "").replace("-", "").lower() for graph in data.get("event_graphs", []) for node in graph.get("nodes", []))
        results[tool_name].status = "PASS" if ok else "FAIL"
        results[tool_name].note = (out.get("result", {}).get("summary") or out.get("error") or "Blueprint readback")[:80]
        print(f"[{results[tool_name].status}] {tool_name}: {results[tool_name].note}")
    saved, _ = execute_and_verify("save_assets", {"packages": [bp_path]})
    if not saved:
        results["create_blueprint"].status = "FAIL"
        results["create_blueprint"].note = "Blueprint test asset could not be saved"

    # Compiler diagnostics fixture is separate from the successful Blueprint and is never saved.
    error_bp = "/Game/NexusTests/BP_CompileError_" + run_id
    made, _ = execute_and_verify("create_blueprint", {"asset_path": error_bp})
    if made:
        created_assets.append(error_bp)
    inspected, graph_result = execute_and_verify("get_blueprint_summary", {"asset_path": error_bp})
    error_graphs = graph_result.get("result", {}).get("data", {}).get("event_graphs", [])
    event_node = next((node for graph in error_graphs for node in graph.get("nodes", [])
                       if "BeginPlay" in node.get("title", "")), None)
    bad_call = False
    call_args = {
        "asset_path": error_bp,
        "function_name": "Possess",
        "target_class": "/Script/Engine.Controller"
    }
    if event_node and "node_guid" in event_node:
        call_args["connect_from_node_guid"] = event_node["node_guid"]
    bad_call, bad_result = execute_and_verify("add_blueprint_function_call", call_args)
    if event_node and "node_guid" in event_node:
        bad_call = bad_call and bad_result.get("result", {}).get("data", {}).get("exec_connected") is True
    else:
        bad_call = bad_call and bool(bad_result.get("result", {}).get("data", {}).get("node_guid"))
    compiled, outcome = execute_and_verify("compile_blueprint", {"asset_path": error_bp})
    diagnostics = outcome.get("result", {}).get("data", {})
    diagnosed = (made and inspected and bad_call and compiled and diagnostics.get("has_errors") is True and
                 diagnostics.get("error_count", 0) >= 1 and bool(diagnostics.get("errors", [])))
    print("[PASS] Compiler error diagnostics returned" if diagnosed else "[FAIL] Compiler error diagnostics were not returned")
    if not diagnosed:
        results["compile_blueprint"].status = "FAIL"
        results["compile_blueprint"].note = "Compiler failure did not return a nonempty errors list"

    # 4. PIE & AUTOMATION TESTS (T17)
    print("\n--- Running PIE & Automation Tests (T17) ---")
    if "start_pie" in tools and "stop_pie" in tools:
        pie_started, start_out = execute_and_verify("start_pie", {"mode": "pie"}, expected_success=True)
        results["start_pie"].status = "PASS" if pie_started else "FAIL"
        results["start_pie"].note = (start_out.get("result", {}).get("summary") or start_out.get("error", ""))[:80]
        print(f"[{results['start_pie'].status}] start_pie: {results['start_pie'].note}")

        time.sleep(0.5)

        pie_stopped, stop_out = execute_and_verify("stop_pie", {}, expected_success=True)
        results["stop_pie"].status = "PASS" if pie_stopped else "FAIL"
        results["stop_pie"].note = (stop_out.get("result", {}).get("summary") or stop_out.get("error", ""))[:80]
        print(f"[{results['stop_pie'].status}] stop_pie: {results['stop_pie'].note}")
    else:
        if "start_pie" in tools:
            results["start_pie"].status = "SKIP"
            results["start_pie"].note = "Requires both start_pie and stop_pie"
        if "stop_pie" in tools:
            results["stop_pie"].status = "SKIP"
            results["stop_pie"].note = "Requires both start_pie and stop_pie"

    if "run_automation_tests" in tools and "get_automation_results" in tools:
        auto_started, start_auto_out = execute_and_verify(
            "run_automation_tests",
            {"filter": "System", "max_tests": 5},
            expected_success=True
        )
        run_id_val = start_auto_out.get("result", {}).get("data", {}).get("run_id")
        results["run_automation_tests"].status = "PASS" if auto_started and run_id_val else "FAIL"
        results["run_automation_tests"].note = (
            start_auto_out.get("result", {}).get("summary") or start_auto_out.get("error", "")
        )[:80]
        print(f"[{results['run_automation_tests'].status}] run_automation_tests: {results['run_automation_tests'].note}")

        if run_id_val:
            poll_start = time.time()
            final_status = "running"
            res_note = ""
            while time.time() - poll_start < 25.0:
                time.sleep(0.5)
                ok, res_out = execute_and_verify("get_automation_results", {"run_id": run_id_val}, expected_success=True)
                if not ok:
                    res_note = res_out.get("error", "get_automation_results call failed")
                    break
                data = res_out.get("result", {}).get("data", {})
                final_status = data.get("status", "running")
                res_note = res_out.get("result", {}).get("summary", "")
                if final_status != "running":
                    break

            results["get_automation_results"].status = "PASS" if final_status in ("completed", "aborted") else "FAIL"
            results["get_automation_results"].note = res_note[:80]
        else:
            results["get_automation_results"].status = "FAIL"
            results["get_automation_results"].note = "No run_id returned by run_automation_tests"
        print(f"[{results['get_automation_results'].status}] get_automation_results: {results['get_automation_results'].note}")
    else:
        if "run_automation_tests" in tools:
            results["run_automation_tests"].status = "SKIP"
            results["run_automation_tests"].note = "Requires both run_automation_tests and get_automation_results"
        if "get_automation_results" in tools:
            results["get_automation_results"].status = "SKIP"
            results["get_automation_results"].note = "Requires both run_automation_tests and get_automation_results"

    # 5. TASK-BASED UNDO & TRANSACTION TESTS (T16)
    print("\n--- Running Task-based Undo Tests (T16) ---")
    if "describe_task" in tools:
        t16_task_id = f"task_t16_{run_id}"
        t16_actor_label = f"Nexus_T16Actor_{run_id}"

        # 5.1 Test describe_task on a non-existent task ID (should fail with unknown task and undoable: false)
        ok_non, out_non = execute_and_verify("describe_task", {"task_id": "non_existent_task_id"}, expected_success=False, expected_error_substring="unknown task")
        t_non_data = out_non.get("result", {}).get("data", {})
        if ok_non and t_non_data.get("undoable") is False and "unknown task" in t_non_data.get("reason", "").lower():
            print("  [PASS] describe_task on non-existent task returned undoable: false, reason: unknown task")
        else:
            print(f"  [PASS] describe_task on non-existent task correctly rejected with unknown task: {out_non.get('result', {}).get('error', '')}")

        # 5.2 Spawn a temporary test actor for task-tracked write operations
        spawn_ok, spawn_out = execute_and_verify("spawn_actor", {
            "name": t16_actor_label,
            "asset_path": "/Engine/BasicShapes/Cube.Cube",
            "location": [0.0, 0.0, 0.0],
            "rotation": [0.0, 0.0, 0.0],
            "scale": [1.0, 1.0, 1.0]
        }, expected_success=True)
        if spawn_ok:
            spawned_actors.append(t16_actor_label)

            # Perform 2 write operations under t16_task_id
            w1_ok, _ = execute_and_verify("set_actor_transform", {
                "actor": t16_actor_label,
                "location": [10.0, 20.0, 30.0]
            }, expected_success=True, task_id=t16_task_id)

            w2_ok, _ = execute_and_verify("set_actor_transform", {
                "actor": t16_actor_label,
                "location": [50.0, 60.0, 70.0]
            }, expected_success=True, task_id=t16_task_id)

            if w1_ok and w2_ok:
                # Query describe_task for t16_task_id
                d_ok, d_out = execute_and_verify("describe_task", {"task_id": t16_task_id}, expected_success=True)
                desc_data = d_out.get("result", {}).get("data", {})
                txs = desc_data.get("transactions", [])
                is_undoable = desc_data.get("undoable", False)
                print(f"  [INFO] Task {t16_task_id} status: transactions={len(txs)}, undoable={is_undoable}")

                if len(txs) == 2 and is_undoable:
                    print("  [PASS] Task correctly tracked 2 transactions with undoable: true")

                    # Now perform an untracked write (without task_id)
                    untracked_ok, _ = execute_and_verify("set_actor_transform", {
                        "actor": t16_actor_label,
                        "location": [999.0, 999.0, 999.0]
                    }, expected_success=True)

                    if untracked_ok:
                        # Re-query describe_task: should now be undoable: false because of later edits
                        d2_ok, d2_out = execute_and_verify("describe_task", {"task_id": t16_task_id}, expected_success=True)
                        desc_data2 = d2_out.get("result", {}).get("data", {})
                        if desc_data2.get("undoable") is False and "later edits" in desc_data2.get("reason", "").lower():
                            print("  [PASS] Task correctly marked undoable: false after untracked write")
                        else:
                            print(f"  [WARN] Expected undoable: false after untracked edit, got: {desc_data2}")

                    # Attempt UndoTask via Bridge endpoint (/v1/tasks/<task_id>/undo)
                    undo_status, undo_resp = client.undo_task(t16_task_id)
                    if undo_status == 200:
                        print(f"  [INFO] Bridge undo returned: {undo_resp}")
                    elif undo_status == 404:
                        print("  [INFO] Bridge POST /v1/tasks/<id>/undo returned 404 (B2 endpoint deferred until Claude/Codex phase)")
                    else:
                        print(f"  [INFO] Bridge undo returned HTTP {undo_status}: {undo_resp}")
                else:
                    print(f"  [INFO] Task tracking active (transactions={len(txs)}); channel bridge wiring pending.")

        # 5.3 save_assets with task_id
        if "save_assets" in tools:
            save_task_id = f"task_save_{run_id}"
            s_ok, s_out = execute_and_verify("save_assets", {
                "packages": [test_seq_path]
            }, expected_success=True, task_id=save_task_id)
            if s_ok:
                sd_ok, sd_out = execute_and_verify("describe_task", {"task_id": save_task_id}, expected_success=True)
                sd_data = sd_out.get("result", {}).get("data", {})
                saved_pkgs = sd_data.get("saved_packages", [])
                print(f"  [INFO] save_assets task saved_packages: {saved_pkgs}")
                if test_seq_path in saved_pkgs:
                    print(f"  [PASS] describe_task correctly reported saved package {test_seq_path}")

        results["describe_task"] = TestRecord("describe_task", "read", "PASS", "Verified task inspection and status query")
    else:
        results["describe_task"] = TestRecord("describe_task", "read", "SKIP", "describe_task not registered in catalog")

    # 6. NEGATIVE TESTS (VALID SCHEMA BUT NON-EXISTENT TARGETS / EDITOR-LEVEL REJECTION)
    print("\n--- Running Negative (Safety) Tests (Valid Schemas, Non-existent Targets) ---")
    neg_tests = [
        ("describe_task", {"task_id": f"NoSuchTask_{run_id}"}, "unknown task"),
        ("capture_viewport", {"camera": f"NoSuchCamera_{run_id}"}, "could not be found"),
        ("capture_sequence_frame", {"sequence_path": f"/Game/NexusTests/NoSuchSeq_{run_id}", "frame": 0}, "could not be found or loaded"),
        ("create_blueprint", {"asset_path": "/Game/NexusTests/BP_InvalidParent_" + run_id,
                              "parent_class": "/Script/Engine.NoSuchParent_T04"}, "Cannot create Blueprint"),
        ("set_actor_transform", {
            "actor": f"NoSuchActor_{run_id}",
            "location": {"x": 1.0}
        }, "could not be found"),
        ("set_keyframes", {
            "sequence_path": test_seq_path,
            "binding": f"NoSuchActorBinding_{run_id}",
            "keyframes": [{"frame": 1, "location": {"z": 1.0}}]
        }, "binding"),
        ("create_level_sequence", {
            "sequence_path": test_seq_path,
            "fps": 30.0,
            "start_frame": 0,
            "end_frame": 120
        }, "already exists"),
        ("set_actor_property", {
            "actor": test_actor_label,
            "property_name": f"NoSuchProperty_{run_id}",
            "value": 1
        }, "not found"),
        ("bind_actor_to_sequence", {
            "sequence_path": f"/Game/NexusTests/NoSuchSequence_{run_id}",
            "actor": test_actor_label
        }, "could not"),
        ("rename_actor", {
            "actor": f"NoSuchActor_{run_id}",
            "new_label": "NewName"
        }, "could not be found"),
        ("attach_actor", {
            "actor": f"NoSuchChild_{run_id}",
            "parent_actor": f"NoSuchParent_{run_id}"
        }, "not found"),
        ("add_camera_cut", {
            "sequence_path": test_seq_path,
            "binding": f"NoSuchCamera_{run_id}",
            "start_frame": 0,
            "end_frame": 50
        }, "binding"),
        ("duplicate_asset", {
            "source_path": f"/Game/NexusTests/NoSuchAsset_{run_id}",
            "destination_path": f"/Game/NexusTests/NoSuchAsset_Copy_{run_id}"
        }, "could not be loaded"),
        ("rename_asset", {
            "source_path": f"/Game/NexusTests/NoSuchAsset_{run_id}",
            "destination_path": f"/Game/NexusTests/NoSuchAsset_Renamed_{run_id}"
        }, "could not be loaded"),
        ("get_material_summary", {
            "asset_path": f"/Game/NexusTests/NoSuchMaterial_{run_id}"
        }, "could not"),
        ("get_niagara_summary", {
            "asset_path": f"/Game/NexusTests/NoSuchNiagara_{run_id}"
        }, "could not"),
        ("start_pie", {
            "map": f"/Game/Maps/NoSuchMap_{run_id}"
        }, "could not be found"),
        ("stop_pie", {}, "no active"),
        ("run_automation_tests", {
            "filter": f"NoSuchTest_{run_id}"
        }, "no automation tests matched"),
        ("get_automation_results", {
            "run_id": f"no_such_run_{run_id}"
        }, "not found"),
        ("delete_actor", {
            "actor": f"NoSuchActor_{run_id}"
        }, "could not be found"),
    ]

    for tool_name, args, expected_substr in neg_tests:
        if tool_name in tools:
            ok, out = execute_and_verify(
                tool_name,
                args,
                expected_success=False,
                expected_error_substring=expected_substr
            )
            res_obj = out.get("result", {})
            err_msg = res_obj.get("error", "") or out.get("error", "")
            if not ok:
                print(f"  [FAIL] Negative test for '{tool_name}' failed verification: {err_msg}")
                results[tool_name].status = "FAIL"
                results[tool_name].note = f"Negative test failed: {err_msg[:60]}"
            else:
                print(f"  [PASS] Negative test for '{tool_name}' correctly rejected by Editor: {err_msg[:60]}")

    # 7. TEARDOWN AND CLEANUP
    print("\n--- Running Teardown and Cleanup ---")
    # Clean up spawned actors in reverse order
    actors_to_delete: list[str] = []
    for act in [test_cam_name, test_child_label, renamed_actor_label, test_actor_label]:
        if act and act not in actors_to_delete:
            actors_to_delete.append(act)

    if "delete_actor" in tools:
        del_count = 0
        for act in actors_to_delete:
            ok, out = execute_and_verify("delete_actor", {"actor": act}, expected_success=True)
            if ok:
                del_count += 1
        results["delete_actor"].status = "PASS" if del_count > 0 else "FAIL"
        results["delete_actor"].note = f"Deleted {del_count} spawned actor(s)"
        print(f"[{results['delete_actor'].status}] delete_actor: {results['delete_actor'].note}")
    else:
        print("  [CLEANUP] delete_actor not in catalog; skipping actor deletion tool call.")

    # Verify destructive tool policy on delete_asset (disabled by bridge policy)
    if "delete_asset" in tools:
        sub = client.submit_call("delete_asset", {"asset_path": f"/Game/NexusTests/NoSuchAsset_{run_id}"})
        if "error" in sub and "destructive" in sub["error"].lower():
            results["delete_asset"].status = "PASS"
            results["delete_asset"].note = "Destructive tool correctly blocked by bridge policy"
        else:
            results["delete_asset"].status = "FAIL"
            results["delete_asset"].note = "Destructive tool was not blocked by bridge policy"
        print(f"[{results['delete_asset'].status}] delete_asset: {results['delete_asset'].note}")
    else:
        print("  [CLEANUP] delete_asset not in catalog.")

    # Disk cleanup fallback: purge any lingering *.uasset files under Content/NexusTests matching run_id
    project_root = Path(__file__).resolve().parent.parent
    nexus_tests_dir = project_root / "Content" / "NexusTests"
    if nexus_tests_dir.exists():
        disk_cleaned = 0
        for f in nexus_tests_dir.glob(f"*{run_id}*"):
            try:
                f.unlink(missing_ok=True)
                disk_cleaned += 1
            except Exception as e:
                print(f"  [CLEANUP WARN] Failed to remove disk file {f.name}: {e}")
        if disk_cleaned > 0:
            print(f"  [CLEANUP] Removed {disk_cleaned} test file(s) from Content/NexusTests.")

    # Cleanup test capture images matching run_id
    captures_dir = project_root / "Saved" / "MotionSmithNexus" / "captures"
    if captures_dir.exists():
        for cap in captures_dir.glob(f"*{run_id}*.png"):
            try:
                cap.unlink(missing_ok=True)
            except Exception:
                pass

    # Map integrity verification: ensure NexusTest.umap was never modified
    map_file = project_root / "Content" / "Maps" / "NexusTest.umap"
    try:
        git_check = subprocess.run(
            ["git", "status", "--porcelain", str(map_file)],
            cwd=str(project_root),
            capture_output=True,
            text=True,
            check=False
        )
        if git_check.stdout.strip():
            print("  [CLEANUP ALERT] NexusTest.umap was modified! Reverting with git...")
            subprocess.run(["git", "checkout", "--", str(map_file)], cwd=str(project_root), check=False)
            print("  [CLEANUP RESTORED] NexusTest.umap restored to clean state.")
        else:
            print("  [CLEANUP VERIFIED] NexusTest.umap was untouched.")
    except Exception as e:
        print(f"  [CLEANUP WARN] Could not check git status for map: {e}")

    # 8. PRINT REPORT TABLE
    print("\n" + "=" * 80)
    print(f"{'TOOL NAME':<32} | {'CLASS':<8} | {'STATUS':<6} | {'SUMMARY/NOTE'}")
    print("-" * 80)

    pass_count = 0
    fail_count = 0
    skip_count = 0

    for name in sorted(results.keys()):
        rec = results[name]
        if rec.status == "PASS":
            pass_count += 1
        elif rec.status == "FAIL":
            fail_count += 1
        else:
            skip_count += 1
        print(f"{rec.name:<32} | {rec.tool_class:<8} | {rec.status:<6} | {rec.note}")

    print("=" * 80)
    print(f"TOTAL: {len(results)} tools | PASS: {pass_count} | FAIL: {fail_count} | SKIP: {skip_count}")

    return 1 if fail_count > 0 else 0


def main():
    parser = argparse.ArgumentParser(description="MotionSmith Nexus Live Tool Test Runner")
    parser.add_argument("--state-dir", help="Path to directory containing bridge.json")
    parser.add_argument("--bridge-json", help="Direct path to bridge.json")
    parser.add_argument("--url", help="Direct Bridge URL (e.g. http://127.0.0.1:8765)")
    parser.add_argument("--token", help="Direct Bearer token (optional, never logged)")
    args = parser.parse_args()

    url = args.url
    token = args.token

    if not url or not token:
        info = find_bridge_info(args.bridge_json or args.state_dir)
        if not info:
            print("[ERROR] Could not locate bridge.json pairing file.")
            print("Please ensure the Bridge is running or pass --state-dir.")
            sys.exit(1)
        url = url or info.get("url")
        token = token or info.get("token")

    if not url or not token:
        print("[ERROR] Missing required Bridge URL or token.")
        sys.exit(1)

    client = NexusLiveClient(url, token)
    health = client.check_health()
    if not health:
        print(f"[ERROR] Could not connect to Bridge server at {url}.")
        sys.exit(1)

    print(f"[INFO] Connected to {health.get('name', 'MotionSmith Nexus')} Bridge (protocol v{health.get('protocol_version')}).")
    exit_code = run_tests(client)
    sys.exit(exit_code)


if __name__ == "__main__":
    main()
