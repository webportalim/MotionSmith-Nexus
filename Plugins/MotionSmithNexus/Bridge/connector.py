"""Small companion client for an external agent's claim/reply integration."""
from __future__ import annotations

import argparse
import base64
import hashlib
import json
import os
from pathlib import Path
import re
import struct
import sys
import uuid
from urllib.parse import urlsplit
from urllib.request import Request, build_opener, ProxyHandler, HTTPRedirectHandler

from state import write_json


class NoRedirect(HTTPRedirectHandler):
    def redirect_request(self, *_):
        raise ValueError("Bridge redirects are not accepted")


class NexusRelayClient:
    def __init__(self, state_dir, provider):
        if not re.fullmatch(r"[a-z][a-z0-9_.-]{0,63}", provider):
            raise ValueError("Invalid provider ID")
        self.directory = Path(state_dir).resolve()
        self.provider = provider
        self.client_file = self.directory / "connectors" / (provider + ".json")
        self.client_file.parent.mkdir(parents=True, exist_ok=True)
        if self.client_file.exists():
            self.client_id = json.loads(self.client_file.read_text(encoding="utf-8"))["client_id"]
        else:
            self.client_id = str(uuid.uuid4())
            write_json(self.client_file, {"client_id": self.client_id})

    def _post(self, route, body):
        endpoint = json.loads((self.directory / "bridge.json").read_text(encoding="utf-8"))
        url = urlsplit(endpoint["url"])
        if (endpoint.get("protocol_version") != 1 or url.scheme != "http" or url.hostname != "127.0.0.1"
                or not url.port or url.path or url.query or url.fragment or url.username or url.password):
            raise ValueError("Invalid local pairing file")
        if not re.fullmatch(r"[A-Za-z0-9_-]{32,128}", endpoint.get("token", "")):
            raise ValueError("Invalid pairing credential")
        data = json.dumps(body).encode("utf-8")
        request = Request(endpoint["url"] + route, data=data, method="POST", headers={
            "Authorization": "Bearer " + endpoint["relay_token"], "Content-Type": "application/json",
        })
        # Do not route a local pairing token through a system HTTP proxy.
        with build_opener(ProxyHandler({}), NoRedirect()).open(request, timeout=10) as response:
            return json.loads(response.read(256 * 1024).decode("utf-8"))

    def heartbeat(self):
        return self._post("/v1/connectors/heartbeat", {"provider": self.provider, "client_id": self.client_id})

    def claim(self):
        return self._post("/v1/connectors/claim", {"provider": self.provider, "client_id": self.client_id})["job"]

    def reply(self, job_id, text="", error=""):
        return self._post("/v1/connectors/reply", {
            "job_id": job_id, "client_id": self.client_id, "text": text, "error": error,
        })


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--state-dir", type=Path, required=True)
    parser.add_argument("--provider", required=True)
    parser.add_argument("action", choices=["heartbeat", "claim", "reply"])
    parser.add_argument("--job")
    parser.add_argument("--text-file", type=Path)
    parser.add_argument("--error", default="")
    args = parser.parse_args()
    client = NexusRelayClient(args.state_dir, args.provider)
    if args.action == "heartbeat":
        result = client.heartbeat()
    elif args.action == "claim":
        result = {"job": client.claim()}
    else:
        if not args.job or (not args.text_file and not args.error):
            parser.error("reply requires --job and --text-file or --error")
        text = args.text_file.read_text(encoding="utf-8") if args.text_file else ""
        result = client.reply(args.job, text, args.error)
    # Pairing credentials never appear in connector output.
    print(json.dumps(result, ensure_ascii=True, indent=2))


if __name__ == "__main__":
    main()
