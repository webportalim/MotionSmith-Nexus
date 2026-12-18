"""Shared job, connector and conversation state; provider work runs off the HTTP thread."""
from __future__ import annotations

from concurrent.futures import ThreadPoolExecutor, wait
from datetime import datetime, timezone
import copy
import json
import os
from pathlib import Path
import threading
import time
import uuid

from providers import run_cli, model_catalog, validate_model, connection_details, connection_error, gemini_mcp_authorized
from editor_channel import EditorToolQueue
from task_files import capture_files, finish_files, restore_files
from captures import image_attachments

TERMINAL = {"completed", "failed", "cancelled"}
RELAY_TTL = 180
CONTEXT_BUDGET_BYTES = 32 * 1024


def context_size(context):
    return len(json.dumps(context, ensure_ascii=False, separators=(",", ":")).encode("utf-8"))


def trim_context(context):
    """Keep valid JSON and whole references; discard incidental context first."""
    if not isinstance(context, dict):
        raise ValueError("Invalid context")
    result = copy.deepcopy(context)
    original = context_size(result)
    if original <= CONTEXT_BUDGET_BYTES:
        return result
    result.pop("_context_budget", None)
    budget = {"truncated": True, "original_bytes": original,
              "budget_bytes": CONTEXT_BUDGET_BYTES, "omitted_items": 0}
    result["_context_budget"] = budget
    while context_size(result) > CONTEXT_BUDGET_BYTES:
        keys = [key for key in result if key not in {"attachments", "_context_budget"}]
        key = next((key for key in ("output_log", "selected_actors") if key in keys), None)
        if key is None:
            key = max(keys, key=lambda key: context_size({key: result[key]})) if keys else "attachments"
        value = result[key]
        if isinstance(value, list) and value:
            value.pop()
        else:
            del result[key]
        budget["omitted_items"] += 1
    return result


def write_json(path, value):
    temporary = path.with_suffix(path.suffix + ".tmp")
    temporary.write_text(json.dumps(value, ensure_ascii=False, indent=2), encoding="utf-8")
    os.replace(temporary, path)


class NexusState:
    def __init__(self, config, state_dir, runner=run_cli):
        self.providers = {p["id"]: p for p in config["providers"] if p.get("enabled", True)}
        if any(p["transport"] not in {"codex", "claude", "gemini", "relay"} for p in self.providers.values()):
            raise ValueError("Unknown provider transport")
        self.directory = Path(state_dir)
        self.directory.mkdir(parents=True, exist_ok=True)
        self.lock = threading.RLock()
        self.lifecycle_lock = threading.RLock()
        self.log_error = ""
        self.editor_channel = EditorToolQueue(directory=self.directory, restore_history=False)
        self.editor_was_connected = False
        self.runner = runner
        self.max_workers = max(1, min(8, config.get("max_workers", 4)))
        self.pool = ThreadPoolExecutor(max_workers=self.max_workers)
        self.job_futures = set()
        self.session_end_event = threading.Event()
        self.session_end_event.set()
        self.closed = False
        self.timeout = max(30, min(3600, config.get("job_timeout_seconds", 900)))
        self.connectors = {}
        self.connection_cache = {}
        self.connection_lock = threading.Lock()
        self.connection_models = {}
        self.connection_thread = None
        self.connection_stop = threading.Event()
        self.connection_wakeup = threading.Event()
        self.provider_errors = {}
        self.sessions = {}
        self.jobs = {}
        self.conversations = {}
        self.editor_run_id = ""
        self.last_ended_run_id = ""
        self.editor_session_started = 0.0
        self.editor_allow_edits = False
        self.ending_session = False
        # Conversation contents never cross bridge/Editor runs, including crash restarts.
        self._purge_session_files()
        self._persist()
        self._log("bridge_started")

    def _purge_session_files(self):
        # Keep login credentials, permissions and UI/provider preferences intact.
        import shutil
        for name in ("conversations.json", "jobs.json", "sessions.json", "editor-calls.json"):
            for suffix in ("", ".tmp"):
                (self.directory / (name + suffix)).unlink(missing_ok=True)
        for name in ("task-backups", "gemini-sessions", "captures"):
            path = self.directory / name
            if path.is_symlink() or (path.exists() and getattr(path.lstat(), "st_file_attributes", 0) & 0x400):
                raise ValueError("Session cleanup cannot cross links or junctions")
            if path.exists():
                shutil.rmtree(path)
        panel = self.directory / "panel.json"
        if panel.exists():
            try:
                data = json.loads(panel.read_text(encoding="utf-8-sig"))
            except ValueError:
                data = {}
            if not isinstance(data, dict):
                data = {}
            write_json(panel, {key: data[key] for key in ("workspace", "allow_edits", "provider_options") if key in data})
        with self.editor_channel.lock:
            self.editor_channel.calls.clear()
            self.editor_channel._persist()

    def request_session_end(self, expected_run_id=None):
        with self.lifecycle_lock:
            if expected_run_id and expected_run_id == self.last_ended_run_id and not self.editor_run_id:
                return {"accepted": True, "cleared": True}
            if expected_run_id is not None and (not expected_run_id or expected_run_id != self.editor_run_id):
                raise PermissionError("Editor run does not own this session")
            if self.ending_session:
                return {"accepted": True, "cleared": False}
            with self.lock:
                self.ending_session = True
                self.editor_allow_edits = False
                self.session_end_event.clear()
                for job in self.jobs.values():
                    if job["status"] not in TERMINAL:
                        job["status"] = "cancelled"
                    # No prompt or response survives a slow provider cancellation.
                    job.update(prompt="", context={}, events=[])
                self.conversations.clear()
                self.sessions.clear()
                self.editor_channel.interrupt()
                self.editor_channel.calls.clear()
                self.editor_channel.editor = None
                self.editor_channel._persist()
                self._persist()
                futures = set(self.job_futures)
            self.pool.shutdown(wait=False, cancel_futures=True)
            if all(future.done() for future in futures):
                self._finish_session_end()
            else:
                def finish():
                    _, pending = wait(futures, timeout=3)
                    if pending:
                        self._log("session_cleanup_waiting_for_workers", {"pending_count": len(pending)})
                        _, pending = wait(pending, timeout=2)
                        if pending:
                            self._log("session_cleanup_workers_timed_out", {"stuck_count": len(pending)})
                    self._finish_session_end()
                threading.Thread(target=finish, daemon=True).start()
            return {"accepted": True, "cleared": self.session_end_event.is_set()}

    def _finish_session_end(self):
        with self.lifecycle_lock:
            with self.lock:
                self.jobs.clear()
                self._purge_session_files()
                self._persist()
                self.last_ended_run_id = self.editor_run_id
                self.editor_run_id = ""
                self.job_futures.clear()
                if not self.closed:
                    self.pool = ThreadPoolExecutor(max_workers=self.max_workers)
                self.ending_session = False
                self.session_end_event.set()
            self._log("editor_session_cleared")

    def end_editor_session(self, expected_run_id=None):
        self.request_session_end(expected_run_id)
        self.session_end_event.wait(timeout=5)
        return {"cleared": self.session_end_event.is_set()}

    def set_write_policy(self, identifier, allow_edits):
        with self.lock:
            if self.ending_session or not identifier or identifier != self.editor_run_id:
                raise PermissionError("Editor run does not own this session")
            if not isinstance(allow_edits, bool):
                raise ValueError("allow_edits must be a boolean")
            self.editor_allow_edits = allow_edits
            if not allow_edits:
                for job in self.jobs.values():
                    if job["mode"] == "workspace-write" and job["status"] not in TERMINAL:
                        job["status"] = "cancelled"
                        self._event(job, "cancelled", "Allow edits was disabled")
                with self.editor_channel.lock:
                    for call in self.editor_channel.calls.values():
                        if call.get("class") == "write" and not call.get("kind") and call["status"] in {"queued", "waiting_approval"}:
                            call["status"] = "failed"
                            call["result"] = {"success": False, "error": "Allow edits is disabled", "data": {}}
                    self.editor_channel._persist()
                self._persist()
            return {"allow_edits": allow_edits}

    def require_write_permission(self, identifier):
        if self.ending_session or not identifier or identifier != self.editor_run_id or not self.editor_allow_edits:
            raise PermissionError("Allow edits is disabled for this Editor session")
        if not self.editor_channel.is_connected():
            raise PermissionError("Editor is not connected")

    def approve_editor(self, identifier):
        with self.lock:
            self.require_write_permission(self.editor_run_id)
            return self.editor_channel.approve(identifier)

    def _log(self, event, job=None):
        # Lifecycle metadata only: never prompts, answers, context, tokens or raw CLI errors.
        record = {"time": datetime.now(timezone.utc).isoformat(timespec="seconds"), "event": event}
        if job and isinstance(job, dict) and "id" in job:
            record.update({"job": job["id"], "provider": job["provider"], "status": job["status"]})
            if job.get("connection_error"):
                record["reason"] = job["connection_error"]
        elif isinstance(job, dict):
            record.update(job)
        with self.lock:
            try:
                path = self.directory / "bridge.log"
                if path.exists() and path.stat().st_size >= 512 * 1024:
                    os.replace(path, self.directory / "bridge.previous.log")
                with path.open("a", encoding="utf-8") as stream:
                    stream.write(json.dumps(record, ensure_ascii=True) + "\n")
                self.log_error = ""
            except OSError:
                self.log_error = "Bridge log file is unavailable."

    def begin_editor_session(self, identifier):
        with self.lifecycle_lock:
            if not isinstance(identifier, str) or not identifier or len(identifier) > 128:
                raise ValueError("Invalid Editor run ID")
            if self.ending_session:
                raise ValueError("Editor session is ending")
            if self.editor_run_id == identifier:
                return {"started": True}
            if self.editor_channel.is_connected():
                raise ValueError("Another Editor owns this channel")
            self.request_session_end()
            if self.ending_session:
                raise ValueError("Previous Editor session cleanup is pending")
            self.editor_run_id = identifier
            self.editor_session_started = time.monotonic()
            return {"started": True}

    def register_editor(self, identifier, catalog, allowed_paths=None):
        with self.lifecycle_lock:
            if self.ending_session:
                raise ValueError("Editor session is ending")
            if self.editor_run_id and self.editor_run_id != identifier:
                if self.editor_channel.is_connected():
                    raise ValueError("Another Editor owns this channel")
                self.request_session_end()
                if self.ending_session:
                    raise ValueError("Previous Editor session cleanup is pending")
            with self.lock:
                result = self.editor_channel.register(identifier, catalog, allowed_paths)
                if self.editor_run_id != identifier:
                    self.editor_allow_edits = False
                    self.editor_session_started = time.monotonic()
                self.editor_run_id = identifier
                self.editor_was_connected = True
                self._log("editor_connected")
                return result

    def log_tail(self, limit=50):
        limit = max(1, min(200, limit))
        with self.lock:
            records = []
            try:
                with (self.directory / "bridge.log").open("rb") as stream:
                    stream.seek(0, 2)
                    stream.seek(max(0, stream.tell() - 128 * 1024))
                    for line in stream.read().decode("utf-8", errors="replace").splitlines():
                        try:
                            record = json.loads(line)
                            if isinstance(record, dict):
                                records.append({k: record[k] for k in ("time", "event", "job", "provider", "status", "reason") if k in record})
                        except ValueError:
                            continue
            except FileNotFoundError:
                pass
            except OSError:
                return {"logs": [], "error": "Bridge log file is unavailable."}
            return {"logs": records[-limit:], "error": self.log_error}

    def _persist(self):
        if self.ending_session:
            for name in ("sessions.json", "jobs.json", "conversations.json"):
                write_json(self.directory / name, {})
            return
        write_json(self.directory / "sessions.json", self.sessions)
        # Bound completed history while retaining active jobs.
        with self.editor_channel.lock:
            undoing = {c["task_id"] for c in self.editor_channel.calls.values()
                       if c.get("kind") == "undo_task" and c["status"] in {"queued", "running"}}
        completed = [j for j in self.jobs.values() if j["status"] in TERMINAL and not j.get("recovery_pending") and j["id"] not in undoing]
        for job in sorted(completed, key=lambda j: j["created"])[:-200]:
            del self.jobs[job["id"]]
        write_json(self.directory / "jobs.json", self.jobs)
        write_json(self.directory / "conversations.json", self.conversations)

    def _conversation(self, identifier, workspace, prompt, created=None):
        if identifier not in self.conversations:
            now = created or time.time()
            self.conversations[identifier] = {"id": identifier, "title": " ".join(prompt.split())[:80] or "New conversation",
                "created": now, "updated": now, "workspace": workspace, "providers": [], "provider_options": {}, "transcript": ""}
        return self.conversations[identifier]

    def list_recovery(self):
        with self.lock:
            items = [{"id": "job:" + job["id"], "kind": "job", "title": job["provider"] + ": " + job["prompt"][:160],
                "writing": job["mode"] == "workspace-write", "reason": "Previous session ended before this job completed. Its result may be incomplete."}
                for job in self.jobs.values() if job.get("recovery_pending")]
            items += [{"id": "call:" + call["id"], "kind": "approval" if call.get("interrupted_status") == "waiting_approval" else "call",
                "title": call["tool"], "writing": call.get("class") == "write", "reason": call["result"]["error"]}
                for call in self.editor_channel.recoveries()]
            return {"items": items}

    def resolve_recovery(self, identifier, rerun=False):
        with self.lock:
            if identifier.startswith("call:"):
                with self.editor_channel.lock:
                    old = self.editor_channel.calls[identifier[5:]]
                    if rerun and old.get("kind") in {"undo_task", "describe_task"}:
                        if not old.get("recovery_pending"):
                            raise ValueError("Recovery item has already been handled")
                        result = self.undo_task(old["task_id"]) if old["kind"] == "undo_task" else self.editor_channel.submit_task("describe_task", old["task_id"])
                        old["recovery_pending"] = False
                        self.editor_channel._persist()
                        return result
                return self.editor_channel.resolve_recovery(identifier[5:], rerun)
            if not identifier.startswith("job:"):
                raise ValueError("Invalid recovery ID")
            old = self.jobs[identifier[4:]]
            if not old.get("recovery_pending"):
                raise ValueError("Recovery item has already been handled")
            result = {"dismissed": True}
            if rerun:
                request = {"providers": [old["provider"]], "conversation_id": str(uuid.uuid4()),
                    "workspace": old["workspace"], "prompt": old["prompt"], "mode": old["mode"], "context": old.get("context", {}),
                    "provider_options": {old["provider"]: {"model": old.get("model", ""), "effort": old.get("effort", "")}}}
                result = {"jobs": self.submit(request), "conversation_id": request["conversation_id"],
                          "title": " ".join(old["prompt"].split())[:80], "workspace": old["workspace"]}
            old["recovery_pending"] = False
            self._persist()
            return result

    def list_conversations(self):
        with self.lock:
            return [{k: record[k] for k in ("id", "title", "created", "updated", "workspace", "providers")}
                    for record in sorted(self.conversations.values(), key=lambda c: c["updated"], reverse=True)]

    def get_conversation(self, identifier):
        self.expire()
        with self.lock:
            record = copy.deepcopy(self.conversations[identifier])
            record["jobs"] = [{"id": j["id"], "provider": j["provider"], "cursor": j["cursor"], "mode": j["mode"]}
                              for j in self.jobs.values() if j["conversation_id"] == identifier and j["status"] not in TERMINAL]
            anchors = {f["id"]: f["line"] for f in record.get("task_footers", [])}
            record["tasks"] = [{"id": j["id"], "provider": j["provider"], "line": anchors.get(j["id"], -1)}
                               for j in self.jobs.values() if j["conversation_id"] == identifier and j["status"] in TERMINAL]
            return record

    def _task_ready(self, job):
        if job["status"] not in TERMINAL or job.get("execution_finished") is False or (job.get("file_snapshot") and not job["file_snapshot"].get("finished")):
            return "Wait for the task to finish"
        with self.editor_channel.lock:
            editor = self.editor_channel.editor
            if not editor:
                return "Editor is not connected"
            if job.get("editor_session") and job["editor_session"] != editor["id"]:
                return "Editor session changed; this task's transaction history is unavailable"
            if any(c.get("task_id") == job["id"] and c.get("class") == "write" and
                   c.get("editor_id") != editor["id"] for c in self.editor_channel.calls.values()):
                return "Editor session changed; this task's transaction history is unavailable"
        return ""

    def submit_editor(self, tool, arguments, task_id=""):
        with self.lock:
            descriptor = self.editor_channel.editor["tools"].get(tool) if self.editor_channel.editor else None
            if descriptor and descriptor.get("class") == "write":
                self.require_write_permission(self.editor_run_id)
            operation = self.editor_channel.submit(tool, arguments, task_id)
            call = self.editor_channel.calls[operation["id"]]
            if task_id in self.jobs and call["class"] == "write":
                self.jobs[task_id]["editor_session"] = call["editor_id"]
                self._persist()
            return operation

    @staticmethod
    def _append_transcript(record, text):
        full = record["transcript"] + text
        removed = full[:-60000].count("\n") if len(full) > 60000 else 0
        record["transcript"] = full[-60000:]
        record["task_footers"] = [{**f, "line": f["line"] - removed}
                                   for f in record.get("task_footers", []) if f["line"] >= removed]

    def describe_task(self, identifier, timeout=8):
        with self.lock:
            job = self.jobs[identifier]
            reason = self._task_ready(job)
            snapshot = job.get("file_snapshot", {})
            files = {"available": snapshot.get("available", job["mode"] != "workspace-write"),
                     "reason": snapshot.get("reason", ""), "changes": copy.deepcopy(snapshot.get("changes", [])),
                     "restored": list(snapshot.get("restored", []))}
            files["remaining"] = sum(c["path"] not in files["restored"] for c in files["changes"])
            operation = self.editor_channel.submit_task("describe_task", identifier) if not reason else None
        editor = {}
        if operation:
            deadline = time.monotonic() + timeout
            while time.monotonic() < deadline:
                call = self.editor_channel.get(operation["id"])
                if call["status"] in TERMINAL:
                    result = call["result"] or {}
                    if result.get("success"):
                        editor = result.get("data", {})
                    else:
                        reason = result.get("error", "Editor description failed")
                    break
                time.sleep(0.02)
            else:
                reason = "Editor task description timed out"
        count = len(editor.get("transactions", [])) + len(editor.get("saved_packages", []))
        has_changes = count > 0 or files["remaining"] > 0
        if not reason and editor.get("undone") and not files["remaining"]:
            reason = "Task has already been undone"
        elif not reason and not editor.get("undoable", False) and not (editor.get("reason") == "unknown task" and files["remaining"] > 0 and not job.get("editor_session")):
            reason = editor.get("reason") or "Editor cannot undo this task"
        elif not reason and not has_changes:
            reason = "Nothing to undo" if files["available"] else files["reason"] or "File snapshot is unavailable"
        if not reason and self.editor_channel.undo_pending():
            reason = "Task undo is in progress"
        return {"task_id": identifier, "editor": editor, "files": files, "undoable": not reason, "reason": reason}

    def undo_task(self, identifier):
        with self.lock:
            job = self.jobs[identifier]
            previous = job.get("undo_call")
            if previous and previous in self.editor_channel.calls:
                call = self.get_editor_call(previous)
                if call["status"] in {"queued", "running", "completed"}:
                    return {"id": previous, "status": call["status"]}
            reason = self._task_ready(job)
            if reason:
                raise ValueError(reason)
            if any(j["status"] not in TERMINAL and j["mode"] == "workspace-write" for j in self.jobs.values()):
                raise ValueError("Finish active write jobs before undoing a task")
            operation = self.editor_channel.submit_task("undo_task", identifier)
            with self.editor_channel.lock:
                self.editor_channel.calls[operation["id"]]["arguments"]["file_only"] = not bool(job.get("editor_session"))
                self.editor_channel._persist()
            job["undo_call"] = operation["id"]
            self._persist()
            return operation

    def get_editor_call(self, identifier):
        with self.lock:
            call = self.editor_channel.get(identifier)
            with self.editor_channel.lock:
                raw = self.editor_channel.calls[identifier]
                if raw.get("kind") == "undo_task" and call["status"] == "completed":
                    job = self.jobs.get(call["task_id"])
                    if job and job.get("undo_result"):
                        call["result"] = {"success": True, "data": copy.deepcopy(job["undo_result"])}
                    else:
                        call["status"] = "failed"
                        call["result"] = {"success": False, "error": "Editor undo completed but file restore was interrupted; verify files manually"}
            return call

    def reply_editor(self, identifier, editor_id, lease, result):
        with self.lock:
            accepted = self.editor_channel.reply(identifier, editor_id, lease, result)
            with self.editor_channel.lock:
                call = self.editor_channel.calls[identifier]
                job = self.jobs.get(call["task_id"])
                if call.get("kind") == "undo_task" and call["status"] == "completed" and job and not job.get("undo_result"):
                    snapshot = job.get("file_snapshot")
                    files = restore_files(snapshot) if snapshot else {"restored": [], "skipped": []}
                    job["undo_result"] = {"editor": copy.deepcopy(result), "files": files}
                    self._persist()
            return accepted

    def rename_conversation(self, identifier, title):
        if not isinstance(title, str) or not title.strip() or len(title) > 120:
            raise ValueError("Title must contain 1..120 characters")
        with self.lock:
            record = self.conversations[identifier]
            record["title"] = " ".join(title.split())
            record["updated"] = time.time()
            self._persist()
            return {"title": record["title"]}

    def delete_conversation(self, identifier):
        with self.lock:
            if self.editor_channel.undo_pending():
                raise ValueError("Task undo is in progress")
            if identifier not in self.conversations:
                raise KeyError(identifier)
            if any(j["conversation_id"] == identifier and j["status"] not in TERMINAL for j in self.jobs.values()):
                raise ValueError("Stop the conversation's active jobs before deleting it")
            del self.conversations[identifier]
            self.jobs = {k: j for k, j in self.jobs.items() if j["conversation_id"] != identifier or j.get("recovery_pending")}
            self.sessions = {k: v for k, v in self.sessions.items() if json.loads(k)[0] != identifier}
            self._persist()
            return {"deleted": identifier}

    def clear_all_conversations(self):
        with self.lock:
            if self.editor_channel.undo_pending():
                raise ValueError("Task undo is in progress")
            if any(j["status"] not in TERMINAL or j.get("execution_finished") is False for j in self.jobs.values()):
                raise ValueError("Stop active jobs and wait for completion before clearing conversations")
            self.conversations.clear()
            self.jobs.clear()
            self.sessions.clear()
            self._purge_session_files()
            self._persist()
            return {"cleared": True}

    @staticmethod
    def _session_key(conversation, workspace, provider, mode=None):
        parts = [conversation, os.path.normcase(workspace), provider]
        if mode is not None:
            parts.append(mode)
        return json.dumps(parts)

    def _event(self, job, kind, text):
        job["cursor"] += 1
        job["events"].append({"sequence": job["cursor"], "type": kind, "text": str(text)[:64000]})
        job["events"] = job["events"][-100:]
        if kind in {"error", "completed", "cancelled"}:
            self._log(kind, job)
        record = self.conversations.get(job["conversation_id"])
        if record:
            prefix = "🔧 " + kind + " " if kind in {"tool_call", "tool_result"} else "Error: " if kind == "error" else ""
            display = prefix + str(text)[:64000]
            self._append_transcript(record, "[" + job["provider"] + "] " + display + "\n")
            if kind in {"completed", "cancelled", "error"} and job["status"] in TERMINAL:
                record["task_footers"] = [f for f in record["task_footers"] if f["id"] != job["id"]]
                record["task_footers"].append({"id": job["id"], "line": record["transcript"].count("\n") - 1})
            record["updated"] = time.time()

    def expire(self):
        self.editor_channel.expire()
        is_conn = self.editor_channel.is_connected()
        if self.editor_was_connected and not is_conn:
            self.editor_was_connected = False
            self._log("editor_disconnected")
        elif is_conn:
            self.editor_was_connected = True
        with self.lock:
            changed = False
            for job in self.jobs.values():
                if job["status"] not in TERMINAL and time.time() >= job["deadline"]:
                    job["status"] = "failed"
                    job["connection_error"] = "Provider timed out. Retry or reduce reasoning effort."
                    self.provider_errors[job["provider"]] = job["connection_error"]
                    self._event(job, "error", "Job timed out")
                    changed = True
            if changed:
                self._persist()

    def expire_editor_session(self):
        # The sweeper calls this outside job locks; request threads never join cleanup.
        with self.lifecycle_lock:
            if self.editor_run_id and not self.ending_session and not self.editor_channel.is_connected():
                editor = self.editor_channel.editor
                seen = editor["seen"] if editor else self.editor_session_started
                if time.monotonic() - seen >= 30:
                    self._log("editor_session_lease_expired")
                    self.request_session_end(self.editor_run_id)

    def start_connections(self):
        """Discover account sessions on startup, without inference or blocking HTTP."""
        if self.connection_thread:
            return

        def probe(provider):
            details = connection_details(provider, str(self.directory))
            models = model_catalog(provider, refresh=True)
            with self.connection_lock:
                self.connection_cache[provider["id"]] = (time.monotonic(), details)
                self.connection_models[provider["id"]] = models

        def monitor():
            native = [p for p in self.providers.values() if p["transport"] != "relay"]
            with ThreadPoolExecutor(max_workers=max(1, len(native))) as pool:
                while not self.connection_stop.is_set():
                    self.connection_wakeup.clear()
                    futures = [pool.submit(probe, p) for p in native]
                    for future in futures:
                        try:
                            future.result()
                        except Exception:
                            self._log("provider_connection_check_failed")
                    self.connection_wakeup.wait(30)

        self.connection_thread = threading.Thread(target=monitor, daemon=True)
        self.connection_thread.start()

    def descriptors(self, refresh=False):
        if refresh and self.connection_thread:
            self.connection_wakeup.set()
        self.expire()
        with self.lock:
            paired = {p for (p, _), t in self.connectors.items() if time.time() - t < RELAY_TTL}
            errors = dict(self.provider_errors)
        result = []
        for provider in self.providers.values():
            relay = provider["transport"] == "relay"
            if relay:
                connected = provider["id"] in paired
                details = {"available": connected, "installed": False, "version": "",
                           "account_kind": "relay", "login_hint": "Pair the browser extension or external connector.",
                           "last_error": "" if connected else "No live connector heartbeat. Pair or reconnect, then refresh.",
                           "status": "Connector paired" if connected else "Connector offline"}
            else:
                # Never hold the job lock while starting or waiting for a CLI probe.
                with self.connection_lock:
                    cached = self.connection_cache.get(provider["id"])
                    if self.connection_thread:
                        details = cached[1] if cached else {
                            "available": False, "installed": False, "version": "", "account_kind": "unknown",
                            "login_hint": "", "last_error": "", "status": "Connecting..."}
                    elif refresh or not cached or time.monotonic() - cached[0] > 30:
                        details = connection_details(provider, str(self.directory))
                        self.connection_cache[provider["id"]] = (time.monotonic(), details)
                    else:
                        details = cached[1]
                details = dict(details)
            if not details["last_error"]:
                details["last_error"] = errors.get(provider["id"], "")
            if provider["transport"] == "gemini" and details["available"] and not gemini_mcp_authorized(self.directory):
                details.update(available=False, status="Nexus setup required",
                               last_error="Grant this project's Nexus MCP permission in Antigravity CLI settings.")
            result.append({"id": provider["id"], "label": provider.get("label", provider["id"]),
                           "transport": provider["transport"], "can_write": provider["transport"] in {"codex", "claude", "gemini"},
                           "supports_images": provider["transport"] in {"codex", "claude"},
                           "models": (self.connection_models.get(provider["id"], []) if self.connection_thread and not relay
                                      else model_catalog(provider, refresh=refresh)), "manual_model": relay, **details})
        return result

    def submit(self, request, authorized_editor=None):
        if self.ending_session:
            raise ValueError("Editor session is ending")
        identifiers = request.get("providers")
        prompt = request.get("prompt")
        mode = request.get("mode", "read-only")
        conversation = request.get("conversation_id", "")
        if not isinstance(identifiers, list) or not identifiers or not all(isinstance(p, str) for p in identifiers):
            raise ValueError("providers must be a nonempty array of IDs")
        identifiers = list(dict.fromkeys(identifiers))
        if not isinstance(prompt, str) or not prompt.strip() or len(prompt) > 32000:
            raise ValueError("prompt must contain 1..32000 characters")
        if mode not in {"read-only", "workspace-write"}:
            raise ValueError("Unsupported mode")
        if not isinstance(conversation, str) or not conversation or len(conversation) > 128:
            raise ValueError("conversation_id required")
        workspace_input = request.get("workspace", "")
        if not isinstance(workspace_input, str) or not workspace_input.strip():
            raise ValueError("workspace required")
        try:
            workspace_path = Path(workspace_input).resolve(strict=True)
            if not workspace_path.is_dir():
                raise ValueError("workspace must be a directory")
            workspace = str(workspace_path)
        except OSError:
            raise ValueError("workspace must be an existing directory")
        if mode == "workspace-write" and not workspace_path.is_relative_to(self.directory.resolve().parent.parent):
            raise PermissionError("Write workspace is outside the host Editor project")
        raw_context = request.get("context", {})
        if not isinstance(raw_context, dict):
            raise ValueError("Invalid context")
        images = image_attachments(raw_context, self.directory)
        if images:
            raw_context = copy.deepcopy(raw_context)
            validated_images = iter(images)
            for index, entry in enumerate(raw_context["attachments"]):
                if isinstance(entry, dict) and entry.get("kind") == "image":
                    image = next(validated_images)
                    raw_context["attachments"][index] = {"kind": "image", "path": image["filename"],
                        "label": image["filename"], "width": image["width"], "height": image["height"], "sha256": image["sha256"]}
        context = trim_context(raw_context)
        if len(image_attachments(context, self.directory)) != len(images):
            raise ValueError("Context budget removed image attachments; reduce context")
        self.expire()
        with self.lock:
            if self.ending_session:
                raise ValueError("Editor session is ending")
            if mode == "workspace-write" and authorized_editor is not None:
                self.require_write_permission(authorized_editor)
            active = [j for j in self.jobs.values() if j["status"] not in TERMINAL or
                      (j["mode"] == "workspace-write" and j.get("execution_finished") is False)]
            if mode == "workspace-write" and self.editor_channel.undo_pending():
                raise ValueError("Task undo is in progress")
            selections = request.get("provider_options", {})
            if not isinstance(selections, dict):
                raise ValueError("Invalid provider options")
            validated = {}
            if len(active) + len(identifiers) > 32:
                raise ValueError("Too many active jobs")
            for identifier in identifiers:
                if identifier not in self.providers:
                    raise ValueError("Unknown provider: " + identifier)
                if images and self.providers[identifier]["transport"] not in {"codex", "claude"}:
                    raise ValueError("Selected provider does not support capture images: " + identifier)
                if self.providers[identifier]["transport"] == "gemini" and not gemini_mcp_authorized(self.directory):
                    raise ValueError("This project's Nexus MCP permission has not been configured for Antigravity CLI.")
                validated[identifier] = validate_model(self.providers[identifier], selections.get(identifier, {}))
                if mode == "workspace-write" and self.providers[identifier]["transport"] not in {"codex", "claude", "gemini"}:
                    raise ValueError("Only native providers support workspace-write")
                key = self._session_key(conversation, workspace, identifier, mode if self.providers[identifier]["transport"] == "gemini" else None)
                if any(j["session_key"] == key for j in active):
                    raise ValueError("Conversation already has a running turn for " + identifier)
            if mode == "workspace-write":
                if len(identifiers) != 1:
                    raise ValueError("Only one writer is allowed")
                for job in active:
                    if job["mode"] == "workspace-write":
                        a, b = Path(workspace), Path(job["workspace"])
                        if a == b or a in b.parents or b in a.parents:
                            raise ValueError("An overlapping workspace already has a writer")
            record = self._conversation(conversation, workspace, prompt)
            if not Path(record["workspace"]).is_dir():
                record["workspace"] = workspace
            elif os.path.normcase(os.path.normpath(record["workspace"])) != os.path.normcase(os.path.normpath(workspace)):
                raise ValueError("Conversation belongs to a different workspace; start a new conversation")
            if record["title"] == "New conversation":
                record["title"] = " ".join(prompt.split())[:80]
            self._append_transcript(record, "You: " + prompt.strip() + "\n")
            record["updated"] = time.time()
            record["providers"] = list(dict.fromkeys(record["providers"] + identifiers))
            record["last_provider"] = identifiers[0]
            record["provider_options"].update(validated)
            jobs = []
            for identifier in identifiers:
                job = {
                    "id": str(uuid.uuid4()), "provider": identifier, "conversation_id": conversation,
                    "session_key": self._session_key(conversation, workspace, identifier, mode if self.providers[identifier]["transport"] == "gemini" else None),
                    "workspace": workspace, "mode": mode, "prompt": prompt.strip(), "context": context,
                    "status": "queued", "created": time.time(), "deadline": time.time() + self.timeout,
                    "events": [], "cursor": 0, "client_id": "", "state_dir": str(self.directory),
                    **validated[identifier],
                }
                self.jobs[job["id"]] = job
                self._log("job_queued", job)
                jobs.append(job)
            self._persist()
            for job in jobs:
                if self.providers[job["provider"]]["transport"] != "relay":
                    self.job_futures = {future for future in self.job_futures if not future.done()}
                    self.job_futures.add(self.pool.submit(self._run, job["id"]))
            return [{"id": j["id"], "provider": j["provider"]} for j in jobs]

    def _run(self, identifier):
        with self.lock:
            job = self.jobs.get(identifier)
            if job is None or job["status"] in TERMINAL:
                return
            job["status"] = "running"
            job["execution_finished"] = False
            self._log("job_running", job)
            session_id = self.sessions.get(job["session_key"], "")
            job["state_dir"] = str(self.directory)
            catalog = self.editor_channel.catalog()
            if catalog.get("connected"):
                job["editor_connected"] = True
                job["editor_tools"] = [t["name"] for t in catalog.get("tools", []) if t.get("class") == "read" or (job["mode"] == "workspace-write" and t.get("class") == "write")]
            self._persist()

        def cancelled():
            with self.lock:
                return job["status"] in TERMINAL

        def emit(kind, text):
            with self.lock:
                if job["status"] not in TERMINAL:
                    self._event(job, kind, text)
                    self._persist()

        snapshot, session, failure = None, "", None
        try:
            if job["mode"] == "workspace-write":
                snapshot = capture_files(job["workspace"], self.directory, job["id"])
                with self.lock:
                    job["file_snapshot"] = snapshot
                    self._persist()
                if not snapshot["available"]:
                    raise ValueError("Write blocked: file checkpoint failed: " + snapshot["reason"])
            if not cancelled():
                session = self.runner(self.providers[job["provider"]], copy.deepcopy(job), session_id, emit, cancelled)
        except Exception as error:
            failure = error
        finally:
            if snapshot is not None:
                finish_files(snapshot)
            with self.lock:
                job["execution_finished"] = True
                if snapshot is not None:
                    job["file_snapshot"] = snapshot
                    job["changed_files"] = copy.deepcopy(snapshot["changes"])
                if job["status"] not in TERMINAL:
                    if failure is not None:
                        job["status"] = "failed"
                        job["connection_error"] = connection_error(failure)
                        self.provider_errors[job["provider"]] = job["connection_error"]
                        self._event(job, "error", str(failure))
                    else:
                        job["status"] = "completed"
                        self.provider_errors.pop(job["provider"], None)
                        if session:
                            self.sessions[job["session_key"]] = session
                        self._event(job, "completed", "Turn completed")
                self._persist()

    def get_job(self, identifier, after=0):
        self.expire()
        with self.lock:
            job = self.jobs[identifier]
            result = {"id": identifier, "provider": job["provider"], "status": job["status"],
                    "mode": job["mode"],
                    "connection_error": job.get("connection_error", ""),
                    "cursor": job["cursor"], "events": copy.deepcopy([e for e in job["events"] if e["sequence"] > after])}
            if "file_snapshot" in job:
                result["file_snapshot"] = {k: copy.deepcopy(job["file_snapshot"][k]) for k in ("available", "reason", "finished", "kind")}
                result["changed_files"] = copy.deepcopy(job.get("changed_files", []))
            return result

    def cancel(self, identifier):
        with self.lock:
            job = self.jobs[identifier]
            if job["status"] not in TERMINAL:
                job["status"] = "cancelled"
                self._event(job, "cancelled", "Turn cancelled")
                self._persist()
            return {"status": job["status"]}

    def heartbeat(self, provider, client):
        with self.lock:
            if provider not in self.providers or self.providers[provider]["transport"] != "relay":
                raise ValueError("Provider is not a relay")
            if not isinstance(client, str) or not client or len(client) > 128:
                raise ValueError("client_id required")
            self.connectors[(provider, client)] = time.time()
            return {"connected": True}

    def claim(self, provider, client):
        self.heartbeat(provider, client)
        self.expire()
        with self.lock:
            for job in self.jobs.values():
                if job["provider"] == provider and job["status"] == "running" and job["client_id"] == client:
                    return copy.deepcopy(job)
            # Serialize relay requests: one active turn per connected provider.
            if any(j["provider"] == provider and j["status"] == "running" for j in self.jobs.values()):
                return None
            for job in self.jobs.values():
                if job["provider"] == provider and job["status"] == "queued":
                    job["status"] = "running"
                    self._log("relay_claimed", job)
                    job["client_id"] = client
                    self._persist()
                    return copy.deepcopy(job)
            return None

    def reply(self, identifier, client, text, error=""):
        self.expire()
        if not isinstance(text, str) or len(text) > 64000 or not isinstance(error, str) or len(error) > 4000:
            raise ValueError("Invalid reply")
        if not text.strip() and not error:
            raise ValueError("Reply is empty")
        with self.lock:
            job = self.jobs[identifier]
            if self.providers[job["provider"]]["transport"] != "relay" or job["status"] != "running" or job["client_id"] != client:
                raise ValueError("Reply does not match a live claimed job")
            job["status"] = "failed" if error else "completed"
            if error:
                job["connection_error"] = connection_error(error)
                self.provider_errors[job["provider"]] = job["connection_error"]
            else:
                self.provider_errors.pop(job["provider"], None)
            self._event(job, "error" if error else "message", error or text)
            self._event(job, job["status"], "Relay turn finished")
            self._persist()
            return {"status": job["status"]}

    def close(self):
        self.closed = True
        self.connection_stop.set()
        self.connection_wakeup.set()
        if self.connection_thread:
            self.connection_thread.join(timeout=1)
        self.end_editor_session()
        self.pool.shutdown(wait=False, cancel_futures=True)
