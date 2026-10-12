"""Authenticated loopback transport between Unreal, CLIs and explicit browser relays."""
from __future__ import annotations

import argparse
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

MAX_BODY = 256 * 1024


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

    def __init__(self, address, state, token):
        super().__init__(address, NexusHandler)
        self.state = state
        self.token = token
        self.start_time = time.time()


class NexusHandler(BaseHTTPRequestHandler):
    server_version = "MotionSmithNexus/0.1"

    def log_message(self, *_):
        pass  # Never log pairing tokens, prompts or provider output.

    def _send(self, status, value):
        data = json.dumps(value, ensure_ascii=False).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.end_headers()
        self.wfile.write(data)

    def _authorized(self):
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
        if not secrets.compare_digest(auth.encode("utf-8"), ("Bearer " + self.server.token).encode("utf-8")):
            self._send(401, {"error": "Pairing required"})
            return False
        return True

    def do_GET(self):
        if not self._authorized():
            return
        parts = urlsplit(self.path)
        try:
            if parts.path == "/v1/health":
                result = {"protocol_version": 1, "name": "MotionSmith Nexus", "start_time": getattr(self.server, "start_time", 0.0)}
            elif parts.path == "/v1/providers":
                result = {"providers": self.server.state.descriptors(refresh=parse_qs(parts.query).get("refresh") == ["1"])}
            elif parts.path == "/v1/conversations":
                result = {"conversations": self.server.state.list_conversations()}
            elif parts.path == "/v1/logs":
                result = self.server.state.log_tail(int(parse_qs(parts.query).get("limit", ["50"])[0]))
            elif parts.path == "/v1/editor/catalog":
                result = self.server.state.editor_channel.catalog()
            elif parts.path == "/v1/editor/approvals":
                result = self.server.state.editor_channel.list_approvals()
            elif parts.path.startswith("/v1/editor/calls/"):
                result = self.server.state.editor_channel.get(unquote(parts.path.split("/")[4]))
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
            body = json.loads(self.rfile.read(size).decode("utf-8"))
            if not isinstance(body, dict):
                raise ValueError("JSON object required")
            path = urlsplit(self.path).path
            state = self.server.state
            if path == "/v1/shutdown":
                self._send(200, {"stopping": True})
                threading.Thread(target=self.server.shutdown, daemon=True).start()
                return
            if path == "/v1/jobs":
                result = {"jobs": state.submit(body)}
            elif path == "/v1/editor/catalog":
                result = state.editor_channel.register(body.get("editor_id"), body.get("catalog"), body.get("allowed_paths"))
                state.log_editor_connected(body.get("editor_id"))
            elif path == "/v1/editor/poll":
                result = state.editor_channel.poll(body.get("editor_id"))
            elif path == "/v1/editor/calls":
                result = state.editor_channel.submit(body.get("tool"), body.get("arguments", {}))
            elif path.startswith("/v1/editor/calls/") and path.endswith("/approve"):
                call_id = unquote(path.split("/")[4])
                result = state.editor_channel.approve(call_id)
            elif path.startswith("/v1/editor/calls/") and path.endswith("/reject"):
                call_id = unquote(path.split("/")[4])
                result = state.editor_channel.reject(call_id, body.get("reason"))
            elif path == "/v1/editor/reply":
                result = state.editor_channel.reply(body.get("id"), body.get("editor_id"), body.get("lease"), body.get("result"))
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
    state = NexusState(config, directory)
    token = secrets.token_urlsafe(32)
    server = NexusServer(("127.0.0.1", args.port), state, token)
    endpoint_path = directory / "bridge.json"
    endpoint = {"protocol_version": 1, "url": f"http://127.0.0.1:{server.server_port}", "token": token}
    write_json(endpoint_path, endpoint)
    stopped = threading.Event()

    def sweep():
        while not stopped.wait(1):
            state.expire()

    threading.Thread(target=sweep, daemon=True).start()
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
