"""Task file checkpoints. No checkout, stash apply, reset or user-index changes."""
from __future__ import annotations

import hashlib
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import subprocess
import uuid

MAX_SNAPSHOT_BYTES = 50 * 1024 * 1024
EXCLUDED = {".git", ".codex", ".agents", ".aws", ".vs", "saved", "binaries",
            "intermediate", "deriveddatacache", "backups", "task-backups", "content", "__pycache__"}


def _path(root, relative):
    parts = PurePosixPath(relative).parts
    if not parts or PurePosixPath(relative).is_absolute() or "\\" in relative or ":" in relative or any(p in {".", ".."} or p.lower() in EXCLUDED for p in parts):
        raise ValueError("Unsafe snapshot path")
    target = root
    for part in parts:
        target /= part
        try:
            info = target.lstat()
            if target.is_symlink() or getattr(info, "st_file_attributes", 0) & 0x400:
                raise ValueError("Snapshot paths cannot cross links or junctions")
        except FileNotFoundError:
            pass
    if not target.resolve().is_relative_to(root):
        raise ValueError("Snapshot path is outside the workspace")
    return target


def _excluded(relative):
    return any(p.lower() in EXCLUDED for p in PurePosixPath(relative).parts) or PurePosixPath(relative).name.lower() == "providers.local.json"


def _git(root, *args, required=True):
    env = {k: v for k, v in os.environ.items() if not k.upper().startswith("GIT_")}
    result = subprocess.run(["git", "-c", "core.fsmonitor=false", "-C", str(root), *args],
        env=env, capture_output=True, timeout=60,
        **({"creationflags": subprocess.CREATE_NO_WINDOW} if os.name == "nt" else {}))
    if required and result.returncode:
        raise OSError("Git checkpoint command failed")
    return result.stdout if result.returncode == 0 else None


def _text(data):
    return data.startswith((b"\xff\xfe", b"\xfe\xff")) or b"\x00" not in data


def _in_scope(relative):
    path = PurePosixPath(relative)
    parts = tuple(p.lower() for p in path.parts)
    source = parts[0] in {"source", "config"} or (len(parts) > 2 and parts[0] == "plugins" and parts[2] == "source")
    return not _excluded(relative) and path.suffix.lower() not in {".uasset", ".umap"} and (source or path.suffix.lower() in {".ini", ".py"})


def _candidates(root, kind):
    if kind == "git":
        tracked = _git(root, "ls-files", "-z").decode("utf-8").split("\0")
        untracked = _git(root, "ls-files", "--others", "--exclude-standard", "-z").decode("utf-8").split("\0")
        return {name: False for name in tracked + untracked if name and _in_scope(name)}
    result = {}
    def fail_scan(error):
        raise error
    for directory, dirs, files in os.walk(root, followlinks=False, onerror=fail_scan):
        dirs[:] = [d for d in dirs if d.lower() not in EXCLUDED and not (Path(directory) / d).is_symlink()
                   and not (getattr((Path(directory) / d).lstat(), "st_file_attributes", 0) & 0x400)]
        for name in files:
            path = Path(directory) / name
            relative = path.relative_to(root).as_posix()
            if _in_scope(relative):
                result[relative] = False
    return result


def _hash(path):
    if not path.exists():
        return None
    if not path.is_file():
        raise ValueError("Snapshot target is not a regular file")
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def capture_files(workspace, state_dir, task_id, max_bytes=MAX_SNAPSHOT_BYTES):
    if not isinstance(task_id, str) or not re.fullmatch(r"[A-Za-z0-9_-]{1,128}", task_id):
        raise ValueError("Invalid task ID")
    root = Path(workspace).resolve(strict=True)
    state = Path(state_dir).resolve()
    backup = state / "task-backups" / task_id / "files"
    snapshot = {"task_id": task_id, "workspace": str(root), "backup_dir": str(backup),
                "kind": "files", "available": True, "reason": "", "finished": False,
                "files": {}, "changes": [], "restored": []}
    try:
        repository = _git(root, "rev-parse", "--show-toplevel", required=False) if shutil.which("git") else None
        if repository and Path(repository.decode("utf-8").strip()).resolve() == root:
            head = _git(root, "rev-parse", "--verify", "HEAD", required=False)
            if head:
                snapshot["kind"] = "git"
                snapshot["git_head"] = head.decode().strip()
                stash = _git(root, "stash", "create", "Nexus task " + task_id).decode().strip()
                snapshot["git_stash"] = stash
                snapshot["git_tree"] = _git(root, "rev-parse", (stash or snapshot["git_head"]) + "^{tree}").decode().strip()
        if not backup.resolve().is_relative_to(state):
            raise ValueError("Backup directory is outside the state directory")
        backup.mkdir(parents=True, exist_ok=False)
        total = 0
        for relative, tracked in sorted(_candidates(root, snapshot["kind"]).items()):
            path = _path(root, relative)
            if not path.exists():
                snapshot["files"][relative] = {"hash": None}
                continue
            if not path.is_file():
                raise ValueError("Snapshot target is not a regular file")
            if not tracked:
                with path.open("rb") as stream:
                    if not _text(stream.read(4096)):
                        continue
            size = path.stat().st_size
            if total + size > max_bytes:
                raise ValueError(f"File snapshot exceeds the {max_bytes}-byte budget")
            with path.open("rb") as stream:
                data = stream.read(max_bytes - total + 1)
            if len(data) > max_bytes - total:
                raise ValueError(f"File snapshot exceeds the {max_bytes}-byte budget")
            if not tracked and not _text(data):
                continue
            total += len(data)
            if total > max_bytes:
                raise ValueError(f"File snapshot exceeds the {max_bytes}-byte budget")
            copy = _path(backup, relative)
            copy.parent.mkdir(parents=True, exist_ok=True)
            copy.write_bytes(data)
            snapshot["files"][relative] = {"hash": hashlib.sha256(data).hexdigest()}
        snapshot["bytes"] = total
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        snapshot.update(available=False, reason=str(error))
    return snapshot


def finish_files(snapshot):
    if not snapshot["available"]:
        snapshot["finished"] = True
        return snapshot
    try:
        root = Path(snapshot["workspace"]).resolve(strict=True)
        candidates = _candidates(root, snapshot["kind"])
        changes = []
        for relative in sorted(set(snapshot["files"]) | set(candidates)):
            before = snapshot["files"].get(relative, {}).get("hash")
            path = _path(root, relative)
            if relative not in snapshot["files"] and not candidates[relative] and path.exists():
                with path.open("rb") as stream:
                    if not _text(stream.read(4096)):
                        continue
            after = _hash(path)
            if before != after:
                changes.append({"path": relative, "before_hash": before, "after_hash": after,
                                "kind": "created" if before is None else "deleted" if after is None else "modified"})
        snapshot.update(changes=changes, finished=True)
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        snapshot.update(available=False, finished=True, reason=str(error))
    return snapshot


def restore_files(snapshot):
    """Internal helper only; the Editor-authorized undo endpoint is deferred to B2."""
    result = {"restored": [], "skipped": []}
    if not snapshot["available"] or not snapshot["finished"]:
        return {**result, "error": snapshot.get("reason") or "Task file snapshot is not finished"}
    try:
        root = Path(snapshot["workspace"]).resolve(strict=True)
        backup = Path(snapshot["backup_dir"]).resolve(strict=True)
    except OSError as error:
        return {**result, "error": str(error)}
    for change in snapshot["changes"]:
        relative = change["path"]
        if relative in snapshot["restored"]:
            continue
        temporary = None
        try:
            target = _path(root, relative)
            if _hash(target) != change["after_hash"]:
                raise ValueError("File changed after this task")
            before = change["before_hash"]
            if before is None:
                target.unlink()
            else:
                source = _path(backup, relative)
                with source.open("rb") as stream:
                    data = stream.read(MAX_SNAPSHOT_BYTES + 1)
                if len(data) > MAX_SNAPSHOT_BYTES:
                    raise ValueError("Backup exceeds the snapshot budget")
                if hashlib.sha256(data).hexdigest() != before:
                    raise ValueError("Backup contents changed")
                target.parent.mkdir(parents=True, exist_ok=True)
                temporary = target.with_name(target.name + ".nexus-restore-" + uuid.uuid4().hex)
                temporary.write_bytes(data)
                if _hash(_path(root, relative)) != change["after_hash"]:
                    raise ValueError("File changed after this task")
                os.replace(temporary, target)
            snapshot["restored"].append(relative)
            result["restored"].append(relative)
        except (OSError, ValueError) as error:
            result["skipped"].append({"path": relative, "reason": str(error)})
        finally:
            if temporary is not None:
                temporary.unlink(missing_ok=True)
    return result
