#!/usr/bin/env python3
"""Tiny Cloud Agents API mock for the T-Display-S3 notifier.

Serves the subset of v1 endpoints the firmware polls:
  GET /v1/me
  GET /v1/agents
  GET /v1/agents/{id}
  GET /v1/agents/{id}/runs/{runId}

Usage:
  python3 tools/mock_api.py --host 0.0.0.0 --port 8787
Then set the device API base URL to http://<pc-lan-ip>:8787
Any non-empty Bearer / Basic key is accepted. Use key "bad" to force 401.
"""
from __future__ import annotations

import argparse
import json
import threading
import time
from datetime import datetime, timedelta, timezone
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

NOW = datetime.now(timezone.utc)


def iso(dt: datetime) -> str:
    return dt.strftime("%Y-%m-%dT%H:%M:%S.000Z")


def build_state(elapsed: float) -> dict:
    """Cycle a few demo agents through the UI states."""
    t0 = NOW - timedelta(minutes=12)
    phase = int(elapsed // 8) % 6
    run_cycle = [
        "CREATING",
        "RUNNING",
        "WAITING_FOR_BACKGROUND_WORK",
        "FINISHED",
        "ERROR",
        "CANCELLED",
    ]
    agents = [
        {
            "id": "bc-00000000-0000-0000-0000-000000000001",
            "name": "Wallet demo · QA round 2",
            "repo": "https://github.com/example/wallet-demo",
            "run": "run-00000000-0000-0000-0000-000000000001",
            "status": run_cycle[phase % 3],  # stays active-ish
            "created": t0,
        },
        {
            "id": "bc-00000000-0000-0000-0000-000000000002",
            "name": "Sensor demo · plan review",
            "repo": "https://github.com/example/sensor-demo",
            "run": "run-00000000-0000-0000-0000-000000000002",
            "status": "CREATING" if phase < 2 else "RUNNING",
            "created": t0 + timedelta(minutes=2),
        },
        {
            "id": "bc-00000000-0000-0000-0000-000000000003",
            "name": "Wallet demo · integration tests",
            "repo": "https://github.com/example/wallet-demo",
            "run": "run-00000000-0000-0000-0000-000000000003",
            "status": "WAITING_FOR_BACKGROUND_WORK",
            "created": t0 + timedelta(minutes=1),
        },
        {
            "id": "bc-00000000-0000-0000-0000-000000000004",
            "name": "Sensor demo · build check",
            "repo": "https://github.com/example/sensor-demo",
            "run": "run-00000000-0000-0000-0000-000000000004",
            "status": "ERROR" if phase >= 3 else "RUNNING",
            "created": t0 + timedelta(minutes=3),
        },
    ]
    # After a while, finish the first agent so the idle/finished screens appear.
    if elapsed > 40:
        agents[0]["status"] = "FINISHED"
        agents[1]["status"] = "FINISHED"
        agents[2]["status"] = "CANCELLED"
    return {"agents": agents, "t0": t0}


STATE_LOCK = threading.Lock()
START = time.time()


def current() -> dict:
    with STATE_LOCK:
        return build_state(time.time() - START)


def agent_status(run_status: str) -> str:
    if run_status in ("CREATING", "RUNNING", "WAITING_FOR_BACKGROUND_WORK"):
        return "ACTIVE"
    return "IDLE"


class Handler(BaseHTTPRequestHandler):
    def log_message(self, fmt: str, *args) -> None:
        print("[%s] %s" % (self.log_date_time_string(), fmt % args))

    def _auth_ok(self) -> bool:
        h = self.headers.get("Authorization", "")
        if h.lower().startswith("bearer "):
            key = h.split(" ", 1)[1].strip()
        elif h.lower().startswith("basic "):
            key = "basic"
        else:
            key = ""
        if key == "bad":
            self._json(401, {"error": {"code": "unauthorized", "message": "Invalid API key"}})
            return False
        if not key:
            self._json(401, {"error": {"code": "unauthorized", "message": "Missing API key"}})
            return False
        return True

    def _json(self, code: int, payload: dict) -> None:
        raw = json.dumps(payload).encode()
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(raw)))
        self.end_headers()
        self.wfile.write(raw)

    def do_GET(self) -> None:  # noqa: N802
        if not self._auth_ok():
            return
        parsed = urlparse(self.path)
        path = parsed.path.rstrip("/")
        data = current()
        agents = data["agents"]

        if path == "/v1/me":
            self._json(200, {"apiKeyName": "mock", "createdAt": iso(NOW), "userId": 1})
            return

        if path == "/v1/agents":
            items = []
            for a in agents:
                items.append(
                    {
                        "id": a["id"],
                        "name": a["name"],
                        "status": agent_status(a["status"]),
                        "env": {"type": "cloud"},
                        "url": "https://cursor.com/agents/" + a["id"],
                        "createdAt": iso(a["created"]),
                        "updatedAt": iso(a["created"] + timedelta(seconds=int((time.time() - START) // 8) * 8)),
                        "latestRunId": a["run"],
                    }
                )
            self._json(200, {"items": items})
            return

        parts = path.split("/")
        # /v1/agents/{id}
        if len(parts) == 4 and parts[1] == "v1" and parts[2] == "agents":
            aid = parts[3]
            for a in agents:
                if a["id"] == aid:
                    self._json(
                        200,
                        {
                            "id": a["id"],
                            "name": a["name"],
                            "status": agent_status(a["status"]),
                            "env": {"type": "cloud"},
                            "repos": [{"url": a["repo"], "startingRef": "main"}],
                            "workOnCurrentBranch": False,
                            "autoCreatePR": False,
                            "url": "https://cursor.com/agents/" + a["id"],
                            "createdAt": iso(a["created"]),
                            "updatedAt": iso(a["created"] + timedelta(seconds=int((time.time() - START) // 8) * 8)),
                            "latestRunId": a["run"],
                        },
                    )
                    return
            self._json(404, {"error": {"code": "not_found", "message": "agent"}})
            return

        # /v1/agents/{id}/runs/{runId}
        if (
            len(parts) == 6
            and parts[1] == "v1"
            and parts[2] == "agents"
            and parts[4] == "runs"
        ):
            aid, rid = parts[3], parts[5]
            for a in agents:
                if a["id"] == aid and a["run"] == rid:
                    created = a["created"]
                    now = datetime.now(timezone.utc)
                    terminal = a["status"] in (
                        "FINISHED",
                        "ERROR",
                        "CANCELLED",
                        "EXPIRED",
                    )
                    body = {
                        "id": a["run"],
                        "agentId": a["id"],
                        "status": a["status"],
                        "createdAt": iso(created),
                        "updatedAt": iso(now),
                        "git": {
                            "branches": [
                                {
                                    "repoUrl": a["repo"].replace("https://", ""),
                                    "branch": "cursor/demo",
                                }
                            ]
                        },
                    }
                    if terminal:
                        body["durationMs"] = int((now - created).total_seconds() * 1000)
                        body["result"] = "mock result"
                    self._json(200, body)
                    return
            self._json(404, {"error": {"code": "not_found", "message": "run"}})
            return

        self._json(404, {"error": {"code": "not_found", "message": path}})


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", default="0.0.0.0")
    ap.add_argument("--port", type=int, default=8787)
    args = ap.parse_args()
    httpd = ThreadingHTTPServer((args.host, args.port), Handler)
    print(f"Mock Cloud Agents API on http://{args.host}:{args.port}")
    print("Point the notifier API base URL at this host. Any key except 'bad' works.")
    httpd.serve_forever()


if __name__ == "__main__":
    main()
