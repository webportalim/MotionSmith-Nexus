"""Bounded PNG attachments from this bridge's captures directory only."""
from __future__ import annotations

import base64
import hashlib
import os
from pathlib import Path
import stat
import struct
import zlib

MAX_IMAGE_BYTES = 5 * 1024 * 1024
MAX_IMAGES = 4
MAX_IMAGE_PIXELS = 16 * 1024 * 1024
CAPTURE_TOOLS = {"capture_viewport", "capture_sequence_frame"}


def _no_links(path):
    for part in [path, *path.parents]:
        info = part.lstat()
        if stat.S_ISLNK(info.st_mode) or getattr(info, "st_file_attributes", 0) & 0x400:
            raise ValueError("Capture paths cannot cross links or junctions")


def capture_path(state_dir, value):
    if not state_dir or not isinstance(value, str) or not value or len(value) > 2048 or "\x00" in value:
        raise ValueError("Invalid capture path")
    parts = value.replace("\\", "/").split("/")
    if any(p in {".", ".."} or ":" in p for p in parts[1:] if p) or parts[0] in {".", ".."}:
        raise ValueError("Unsafe capture path")
    root = Path(os.path.abspath(state_dir)) / "captures"
    candidate = Path(value)
    if not candidate.is_absolute():
        if len(parts) != 1 or ":" in value:
            raise ValueError("Use a capture filename or an absolute captures path")
        candidate = root / value
    try:
        relative = candidate.relative_to(root)
    except ValueError:
        raise ValueError("Image must be inside Saved/MotionSmithNexus/captures/") from None
    if len(relative.parts) != 1 or candidate.suffix.lower() != ".png":
        raise ValueError("Only PNG files directly inside captures/ are accepted")
    _no_links(candidate)
    info = candidate.stat()
    if not stat.S_ISREG(info.st_mode) or info.st_nlink != 1 or not 0 < info.st_size <= MAX_IMAGE_BYTES:
        raise ValueError("Capture must be a regular PNG file of at most 5 MB without hard links")
    return candidate


def read_capture(state_dir, value):
    path = capture_path(state_dir, value)
    before = path.stat()
    with path.open("rb") as stream:
        opened = os.fstat(stream.fileno())
        # Revalidate before reading, including parent directories and file identity.
        current = capture_path(state_dir, str(path)).stat()
        if not os.path.samestat(before, opened) or not os.path.samestat(opened, current):
            raise ValueError("Capture changed while opening it")
        data = stream.read(MAX_IMAGE_BYTES + 1)
    if len(data) > MAX_IMAGE_BYTES or data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("Invalid or oversized PNG capture")
    offset, dimensions, image_data, ended = 8, None, False, False
    while offset + 12 <= len(data):
        size, kind = struct.unpack_from(">I4s", data, offset)
        end = offset + 12 + size
        if end > len(data) or zlib.crc32(data[offset + 4:end - 4]) != struct.unpack_from(">I", data, end - 4)[0]:
            raise ValueError("Invalid PNG chunk")
        if dimensions is None:
            if kind != b"IHDR" or size != 13:
                raise ValueError("Invalid PNG header")
            dimensions = struct.unpack_from(">II", data, offset + 8)
            width, height = dimensions
            if not 0 < width <= 8192 or not 0 < height <= 8192 or width * height > MAX_IMAGE_PIXELS:
                raise ValueError("PNG dimensions exceed the capture limit")
        elif kind == b"IHDR":
            raise ValueError("Duplicate PNG header")
        image_data |= kind == b"IDAT"
        offset = end
        if kind == b"IEND":
            ended = size == 0 and offset == len(data)
            break
    if not dimensions or not image_data or not ended:
        raise ValueError("Incomplete PNG capture")
    return {"path": str(path), "filename": path.name, "width": dimensions[0], "height": dimensions[1],
            "mime_type": "image/png", "sha256": hashlib.sha256(data).hexdigest(), "data": base64.b64encode(data).decode("ascii")}


def image_attachments(context, state_dir):
    entries = context.get("attachments", [])
    if not isinstance(entries, list):
        raise ValueError("Context attachments must be an array")
    images = [entry for entry in entries if isinstance(entry, dict) and entry.get("kind") == "image"]
    if len(images) > MAX_IMAGES:
        raise ValueError("At most four capture images can be attached")
    result = []
    for entry in images:
        image = read_capture(state_dir, entry.get("path"))
        if entry.get("sha256") and entry["sha256"] != image["sha256"]:
            raise ValueError("Capture changed after it was attached; capture it again")
        result.append(image)
    return result


def tool_capture(state_dir, data):
    # The tool's UE-relative file_path is display metadata, never a filesystem authority.
    # Both capture tools provide a filename; resolve that only against our fixed root.
    name = data.get("filename") if isinstance(data, dict) else None
    if not isinstance(name, str) or "/" in name or "\\" in name or ":" in name:
        raise ValueError("Capture tool did not return a safe PNG filename")
    reported = data.get("file_path")
    if isinstance(reported, str) and Path(reported).is_absolute():
        if capture_path(state_dir, reported).name != name:
            raise ValueError("Capture filename and path do not match")
    return read_capture(state_dir, name)
