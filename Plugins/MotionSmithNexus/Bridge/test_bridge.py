"""Focused transport and orchestration tests. No LLM calls or user-account access."""
import http.client
import base64
import io
import json
import os
import shutil
from pathlib import Path
from types import SimpleNamespace
import sys
import subprocess
import struct
import tempfile
import threading
import time
import unittest
import zlib
from unittest.mock import patch

from connector import NexusRelayClient
from editor_channel import EditorToolQueue
from mcp_server import NexusMCPServer
from providers import account_environment, build_command, decode_event, run_cli, verify_account, connection_details, connection_error, codex_model_catalog, gemini_model_catalog, ensure_gemini_mcp, locate_executable, image_input, tool_metadata, gemini_server_name, gemini_mcp_authorized, authorize_gemini_mcp
from server import NexusServer, StateDirectoryLock, create_editor_token, editor_token_path, pairing_signature
from state import NexusState, CONTEXT_BUDGET_BYTES, context_size, trim_context
from task_files import capture_files, finish_files, restore_files, MAX_SNAPSHOT_BYTES
from captures import read_capture, image_attachments, tool_capture, MAX_IMAGE_BYTES

CONFIG = {
    "providers": [
        {"id": "codex", "transport": "codex"},
        {"id": "claude", "transport": "claude"},
        {"id": "gemini", "transport": "gemini"},
        {"id": "browser.custom", "transport": "relay"},
    ],
    "max_workers": 2,
}


class BridgeTests(unittest.TestCase):
    def capture_fixture(self, filename="viewport.png", width=2, height=1):
        def chunk(kind, value):
            return struct.pack(">I", len(value)) + kind + value + struct.pack(">I", zlib.crc32(kind + value))
        png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
        png += chunk(b"IDAT", zlib.compress(b"\x00\xff\x00\x00\xff\x00\xff\x00\xff")) + chunk(b"IEND", b"")
        path = Path(self.directory.name) / "captures" / filename
        path.parent.mkdir(exist_ok=True)
        path.write_bytes(png)
        return path, png

    def test_capture_reader_accepts_png_and_rejects_outside_paths_and_streams(self):
        path, png = self.capture_fixture()
        for reference in (path.name, str(path)):
            image = read_capture(self.directory.name, reference)
            self.assertEqual(base64.b64decode(image["data"]), png)
            self.assertEqual((image["width"], image["height"], image["mime_type"]), (2, 1, "image/png"))
        outside = Path(self.directory.name) / "outside.png"
        outside.write_bytes(png)
        invalid = [str(outside), "../outside.png", str(path.parent / ".." / "outside.png"),
                   str(path) + ":secret", "viewport.png:secret", "http://example.com/image.png",
                   "folder/viewport.png", "viewport.jpg", "\\\\server\\share\\viewport.png"]
        for reference in invalid:
            with self.subTest(reference=reference), self.assertRaises((OSError, ValueError)):
                read_capture(self.directory.name, reference)
        with self.assertRaises(ValueError):
            tool_capture(self.directory.name, {"filename": path.name, "file_path": str(outside)})

    def test_capture_reader_rejects_links_and_junction_attributes(self):
        path, png = self.capture_fixture()
        hardlink = path.with_name("hardlink.png")
        os.link(path, hardlink)
        with self.assertRaisesRegex(ValueError, "hard links"):
            read_capture(self.directory.name, hardlink.name)
        hardlink.unlink()
        with patch("captures.Path.lstat", return_value=SimpleNamespace(st_mode=0o100644, st_file_attributes=0x400)):
            with self.assertRaisesRegex(ValueError, "junctions"):
                read_capture(self.directory.name, path.name)
        link = path.with_name("link.png")
        try:
            link.symlink_to(path)
        except OSError:
            return  # Junction/reparse rejection is covered even without Windows symlink privilege.
        with self.assertRaisesRegex(ValueError, "links"):
            read_capture(self.directory.name, link.name)

    def test_capture_reader_rejects_corrupt_oversized_and_huge_dimension_pngs(self):
        path, png = self.capture_fixture()
        for bad in (b"not a PNG", png[:-1], png[:40] + b"x" + png[41:], png + b"trailing bytes"):
            path.write_bytes(bad)
            with self.assertRaises(ValueError):
                read_capture(self.directory.name, path.name)
        with path.open("wb") as stream:
            stream.seek(MAX_IMAGE_BYTES)
            stream.write(b"x")
        with self.assertRaisesRegex(ValueError, "5 MB"):
            read_capture(self.directory.name, path.name)
        self.capture_fixture(width=9000)
        with self.assertRaisesRegex(ValueError, "dimensions"):
            read_capture(self.directory.name, path.name)
        with self.assertRaisesRegex(ValueError, "four"):
            image_attachments({"attachments": [{"kind": "image", "path": "viewport.png"}] * 5}, self.directory.name)

    def test_image_provider_commands_and_claude_native_content_initial_and_resume(self):
        path, png = self.capture_fixture()
        job = {"mode": "read-only", "state_dir": self.directory.name,
               "context": {"attachments": [{"kind": "image", "path": path.name}]}}
        for session in ("", "existing-session"):
            codex = build_command({"transport": "codex"}, "codex.exe", job, session)
            self.assertEqual(codex[codex.index("--image") + 1], str(path))
            self.assertEqual(codex[-2:], ["--", "-"])
            claude = build_command({"transport": "claude"}, "claude.exe", job, session)
            self.assertEqual(claude[claude.index("--input-format") + 1], "stream-json")
            self.assertEqual("--resume" in claude, bool(session))
            self.assertNotIn("--dangerously-skip-permissions", claude)
        images = image_attachments(job["context"], self.directory.name)
        envelope = json.loads(image_input("Bu görüntüyü incele", images))
        self.assertEqual(envelope["type"], "user")
        self.assertEqual(envelope["message"]["role"], "user")
        content = envelope["message"]["content"]
        self.assertEqual(base64.b64decode(content[0]["source"]["data"]), png)
        self.assertEqual(content[0]["source"]["media_type"], "image/png")
        self.assertEqual(content[1], {"type": "text", "text": "Bu görüntüyü incele"})
        event = {"type": "tool_result", "data": {"content": [{"type": "image", "data": images[0]["data"]}]}}
        self.assertNotIn(images[0]["data"], json.dumps(tool_metadata(event)))

    def test_changed_preview_image_is_rejected_before_provider_process_starts(self):
        path, _ = self.capture_fixture()
        original = read_capture(self.directory.name, path.name)
        self.capture_fixture(width=1)
        job = {"prompt": "Inspect", "workspace": self.directory.name, "state_dir": self.directory.name,
               "mode": "read-only", "context": {"attachments": [{"kind": "image", "path": path.name, "sha256": original["sha256"]}]}}
        with patch("providers.subprocess.Popen") as process:
            with self.assertRaisesRegex(ValueError, "changed after it was attached"):
                run_cli({"transport": "codex"}, job, "", lambda *_: None, lambda: False)
            process.assert_not_called()

    def test_claude_image_stdin_reaches_real_child_without_llm(self):
        path, png = self.capture_fixture()
        child = Path(self.directory.name) / "image_cli.py"
        child.write_text("import json,sys\nmessage=json.loads(sys.stdin.read())\n"
                         "print(json.dumps({'type':'result','subtype':'success','result':json.dumps(message)}))\n", encoding="utf-8")
        job = {"prompt": "Inspect viewport", "workspace": self.directory.name, "state_dir": self.directory.name,
               "mode": "read-only", "deadline": time.time() + 5,
               "context": {"attachments": [{"kind": "image", "path": path.name}]}}
        events = []
        with patch("providers.locate_executable", return_value=sys.executable), patch("providers.verify_account"), \
             patch("providers.build_command", return_value=[sys.executable, str(child)]):
            run_cli({"transport": "claude"}, job, "", lambda kind, text: events.append((kind, text)), lambda: False)
        content = json.loads(events[0][1])["message"]["content"]
        self.assertEqual(base64.b64decode(content[0]["source"]["data"]), png)
        self.assertIn("Inspect viewport", content[1]["text"])

    def test_image_jobs_validate_before_queuing_and_keep_only_metadata(self):
        path, png = self.capture_fixture()
        request = self.request(["codex", "browser.custom"])
        request["context"] = {"attachments": [{"kind": "image", "path": path.name, "data": "discard"}]}
        with self.assertRaisesRegex(ValueError, "does not support capture images"):
            self.state.submit(request)
        self.assertFalse(self.state.jobs)
        request["providers"] = ["codex"]
        request["context"]["attachments"][0]["path"] = str(path.parent.parent / path.name)
        with self.assertRaises(ValueError):
            self.state.submit(request)
        self.assertFalse(self.state.jobs)
        request["context"]["attachments"][0]["path"] = path.name
        request["context"]["output_log"] = ["🙂" * 40000]
        self.release.set()
        identifier = self.state.submit(request)[0]["id"]
        self.wait_terminal(identifier)
        context = self.state.jobs[identifier]["context"]
        self.assertEqual(context["attachments"][0]["path"], path.name)
        self.assertNotIn("data", context["attachments"][0])
        self.assertNotIn(base64.b64encode(png).decode(), json.dumps(self.state.jobs[identifier]))
        self.assertLessEqual(context_size(context), CONTEXT_BUDGET_BYTES)

    def test_mcp_capture_tools_return_images_and_reject_external_paths(self):
        path, png = self.capture_fixture()
        (Path(self.directory.name) / "bridge.json").write_text("{}", encoding="utf-8")
        for tool in ("capture_viewport", "capture_sequence_frame"):
            for filename in (path.name, "../outside.png"):
                output = io.StringIO()
                mcp = NexusMCPServer(state_dir=self.directory.name, stdout=output)
                responses = [{"id": "capture-call"}, {"status": "completed", "result": {
                    "success": True, "data": {"filename": filename, "file_path": "../../../Project/Saved/MotionSmithNexus/captures/" + filename}}}]
                with patch("mcp_server.bridge_request", side_effect=responses):
                    mcp.handle_tools_call(1, {"name": tool, "arguments": {}})
                result = json.loads(output.getvalue())["result"]
                self.assertEqual(result["isError"], filename != path.name)
                if filename == path.name:
                    self.assertEqual(result["content"][1]["type"], "image")
                    self.assertEqual(base64.b64decode(result["content"][1]["data"]), png)

    def test_capture_http_reader_authentication_and_path_boundary(self):
        path, png = self.capture_fixture()
        server = NexusServer(("127.0.0.1", 0), self.state, "c" * 43)
        serving = threading.Thread(target=server.serve_forever, daemon=True)
        serving.start()
        def read(reference, authenticated=True):
            connection = http.client.HTTPConnection("127.0.0.1", server.server_port, timeout=3)
            headers = {"Content-Type": "application/json"}
            if authenticated:
                headers["Authorization"] = "Bearer " + server.token
            connection.request("POST", "/v1/captures/read", json.dumps({"path": reference}), headers)
            response = connection.getresponse()
            result = response.status, json.loads(response.read())
            connection.close()
            return result
        try:
            self.assertEqual(read(path.name, False)[0], 401)
            self.assertEqual(read(str(path.parent.parent / "outside.png"))[0], 400)
            code, image = read(path.name)
            self.assertEqual(code, 200)
            self.assertEqual(base64.b64decode(image["data"]), png)
        finally:
            server.shutdown(); server.server_close(); serving.join(timeout=2)

    def test_file_only_task_can_undo_and_editor_session_ownership_survives_call_pruning(self):
        source = Path(self.directory.name) / "code.py"
        source.write_bytes(b"original")
        def runner(*args):
            source.write_bytes(b"task edit")
            return ""
        self.state.runner = runner
        identifier = self.state.submit(self.request(["codex"], mode="workspace-write"))[0]["id"]
        self.wait_terminal(identifier)
        channel = self.state.editor_channel
        channel.register("editor", {"tools": [{"name": "write", "class": "write"}]})
        def describe():
            deadline = time.monotonic() + 2
            while time.monotonic() < deadline:
                call = channel.poll("editor")["call"]
                if call:
                    channel.reply(call["id"], "editor", call["lease"], {"success": True, "data": {
                        "transactions": [], "saved_packages": [], "undoable": False, "reason": "unknown task"}})
                    return
                time.sleep(0.01)
        worker = threading.Thread(target=describe)
        worker.start()
        description = self.state.describe_task(identifier)
        worker.join(timeout=2)
        self.assertTrue(description["undoable"], description["reason"])
        self.assertEqual(description["files"]["remaining"], 1)
        footer = self.state.get_conversation("chat")["tasks"][0]
        transcript = self.state.get_conversation("chat")["transcript"].splitlines()
        self.assertEqual(footer["id"], identifier)
        self.assertEqual(transcript[footer["line"]], "[codex] Turn completed")
        self.state.register_editor("editor", {"tools": [{"name": "write", "class": "write"}]})
        self.state.set_write_policy("editor", True)
        self.state.submit_editor("write", {}, identifier)
        self.assertEqual(self.state.jobs[identifier]["editor_session"], "editor")
        channel.calls.clear()  # Older call history may be pruned independently of jobs.
        channel.editor["seen"] = 0
        channel.register("new-editor", {"tools": []})
        description = self.state.describe_task(identifier)
        self.assertFalse(description["undoable"])
        self.assertIn("session changed", description["reason"])
        with self.assertRaisesRegex(ValueError, "session changed"):
            self.state.undo_task(identifier)

    def test_cancelled_writer_must_finish_before_task_undo(self):
        identifier = self.state.submit(self.request(["codex"], mode="workspace-write"))[0]["id"]
        self.assertTrue(self.started.wait(2))
        self.state.cancel(identifier)
        self.state.jobs[identifier]["execution_finished"] = False
        self.state.editor_channel.register("editor", {"tools": []})
        with self.assertRaisesRegex(ValueError, "Wait for the task"):
            self.state.undo_task(identifier)

    def test_task_undo_http_editor_only_restores_files_after_success_and_reports_later_edits(self):
        root = Path(self.directory.name)
        source, later = root / "code.py", root / "later.py"
        source.write_bytes(b"original")
        later.write_bytes(b"original later")
        def runner(*args):
            source.write_bytes(b"task edit")
            later.write_bytes(b"task later")
            return ""
        self.state.runner = runner
        identifier = self.state.submit(self.request(["codex"], mode="workspace-write"))[0]["id"]
        self.wait_terminal(identifier)
        later.write_bytes(b"user edit")
        channel = self.state.editor_channel
        channel.register("editor", {"tools": []})
        server = NexusServer(("127.0.0.1", 0), self.state, "c" * 43)
        serving = threading.Thread(target=server.serve_forever, daemon=True)
        serving.start()
        stopped = threading.Event()
        seen = []
        def editor():
            while not stopped.wait(0.01):
                call = channel.poll("editor")["call"]
                if call:
                    seen.append(call)
                    result = {"success": True, "data": {"transactions": [{"id": "tx"}],
                              "saved_packages": [], "undoable": True, "reason": ""}}
                    self.state.reply_editor(call["id"], "editor", call["lease"], result)
        worker = threading.Thread(target=editor, daemon=True)
        worker.start()
        def request(route, body=None, client=False):
            connection = http.client.HTTPConnection("127.0.0.1", server.server_port, timeout=3)
            headers = {"Authorization": "Bearer " + (server.token if client else server.editor_token), "Content-Type": "application/json"}
            connection.request("GET" if body is None else "POST", route, json.dumps(body) if body is not None else None, headers)
            response = connection.getresponse()
            result = response.status, json.loads(response.read())
            connection.close()
            return result
        route = "/v1/tasks/" + identifier
        try:
            self.assertEqual(request(route + "/undo", {}, client=True)[0], 403)
            self.assertEqual(request("/v1/editor/calls", {"tool": "undo_task", "arguments": {"task_id": identifier}}, client=True)[0], 400)
            code, description = request(route, client=True)
            self.assertEqual(code, 200)
            self.assertTrue(description["undoable"])
            self.assertEqual(description["files"]["remaining"], 2)
            self.assertEqual(len(description["editor"]["transactions"]), 1)
            self.assertEqual(source.read_bytes(), b"task edit")  # Describing never restores files.
            code, operation = request(route + "/undo", {})
            self.assertEqual(code, 200)
            deadline = time.monotonic() + 2
            while time.monotonic() < deadline:
                call = request("/v1/editor/calls/" + operation["id"])[1]
                if call["status"] in {"completed", "failed"}:
                    break
                time.sleep(0.01)
            self.assertEqual(call["status"], "completed")
            files = call["result"]["data"]["files"]
            self.assertEqual(files["restored"], ["code.py"])
            self.assertEqual(files["skipped"], [{"path": "later.py", "reason": "File changed after this task"}])
            self.assertEqual(source.read_bytes(), b"original")
            self.assertEqual(later.read_bytes(), b"user edit")
            self.assertEqual(request(route + "/undo", {})[1]["id"], operation["id"])
            self.assertEqual([c["kind"] for c in seen], ["describe_task", "undo_task"])
            self.assertTrue(all(c["task_id"] == identifier for c in seen))
            self.assertTrue(all("tool" not in c for c in seen))
        finally:
            stopped.set(); worker.join(timeout=2)
            server.shutdown(); server.server_close(); serving.join(timeout=2)

    def test_task_undo_rejection_never_restores_files_and_blocks_overlapping_writes(self):
        source = Path(self.directory.name) / "code.py"
        source.write_bytes(b"original")
        def runner(*args):
            source.write_bytes(b"task edit")
            return ""
        self.state.runner = runner
        identifier = self.state.submit(self.request(["codex"], mode="workspace-write"))[0]["id"]
        self.wait_terminal(identifier)
        channel = self.state.editor_channel
        channel.register("editor", {"tools": [{"name": "write", "class": "write"}]})
        operation = self.state.undo_task(identifier)
        with self.assertRaisesRegex(ValueError, "undo is in progress"):
            self.state.submit(self.request(["codex"], conversation="overlap", mode="workspace-write"))
        with self.assertRaisesRegex(ValueError, "undo is in progress"):
            channel.submit("write", {})
        with self.assertRaises(ValueError):
            self.state.clear_all_conversations()
        call = channel.poll("editor")["call"]
        self.state.reply_editor(call["id"], "editor", call["lease"], {"success": False, "error": "Later edits exist", "data": {}})
        self.assertEqual(self.state.get_editor_call(operation["id"])["status"], "failed")
        self.assertEqual(source.read_bytes(), b"task edit")
        self.assertNotIn("undo_result", self.state.jobs[identifier])
        waiting = channel.submit("write", {}, identifier)
        with self.assertRaisesRegex(ValueError, "pending Editor writes"):
            self.state.undo_task(identifier)
        channel.reject(waiting["id"])
        pending = self.state.submit(self.request(["browser.custom"], conversation="active"))[0]["id"]
        with self.assertRaisesRegex(ValueError, "Wait for the task"):
            self.state.undo_task(pending)

    def test_task_undo_is_never_redelivered_or_automatically_finished_after_restart(self):
        channel = self.state.editor_channel
        channel.register("editor", {"tools": []})
        operation = channel.submit_task("undo_task", "job-42")
        call = channel.poll("editor")["call"]
        self.assertEqual(call["kind"], "undo_task")
        self.assertIsNone(channel.poll("editor")["call"])
        self.assertEqual(channel.get(operation["id"])["status"], "failed")
        self.assertTrue(channel.recoveries()[0]["recovery_pending"])
        reloaded = EditorToolQueue(directory=self.directory.name)
        reloaded.register("new-editor", {"tools": []})
        self.assertIsNone(reloaded.poll("new-editor")["call"])
        with self.assertRaisesRegex(ValueError, "Invalid task request"):
            reloaded.submit_task("undo_task", "../other")

    def test_completed_editor_undo_without_file_receipt_is_read_only_after_crash(self):
        source = Path(self.directory.name) / "code.py"
        source.write_bytes(b"original")
        def runner(*args):
            source.write_bytes(b"task edit")
            return ""
        self.state.runner = runner
        identifier = self.state.submit(self.request(["codex"], mode="workspace-write"))[0]["id"]
        self.wait_terminal(identifier)
        channel = self.state.editor_channel
        channel.register("editor", {"tools": []})
        self.state.undo_task(identifier)
        call = channel.poll("editor")["call"]
        # Crash window: Editor receipt saved but the authorized file restore never ran.
        channel.reply(call["id"], "editor", call["lease"], {"success": True, "data": {}})
        self.assertEqual(self.state.get_editor_call(call["id"])["status"], "failed")
        self.assertEqual(source.read_bytes(), b"task edit")
        self.assertNotIn("undo_result", self.state.jobs[identifier])

    def test_clear_all_removes_recovery_prompt_and_call_arguments(self):
        identifier = self.state.submit(self.request(["browser.custom"]))[0]["id"]
        self.state.jobs[identifier].update(status="failed", recovery_pending=True, prompt="PRIVATE_PROMPT")
        self.state.editor_channel.register("editor", {"tools": [{"name": "write", "class": "write"}]})
        self.state.editor_channel.submit("write", {"text": "PRIVATE_PROMPT"})
        self.state.editor_channel.interrupt()
        self.state.clear_all_conversations()
        self.assertEqual(self.state.list_recovery()["items"], [])
        self.assertEqual(self.state.jobs, {})
        for path in Path(self.directory.name).glob("*.json"):
            self.assertNotIn("PRIVATE_PROMPT", path.read_text())

    def test_close_purges_jobs_conversations_sessions_and_call_journal(self):
        identifier = self.state.submit(self.request(["browser.custom"]))[0]["id"]
        self.state.close()
        self.state = NexusState(CONFIG, self.directory.name, runner=lambda *args: self.fail("Unexpected execution"))
        self.assertEqual(self.state.list_conversations(), [])
        self.assertEqual(self.state.jobs, {})
        self.assertEqual(self.state.sessions, {})
        self.assertEqual(self.state.list_recovery()["items"], [])

    def test_pending_writes_are_purged_at_bridge_restart_and_never_replayed(self):
        catalog = {"tools": [{"name": "write", "class": "write"}]}
        queue = self.state.editor_channel
        queue.register("old-editor", catalog)
        waiting = queue.submit("write", {}, "old-job")
        claimed = queue.submit("write", {}, "old-job")
        queue.approve(claimed["id"])
        self.assertEqual(queue.poll("old-editor")["call"]["id"], claimed["id"])
        self.state.close()
        self.state = NexusState(CONFIG, self.directory.name)
        queue = self.state.editor_channel
        queue.register("new-editor", catalog)
        self.assertIsNone(queue.poll("new-editor")["call"])
        self.assertEqual(queue.list_approvals()["approvals"], [])
        self.assertEqual(self.state.list_recovery()["items"], [])

    def test_task_id_in_provider_mcp_arguments_for_new_and_resumed_jobs(self):
        for transport in ("codex", "claude"):
            for session in ("", "existing-session"):
                job = {"id": "job-42", "mode": "workspace-write", "editor_tools": ["get_selection"], "state_dir": self.directory.name}
                args = build_command({"transport": transport}, transport + ".exe", job, session)
                if transport == "codex":
                    mcp = json.loads(next(a.split("=", 1)[1] for a in args if a.startswith("mcp_servers.nexus.args=")))
                else:
                    mcp = json.loads(args[args.index("--mcp-config") + 1])["mcpServers"]["nexus"]["args"]
                self.assertEqual(mcp[mcp.index("--task-id") + 1], "job-42")

    def test_mcp_cli_accepts_task_id(self):
        result = subprocess.run([sys.executable, str(Path(__file__).with_name("mcp_server.py")), "--task-id", "job-42"],
            input=json.dumps({"jsonrpc": "2.0", "id": 1, "method": "ping"}) + "\n", capture_output=True, text=True, timeout=5)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(json.loads(result.stdout), {"jsonrpc": "2.0", "id": 1, "result": {}})

    def test_task_id_default_preview_and_invalid_ids(self):
        queue = self.state.editor_channel
        queue.register("editor", {"tools": [{"name": "write", "class": "write", "supports_preview": True, "input_schema": {}}]})
        call = queue.submit("write", {}, "job-42")
        preview = queue.poll("editor")["call"]
        self.assertEqual(preview["task_id"], "job-42")
        queue.reply(call["id"], "editor", preview["lease"], {"success": True})
        queue.approve(call["id"])
        self.assertEqual(queue.poll("editor")["call"]["task_id"], "job-42")
        queue.reply(call["id"], "editor", queue.calls[call["id"]]["lease"], {"success": True})
        plain = queue.submit("write", {})
        self.assertEqual(queue.get(plain["id"])["task_id"], "")
        for bad in (None, 123, "../outside", "a/b", "x" * 129):
            with self.assertRaises(ValueError):
                queue.submit("write", {}, bad)

    def test_file_snapshot_without_git_restores_changes_and_skips_later_user_edits(self):
        workspace = Path(self.directory.name) / "workspace"
        files = {"Source/main.cpp": b"original\r\n", "Config/settings.ini": b"[Original]\n",
                 "Plugins/Test/Source/tool.py": b"print('old')\n", "script.py": b"root script\n"}
        for name, data in files.items():
            path = workspace / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
        binary = workspace / "Source/ignored.bin"
        binary.write_bytes(b"\x00binary")
        excluded = workspace / "Saved/private.py"
        excluded.parent.mkdir()
        excluded.write_text("do not snapshot")
        snapshot = capture_files(workspace, self.directory.name, "task-copy")
        self.assertTrue(snapshot["available"], snapshot["reason"])
        self.assertEqual(set(snapshot["files"]), set(files))
        (workspace / "Source/main.cpp").write_bytes(b"job edit")
        (workspace / "Config/settings.ini").unlink()
        (workspace / "Plugins/Test/Source/tool.py").write_bytes(b"job tool")
        created = workspace / "Source/new.py"
        created.write_bytes(b"created by job")
        finish_files(snapshot)
        self.assertEqual(len(snapshot["changes"]), 4)
        (workspace / "Plugins/Test/Source/tool.py").write_bytes(b"later user edit")
        result = restore_files(snapshot)
        self.assertEqual(set(result["restored"]), {"Source/main.cpp", "Config/settings.ini", "Source/new.py"})
        self.assertEqual(result["skipped"][0]["path"], "Plugins/Test/Source/tool.py")
        self.assertEqual((workspace / "Source/main.cpp").read_bytes(), files["Source/main.cpp"])
        self.assertEqual((workspace / "Config/settings.ini").read_bytes(), files["Config/settings.ini"])
        self.assertEqual((workspace / "Plugins/Test/Source/tool.py").read_bytes(), b"later user edit")
        self.assertFalse(created.exists())
        self.assertEqual(restore_files(snapshot)["restored"], [])

    def test_git_snapshot_preserves_dirty_tree_index_and_untracked_before_images(self):
        workspace = Path(self.directory.name) / "git-workspace"
        workspace.mkdir()
        def git(*args):
            return subprocess.check_output(["git", "-C", str(workspace), *args], stderr=subprocess.DEVNULL)
        git("init", "-q")
        git("config", "user.name", "Nexus tests")
        git("config", "user.email", "tests@nexus.invalid")
        git("config", "core.autocrlf", "false")
        (workspace / ".gitignore").write_text("Saved/\n")
        (workspace / "tracked.py").write_bytes(b"committed\n")
        git("add", ".")
        git("commit", "-qm", "fixture")
        (workspace / "tracked.py").write_bytes(b"preexisting dirty\r\n")
        git("add", "tracked.py")
        (workspace / "untracked.py").write_bytes(b"user untracked\r\n")
        status, index = git("status", "--porcelain", "-z"), git("diff", "--cached", "--binary")
        snapshot = capture_files(workspace, workspace / "Saved/MotionSmithNexus", "task-git")
        self.assertTrue(snapshot["available"], snapshot["reason"])
        self.assertEqual(snapshot["kind"], "git")
        self.assertEqual(snapshot["git_head"], git("rev-parse", "HEAD").decode().strip())
        self.assertTrue(snapshot["git_stash"])
        git("cat-file", "-e", snapshot["git_stash"] + "^{commit}")
        self.assertEqual(git("status", "--porcelain", "-z"), status)
        self.assertEqual(git("diff", "--cached", "--binary"), index)
        (workspace / "tracked.py").write_bytes(b"job tracked")
        (workspace / "untracked.py").write_bytes(b"job untracked")
        (workspace / "new.py").write_bytes(b"job created")
        finish_files(snapshot)
        result = restore_files(snapshot)
        self.assertEqual(set(result["restored"]), {"tracked.py", "untracked.py", "new.py"})
        self.assertEqual((workspace / "tracked.py").read_bytes(), b"preexisting dirty\r\n")
        self.assertEqual((workspace / "untracked.py").read_bytes(), b"user untracked\r\n")
        self.assertFalse((workspace / "new.py").exists())
        self.assertEqual(git("diff", "--cached", "--binary"), index)

    def test_git_snapshot_ignores_large_tracked_assets_and_binary_files(self):
        workspace = Path(self.directory.name) / "git-workspace"
        workspace.mkdir()
        def git(*args):
            return subprocess.check_output(["git", "-C", str(workspace), *args], stderr=subprocess.DEVNULL)
        git("init", "-q")
        git("config", "user.name", "Nexus tests")
        git("config", "user.email", "tests@nexus.invalid")
        git("config", "core.autocrlf", "false")
        (workspace / ".gitignore").write_text("Saved/\n")
        (workspace / "Content").mkdir()
        asset = workspace / "Content/Large.uasset"
        with asset.open("wb") as stream:
            stream.seek(MAX_SNAPSHOT_BYTES)
            stream.write(b"\x00")
        (workspace / "Content/excluded.py").write_bytes(b"Content must not enter file snapshots")
        (workspace / "Source").mkdir()
        source = workspace / "Source/main.cpp"
        source.write_bytes(b"original\r\n")
        (workspace / "Source/binary.dat").write_bytes(b"\x00binary")
        (workspace / "Source/asset.umap").write_bytes(b"not a source file")
        git("add", ".")
        git("commit", "-qm", "fixture")
        source.write_bytes(b"before job\r\n")
        status = git("status", "--porcelain", "-z")
        snapshot = capture_files(workspace, workspace / "Saved/MotionSmithNexus", "task-assets")
        self.assertTrue(snapshot["available"], snapshot["reason"])
        self.assertEqual(snapshot["kind"], "git")
        self.assertEqual(set(snapshot["files"]), {"Source/main.cpp"})
        self.assertEqual(snapshot["bytes"], len(b"before job\r\n"))
        self.assertEqual(git("status", "--porcelain", "-z"), status)
        self.assertFalse((Path(snapshot["backup_dir"]) / "Content").exists())
        source.write_bytes(b"job edit")
        finish_files(snapshot)
        self.assertEqual([change["path"] for change in snapshot["changes"]], ["Source/main.cpp"])
        self.assertEqual(restore_files(snapshot)["restored"], ["Source/main.cpp"])
        self.assertEqual(source.read_bytes(), b"before job\r\n")
        self.assertEqual(asset.stat().st_size, MAX_SNAPSHOT_BYTES + 1)

    def test_snapshot_budget_and_unsafe_paths_cannot_restore(self):
        workspace = Path(self.directory.name) / "workspace"
        workspace.mkdir()
        (workspace / "code.py").write_bytes(b"large file")
        too_large = capture_files(workspace, self.directory.name, "task-budget", max_bytes=3)
        self.assertFalse(too_large["available"])
        self.assertIn("budget", restore_files(finish_files(too_large))["error"])
        snapshot = capture_files(workspace, self.directory.name, "task-safe")
        (workspace / "code.py").write_bytes(b"job edit")
        finish_files(snapshot)
        outside = Path(self.directory.name) / "outside.py"
        outside.write_bytes(b"user file")
        snapshot["changes"].append({"path": "../outside.py", "before_hash": None, "after_hash": None})
        result = restore_files(snapshot)
        self.assertEqual(result["skipped"][0]["path"], "../outside.py")
        self.assertEqual(outside.read_bytes(), b"user file")

    def test_write_job_file_changes_are_captured_before_runner_and_persisted_at_finish(self):
        source = Path(self.directory.name) / "code.py"
        source.write_bytes(b"original")
        observed = []
        def runner(provider, job, session, emit, cancelled):
            observed.append(job["file_snapshot"]["finished"])
            source.write_bytes(b"job edit")
            return "session"
        self.state.runner = runner
        identifier = self.state.submit(self.request(["codex"], mode="workspace-write"))[0]["id"]
        deadline = time.time() + 5
        while self.state.get_job(identifier)["status"] not in {"completed", "failed"} and time.time() < deadline:
            time.sleep(0.01)
        job = self.state.get_job(identifier)
        self.assertEqual(job["status"], "completed")
        self.assertEqual(observed, [False])
        self.assertTrue(job["file_snapshot"]["finished"])
        self.assertEqual(job["changed_files"][0]["path"], "code.py")
        stored = json.loads((Path(self.directory.name) / "jobs.json").read_text(encoding="utf-8"))[identifier]
        self.assertEqual(restore_files(stored["file_snapshot"])["restored"], ["code.py"])
        self.assertEqual(source.read_bytes(), b"original")

    def test_read_only_jobs_never_snapshot_workspace_files(self):
        self.release.set()
        with patch("state.capture_files") as capture:
            identifier = self.state.submit(self.request(["codex"]))[0]["id"]
            self.state.pool.shutdown(wait=True)
            self.assertEqual(self.state.get_job(identifier)["status"], "completed")
            capture.assert_not_called()

    def test_failed_write_job_retains_file_snapshot_and_can_restore_its_partial_edit(self):
        source = Path(self.directory.name) / "code.py"
        source.write_bytes(b"original")
        def runner(provider, job, session, emit, cancelled):
            source.write_bytes(b"partial job edit")
            raise RuntimeError("provider failed")
        self.state.runner = runner
        identifier = self.state.submit(self.request(["codex"], mode="workspace-write"))[0]["id"]
        deadline = time.time() + 5
        while self.state.get_job(identifier)["status"] not in {"completed", "failed"} and time.time() < deadline:
            time.sleep(0.01)
        job = self.state.get_job(identifier)
        self.assertEqual(job["status"], "failed")
        self.assertTrue(job["file_snapshot"]["finished"])
        self.assertEqual(job["changed_files"][0]["path"], "code.py")
        self.assertEqual(restore_files(self.state.jobs[identifier]["file_snapshot"])["restored"], ["code.py"])
        self.assertEqual(source.read_bytes(), b"original")
    def test_editor_pairing_signature_detects_workspace_endpoint_tampering(self):
        endpoint = {"protocol_version": 1, "auth_version": 2, "editor_auth": "memory", "url": "http://127.0.0.1:12345", "token": "c" * 43}
        signature = pairing_signature(endpoint, "e" * 64)
        self.assertEqual(len(signature), 64)
        for key, value in (("url", "http://127.0.0.1:12346"), ("token", "x" * 43), ("editor_auth", "local-user"), ("auth_version", 1)):
            self.assertNotEqual(pairing_signature({**endpoint, key: value}, "e" * 64), signature)
        self.assertNotEqual(pairing_signature(endpoint, "wrong-key"), signature)

    def test_client_cannot_approve_reject_impersonate_editor_or_shutdown(self):
        client_token, editor_token = "c" * 43, "e" * 43
        server = NexusServer(("127.0.0.1", 0), self.state, client_token, editor_token)
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        def post(route, body, token):
            connection = http.client.HTTPConnection("127.0.0.1", server.server_port, timeout=2)
            try:
                connection.request("POST", route, json.dumps(body), {
                    "Authorization": "Bearer " + token, "Content-Type": "application/json"})
                response = connection.getresponse()
                return response.status, json.loads(response.read())
            finally:
                connection.close()
        try:
            catalog = {"tools": [{"name": "write", "class": "write", "description": "write", "input_schema": {"type": "object"}}]}
            privileged = [("/v1/editor/catalog", {"editor_id": "editor", "catalog": catalog}),
                ("/v1/editor/poll", {"editor_id": "editor"}),
                ("/v1/editor/reply", {}), ("/v1/editor/calls/unknown/approve", {}),
                ("/v1/editor/calls/unknown/reject", {}), ("/v1/shutdown", {}), ("/v1/tasks/job-42/undo", {}),
                ("/v1/recovery/job:unknown/rerun", {}), ("/v1/recovery/job:unknown/dismiss", {})]
            for route, body in privileged:
                self.assertEqual(post(route, body, client_token)[0], 403, route)
            self.assertFalse(self.state.editor_channel.is_connected())
            self.assertEqual(post("/v1/tasks/job-42/undo", {}, editor_token)[0], 404)  # B2 remains deferred.
            self.assertEqual(post(*privileged[0], editor_token)[0], 200)
            self.state.set_write_policy("editor", True)
            call = post("/v1/editor/calls", {"tool": "write", "arguments": {}}, client_token)[1]
            self.assertEqual(call["status"], "waiting_approval")
            self.assertEqual(post("/v1/editor/calls/" + call["id"] + "/approve", {}, client_token)[0], 403)
            self.assertIsNone(post("/v1/editor/poll", {"editor_id": "editor"}, editor_token)[1]["call"])
            self.assertEqual(post("/v1/editor/calls/" + call["id"] + "/approve", {}, editor_token)[0], 200)
            claimed = post("/v1/editor/poll", {"editor_id": "editor"}, editor_token)[1]["call"]
            reply = {"id": call["id"], "editor_id": "editor", "lease": claimed["lease"], "result": {"success": True}}
            self.assertEqual(post("/v1/editor/reply", reply, client_token)[0], 403)
            self.assertEqual(post("/v1/editor/reply", reply, editor_token)[0], 200)
            rejected = post("/v1/editor/calls", {"tool": "write", "arguments": {}}, client_token)[1]
            self.assertEqual(post("/v1/editor/calls/" + rejected["id"] + "/reject", {}, editor_token)[0], 200)
            self.assertEqual(post("/v1/shutdown", {}, editor_token)[0], 200)
            thread.join(timeout=2)
            self.assertFalse(thread.is_alive())
        finally:
            server.shutdown()
            server.server_close()
            thread.join(timeout=2)

    def test_editor_credentials_are_memory_only_or_outside_workspace_and_scrubbed(self):
        state_dir = Path(self.directory.name) / "project/Saved/MotionSmithNexus"
        state_dir.mkdir(parents=True)
        local = Path(self.directory.name) / "local"
        with patch.dict(os.environ, {"LOCALAPPDATA": str(local), "NEXUS_EDITOR_TOKEN": "e" * 43}):
            token, source = create_editor_token(state_dir)
            self.assertEqual((token, source), ("e" * 43, "memory"))
            self.assertNotIn("NEXUS_EDITOR_TOKEN", os.environ)
            self.assertFalse(editor_token_path(state_dir).exists())
            token, source = create_editor_token(state_dir)
            path = editor_token_path(state_dir)
            self.assertEqual(source, "local-user")
            self.assertFalse(path.is_relative_to(state_dir.parent.parent))
            self.assertEqual(path.read_text(encoding="utf-8"), token)
            self.assertFalse(any(state_dir.iterdir()))
        self.assertNotIn("NEXUS_EDITOR_TOKEN", account_environment({"NEXUS_EDITOR_TOKEN": "secret"}))
        self.assertNotIn("nexus_editor_token", account_environment({"nexus_editor_token": "secret"}))

    def test_gemini_native_requires_explicit_project_mcp_setup(self):
        details = {"available": True, "installed": True, "version": "test", "account_kind": "google", "last_error": "", "status": "ready"}
        with patch("state.connection_details", return_value=details):
            descriptor = next(p for p in self.state.descriptors() if p["id"] == "gemini")
        self.assertTrue(descriptor["can_write"])
        self.assertFalse(descriptor["available"])
        for mode in ("read-only", "workspace-write"):
            with self.assertRaisesRegex(ValueError, "Nexus MCP permission has not been configured"):
                self.state.submit(self.request(["gemini"], mode=mode))
        self.assertEqual(self.state.jobs, {})

    def test_gemini_authorization_preserves_settings_and_scopes_permission_to_project(self):
        settings = Path(self.directory.name) / "settings.json"
        original = b'{"theme":"keep","permissions":{"allow":["command(git)"],"deny":["write_file(private/)"],"ask":["command(*)"]}}'
        settings.write_bytes(original)
        self.assertFalse(gemini_mcp_authorized(self.directory.name, settings))
        self.assertTrue(authorize_gemini_mcp(self.directory.name, settings))
        data = json.loads(settings.read_text(encoding="utf-8"))
        self.assertEqual(data["theme"], "keep")
        self.assertEqual(data["permissions"]["deny"], ["write_file(private/)"])
        self.assertEqual(data["permissions"]["ask"], ["command(*)"])
        self.assertEqual(data["permissions"]["allow"], ["command(git)", "mcp(" + gemini_server_name(self.directory.name) + "/*)"])
        self.assertEqual(settings.with_name("settings.json.nexus-backup").read_bytes(), original)
        self.assertTrue(gemini_mcp_authorized(self.directory.name, settings))
        self.assertFalse(gemini_mcp_authorized(str(Path(self.directory.name) / "other-project"), settings))
        self.assertFalse(authorize_gemini_mcp(self.directory.name, settings))
        settings.write_bytes(b'{broken')
        with self.assertRaisesRegex(ValueError, "file left unchanged"):
            authorize_gemini_mcp(self.directory.name, settings)
        self.assertEqual(settings.read_bytes(), b'{broken')

    def test_gemini_read_and_write_sessions_have_distinct_cli_contexts(self):
        with patch("state.gemini_mcp_authorized", return_value=True):
            read = self.state.submit(self.request(["gemini"], mode="read-only"))[0]["id"]
            write = self.state.submit(self.request(["gemini"], mode="workspace-write"))[0]["id"]
        self.assertNotEqual(self.state.jobs[read]["session_key"], self.state.jobs[write]["session_key"])

    def test_gemini_mcp_invalid_config_is_preserved_and_default_never_writes_global(self):
        base = Path(self.directory.name) / "isolated"
        config = base / "config/mcp_config.json"
        config.parent.mkdir(parents=True)
        for original in (b'{ // user comments\n "mcpServers": {} }', b'[]', b'{"mcpServers":[]}'):
            config.write_bytes(original)
            with self.assertRaisesRegex(ValueError, "file left unchanged"):
                ensure_gemini_mcp(["mcp_server.py"], config_dir=base)
            self.assertEqual(config.read_bytes(), original)
            self.assertFalse(config.with_name(config.name + ".nexus-backup").exists())
        with patch("providers.Path.home") as home:
            with self.assertRaisesRegex(RuntimeError, "global Gemini configuration is disabled"):
                ensure_gemini_mcp(["mcp_server.py"])
            home.assert_not_called()

    def test_gemini_mcp_preserves_other_servers_and_first_backup_with_atomic_replace(self):
        base = Path(self.directory.name) / "isolated"
        config = base / "config/mcp_config.json"
        config.parent.mkdir(parents=True)
        original = b'{"setting":42,"mcpServers":{"other":{"command":"keep.exe"}}}'
        config.write_bytes(original)
        with patch("providers.os.replace", wraps=os.replace) as replace:
            ensure_gemini_mcp(["mcp_server.py"], config_dir=base)
            replace.assert_called_once()
        data = json.loads(config.read_text(encoding="utf-8"))
        self.assertEqual(data["setting"], 42)
        self.assertEqual(data["mcpServers"]["other"], {"command": "keep.exe"})
        self.assertEqual(config.with_name(config.name + ".nexus-backup").read_bytes(), original)
        ensure_gemini_mcp(["updated.py"], config_dir=base)
        self.assertEqual(config.with_name(config.name + ".nexus-backup").read_bytes(), original)
        saved = config.read_bytes()
        with patch("providers.os.replace", side_effect=OSError("write failed")):
            with self.assertRaises(OSError):
                ensure_gemini_mcp(["failed.py"], config_dir=base)
        self.assertEqual(config.read_bytes(), saved)
        self.assertFalse(config.with_suffix(".json.tmp").exists())

    def test_context_budget_keeps_unicode_references_and_does_not_mutate_input(self):
        attachment = {"kind": "asset", "label": "Küp", "path": "/Game/Props/Küp.Küp"}
        context = {"attachments": [attachment], "output_log": [{"message": "錯誤🙂" * 20000}]}
        result = trim_context(context)
        self.assertLessEqual(context_size(result), CONTEXT_BUDGET_BYTES)
        self.assertEqual(result["attachments"], [attachment])
        self.assertTrue(result["_context_budget"]["truncated"])
        self.assertEqual(result["_context_budget"]["original_bytes"], context_size(context))
        self.assertEqual(len(context["output_log"]), 1)
        self.assertEqual(trim_context(result), result)

    def test_context_budget_exact_boundary_and_oversized_field(self):
        context = {"note": "x" * (CONTEXT_BUDGET_BYTES - context_size({"note": ""}))}
        self.assertEqual(context_size(context), CONTEXT_BUDGET_BYTES)
        self.assertEqual(trim_context(context), context)
        context["note"] += "x"
        result = trim_context(context)
        self.assertNotIn("note", result)
        self.assertLessEqual(context_size(result), CONTEXT_BUDGET_BYTES)
        with self.assertRaises(ValueError):
            trim_context([])

    def test_context_budget_omits_whole_attachments_when_references_exceed_budget(self):
        refs = [{"kind": "actor", "path": "/Game/Map.Map:PersistentLevel.Actor" + str(i)} for i in range(1200)]
        result = trim_context({"attachments": refs})
        self.assertLessEqual(context_size(result), CONTEXT_BUDGET_BYTES)
        self.assertGreater(len(result["attachments"]), 0)
        self.assertEqual(result["attachments"], refs[:len(result["attachments"])])
        self.assertEqual(result["_context_budget"]["omitted_items"], len(refs) - len(result["attachments"]))

    def test_http_context_reaches_fake_native_runner_and_local_relay_with_budget(self):
        received = []
        self.state.runner = lambda provider, job, session, emit, cancelled: received.append(job["context"]) or "session"
        attachment = {"kind": "asset", "path": "/Engine/BasicShapes/Cube.Cube", "label": "Cube"}
        request = self.request(["codex", "browser.custom"])
        request["context"] = {"attachments": [attachment], "output_log": ["🙂" * 40000]}
        # Isolated loopback server: fake runner and local test consumer, no external provider.
        token = "b" * 43
        server = NexusServer(("127.0.0.1", 0), self.state, token)
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            connection = http.client.HTTPConnection("127.0.0.1", server.server_port, timeout=5)
            try:
                connection.request("POST", "/v1/jobs", json.dumps(request, ensure_ascii=False).encode("utf-8"),
                    {"Authorization": "Bearer " + token, "Content-Type": "application/json"})
                response = connection.getresponse()
                self.assertEqual(response.status, 200)
                self.assertEqual(len(json.loads(response.read())["jobs"]), 2)
            finally:
                connection.close()
        finally:
            server.shutdown()
            server.server_close()
            thread.join()
        deadline = time.time() + 5
        while not received and time.time() < deadline:
            time.sleep(0.01)
        self.assertEqual(len(received), 1)
        relay = self.state.claim("browser.custom", "budget-test")
        self.assertEqual(relay["context"], received[0])
        self.assertEqual(received[0]["attachments"], [attachment])
        self.assertLessEqual(context_size(received[0]), CONTEXT_BUDGET_BYTES)
        self.assertTrue(received[0]["_context_budget"]["truncated"])

    def test_native_write_requires_editor_allow_edits_connection_and_project_root(self):
        server = NexusServer(("127.0.0.1", 0), self.state, "client", "editor-secret")
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        def post(route, body, token):
            connection = http.client.HTTPConnection("127.0.0.1", server.server_port, timeout=3)
            connection.request("POST", route, json.dumps(body), {"Authorization": "Bearer " + token, "Content-Type": "application/json"})
            response = connection.getresponse()
            result = response.status, json.loads(response.read())
            connection.close()
            return result
        try:
            request = self.request(["codex"], mode="workspace-write")
            self.assertEqual(post("/v1/jobs", request, "client")[0], 403)
            self.assertEqual(post("/v1/conversations/clear_all", {}, "client")[0], 403)
            self.assertEqual(post("/v1/jobs", request, server.relay_token)[0], 403)
            self.assertEqual(post("/v1/jobs", request, "editor-secret")[0], 403)
            self.assertEqual(post("/v1/editor/catalog", {"editor_id": "editor", "catalog": {"tools": []}}, "editor-secret")[0], 200)
            self.assertEqual(post("/v1/jobs", {**request, "allow_edits": False}, "editor-secret")[0], 403)
            request["editor_id"] = "editor"
            self.assertEqual(post("/v1/jobs", {**request, "editor_id": None}, "editor-secret")[0], 403)
            # A forged request flag cannot enable the session's independently stored policy.
            self.assertEqual(post("/v1/jobs", request, "editor-secret")[0], 403)
            permission = {"editor_id": "editor", "allow_edits": True}
            self.assertEqual(post("/v1/editor/session/permissions", permission, "client")[0], 403)
            self.assertEqual(post("/v1/editor/session/permissions", {**permission, "editor_id": "other"}, "editor-secret")[0], 403)
            self.assertEqual(post("/v1/editor/session/permissions", permission, "editor-secret")[0], 200)
            outside = str(Path(self.directory.name).anchor)
            self.assertEqual(post("/v1/jobs", {**request, "workspace": outside}, "editor-secret")[0], 403)
            self.assertEqual(post("/v1/jobs", request, "editor-secret")[0], 200)
            self.assertTrue(self.started.wait(2))
            self.assertEqual(post("/v1/editor/session/end", {"editor_id": "other-editor"}, "editor-secret")[0], 403)
            self.assertTrue(self.state.jobs)
            self.assertEqual(post("/v1/editor/session/end", {"editor_id": "editor"}, "editor-secret")[0], 200)
            self.assertTrue(self.state.session_end_event.wait(2))
            self.assertEqual(self.state.jobs, {})
        finally:
            server.shutdown()
            server.server_close()
            thread.join(timeout=2)

    def test_relay_token_cannot_read_history_logs_or_invoke_editor(self):
        server = NexusServer(("127.0.0.1", 0), self.state, "client", "editor-secret")
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            for method, route in (("GET", "/v1/conversations"), ("GET", "/v1/logs"),
                                  ("GET", "/v1/jobs/private"), ("POST", "/v1/editor/calls"),
                                  ("POST", "/v1/editor/session/end")):
                connection = http.client.HTTPConnection("127.0.0.1", server.server_port, timeout=3)
                connection.request(method, route, "{}", {"Authorization": "Bearer " + server.relay_token, "Content-Type": "application/json"})
                response = connection.getresponse()
                self.assertEqual(response.status, 403, route)
                response.read()
                connection.close()
        finally:
            server.shutdown()
            server.server_close()
            thread.join(timeout=2)

    def test_blueprint_legacy_and_canonical_paths_obey_the_same_allowlist(self):
        queue = self.state.editor_channel
        for tool in ("create_blueprint", "compile_blueprint", "add_blueprint_variable", "add_blueprint_function_call"):
            queue.register("editor", {"tools": [{"name": tool, "class": "write", "write_path_arguments": ["asset_path"]}]}, ["/Game/Allowed"])
            for field in ("asset_path", "blueprint_path"):
                with self.assertRaisesRegex(ValueError, "outside"):
                    queue.submit(tool, {field: "/Game/Forbidden/BP"})
                self.assertEqual(queue.submit(tool, {field: "/Game/Allowed/BP"})["status"], "waiting_approval")

    def test_failed_checkpoint_blocks_cli_execution(self):
        called = []
        self.state.runner = lambda *args: called.append(True)
        snapshot = {"available": False, "reason": "budget", "finished": False, "changes": [], "kind": "files"}
        with patch("state.capture_files", return_value=snapshot):
            identifier = self.state.submit(self.request(["codex"], mode="workspace-write"))[0]["id"]
            result = self.wait_terminal(identifier)
        self.assertEqual(result["status"], "failed")
        self.assertEqual(called, [])
        self.assertIn("checkpoint failed", result["events"][-1]["text"])

    def test_confirmed_file_only_undo_restores_files_and_preserves_later_edits(self):
        source = Path(self.directory.name) / "code.py"
        source.write_bytes(b"original")
        self.state.runner = lambda *args: source.write_bytes(b"task edit") or ""
        identifier = self.state.submit(self.request(["codex"], mode="workspace-write"))[0]["id"]
        self.wait_terminal(identifier)
        queue = self.state.editor_channel
        queue.register("editor", {"tools": []})
        operation = self.state.undo_task(identifier)
        call = queue.poll("editor")["call"]
        self.assertTrue(call["arguments"]["file_only"])
        self.state.reply_editor(call["id"], "editor", call["lease"], {"success": True})
        self.assertEqual(source.read_bytes(), b"original")
        self.assertEqual(self.state.get_editor_call(operation["id"])["result"]["data"]["files"]["restored"], ["code.py"])
        second = self.state.submit(self.request(["codex"], conversation="second", mode="workspace-write"))[0]["id"]
        self.wait_terminal(second)
        source.write_bytes(b"later user edit")
        self.state.undo_task(second)
        call = queue.poll("editor")["call"]
        self.state.reply_editor(call["id"], "editor", call["lease"], {"success": True})
        self.assertEqual(source.read_bytes(), b"later user edit")
        self.assertEqual(self.state.jobs[second]["undo_result"]["files"]["skipped"][0]["path"], "code.py")

    def test_editor_session_begin_purges_stale_content_and_preserves_live_owner(self):
        identifier = self.state.submit(self.request(["browser.custom"]))[0]["id"]
        self.assertTrue(self.state.begin_editor_session("run-a")["started"])
        self.assertEqual(self.state.jobs, {})
        self.state.register_editor("run-a", {"tools": []})
        live = self.state.submit(self.request(["browser.custom"]))[0]["id"]
        with self.assertRaisesRegex(ValueError, "Another Editor"):
            self.state.begin_editor_session("run-b")
        self.assertIn(live, self.state.jobs)
        self.state.editor_channel.editor["seen"] = 0
        self.state.begin_editor_session("run-b")
        self.assertEqual(self.state.jobs, {})
        self.assertEqual(self.state.editor_run_id, "run-b")

    def test_session_end_waits_for_cancelled_runner_and_prevents_data_resurrection(self):
        exited = threading.Event()
        def runner(provider, job, session, emit, cancelled):
            self.started.set()
            while not cancelled():
                time.sleep(0.01)
            emit("message", "PRIVATE_LATE_RESPONSE")
            exited.set()
            return "PRIVATE_SESSION"
        self.state.runner = runner
        self.state.submit(self.request(["codex"]))
        self.assertTrue(self.started.wait(2))
        self.state.end_editor_session()
        self.assertTrue(exited.is_set())
        self.assertEqual(self.state.jobs, {})
        self.assertEqual(self.state.sessions, {})
        for path in Path(self.directory.name).glob("*.json"):
            self.assertNotIn("PRIVATE_", path.read_text())

    def test_session_end_ack_is_fast_and_redacts_history_while_worker_is_slow(self):
        release = threading.Event()
        def runner(provider, job, session, emit, cancelled):
            self.started.set()
            release.wait(4)
            emit("message", "PRIVATE_LATE_RESPONSE")
            return "PRIVATE_SESSION"
        self.state.runner = runner
        self.state.register_editor("slow-editor", {"tools": []})
        request = self.request(["codex"])
        request["prompt"] = "PRIVATE_PROMPT"
        self.state.submit(request)
        self.assertTrue(self.started.wait(2))
        server = NexusServer(("127.0.0.1", 0), self.state, "client", "editor-secret")
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            connection = http.client.HTTPConnection("127.0.0.1", server.server_port, timeout=2)
            start = time.monotonic()
            connection.request("POST", "/v1/editor/session/end", json.dumps({"editor_id": "slow-editor", "stop_bridge": True}),
                {"Authorization": "Bearer editor-secret", "Content-Type": "application/json"})
            response = connection.getresponse()
            result = json.loads(response.read())
            connection.close()
            self.assertEqual(response.status, 200)
            self.assertTrue(result["accepted"])
            self.assertFalse(result["cleared"])
            self.assertLess(time.monotonic() - start, 1)
            self.assertFalse(self.state.session_end_event.is_set())
            self.assertEqual(self.state.list_conversations(), [])
            for name in ("jobs.json", "sessions.json", "conversations.json", "editor-calls.json"):
                self.assertEqual(json.loads((Path(self.directory.name) / name).read_text()), {})
            with self.assertRaisesRegex(ValueError, "ending"):
                self.state.begin_editor_session("new-editor")
            release.set()
            self.assertTrue(self.state.session_end_event.wait(3))
            self.assertTrue(thread.is_alive(), "A reused bridge must remain running")
            self.assertEqual(self.state.jobs, {})
        finally:
            release.set()
            self.state.session_end_event.wait(3)
            server.shutdown()
            server.server_close()
            thread.join(timeout=2)

    def test_editor_lease_expiry_cleans_reused_bridge_without_an_end_request(self):
        self.state.register_editor("old-editor", {"tools": []})
        self.state.submit(self.request(["browser.custom"]))
        self.state.editor_channel.editor["seen"] = time.monotonic() - 31
        self.state.expire_editor_session()
        self.assertTrue(self.state.session_end_event.wait(2))
        self.assertEqual(self.state.jobs, {})
        self.assertEqual(self.state.list_conversations(), [])
        self.state.begin_editor_session("new-editor")
        self.assertEqual(self.state.editor_run_id, "new-editor")
        self.assertFalse(self.state.editor_allow_edits)

    def test_session_cleanup_preserves_configured_worker_count(self):
        # This fixture configures two workers; ending a session used to reset it to four.
        self.assertEqual(self.state.pool._max_workers, CONFIG["max_workers"])
        self.state.end_editor_session()
        self.assertEqual(self.state.pool._max_workers, CONFIG["max_workers"])

    def test_allow_edits_policy_blocks_mcp_writes_and_revokes_pending_approvals(self):
        catalog = {"tools": [{"name": "write", "class": "write"}, {"name": "read", "class": "read"}]}
        self.state.register_editor("policy-editor", catalog)
        self.assertFalse(self.state.editor_allow_edits)
        with self.assertRaises(PermissionError):
            self.state.submit_editor("write", {})
        self.assertEqual(self.state.submit_editor("read", {})["status"], "queued")
        with self.assertRaises(PermissionError):
            self.state.set_write_policy("other-editor", True)
        self.state.set_write_policy("policy-editor", True)
        waiting = self.state.submit_editor("write", {})
        approved = self.state.submit_editor("write", {})
        self.state.approve_editor(approved["id"])
        self.state.set_write_policy("policy-editor", False)
        for operation in (waiting, approved):
            self.assertEqual(self.state.get_editor_call(operation["id"])["status"], "failed")
        with self.assertRaises(PermissionError):
            self.state.submit_editor("write", {})
        self.state.register_editor("policy-editor", catalog)
        self.assertFalse(self.state.editor_allow_edits)

    def test_owned_bridge_stops_after_cleanup_without_editor_waiting_for_workers(self):
        self.state.register_editor("owned-editor", {"tools": []})
        server = NexusServer(("127.0.0.1", 0), self.state, "client", "editor-secret")
        server.stop_when_idle = True
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            connection = http.client.HTTPConnection("127.0.0.1", server.server_port, timeout=2)
            connection.request("POST", "/v1/editor/session/end", json.dumps({"editor_id": "owned-editor", "stop_bridge": True}),
                {"Authorization": "Bearer editor-secret", "Content-Type": "application/json"})
            response = connection.getresponse()
            self.assertEqual(response.status, 200)
            self.assertTrue(json.loads(response.read())["accepted"])
            connection.close()
            thread.join(timeout=2)
            self.assertFalse(thread.is_alive())
            self.assertTrue(self.state.session_end_event.is_set())
        finally:
            server.shutdown()
            server.server_close()
            thread.join(timeout=2)

    def test_revoked_native_writer_blocks_a_replacement_until_cancellation_finishes(self):
        release = threading.Event()
        def runner(provider, job, session, emit, cancelled):
            self.started.set()
            release.wait(3)
            return ""
        self.state.runner = runner
        self.state.register_editor("policy-editor", {"tools": []})
        self.state.set_write_policy("policy-editor", True)
        first = self.state.submit(self.request(["codex"], mode="workspace-write"))[0]["id"]
        try:
            self.assertTrue(self.started.wait(2))
            self.state.set_write_policy("policy-editor", False)
            self.assertEqual(self.state.get_job(first)["status"], "cancelled")
            self.state.set_write_policy("policy-editor", True)
            with self.assertRaisesRegex(ValueError, "writer"):
                self.state.submit(self.request(["codex"], conversation="replacement", mode="workspace-write"))
        finally:
            release.set()
            for future in self.state.job_futures:
                future.result(timeout=3)

    def setUp(self):
        gemini_setup = patch("state.gemini_mcp_authorized", return_value=False)
        gemini_setup.start()
        self.addCleanup(gemini_setup.stop)
        catalog_probe = patch("providers.codex_model_catalog", return_value=[])
        catalog_probe.start()
        self.addCleanup(catalog_probe.stop)
        gemini_probe = patch("providers.gemini_model_catalog", return_value=[])
        gemini_probe.start()
        self.addCleanup(gemini_probe.stop)
        test_root = Path(__file__).resolve().parents[1] / "Saved/BridgeTests"
        test_root.mkdir(parents=True, exist_ok=True)
        self.directory = tempfile.TemporaryDirectory(dir=test_root)
        self.release = threading.Event()
        self.started = threading.Event()
        self.calls = []

        def runner(provider, job, session, emit, cancelled):
            self.calls.append((provider["id"], session))
            self.started.set()
            while not self.release.wait(0.01):
                if cancelled():
                    return ""
            emit("message", provider["id"] + " response")
            return "session-" + provider["id"]

        self.state = NexusState(CONFIG, self.directory.name, runner=runner)

    def test_models_come_from_selected_cli_and_preserve_reasoning_levels(self):
        catalog = {"models": [
            {"slug": "gpt-6.1-sol", "display_name": "GPT-6.1 Sol", "visibility": "list",
             "supported_reasoning_levels": [{"effort": "high"}, {"effort": "max"}]},
            {"slug": "internal-review", "visibility": "hide"},
        ]}
        with patch.dict("providers._model_catalog_cache", {}, clear=True), \
             patch("providers.subprocess.run", return_value=SimpleNamespace(returncode=0, stdout=json.dumps(catalog))) as probe:
            models = codex_model_catalog("selected-codex.exe")
            self.assertEqual(models[0]["id"], "gpt-6.1-sol")
            self.assertEqual(models[0]["efforts"], ["high", "max"])
            self.assertEqual(len(models), 1)
            self.assertEqual(probe.call_args.args[0], ["selected-codex.exe", "debug", "models"])
            self.assertEqual(codex_model_catalog("selected-codex.exe"), models)
            self.assertEqual(probe.call_count, 1)
            codex_model_catalog("selected-codex.exe", refresh=True)
            self.assertEqual(probe.call_count, 2)

    def test_codex_discovery_without_desktop_app_path(self):
        root = Path(self.directory.name) / "OpenAI/Codex/bin"
        older = root / "old/codex.exe"
        newer = root / "new/codex.exe"
        for binary in (older, newer):
            binary.parent.mkdir(parents=True)
            binary.write_bytes(b"test executable placeholder")
        os.utime(older, (100, 100))
        os.utime(newer, (200, 200))
        with patch.dict(os.environ, {"LOCALAPPDATA": self.directory.name}), \
             patch("providers.shutil.which", return_value=None):
            self.assertEqual(locate_executable({"transport": "codex"}), str(newer))
            self.assertEqual(locate_executable({"transport": "codex", "executable": str(older)}), str(older.resolve()))

    def test_models_fall_back_to_same_cli_when_refresh_fails(self):
        catalog = [{"slug": "local-model", "visibility": "list"}]
        with patch.dict("providers._model_catalog_cache", {}, clear=True), \
             patch("providers.subprocess.run", side_effect=[
                 subprocess.TimeoutExpired("models", 5),
                 SimpleNamespace(returncode=0, stdout=json.dumps(catalog)),
             ]) as probe:
            self.assertEqual(codex_model_catalog("older-cli.exe")[0]["id"], "local-model")
            self.assertEqual(probe.call_args.args[0], ["older-cli.exe", "debug", "models", "--bundled"])

    def tearDown(self):
        self.release.set()
        self.state.close()
        self.directory.cleanup()

    def request(self, providers, conversation="chat", mode="read-only", workspace=None):
        return {"providers": providers, "conversation_id": conversation, "mode": mode,
                "prompt": "Analyze", "allow_edits": True, "workspace": workspace or self.directory.name}

    def wait_terminal(self, identifier):
        deadline = time.monotonic() + 2
        while time.monotonic() < deadline:
            result = self.state.get_job(identifier)
            if result["status"] in {"completed", "failed", "cancelled"}:
                return result
            time.sleep(0.01)
        self.fail("Job did not finish")

    def test_parallel_provider_sessions_persist_and_resume(self):
        self.release.set()
        jobs = self.state.submit(self.request(["codex", "claude"]))
        for job in jobs:
            self.assertEqual(self.wait_terminal(job["id"])["status"], "completed")
        following = self.state.submit(self.request(["codex"]))[0]
        self.wait_terminal(following["id"])
        self.assertIn(("codex", "session-codex"), self.calls)
        saved = json.loads((Path(self.directory.name) / "sessions.json").read_text())
        self.assertEqual(set(saved.values()), {"session-codex", "session-claude"})
        restored = NexusState(CONFIG, self.directory.name, runner=lambda *args: "")
        self.assertEqual(restored.sessions, {})
        restored.close()

    def test_model_options_are_validated_atomically_and_relay_receives_them(self):
        request = self.request(["claude", "browser.custom"])
        request["provider_options"] = {"claude": {"model": "haiku", "effort": "max"}}
        with self.assertRaises(ValueError):
            self.state.submit(request)
        self.assertFalse(self.state.jobs)
        request["provider_options"] = {
            "claude": {"model": "opus", "effort": "high"},
            "browser.custom": {"model": "Example model", "effort": "medium"},
        }
        jobs = self.state.submit(request)
        native = self.state.jobs[jobs[0]["id"]]
        args = build_command({"transport": "claude"}, "claude.exe", native, "saved-session")
        self.assertEqual(args[args.index("--model") + 1], "opus")
        self.assertEqual(args[args.index("--effort") + 1], "high")
        self.assertEqual(args[args.index("--resume") + 1], "saved-session")
        self.state.heartbeat("browser.custom", "client")
        relay = self.state.claim("browser.custom", "client")
        self.assertEqual((relay["model"], relay["effort"]), ("Example model", "medium"))

    def test_codex_catalog_limits_effort_and_preserves_resume_options(self):
        self.state.providers["codex"]["models"] = [{"id": "test-model", "label": "Test", "efforts": ["low", "high"]}]
        request = self.request(["codex"])
        request["provider_options"] = {"codex": {"model": "test-model", "effort": "ultra"}}
        with self.assertRaises(ValueError):
            self.state.submit(request)
        request["provider_options"]["codex"]["effort"] = "high"
        job = self.state.jobs[self.state.submit(request)[0]["id"]]
        args = build_command(self.state.providers["codex"], "codex.exe", job, "thread")
        self.assertIn('model_reasoning_effort="high"', args)
        self.assertEqual(args[args.index("--model") + 1], "test-model")
        self.assertEqual(args[args.index("resume") + 1], "thread")

    def test_overlapping_writers_and_duplicate_turns_are_rejected(self):
        writing = self.state.submit(self.request(["codex"], mode="workspace-write"))[0]["id"]
        self.assertEqual(self.state.get_job(writing)["mode"], "workspace-write")
        self.assertEqual(self.state.get_conversation("chat")["jobs"][0]["mode"], "workspace-write")
        child = Path(self.directory.name) / "child"
        child.mkdir()
        with self.assertRaises(ValueError):
            self.state.submit(self.request(["codex"], "second", "workspace-write", str(child)))
        with self.assertRaises(ValueError):
            self.state.submit(self.request(["codex"]))
        with self.assertRaises(ValueError):
            self.state.submit(self.request(["claude"], mode="workspace-write"))

    def test_relay_claim_reply_cursor_cancel_and_wrong_client(self):
        identifier = self.state.submit(self.request(["browser.custom"]))[0]["id"]
        job = self.state.claim("browser.custom", "browser-1")
        self.assertEqual(job["id"], identifier)
        with self.assertRaises(ValueError):
            self.state.reply(identifier, "other-browser", "wrong")
        self.state.reply(identifier, "browser-1", "selected reply")
        result = self.state.get_job(identifier)
        self.assertEqual(result["events"][0]["text"], "selected reply")
        self.assertEqual(self.state.get_job(identifier, result["cursor"])["events"], [])
        with self.assertRaises(ValueError):
            self.state.reply(identifier, "browser-1", "duplicate")
        second = self.state.submit(self.request(["browser.custom"]))[0]["id"]
        self.state.claim("browser.custom", "browser-1")
        self.state.cancel(second)
        with self.assertRaises(ValueError):
            self.state.reply(second, "browser-1", "late")

    def test_timeout_and_restart_never_report_success(self):
        identifier = self.state.submit(self.request(["browser.custom"]))[0]["id"]
        self.state.jobs[identifier]["deadline"] = 0
        self.assertEqual(self.state.get_job(identifier)["status"], "failed")
        next_id = self.state.submit(self.request(["browser.custom"], "new-chat"))[0]["id"]
        restarted = NexusState(CONFIG, self.directory.name, runner=lambda *args: "")
        with self.assertRaises(KeyError):
            restarted.get_job(next_id)
        restarted.close()

    def test_provider_authentication_and_completion_contract(self):
        env = account_environment({"PATH": "keep", "OPENAI_API_KEY": "secret", "ANTHROPIC_AUTH_TOKEN": "secret",
                                   "CLAUDE_CODE_USE_BEDROCK": "1", "CODEX_API_KEY": "secret"})
        self.assertEqual(env, {"PATH": "keep"})
        job = {"mode": "read-only"}
        codex = build_command({"transport": "codex"}, "codex.exe", job, "thread")
        self.assertIn('forced_login_method="chatgpt"', codex)
        self.assertEqual(codex[codex.index("resume") + 1], "thread")
        self.assertEqual(codex[-1], "-")
        claude = build_command({"transport": "claude"}, "claude.exe", job, "")
        self.assertIn("Read,Glob,Grep", claude)
        self.assertNotIn("Bash", claude)
        self.assertEqual(decode_event("codex", {"type": "turn.completed"}), {"complete": True})
        self.assertIn("error", decode_event("claude", {"type": "result", "subtype": "error_during_execution"}))
        self.assertTrue(decode_event("claude", {"type": "result", "subtype": "success", "result": "ok"})["complete"])

    def test_http_pairing_host_and_origin_checks(self):
        token = "t" * 43
        authorization = "Bearer " + token
        server = NexusServer(("127.0.0.1", 0), self.state, token)
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            def fetch(headers, route="/v1/health"):
                connection = http.client.HTTPConnection("127.0.0.1", server.server_port, timeout=2)
                connection.request("GET", route, headers=headers)
                response = connection.getresponse()
                result = response.status
                response.read()
                connection.close()
                return result

            self.assertEqual(fetch({}), 401)
            self.assertEqual(fetch({}, "/v1/logs"), 401)
            self.assertEqual(fetch({"Authorization": authorization}, "/v1/logs?limit=bad"), 403)
            self.assertEqual(fetch({"Authorization": "Bearer " + server.editor_token}, "/v1/logs?limit=bad"), 400)
            self.assertEqual(fetch({"Authorization": authorization, "Host": "evil.example"}), 403)
            self.assertEqual(fetch({"Authorization": authorization, "Origin": "https://evil.example"}), 403)
            self.assertEqual(fetch({"Authorization": authorization}), 200)
            self.assertEqual(fetch({"Authorization": authorization, "Origin": "chrome-extension://test"}), 200)

            conn = http.client.HTTPConnection("127.0.0.1", server.server_port, timeout=2)
            conn.request("GET", "/v1/health", headers={"Authorization": authorization})
            res = conn.getresponse()
            health_body = json.loads(res.read())
            conn.close()
            self.assertEqual(health_body["protocol_version"], 1)
            self.assertEqual(health_body["name"], "MotionSmith Nexus")
            self.assertGreater(health_body["start_time"], 0.0)

            pairing = {"protocol_version": 1, "url": "http://127.0.0.1:" + str(server.server_port), "token": token, "relay_token": server.relay_token}
            (Path(self.directory.name) / "bridge.json").write_text(json.dumps(pairing), encoding="utf-8")
            client = NexusRelayClient(self.directory.name, "browser.custom")
            self.assertTrue(client.heartbeat()["connected"])
            identifier = self.state.submit(self.request(["browser.custom"]))[0]["id"]
            self.assertEqual(client.claim()["id"], identifier)
            self.assertEqual(client.reply(identifier, "HTTP round trip")["status"], "completed")
            self.assertEqual(self.state.get_job(identifier)["events"][0]["text"], "HTTP round trip")
            self.assertEqual(NexusRelayClient(self.directory.name, "browser.custom").client_id, client.client_id)
        finally:
            server.shutdown()
            server.server_close()
            thread.join(timeout=2)

    def test_api_logins_are_rejected_before_inference(self):
        api_status = SimpleNamespace(returncode=0, stdout="", stderr="Logged in using an API key")
        with patch("providers.subprocess.run", return_value=api_status):
            with self.assertRaises(RuntimeError):
                verify_account("codex", "unused.exe", {}, self.directory.name)
        console_status = SimpleNamespace(returncode=0, stdout='{"loggedIn":true,"authMethod":"console"}', stderr="")
        with patch("providers.subprocess.run", return_value=console_status):
            with self.assertRaises(RuntimeError):
                verify_account("claude", "unused.exe", {}, self.directory.name)

    def test_connection_probe_redacts_identity_and_rejects_api_accounts(self):
        version = SimpleNamespace(returncode=0, stdout="2.1.79 (Claude Code)", stderr="")
        account = SimpleNamespace(returncode=0, stdout=json.dumps({"loggedIn": True, "authMethod": "claude.ai",
                                  "email": "private@example.test", "token": "SECRET"}), stderr="")
        with patch("providers.locate_executable", return_value="claude.exe"), \
             patch("providers.subprocess.run", side_effect=[version, account]):
            details = connection_details({"transport": "claude"}, self.directory.name)
        self.assertTrue(details["available"])
        self.assertEqual(details["version"], "2.1.79")
        self.assertEqual(details["account_kind"], "claude.ai")
        self.assertNotIn("private@", json.dumps(details))
        self.assertNotIn("SECRET", json.dumps(details))
        account.stdout = '{"loggedIn":true,"authMethod":"console"}'
        with patch("providers.locate_executable", return_value="claude.exe"), \
             patch("providers.subprocess.run", side_effect=[version, account]):
            details = connection_details({"transport": "claude"}, self.directory.name)
        self.assertFalse(details["available"])
        self.assertEqual(details["account_kind"], "api")
        with patch("providers.locate_executable", return_value="codex.exe"), \
             patch("providers.subprocess.run", side_effect=[version, subprocess.TimeoutExpired("login", 3)]):
            details = connection_details({"transport": "codex"}, self.directory.name)
        self.assertFalse(details["available"])
        self.assertIn("timed out", details["last_error"])

    def test_connection_cache_refresh_and_job_lock_remains_free(self):
        def probe(provider, workspace):
            # A separate thread must be able to use the job lock during a slow probe.
            acquired = threading.Event()
            def take_lock():
                with self.state.lock:
                    acquired.set()
            thread = threading.Thread(target=take_lock)
            thread.start()
            self.assertTrue(acquired.wait(1))
            thread.join()
            return {"installed": True, "available": True, "version": "1.0.0", "account_kind": "chatgpt",
                    "last_error": "", "status": "Account ready", "login_hint": "codex login"}
        with patch("state.connection_details", side_effect=probe) as mocked:
            self.state.descriptors()
            self.state.descriptors()
            self.assertEqual(mocked.call_count, 3)
            self.state.descriptors(refresh=True)
            self.assertEqual(mocked.call_count, 6)
        self.assertIn("usage limit", connection_error("rate_limit_exceeded 429"))
        self.assertIn("timed out", connection_error("timeout"))

    def test_failed_job_updates_connection_error_and_success_clears_it(self):
        def fail(*args):
            raise RuntimeError("usage_limit_reached")
        self.state.runner = fail
        failed = self.state.submit(self.request(["claude"]))[0]["id"]
        self.assertEqual(self.wait_terminal(failed)["status"], "failed")
        self.assertIn("usage limit", self.state.get_job(failed)["connection_error"])
        ready = {"installed": True, "available": True, "version": "1.0.0", "account_kind": "claude.ai",
                 "last_error": "", "status": "Account ready", "login_hint": "claude auth login"}
        with patch("state.connection_details", return_value=ready):
            descriptor = next(d for d in self.state.descriptors() if d["id"] == "claude")
            self.assertIn("usage limit", descriptor["last_error"])
            self.state.runner = lambda *args: "session"
            succeeding = self.state.submit(self.request(["claude"]))[0]["id"]
            self.assertEqual(self.wait_terminal(succeeding)["status"], "completed")
            descriptor = next(d for d in self.state.descriptors() if d["id"] == "claude")
            self.assertEqual(descriptor["last_error"], "")

    def test_history_rename_resume_and_scoped_delete_within_editor_run(self):
        self.release.set()
        first = self.state.submit(self.request(["codex"]))[0]["id"]
        self.wait_terminal(first)
        self.state.rename_conversation("chat", "Renamed")
        self.assertEqual(self.state.get_conversation("chat")["title"], "Renamed")
        continued = self.state.submit(self.request(["codex"]))[0]["id"]
        self.wait_terminal(continued)
        self.assertEqual(self.calls[-1], ("codex", "session-codex"))
        self.state.delete_conversation("chat")
        self.assertEqual(self.state.list_conversations(), [])
        self.assertEqual(self.state.sessions, {})

    def test_crash_restart_purges_history_and_keeps_preferences(self):
        folder = Path(self.directory.name) / "crash"
        folder.mkdir()
        for name in ("jobs.json", "conversations.json", "sessions.json"):
            (folder / name).write_text(json.dumps({"old": "PRIVATE_PROMPT"}), encoding="utf-8")
        (folder / "panel.json").write_text(json.dumps({"transcript": "PRIVATE_PROMPT", "conversation_id": "old",
            "jobs": ["old"], "workspace": self.directory.name, "allow_edits": False,
            "provider_options": {"codex": {"model": "chosen"}}}), encoding="utf-8")
        restored = NexusState(CONFIG, folder)
        try:
            self.assertEqual(restored.jobs, {})
            self.assertEqual(restored.sessions, {})
            self.assertEqual(restored.list_conversations(), [])
            panel = json.loads((folder / "panel.json").read_text())
            self.assertFalse(panel["allow_edits"])
            self.assertEqual(panel["provider_options"]["codex"]["model"], "chosen")
            for file in folder.glob("*.json"):
                self.assertNotIn("PRIVATE_PROMPT", file.read_text())
        finally:
            restored.close()

    def test_bridge_log_tail_is_bounded_and_excludes_job_content(self):
        request = self.request(["browser.custom"])
        request["prompt"] = "SENSITIVE_PROMPT"
        request["context"] = {"secret": "SENSITIVE_CONTEXT"}
        identifier = self.state.submit(request)[0]["id"]
        self.state.heartbeat("browser.custom", "client")
        self.state.claim("browser.custom", "client")
        self.state.reply(identifier, "client", "SENSITIVE_ANSWER", error="SENSITIVE_ERROR")
        raw = (Path(self.directory.name) / "bridge.log").read_text(encoding="utf-8")
        self.assertNotIn("SENSITIVE_", raw)
        records = self.state.log_tail(2)["logs"]
        self.assertEqual(len(records), 2)
        self.assertTrue(all(r["job"] == identifier for r in records))
        self.assertEqual(len(self.state.log_tail(0)["logs"]), 1)
        path = Path(self.directory.name) / "bridge.log"
        path.write_bytes(b" " * (512 * 1024))
        self.state._log("rotation_check")
        self.assertTrue((Path(self.directory.name) / "bridge.previous.log").exists())
        self.assertEqual(self.state.log_tail()["logs"][0]["event"], "rotation_check")

    def test_workspace_validation_and_obsolete_workspace_self_healing(self):
        missing_dir = str(Path(self.directory.name) / "non_existent_subdir")
        bad_request = self.request(["browser.custom"], workspace=missing_dir)
        with self.assertRaisesRegex(ValueError, "workspace must be an existing directory"):
            self.state.submit(bad_request)

        # Create a conversation with an obsolete workspace path
        convo_id = "obsolete_convo"
        self.state.conversations[convo_id] = {
            "id": convo_id, "title": "Old", "created": time.time(), "updated": time.time(),
            "workspace": missing_dir, "providers": [], "provider_options": {}, "transcript": ""
        }
        valid_request = self.request(["browser.custom"], conversation=convo_id, workspace=self.directory.name)
        jobs = self.state.submit(valid_request)
        self.assertEqual(len(jobs), 1)
        self.assertEqual(self.state.conversations[convo_id]["workspace"], str(Path(self.directory.name).resolve()))

    def test_editor_connection_logging(self):
        self.state.register_editor("editor-test", {"tools": []}, [])
        self.state.editor_channel.editor["seen"] = 0  # force expiry
        self.state.expire()
        tail = [r["event"] for r in self.state.log_tail(10)["logs"]]
        self.assertIn("editor_connected", tail)
        self.assertIn("editor_disconnected", tail)

    def test_editor_tool_channel_authenticated_http_round_trip_and_retries(self):
        token = "e" * 43
        server = NexusServer(("127.0.0.1", 0), self.state, token)
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        catalog = {"tools": [{"name": name, "class": risk, "description": name, "input_schema": {"type": "object"}}
                             for name, risk in [("get_selection", "read"), ("spawn_actor", "write"), ("delete_asset", "destructive")]]}
        def request(route, body=None, authorized=True):
            connection = http.client.HTTPConnection("127.0.0.1", server.server_port, timeout=2)
            headers = {"Content-Type": "application/json"}
            if authorized:
                headers["Authorization"] = "Bearer " + server.editor_token
            connection.request("POST" if body is not None else "GET", route,
                               body=json.dumps(body) if body is not None else None, headers=headers)
            response = connection.getresponse()
            result = (response.status, json.loads(response.read()))
            connection.close()
            return result
        try:
            self.assertEqual(request("/v1/editor/catalog", {"editor_id": "editor", "catalog": catalog}, False)[0], 401)
            self.assertEqual(request("/v1/editor/catalog", {"editor_id": "editor", "catalog": catalog})[0], 200)
            self.state.set_write_policy("editor", True)
            self.assertEqual(request("/v1/editor/catalog")[1]["tools"], catalog["tools"])
            for tool in ("delete_asset", "unknown"):
                self.assertEqual(request("/v1/editor/calls", {"tool": tool, "arguments": {}})[0], 400)
            spawn_call = request("/v1/editor/calls", {"tool": "spawn_actor", "arguments": {}})
            self.assertEqual(spawn_call[0], 200)
            self.assertEqual(spawn_call[1]["status"], "waiting_approval")
            queued = request("/v1/editor/calls", {"tool": "get_selection", "arguments": {}})
            self.assertEqual(queued[0], 200)
            identifier = queued[1]["id"]
            self.assertEqual(request("/v1/editor/calls/" + identifier, authorized=False)[0], 401)
            self.assertEqual(request("/v1/editor/poll", {"editor_id": "wrong"})[0], 400)
            self.assertEqual(request("/v1/editor/poll", {"editor_id": "editor"}, False)[0], 401)
            claimed = request("/v1/editor/poll", {"editor_id": "editor"})[1]["call"]
            self.assertEqual(request("/v1/editor/poll", {"editor_id": "editor"})[1]["call"], claimed)
            result = {"success": True, "data": {"actors": []}, "summary": "No selection"}
            reply = {"editor_id": "editor", "id": identifier, "lease": claimed["lease"], "result": result}
            self.assertEqual(request("/v1/editor/reply", reply, False)[0], 401)
            self.assertEqual(request("/v1/editor/reply", {**reply, "lease": "wrong"})[0], 400)
            self.assertEqual(request("/v1/editor/reply", {**reply, "editor_id": "wrong"})[0], 400)
            self.assertEqual(request("/v1/editor/reply", reply)[0], 200)
            self.assertEqual(request("/v1/editor/reply", reply)[0], 200)
            self.assertEqual(request("/v1/editor/reply", {**reply, "result": {"success": False}})[0], 400)
            returned = request("/v1/editor/calls/" + identifier)[1]
            self.assertEqual(returned["status"], "completed")
            self.assertEqual(returned["result"], result)
            self.assertIsNone(request("/v1/editor/poll", {"editor_id": "editor"})[1]["call"])
        finally:
            server.shutdown()
            server.server_close()
            thread.join(timeout=2)

    def test_editor_tool_disconnect_timeout_capacity_and_catalog_changes(self):
        now = [0]
        queue = EditorToolQueue(clock=lambda: now[0])
        catalog = {"tools": [{"name": "get_selection", "class": "read", "input_schema": {}}]}
        queue.register("first", catalog)
        identifier = queue.submit("get_selection", {})["id"]
        claimed = queue.poll("first")["call"]
        with self.assertRaises(ValueError):
            queue.register("second", catalog)
        now[0] = 31
        queue.register("second", catalog)
        self.assertIsNone(queue.poll("second")["call"])
        self.assertEqual(queue.get(identifier)["status"], "failed")
        with self.assertRaises(ValueError):
            queue.reply(identifier, "first", claimed["lease"], {"success": True})
        identifier = queue.submit("get_selection", {})["id"]
        queue.poll("second")
        for moment in (51, 71):
            now[0] = moment
            queue.poll("second")
        now[0] = 92
        self.assertEqual(queue.get(identifier)["status"], "failed")
        for _ in range(32):
            queue.submit("get_selection", {})
        with self.assertRaises(ValueError):
            queue.submit("get_selection", {})
        queue.register("second", {"tools": [{"name": "get_selection", "class": "write"}]})
        self.assertIsNone(queue.poll("second")["call"])
        self.assertTrue(all(c["status"] == "failed" for c in queue.calls.values()))
        with self.assertRaises(ValueError):
            queue.register("second", {"tools": [{"name": "unsafe", "class": "unknown"}]})

    def test_only_one_bridge_can_own_project_state(self):
        with StateDirectoryLock(self.directory.name):
            with self.assertRaisesRegex(RuntimeError, "Another bridge"):
                with StateDirectoryLock(self.directory.name):
                    self.fail("Second bridge must be rejected")
        with StateDirectoryLock(self.directory.name):
            pass

    def test_real_child_stdio_and_timeout_without_llm(self):
        script = Path(self.directory.name) / "fake_cli.py"
        script.write_text(
            "import json,sys\n"
            "sys.stdin.reconfigure(encoding='utf-8')\n"
            "sys.stdout.reconfigure(encoding='utf-8')\n"
            "sys.stderr.reconfigure(encoding='utf-8')\n"
            "prompt=sys.stdin.read()\n"
            "sys.stderr.write('diagnostic'*10000)\n"
            "print(json.dumps({'type':'thread.started','thread_id':'fake-session'}),flush=True)\n"
            "print(json.dumps({'type':'item.completed','item':{'type':'agent_message','text':prompt.strip()}}),flush=True)\n"
            "print(json.dumps({'type':'turn.completed'}),flush=True)\n",
            encoding="utf-8",
        )
        job = {"prompt": "Turkce: çözüm", "workspace": self.directory.name,
               "mode": "read-only", "context": {}, "deadline": time.time() + 5}
        events = []
        with patch("providers.locate_executable", return_value=sys.executable), \
             patch("providers.verify_account"), \
             patch("providers.build_command", return_value=[sys.executable, str(script)]):
            session = run_cli({"transport": "codex"}, job, "", lambda kind, text: events.append((kind, text)), lambda: False)
        self.assertEqual(session, "fake-session")
        self.assertEqual(events, [("message", "Turkce: çözüm")])
        # A child that never reads a long stdin must still be terminable.
        script.write_text("import time\ntime.sleep(10)\n", encoding="utf-8")
        job["prompt"] = "x" * 32000
        job["deadline"] = time.time() + 0.2
        with patch("providers.locate_executable", return_value=sys.executable), \
             patch("providers.verify_account"), \
             patch("providers.build_command", return_value=[sys.executable, str(script)]):
            with self.assertRaisesRegex(RuntimeError, "timed out"):
                run_cli({"transport": "codex"}, job, "", lambda *_: None, lambda: False)

    def test_mcp_schema_advertises_canonical_aliases_without_root_unions(self):
        schema = {
            "type": "object", "properties": {
                "actor": {"type": "string"}, "actor_name": {"type": "string", "deprecated": True},
                "property": {"type": "string"}, "property_name": {"type": "string", "deprecated": True},
                "value": {"anyOf": [{"type": "string"}, {"type": "number"}]},
            }, "required": ["value"], "allOf": [
                {"anyOf": [{"required": ["actor"]}, {"required": ["actor_name"]}]},
                {"anyOf": [{"required": ["property"]}, {"required": ["property_name"]}]},
            ],
        }
        original = json.dumps(schema, sort_keys=True)
        catalog = {"connected": True, "tools": [{"name": "set_actor_property", "class": "write", "input_schema": schema}]}
        out = io.StringIO()
        with patch("mcp_server.bridge_request", return_value=catalog):
            NexusMCPServer(stdout=out).handle_tools_list(1)
        advertised = json.loads(out.getvalue())["result"]["tools"][0]["inputSchema"]
        self.assertEqual(advertised["required"], ["value", "actor", "property"])
        self.assertFalse({"allOf", "anyOf", "oneOf"} & advertised.keys())
        self.assertEqual(advertised["properties"], schema["properties"])
        self.assertEqual(json.dumps(schema, sort_keys=True), original)

    def test_startup_connects_providers_independently_and_refreshes_sessions(self):
        slow = threading.Event()
        ready = threading.Event()
        changed = threading.Event()
        logged_in = True

        def probe(provider, workspace):
            if provider["id"] == "codex":
                slow.wait(3)
            if provider["id"] == "claude":
                ready.set()
                if not logged_in:
                    changed.set()
            return {"available": logged_in, "installed": True, "version": "1.0.0",
                    "account_kind": "claude.ai" if logged_in else "signed_out",
                    "login_hint": "", "last_error": "", "status": "Account ready" if logged_in else "Login required"}

        with patch("state.connection_details", side_effect=probe), patch("state.model_catalog", return_value=[]):
            self.state.start_connections()
            try:
                self.assertTrue(ready.wait(2))
                deadline = time.monotonic() + 2
                while "claude" not in self.state.connection_cache and time.monotonic() < deadline:
                    time.sleep(0.01)
                started = time.monotonic()
                descriptors = {p["id"]: p for p in self.state.descriptors()}
                self.assertLess(time.monotonic() - started, 0.5)
                self.assertTrue(descriptors["claude"]["available"])
                self.assertEqual(descriptors["codex"]["status"], "Connecting...")
                logged_in = False
                self.state.descriptors(refresh=True)
                slow.set()
                self.assertTrue(changed.wait(2))
                deadline = time.monotonic() + 2
                while self.state.connection_cache["claude"][1]["available"] and time.monotonic() < deadline:
                    time.sleep(0.01)
                self.assertFalse(next(p for p in self.state.descriptors() if p["id"] == "claude")["available"])
            finally:
                slow.set()
                self.state.connection_stop.set()
                self.state.connection_wakeup.set()
                self.state.connection_thread.join(timeout=3)

    def test_mcp_server_tools_list_filters_read_tools_only(self):
        token = "test_token_12345"
        server = NexusServer(("127.0.0.1", 0), self.state, token)
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            pairing = {"protocol_version": 1, "url": f"http://127.0.0.1:{server.server_port}", "token": token}
            (Path(self.directory.name) / "bridge.json").write_text(json.dumps(pairing), encoding="utf-8")

            # Register mixed catalog with read, write, destructive tools
            self.state.editor_channel.register("editor-1", {
                "tools": [
                    {"name": "get_selection", "class": "read", "description": "Get editor selection", "input_schema": {"type": "object"}},
                    {"name": "list_level_actors", "class": "read", "description": "List actors", "input_schema": {"type": "object"}},
                    {"name": "spawn_actor", "class": "write", "description": "Spawn actor", "input_schema": {"type": "object"}},
                    {"name": "delete_actor", "class": "destructive", "description": "Delete actor", "input_schema": {"type": "object"}},
                ]
            })

            out = io.StringIO()
            mcp = NexusMCPServer(state_dir=self.directory.name, stdout=out)
            mcp.process_message({"jsonrpc": "2.0", "id": 1, "method": "tools/list", "params": {}})
            response = json.loads(out.getvalue())
            tools = response["result"]["tools"]
            tool_names = [t["name"] for t in tools]

            self.assertEqual(len(tools), 3)
            self.assertIn("get_selection", tool_names)
            self.assertIn("list_level_actors", tool_names)
            self.assertIn("spawn_actor", tool_names)
            self.assertNotIn("delete_actor", tool_names)
            self.assertEqual(tools[0]["inputSchema"], {"type": "object"})
        finally:
            server.shutdown()
            server.server_close()
            thread.join(timeout=2)

    def test_mcp_server_tools_call_round_trip(self):
        token = "test_token_call_trip"
        server = NexusServer(("127.0.0.1", 0), self.state, token)
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            pairing = {"protocol_version": 1, "url": f"http://127.0.0.1:{server.server_port}", "token": token}
            (Path(self.directory.name) / "bridge.json").write_text(json.dumps(pairing), encoding="utf-8")

            self.state.editor_channel.register("editor-1", {
                "tools": [
                    {"name": "get_selection", "class": "read", "description": "Get editor selection", "input_schema": {"type": "object"}}
                ]
            })

            observed_tasks = []
            # Background thread to simulate Editor handling the tool call
            def editor_worker():
                deadline = time.time() + 2
                while time.time() < deadline:
                    poll = self.state.editor_channel.poll("editor-1")
                    call = poll.get("call")
                    if call:
                        observed_tasks.append(call["task_id"])
                        self.state.editor_channel.reply(call["id"], "editor-1", call["lease"], {
                            "success": True,
                            "summary": "Found 1 actor selected",
                            "data": {"selected": ["BP_Hero_1"]}
                        })
                        return
                    time.sleep(0.01)

            t = threading.Thread(target=editor_worker, daemon=True)
            t.start()

            out = io.StringIO()
            mcp = NexusMCPServer(state_dir=self.directory.name, stdout=out, call_timeout=5.0, task_id="job-42")
            mcp.process_message({
                "jsonrpc": "2.0",
                "id": 42,
                "method": "tools/call",
                "params": {"name": "get_selection", "arguments": {}}
            })
            response = json.loads(out.getvalue())
            self.assertEqual(response["id"], 42)
            self.assertFalse(response["result"]["isError"])
            text = response["result"]["content"][0]["text"]
            self.assertIn("Found 1 actor selected", text)
            self.assertIn("BP_Hero_1", text)
            t.join(timeout=2)
            self.assertEqual(observed_tasks, ["job-42"])
        finally:
            server.shutdown()
            server.server_close()
            thread.join(timeout=2)

    def test_mcp_server_editor_disconnected_error(self):
        token = "test_token_disconnected"
        server = NexusServer(("127.0.0.1", 0), self.state, token)
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            pairing = {"protocol_version": 1, "url": f"http://127.0.0.1:{server.server_port}", "token": token}
            (Path(self.directory.name) / "bridge.json").write_text(json.dumps(pairing), encoding="utf-8")

            # No editor registered -> tools/list returns empty list
            out = io.StringIO()
            mcp = NexusMCPServer(state_dir=self.directory.name, stdout=out)
            mcp.process_message({"jsonrpc": "2.0", "id": 10, "method": "tools/list", "params": {}})
            resp_list = json.loads(out.getvalue())
            self.assertEqual(resp_list["result"]["tools"], [])

            # tools/call returns informative error
            out2 = io.StringIO()
            mcp2 = NexusMCPServer(state_dir=self.directory.name, stdout=out2)
            mcp2.process_message({
                "jsonrpc": "2.0",
                "id": 11,
                "method": "tools/call",
                "params": {"name": "get_selection", "arguments": {}}
            })
            resp_call = json.loads(out2.getvalue())
            self.assertTrue(resp_call["result"]["isError"])
            err_text = resp_call["result"]["content"][0]["text"]
            self.assertIn("Editor is not connected", err_text)
        finally:
            server.shutdown()
            server.server_close()
            thread.join(timeout=2)

    def test_provider_mcp_configuration_for_claude_and_codex(self):
        # 1. Editor is connected with read tools
        job_with_editor = {
            "mode": "read-only",
            "editor_tools": ["get_selection", "list_level_actors"],
            "state_dir": self.directory.name,
        }

        # Claude with Editor
        claude_args = build_command({"transport": "claude"}, "claude.exe", job_with_editor, "")
        self.assertIn("--strict-mcp-config", claude_args)
        mcp_cfg_idx = claude_args.index("--mcp-config") + 1
        mcp_cfg = json.loads(claude_args[mcp_cfg_idx])
        self.assertIn("nexus", mcp_cfg["mcpServers"])
        self.assertIn("mcp_server.py", " ".join(mcp_cfg["mcpServers"]["nexus"]["args"]))
        tools_idx = claude_args.index("--tools") + 1
        tools_val = claude_args[tools_idx]
        self.assertIn("Read,Glob,Grep", tools_val)
        self.assertIn("mcp__nexus__get_selection", tools_val)
        self.assertIn("mcp__nexus__list_level_actors", tools_val)
        allowed_idx = claude_args.index("--allowedTools") + 1
        self.assertEqual(claude_args[allowed_idx], tools_val)

        # Codex with Editor
        codex_args = build_command(self.state.providers["codex"], "codex.exe", job_with_editor, "thread-1")
        self.assertIn("--ignore-user-config", codex_args)
        cmd_flag = [arg for arg in codex_args if arg.startswith("mcp_servers.nexus.command=")]
        args_flag = [arg for arg in codex_args if arg.startswith("mcp_servers.nexus.args=")]
        self.assertTrue(bool(cmd_flag), "Codex must configure mcp_servers.nexus.command")
        self.assertTrue(bool(args_flag), "Codex must configure mcp_servers.nexus.args")
        self.assertIn("mcp_server.py", args_flag[0])

        # 2. Editor is NOT connected
        job_without_editor = {"mode": "read-only"}
        claude_no_editor = build_command({"transport": "claude"}, "claude.exe", job_without_editor, "")
        self.assertIn('{"mcpServers":{}}', claude_no_editor)
        self.assertEqual(claude_no_editor[claude_no_editor.index("--tools") + 1], "Read,Glob,Grep")

        codex_no_editor = build_command(self.state.providers["codex"], "codex.exe", job_without_editor, "")
        self.assertFalse(any("mcp_servers.nexus" in arg for arg in codex_no_editor))

    def test_preview_is_separate_from_execution_and_never_approves(self):
        queue = EditorToolQueue()
        queue.register("editor", {"tools": [{"name": "write", "class": "write", "supports_preview": True}]})
        call = queue.submit("write", {"actor_path": "/Game/Map.Map:PersistentLevel.Cube"})
        preview = queue.poll("editor")["call"]
        self.assertEqual(preview["kind"], "preview")
        self.assertEqual(queue.get(call["id"])["status"], "waiting_approval")
        result = {"success": True, "data": {"changes": [{"target": "Cube", "field": "x", "before": 0, "after": 1}]}}
        queue.reply(preview["id"], "editor", preview["lease"], result)
        queue.reply(preview["id"], "editor", preview["lease"], result)
        self.assertEqual(queue.list_approvals()["approvals"][0]["preview"], result)
        self.assertIsNone(queue.poll("editor")["call"])
        queue.approve(call["id"])
        execution = queue.poll("editor")["call"]
        self.assertNotEqual(execution["lease"], preview["lease"])
        self.assertNotIn("kind", execution)
        queue.reply(execution["id"], "editor", execution["lease"], {"success": True})
        self.assertIsNone(queue.poll("editor")["call"])

    def test_failed_preview_keeps_approval_and_late_preview_cannot_finish_write(self):
        queue = EditorToolQueue()
        queue.register("editor", {"tools": [{"name": "write", "class": "write", "supports_preview": True}]})
        call = queue.submit("write", {})
        preview = queue.poll("editor")["call"]
        queue.approve(call["id"])
        execution = queue.poll("editor")["call"]
        queue.reply(call["id"], "editor", preview["lease"], {"success": False, "error": "Preview failed"})
        self.assertEqual(queue.get(call["id"])["status"], "running")
        queue.reply(call["id"], "editor", execution["lease"], {"success": True})
        call2 = queue.submit("write", {})
        preview2 = queue.poll("editor")["call"]
        queue.reply(call2["id"], "editor", preview2["lease"], {"success": False})
        self.assertEqual(queue.list_approvals()["approvals"][0]["id"], call2["id"])

    def test_content_paths_are_checked_before_approval_and_again_on_approve(self):
        queue = EditorToolQueue()
        catalog = {"tools": [{"name": "write", "class": "write"}]}
        queue.register("editor", catalog, ["/Game/Allowed"])
        for path in ["/Engine/Cube", "/Game/AllowedOther/Cube", "/Game/Allowed/../Other", "C:/Files", "/Game/Allowed.Other"]:
            with self.assertRaises(ValueError):
                queue.submit("write", {"destination_path": path})
        self.assertFalse(queue.calls)
        call = queue.submit("write", {"sequence_path": "/Game/Allowed/Sequence.Sequence"})
        queue.register("editor", catalog, [])
        with self.assertRaises(ValueError):
            queue.approve(call["id"])
        self.assertEqual(queue.get(call["id"])["status"], "waiting_approval")

    def test_only_declared_content_write_targets_are_restricted(self):
        queue = EditorToolQueue()
        queue.register("editor", {"tools": [
            {"name": "spawn_actor", "class": "write", "write_path_arguments": []},
            {"name": "set_actor_transform", "class": "write", "write_path_arguments": []},
            {"name": "duplicate_asset", "class": "write", "write_path_arguments": ["destination_path"]},
            {"name": "set_keyframes", "class": "write", "write_path_arguments": ["sequence_path"]},
            {"name": "save_assets", "class": "write", "write_path_arguments": ["packages"]},
            {"name": "rename_asset", "class": "write", "write_path_arguments": ["source_path", "destination_path"]},
            {"name": "compile_blueprint", "class": "write", "write_path_arguments": ["asset_path", "blueprint_path"]},
        ]}, ["/Game/NexusTests"])
        for tool, args in [
            ("spawn_actor", {"class_path": "/Script/Engine.StaticMeshActor", "asset_path": "/Engine/BasicShapes/Sphere"}),
            ("set_actor_transform", {"actor_path": "Nexus_TestCube", "location": {"z": 200}}),
            ("set_actor_transform", {"actor_path": "/Game/OtherMap.OtherMap:PersistentLevel.Cube"}),
            ("duplicate_asset", {"source_path": "/Engine/Source", "destination_path": "/Game/NexusTests/Copy"}),
            ("compile_blueprint", {"asset_path": "/Game/NexusTests/BP_Test"}),
            ("compile_blueprint", {"blueprint_path": "/Game/NexusTests/BP_Test"}),
        ]:
            self.assertEqual(queue.submit(tool, args)["status"], "waiting_approval")
        count = len(queue.calls)
        for tool, args in [
            ("set_keyframes", {"sequence_path": "/Game/Elsewhere/Sequence"}),
            ("duplicate_asset", {"source_path": "/Engine/Source", "destination_path": "/Game/Elsewhere/Copy"}),
            ("save_assets", {"packages": ["/Game/NexusTests/Sequence", "/Game/Elsewhere/Sequence"]}),
            ("rename_asset", {"source_path": "/Game/Elsewhere/Source", "destination_path": "/Game/NexusTests/Renamed"}),
            ("compile_blueprint", {"asset_path": "/Game/Elsewhere/BP_Test"}),
            ("compile_blueprint", {"blueprint_path": "/Game/Elsewhere/BP_Test"}),
        ]:
            with self.assertRaisesRegex(ValueError, "outside"):
                queue.submit(tool, args)
        self.assertEqual(len(queue.calls), count)
        allowed = queue.submit("save_assets", {"packages": ["/Game/NexusTests/Sequence"]})
        queue.approve(allowed["id"])
        self.assertEqual(queue.get(allowed["id"])["status"], "queued")

    def test_write_path_metadata_is_validated_and_custom_arguments_are_checked(self):
        queue = EditorToolQueue()
        for targets in ["destination_path", [1], [""], None]:
            with self.assertRaisesRegex(ValueError, "write path"):
                queue.register("editor", {"tools": [{"name": "custom", "class": "write", "write_path_arguments": targets}]})
        queue.register("editor", {"tools": [{"name": "custom", "class": "write", "write_path_arguments": ["output"]}]}, ["/Game/NexusTests"])
        self.assertEqual(queue.catalog()["tools"][0]["write_path_arguments"], ["output"])
        with self.assertRaisesRegex(ValueError, "outside"):
            queue.submit("custom", {"output": "/Game/Elsewhere/Asset"})
        self.assertEqual(queue.submit("custom", {"output": "/Game/NexusTests/Asset"})["status"], "waiting_approval")

    def test_cli_tool_events_are_normalized(self):
        for kind, expected in [("item.started", "tool_call"), ("item.completed", "tool_result")]:
            result = decode_event("codex", {"type": kind, "item": {"type": "mcp_tool_call", "id": "one", "tool": "get_selection"}})
            self.assertEqual(result["tools"][0]["type"], expected)
            self.assertEqual(result["tools"][0]["name"], "get_selection")
        result = decode_event("claude", {"type": "assistant", "message": {"content": [{"type": "tool_use", "id": "two", "name": "get_selection", "input": {}}]}})
        self.assertEqual(result["tools"][0]["type"], "tool_call")
        result = decode_event("claude", {"type": "user", "message": {"content": [{"type": "tool_result", "tool_use_id": "two", "content": "ok"}]}})
        self.assertEqual(result["tools"][0]["type"], "tool_result")
        gem_call = decode_event("gemini", {"event": "step_update", "step_update": {"step_index": 3, "state": "ACTIVE", "step_type": "tool", "tool_name": "get_selection", "tool_info": {}}})
        self.assertEqual(gem_call["tools"][0]["type"], "tool_call")
        self.assertEqual(gem_call["tools"][0]["name"], "get_selection")
        gem_res = decode_event("gemini", {"event": "step_update", "step_update": {"step_index": 3, "state": "DONE", "step_type": "tool", "tool_name": "get_selection", "tool_info": {"result": "ok"}}})
        self.assertEqual(gem_res["tools"][0]["type"], "tool_result")

    def test_claude_editor_write_mode_has_no_file_mutation_tools(self):
        self.release.set()
        self.state.editor_channel.register("editor", {"tools": [{"name": "get_selection", "class": "read"}, {"name": "set_actor_transform", "class": "write"}]})
        captured = []
        self.state.runner = lambda provider, job, *args: captured.append(job) or ""
        call = self.state.submit(self.request(["claude"], mode="workspace-write"))[0]
        self.wait_terminal(call["id"])
        args = build_command({"transport": "claude"}, "claude.exe", captured[0], "")
        allowed = args[args.index("--allowedTools") + 1].split(",")
        self.assertIn("mcp__nexus__set_actor_transform", allowed)
        for forbidden in ["Edit", "Write", "Bash", "NotebookEdit"]:
            self.assertNotIn(forbidden, allowed)
        read = self.state.submit(self.request(["claude"], conversation="read"))[0]
        self.wait_terminal(read["id"])
        self.assertNotIn("set_actor_transform", captured[1]["editor_tools"])

    def test_codex_resume_rebinds_permissions_and_required_nexus_server(self):
        for mode in ("read-only", "workspace-write"):
            job = {"mode": mode, "editor_tools": ["get_selection", "set_actor_transform"],
                   "state_dir": self.directory.name}
            args = build_command({"transport": "codex"}, "codex.exe", job, "existing-read-session")
            child_args = args[args.index("resume") + 2:]
            self.assertIn('sandbox_mode=' + json.dumps(mode), child_args)
            self.assertIn('mcp_servers.nexus.required=true', child_args)
            self.assertIn('mcp_servers.nexus.enabled=true', child_args)
            self.assertIn('features.apps=false', child_args)
            mcp_args = json.loads(next(a.split("=", 1)[1] for a in child_args if a.startswith("mcp_servers.nexus.args=")))
            self.assertEqual("--read-only" in mcp_args, mode == "read-only")
            self.assertIn(self.directory.name, mcp_args)

    def test_read_only_mcp_hides_and_rejects_write_tools(self):
        output = io.StringIO()
        mcp = NexusMCPServer(stdout=output, read_only=True)
        catalog = {"connected": True, "tools": [{"name": "read", "class": "read"}, {"name": "write", "class": "write"}]}
        with patch("mcp_server.bridge_request", return_value=catalog) as request:
            mcp.handle_tools_list(1)
            self.assertEqual([t["name"] for t in json.loads(output.getvalue())["result"]["tools"]], ["read"])
            output.seek(0)
            output.truncate()
            mcp.handle_tools_call(2, {"name": "write", "arguments": {}})
            self.assertTrue(json.loads(output.getvalue())["result"]["isError"])
            self.assertTrue(all(c.args[0] == "GET" for c in request.call_args_list))
        for transport in ["claude", "codex"]:
            args = build_command({"transport": transport}, "cli.exe", {"mode": "read-only", "editor_tools": ["read"]}, "")
            self.assertIn("--read-only", " ".join(args))

    def test_tool_events_persist_with_collapsible_history_marker(self):
        self.release.set()
        def runner(provider, job, session, emit, cancelled):
            emit("tool_call", '{"name":"get_selection"}')
            emit("tool_result", '{"name":"get_selection","data":{}}')
            return "session"
        self.state.runner = runner
        identifier = self.state.submit(self.request(["codex"]))[0]["id"]
        result = self.wait_terminal(identifier)
        self.assertEqual([e["type"] for e in result["events"]][:2], ["tool_call", "tool_result"])
        transcript = self.state.get_conversation("chat")["transcript"]
        self.assertIn("🔧 tool_call", transcript)
        self.assertIn("🔧 tool_result", transcript)

    def test_changed_allowlist_blocks_already_approved_write(self):
        queue = EditorToolQueue()
        catalog = {"tools": [{"name": "write", "class": "write"}]}
        queue.register("editor", catalog)
        call = queue.submit("write", {"sequence_path": "/Game/Asset.Asset"})
        queue.approve(call["id"])
        queue.register("editor", catalog, [])
        self.assertIsNone(queue.poll("editor")["call"])
        self.assertEqual(queue.get(call["id"])["status"], "failed")

    def test_shutdown_requires_pairing_and_stops_server(self):
        server = NexusServer(("127.0.0.1", 0), self.state, "shutdown-test")
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            for auth, status in [("wrong", 401), ("shutdown-test", 403), (server.editor_token, 200)]:
                conn = http.client.HTTPConnection("127.0.0.1", server.server_port, timeout=2)
                conn.request("POST", "/v1/shutdown", body="{}", headers={"Authorization": "Bearer " + auth, "Content-Type": "application/json"})
                response = conn.getresponse()
                self.assertEqual(response.status, status)
                response.read()
                conn.close()
            thread.join(2)
            self.assertFalse(thread.is_alive())
        finally:
            server.shutdown()
            server.server_close()

    def test_claimed_write_call_is_never_redelivered(self):
        from editor_channel import EditorToolQueue
        queue = EditorToolQueue()
        catalog = {"tools": [{"name": "set_actor_transform", "class": "write", "input_schema": {}},
                             {"name": "get_selection", "class": "read", "input_schema": {}}]}
        queue.register("editor", catalog)
        write = queue.submit("set_actor_transform", {})["id"]
        queue.approve(write)
        self.assertEqual(queue.poll("editor")["call"]["id"], write)
        read = queue.submit("get_selection", {})["id"]
        # Editor restarts and re-registers without replying: the claimed write must fail, not replay.
        queue.register("editor", catalog)
        self.assertEqual(queue.poll("editor")["call"]["id"], read)
        self.assertEqual(queue.get(write)["status"], "failed")
        self.assertIn("outcome unknown", queue.get(write)["result"]["error"])

    def test_write_tool_approval_and_execution_flow(self):
        token = "test_token_approval_flow"
        server = NexusServer(("127.0.0.1", 0), self.state, token)
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        def request(route, body=None):
            connection = http.client.HTTPConnection("127.0.0.1", server.server_port, timeout=2)
            headers = {"Content-Type": "application/json", "Authorization": "Bearer " + server.editor_token}
            connection.request("POST" if body is not None else "GET", route,
                               body=json.dumps(body) if body is not None else None, headers=headers)
            response = connection.getresponse()
            result = (response.status, json.loads(response.read()))
            connection.close()
            return result
        try:
            # Register editor with write tool
            catalog = {"tools": [
                {"name": "set_actor_transform", "class": "write", "description": "Set actor transform", "input_schema": {"type": "object"}}
            ]}
            self.assertEqual(request("/v1/editor/catalog", {"editor_id": "editor-write", "catalog": catalog})[0], 200)
            self.state.set_write_policy("editor-write", True)

            # Submit write call -> enters waiting_approval
            call_resp = request("/v1/editor/calls", {"tool": "set_actor_transform", "arguments": {"actor_path": "/Game/Actor"}})
            self.assertEqual(call_resp[0], 200)
            call_id = call_resp[1]["id"]
            self.assertEqual(call_resp[1]["status"], "waiting_approval")

            # Check GET /v1/editor/approvals
            appr_resp = request("/v1/editor/approvals")
            self.assertEqual(appr_resp[0], 200)
            self.assertEqual(len(appr_resp[1]["approvals"]), 1)
            self.assertEqual(appr_resp[1]["approvals"][0]["id"], call_id)
            self.assertEqual(appr_resp[1]["approvals"][0]["tool"], "set_actor_transform")

            # Editor polls before approval -> should NOT receive the call
            poll1 = request("/v1/editor/poll", {"editor_id": "editor-write"})
            self.assertEqual(poll1[0], 200)
            self.assertIsNone(poll1[1]["call"])

            # User approves via POST /v1/editor/calls/<id>/approve
            approve_resp = request(f"/v1/editor/calls/{call_id}/approve", {})
            self.assertEqual(approve_resp[0], 200)
            self.assertEqual(approve_resp[1]["status"], "queued")

            # Approvals list is now empty
            self.assertEqual(len(request("/v1/editor/approvals")[1]["approvals"]), 0)

            # Now editor poll claims the approved call
            poll2 = request("/v1/editor/poll", {"editor_id": "editor-write"})
            self.assertEqual(poll2[0], 200)
            self.assertIsNotNone(poll2[1]["call"])
            self.assertEqual(poll2[1]["call"]["id"], call_id)

            # Editor replies
            reply_resp = request("/v1/editor/reply", {
                "editor_id": "editor-write",
                "id": call_id,
                "lease": poll2[1]["call"]["lease"],
                "result": {"success": True, "summary": "Actor moved", "data": {}}
            })
            self.assertEqual(reply_resp[0], 200)

            # Call is completed
            final_call = request(f"/v1/editor/calls/{call_id}")
            self.assertEqual(final_call[1]["status"], "completed")
            self.assertTrue(final_call[1]["result"]["success"])
        finally:
            server.shutdown()
            server.server_close()
            thread.join(timeout=2)

    def test_write_tool_rejection_flow(self):
        token = "test_token_rejection_flow"
        server = NexusServer(("127.0.0.1", 0), self.state, token)
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        def request(route, body=None):
            connection = http.client.HTTPConnection("127.0.0.1", server.server_port, timeout=2)
            headers = {"Content-Type": "application/json", "Authorization": "Bearer " + server.editor_token}
            connection.request("POST" if body is not None else "GET", route,
                               body=json.dumps(body) if body is not None else None, headers=headers)
            response = connection.getresponse()
            result = (response.status, json.loads(response.read()))
            connection.close()
            return result
        try:
            catalog = {"tools": [
                {"name": "set_actor_transform", "class": "write", "description": "Set transform", "input_schema": {"type": "object"}}
            ]}
            request("/v1/editor/catalog", {"editor_id": "editor-rej", "catalog": catalog})
            self.state.set_write_policy("editor-rej", True)
            call_resp = request("/v1/editor/calls", {"tool": "set_actor_transform", "arguments": {}})
            call_id = call_resp[1]["id"]
            self.assertEqual(call_resp[1]["status"], "waiting_approval")

            # Reject with reason
            rej_resp = request(f"/v1/editor/calls/{call_id}/reject", {"reason": "Declined by user"})
            self.assertEqual(rej_resp[0], 200)
            self.assertEqual(rej_resp[1]["status"], "failed")

            # Check call status
            call_status = request(f"/v1/editor/calls/{call_id}")
            self.assertEqual(call_status[1]["status"], "failed")
            self.assertIn("Declined by user", call_status[1]["result"]["error"])

            # Approvals list is empty
            self.assertEqual(len(request("/v1/editor/approvals")[1]["approvals"]), 0)

            # Cannot approve already rejected call
            self.assertEqual(request(f"/v1/editor/calls/{call_id}/approve", {})[0], 400)
        finally:
            server.shutdown()
            server.server_close()
            thread.join(timeout=2)

    def test_write_tool_approval_timeout(self):
        now = [100.0]
        queue = EditorToolQueue(clock=lambda: now[0])
        catalog = {"tools": [
            {"name": "set_actor_transform", "class": "write", "description": "Set transform", "input_schema": {}}
        ]}
        queue.register("editor-timeout", catalog)
        call = queue.submit("set_actor_transform", {})
        call_id = call["id"]
        self.assertEqual(call["status"], "waiting_approval")
        self.assertEqual(len(queue.list_approvals()["approvals"]), 1)

        # Advance clock by 301 seconds (past 300s approval deadline)
        now[0] += 301.0
        queue.expire()

        call_info = queue.get(call_id)
        self.assertEqual(call_info["status"], "failed")
        self.assertIn("timed out", call_info["result"]["error"])
        self.assertEqual(len(queue.list_approvals()["approvals"]), 0)
        with self.assertRaises(ValueError):
            queue.approve(call_id)

    def test_mcp_server_write_tool_call_flow_approve_and_reject(self):
        token = "test_token_mcp_write_tool"
        server = NexusServer(("127.0.0.1", 0), self.state, token)
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            pairing = {"protocol_version": 1, "url": f"http://127.0.0.1:{server.server_port}", "token": token}
            (Path(self.directory.name) / "bridge.json").write_text(json.dumps(pairing), encoding="utf-8")

            self.state.register_editor("editor-mcp", {
                "tools": [
                    {"name": "set_actor_transform", "class": "write", "description": "Set transform", "input_schema": {"type": "object"}}
                ]
            })

            self.state.set_write_policy("editor-mcp", True)

            # Case 1: Approval flow
            def approval_and_editor_worker():
                deadline = time.time() + 5
                approved = False
                while time.time() < deadline:
                    if not approved:
                        approvals = self.state.editor_channel.list_approvals()["approvals"]
                        if approvals:
                            self.state.editor_channel.approve(approvals[0]["id"])
                            approved = True
                    else:
                        poll = self.state.editor_channel.poll("editor-mcp")
                        call = poll.get("call")
                        if call:
                            self.state.editor_channel.reply(call["id"], "editor-mcp", call["lease"], {
                                "success": True,
                                "summary": "Actor transform set",
                                "data": {"x": 100, "y": 200, "z": 300}
                            })
                            return
                    time.sleep(0.02)

            t = threading.Thread(target=approval_and_editor_worker, daemon=True)
            t.start()

            out = io.StringIO()
            mcp = NexusMCPServer(state_dir=self.directory.name, stdout=out, call_timeout=5.0)
            mcp.process_message({
                "jsonrpc": "2.0",
                "id": 100,
                "method": "tools/call",
                "params": {"name": "set_actor_transform", "arguments": {"actor_path": "/Game/Actor"}}
            })
            resp = json.loads(out.getvalue())
            self.assertEqual(resp["id"], 100)
            self.assertFalse(resp["result"]["isError"])
            self.assertIn("Actor transform set", resp["result"]["content"][0]["text"])
            t.join(timeout=2)

            # Case 2: Rejection flow
            def rejection_worker():
                deadline = time.time() + 5
                while time.time() < deadline:
                    approvals = self.state.editor_channel.list_approvals()["approvals"]
                    if approvals:
                        self.state.editor_channel.reject(approvals[0]["id"], "Denied by user")
                        return
                    time.sleep(0.02)

            t_rej = threading.Thread(target=rejection_worker, daemon=True)
            t_rej.start()

            out_rej = io.StringIO()
            mcp_rej = NexusMCPServer(state_dir=self.directory.name, stdout=out_rej, call_timeout=5.0)
            mcp_rej.process_message({
                "jsonrpc": "2.0",
                "id": 101,
                "method": "tools/call",
                "params": {"name": "set_actor_transform", "arguments": {"actor_path": "/Game/Actor"}}
            })
            resp_rej = json.loads(out_rej.getvalue())
            self.assertEqual(resp_rej["id"], 101)
            self.assertTrue(resp_rej["result"]["isError"])
            self.assertIn("Denied by user", resp_rej["result"]["content"][0]["text"])
            t_rej.join(timeout=2)
        finally:
            server.shutdown()
            server.server_close()
            thread.join(timeout=2)

    def test_gemini_discovery_and_environment(self):
        root = Path(self.directory.name) / "agy/bin"
        root.mkdir(parents=True)
        exe = root / "agy.exe"
        exe.write_bytes(b"placeholder")
        with patch.dict(os.environ, {"LOCALAPPDATA": self.directory.name}), \
             patch("providers.shutil.which", return_value=None):
            found = locate_executable({"transport": "gemini"})
            self.assertEqual(found, str(exe))
        # Account environment strips API keys
        dirty = {"GEMINI_API_KEY": "secret-123", "GEMINI_MODEL": "pro", "GOOGLE_API_KEY": "google-secret", "PATH": "C:/bin"}
        cleaned = account_environment(dirty)
        self.assertNotIn("GEMINI_API_KEY", cleaned)
        self.assertNotIn("GEMINI_MODEL", cleaned)
        self.assertNotIn("GOOGLE_API_KEY", cleaned)
        self.assertEqual(cleaned["PATH"], "C:/bin")

    def test_gemini_account_status_and_verification(self):
        from providers import account_status
        # 1. Google account authenticated
        with patch("providers.subprocess.run", return_value=SimpleNamespace(returncode=0, stdout="gemini-3.8-flash-high\tGemini")):
            self.assertEqual(account_status("gemini", "agy.exe", {}, self.directory.name), "google")
            verify_account("gemini", "agy.exe", {}, self.directory.name)

        # 2. API key rejected
        with patch("providers.subprocess.run", return_value=SimpleNamespace(returncode=0, stdout="API KEY in use for auth")):
            self.assertEqual(account_status("gemini", "agy.exe", {}, self.directory.name), "api")
            with self.assertRaisesRegex(RuntimeError, "Account login required"):
                verify_account("gemini", "agy.exe", {}, self.directory.name)

        # 3. Signed out rejected
        with patch("providers.subprocess.run", return_value=SimpleNamespace(returncode=1, stdout="not logged in")):
            self.assertEqual(account_status("gemini", "agy.exe", {}, self.directory.name), "signed_out")
            with self.assertRaisesRegex(RuntimeError, "Account login required"):
                verify_account("gemini", "agy.exe", {}, self.directory.name)

    def test_gemini_command_building_and_mcp_config(self):
        job = {
            "mode": "read-only",
            "model": "gemini-3.8-flash-high",
            "effort": "high",
            "editor_tools": ["get_selection", "list_level_actors"],
            "state_dir": self.directory.name,
            "workspace": self.directory.name,
        }
        with patch("providers.gemini_mcp_authorized", return_value=False):
            with self.assertRaisesRegex(RuntimeError, "Nexus MCP permission has not been configured"):
                build_command({"transport": "gemini"}, "agy.exe", job, "session-gem-1")
        with patch("providers.gemini_mcp_authorized", return_value=True), patch("providers.ensure_gemini_mcp") as configure:
            args = build_command({"transport": "gemini"}, "agy.exe", job, "session-gem-1")
            configure.assert_not_called()
        self.assertIn("--output-format", args)
        self.assertIn("stream-json", args)
        self.assertIn("--disable-slash-commands", args)
        self.assertIn("--mode", args)
        self.assertIn("plan", args)
        self.assertIn("--conversation", args)
        self.assertIn("session-gem-1", args)
        self.assertIn("--model", args)
        self.assertIn("gemini-3.8-flash-high", args)
        self.assertIn("--effort", args)
        self.assertIn("high", args)
        self.assertIn("--input-format", args)
        self.assertEqual(args[args.index("--input-format") + 1], "stream-json")
        self.assertNotIn("--print", args)
        self.assertNotIn("--dangerously-skip-permissions", args)
        self.assertIn("--sandbox", args)

        read_folder = Path(job["_gemini_cwd"])
        definition = json.loads((read_folder / ".agents/agents/nexus-editor.md").read_text(encoding="utf-8").split("---")[1])
        self.assertEqual(definition["tools"], ["view_file"])
        self.assertFalse(definition["inheritCustomizations"])
        self.assertFalse(definition["subagent"])
        server = definition["mcpServers"][0]
        self.assertEqual(server["name"], gemini_server_name(self.directory.name))
        self.assertIn("--read-only", server["args"])
        job_write = {**job, "mode": "workspace-write"}
        with patch("providers.gemini_mcp_authorized", return_value=True):
            write_args = build_command({"transport": "gemini"}, "agy.exe", job_write, "")
        self.assertNotEqual(read_folder, Path(job_write["_gemini_cwd"]))
        self.assertIn("accept-edits", write_args)
        write_definition = json.loads((Path(job_write["_gemini_cwd"]) / ".agents/agents/nexus-editor.md").read_text(encoding="utf-8").split("---")[1])
        self.assertNotIn("--read-only", write_definition["mcpServers"][0]["args"])
        self.assertEqual(write_definition["tools"], ["view_file"])

    def test_gemini_decode_lifecycle_events(self):
        init_ev = decode_event("gemini", {"event": "init", "conversation_id": "test-gemini-session"})
        self.assertEqual(init_ev.get("session_id"), "test-gemini-session")

        success_ev = decode_event("gemini", {"event": "result", "result": {
            "status": "SUCCESS", "conversation_id": "test-gemini-session", "response": "Gemini response text"
        }})
        self.assertTrue(success_ev.get("complete"))
        self.assertEqual(success_ev.get("text"), "Gemini response text")
        self.assertEqual(success_ev.get("session_id"), "test-gemini-session")

        error_ev = decode_event("gemini", {"event": "result", "result": {"status": "ERROR", "error": "Model quota exhausted"}})
        self.assertEqual(error_ev.get("error"), "Model quota exhausted")
        denied = decode_event("gemini", {"event": "result", "result": {"status": "SUCCESS", "denied_actions": [{"action": "mcp"}]}})
        self.assertIn("permission denied", denied["error"])

        mcp_call = decode_event("gemini", {
            "event": "step_update",
            "step_update": {
                "step_index": 2,
                "state": "ACTIVE",
                "step_type": "tool",
                "tool_name": "call_mcp_tool",
                "tool_info": {
                    "name": "call_mcp_tool",
                    "parameters": {
                        "ServerName": "nexus",
                        "ToolName": "set_actor_transform",
                        "Arguments": {"actor": "Nexus_TestCube"}
                    }
                }
            }
        })
        self.assertEqual(mcp_call["tools"][0]["name"], "set_actor_transform")
        self.assertEqual(mcp_call["tools"][0]["type"], "tool_call")

    def test_gemini_native_guard_prevents_process_start(self):
        job = {"prompt": "Hello Gemini CLI", "workspace": self.directory.name,
               "mode": "read-only", "context": {}, "deadline": time.time() + 5}
        events = []
        with patch("providers.subprocess.Popen") as process:
            with self.assertRaisesRegex(RuntimeError, "Nexus MCP permission has not been configured"):
                run_cli({"transport": "gemini"}, job, "", lambda kind, text: events.append((kind, text)), lambda: False)
            process.assert_not_called()
        self.assertEqual(events, [])

    def test_gemini_stdin_uses_native_event_user_protocol(self):
        script = Path(self.directory.name) / "native_stream_probe.py"
        script.write_text(
            "import sys,json\n"
            "message=json.loads(sys.stdin.readline())\n"
            "assert message['event']=='user'\n"
            "assert isinstance(message['message']['content'],str)\n"
            "print(json.dumps({'event':'result','result':{'status':'SUCCESS','response':message['message']['content'],'conversation_id':'synthetic-session'}}),flush=True)\n",
            encoding="utf-8")
        job = {"prompt": "NEXUS_PROTOCOL_PROBE", "workspace": self.directory.name,
               "state_dir": self.directory.name, "mode": "read-only", "context": {}, "deadline": time.time() + 5}
        events = []
        with patch("providers.gemini_mcp_authorized", return_value=True), \
             patch("providers.locate_executable", return_value=sys.executable), \
             patch("providers.verify_account"), \
             patch("providers.build_command", return_value=[sys.executable, str(script)]):
            session = run_cli({"transport": "gemini"}, job, "", lambda kind, value: events.append((kind, value)), lambda: False)
        self.assertEqual(session, "synthetic-session")
        self.assertIn(("message", "NEXUS_PROTOCOL_PROBE"), events)


if __name__ == "__main__":
    unittest.main()
