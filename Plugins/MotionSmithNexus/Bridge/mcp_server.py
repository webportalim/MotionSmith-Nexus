"""Standard I/O MCP (Model Context Protocol) server for MotionSmith Nexus.

Exposes Unreal Editor read-only tools to LLM CLIs (Claude Code, OpenAI Codex)
via JSON-RPC 2.0 over stdio, connecting back to the local Nexus Bridge HTTP server.
Uses only the Python standard library.
"""
from __future__ import annotations

import argparse
import copy
import json
import os
from pathlib import Path
import sys
import time
from urllib.parse import urlsplit
import urllib.request
import urllib.error

from captures import CAPTURE_TOOLS, tool_capture


def mcp_input_schema(schema: dict) -> dict:
    """Advertise canonical arguments without root unions rejected by Claude.

    The Editor catalog retains its alias alternatives for legacy callers.
    """
    result = copy.deepcopy(schema)
    required = list(result.get("required", []))

    def canonical(branch):
        for name in branch.get("required", []):
            if name not in required:
                required.append(name)
        result.setdefault("properties", {}).update(copy.deepcopy(branch.get("properties", {})))
        for part in branch.get("allOf", []):
            canonical(part)
        for keyword in ("anyOf", "oneOf"):
            alternatives = branch.get(keyword, [])
            if alternatives:
                canonical(alternatives[0])

    for keyword in ("allOf", "anyOf", "oneOf"):
        branches = result.pop(keyword, [])
        for branch in branches if keyword == "allOf" else branches[:1]:
            canonical(branch)
    if required:
        result["required"] = required
    return result


def find_bridge_json(state_dir: str | Path | None = None) -> Path | None:
    """Finds the bridge.json pairing file. Never logs or prints the token."""
    if state_dir:
        p = Path(state_dir).resolve()
        if p.is_file() and p.name == "bridge.json":
            return p
        candidate = p / "bridge.json"
        if candidate.is_file():
            return candidate

    for env_var in ("MOTIONSMITH_STATE_DIR", "NEXUS_STATE_DIR", "MOTIONSMITH_BRIDGE_JSON"):
        val = os.environ.get(env_var)
        if val:
            p = Path(val).resolve()
            if p.is_file() and p.name == "bridge.json":
                return p
            candidate = p / "bridge.json"
            if candidate.is_file():
                return candidate

    # Fallback: check current working directory and ancestors
    cwd = Path.cwd().resolve()
    for base in [cwd, *cwd.parents, Path(__file__).resolve().parent.parent]:
        candidate = base / "Saved" / "MotionSmithNexus" / "bridge.json"
        if candidate.is_file():
            return candidate

    return None


def load_bridge_info(state_dir: str | Path | None = None) -> dict | None:
    """Reads url and token from bridge.json safely."""
    path = find_bridge_json(state_dir)
    if not path or not path.is_file():
        return None
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
        if isinstance(data, dict) and "url" in data and "token" in data:
            return data
    except (OSError, ValueError):
        pass
    return None


def bridge_request(method: str, path: str, body: dict | None = None,
                   state_dir: str | Path | None = None, timeout: float = 10.0) -> dict:
    """Makes an authenticated HTTP call to the local Nexus bridge server."""
    info = load_bridge_info(state_dir)
    if not info:
        return {"error": "Editor is not connected (bridge pairing file not found)"}

    base_url = info["url"].rstrip("/")
    token = info["token"]
    full_url = base_url + path
    parsed = urlsplit(full_url)

    # Bridge requires exact Host header matching 127.0.0.1:<port> and Bearer auth
    headers = {
        "Host": f"{parsed.hostname}:{parsed.port}",
        "Authorization": f"Bearer {token}",
    }

    data = None
    if body is not None:
        data = json.dumps(body, ensure_ascii=False).encode("utf-8")
        headers["Content-Type"] = "application/json"
        headers["Content-Length"] = str(len(data))

    req = urllib.request.Request(full_url, data=data, headers=headers, method=method)
    try:
        with urllib.request.urlopen(req, timeout=timeout) as response:
            payload = response.read().decode("utf-8")
            return json.loads(payload) if payload else {}
    except urllib.error.HTTPError as err:
        try:
            err_data = json.loads(err.read().decode("utf-8"))
            return {"error": err_data.get("error", f"HTTP {err.code}")}
        except Exception:
            return {"error": f"HTTP {err.code}: {err.reason}"}
    except urllib.error.URLError as err:
        return {"error": f"Nexus bridge connection failed: {err.reason}"}
    except Exception as err:
        return {"error": str(err)}


class NexusMCPServer:
    """Stdio JSON-RPC 2.0 MCP server implementation."""

    def __init__(self, state_dir: str | Path | None = None, stdin=None, stdout=None, call_timeout: float = 300.0, read_only: bool = False, task_id: str = ""):
        self.state_dir = state_dir
        self.stdin = stdin or sys.stdin
        self.stdout = stdout or sys.stdout
        self.call_timeout = call_timeout
        self.read_only = read_only
        self.task_id = task_id

    def send_response(self, response: dict) -> None:
        """Writes newline-delimited JSON-RPC response."""
        line = json.dumps(response, ensure_ascii=False)
        self.stdout.write(line + "\n")
        self.stdout.flush()

    def handle_initialize(self, request_id) -> None:
        result = {
            "protocolVersion": "2024-11-05",
            "capabilities": {
                "tools": {}
            },
            "serverInfo": {
                "name": "nexus",
                "version": "0.2.0"
            }
        }
        self.send_response({"jsonrpc": "2.0", "id": request_id, "result": result})

    def handle_tools_list(self, request_id) -> None:
        catalog = bridge_request("GET", "/v1/editor/catalog", state_dir=self.state_dir)
        if not catalog.get("connected") or "error" in catalog:
            # Editor not connected or unreachable -> empty tools list
            self.send_response({"jsonrpc": "2.0", "id": request_id, "result": {"tools": []}})
            return

        raw_tools = catalog.get("tools", [])
        mcp_tools = []
        for tool in raw_tools:
            if not isinstance(tool, dict):
                continue
            # Expose read and write tools (destructive tools remain disabled)
            if tool.get("class") not in ({"read"} if self.read_only else {"read", "write"}):
                continue
            mcp_tools.append({
                "name": tool["name"],
                "description": tool.get("description", ""),
                "inputSchema": mcp_input_schema(tool.get("input_schema") or {"type": "object", "properties": {}})
            })

        self.send_response({"jsonrpc": "2.0", "id": request_id, "result": {"tools": mcp_tools}})

    def handle_tools_call(self, request_id, params: dict) -> None:
        if not isinstance(params, dict):
            self.send_response({
                "jsonrpc": "2.0",
                "id": request_id,
                "result": {
                    "content": [{"type": "text", "text": "Error: Invalid parameters for tools/call"}],
                    "isError": True
                }
            })
            return

        tool_name = params.get("name")
        arguments = params.get("arguments", {})
        if not isinstance(tool_name, str) or not tool_name:
            self.send_response({
                "jsonrpc": "2.0",
                "id": request_id,
                "result": {
                    "content": [{"type": "text", "text": "Error: Tool name is required"}],
                    "isError": True
                }
            })
            return
        if not isinstance(arguments, dict):
            arguments = {}

        if self.read_only:
            catalog = bridge_request("GET", "/v1/editor/catalog", state_dir=self.state_dir)
            if not any(t.get("name") == tool_name and t.get("class") == "read" for t in catalog.get("tools", [])):
                self.send_response({"jsonrpc": "2.0", "id": request_id, "result": {"content": [{"type": "text", "text": "Error: Tool is unavailable in read-only mode"}], "isError": True}})
                return

        # Submit call to Editor queue via Bridge
        submit_resp = bridge_request("POST", "/v1/editor/calls", body={"tool": tool_name, "arguments": arguments, "task_id": self.task_id},
                                     state_dir=self.state_dir)
        if "error" in submit_resp:
            self.send_response({
                "jsonrpc": "2.0",
                "id": request_id,
                "result": {
                    "content": [{"type": "text", "text": f"Error: {submit_resp['error']}"}],
                    "isError": True
                }
            })
            return

        call_id = submit_resp.get("id")
        if not call_id:
            self.send_response({
                "jsonrpc": "2.0",
                "id": request_id,
                "result": {
                    "content": [{"type": "text", "text": "Error: Failed to queue tool call"}],
                    "isError": True
                }
            })
            return

        # Poll until completion or timeout
        deadline = time.monotonic() + self.call_timeout
        while time.monotonic() < deadline:
            time.sleep(0.05)
            call_resp = bridge_request("GET", f"/v1/editor/calls/{call_id}", state_dir=self.state_dir)
            if "error" in call_resp:
                self.send_response({
                    "jsonrpc": "2.0",
                    "id": request_id,
                    "result": {
                        "content": [{"type": "text", "text": f"Error: {call_resp['error']}"}],
                        "isError": True
                    }
                })
                return

            status = call_resp.get("status")
            if status == "completed":
                result = call_resp.get("result", {})
                parts = []
                summary = result.get("summary")
                data = result.get("data")
                if summary:
                    parts.append(str(summary))
                if data:
                    formatted = json.dumps(data, indent=2, ensure_ascii=False)
                    if len(formatted) > 4000:
                        formatted = json.dumps(data, ensure_ascii=False, separators=(',', ':'))
                    parts.append(formatted)
                text = "\n\n".join(parts) if parts else "Tool execution succeeded."
                content = [{"type": "text", "text": text}]
                if tool_name in CAPTURE_TOOLS:
                    try:
                        pairing = find_bridge_json(self.state_dir)
                        image = tool_capture(pairing.parent if pairing else None, data)
                        content.append({"type": "image", "data": image["data"], "mimeType": "image/png"})
                    except (OSError, ValueError) as error:
                        self.send_response({"jsonrpc": "2.0", "id": request_id, "result": {
                            "content": [{"type": "text", "text": "Capture image rejected: " + str(error)}], "isError": True}})
                        return
                self.send_response({
                    "jsonrpc": "2.0",
                    "id": request_id,
                    "result": {
                        "content": content,
                        "isError": False
                    }
                })
                return

            if status == "failed":
                result = call_resp.get("result", {})
                err_msg = result.get("error") or "Editor tool execution failed"
                self.send_response({
                    "jsonrpc": "2.0",
                    "id": request_id,
                    "result": {
                        "content": [{"type": "text", "text": f"Error: {err_msg}"}],
                        "isError": True
                    }
                })
                return

        # Timed out
        self.send_response({
            "jsonrpc": "2.0",
            "id": request_id,
            "result": {
                "content": [{"type": "text", "text": "Error: Tool execution timed out waiting for Editor response"}],
                "isError": True
            }
        })

    def process_message(self, message: dict) -> None:
        if not isinstance(message, dict):
            return

        msg_id = message.get("id")
        method = message.get("method")
        params = message.get("params", {})

        # Notifications (no id)
        if msg_id is None:
            if method in ("notifications/initialized", "initialized"):
                pass
            return

        if method == "initialize":
            self.handle_initialize(msg_id)
        elif method == "tools/list":
            self.handle_tools_list(msg_id)
        elif method == "tools/call":
            self.handle_tools_call(msg_id, params)
        elif method == "ping":
            self.send_response({"jsonrpc": "2.0", "id": msg_id, "result": {}})
        else:
            self.send_response({
                "jsonrpc": "2.0",
                "id": msg_id,
                "error": {"code": -32601, "message": f"Method not found: {method}"}
            })

    def read_message(self) -> dict | None:
        """Reads a JSON message supporting both newline-delimited JSON and Content-Length framing."""
        line = self.stdin.readline()
        if not line:
            return None
        line = line.strip()
        while not line:
            line = self.stdin.readline()
            if not line:
                return None
            line = line.strip()

        if line.lower().startswith("content-length:"):
            length = int(line.split(":", 1)[1].strip())
            # Skip remaining headers until blank line
            while True:
                header = self.stdin.readline()
                if not header or header.strip() == "":
                    break
            body = self.stdin.read(length)
            return json.loads(body)
        return json.loads(line)

    def run(self) -> None:
        """Runs the main stdio loop."""
        while True:
            try:
                msg = self.read_message()
                if msg is None:
                    break
                self.process_message(msg)
            except (json.JSONDecodeError, ValueError) as err:
                self.send_response({
                    "jsonrpc": "2.0",
                    "id": None,
                    "error": {"code": -32700, "message": f"Parse error: {err}"}
                })
            except Exception as err:
                self.send_response({
                    "jsonrpc": "2.0",
                    "id": None,
                    "error": {"code": -32603, "message": f"Internal error: {err}"}
                })


def main() -> None:
    parser = argparse.ArgumentParser(description="MotionSmith Nexus MCP Server")
    parser.add_argument("--state-dir", type=str, default="", help="Path to Saved/MotionSmithNexus")
    parser.add_argument("--read-only", action="store_true")
    parser.add_argument("--task-id", default="", help="Bridge job ID for task-scoped Editor calls")
    args = parser.parse_args()

    # Windows defaults stdio to the ANSI code page; MCP requires UTF-8 (actor/asset names may be non-ASCII).
    for stream in (sys.stdin, sys.stdout):
        stream.reconfigure(encoding="utf-8", newline="\n")
    state_dir = args.state_dir or os.environ.get("MOTIONSMITH_STATE_DIR", "")
    server = NexusMCPServer(state_dir=state_dir, read_only=args.read_only, task_id=args.task_id)
    server.run()


if __name__ == "__main__":
    main()
