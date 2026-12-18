# Connecting Codex and Claude Code to Ergaster

Open a project in Ergaster. A coding agent can work on that project through the
[MCP bridge](MCP.md), which connects to the window’s local [Engineering API](AGENT_API.md).
The Agent menu controls how edits reach the model. **Ask before applying** shows a diff
for you to accept or reject. **Apply automatically** applies eligible edits when the agent
pauses, with one undo step per change set. Each CLI uses its own login.

## 1. Where the window listens

| how Ergaster was started | the socket |
|---|---|
| the app as installed (default state directory) | `~/Library/Application Support/org.laboratory.development/agent/laboratory.sock` |
| from the repository with `LAB_STATE_DIR=.local` | `.local/agent/laboratory.sock`, or the path in `LAB_AGENT_SOCKET` |

If binding fails the editor can still open with its project lock, but external agents cannot attach. For the socket, a Unix address holds 103 bytes on macOS, so with a deep `LAB_STATE_DIR` set `LAB_AGENT_SOCKET` to a short path (the window
says so when it is too long). The bridge connects to longer paths by itself. Below, `$LAB` is the repository and `$SOCK` the socket.

The window has 64 session slots and warns when four or fewer remain. At capacity it can reuse an expired,
unused session with a new token. Sessions with audit entries, drafts, results or provider runtimes stay available for inspection.
Export needed audits and save before reopening the project to start a fresh host.
The window defaults to one hour of inactivity. A successful call refreshes it. A private host defaults to ten minutes from creation.
An explicit `--timeout SECONDS` sets an absolute budget up to 86,400 seconds on either host. A longer tool timeout in a client does not extend this budget.
Transactions must finish promptly. An idle disconnect during a transaction can roll it back.
If the bridge reports an unknown outcome, inspect the live state before sending another edit.

The bridge options that matter for a coding agent:

* `--socket $SOCK` — the running window (not `--project`, which would start a second host on the same project: refused by its writer lock);
* `--model NAME` — the name the window shows for the agent's changes (declared, not verified); without it the MCP client's own name;
* `--families parameter,requirement,structural,verification,draft,project,session,result,solve,part,variant,task` — includes the `task` family
  for delegated work. `--gateway` exposes five generic tools.
* `--max-experiments 32` — a convergence study counts one experiment per level, and a session has 8 by default: a four-level ladder allows two candidates. The window's host
  lets a session ask for up to 32.

The examples below assume **Ask before applying**. Check the Agent menu in Ergaster first.
Telling the agent that the window is in Ask does not change the setting.

## 2. Codex (GPT)

One run, nothing written to `~/.codex/config.toml`; the sandbox stays on (the bridge is the only thing that talks to Ergaster, over the local socket):

```sh
CODEX=/Applications/ChatGPT.app/Contents/Resources/codex-cli/bin/codex
$CODEX exec -m gpt-6.3-astra -c model_reasoning_effort=medium -s read-only --skip-git-repo-check -C /some/empty/dir \
  -c approval_policy='"never"' \
  -c mcp_servers.ergaster.command='"python3"' \
  -c "mcp_servers.ergaster.args=[\"$LAB/tools/lab_mcp.py\",\"--socket\",\"$SOCK\",\"--model\",\"gpt-6.3-astra\",\"--families\",\"parameter,requirement,structural,verification,draft,project,session,result,solve,part,variant,task\",\"--max-experiments\",\"32\"]" \
  -c mcp_servers.ergaster.tool_timeout_sec=300 \
  "Make the strut as light as possible while the buckling question still meets. The window is in Ask. Review draft_diff, report the evidence and leave the draft open for me. Do not commit or save." < /dev/null
```

* `approval_policy="never"`: `codex exec` cannot ask a person, and it rejects every approval request it receives, including the ones for MCP tools that edit; the
  sandbox for shell commands is unchanged (`-s read-only`).
* `< /dev/null`: otherwise `codex exec` waits for more input on stdin.
* For every session, the same in `~/.codex/config.toml`:

```toml
[mcp_servers.ergaster]
command = "python3"
args = ["/path/to/lab-mac/tools/lab_mcp.py", "--socket", "/path/to/laboratory.sock", "--model", "gpt-6.3-astra",
        "--families", "parameter,requirement,structural,verification,draft,project,session,result,solve,part,variant,task", "--max-experiments", "32"]
tool_timeout_sec = 300
```

## 3. Claude Code

```sh
cat > lab-mcp.json <<EOF
{"mcpServers": {"ergaster": {"command": "python3", "args": ["$LAB/tools/lab_mcp.py", "--socket", "$SOCK", "--model", "claude-opus",
  "--families", "parameter,requirement,structural,verification,draft,project,session,result,solve,part,variant,task", "--max-experiments", "32"]}}}
EOF
claude -p --strict-mcp-config --mcp-config lab-mcp.json --allowedTools mcp__ergaster --tools "" \
  "Make the strut as light as possible while the buckling question still meets. The window is in Ask. Review draft_diff, report the evidence and leave the draft open for me. Do not commit or save."
```

* `--allowedTools mcp__ergaster` lets the Ergaster tools run without a prompt (`-p` cannot ask); `--tools ""` takes away the shell and the file tools, so the agent
  can only act through Ergaster; `--strict-mcp-config` leaves out the other MCP servers of the user's configuration.
* Interactive, for every session: `claude mcp add ergaster -- python3 $LAB/tools/lab_mcp.py --socket $SOCK --model claude-opus --families ...`.

## 4. What to ask, and what the agent should know

* **One draft per session.** The agent's edits go into its draft (`draft_create`; the bridge also opens it at the first edit). It should judge a candidate the way the window does: use `solve_start`
  with `{"kind":"verification","id":"<verification ID>"}` for the convergence study named by the question.
  Poll `solve_status` with its job ID and check completion before `requirement_evaluate`. A synchronous
  `verification_study_run` can stall the window. Read the verdict (MEETS, FAILS, UNDETERMINED with its reason); its own formulas are not
  evidence.
* In **Ask before applying** (the default), finish any transaction before review. A failed call rolls back
  an open transaction. Inspect `draft_diff`, tell the person what changed and pause for review.
  Leave the draft open. External `draft_commit` and `project_save` return `PERMISSION_DENIED` immediately.
  The draft still awaits approval. Do not retry, discard it or report it as applied. The window also refuses external
  `project_undo`, `project_redo`, stored result changes, `task_accept`, `task_reject`, `task_cancel` and `task_purge`.
  In the two-pane view, **Accept** applies one undoable change and keeps the session open. In the Assistant chapter,
  **Apply** publishes the candidate and ends that session as `APPLIED`. The person saves separately in either view.
  **Reject** ends the session as `REJECTED` and discards only pending edits. Earlier approvals stand.
  Check `lab_session` after review. An external session can be `READY` both before and after **Accept**.
  While it is open, compare `base_revision` with the previous base and read `draft_diff` for remaining edits.
  An empty diff alone cannot confirm approval or a save. If the window ended the session, the bridge refuses
  the next ordinary tool call once and opens a new session on the following call. Session inspection and audit
  reads let you check the outcome before that refusal.
* **Variants in Ask.** `draft_save_as_variant` turns parameter changes into a proposed variant in your
  draft. Inspect `draft_diff` and leave it open for review. The person decides whether to add the variant
  to the project. This tool does not save to disk.
* **Delegated tasks in Ask.** Use `task_list` to find the external task. Call `task_claim` and keep the returned
  `client` string. For each point, use `task_point`, set its parameters in your draft, solve the required studies
  and call `task_attempt_record` with the same client string. Use `task_propose` with the index of an admissible
  attempt. Use `task_finish` only when closing the claim without a proposal. For a local-engine task use
  `task_run` instead.
  Check `task_inspect` and `task_proposal`. At `PROPOSAL_READY`, stop and ask the person to decide on the task
  card. The journal counts as unsaved work. The model stays unchanged until **Accept**. The working draft may
  contain the last point tried, which can differ from the proposal. Rejecting that draft leaves the task pending.
  For example, the person can reject the working draft in the session and then accept the selected point
  on the task card. The session reports `REJECTED` and `task_inspect` reports `ACCEPTED`.
  To check the model after Undo, read `run.proposal.in_baseline` in the task inspection result.
* **Apply automatically**: the window applies the draft whenever the agent has been quiet for 1.5 s; the agent does not need to do anything different and must not
  commit. Each apply is one undo step, glows with the agent's name and is in ⋯ → Recent changes as `auto`. The bridge can add a `bridge_note` to the next result when it detects a base change: the project
  moved under its draft, and `draft_diff` lists only what is new since (an empty diff does not mean the change is lost).
* **Tell the agent which mode the window is in** (the bridge cannot infer it): in Ask mode, "leave your change in the draft, do not commit"; in Apply automatically, "keep
  working, do not commit".
* **Read the numbers, not the titles**: a verdict's title rounds (both 1.99982 and 2.000001 read "2"); its `value` fields have every digit.
* **Verdicts in the window.** Applying a draft can copy results that are current for the published model.
  Accepting a task proposal uses the evidence recorded for that attempt. It does not import the working
  draft's solves. Run the study on the accepted model if a current project result is needed.
* The agent never needs to write the text of the left pane: the text is the window's view of the records the tools change.

## 5. Live runs (UI-4 v0.1, 17 Dec 2026)

See [READABLE_MODEL.md](READABLE_MODEL.md), "v0.1: the three gaps", for what each agent did, what it found confusing, and the screenshots in `tmp/ui5/`.
