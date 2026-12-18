#!/usr/bin/env python3
"""tools/lab_mcp.py end to end, as an MCP client sees it: handshake, the registry, draft discard and commit, a
structured error, a real structural solve, the gateway mode, family filtering and the read-only host.

    python3 tests/test_mcp_bridge.py [build/release/labctl]

Builds its project from examples/structural-bracket.labscript into tmp/mcp-bridge/ (examples/ is not touched).
"""
import json
import os
import socket
import time
import re
import shutil
import subprocess
import sys
import threading
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
LABCTL = sys.argv[1] if len(sys.argv) > 1 else str(ROOT / "build/release/labctl")
WORK = ROOT / "tmp/mcp-bridge"
NAME = re.compile(r"^[A-Za-z0-9_-]{1,64}$")
checks = 0


def check(condition, what):
    global checks
    checks += 1
    if not condition:
        raise SystemExit(f"FAIL {what}")


class Client:
    def __init__(self, *extra, channels=()):
        runner = [str(ROOT / "tools/lab_mcp.py")]
        if channels:
            runner = ["-c", "import socket; from tools import lab_mcp; fds=iter(%r); lab_mcp.main(lambda: socket.socket(fileno=next(fds)))" % (channels,)]
        self.proc = subprocess.Popen([sys.executable, *runner, "--labctl", LABCTL, *extra], pass_fds=channels,
                                     stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, bufsize=1)
        self.timer = threading.Timer(300, self.proc.kill)
        self.timer.start()
        self.next = 0

    def send(self, method, params=None, notify=False):
        message = {"jsonrpc": "2.0", "method": method, "params": params or {}}
        if not notify:
            self.next += 1
            message["id"] = self.next
        self.proc.stdin.write(json.dumps(message) + "\n")
        self.proc.stdin.flush()
        if notify:
            return None
        reply = json.loads(self.proc.stdout.readline())
        check(reply.get("id") == self.next, f"{method}: reply id")
        return reply

    def start(self, version="2025-06-18"):
        r = self.send("initialize", {"protocolVersion": version, "capabilities": {},
                                     "clientInfo": {"name": "test_mcp_bridge", "version": "1"}})["result"]
        self.send("notifications/initialized", notify=True)
        return r

    def call(self, name, arguments=None):
        r = self.send("tools/call", {"name": name, "arguments": arguments or {}})
        check("result" in r, f"{name}: tools/call returned a result ({r.get('error')})")
        return r["result"]

    def data(self, name, arguments=None):
        r = self.call(name, arguments)
        check(not r["isError"], f"{name}: no error ({r['content'][0]['text'][:300]})")
        return json.loads(r["content"][0]["text"])

    def close(self):
        self.proc.stdin.close()
        self.proc.wait(30)
        self.timer.cancel()
        return self.proc.stderr.read()


def main():
    shutil.rmtree(WORK, ignore_errors=True)
    WORK.mkdir(parents=True)
    script = (ROOT / "examples/structural-bracket.labscript").read_text().replace('"build/structural-bracket.lab"', f'"{WORK}/bracket.lab"')
    (WORK / "bracket.labscript").write_text(script)
    subprocess.run([LABCTL, "--script", str(WORK / "bracket.labscript")], check=True, capture_output=True)
    project = str(WORK / "bracket.lab")

    # 1. handshake and registry
    c = Client("--project", project)
    init = c.start()
    check(init["protocolVersion"] == "2025-06-18" and init["capabilities"]["tools"] == {"listChanged": False}, "initialize")
    check(init["serverInfo"]["name"] == "ergaster" and init["serverInfo"]["title"] == "Ergaster Engineering API", "server identity")
    check("draft_commit" in init["instructions"], "instructions mention the draft workflow")
    check(c.send("ping")["result"] == {}, "ping")
    check(c.send("no/such/method")["error"]["code"] == -32601, "unknown method")
    tools = c.send("tools/list")["result"]["tools"]
    names = [t["name"] for t in tools]
    check(len(names) == len(set(names)) and len(names) > 300, f"tools/list: {len(names)} unique tools")
    check(all(NAME.match(n) for n in names), "every tool name matches [A-Za-z0-9_-]{1,64}")
    check(all(t["inputSchema"].get("type") == "object" for t in tools), "every inputSchema is an object")
    by = {t["name"]: t for t in tools}
    check("expected_revision" in by["draft_commit"]["inputSchema"]["properties"], "mutating tools take expected_revision")
    check(by["project_inspect"]["annotations"]["readOnlyHint"] is True, "read-only annotation")

    # 2. read, draft, diff, discard: nothing changes
    before = c.data("project_inspect")
    rev0 = before["revision"]
    entities = c.data("entity_list", {"limit": 8})["data"]["items"]
    check(entities, "entity_list returns entities")
    eid = entities[0]["id"]
    c.data("draft_create")
    c.data("entity_rename", {"id": eid, "name": "Renamed through MCP"})
    diff = c.data("draft_diff")
    check("Renamed through MCP" in json.dumps(diff), "draft_diff shows the rename")
    c.data("draft_discard")
    after = c.data("project_inspect")                       # a new session opens here
    check(after["revision"] == rev0, "discarded draft leaves the live revision unchanged")
    session = c.data("lab_session")
    check(session.get("data", session).get("status", session.get("status")) in ("READY", "RUNNING"), "a fresh session after discard")
    check(session.get("data", session).get("model") == "test_mcp_bridge", "the session declares the MCP client's name (clientInfo) as its identity")

    # 3. draft, commit: the live project changes by one revision
    c.data("draft_create")
    c.data("entity_rename", {"id": eid, "name": "Committed through MCP"})
    c.data("draft_commit")
    committed = c.data("project_inspect")
    check(int(committed["revision"]) > int(rev0), "commit advances the live revision")

    # 3b. (v0.1) a first edit without draft_create: the bridge opens the session's draft and makes the edit
    c.data("entity_rename", {"id": eid, "name": "Renamed without draft_create"})
    check("Renamed without draft_create" in json.dumps(c.data("draft_diff")), "the bridge opens the draft at the first edit")
    c.data("draft_discard")

    # 4. a structured error is a tool result, not a protocol error
    bad = c.call("entity_rename", {"id": "999999", "name": "x"})
    check(bad["isError"] and ":" in bad["content"][0]["text"], f"structured error: {bad['content'][0]['text'][:120]}")
    check(c.send("tools/call", {"name": "no_such_tool", "arguments": {}})["error"]["code"] == -32602, "unknown tool")

    # 5. a real solve: the bracket's structural study
    studies = c.data("structural_study_list", {"limit": 8})["data"]["items"]
    check(studies, "the bracket has a structural study")
    solved = c.data("structural_solve", {"id": studies[0]["id"], "compute": "cpu"})
    rid = solved.get("result_id") or solved.get("id")
    summary = c.data("structural_result_summary", {"id": rid})
    text = json.dumps(summary)
    check("displacement" in text.lower(), "the solve has a displacement summary")
    print("structural solve through MCP:", text[:400])
    log = c.close()
    check("session opened" in log, "bridge logs its sessions on stderr")

    # 6. gateway, families, read-only, old protocol
    g = Client("--project", project, "--gateway")
    g.start("2024-11-05")
    gnames = [t["name"] for t in g.send("tools/list")["result"]["tools"]]
    check(sorted(gnames) == ["lab_call", "lab_describe_tool", "lab_find_tools", "lab_new_session", "lab_session"], f"gateway tools {gnames}")
    found = g.data("lab_find_tools", {"family": "structural", "query": "solve"})
    check(any(t["name"] == "structural.solve" for t in found["items"]), "lab_find_tools finds structural.solve")
    check(g.data("lab_describe_tool", {"name": "structural.solve"})["name"] == "structural.solve", "lab_describe_tool")
    r = g.call("lab_call", {"name": "project.inspect"})
    check(not r["isError"] and "structuredContent" not in r, "lab_call; no structuredContent before 2025-06-18")
    g.close()

    f = Client("--project", project, "--families", "draft,project,session", "--model", "gpt-6.3-astra")
    f.start()
    check(f.data("lab_session").get("session") is None, "no session before the first call")
    f.data("project_inspect")
    check(f.data("lab_session").get("data", {}).get("model") == "gpt-6.3-astra", "--model is the identity the session declares")
    fnames = {t["name"] for t in f.send("tools/list")["result"]["tools"]}
    check(fnames and all(n.split("_")[0] in ("draft", "project", "session", "lab") for n in fnames), f"families filter: {sorted(fnames)}")
    f.close()

    ro = Client("--project", project, "--read-only")
    ro.start()
    rtools = ro.send("tools/list")["result"]["tools"]
    check(not any(t["name"] in ("draft_commit", "entity_rename") for t in rtools), "read-only: no mutating tools")
    denied = ro.call("draft_create")
    check(denied["isError"], f"read-only host refuses a draft: {denied['content'][0]['text'][:120]}")
    ro.close()

    # 7. (v0.1) the window finishes a session behind the agent (the person's Reject is draft.discard on its session): the bridge says so
    #    once, as the refusal of the next call, and the call after opens a new session
    sock = WORK / "w.sock"
    sock.unlink(missing_ok=True)
    channels = ()
    if os.getenv("LAB_TEST_SOCKETPAIR"):
        from peer_transport import peers
        host, (first, window, second) = peers(LABCTL, project)
        channels = (first.fileno(), second.fileno())
    else:
        host = subprocess.Popen([LABCTL, "serve", "--load", str(project), "--socket", str(sock.relative_to(ROOT))], cwd=ROOT,
                                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    w = None
    try:
        if not channels:
            for _ in range(100):
                if sock.exists():
                    break
                time.sleep(0.05)
        w = Client("--socket", str(sock), channels=channels)
        instructions = w.start()["instructions"]
        check("PERMISSION_DENIED" in instructions and "draft_commit" in instructions and "project_save" in instructions,
              "the window tells agents how Ask handles direct commit and save")
        check(all(name in instructions for name in ("task_claim", "task_attempt_record", "task_propose", "task_accept"))
              and "task_accept, task_run" not in instructions, "the bridge distinguishes task work from the local decision")
        descriptions = {t["name"]: t["description"] for t in w.send("tools/list")["result"]["tools"]}
        for name in ("draft_commit", "project_save", "task_accept", "task_reject"):
            check("Ask" in descriptions[name] and "PERMISSION_DENIED" in descriptions[name], f"window tool explains refusal of {name}")
        check("Ask" in descriptions["draft_save_as_variant"] and "draft.commit publishes" not in descriptions["draft_save_as_variant"],
              "a proposed variant stays in the draft in Ask")
        check("Ask" in descriptions["task_propose"] and "task card" in descriptions["task_propose"],
              "task proposals wait for a decision on the card")
        w.data("entity_rename", {"id": eid, "name": "Proposed to the person"})      # the bridge opens the draft
        token = w.data("lab_session")["data"]["session"]
        if channels:
            first.shutdown(socket.SHUT_RDWR)
            first.close()
            second.close()
            check(w.data("lab_session")["data"]["session"] == token, "reconnect keeps the open session")
        else:
            # Force EOF between complete requests on the real listening socket.
            # Keep the independent MCP process and its active draft alive throughout.
            from types import SimpleNamespace
            sys.path.insert(0, str(ROOT / "tools"))
            from lab_mcp import Backend
            backend = Backend(SimpleNamespace(socket=str(sock)))
            try:
                def inspect():
                    return backend.request("tools.call", session=token, name="session.inspect", arguments={})["data"]
                check(inspect()["draft"], "same draft on the named socket")
                old = backend.sock
                old.shutdown(socket.SHUT_RDWR)
                resumed = inspect()
                check(backend.sock is not old and old.fileno() == -1, "named socket replaced after EOF")
                check(resumed["session"] == token, "reconnect keeps the open session")
                check(resumed["draft"], "reconnect keeps the draft")
            finally:
                backend.close()
            window = socket.socket(socket.AF_UNIX)
            here = os.getcwd()
            os.chdir(sock.parent)
            window.connect(sock.name)
            os.chdir(here)
        stream = window.makefile("rw")
        stream.write(json.dumps({"jsonrpc": "2.0", "id": 1, "method": "tools.call", "params": {"api_version": 2, "session": token,
                                 "name": "draft.discard", "arguments": {}}}) + "\n")
        stream.flush()
        check("error" not in json.loads(stream.readline()), "the window rejects the agent's draft")
        check(w.data("lab_session")["data"]["status"] == "REJECTED", "inspection can read the final review decision")
        refused = w.call("project_inspect")
        text = refused["content"][0]["text"]
        check(refused["isError"] and "REJECTED" in text and "rejected its draft" in text, f"the agent is told its draft was rejected: {text[:160]}")
        check("pending edits" in text and "never saw it" not in text, "rejection applies only to the pending edits")
        check(not w.call("project_inspect")["isError"], "the next call opens a new session")
        window.close()
    finally:
        try:
            if w is not None:
                w.close()
        finally:
            host.terminate()
            host.wait(10)
    print(f"MCP BRIDGE PASS: {checks} checks")


if __name__ == "__main__":
    main()
