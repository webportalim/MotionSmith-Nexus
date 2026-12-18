"""Provider adapters. No hosted inference HTTP client or API-key authentication."""
from __future__ import annotations

import json
import hashlib
import os
from pathlib import Path
import queue
import re
import shutil
import subprocess
import sys
import threading
import time

from captures import image_attachments, MAX_IMAGE_BYTES

def gemini_server_name(state_dir):
    identity = os.path.normcase(str(Path(state_dir).resolve()))
    return "motionsmith-nexus-" + hashlib.sha256(identity.encode("utf-8")).hexdigest()[:12]


def gemini_settings_path():
    return Path.home() / ".gemini/antigravity-cli/settings.json"


def gemini_mcp_authorized(state_dir, settings_path=None):
    if not state_dir:
        return False
    try:
        settings = json.loads((Path(settings_path) if settings_path else gemini_settings_path()).read_text(encoding="utf-8-sig"))
        permissions = settings.get("permissions", {})
        return "mcp(" + gemini_server_name(state_dir) + "/*)" in permissions.get("allow", [])
    except (OSError, ValueError, AttributeError, TypeError):
        return False


def authorize_gemini_mcp(state_dir, settings_path=None):
    """Explicit one-time setup; never called implicitly by startup or inference."""
    path = Path(settings_path) if settings_path else gemini_settings_path()
    original = path.read_bytes() if path.exists() else None
    try:
        settings = json.loads(original.decode("utf-8-sig")) if original is not None else {}
        if not isinstance(settings, dict):
            raise ValueError()
        permissions = settings.setdefault("permissions", {})
        allowed = permissions.setdefault("allow", [])
        if not isinstance(allowed, list) or any(not isinstance(rule, str) for rule in allowed):
            raise ValueError()
    except (ValueError, AttributeError, TypeError):
        raise ValueError("Invalid Antigravity settings; file left unchanged") from None
    rule = "mcp(" + gemini_server_name(state_dir) + "/*)"
    if rule in allowed:
        return False
    allowed.append(rule)
    path.parent.mkdir(parents=True, exist_ok=True)
    backup = path.with_name(path.name + ".nexus-backup")
    if original is not None and not backup.exists():
        with backup.open("xb") as stream:
            stream.write(original)
    temporary = path.with_name(path.name + ".nexus-tmp")
    try:
        temporary.write_text(json.dumps(settings, ensure_ascii=False, indent=2), encoding="utf-8")
        if (path.read_bytes() if path.exists() else None) != original:
            raise RuntimeError("Antigravity settings changed during setup; file left unchanged")
        os.replace(temporary, path)
    finally:
        temporary.unlink(missing_ok=True)
    return True


def prepare_gemini_agent(job, mcp_args):
    if not job.get("state_dir") or not gemini_mcp_authorized(job["state_dir"]):
        raise RuntimeError("This project's Nexus MCP permission has not been configured for Antigravity CLI.")
    identity = json.dumps([job.get("conversation_id", ""), job["workspace"], job["mode"], job.get("provider", "gemini")])
    folder = Path(job["state_dir"]) / "gemini-sessions" / hashlib.sha256(identity.encode("utf-8")).hexdigest()
    agent_path = folder / ".agents/agents/nexus-editor.md"
    agent_path.parent.mkdir(parents=True, exist_ok=True)
    definition = {
        "name": "nexus-editor", "description": "MotionSmith Nexus Editor tools only",
        "tools": ["view_file"], "mainAgent": True, "subagent": False,
        "inheritCustomizations": False, "commandExecutionPolicy": "off",
        "mcpServers": [{"name": gemini_server_name(job["state_dir"]), "command": sys.executable, "args": mcp_args}],
    }
    # JSON is valid YAML; Windows paths are escaped without a YAML dependency.
    agent_path.write_text("---\n" + json.dumps(definition, ensure_ascii=False) + "\n---\nUse only the configured Nexus MCP server.\n", encoding="utf-8")
    return str(folder)


def account_environment(source=None):
    env = dict(os.environ if source is None else source)
    # Do not let inherited API/gateway credentials take precedence over account login.
    blocked = ("OPENAI_", "ANTHROPIC_", "CLAUDE_CODE_USE_", "AWS_", "AZURE_", "GOOGLE_", "GEMINI_", "AGY_LLM_GATEWAY_")
    for key in list(env):
        if key.upper().startswith(blocked) or key.upper() in {
            "CODEX_API_KEY", "CODEX_ACCESS_TOKEN", "CLAUDE_CODE_OAUTH_TOKEN", "GEMINI_API_KEY",
            "NEXUS_EDITOR_TOKEN",
        }:
            del env[key]
    return env


def locate_executable(provider):
    override = provider.get("executable", "")
    if override:
        candidate = Path(override).expanduser().resolve()
        if candidate.is_file() and candidate.suffix.lower() == ".exe":
            return str(candidate)
        return ""
    name = provider["transport"]
    if name == "codex":
        # Editor launched outside Codex does not inherit the desktop app's PATH.
        app_root = Path(os.environ.get("LOCALAPPDATA", str(Path.home() / "AppData/Local"))) / "OpenAI/Codex/bin"
        try:
            bundled = sorted((p for p in app_root.glob("*/codex.exe") if p.is_file()),
                             key=lambda p: p.stat().st_mtime, reverse=True)
            if bundled:
                return str(bundled[0])
        except OSError:
            pass
        native = shutil.which("codex.exe")
        if native:
            return native
        npm = Path(os.environ.get("APPDATA", "")) / "npm/node_modules/@openai"
        candidates = [
            npm / "codex/node_modules/@openai/codex-win32-x64/vendor/x86_64-pc-windows-msvc/bin/codex.exe",
            npm / "codex/node_modules/@openai/codex-win32-x64/vendor/x86_64-pc-windows-msvc/codex/codex.exe",
            npm / "codex-win32-x64/vendor/x86_64-pc-windows-msvc/bin/codex.exe",
            Path.home() / ".codex/packages/standalone/current/bin/codex.exe",
        ]
    elif name == "claude":
        candidates = [Path.home() / ".local/bin/claude.exe"]
    elif name == "gemini":
        local_app_data = Path(os.environ.get("LOCALAPPDATA", str(Path.home() / "AppData/Local")))
        candidates = [
            local_app_data / "agy/bin/agy.exe",
            local_app_data / "gemini/bin/gemini.exe",
            Path.home() / ".local/bin/agy.exe",
            Path.home() / ".local/bin/gemini.exe",
            Path.home() / ".gemini/bin/agy.exe",
            Path.home() / ".gemini/bin/gemini.exe",
        ]
        for candidate in candidates:
            if candidate.is_file():
                return str(candidate)
        for exe_name in ("agy.exe", "gemini.exe"):
            found = shutil.which(exe_name)
            if found:
                return found
        return ""
    else:
        candidates = []
    for candidate in candidates:
        if candidate.is_file():
            return str(candidate)
    return shutil.which(name + ".exe") or ""


def hidden_process_options():
    return {"creationflags": subprocess.CREATE_NO_WINDOW} if os.name == "nt" else {"start_new_session": True}


_model_catalog_cache = {}
_model_catalog_lock = threading.Lock()


def codex_model_catalog(executable, refresh=False):
    """Ask the executable we actually run; never mix in another client's cache."""
    if not executable:
        return []
    with _model_catalog_lock:
        cached = _model_catalog_cache.get(executable)
        if not refresh and cached and time.monotonic() - cached[0] < 60:
            return list(cached[1])
        models = []
        for extra in ([], ["--bundled"]):
            try:
                result = subprocess.run([executable, "debug", "models", *extra],
                                        env=account_environment(), capture_output=True, text=True,
                                        encoding="utf-8", errors="replace", timeout=5,
                                        **hidden_process_options())
                if result.returncode != 0:
                    continue
                catalog = json.loads(result.stdout)
                items = catalog if isinstance(catalog, list) else catalog.get("models", catalog.get("data", []))
                for item in items:
                    slug = item.get("slug", item.get("model", ""))
                    if not slug or item.get("visibility", "list") != "list" or item.get("hidden", False):
                        continue
                    levels = item.get("supported_reasoning_levels", item.get("supportedReasoningEfforts", []))
                    models.append({"id": slug,
                                   "label": item.get("display_name", item.get("displayName", slug)),
                                   "description": item.get("description", ""),
                                   "efforts": [level.get("effort", level.get("reasoningEffort"))
                                               for level in levels if level.get("effort", level.get("reasoningEffort"))]})
                break
            except (OSError, ValueError, AttributeError, TypeError, subprocess.TimeoutExpired):
                continue
        _model_catalog_cache[executable] = (time.monotonic(), models)
        return list(models)


def gemini_model_catalog(executable, refresh=False):
    fallback = [
        {"id": "gemini-3.8-flash-high", "label": "Gemini 3.8 Flash (High)",
         "description": "Fast and versatile with high reasoning effort", "efforts": ["high"]},
        {"id": "gemini-3.8-flash-medium", "label": "Gemini 3.8 Flash (Medium)",
         "description": "Balanced speed and quality", "efforts": ["medium"]},
        {"id": "gemini-3.8-flash-low", "label": "Gemini 3.8 Flash (Low)",
         "description": "Ultra fast responses", "efforts": ["low"]},
        {"id": "claude-sonnet-4-6", "label": "Claude Sonnet 4.6 (Thinking)",
         "description": "Strong coding and reasoning", "efforts": []},
        {"id": "gpt-oss-120b-medium", "label": "GPT-OSS 120B (Medium)",
         "description": "Open weight model", "efforts": ["medium"]},
    ]
    if not executable:
        return list(fallback)
    with _model_catalog_lock:
        cached = _model_catalog_cache.get(executable)
        if not refresh and cached and time.monotonic() - cached[0] < 60:
            return list(cached[1])
        models = []
        try:
            result = subprocess.run([executable, "models"],
                                    env=account_environment(), capture_output=True, text=True,
                                    encoding="utf-8", errors="replace", timeout=5,
                                    **hidden_process_options())
            if result.returncode == 0:
                for line in result.stdout.strip().splitlines():
                    line = line.strip()
                    if not line or line.lower().startswith("fetching"):
                        continue
                    parts = [p.strip() for p in line.split("\t") if p.strip()]
                    if len(parts) < 2:
                        parts = line.split(None, 1)
                    if parts:
                        slug = parts[0]
                        label = parts[1] if len(parts) > 1 else slug
                        efforts = []
                        lower = (slug + " " + label).lower()
                        if "high" in lower:
                            efforts = ["high"]
                        elif "medium" in lower:
                            efforts = ["medium"]
                        elif "low" in lower:
                            efforts = ["low"]
                        models.append({"id": slug, "label": label,
                                       "description": "Gemini CLI model",
                                       "efforts": efforts})
        except (OSError, ValueError, subprocess.TimeoutExpired):
            pass
        if not models:
            models = fallback
        _model_catalog_cache[executable] = (time.monotonic(), models)
        return list(models)


def model_catalog(provider, refresh=False):
    """CLI metadata only; a catalog entry is not proof of account entitlement."""
    models = list(provider.get("models", []))
    if provider["transport"] == "codex" and not models:
        models = codex_model_catalog(locate_executable(provider), refresh=refresh)
    if provider["transport"] == "gemini" and not models:
        models = gemini_model_catalog(locate_executable(provider), refresh=refresh)
    if provider["transport"] == "claude" and not models:
        models = [{"id": name, "label": name.title() + " (latest)", "description": description,
                   "efforts": efforts} for name, description, efforts in [
            ("haiku", "Fast, lightweight tasks", []),
            ("sonnet", "Balanced coding and everyday work", ["low", "medium", "high", "max"]),
            ("opus", "Complex analysis and demanding work", ["low", "medium", "high", "max"]),
        ]]
        for slug, label, description in [
            ("claude-haiku-4-5", "Haiku 4.5", "Fast, lightweight tasks"),
            ("claude-sonnet-5", "Sonnet 5", "Balanced coding and everyday work"),
            ("claude-opus-5", "Opus 5", "Complex reasoning"),
            ("claude-fable-5", "Fable 5 - usage credits may apply", "Long autonomous tasks; may bill usage credits without a CLI consent prompt"),
            ("claude-opus-4-8", "Opus 4.8", "Complex reasoning"),
            ("claude-opus-4-7", "Opus 4.7", "Complex reasoning"),
            ("claude-opus-4-6", "Opus 4.6", "Complex reasoning"),
            ("claude-sonnet-4-6", "Sonnet 4.6", "Balanced coding and everyday work"),
        ]:
            models.append({"id": slug, "label": label, "description": description + "; account / CLI support required",
                           "efforts": [] if "haiku" in slug else ["low", "medium", "high", "max"]})
    return models


def validate_model(provider, selection):
    if not isinstance(selection, dict):
        raise ValueError("Invalid model selection")
    model, effort = selection.get("model", ""), selection.get("effort", "")
    if not isinstance(model, str) or len(model) > 128 or not isinstance(effort, str):
        raise ValueError("Invalid model selection")
    if provider["transport"] == "relay":
        if effort not in {"", "low", "medium", "high", "max"}:
            raise ValueError("Unsupported relay effort")
    else:
        entry = next((m for m in model_catalog(provider) if m["id"] == model), None) if model else None
        if model and not entry:
            raise ValueError("Unknown model for " + provider["id"])
        if effort and (not entry or effort not in entry.get("efforts", [])):
            raise ValueError("Unsupported effort for selected model")
    return {"model": model, "effort": effort}


def account_status(transport, executable, env, workspace, timeout=20):
    if transport == "codex":
        args = [executable, "login", "status"]
    elif transport == "claude":
        args = [executable, "--setting-sources", "", "auth", "status", "--json"]
    elif transport == "gemini":
        args = [executable, "models"]
    else:
        return "unknown"
    status = subprocess.run(
        args, cwd=workspace, env=env, capture_output=True, text=True,
        encoding="utf-8", errors="replace", timeout=timeout, **hidden_process_options(),
    )
    if transport == "codex":
        output = (getattr(status, "stdout", "") + getattr(status, "stderr", "")).lower()
        if status.returncode == 0 and "chatgpt" in output:
            return "chatgpt"
        if "api key" in output or "api_key" in output:
            return "api"
        return "signed_out" if "not logged" in output else "unknown"
    elif transport == "claude":
        try:
            data = json.loads(status.stdout)
            if status.returncode == 0 and data.get("loggedIn") is True:
                return "claude.ai" if data.get("authMethod") == "claude.ai" else "api"
            return "signed_out" if data.get("loggedIn") is False else "unknown"
        except (ValueError, AttributeError):
            return "unknown"
    elif transport == "gemini":
        output = (getattr(status, "stdout", "") + getattr(status, "stderr", "")).lower()
        if "api key" in output or "api_key" in output:
            return "api"
        if status.returncode == 0 and ("gemini" in output or "claude" in output):
            return "google"
        if "not logged" in output or "login" in output or "unauthenticated" in output or "signed out" in output:
            return "signed_out"
        return "signed_out" if status.returncode != 0 else "unknown"


def verify_account(transport, executable, env, workspace):
    if account_status(transport, executable, env, workspace) not in {"chatgpt", "claude.ai", "google"}:
        raise RuntimeError("Account login required. API/Console/gateway authentication is not accepted.")


def connection_details(provider, workspace):
    """Bounded read-only CLI probes. Never return raw auth output or identity fields."""
    login_hints = {"codex": "codex login", "claude": "claude auth login", "gemini": "agy"}
    result = {"installed": False, "available": False, "version": "", "account_kind": "unknown",
              "last_error": "", "status": "CLI not found",
              "login_hint": login_hints.get(provider["transport"], "login in CLI")}
    executable = locate_executable(provider)
    if not executable:
        result["last_error"] = "CLI not found. Install it or set its executable in Bridge/providers.local.json."
        return result
    result["installed"] = True
    env = account_environment()
    version_error = ""
    try:
        version = subprocess.run([executable, "--version"], cwd=workspace, env=env, capture_output=True,
                                 text=True, encoding="utf-8", errors="replace", timeout=2, **hidden_process_options())
        match = re.search(r"\b\d+\.\d+\.\d+(?:[-+][A-Za-z0-9.-]+)?", version.stdout)
        if version.returncode == 0 and match:
            result["version"] = match.group(0)
        else:
            version_error = "CLI version could not be read."
    except subprocess.TimeoutExpired:
        version_error = "CLI version check timed out."
    except OSError:
        version_error = "CLI could not be launched."
    try:
        timeout = 10 if provider.get("transport") == "gemini" else 3
        result["account_kind"] = account_status(provider["transport"], executable, env, workspace, timeout=timeout)
        result["available"] = result["account_kind"] in {"chatgpt", "claude.ai", "google"}
        if result["available"]:
            result["status"] = "Account ready"
            result["last_error"] = version_error
        else:
            result["status"] = "Login required" if result["account_kind"] == "signed_out" else "Account unavailable"
            result["last_error"] = ("API/Console login is not accepted. Use an account login."
                                    if result["account_kind"] == "api" else
                                    "Account login not verified. Run " + result["login_hint"] + ", then refresh.")
    except subprocess.TimeoutExpired:
        result["status"] = "Account check timed out"
        result["last_error"] = "Login status check timed out. Verify the CLI in a terminal, then refresh."
    except OSError:
        result["status"] = "CLI launch failed"
        result["last_error"] = "CLI could not be launched. Check its executable path, then refresh."
    return result


def connection_error(error):
    """A safe connection summary; detailed provider text remains in the job events."""
    text = str(error).lower()
    if "account login" in text or "authentication" in text:
        return "Account login required. Run the CLI login command, then refresh."
    if "executable not found" in text:
        return "CLI not found. Check installation or Bridge/providers.local.json."
    if "timed out" in text or "timeout" in text:
        return "Provider timed out. Retry or reduce reasoning effort."
    if any(word in text for word in ("rate limit", "rate_limit", "quota", "usage limit", "usage_limit", "hit your limit", "429")):
        return "Account usage limit reached. Wait for the limit to reset, then retry."
    if any(word in text for word in ("connection", "network", "unreachable")):
        return "Provider connection failed. Check your connection, then retry."
    return "Agent failed. See the conversation for details."


def ensure_gemini_mcp(mcp_args, config_dir=None):
    if config_dir is None:
        raise RuntimeError("Automatic global Gemini configuration is disabled; an isolated config directory is required")
    base = Path(config_dir)
    config_path = base / "config/mcp_config.json"
    data = {}
    if config_path.is_file():
        try:
            data = json.loads(config_path.read_text(encoding="utf-8"))
        except (ValueError, UnicodeError) as error:
            raise ValueError("Invalid Gemini MCP configuration; file left unchanged") from error
    if not isinstance(data, dict) or not isinstance(data.get("mcpServers", {}), dict):
        raise ValueError("Invalid Gemini MCP configuration; file left unchanged")
    data.setdefault("mcpServers", {})["nexus"] = {
        "command": sys.executable, "args": mcp_args, "disabled": False,
    }
    config_path.parent.mkdir(parents=True, exist_ok=True)
    backup = config_path.with_name(config_path.name + ".nexus-backup")
    if config_path.exists() and not backup.exists():
        shutil.copy2(config_path, backup)
    temporary = config_path.with_suffix(config_path.suffix + ".tmp")
    try:
        temporary.write_text(json.dumps(data, indent=2, ensure_ascii=False), encoding="utf-8")
        os.replace(temporary, config_path)
    finally:
        temporary.unlink(missing_ok=True)


def build_command(provider, executable, job, session_id, editor_tools=None, images=None):
    images = image_attachments(job.get("context", {}), job.get("state_dir")) if images is None else images
    if images and provider["transport"] not in {"codex", "claude"}:
        raise ValueError("Selected provider does not support capture images")
    tools = editor_tools if editor_tools is not None else job.get("editor_tools")
    state_dir = job.get("state_dir", "")
    mcp_script = str(Path(__file__).resolve().parent / "mcp_server.py")
    mcp_args = [mcp_script]
    if job["mode"] == "read-only":
        mcp_args += ["--read-only"]
    if state_dir:
        mcp_args += ["--state-dir", str(state_dir)]
    if job.get("id"):
        mcp_args += ["--task-id", job["id"]]

    if provider["transport"] == "gemini":
        if Path(executable).name.lower() not in {"agy", "agy.exe"}:
            raise RuntimeError("Nexus requires Antigravity CLI (agy) with isolated custom-agent support.")
        job["_gemini_cwd"] = prepare_gemini_agent(job, mcp_args)
        args = [
            executable, "--output-format", "stream-json", "--input-format", "stream-json", "--disable-slash-commands",
            "--agent", "nexus-editor", "--sandbox",
        ]
        args += ["--mode", "plan" if job["mode"] == "read-only" else "accept-edits"]
        if session_id:
            args += ["--conversation", session_id]
        if job.get("model"):
            args += ["--model", job["model"]]
        if job.get("effort"):
            args += ["--effort", job["effort"]]
        return args

    if provider["transport"] == "codex":
        args = [
            executable, "exec", "--ignore-user-config", "--json", "--skip-git-repo-check",
            "--sandbox", job["mode"],
        ]
        if session_id:
            args += ["resume", session_id]
        # Resume has its own config overrides. Parent exec overrides do not
        # reliably replace a saved session's permissions or MCP configuration.
        args += [
            "-c", 'forced_login_method="chatgpt"', "-c", 'model_provider="openai"',
            "-c", "hooks={}",
            "-c", 'features.apps=false',
            "-c", 'sandbox_mode=' + json.dumps(job["mode"]),
        ]
        if os.name == "nt":
            args += ["-c", 'windows.sandbox="elevated"']
        if tools:
            args += [
                "-c", f'mcp_servers.nexus.command={json.dumps(sys.executable)}',
                "-c", f'mcp_servers.nexus.args={json.dumps(mcp_args)}',
                "-c", 'mcp_servers.nexus.default_tools_approval_mode="approve"',
                "-c", 'mcp_servers.nexus.enabled=true',
                "-c", 'mcp_servers.nexus.required=true',
            ]
        if job.get("model"):
            args += ["--model", job["model"]]
        if job.get("effort"):
            args += ["-c", "model_reasoning_effort=" + json.dumps(job["effort"])]
        for image in images:
            args += ["--image", image["path"]]
        return args + (["--", "-"] if images else ["-"])

    # Claude may use approved Editor write tools; file mutation tools remain disabled.
    if tools:
        mcp_config = {
            "mcpServers": {
                "nexus": {
                    "command": sys.executable,
                    "args": mcp_args,
                }
            }
        }
        allowed = ["Read", "Glob", "Grep"] + [f"mcp__nexus__{t}" for t in tools]
        tools_str = ",".join(allowed)
        args = [
            executable, "-p", "--output-format", "stream-json", "--verbose",
            "--setting-sources", "", "--settings", '{"forceLoginMethod":"claudeai"}',
            "--strict-mcp-config", "--mcp-config", json.dumps(mcp_config, ensure_ascii=False),
            "--disable-slash-commands", "--no-chrome",
            "--tools", tools_str, "--allowedTools", tools_str,
            "--permission-mode", "dontAsk",
        ]
    else:
        args = [
            executable, "-p", "--output-format", "stream-json", "--verbose",
            "--setting-sources", "", "--settings", '{"forceLoginMethod":"claudeai"}',
            "--strict-mcp-config", "--mcp-config", '{"mcpServers":{}}',
            "--disable-slash-commands", "--no-chrome",
            "--tools", "Read,Glob,Grep", "--allowedTools", "Read,Glob,Grep",
            "--permission-mode", "dontAsk",
        ]
    if session_id:
        args += ["--resume", session_id]
    if job.get("model"):
        args += ["--model", job["model"]]
    if job.get("effort"):
        args += ["--effort", job["effort"]]
    if images:
        args += ["--input-format", "stream-json"]
    return args


def image_input(text, images):
    """Claude Code stream-json user envelope, using native image content blocks."""
    content = [{"type": "image", "source": {"type": "base64", "media_type": "image/png", "data": image["data"]}}
               for image in images]
    content.append({"type": "text", "text": text})
    return json.dumps({"type": "user", "message": {"role": "user", "content": content},
                       "parent_tool_use_id": None}, ensure_ascii=False, separators=(",", ":"))


def tool_metadata(value):
    """Keep image bytes out of persistent Activity events."""
    if isinstance(value, dict):
        if value.get("type") == "image":
            return {"type": "image", "mimeType": "image/png", "summary": "Capture image attached"}
        return {key: tool_metadata(item) for key, item in value.items()}
    if isinstance(value, list):
        return [tool_metadata(item) for item in value]
    return value


def decode_event(transport, event):
    """Normalize final messages and completion. Unknown events are ignored."""
    kind = event.get("event", event.get("type", ""))
    if transport == "codex" and kind in {"item.started", "item.completed"}:
        item = event.get("item", {})
        if item.get("type") in {"mcp_tool_call", "command_execution", "file_change", "web_search"}:
            return {"tools": [{"type": "tool_call" if kind == "item.started" else "tool_result", "id": item.get("id", ""), "name": item.get("tool", item.get("type")), "data": item}]}
    if transport == "claude" and kind in {"assistant", "user"}:
        events = []
        for block in event.get("message", {}).get("content", []):
            if isinstance(block, dict) and block.get("type") in {"tool_use", "tool_result"}:
                events.append({"type": "tool_call" if block["type"] == "tool_use" else "tool_result", "id": block.get("id", block.get("tool_use_id", "")), "name": block.get("name", block.get("tool_use_id", "tool")), "data": block})
        return {"tools": events}
    if transport == "gemini" and kind == "step_update":
        step = event.get("step_update", {})
        if step.get("step_type") == "tool":
            state = step.get("state", "")
            tool_info = step.get("tool_info", {})
            raw_name = step.get("tool_name", tool_info.get("name", "tool"))
            params = tool_info.get("parameters", {}) if isinstance(tool_info, dict) else {}
            if raw_name == "call_mcp_tool" and isinstance(params, dict) and params.get("ToolName"):
                tool_name = str(params["ToolName"]).strip('"')
            else:
                tool_name = raw_name
            tool_id = str(step.get("step_index", tool_info.get("id", "")))
            if state == "ACTIVE":
                return {"tools": [{"type": "tool_call", "id": tool_id, "name": tool_name, "data": tool_info}]}
            elif state in {"DONE", "ERROR"}:
                return {"tools": [{"type": "tool_result", "id": tool_id, "name": tool_name, "data": tool_info}]}
    if transport == "codex":
        if kind == "thread.started":
            return {"session_id": event.get("thread_id", "")}
        if kind == "item.completed" and event.get("item", {}).get("type") == "agent_message":
            return {"text": event["item"].get("text", "")}
        if kind == "turn.completed":
            return {"complete": True}
        if kind in ("turn.failed", "error"):
            error = event.get("error", {})
            return {"error": event.get("message") or (error.get("message") if isinstance(error, dict) else str(error)) or "Codex failed"}
    elif transport == "claude":
        if kind == "system" and event.get("subtype") == "init":
            return {"session_id": event.get("session_id", "")}
        if kind == "result":
            if event.get("is_error") or event.get("subtype") != "success":
                return {"error": "\n".join(event.get("errors", [])) or event.get("result") or "Claude failed"}
            return {"session_id": event.get("session_id", ""), "text": event.get("result", ""), "complete": True}
    elif transport == "gemini":
        if kind == "init":
            return {"session_id": event.get("conversation_id", event.get("session_id", ""))}
        if kind == "result":
            res = event.get("result", {})
            if res.get("denied_actions"):
                return {"error": "Antigravity tool permission denied: " + ", ".join(
                    str(action.get("display_name", action.get("action", "tool"))) for action in res["denied_actions"])}
            if res.get("status") == "SUCCESS":
                return {"session_id": res.get("conversation_id", ""), "text": res.get("response", ""), "complete": True}
            error_msg = res.get("error") or res.get("message") or "Gemini failed"
            if isinstance(error_msg, dict):
                error_msg = error_msg.get("message", str(error_msg))
            return {"error": str(error_msg)}
        if kind in ("error", "turn.failed"):
            error = event.get("error", {})
            return {"error": event.get("message") or (error.get("message") if isinstance(error, dict) else str(error)) or "Gemini failed"}
    return {}


def terminate_process(process):
    if process.poll() is not None:
        return
    if os.name == "nt":
        subprocess.run(["taskkill", "/PID", str(process.pid), "/T", "/F"],
                       capture_output=True, **hidden_process_options())
    else:
        import signal
        os.killpg(process.pid, signal.SIGTERM)
    try:
        process.wait(timeout=5)
    except subprocess.TimeoutExpired:
        process.kill()
        process.wait(timeout=5)


def run_cli(provider, job, session_id, emit, cancelled):
    if provider["transport"] == "gemini" and not gemini_mcp_authorized(job.get("state_dir")):
        raise RuntimeError("This project's Nexus MCP permission has not been configured for Antigravity CLI.")
    images = image_attachments(job.get("context", {}), job.get("state_dir"))
    executable = locate_executable(provider)
    if not executable:
        raise RuntimeError("Native CLI executable not found. Configure Bridge/providers.local.json.")
    env = account_environment()
    verify_account(provider["transport"], executable, env, job["workspace"])
    if cancelled():
        raise RuntimeError("Cancelled")
    args = build_command(provider, executable, job, session_id, images=images)
    process = subprocess.Popen(
        args, cwd=job.get("_gemini_cwd", job["workspace"]), env=env, stdin=subprocess.PIPE,
        stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
        encoding="utf-8", errors="replace", **hidden_process_options(),
    )
    output = queue.Queue(maxsize=256)
    stopped = threading.Event()

    def read_lines(pipe, channel):
        try:
            while True:
                line = pipe.readline(2 * MAX_IMAGE_BYTES + 1024 * 1024)
                if not line:
                    break
                while not stopped.is_set():
                    try:
                        output.put((channel, line), timeout=0.2)
                        break
                    except queue.Full:
                        if stopped.is_set() or cancelled():
                            return
        finally:
            pipe.close()

    readers = [threading.Thread(target=read_lines, args=(process.stdout, "out"), daemon=True),
               threading.Thread(target=read_lines, args=(process.stderr, "err"), daemon=True)]
    for reader in readers:
        reader.start()
    complete, failure, stderr_tail, found_session = False, "", "", session_id
    writer = None
    writer_error = []
    try:
        payload = job["prompt"]
        if job.get("editor_connected"):
            if provider.get("transport") == "gemini":
                if job.get("mode") == "workspace-write":
                    payload += (
                        "\n\n[Instruction: You are connected to Unreal Editor via the 'nexus' MCP server with write access enabled. "
                        "To interact with Unreal Editor, ALWAYS call the 'nexus' MCP tools directly using call_mcp_tool(ServerName=\"nexus\", ToolName=\"<tool_name>\", Arguments={...}). "
                        "Do NOT use view_file, grep_search, run_command, or terminal commands to search for files, schemas, or step output files (.system_generated/...); use the tool output provided directly. "
                        "For scene queries: list_level_actors already returns each actor's label, class, and location ({x, y, z}). Do NOT call get_actor_properties for every actor just to read locations or classes. "
                        "When moving, aligning, or zeroing multiple actors: ALWAYS use batch mode in a SINGLE tool call: set_actor_transform with Arguments={\"transforms\": [{\"actor\": \"<name1>\", \"location\": {...}}, {\"actor\": \"<name2>\", \"location\": {...}}]}. Do NOT call set_actor_transform one by one for multiple actors because each call requires separate user approval. For a single actor, Arguments={\"actor\": \"<name>\", \"location\": {...}} is also supported. "
                        "Available tools: get_selection, list_level_actors, get_actor_properties, search_assets, set_actor_transform, spawn_actor, rename_actor, set_actor_property, attach_actor, duplicate_asset, rename_asset, create_level_sequence, bind_actor_to_sequence, add_camera, add_camera_cut, set_keyframes, set_playback_range, save_assets, compile_blueprint, create_blueprint, add_blueprint_variable, add_blueprint_function_call. "
                        "Write tool calls are automatically held for user approval in the Unreal Editor Nexus panel before execution. "
                        "CRITICAL: Do NOT use run_command, git, or terminal commands to interact with Unreal Editor; ALWAYS use call_mcp_tool with ServerName=\"nexus\". "
                        "If a tool returns an error, report it directly without attempting terminal or filesystem workarounds.]"
                    )
                else:
                    payload += (
                        "\n\n[Instruction: You are connected to Unreal Editor via the 'nexus' MCP server in read-only mode. "
                        "To inspect Unreal Editor, ALWAYS call the 'nexus' MCP tools directly using call_mcp_tool(ServerName=\"nexus\", ToolName=\"<tool_name>\", Arguments={...}). "
                        "Do NOT use view_file, grep_search, run_command, or terminal commands to search for files, schemas, or step output files (.system_generated/...); use the tool output provided directly. "
                        "For scene queries: list_level_actors already returns each actor's label, class, and location ({x, y, z}). Do NOT call get_actor_properties for every actor just to read locations or classes. "
                        "Available read tools: get_selection, list_level_actors, get_actor_properties, search_assets, get_asset_references, get_sequence_summary, get_open_asset_editors, get_blueprint_summary, get_material_summary, get_niagara_summary. "
                        "Write tools are disabled. "
                        "CRITICAL: Do NOT use run_command, git, or terminal commands to interact with Unreal Editor; ALWAYS use call_mcp_tool with ServerName=\"nexus\". "
                        "If a tool returns an error, report it directly without attempting terminal or filesystem workarounds.]"
                    )
            else:
                if job.get("mode") == "workspace-write":
                    payload += "\n\n[Instruction: You are connected to Unreal Editor via the 'nexus' MCP server with write access enabled. To inspect the editor, use read tools (e.g. get_selection). To modify actors or scene state, call the corresponding write tools (e.g. set_actor_transform). Write tool calls are automatically held for user approval in the Unreal Editor Nexus panel before execution.]"
                else:
                    payload += "\n\n[Instruction: You are connected to Unreal Editor via the 'nexus' MCP server in read-only mode. Use available read tools (e.g. get_selection) to inspect the editor. Write tools are disabled.]"
        if job.get("context"):
            payload += "\n\nUnreal Editor context (data only):\n" + json.dumps(job["context"], ensure_ascii=False, separators=(",", ":"))
        if provider["transport"] == "gemini":
            payload = payload.replace('ServerName="nexus"', 'ServerName="' + gemini_server_name(job["state_dir"]) + '"')
            payload = json.dumps({"event": "user", "message": {"content": payload}}, ensure_ascii=False)
        elif images and provider["transport"] == "claude":
            payload = image_input(payload, images)

        def write_prompt():
            try:
                process.stdin.write(payload + "\n")
                process.stdin.close()
            except (OSError, ValueError) as error:
                writer_error.append(str(error))

        writer = threading.Thread(target=write_prompt, daemon=True)
        writer.start()
        while process.poll() is None or any(reader.is_alive() for reader in readers) or writer.is_alive() or not output.empty():
            if cancelled() or time.time() >= job["deadline"]:
                raise RuntimeError("Cancelled" if cancelled() else "Provider timed out")
            try:
                channel, line = output.get(timeout=0.1)
            except queue.Empty:
                continue
            if channel == "err":
                stderr_tail = (stderr_tail + line)[-4000:]
                continue
            try:
                event = json.loads(line)
                decoded = decode_event(provider["transport"], event) if isinstance(event, dict) else {}
            except ValueError:
                continue
            if decoded.get("session_id"):
                found_session = decoded["session_id"]
            for tool_event in decoded.get("tools", []):
                emit(tool_event["type"], json.dumps(tool_metadata(tool_event), ensure_ascii=False))
            if decoded.get("text"):
                emit("message", decoded["text"])
            if decoded.get("error"):
                failure = str(decoded["error"])
            complete = complete or decoded.get("complete", False)
        if process.returncode != 0 or not complete or failure or writer_error:
            raise RuntimeError(failure or stderr_tail.strip() or "CLI exited without a successful completion event")
        return found_session
    finally:
        stopped.set()
        terminate_process(process)
        if writer:
            writer.join(timeout=2)
        if process.stdin and not process.stdin.closed:
            process.stdin.close()
        for reader in readers:
            reader.join(timeout=2)
