# hypervm — an inetd for code

hypervm runs programs that arrive over a socket.  A client sends one
request that holds source code.  The node runs the code in a confined
child process.  The node replies with the output and the exit status.

hypervm is to code what inetd is to daemons.  It lets a program on one
machine send a program to another machine and get the result back.

Put hypervm behind an agent framework.  The framework decides what code
to run and who may run it.  The node runs the code within limits and
reports what happened.

    client ──socket──▶ hypervm ──fork/exec──▶ vmexec ──fork/exec──▶ hyper-<vm> <code-file>
                        accept loop,            parse, stage code,       e.g. python3 code.py
                        connection cap          setrlimit, timeout,      as an unprivileged user,
                                                capture, JSON reply      optionally in nsjail

A program the node runs can itself send programs to the node, name
and message other runs, and receive messages on a name of its own,
within a budget it inherits from whatever started it.  The calculus
behind that is in [DESIGN.md](DESIGN.md).

About 1700 lines of C99.  No dependencies beyond POSIX; python3 for the
Python VM, wasmtime for the WebAssembly VM.  A 400-line Python client
and runtime library.  Builds on Linux and macOS.

## Quick start

    make test                                   # build; run the smoke test
    make test-agent                             # model-in-the-loop test; needs a model (see Tests)
    make test-jail                              # nsjail test; needs Linux and nsjail

    build/hypervm /tmp/hypervm.sock build/vmexec build &    # start a node on a local socket
    python3 client/hypervm.py /tmp/hypervm.sock 'print("hello")'
    python3 sample/agent.py /tmp/hypervm.sock   # a scripted agent loop

    export OPENAI_BASE_URL=http://localhost:11434/v1 OPENAI_MODEL=qwen2.5-coder:7b
    echo "3 1 2" | python3 sample/llm_agent.py /tmp/hypervm.sock "sort the numbers on stdin"

As a container (see `sample/Dockerfile`):

    docker build -t hypervm -f sample/Dockerfile .
    docker run --rm -p 6666:6666 hypervm
    python3 sample/agent.py 127.0.0.1:6666

## Use it from Python

```python
from hypervm import HyperVM                     # client/hypervm.py

vm = HyperVM("/tmp/hypervm.sock")               # or ("host", 6666)
r = vm.run("import sys; print(sys.stdin.read().upper())", stdin="hi\n")
r.ok, r.exit, r.stdout, r.stderr                # True, 0, "HI\n", ""
r.timed_out, r.cpu_limit                        # False, False
```

`run` sends code and stdin, waits, and returns a `Result`, which also
carries the run's name (`self`), how many runs it started
(`children`) and what it was granted (`budget`).  `put` stores code
on the node and returns its name, the hash of its bytes; `get` runs
stored code.  `put(code, identity=name)` binds a name you minted to
the code, and `send(name, message)` runs it with the message as
stdin: an actor.  `stream` yields output as it arrives, with the socket
as the program's stdin and stdout.

The same module is the runtime library inside a program the node runs:

```python
import hypervm                                  # on the path, from lib/ beside the VM

hypervm.self(), hypervm.parent()                # my name; who started me
child = hypervm.spawn("import hypervm\nprint(hypervm.receive(timeout=5).text)")
hypervm.send(child.name, "hello")               # waiting when the child first looks
child.result().stdout                           # "hello\n"
hypervm.run(code, budget={"cpu": 2})            # a child run, out of my budget
msg = hypervm.receive(timeout=5)                # the next message on my name
msg = hypervm.receive(other_name)               # or on any name I hold
name, msg = hypervm.select([a, b], timeout=5)   # the first on any of them: choice
answer = hypervm.call(name, "request")          # send and wait for the answer: a rendezvous
hypervm.reply(msg, "answer")                    # answer a message; its sender's call() returns
```

That is enough for the π-calculus and, by the usual encodings, CSP;
DESIGN.md Appendix B has the tables.

Names are capabilities: a run or an identity is 32 random hex
characters, and a program can use only the names it was given or
minted.  A child's budget comes out of its parent's, so a tree of runs
lives inside what the outer request bought.  PROTOCOL.md "Names" and
"Budgets" say exactly how.

`sample/agent.py` shows the loop a framework runs: make code, run it,
read the `Result`, send a traceback back, try again.  `sample/llm_agent.py`
is the same loop with a real model.  It takes an Anthropic key or an
OpenAI-compatible endpoint (Ollama, LM Studio) from the environment.

## Run a node

    hypervm [-n MAX] ADDRESS vmexec [OPTIONS] VMDIR [CODEDIR]

| Flag (program)  | Default | Meaning |
|-----------------|---------|---------|
| `-n` (hypervm)  | 64      | Connections handled at once.  More get `503`. |
| `-t` (vmexec)   | 30 s    | Wall-clock limit per program.  Then SIGKILL. |
| `-c` (vmexec)   | 10 s    | CPU-time limit (`RLIMIT_CPU`). |
| `-m` (vmexec)   | 512 MB  | Address-space limit (`RLIMIT_AS`).  Not applied on macOS. |
| `-f` (vmexec)   | 16 MB   | Largest file the program may write. |
| `-p` (vmexec)   | 32      | Processes the programs may add, all of them together, on top of what their user already runs.  Stops fork bombs. |
| `-o` (vmexec)   | 1 MB    | Most stdout and stderr returned.  More sets `truncated`. |
| `-r` (vmexec)   | 10 s    | Time a client has to send its request.  Then `408`. |
| `-u` (vmexec)   | nobody  | User to run programs as, when hypervm starts as root. |
| `-j` (vmexec)   | off     | nsjail config.  Runs each program in a jail.  Linux only.  See `jail/`. |
| `-g` (vmexec)   | off     | The jail has cgroups: a run's memory and process budget bound its whole subtree. |

`-t -c -m -p` are the budget of a request that names none, and the
most a request may ask for.  A run that starts another gives it part
of its own budget (PROTOCOL.md "Budgets").

`ADDRESS` is a Unix socket path or `host:port`.
`VMDIR` holds the VM executables, named `hyper-<name>`.  `make` puts
every program it builds in `build/`, so `build` works.
`CODEDIR` holds stored code, the mailboxes of live runs, and temporary
files.  Default `/tmp/hypervm-code`.  It is made mode `0711`: a
program that holds a name can open what it names, and none can list
the directory.

The container in `sample/` is the recommended shape.  hypervm starts as
root so that each program can be confined.  The server itself touches
only the socket and the code directory.

## Protocol

[PROTOCOL.md](PROTOCOL.md) has the full contract.  The short form:

    POST code.py HTTP/1.1
    content-type: application/hyper-python
    content-length: 36
    stdin-length: 3
    hypercycle: {"caller": "x"}

    import sys; print(sys.stdin.read())hi

    HTTP/1.1 200 OK
    content-type: application/json
    content-length: 122

    {"exit": 0, "signal": 0, "timed_out": false, "cpu_limit": false,
     "stdout": "hi\n", "stderr": "", "truncated": false}

`POST` runs the body now.  `PUT -` stores it under its hash.  `GET
<hash>` runs what was stored.  `PUT <identity>` binds a name to it.
`SEND <name>` delivers a message to a live run's mailbox, or runs what
an identity is bound to.  `accept: text/plain` selects streaming mode
instead of JSON.

The request line is the HTTP form.  Leave it off and the request is a
message whose headers say what it is: `to: <name>` is a `SEND` (or a
`GET`, of a hash or with `reply: wait`), `store: -` a `PUT`, and a
message to the node with code in its body a `POST`, named by `name:`.
Replies are messages too, `status:` first, `to:` the sender.  The
protocol is the message; HTTP is one way to carry it (DESIGN.md
section 12).

`curl` works:

    curl --data-binary @prog.py -H 'content-type: application/hyper-python' http://127.0.0.1:6666/prog.py

## Security boundary

The node enforces, for each program:

- CPU, memory, file-size, process and wall-clock limits.
- An unprivileged uid.
- Code paths and VM names confined to their directories.
- A cap on concurrent programs and on returned output.
- A timeout on slow clients.

With `-j jail/nsjail.cfg` on Linux, the node also runs each program in
[nsjail](jail/README.md): no network, a read-only system, an empty
`/tmp`, no other processes, uid nobody, and a seccomp policy.  Use this
for code you do not trust.  `sample/Dockerfile` builds nsjail in and
turns it on.

The node does not do **authentication, authorization, or accounting.**
Anyone who can reach the socket can run code.  Put the node on a
private network or a Unix socket.  Let the framework decide who may
send what.  The `hypercycle` header passes through to the program
untouched; it is the framework's envelope.

Without `-j`, programs share the host's filesystem and network, and can
see each other; without `-j` or `-u`, they are the node's own user and
can list `CODEDIR`, so the names and budgets of PROTOCOL.md are
advisory.  For hostile multi-tenant use beyond what nsjail gives, run
one node per tenant, or wrap the node in gVisor, Firecracker, or
whatever is current.

A program that reaches the node's socket from inside reaches hypervm,
not whatever framework stands in front of it: no gate and no price.
What bounds it is the budget it inherited.

## VMs

A VM is an executable `hyper-<name>` in `VMDIR`.  It takes a code file
as its first argument and runs it.  It leaves stdin and stdout alone.
`--hyper <json>` follows the file.  Add a language by adding one
executable; vmexec does not care what it is.

- `hyper-python` — the MVP language.  Twenty lines: exec `python3` on
  the file.  All limits live in vmexec, not here.
- `hyper-rust` — **native Rust, walled.**  Compiles the source with
  `rustc`, once per source, caches the binary by the source's hash,
  and runs it at full speed.  The wall is the type checker's: the
  program is compiled with no `std`, with `unsafe` forbidden in every
  form (`unsafe` blocks and functions, calls into `extern` blocks,
  inline and global assembly, `#[no_mangle]`, and no `allow` can undo
  it), against a sysroot that holds only `core`, `alloc` and the
  runtime in [`rust/hypervm.rs`](rust/hypervm.rs).  So the program
  can compute and allocate, and can touch the world only through what
  that runtime exports: stdin, stdout, stderr, its arguments, its
  environment, exit.  A program is an ordinary `fn main()`:

  ```rust
  extern crate alloc;                               // Vec, String, Box
  use hypervm::{println, read_to_string, env};
  fn main() {
      let input = read_to_string();
      println!("{} bytes, I am {}", input.len(), env("HYPERVM_SELF").unwrap_or(""));
  }
  ```

  `panic!` is exit 101 with the message.  The compile is inside the
  request's budget, so a node that compiles Rust needs limits that let
  `rustc` run (the smoke test uses `-t 120 -c 120 -m 4096 -p 64`); a
  cached program needs only its own.  Compile errors reach the client
  as exit 1 and `rustc`'s diagnostics, with the right line numbers.
  Single files; no crates.  The kernel's sandbox stays as the backstop
  for `rustc`'s own bugs, since it runs on the stranger's source.
  Needs `rustc` on the PATH (and in the jail's `/usr`).
- `hyper-wasm` — **metered.**  Runs a `.wasm` binary or `.wat` text
  with a WASI `_start` under [wasmtime](https://wasmtime.dev), with the
  run's budget turned into what the runtime enforces exactly: `cpu`
  seconds become *fuel*, 10^9 units a second by convention, a count of
  instructions the runtime charges as the program runs, deterministic,
  the same on any machine; `mem` is the most the program's memory may
  grow to.  Running out of either is a trap: exit 134 and the reason on
  stderr.  The program gets stdin, stdout, `--hyper` in its argv, the
  `HYPERVM_*` variables and the store at `/names`.  It cannot reach the
  node's socket (WASI has no Unix sockets), so a wasm program is a leaf
  of a tree of runs until this VM offers `send` and `run` as host
  functions; and this version does not report the fuel used, which
  needs wasmtime's C API rather than its command line.  Needs
  `wasmtime` on the PATH (and in the jail's `/usr`).

Python is where the node's own code and the AI libraries live; Rust is
native performance with safety where it matters; WebAssembly is the
language of code that travels, where a budget stops being a kernel
matter: fuel is gas without the price list, and a receipt that names
fuel names a cost a third party can check by replay.  NOTES.md
"Languages" says why the split is by whether the code travels, not by
language.

The VMs share a cache, `CODEDIR/.cache`, the VM user's: compiled Rust
binaries by source hash, wasmtime's compiled modules.  It is shared
between runs, so it is also a channel between them; a node that must
keep tenants apart from each other is one node per tenant.

## Tests

| Command           | Needs                         | What it checks |
|-------------------|-------------------------------|----------------|
| `make test`       | python3; rustc for 11 cases, wasmtime for 4 | 77 deterministic cases: both reply modes, the message form, stdin, exit and stderr reporting, storing by hash, identities, names and mailboxes (a program that runs, names and messages children; two receivers on one name), choice across names, a rendezvous, an actor answering a call, a barrier, budgets that divide, every limit, the connection cap, request validation; with rustc a program compiled, cached and rerun without compiling, a compile error on the right line, the wall holding against six ways out, and a panic; with wasmtime a metered program, fuel running out, memory growth refused. |
| `make test-agent` | a model (`OPENAI_BASE_URL` or `ANTHROPIC_API_KEY`) | A real model writes programs for four tasks with known answers; the node runs them; the test checks the answers.  A fifth task must either be stopped by the node or come out right.  Reports whether the retry loop fired. |
| `make test-jail`  | Linux, nsjail                 | A jailed program cannot read host files, open a socket, see other processes, or write outside `/tmp`, and is still killed at the limits. |

`make test` and `make test-agent` pass on Linux and macOS.  Models are
not deterministic; a `test-agent` failure means "look", not "broken".

## Status

Paused on 8 December 2026, at a clean stopping point.  NOTES.md "Where
this stopped" says what is verified, what is not, and what comes next,
in order, for whoever picks it up.

What works, verified by `make test` on Linux (as root with programs as
`nobody`, and as one unprivileged user) and on macOS: the node, the
three VMs, names and mailboxes, budgets, the Python runtime library
and the Rust runtime.  A small team can run this behind an agent
framework and let models ship code to it; shown to work with a local
qwen2.5-coder:7b writing the programs (NOTES.md).

Not yet verified, because it needs a Linux machine with nsjail or
Docker: the jail (`make test-jail`), `sample/Dockerfile`, and `-g`.
The jail's seccomp policy was tuned against `python3`; `rustc` with
its linker and wasmtime with its JIT will want syscalls it does not
list yet.

Known gaps:

1. `RLIMIT_AS` is skipped on macOS; it breaks dyld.  CPU and wall-clock
   limits still apply.  Use the Linux container for memory limits.
2. Without `-j -g`, memory and processes divide by accounting only:
   `RLIMIT_AS` is per process and `RLIMIT_NPROC` per user.  The budget
   a child is granted bounds what it may give on, not what the kernel
   lets it use.  CPU and wall clock are enforced per run.
3. JSON mode buffers output to the end.  Use streaming mode to watch a
   long-running program.
4. One process per connection.  Fine to a few hundred concurrent
   programs; not a design for thousands.
5. The Gramine/SGX Makefile targets are carried over and untested.

## History

This was the "VM" component of HyperCycle's node software.  It was
extracted from `hypercycle-development/VM` (its history is in this
repo's log) and finished as a standalone tool.  NOTES.md says what it
was meant to grow into and why it stopped.  `archive/` holds material
from that time.

[hypervm-manager](https://github.com/gcolvin/hypervm-manager) is a
HyperCycle node manager built on this: authentication, payment and
receipts in front of the VM.  It uses `client/hypervm.py`; hypervm does
not depend on it.

[DESIGN.md](DESIGN.md) is the proposed next step: hypervm read as the
rho calculus, and the three small changes that make it the calculus
rather than one rule of it.  Nothing in it is built yet.
