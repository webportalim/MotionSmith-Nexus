"""Token-protected Editor queue with explicit write approval and separate previews."""
import copy
import json
import os
from pathlib import Path
import threading
import time
import uuid


class EditorToolQueue:
    def __init__(self, clock=time.monotonic, directory=None, restore_history=True):
        self.lock = threading.RLock()
        self.clock = clock
        self.editor = None
        self.calls = {}
        self.journal = Path(directory) / "editor-calls.json" if directory is not None else None
        if restore_history and self.journal and self.journal.exists():
            self.calls = json.loads(self.journal.read_text(encoding="utf-8"))
            self.interrupt()

    def _persist(self):
        # Description polling must not grow the journal for the lifetime of the Editor.
        for key in list(self.calls)[:-32]:
            if len(self.calls) < 200:
                break
            call = self.calls[key]
            if call.get("kind") == "describe_task" and call["status"] in {"completed", "failed"} and not call.get("recovery_pending"):
                del self.calls[key]
        if self.journal:
            temporary = self.journal.with_suffix(".json.tmp")
            temporary.write_text(json.dumps(self.calls, ensure_ascii=False), encoding="utf-8")
            os.replace(temporary, self.journal)

    @staticmethod
    def _interrupted(call):
        call["interrupted_status"] = call["status"]
        call["recovery_pending"] = True
        call["status"] = "failed"
        call["result"] = {"success": False, "error": "Editor session ended before this call completed; outcome unknown. Check the scene before rerunning.", "data": {}}

    def interrupt(self):
        with self.lock:
            for call in self.calls.values():
                if call["status"] in {"queued", "running", "waiting_approval"}:
                    self._interrupted(call)
            self._persist()

    def recoveries(self):
        with self.lock:
            return [copy.deepcopy(call) for call in self.calls.values() if call.get("recovery_pending")]

    def resolve_recovery(self, identifier, rerun=False):
        with self.lock:
            old = self.calls[identifier]
            if not old.get("recovery_pending"):
                raise ValueError("Recovery item has already been handled")
            result = self.submit(old["tool"], old["arguments"]) if rerun else {"dismissed": True}
            old["recovery_pending"] = False
            self._persist()
            return result

    def expire(self):
        with self.lock:
            changed = False
            now = self.clock()
            online = self.editor and now - self.editor["seen"] < 30
            for call in self.calls.values():
                if call["status"] in {"queued", "running"} and (not online or now >= call["deadline"]):
                    if not online:
                        self._interrupted(call)
                    call["status"] = "failed"
                    call["result"] = {"success": False, "error": "Editor disconnected or tool call timed out", "data": {}}
                    changed = True
                elif call["status"] == "waiting_approval":
                    if now >= call["deadline"]:
                        call["status"] = "failed"
                        call["result"] = {"success": False, "error": "Tool call approval timed out", "data": {}}
                        changed = True
                    elif not online:
                        self._interrupted(call)
                        call["status"] = "failed"
                        call["result"] = {"success": False, "error": "Editor disconnected while waiting for approval", "data": {}}
                        changed = True
            if changed:
                self._persist()

    def register(self, identifier, catalog, allowed_paths=None):
        if not isinstance(identifier, str) or not identifier or len(identifier) > 128:
            raise ValueError("Invalid editor ID")
        if not isinstance(catalog, dict) or not isinstance(catalog.get("tools"), list) or len(catalog["tools"]) > 128:
            raise ValueError("Invalid tool catalog")
        allowed_paths = ["/Game"] if allowed_paths is None else allowed_paths
        if not isinstance(allowed_paths, list) or any(not isinstance(p, str) or not p.startswith("/") or ".." in p or "\\" in p for p in allowed_paths):
            raise ValueError("Invalid allowed content paths")
        tools = {}
        for entry in catalog["tools"]:
            if not isinstance(entry, dict) or not isinstance(entry.get("name"), str) or not 1 <= len(entry["name"]) <= 128:
                raise ValueError("Invalid tool descriptor")
            if entry.get("class") not in {"read", "write", "destructive"} or not isinstance(entry.get("input_schema", {}), dict):
                raise ValueError("Invalid tool class or schema")
            targets = entry.get("write_path_arguments", ["sequence_path", "destination_path", "blueprint_path", "packages"])
            if not isinstance(targets, list) or len(targets) > 128 or any(not isinstance(key, str) or not key or len(key) > 128 for key in targets):
                raise ValueError("Invalid write path arguments")
            if entry["name"] in tools:
                raise ValueError("Duplicate tool name")
            tools[entry["name"]] = copy.deepcopy(entry)
        with self.lock:
            self.expire()
            if self.editor and self.editor["id"] != identifier and self.clock() - self.editor["seen"] < 30:
                raise ValueError("Another Editor owns this channel")
            self.editor = {"id": identifier, "tools": tools, "seen": self.clock(), "allowed_paths": [p.rstrip("/") for p in allowed_paths]}
            return {"registered": True}

    def is_connected(self):
        with self.lock:
            return bool(self.editor and self.clock() - self.editor["seen"] < 30)

    def catalog(self):
        with self.lock:
            self.expire()
            connected = bool(self.editor and self.clock() - self.editor["seen"] < 30)
            return {"connected": connected, "tools": copy.deepcopy(list(self.editor["tools"].values())) if connected else []}

    def submit(self, tool, arguments, task_id=""):
        if tool == "undo_task":
            raise ValueError("Task undo requires the Editor task endpoint")
        if not isinstance(tool, str) or not isinstance(arguments, dict) or len(json.dumps(arguments)) > 64000:
            raise ValueError("Invalid tool call")
        if not isinstance(task_id, str) or len(task_id) > 128 or any(not (c.isascii() and (c.isalnum() or c in "_-")) for c in task_id):
            raise ValueError("Invalid task ID")
        with self.lock:
            self.expire()
            if not self.editor or self.clock() - self.editor["seen"] >= 30:
                raise ValueError("Editor is not connected")
            descriptor = self.editor["tools"].get(tool)
            if not descriptor:
                raise ValueError("Unknown Editor tool")
            if descriptor["class"] == "destructive":
                raise ValueError("Destructive Editor tools are disabled")
            if descriptor["class"] not in {"read", "write"}:
                raise ValueError("Write and destructive Editor tools are disabled")
            if descriptor["class"] == "write":
                self._check_paths(tool, arguments)
            if sum(c["status"] in {"queued", "running", "waiting_approval"} for c in self.calls.values()) >= 32:
                raise ValueError("Too many pending tool calls")
            for key in list(self.calls):
                if len(self.calls) < 200:
                    break
                if self.calls[key]["status"] in {"completed", "failed"} and not self.calls[key].get("recovery_pending"):
                    del self.calls[key]
            identifier = str(uuid.uuid4())
            is_write = descriptor["class"] == "write"
            if is_write and self.undo_pending():
                raise ValueError("Task undo is in progress")
            status = "waiting_approval" if is_write else "queued"
            deadline = self.clock() + (300 if is_write else 60)
            self.calls[identifier] = {
                "id": identifier,
                "tool": tool,
                "class": descriptor["class"],
                "task_id": task_id,
                "arguments": copy.deepcopy(arguments),
                "editor_id": self.editor["id"],
                "status": status,
                "deadline": deadline,
                "lease": str(uuid.uuid4()),
                "result": None,
                "approved": False,
                "preview": None,
                "preview_status": "queued" if is_write and descriptor.get("supports_preview") else "unsupported",
                "preview_lease": str(uuid.uuid4()),
            }
            self._persist()
            return {"id": identifier, "status": status}

    def undo_pending(self):
        with self.lock:
            return any(c.get("kind") == "undo_task" and c["status"] in {"queued", "running"}
                       for c in self.calls.values())

    def submit_task(self, kind, task_id):
        if kind not in {"describe_task", "undo_task"} or not isinstance(task_id, str) or not task_id or len(task_id) > 128 or any(not (c.isascii() and (c.isalnum() or c in "_-")) for c in task_id):
            raise ValueError("Invalid task request")
        with self.lock:
            self.expire()
            if not self.is_connected():
                raise ValueError("Editor is not connected")
            active = [c for c in self.calls.values() if c["status"] in {"queued", "running", "waiting_approval"}]
            if len(active) >= 32:
                raise ValueError("Too many pending tool calls")
            if kind == "undo_task" and any(c.get("class") == "write" for c in active):
                raise ValueError("Finish pending Editor writes before undoing a task")
            identifier = str(uuid.uuid4())
            self.calls[identifier] = {
                "id": identifier, "kind": kind, "tool": kind, "task_id": task_id,
                "class": "write" if kind == "undo_task" else "read", "arguments": {},
                "editor_id": self.editor["id"], "status": "queued", "deadline": self.clock() + 60,
                "lease": str(uuid.uuid4()), "result": None, "approved": True,
                "preview": None, "preview_status": "unsupported", "preview_lease": str(uuid.uuid4()),
            }
            self._persist()
            return {"id": identifier, "status": "queued"}

    def list_approvals(self):
        with self.lock:
            self.expire()
            approvals = []
            for call in self.calls.values():
                if call["status"] == "waiting_approval":
                    approvals.append({
                        "id": call["id"],
                        "tool": call["tool"],
                        "task_id": call["task_id"],
                        "arguments": copy.deepcopy(call["arguments"]),
                        "status": call["status"],
                        "deadline": call["deadline"],
                        "preview": copy.deepcopy(call["preview"]),
                    })
            return {"approvals": approvals}

    def approve(self, identifier):
        with self.lock:
            self.expire()
            if identifier not in self.calls:
                raise KeyError("Unknown tool call")
            call = self.calls[identifier]
            if call["status"] != "waiting_approval":
                raise ValueError("Tool call is not waiting for approval")
            self._check_paths(call["tool"], call["arguments"])
            call["status"] = "queued"
            call["approved"] = True
            call["deadline"] = self.clock() + 60
            self._persist()
            return {"id": identifier, "status": "queued"}

    def reject(self, identifier, reason=None):
        with self.lock:
            self.expire()
            if identifier not in self.calls:
                raise KeyError("Unknown tool call")
            call = self.calls[identifier]
            if call["status"] != "waiting_approval":
                raise ValueError("Tool call is not waiting for approval")
            err_msg = reason.strip() if (isinstance(reason, str) and reason.strip()) else "Tool call rejected by user"
            call["status"] = "failed"
            call["result"] = {"success": False, "error": err_msg, "data": {}}
            self._persist()
            return {"id": identifier, "status": "failed"}

    def poll(self, identifier):
        with self.lock:
            self.expire()
            if not self.editor or self.editor["id"] != identifier or self.clock() - self.editor["seen"] >= 30:
                raise ValueError("Editor registration required")
            self.editor["seen"] = self.clock()
            for call in self.calls.values():
                if call["editor_id"] == identifier and call["status"] == "waiting_approval" and call["preview_status"] in {"queued", "running"}:
                    call["preview_status"] = "running"
                    self._persist()
                    return {"call": {"id": call["id"], "tool": call["tool"], "task_id": call["task_id"], "arguments": copy.deepcopy(call["arguments"]), "lease": call["preview_lease"], "kind": "preview"}}
            for status in ("running", "queued"):
                for call in self.calls.values():
                    if call["editor_id"] == identifier and call["status"] == status:
                        if call.get("kind") in {"describe_task", "undo_task"}:
                            if call["kind"] == "undo_task" and status == "running":
                                self._interrupted(call)  # An undo is a write too; never redeliver it.
                                self._persist()
                                continue
                            call["status"] = "running"
                            self._persist()
                            return {"call": {k: copy.deepcopy(call[k]) for k in ("id", "kind", "task_id", "lease", "arguments")}}
                        descriptor = self.editor["tools"].get(call["tool"])
                        if not descriptor or descriptor["class"] not in {"read", "write"}:
                            call["status"] = "failed"
                            call["result"] = {"success": False, "error": "Tool is no longer registered or disabled", "data": {}}
                            self._persist()
                            continue
                        if descriptor["class"] == "write" and status == "running":
                            # A write already handed to the Editor may have been applied; never replay it.
                            call["status"] = "failed"
                            call["result"] = {"success": False, "error": "Editor restarted during a write; outcome unknown. Verify the Editor state before retrying.", "data": {}}
                            self._persist()
                            continue
                        if descriptor["class"] == "write":
                            try:
                                self._check_paths(call["tool"], call["arguments"])
                            except ValueError as error:
                                call["status"] = "failed"
                                call["result"] = {"success": False, "error": str(error), "data": {}}
                                self._persist()
                                continue
                        if descriptor["class"] == "write" and not call.get("approved"):
                            call["status"] = "failed"
                            call["result"] = {"success": False, "error": "Write tool requires user approval", "data": {}}
                            self._persist()
                            continue
                        call["status"] = "running"
                        self._persist()
                        return {"call": {k: copy.deepcopy(call[k]) for k in ("id", "tool", "task_id", "arguments", "lease")}}
            return {"call": None}

    def reply(self, identifier, editor_id, lease, result):
        if not isinstance(result, dict) or not isinstance(result.get("success"), bool) or len(json.dumps(result)) > 128000:
            raise ValueError("Invalid tool result")
        with self.lock:
            self.expire()
            call = self.calls[identifier]
            if call["editor_id"] == editor_id and call["preview_lease"] == lease:
                if call["preview_status"] == "completed":
                    if call["preview"] != result:
                        raise ValueError("Tool call is no longer active")
                elif call["preview_status"] == "running":
                    call["preview"] = copy.deepcopy(result)
                    call["preview_status"] = "completed"
                else:
                    raise ValueError("Preview was not claimed")
                self._persist()
                return {"accepted": True}
            if call["editor_id"] != editor_id or call["lease"] != lease:
                raise ValueError("Tool call owner or lease mismatch")
            if call["status"] in {"completed", "failed"}:
                if call["result"] == result:
                    return {"accepted": True}
                raise ValueError("Tool call is no longer active")
            if call["status"] != "running":
                raise ValueError("Tool call was not claimed")
            call["result"] = copy.deepcopy(result)
            call["status"] = "completed" if result["success"] else "failed"
            self._persist()
            return {"accepted": True}

    def _check_paths(self, tool, arguments):
        descriptor = self.editor["tools"].get(tool)
        if not descriptor:
            raise ValueError("Tool is no longer registered")
        keys = set(descriptor.get("write_path_arguments", ["sequence_path", "destination_path", "blueprint_path", "packages"]))
        if tool in {"create_blueprint", "compile_blueprint", "add_blueprint_variable", "add_blueprint_function_call"}:
            keys.update(("asset_path", "blueprint_path"))
        for key in keys:
            if key not in arguments:
                continue
            value = arguments[key]
            paths = value if isinstance(value, list) else [value]
            for path in paths:
                if not isinstance(path, str) or ".." in path or "\\" in path or not any(path == root or path.startswith(root + "/") for root in self.editor["allowed_paths"]):
                    raise ValueError("Content path is outside the allowed project paths")

    def get(self, identifier):
        with self.lock:
            self.expire()
            return {k: copy.deepcopy(self.calls[identifier][k]) for k in ("id", "tool", "task_id", "status", "result")}
