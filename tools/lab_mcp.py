#!/usr/bin/env python3
"""Ergaster as an MCP server: a stdio bridge from the Model Context Protocol to Engineering API v2.

    python3 tools/lab_mcp.py --project build/two-wheel-rover.lab            # starts its own labctl host
    python3 tools/lab_mcp.py --socket .local/agent/laboratory.sock          # drives the running application
    python3 tools/lab_mcp.py --project DIR --families structural,draft,project,session
    python3 tools/lab_mcp.py --project DIR --gateway                        # 5 generic tools instead of 312
    python3 tools/lab_mcp.py --socket PATH --model gpt-6.3-astra            # the name the window shows for this agent's changes

The bridge adds no engineering behaviour. Every tool, schema, permission, budget, draft and review rule is
Ergaster's own (docs/AGENT_API.md); the bridge only translates the protocol:

  * MCP `tools/list` uses the registry of `tools.list`, with window approval notes and `.` in names replaced by `_`
    (`draft.create` -> `draft_create`) because several clients accept only [A-Za-z0-9_-] in tool names.
  * MCP `tools/call` is `tools.call` in an Ergaster session that the bridge creates on first use, with the goal,
    permissions and budgets given on the command line. A session reviews one candidate: after a successful `draft_commit` or
    `draft_discard` the next call opens a new session. `lab_new_session` starts one explicitly.
  * `expected_revision`, a top-level parameter of `tools.call`, is offered as an optional argument of every
    mutating tool and moved out of `arguments` before the call.
  * Ergaster errors become tool results with `isError: true` and the structured code and recovery hint, so
    the model can react; protocol errors stay JSON-RPC errors.

Standard library only. Messages are one JSON object per line on stdin/stdout (MCP stdio transport); logs go to
stderr. With --gateway the client sees lab_find_tools, lab_describe_tool, lab_call, lab_new_session and
lab_session instead of every tool, for clients that limit the number of tools (312 schemas are ~120 kB).
"""
import argparse
import json
import os
import socket
import select
import subprocess
import sys
import threading
from pathlib import Path

PROTOCOL_VERSIONS = ("2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05")   # newest first
STRUCTURED_FROM = "2025-06-18"                                               # structuredContent exists from here
OPEN_STATUSES = ("READY", "RUNNING", "AWAITING_REVIEW", "SIMULATION_FAILED", "DISCONNECTED_TRANSACTION_ROLLED_BACK")   # a notice replaces an open status
PERMISSION_NAMES = {1: "READ_PROJECT", 2: "EDIT_PROJECT", 4: "RUN_SIMULATION", 8: "RUN_EXPERIMENT",
                    16: "RUNTIME_CONTROL", 32: "SAVE_PROJECT"}
ROOT = Path(__file__).resolve().parents[1]


def log(*parts):
    print("lab_mcp:", *parts, file=sys.stderr, flush=True)


class LabError(Exception):
    """A JSON-RPC error returned by Ergaster (structured: code, message, data.code, data.hint)."""

    def __init__(self, error):
        self.error = error or {}
        data = self.error.get("data") or {}
        self.code = data.get("code") or str(self.error.get("code", "ERROR"))
        self.note = None                       # what the bridge adds (a finished session)
        super().__init__(f"{self.code}: {self.error.get('message', '')}")

    def text(self):
        data = self.error.get("data") or {}
        lines = [str(self)]
        if data.get("id") not in (None, "", "0"):
            lines.append(f"id: {data['id']}")
        if data.get("hint"):
            lines.append(f"hint: {data['hint']}")
        if self.note:
            lines.append(f"bridge: {self.note}")
        return "\n".join(lines)


class Backend:
    """One Engineering API v2 connection: a child `labctl serve --stdio` or the Unix socket of a running host."""

    def __init__(self, args):
        self.lock, self.next_id, self.proc, self.sock = threading.Lock(), 0, None, None
        if args.socket:
            self.socket_factory = getattr(args, "socket_factory", None)
            self.socket_path = args.socket
            self._connect()
        else:
            labctl = args.labctl or next((str(p) for p in (ROOT / "build/release/labctl", ROOT / "build/cuda/labctl")
                                          if p.exists()), "labctl")
            command = [labctl, "serve", "--load", args.project, "--stdio"]
            if args.read_only:
                command.append("--read-only")
            log("starting", " ".join(command))
            self.proc = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True,
                                         bufsize=1, encoding="utf-8")
            self.reader, self.writer = self.proc.stdout, self.proc.stdin

    def _connect(self):
        if self.socket_factory:
            sock = self.socket_factory()
        else:
            sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            try:
                connect_unix(sock, self.socket_path)
            except Exception:
                sock.close()
                raise
        self.sock = sock
        self.reader = sock.makefile("r", encoding="utf-8", newline="\n")
        self.writer = sock.makefile("w", encoding="utf-8", newline="\n")

    def _drop(self):
        for stream in (self.reader, self.writer, self.sock):
            try:
                stream.close()
            except OSError:
                pass
        self.sock = None

    def request(self, method, **params):
        with self.lock:
            # There is only one outstanding request. Reconnect before writing,
            # never replay a request whose side effects are unknown.
            if not self.proc:
                try:
                    if self.sock and select.select([self.sock], [], [], 0)[0] and not self.sock.recv(1, socket.MSG_PEEK):
                        self._drop()
                except OSError:
                    self._drop()
                if not self.sock:
                    self._connect()
            self.next_id += 1
            message = {"jsonrpc": "2.0", "id": self.next_id, "method": method, "params": dict(api_version=2, **params)}
            try:
                self.writer.write(json.dumps(message, separators=(",", ":")) + "\n")
                self.writer.flush()
                line = self.reader.readline()
                if not line:
                    raise EOFError
            except (OSError, EOFError) as error:
                if self.sock:
                    self._drop()
                raise RuntimeError("Connection lost. Outcome unknown. Inspect the project before retrying.") from error
        reply = json.loads(line)
        if "error" in reply:
            raise LabError(reply["error"])
        return reply.get("result")

    def close(self):
        if self.proc:
            try:
                self.proc.stdin.close()
                self.proc.wait(10)
            except Exception:  # noqa: BLE001 - shutting down either way
                self.proc.kill()
        if self.sock:
            self._drop()


def connect_unix(sock, path):
    """Connect to a Unix socket. macOS allows 103 bytes in an address; a longer absolute path (a project deep in a home
    directory) is reached from its directory with the short relative name, instead of failing with 'AF_UNIX path too long'."""
    path = os.path.abspath(os.path.expanduser(path))
    if len(path.encode()) < 104:
        sock.connect(path)
        return
    here = os.getcwd()
    try:
        os.chdir(os.path.dirname(path))
        sock.connect(os.path.basename(path))
    finally:
        os.chdir(here)


def mcp_name(lab_name):
    return lab_name.replace(".", "_")


class Bridge:
    def __init__(self, args):
        self.args, self.backend = args, Backend(args)
        self.info = self.backend.request("api.info")
        self.tools = self._registry()
        self.by_mcp = {mcp_name(t["name"]): t for t in self.tools}
        if len(self.by_mcp) != len(self.tools):
            raise SystemExit("lab_mcp: two Ergaster tools map to the same MCP name")
        self.session, self.session_final, self.protocol = None, False, PROTOCOL_VERSIONS[-1]
        self.base_seen, self.notes = None, []    # the draft's base revision at the last call; what to tell the client with the next result
        self.client = None                     # the MCP client's own name (initialize.clientInfo), the identity when --model is not given
        log(f"Engineering API v{self.info.get('engineering_api_version')}, document v{self.info.get('document_version')}, "
            f"{len(self.tools)} tools{' (gateway mode)' if args.gateway else ''}")

    # ---------------------------------------------------------------- Ergaster side
    def _registry(self):
        items, offset = [], 0
        while True:
            page = self.backend.request("tools.list", offset=offset, limit=64)
            items += page["items"]
            if not page["items"] or len(items) >= int(page.get("total", 0)) or page.get("next_offset") in (None, "", "0", 0):
                break
            offset = int(page["next_offset"])
        if self.args.families:
            wanted = {f.strip() for f in self.args.families.split(",") if f.strip()}
            items = [t for t in items if t["name"].split(".")[0] in wanted]
        if self.args.read_only:
            items = [t for t in items if not t["mutating"]]
        if self.args.socket:
            # The mode can change after discovery. Explain Ask conditionally,
            # including for gateway clients that read only lab_describe_tool.
            for tool in items:
                name = tool["name"]
                if name in ("draft.commit", "project.save", "project.undo", "project.redo",
                            "task.accept", "task.reject", "task.cancel", "task.purge"):
                    tool["description"] += ". In Ask this returns PERMISSION_DENIED immediately. Leave the action to the person."
                elif name == "draft.save_as_variant":
                    tool["description"] = ("Move the draft's parameter edits into a named variant in the same draft. "
                                           "Other edits prevent this conversion. In Ask leave publication to the person.")
                elif name == "task.propose":
                    tool["description"] = ("Propose a recorded admissible attempt or a matching published variant. "
                                           "In Ask the proposal waits on the task card without creating a new project variant.")
        return items

    def new_session(self, goal=None, permissions=None):
        budgets = {k: v for k, v in (("max_calls", self.args.max_calls), ("max_steps", self.args.max_steps),
                                     ("max_experiments", self.args.max_experiments), ("timeout", self.args.timeout))
                   if v is not None}
        # the identity the session declares (shown in the window next to the agent's changes; declared, never verified): --model, else the client's name
        model = self.args.model or self.client
        if model:
            budgets["model"] = model[:63]
        result = self.backend.request("session.create", goal=goal or self.args.goal, provider="mcp",
                                      permissions=self.args.permissions if permissions is None else permissions, **budgets)
        self.session, self.session_final, self.base_seen = result["session"], False, None
        log(f"session opened ({result.get('permissions')} permissions, {result.get('max_calls')} calls)")
        return result

    def lab_call(self, lab_name, arguments):
        arguments = dict(arguments or {})
        params = {}
        if "expected_revision" in arguments:
            params["expected_revision"] = str(arguments.pop("expected_revision"))
        if self.session is None or self.session_final:
            self.new_session()
        elif lab_name not in ("session.inspect", "session.audit"):
            self._watch_window()
        try:
            try:
                result = self.backend.request("tools.call", session=self.session, name=lab_name, arguments=arguments, **params)
            except LabError as e:
                # A first edit without a draft: open the session's draft and do the edit (the agent then works in it as after its own
                # draft_create). Only for this refusal, so that nothing else (project.undo, a read) ever creates a draft.
                if "require draft.create" not in str(e):
                    raise
                self.backend.request("tools.call", session=self.session, name="draft.create", arguments={})
                log("draft opened at the first edit")
                result = self.backend.request("tools.call", session=self.session, name=lab_name, arguments=arguments, **params)
        except LabError as e:
            # The window can finish a session behind the agent's back: the person's Reject is draft.discard, a commit of the window
            # (an AWAITING_REVIEW session) is draft.commit. Say which, and open a new session at the next call, as after the agent's own.
            if e.code == "INVALID_SESSION_STATE":
                status = self._status()
                if status and status not in ("READY", "RUNNING", "AWAITING_REVIEW"):
                    self.session_final = True
                    why = {"REJECTED": ": the person rejected its draft in the Ergaster window",
                           "APPLIED": ": its draft was applied to the project",
                           "CANCELLED": ": it was cancelled"}.get(status, "")
                    e.note = f"this session is finished ({status}{why}). The next call opens a new session: start again with draft_create."
            elif "budget exhausted" in str(e) or "BUDGET_EXHAUSTED" in e.code:
                e.note = ("each level of a convergence study counts as one experiment of the session (lab_session: experiments, max_experiments). "
                          "The person can start the bridge with --max-experiments N (up to the host's limit); lab_new_session gives a new budget "
                          "but also a new draft, without this session's edits.")
            raise
        if lab_name in ("draft.commit", "draft.discard", "session.cancel"):
            self.session_final = True          # final states: the next candidate needs a new session
        else:
            self._remember_base()              # what the draft stands on now: an apply of the window moves it before the next call
        return result

    def _watch_window(self):
        """What the Ergaster window did to this session since the last call (it applies drafts and finishes sessions between the
        agent's calls, docs/AGENT_SESSIONS.md): a session the person rejected is reported once, as the refusal of this call, and the
        next call opens a new session; a draft the window applied (or that followed the project) is said with the next result."""
        try:
            info = self.backend.request("tools.call", session=self.session, name="session.inspect", arguments={}).get("data") or {}
        except Exception:  # noqa: BLE001 - nothing to report
            return
        status, base = info.get("status"), info.get("base_revision")
        if status and status not in OPEN_STATUSES:
            self.session_final = True
            why = {"REJECTED": "the person rejected its draft in the Ergaster window. Only pending edits were discarded. Earlier approvals were not undone",
                   "APPLIED": "its draft was applied to the project", "CANCELLED": "it was cancelled"}.get(status, "it ended")
            raise LabError({"code": -32000, "message": f"this session is finished ({status}): {why}",
                            "data": {"code": "INVALID_SESSION_STATE", "hint": "Nothing was done. The next call opens a new session on the "
                                     "live project: start again with draft_create (or just edit: the bridge opens the draft)."}})
        if self.base_seen and base and base != self.base_seen and info.get("draft"):
            self.notes.append(f"Ergaster: the project moved to revision {base} under your draft (the window applied your changes, "
                              "as Accept or Apply automatically does, or the person changed the model). Your session and draft go on; "
                              "draft_diff now lists only what is new since then.")
        self.base_seen = base

    def _remember_base(self):
        try:
            self.base_seen = (self.backend.request("tools.call", session=self.session, name="session.inspect", arguments={}).get("data") or {}).get("base_revision")
        except Exception:  # noqa: BLE001 - nothing to remember
            self.base_seen = None

    def _status(self):
        try:
            data = self.backend.request("tools.call", session=self.session, name="session.inspect", arguments={}).get("data") or {}
            return data.get("status")
        except Exception:  # noqa: BLE001 - a status we cannot read changes nothing
            return None

    # ---------------------------------------------------------------- MCP side
    def _tool(self, t):
        schema = json.loads(json.dumps(t.get("input_schema") or {"type": "object"}))
        schema.setdefault("type", "object")
        if t["mutating"]:
            schema.setdefault("properties", {})["expected_revision"] = {
                "type": "string", "pattern": "^(0|[1-9][0-9]{0,19})$",
                "description": "Optional optimistic lock: the project revision this edit expects (from a previous result)."}
        needs = [name for bit, name in PERMISSION_NAMES.items() if t["permissions"] & bit] or ["none"]
        notes = [f"Ergaster tool `{t['name']}`", "needs " + "+".join(needs)]
        if t["mutating"]:
            notes.append("review with draft_diff and leave approval to the person in Ask mode" if self.args.socket
                         else "review edits with draft_diff before draft_commit. Commit alone does not save to disk")
        if t.get("may_run_simulation"):
            notes.append("may run a simulation or solve")
        annotations = {"title": t["name"], "readOnlyHint": bool(t.get("read_only")), "openWorldHint": False}
        if not t.get("read_only"):
            annotations["destructiveHint"] = t["name"].endswith((".delete", ".discard", ".undo", ".cancel"))
        description = t.get("description", "").rstrip(".")
        return {"name": mcp_name(t["name"]), "description": f"{description}. [{'; '.join(notes)}]",
                "inputSchema": schema, "annotations": annotations}

    def _bridge_tools(self):
        tools = [
            {"name": "lab_new_session", "description": "Start a new Ergaster session (one candidate draft per session). "
             "Use it after draft_commit/draft_discard is not enough, e.g. to state a different goal or fewer permissions.",
             "inputSchema": {"type": "object", "additionalProperties": False, "properties": {
                 "goal": {"type": "string", "description": "What this candidate is for (recorded in the audit)."},
                 "permissions": {"type": "integer", "minimum": 0, "maximum": 63,
                                 "description": "Bitmask: READ 1, EDIT 2, SIMULATE 4, EXPERIMENT 8, RUNTIME 16, SAVE 32 (capped by the bridge's --permissions)."}}},
             "annotations": {"title": "new session", "readOnlyHint": False, "openWorldHint": False, "destructiveHint": False}},
            {"name": "lab_session", "description": "Status, budgets and permissions of the bridge's current Ergaster session.",
             "inputSchema": {"type": "object", "additionalProperties": False, "properties": {}},
             "annotations": {"title": "session status", "readOnlyHint": True, "openWorldHint": False}},
        ]
        if self.args.gateway:
            tools += [
                {"name": "lab_find_tools", "description": f"Search the {len(self.tools)} Ergaster tools by family and/or words in name or description.",
                 "inputSchema": {"type": "object", "additionalProperties": False, "properties": {
                     "family": {"type": "string", "description": "e.g. structural, fluid, thermal, draft, project"},
                     "query": {"type": "string"}, "limit": {"type": "integer", "minimum": 1, "maximum": 64}}},
                 "annotations": {"title": "find tools", "readOnlyHint": True, "openWorldHint": False}},
                {"name": "lab_describe_tool", "description": "Input schema, permissions and errors of one Ergaster tool (dotted name, e.g. structural.solve).",
                 "inputSchema": {"type": "object", "additionalProperties": False, "required": ["name"], "properties": {"name": {"type": "string"}}},
                 "annotations": {"title": "describe tool", "readOnlyHint": True, "openWorldHint": False}},
                {"name": "lab_call", "description": "Call one Ergaster tool by its dotted name with its arguments (see lab_describe_tool).",
                 "inputSchema": {"type": "object", "additionalProperties": False, "required": ["name"], "properties": {
                     "name": {"type": "string"}, "arguments": {"type": "object"},
                     "expected_revision": {"type": "string", "pattern": "^(0|[1-9][0-9]{0,19})$"}}},
                 "annotations": {"title": "call tool", "readOnlyHint": False, "openWorldHint": False}},
            ]
        return tools

    def list_tools(self):
        return self._bridge_tools() + ([] if self.args.gateway else [self._tool(t) for t in self.tools])

    def _result(self, payload, is_error=False):
        if self.notes and isinstance(payload, dict):
            # what the window did since the last call, in the result itself: a client may read only structuredContent
            payload = dict(payload, bridge_note=" ".join(self.notes))
        elif self.notes and isinstance(payload, str):
            payload = payload + "\n" + " ".join(self.notes)
        self.notes = []
        text = payload if isinstance(payload, str) else json.dumps(payload, separators=(",", ":"))
        result = {"content": [{"type": "text", "text": text}], "isError": is_error}
        if not is_error and isinstance(payload, dict) and self.protocol >= STRUCTURED_FROM:
            result["structuredContent"] = payload
        return result

    def call_tool(self, name, arguments):
        arguments = arguments or {}
        try:
            if name == "lab_new_session":
                perms = arguments.get("permissions")
                if perms is not None:
                    perms = int(perms) & self.args.permissions
                return self._result(self.new_session(arguments.get("goal"), perms))
            if name == "lab_session":
                if self.session is None:
                    return self._result({"session": None, "note": "no session yet: the first tool call opens one"})
                return self._result(self.lab_call("session.inspect", {}))
            if name == "lab_find_tools":
                family, words = arguments.get("family"), (arguments.get("query") or "").lower().split()
                found = [{"name": t["name"], "description": t.get("description", ""), "mutating": t["mutating"]}
                         for t in self.tools if (not family or t["name"].split(".")[0] == family)
                         and all(w in (t["name"] + " " + t.get("description", "")).lower() for w in words)]
                return self._result({"total": len(found), "items": found[: int(arguments.get("limit") or 32)]})
            if name == "lab_describe_tool":
                tool = next((t for t in self.tools if t["name"] == arguments.get("name")), None)
                if tool is None:
                    return self._result(f"unknown Ergaster tool {arguments.get('name')!r}; use lab_find_tools", True)
                return self._result(tool)
            if name == "lab_call":
                lab_name = arguments.get("name")
                if lab_name not in {t["name"] for t in self.tools}:
                    return self._result(f"unknown or filtered Ergaster tool {lab_name!r}; use lab_find_tools", True)
                inner = dict(arguments.get("arguments") or {})
                if arguments.get("expected_revision") is not None:
                    inner["expected_revision"] = arguments["expected_revision"]
                return self._result(self.lab_call(lab_name, inner))
            tool = None if self.args.gateway else self.by_mcp.get(name)
            if tool is None:
                return None
            return self._result(self.lab_call(tool["name"], arguments))
        except LabError as e:
            return self._result(e.text(), True)

    def handle(self, message):
        method, mid = message.get("method"), message.get("id")
        if mid is None:                                       # a notification: initialized, cancelled, ...
            return None
        params = message.get("params") or {}
        try:
            if method == "initialize":
                asked = params.get("protocolVersion")
                info = params.get("clientInfo") or {}
                if isinstance(info, dict) and isinstance(info.get("name"), str) and info["name"].strip():
                    self.client = info["name"].strip()
                self.protocol = asked if asked in PROTOCOL_VERSIONS else PROTOCOL_VERSIONS[0]
                result = {"protocolVersion": self.protocol, "capabilities": {"tools": {"listChanged": False}},
                          "serverInfo": {"name": "ergaster", "title": "Ergaster Engineering API",
                                         "version": f"api{self.info.get('engineering_api_version')}-doc{self.info.get('document_version')}"},
                          "instructions": "Ergaster is a local engineering application (CAD, mechanics, circuits, thermal, "
                          "structural FEM, CFD). Inspect before editing; edits go to the session's draft: review with "
                          "draft_diff. " + ("In Ask mode leave the completed draft open for the person to approve and save. "
                                           "For a delegated task use task_claim, task_attempt_record and task_propose, or task_finish without a proposal. "
                                           "task_run can evaluate a local task. Leave the proposal for Accept or Reject in the task card. "
                                           "In Ask, draft_commit, project_save, task_accept, task_reject, task_cancel and task_purge "
                                           "return PERMISSION_DENIED immediately. No commit is queued. Do not retry. "
                                           if self.args.socket else "Use draft_commit or draft_discard. Commit is in memory only. Saving requires SAVE permission and project_save. ") +
                          "Discover IDs and channel names, "
                          "never assume them. Solves and experiments are bounded by the session budgets. Read the "
                          "warnings and model assumptions in results before making an engineering claim."}
            elif method == "ping":
                result = {}
            elif method == "tools/list":
                result = {"tools": self.list_tools()}
            elif method == "tools/call":
                result = self.call_tool(params.get("name"), params.get("arguments"))
                if result is None:
                    return {"jsonrpc": "2.0", "id": mid, "error": {"code": -32602, "message": f"unknown tool {params.get('name')!r}"}}
            elif method in ("resources/list", "prompts/list"):
                result = {method.split("/")[0]: []}
            else:
                return {"jsonrpc": "2.0", "id": mid, "error": {"code": -32601, "message": f"method not found: {method}"}}
        except Exception as e:  # noqa: BLE001 - a broken backend must still answer the client
            log("internal error:", repr(e))
            return {"jsonrpc": "2.0", "id": mid, "error": {"code": -32603, "message": str(e)}}
        return {"jsonrpc": "2.0", "id": mid, "result": result}


def main(socket_factory=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    where = ap.add_mutually_exclusive_group(required=True)
    where.add_argument("--project", help="project directory (.lab); the bridge starts `labctl serve --load DIR --stdio`")
    where.add_argument("--socket", help="Unix socket of a running Ergaster host (the application: .local/agent/laboratory.sock)")
    ap.add_argument("--labctl", help="labctl executable (default: build/release/labctl, build/cuda/labctl, then PATH)")
    ap.add_argument("--read-only", action="store_true", help="host in read-only mode and only non-mutating tools")
    ap.add_argument("--families", help="comma-separated tool families to expose (default: all), e.g. structural,draft,project,session")
    ap.add_argument("--gateway", action="store_true", help="expose 5 generic tools instead of one MCP tool per Ergaster tool")
    ap.add_argument("--goal", default="MCP client session", help="goal recorded for the sessions the bridge opens")
    ap.add_argument("--model", help="the identity the sessions declare, shown by the window next to the agent's changes "
                    "(e.g. gpt-6.3-astra); default: the MCP client's name from its initialize request. Declared, not verified")
    ap.add_argument("--permissions", type=int, default=31, help="session permission bitmask (default 31: everything but SAVE)")
    ap.add_argument("--max-calls", type=int)
    ap.add_argument("--max-steps", type=int)
    ap.add_argument("--max-experiments", type=int)
    ap.add_argument("--timeout", type=float, help="session timeout in seconds")
    args = ap.parse_args()
    args.socket_factory = socket_factory
    if args.read_only:
        args.permissions &= 1 | 4 | 8
    bridge = Bridge(args)
    out = sys.stdout
    try:
        for line in sys.stdin:
            line = line.strip()
            if not line:
                continue
            try:
                message = json.loads(line)
            except json.JSONDecodeError as e:
                out.write(json.dumps({"jsonrpc": "2.0", "id": None, "error": {"code": -32700, "message": str(e)}}) + "\n")
                out.flush()
                continue
            batch = isinstance(message, list)
            replies = [r for r in (bridge.handle(m) for m in (message if batch else [message])) if r is not None]
            if replies:
                out.write(json.dumps(replies if batch else replies[0], separators=(",", ":")) + "\n")
                out.flush()
    finally:
        bridge.backend.close()


if __name__ == "__main__":
    os.environ.setdefault("PYTHONUNBUFFERED", "1")
    main()
