# Agent security and ownership

The Engineering API exposes engineering capabilities, not host capabilities.
There is no shell, arbitrary file read/write, remote listener, telemetry, account
requirement or startup network call. Saving and experiment publication use only
the directory selected by the host, and require SAVE_PROJECT. Model providers
cannot publish/undo/save live changes even if their session has edit permission.

Unix sockets are created under umask 077, explicitly mode 0600; existing socket
paths are not silently removed. Eight clients have bounded input/output buffers,
one outstanding response, and a 30-second idle timeout. Between complete
requests for a known session with no open transaction, a connection can idle
for up to one hour. Session budgets still apply during review. Stdio uses bounded,
nonblocking line framing. No TCP server is implemented. A same-user process can
use the socket; this is a local-user trust boundary, not protection from a
compromised user account. Random 128-bit session tokens isolate sessions.

An OS exclusive writer lock identifies a canonical project path. Native/headless
hosts keep ownership until close; labctl and save operations respect it. Lock
references are managed on the authoritative thread; saving in the owning process
retains the lock. Sidecar lock files are harmless local artifacts, not manifest
records. External tools should connect to the owner rather than reopen a project.
External processes that ignore Ergaster's locking protocol are outside this
cooperative boundary.

Mutations require a candidate. Each Command Core operation is atomic and
validated. Explicit transactions roll back on tool failure or disconnect.
Candidate commit validates the original live revision and records one undo item.
Malformed/unknown calls cannot invoke private commands. Numeric values must be
finite; uint64 identifiers use exact decimal strings. Parser depth, node, request,
response, list, session, history, experiment, simulation-step and elapsed-time
limits are explicit. Permission changes can only remove capabilities.

Optional provider executables are administrator/user configuration, never a
model tool. They are trusted programs, not sandboxed arbitrary binaries. Provider
process groups are killed on cancellation/timeout; pipes are bounded/nonblocking.
Cloud transport is isolated in a Python standard-library helper. HTTPS is required
except explicit loopback test endpoints; redirects are refused. Credentials are
read from environment-variable references and are never passed in argv, project
files or provider replies. HTTP errors expose only status classes, not bodies or
headers. Helper stderr is not copied into logs. Known configured credential
values are redacted from observable audit/UI fields; cloud arguments containing
the adapter credential are rejected. Local config accepts only mode/model/endpoint/
executable/key-environment fields, never a key value.

Audits record observable tool arguments, results/compact summaries, revisions and
errors. Arguments above 4,095 encoded bytes are rejected before mutation. Larger
read results have a bounded audit summary; a full audit stops further non-control
actions before they can execute unlogged; query smaller pages for detailed audit
evidence. Completed experiment results remain immutable. Explicit audit exports
are local files selected by the user; nothing is silently embedded in documents.

Limits and warnings are engineering constraints, not a guarantee that a model's
proposal is safe or correct. Preview changes and inspect numerical evidence and
model cards. The desktop defaults to Ask before applying. In Ask mode, external tools cannot commit, undo, redo, save,
change stored results, accept or reject a proposal, cancel a task or purge its history.
Agents can claim tasks, record attempts, propose solutions, finish claims and request local runs.
These operations update the shared task journal and may mark the project unsaved. No new variant
or stored result is published by this work in Ask. The person decides on the task card.
Draft edits, such as a variant promotion or deleting a task in the draft, still require local approval for publication.
Apply automatically is an explicit per-user preference. Private hosts allow commit with EDIT permission. Cloud LIVE tests were not
performed; synthetic contracts do not certify a deployed model's behavior.
