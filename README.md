# hypervm — an inetd for code

`hypervm` accepts a connection, reads one HTTP-style request whose body is
source code, runs that code in a confined child process, and replies with
its output and exit status.  It is to code what `inetd` is to daemons: the
smallest thing that lets a program on one machine ship a program to another
and get the result back.

It is meant to sit behind an agent framework: the framework decides what
code to run and who may run it; the node runs it within limits and reports
what happened.

    agent ──socket──▶ hypervm ──fork/exec──▶ vmexec ──fork/exec──▶ hyper-<vm> <code-file>
                       accept loop,            parse, stage code,       e.g. python3 code.py
                       connection cap          setrlimit, timeout,      as an unprivileged user
                                               capture, JSON reply

About 900 lines of C99 with no dependencies beyond POSIX; `python3` for the
Python VM.  A 200-line Python client.  Builds on Linux and macOS.

## Quick start

    make test                                   # build and run the smoke test
    make test-agent                             # model-in-the-loop test (needs a model; see below)

    ./hypervm /tmp/hypervm.sock ./vmexec . &    # a node on a local socket
    python3 client/hypervm.py /tmp/hypervm.sock 'print("hello")'
    python3 sample/agent.py /tmp/hypervm.sock   # a scripted agent loop against it

    export ANTHROPIC_API_KEY=...                # or OPENAI_BASE_URL for a local model
    echo "3 1 2" | python3 sample/llm_agent.py /tmp/hypervm.sock "sort the numbers on stdin"

Or as a container (see `sample/Dockerfile`):

    docker build -t hypervm -f sample/Dockerfile .
    docker run --rm -p 6666:6666 hypervm
    python3 sample/agent.py 127.0.0.1:6666

## Using it from Python

```python
from hypervm import HyperVM                     # client/hypervm.py

vm = HyperVM("/tmp/hypervm.sock")               # or ("host", 6666)
r = vm.run("import sys; print(sys.stdin.read().upper())", stdin="hi\n")
r.ok, r.exit, r.stdout, r.stderr, r.timed_out   # True, 0, "HI\n", "", False
```

`run` sends code and stdin, waits, and returns a `Result`.  `put`/`get`
store code on the node and run it later.  `stream` yields output as it
arrives with the socket as the program's stdio, for interactive use.

## Running a node

    hypervm [-n MAX] ADDRESS vmexec [OPTIONS] VMDIR [CODEDIR]

| Flag (where)   | Default | Meaning |
|----------------|---------|---------|
| `-n` (hypervm) | 64      | Connections handled at once; more get `503`. |
| `-t` (vmexec)  | 30 s    | Wall-clock limit per program, then SIGKILL. |
| `-c` (vmexec)  | 10 s    | CPU-time limit (`RLIMIT_CPU`). |
| `-m` (vmexec)  | 512 MB  | Address-space limit (`RLIMIT_AS`; not applied on macOS). |
| `-f` (vmexec)  | 16 MB   | Largest file the program may write. |
| `-p` (vmexec)  | 32      | Processes the program's user may have (fork bombs). |
| `-o` (vmexec)  | 1 MB    | Most stdout/stderr returned; beyond it `truncated` is set. |
| `-r` (vmexec)  | 10 s    | Time a client has to finish sending its request (`408`). |
| `-u` (vmexec)  | nobody  | User to run programs as, when `hypervm` is started as root. |
| `-j` (vmexec)  | off     | nsjail config; runs each program in a jail (Linux only). See `jail/`. |

`ADDRESS` is a Unix socket path or `host:port`.  `VMDIR` holds the VM
executables, named `hyper-<name>` (`.` works after `make`).  `CODEDIR` is
where stored and temporary code lives (default `/tmp/hypervm-code`).

`sample/llm_agent.py` is the same loop as `sample/agent.py` with a real
model writing the code: give it a task in English and it asks the model
for a program, runs it on the node, and feeds any traceback back for a
retry.  Standard library only; takes an Anthropic key or any
OpenAI-compatible endpoint (Ollama, LM Studio) from the environment.

The container in `sample/` is the recommended shape: `hypervm` starts as
root solely so each program can be dropped to `nobody`, and the container
is the outer sandbox (add `--network none` to deny the programs network).

## Protocol

[PROTOCOL.md](PROTOCOL.md) has the whole thing.  The short version:

    POST code.py HTTP/1.1
    content-type: application/hyper-python
    content-length: 36
    stdin-length: 3
    hypercycle: {"agent": "x"}

    import sys; print(sys.stdin.read())hi

    HTTP/1.1 200 OK
    content-type: application/json
    content-length: 101

    {"exit": 0, "signal": 0, "timed_out": false, "stdout": "hi\n", "stderr": "", "truncated": false}

`POST` runs the body now, `PUT` stores it, `GET` runs what was stored.
`accept: text/plain` asks for the original streaming mode instead of JSON.
`curl` works: `curl --data-binary @prog.py -H 'content-type: application/hyper-python' http://127.0.0.1:6666/prog.py`.

## Security boundary

What the node enforces: per-program CPU, memory, file-size, process and
wall-clock limits; an unprivileged uid; code and VM names confined to
their directories; a cap on concurrent programs; a cap on returned output;
timeouts on slow clients.

With `-j jail/nsjail.cfg` on Linux, each program also runs inside
[nsjail](jail/README.md): no network, a read-only system, an empty
`/tmp`, no other processes, uid nobody, and a seccomp policy.  That is
the setting for code you don't trust.  `sample/Dockerfile` builds nsjail
in and turns it on.

What it does not: **authentication, authorization, or accounting.**  Anyone
who can reach the socket can run code.  That is the framework's job — put
the node on a private network or Unix socket and let the framework decide
who gets to send what.  The `hypercycle` header is carried through to the
program untouched for exactly that purpose: it's the framework's envelope.

Without `-j`, programs share the host's filesystem and network and can
see each other.  For hostile multi-tenant use beyond what nsjail gives,
run one node per tenant or wrap it in gVisor, Firecracker, or whatever
is current.

## VMs

A VM is any executable `hyper-<name>` in `VMDIR` that takes a code file as
its first argument and runs it with stdio left alone.  `--hyper <json>`
follows the file.

- `hyper-python` — the MVP language.  Twenty lines: exec `python3` on the
  file.  Everything about limits lives in `vmexec`, not here.
- `hyper-rust` — **proof of concept only.**  Compiles with `rustc` and
  runs the result.  `rustc` runs under the same limits as the program,
  which it will often exceed (the smoke test reports this rather than
  failing), and compile errors are not reported well.  Kept as a sketch of
  how a compile-then-run VM fits; see the comment at the top of the file.

Follow-on languages are hard to predict.  Python is where AI components
live today; Rust is the natural fit for high-stakes, high-performance
work once the compile step is sandboxed; and a deliberately restricted,
sandboxed language for truly portable code is the direction this would go
if the larger project (NOTES.md) came back.

## Status

MVP: a small team could run this behind an agent framework and let models
ship code to it.  Tested on Linux and macOS, both build modes, 26
deterministic smoke cases, `make test-jail` (nsjail isolation; Linux
with nsjail installed), plus `make test-agent`: a real model writes
programs for five tasks with known answers, the node runs them, and the
test checks the answers, that the retry loop fired on at least one, and
that a runaway program was stopped by the node's limits.  Run it with a
local model (`OPENAI_BASE_URL=http://localhost:11434/v1
OPENAI_MODEL=qwen2.5-coder:7b`) or an Anthropic key; it skips without
one.  The Docker image in `sample/` — which is also where nsjail gets
built and `make test-jail` first runs for real — has not yet been built
anywhere; it is the next thing to verify when a machine with Docker is
at hand.

Known gaps, in the order someone would hit them:

1. `RLIMIT_AS` is skipped on macOS (it breaks dyld); rely on CPU and
   wall-clock limits there, or run the Linux container.
2. No per-request limit overrides: limits are node policy set on the
   command line.  Letting the `hypercycle` header request smaller limits
   would be a reasonable next step.
3. Output is buffered to the end in JSON mode; use streaming mode for
   long-running programs you want to watch.
4. One process per connection.  Fine to a few hundred concurrent programs;
   not a design for thousands.
5. The Gramine/SGX targets in the Makefile are carried over and untested.

## History

This was the "VM" component of HyperCycle's node software, extracted from
`hypercycle-development/VM` (its history is in this repo's log) and
finished as a standalone tool.  NOTES.md explains what it was meant to
grow into and why it stopped; `archive/` holds material from that time.
