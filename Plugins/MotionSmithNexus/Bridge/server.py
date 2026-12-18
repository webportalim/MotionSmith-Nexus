"""Authenticated loopback transport between Unreal, CLIs and explicit browser relays."""
from __future__ import annotations

import argparse
import hashlib
import hmac
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import secrets
import sys
import threading
import time
from urllib.parse import parse_qs, urlsplit, unquote

from state import NexusState, write_json
from captures import read_capture

MAX_BODY = 256 * 1024


def pairing_signature(endpoint, editor_token):
    message = "|".join(str(endpoint[key]) for key in ("protocol_version", "auth_version", "editor_auth", "url", "token"))
    return hmac.new(editor_token.encode("ascii"), message.encode("ascii"), hashlib.sha256).hexdigest()


def editor_token_path(directory):
    project = str(Path(directory).resolve().parent.parent).replace("\\", "/").rstrip("/").lower()
    key = hashlib.md5(project.encode("utf-8")).hexdigest()
    root = os.environ.get("LOCALAPPDATA")
    if not root:
        raise RuntimeError("LOCALAPPDATA is required for manual Editor authentication")
    path = Path(root) / "MotionSmithNexus" / key / "editor.token"
    if path.resolve().is_relative_to(Path(directory).resolve().parent.parent):
        raise RuntimeError("Editor credentials must be outside the workspace")
    return path


def create_editor_token(directory):
    token = os.environ.pop("NEXUS_EDITOR_TOKEN", "")
    if token:
        if len(token) < 32 or len(token) > 128 or not all(c.isascii() and (c.isalnum() or c in "_-") for c in token):
            raise ValueError("Invalid Editor credential")
        return token, "memory"
    token = secrets.token_urlsafe(32)
    path = editor_token_path(directory)
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_suffix(".tmp")
    temporary.write_text(token, encoding="utf-8")
    os.replace(temporary, path)
    return token, "local-user"


class StateDirectoryLock:
    """Prevent two bridge processes from owning the same persistent state."""
    def __init__(self, directory):
        self.path = Path(directory) / ".bridge.lock"
        self.handle = None

    def __enter__(self):
        self.handle = self.path.open("a+b")
        try:
            if os.name == "nt":
                import msvcrt
                self.handle.seek(0)
                msvcrt.locking(self.handle.fileno(), msvcrt.LK_NBLCK, 1)
            else:
                import fcntl
                fcntl.flock(self.handle.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError:
            self.handle.close()
            raise RuntimeError("Another bridge already owns this project's state directory") from None
        return self

    def __exit__(self, *_):
        self.handle.close()


class NexusServer(ThreadingHTTPServer):
    daemon_threads = True

    def __init__(self, address, state, token, editor_token=None):
        super().__init__(address, NexusHandler)
        self.state = state
        self.token = token
        self.editor_token = editor_token or secrets.token_urlsafe(32)
        if self.editor_token == token:
            self.server_close()
            raise ValueError("Editor and client credentials must differ")
        self.relay_token = secrets.token_urlsafe(32)
        self.start_time = time.time()
        self.stop_requested = False
        self.stop_when_idle = False

    def stop_after_cleanup(self):
        if self.stop_requested:
            return
        self.stop_requested = True
        def finish():
            self.state.session_end_event.wait()
            self.shutdown()
        threading.Thread(target=finish, daemon=True).start()


class NexusHandler(BaseHTTPRequestHandler):
    server_version = "MotionSmithNexus/0.2"

    def log_message(self, *_):
        pass  # Never log pairing tokens, prompts or provider output.

    def _send(self, status, value):
        # Drain a bounded rejected POST before closing: otherwise Windows can reset
        # the connection while a valid client is still sending its request body.
        if status in {401, 403} and self.command == "POST" and not getattr(self, "_body_received", False):
            try:
                size = int(self.headers.get("Content-Length", "0"))
                if 0 < size <= MAX_BODY and not self.headers.get("Transfer-Encoding"):
                    self.rfile.read(size)
            except (OSError, ValueError):
                pass
        data = json.dumps(value, ensure_ascii=False).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.end_headers()
        self.wfile.write(data)

    def _authorized(self):
        self._body_received = False
        self.connection.settimeout(10)
        expected_host = f"127.0.0.1:{self.server.server_port}"
        if self.headers.get("Host") != expected_host:
            self._send(403, {"error": "Invalid loopback host"})
            return False
        origin = self.headers.get("Origin", "")
        if origin and not origin.startswith(("chrome-extension://", "moz-extension://")):
            self._send(403, {"error": "Web page origins are not accepted"})
            return False
        auth = self.headers.get("Authorization", "")
        is_editor = secrets.compare_digest(auth.encode("utf-8"), ("Bearer " + self.server.editor_token).encode("utf-8"))
        is_client = secrets.compare_digest(auth.encode("utf-8"), ("Bearer " + self.server.token).encode("utf-8"))
        is_relay = secrets.compare_digest(auth.encode("utf-8"), ("Bearer " + self.server.relay_token).encode("utf-8"))
        if not is_editor and not is_client and not is_relay:
            self._send(401, {"error": "Pairing required"})
            return False
        path = urlsplit(self.path).path
        self.is_editor = is_editor
        if is_relay and not ((self.command == "GET" and path in {"/v1/health", "/v1/providers"}) or
                             (self.command == "POST" and path in {"/v1/connectors/heartbeat", "/v1/connectors/claim", "/v1/connectors/reply"})):
            self._send(403, {"error": "Relay credential cannot access this endpoint"})
            return False
        editor_only = self.command == "POST" and (path in {
            "/v1/shutdown", "/v1/editor/session/begin", "/v1/editor/session/end", "/v1/editor/session/permissions", "/v1/editor/catalog", "/v1/editor/poll", "/v1/editor/reply",
        } or (path.startswith("/v1/editor/calls/") and path.endswith(("/approve", "/reject"))) or
            (path.startswith("/v1/tasks/") and path.endswith("/undo")) or
            (path.startswith("/v1/recovery/") and path.endswith(("/rerun", "/dismiss"))))
        editor_only = editor_only or path in {"/v1/logs", "/v1/recovery", "/v1/editor/approvals", "/v1/conversations"} or path.startswith("/v1/conversations/")
        if editor_only and not is_editor:
            self._send(403, {"error": "Editor authorization required"})
            return False
        return True

    def do_GET(self):
        if not self._authorized():
            return
        parts = urlsplit(self.path)
        try:
            if parts.path == "/v1/health":
                result = {"protocol_version": 1, "auth_version": 2, "name": "MotionSmith Nexus", "start_time": getattr(self.server, "start_time", 0.0)}
            elif parts.path == "/v1/providers":
                result = {"providers": self.server.state.descriptors(refresh=parse_qs(parts.query).get("refresh") == ["1"])}
            elif parts.path == "/v1/conversations":
                result = {"conversations": self.server.state.list_conversations()}
            elif parts.path == "/v1/logs":
                result = self.server.state.log_tail(int(parse_qs(parts.query).get("limit", ["50"])[0]))
            elif parts.path == "/v1/recovery":
                result = self.server.state.list_recovery()
            elif parts.path.startswith("/v1/tasks/") and len(parts.path.split("/")) == 4:
                result = self.server.state.describe_task(unquote(parts.path.split("/")[3]))
            elif parts.path == "/v1/editor/catalog":
                result = self.server.state.editor_channel.catalog()
            elif parts.path == "/v1/editor/approvals":
                result = self.server.state.editor_channel.list_approvals()
            elif parts.path.startswith("/v1/editor/calls/"):
                result = self.server.state.get_editor_call(unquote(parts.path.split("/")[4]))
            elif parts.path.startswith("/v1/conversations/"):
                result = self.server.state.get_conversation(unquote(parts.path.split("/")[3]))
            elif parts.path.startswith("/v1/jobs/"):
                identifier = parts.path.removeprefix("/v1/jobs/")
                after = int(parse_qs(parts.query).get("after", ["0"])[0])
                result = self.server.state.get_job(identifier, max(0, after))
            else:
                self._send(404, {"error": "Unknown endpoint"})
                return
            self._send(200, result)
        except KeyError:
            self._send(404, {"error": "Unknown tool call" if parts.path.startswith("/v1/editor/") else "Unknown conversation" if parts.path.startswith("/v1/conversations") else "Unknown job"})
        except (ValueError, TypeError):
            self._send(400, {"error": "Invalid query"})

    def do_POST(self):
        if not self._authorized():
            return
        try:
            if self.headers.get("Transfer-Encoding"):
                raise ValueError("Transfer-Encoding is not supported")
            size = int(self.headers.get("Content-Length", "0"))
            if size <= 0 or size > MAX_BODY:
                raise ValueError("Invalid request size")
            if self.headers.get("Content-Type", "").split(";")[0] != "application/json":
                raise ValueError("JSON content required")
            payload = self.rfile.read(size)
            self._body_received = True
            body = json.loads(payload.decode("utf-8"))
            if not isinstance(body, dict):
                raise ValueError("JSON object required")
            path = urlsplit(self.path).path
            state = self.server.state
            if path == "/v1/shutdown":
                self._send(200, {"stopping": True})
                threading.Thread(target=self.server.shutdown, daemon=True).start()
                return
            if path == "/v1/editor/session/begin":
                if self.server.stop_requested:
                    raise ValueError("Bridge shutdown is pending")
                result = state.begin_editor_session(body.get("editor_id"))
            elif path == "/v1/editor/session/end":
                result = state.request_session_end(body.get("editor_id", ""))
                if body.get("stop_bridge") is True and self.server.stop_when_idle:
                    self.server.stop_after_cleanup()
            elif path == "/v1/editor/session/permissions":
                result = state.set_write_policy(body.get("editor_id"), body.get("allow_edits"))
            elif path == "/v1/jobs":
                if body.get("mode", "read-only") == "workspace-write" and not self.is_editor:
                    self._send(403, {"error": "Native writes require Editor authorization and Allow edits"})
                    return
                result = {"jobs": state.submit(body, authorized_editor=body.get("editor_id") or "")}
            elif path == "/v1/captures/read":
                result = read_capture(state.directory, body.get("path"))
            elif path.startswith("/v1/recovery/") and path.endswith(("/rerun", "/dismiss")):
                result = state.resolve_recovery(unquote(path.split("/")[3]), rerun=path.endswith("/rerun"))
            elif path == "/v1/editor/catalog":
                result = state.register_editor(body.get("editor_id"), body.get("catalog"), body.get("allowed_paths"))
            elif path == "/v1/editor/poll":
                result = state.editor_channel.poll(body.get("editor_id"))
            elif path == "/v1/editor/calls":
                result = state.submit_editor(body.get("tool"), body.get("arguments", {}), body.get("task_id", ""))
            elif path.startswith("/v1/editor/calls/") and path.endswith("/approve"):
                call_id = unquote(path.split("/")[4])
                result = state.approve_editor(call_id)
            elif path.startswith("/v1/editor/calls/") and path.endswith("/reject"):
                call_id = unquote(path.split("/")[4])
                result = state.editor_channel.reject(call_id, body.get("reason"))
            elif path == "/v1/editor/reply":
                result = state.reply_editor(body.get("id"), body.get("editor_id"), body.get("lease"), body.get("result"))
            elif path.startswith("/v1/tasks/") and path.endswith("/undo") and len(path.split("/")) == 5:
                result = state.undo_task(unquote(path.split("/")[3]))
            elif path.startswith("/v1/conversations/") and path.endswith("/rename"):
                result = state.rename_conversation(unquote(path.split("/")[3]), body.get("title"))
            elif path.startswith("/v1/conversations/") and path.endswith("/delete"):
                result = state.delete_conversation(unquote(path.split("/")[3]))
            elif path == "/v1/conversations/clear_all":
                result = state.clear_all_conversations()
            elif path.startswith("/v1/jobs/") and path.endswith("/cancel"):
                result = state.cancel(path.split("/")[3])
            elif path == "/v1/connectors/heartbeat":
                result = state.heartbeat(body.get("provider"), body.get("client_id"))
            elif path == "/v1/connectors/claim":
                job = state.claim(body.get("provider"), body.get("client_id"))
                # Internal session keys and context are not instructions.
                result = {"job": {k: v for k, v in job.items() if k not in {"session_key", "events"}} if job else None}
            elif path == "/v1/connectors/reply":
                result = state.reply(body.get("job_id"), body.get("client_id"), body.get("text", ""), body.get("error", ""))
            else:
                self._send(404, {"error": "Unknown endpoint"})
                return
            self._send(200, result)
        except PermissionError as error:
            self._send(403, {"error": str(error)})
        except KeyError:
            self._send(404, {"error": "Unknown tool call" if path.startswith("/v1/editor/") else "Unknown conversation" if path.startswith("/v1/conversations") else "Unknown job"})
        except (ValueError, TypeError) as error:
            self._send(400, {"error": str(error)})
        except OSError:
            self._send(400, {"error": "Workspace or state directory is unavailable"})


class StderrLogger:
    def __init__(self, path: Path, original):
        self.path = path
        self.original = original

    def write(self, message):
        if self.original:
            try:
                self.original.write(message)
                self.original.flush()
            except Exception:
                pass
        try:
            with self.path.open("a", encoding="utf-8", errors="replace") as stream:
                stream.write(message)
        except Exception:
            pass

    def flush(self):
        if self.original:
            try:
                self.original.flush()
            except Exception:
                pass


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--state-dir", type=Path, required=True, help="Host Unreal project's Saved/MotionSmithNexus")
    parser.add_argument("--port", type=int, default=0, help="0 selects a free loopback port")
    parser.add_argument("--config", type=Path)
    args = parser.parse_args()
    directory = args.state_dir.resolve()
    directory.mkdir(parents=True, exist_ok=True)
    sys.stderr = StderrLogger(directory / "bridge.stderr.log", sys.stderr)
    try:
        with StateDirectoryLock(directory):
            serve(args, directory)
    except Exception as exc:
        sys.stderr.write(f"Bridge failure: {exc}\n")
        raise


def serve(args, directory):
    here = Path(__file__).resolve().parent
    config_path = args.config or (here / "providers.local.json" if (here / "providers.local.json").exists() else here / "providers.json")
    config = json.loads(config_path.read_text(encoding="utf-8"))
    if config.get("schema_version") != 1:
        raise ValueError("Unsupported provider configuration")
    editor_token, editor_auth = create_editor_token(directory)
    state = NexusState(config, directory)
    token = secrets.token_urlsafe(32)
    server = NexusServer(("127.0.0.1", args.port), state, token, editor_token)
    server.stop_when_idle = editor_auth == "memory"
    endpoint_path = directory / "bridge.json"
    endpoint = {"protocol_version": 1, "auth_version": 2, "editor_auth": editor_auth,
                "url": f"http://127.0.0.1:{server.server_port}", "token": token, "relay_token": server.relay_token}
    endpoint["editor_signature"] = pairing_signature(endpoint, editor_token)
    write_json(endpoint_path, endpoint)
    stopped = threading.Event()

    def sweep():
        while not stopped.wait(1):
            state.expire()
            state.expire_editor_session()
            if server.stop_when_idle and not state.editor_run_id and (state.last_ended_run_id or time.time() - server.start_time >= 30):
                server.stop_after_cleanup()
                return

    threading.Thread(target=sweep, daemon=True).start()
    state.start_connections()
    print(f"Nexus bridge ready. Pairing file: {endpoint_path}", flush=True)
    try:
        server.serve_forever(poll_interval=0.5)
    except KeyboardInterrupt:
        pass
    finally:
        stopped.set()
        server.server_close()
        state.close()
        if endpoint_path.exists() and json.loads(endpoint_path.read_text(encoding="utf-8")).get("token") == token:
            endpoint_path.unlink()


if __name__ == "__main__":
    main()
