# hypervm request protocol

One request per connection.  One reply.  Then close.

A request is a message: header lines, a blank line, a body.  The
request line in front of it is the HTTP form, which every language has
tools for (`curl` works); it is a subset of HTTP/1.1, no keep-alive, no
chunked encoding.  Without the request line the headers say what the
message is (see "The message form").  A reply is a message too.

## Request

    <METHOD> <name> HTTP/1.1
    content-type: application/hyper-<vm>
    content-length: <n>
    stdin-length: <m>
    accept: text/plain
    hypercycle: <json>
    from: <self-name>
    self: <self-name>
    budget: wall=<s> cpu=<s> mem=<MiB> procs=<n>
    <blank line>
    <n bytes of code><m bytes of stdin>

Lines end in `\r\n` or `\n`.  Header names are case-insensitive.  A
repeated header takes its last value.  Unknown headers are ignored.  At
most 32 headers.  No line longer than 64 KiB.  The whole request must
arrive within the node's `-r` seconds, or the reply is `408`.

| Field            | Required  | Meaning |
|------------------|-----------|---------|
| `METHOD`         | yes       | `POST`, `PUT`, `GET` or `SEND`.  See Methods. |
| `name`           | yes       | What the method acts on.  See Names. |
| `content-type`   | all but a `SEND` to a mailbox | `application/hyper-<vm>`.  `<vm>` is `[A-Za-z0-9_-]` and names `<vmdir>/hyper-<vm>`. |
| `content-length` | POST, PUT, SEND | Byte length of the body.  `-1` or absent: read until the client half-closes.  Then no stdin can follow. |
| `stdin-length`   | no        | Byte length of the program's stdin.  It follows the code.  Default 0.  Not allowed with `accept: text/plain`. |
| `accept`         | no        | `text/plain` selects streaming mode.  Anything else, or absent, selects JSON mode. |
| `hypercycle`     | no        | An opaque string, by convention JSON.  Passed to the VM as `--hyper <value>`.  Not examined. Default `{}`. |
| `from`           | no        | The sender's self-name.  `400` if it names no live run.  On `POST`, `GET` and a `SEND` to an identity, the new run is a child of the sender (see Budgets).  On a `SEND` to a mailbox, kept in the message for the receiver. |
| `self`           | no        | The name the new run takes, 32 hex characters minted by the sender.  `409` if it is in use.  Absent: the node mints one. |
| `budget`         | no        | What the new run may use, any subset of the four.  See Budgets. |

### The message form

A request whose first line is a header has no request line.  Then:

| Header   | Meaning |
|----------|---------|
| `to`     | A run, an identity or a hash.  Absent: the node itself, which runs the body (`POST`). |
| `store`  | `-` or an identity: keep the body as code (`PUT`).  Takes precedence over `to`. |
| `name`   | What the node calls the code it runs; the program sees it as its file name.  Default `code`. |
| `reply`  | `wait`, to an identity: run it and wait for the Result (`GET`) instead of the actor send (`SEND`). |

To a hash, or to an identity with `reply: wait`, the body is the
program's stdin: the node holds the code.  Everything else is as in
the HTTP form: the same headers, the same rules, the same mailbox.  The
reply has no status line.

    to: 3f9a…c2
    from: 7b01…e4
    content-length: 12

    hello sibling

is `SEND 3f9a…c2`, and lands in that mailbox as it is.

### Names

Three kinds of name live in `CODEDIR`.  The length tells the first from
the other two; the second and third are told apart by what is there.

- **A stored program**: the SHA-256 of its bytes, 64 lower-case hex
  characters.  Two stores of the same bytes are one file.  The same
  code is the same name on every node.
- **A run**: 32 lower-case hex characters, minted at random by the
  node or by whoever starts it.  While the run lives, `CODEDIR/<name>/`
  is its mailbox.  The name dies with the run.
- **An identity**: 32 lower-case hex characters, minted at random by
  whoever creates it.  `CODEDIR/<name>` is a link to a stored
  program's name, rebound by each `PUT` to it.

A name is a capability: whoever holds one may use it, and a random
name cannot be guessed.  `CODEDIR` has mode `0711` and belongs to the
node, so a program that holds a name can open `CODEDIR/<name>` and no
program can list `CODEDIR`.  A mailbox belongs to the VM user, so a run
that holds the name can take from it.  (Without a jail or `-u`, every
program is the node's user and can list and read everything: names and
budgets are then advisory.)

### Methods

- `POST <code-path>`: write the code to a temporary file named by the
  path's basename (`[A-Za-z0-9_./-]`, no `..`).  Run it.  Delete it.
- `PUT -`: store the code under its hash.  Reply `202` with
  `location: <hash>`.
- `PUT <identity>`: the same, and bind the identity to that hash, by
  atomic rename over the link.  Rebinding is allowed.  `409` if the
  name is a run's.
- `GET <hash>` or `GET <identity>`: run the stored code, with
  `stdin-length` bytes as its stdin.  Code bytes in the body are
  ignored.  `404` if the node does not hold it; send the code with
  `POST`, or `PUT` it first.  Runs on one identity are serialized: one
  at a time, in the order they took the lock, so a run that rebinds its
  own identity cannot race another.
- `SEND <run>`: deliver the body as a message to the run's mailbox.
  Reply `202` with `location: <message name>`.  `404` if the run has
  ended or never was.
- `SEND <identity>`: run what the identity is bound to, with the body
  as its stdin, after replying `202` with `location: <the run's
  name>`.  The run's output goes to the node's log.  Serialized like
  `GET`.  This is an actor receiving a message.

### The mailbox

One file per message, named `<16 hex microseconds of arrival>-<SHA-256
of the file>`, holding the `SEND` request's headers as received, a
blank line, and its body.  The first part orders the mailbox; the
second is the message's own name.  A message is written under a
temporary name and renamed into place, so a reader never sees half of
one, and many senders cannot interfere.

Any run that holds a mailbox's name may read it.  A reader claims a
message by renaming it into its own mailbox (`client/hypervm.py`,
`receive`), which is atomic, so two readers never take one message.
Headers the node does not know are kept with the message; the library
uses `re: <name>` to mark an answer to the message or run of that name.
The mailbox exists before the run's program starts, so a message sent
to a run the moment it is created is waiting when it first looks.

### Budgets

Every run has a budget: wall-clock seconds, CPU seconds, memory in
MiB, and processes.  An outer request (no `from`) gets the node's
`-t -c -m -p`, or less if it asks.  A request with `from` gets what it
asks out of the sender's remaining budget, or all of it if it asks
nothing, and the sender has that much less to give: a child's deadline
is at most its parent's, and the CPU seconds and processes given are
subtracted from the parent's remaining.  Nothing in the tree under an
outer request outlives it.

| Part    | Enforced by |
|---------|-------------|
| `wall`  | the deadline: the program and its session get SIGKILL at it |
| `cpu`   | `RLIMIT_CPU` on the program |
| `mem`   | `RLIMIT_AS` on each process; with `-j -g`, the run's memory cgroup for the whole subtree |
| `procs` | with `-j -g`, the run's pids cgroup.  Without it the node's `-p` caps all programs together (`RLIMIT_NPROC` is per user), and the budget's `procs` is accounting |

A parent's own limits stay what it was granted; what it gives away
bounds its children, not itself.  The reply reports what was granted.

## Reply: JSON mode (default)

The program runs to completion.  Its stdin is the request's stdin bytes.
Its stdout and stderr are captured.  Then the node replies:

    HTTP/1.1 200 OK
    status: 200 OK
    to: <from>
    content-type: application/json
    content-length: <n>
    connection: close
    <blank line>
    {"exit": <int>, "signal": <int>, "timed_out": <bool>, "cpu_limit": <bool>,
     "stdout": "<string>", "stderr": "<string>", "truncated": <bool>,
     "self": "<name>", "children": <int>,
     "budget": {"wall": <s>, "cpu": <s>, "mem": <MiB>, "procs": <n>}}

| Field       | Meaning |
|-------------|---------|
| `exit`      | Exit status.  `-1` if the program did not exit normally. |
| `signal`    | The signal that killed it, or `0`. |
| `timed_out` | The wall-clock limit passed.  The program was killed. |
| `cpu_limit` | The CPU-time limit was exceeded.  The program was killed. |
| `stdout`, `stderr` | Captured output as JSON strings.  UTF-8 passes through.  Control characters are escaped. |
| `truncated` | A stream exceeded the `-o` limit and was cut. |
| `self`      | The run's name. |
| `children`  | How many runs it started. |
| `budget`    | What it was granted. |

`200` means the request was valid and the program ran.  It does not mean
the program succeeded.  Read `exit`, `signal`, `timed_out` and
`cpu_limit` for that.

Every reply is a message: `status:` is its first header, and `to:` names
the sender when the request had a `from`.  The HTTP form puts the HTTP
status line in front; the message form does not.  The same goes for the
`202` replies and the error replies below.

## Reply: streaming mode (`accept: text/plain`)

    HTTP/1.1 202 Accepted

Then the connection is the program's stdin and stdout until it exits.
(In the HTTP form the status line stands alone, as the original clients
expect; in the message form the reply is `status: 202 Accepted`, a
blank line, then the stream.)
What the client sends after the request is the program's input.  What
the program prints comes back raw.  stderr goes to the node's log.  The
exit status is not reported.  This is the original hypervm behaviour.
Use it for interactive and long-running programs.

## Error replies

A status line, `status:`, a blank line.  Then close.

| Status | When |
|--------|------|
| `400 Bad Request` | Malformed request line.  Bad name for the method.  Missing `content-type`.  Bad `stdin-length`, `from`, `self` or `budget`.  Unreadable body.  `stdin-length` with streaming.  `from` that names no live run. |
| `404 Not Found` | No executable `<vmdir>/hyper-<vm>`.  `GET` of a name the node does not hold.  `SEND` to a name that is neither a live run nor an identity. |
| `408 Request Timeout` | The request did not arrive within `-r` seconds. |
| `409 Conflict` | `self` names a run that is live or an identity.  `PUT` to a name that is a run's. |
| `414 URI Too Long` | The resolved path does not fit in `PATH_MAX`. |
| `415 Unsupported Media Type` | `content-type` is not `application/hyper-<vm>` with a valid `<vm>`. |
| `500 Internal Server Error` | fork or wait failed, or vmexec is misconfigured. |
| `503 Service Unavailable` | The node is at its `-n` connection cap.  Try again. |

## What the program sees

    hyper-<vm> <code-file> --hyper <json>

The program runs under `setrlimit`: CPU, address space, file size, open
files, process count, no core dumps.  It runs in its own session, as the
node's `-u` user when the node runs as root.  The code file is
world-readable, because the program's user must read it.  It lives in
`<codedir>`.  When the program exits, or the wall-clock limit passes,
its whole session gets SIGKILL: nothing it forked outlives the run.

Its environment names what it holds:

| Variable         | Value |
|------------------|-------|
| `HYPERVM_SELF`   | the run's name |
| `HYPERVM_NODE`   | the node's address: a socket path, or `host:port`.  Absent under the jail when the node listens on TCP, since the jail has no network. |
| `HYPERVM_NAMES`  | the directory that holds mailboxes and stored code (`CODEDIR`; `/names` under the jail).  A name's mailbox is `$HYPERVM_NAMES/<name>`. |
| `HYPERVM_PARENT` | the run that started it, when started with `from` |
| `HYPERVM_BUDGET` | what it was granted, `wall=<s> cpu=<s> mem=<MiB> procs=<n>` |
| `HYPERVM_CACHE`  | a directory for what a VM keeps between runs (compiled programs, compiled modules): the VM user's, shared by every run.  `CODEDIR/.cache`; `/cache` under the jail. |

`client/hypervm.py` reads these.  A program that imports it can run,
spawn and name children, send to any name it holds, and receive on its
own name or any other it holds; `hyper-python` puts the library on the
path from `lib/` beside itself.  A program that speaks HTTP needs no
library.

With `-j`, the program runs inside nsjail instead.  See `jail/README.md`.
The code file is then at `/code/<basename>`, the VM at
`/vms/hyper-<vm>`, the store at `/names`, the cache at `/cache`, and
the node's socket at `/node`.

After the program exits, vmexec reads and discards up to 1 MiB of unread
client input for up to 500 ms.  Then it closes.  This stops the close
from resetting the connection and losing buffered output.

## The `hypercycle` header

In the original design this was the envelope for the surrounding
network: sender, destination, payment, provenance.  The node passes it
through untouched, into a run's `--hyper` and into a message's stored
headers.  It belongs to whatever owns authentication: an agent
framework, or the node manager of the original design.  The sample
agents send `{"agent": ..., "task": ...}`.  Nothing in the node depends
on any key.
