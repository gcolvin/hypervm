# Notes for whoever picks this up

## What this was

HyperCycle (2022–) set out to build a peer-to-peer network of nodes that
run and pay for each other's AI services.  A node was to contain three
machines: an AI machine (AIM: a Docker container exposing HTTP endpoints),
a transaction machine (payments, over the TODA/IP ledgerless protocol),
and a virtual machine.  This repo is the virtual machine.

Marketing used "HyperVM" for all sorts of things.  The technical niche
was narrower and had two parts:

1. **Running untrusted code shipped to a node.**  AIMs are pre-packaged
   containers you *call*; the VM was for code a requester *sends*, in any
   language a node supports, run with the connection as its stdio and
   results streamed back on the same socket.  That part works; it is the
   program in this repo.

2. **Composition, at every level.**  VMs were to be composed into nodes,
   and nodes into the network, under one model of parallel communication
   and computation: the rho calculus (Greg Meredith's work, also under the
   SingularityNET umbrella), with TODA files carrying executable code as
   the packets.  The same calculus was to describe a VM talking to a VM
   inside a node and a node talking to a node across the network -- that
   is what makes it a calculus rather than a wiring diagram.  In those
   terms a socket is a channel, a process is a process, and a TODA file
   containing code is a quoted process that can be sent on a channel and
   unquoted into execution on the far side, whether the far side is the
   next process over or another machine.  `archive/neurodes` is where
   this started: a relay that reads a message, transforms it with code
   carried in the message, and forwards it -- the inter-node half of the
   picture.  It never got past pseudocode.  It stays in the archive
   until the communication design exists; whatever of it proves useful
   will be rewritten in C, like everything else that runs on the node
   (decided 6 December 2026).

Part 2 needed decisions that only the network's designers could make
(address space, packet format, resource accounting, composition
semantics) and the network was never specified, so the runtime for it
could not be either.  Part 1 was always buildable alone.  The wrap-up in
November 2026 made it build, run, and test cleanly; the MVP work in
December added what a node needs to be pointed at by an agent framework:
limits, timeouts, a JSON result, a connection cap, a Python client and a
sample agent loop (README "Security boundary" and "Status").

On 5 December 2026 the MVP was exercised for real: `sample/llm_agent.py`
with a local qwen2.5-coder:7b under Ollama, against a node on a Mac.
Given "stdin has one 'name count' pair per line; print the names in
descending order of count", the model wrote a program that used `stdin`
without importing `sys`, the node returned the NameError, the agent fed
it back, and the model's second program ran correctly.  Nothing in that
exchange was scripted.  That is the bar the MVP was set at.

## Languages

Three, settled in December 2026, and the split is not by language but
by whether the code travels:

- **Python is the node's language.**  The manager, the AIMs, the
  agents that drive a node: trusted code on a machine you run, behind
  the gate and the price, where the AI and math libraries already are.
  `hyper-python` is for that case, programs your own agents send to
  your own node.  The libraries do not travel; they sit in services at
  a name, and quotes call them.
- **Rust is native, for performance with safety where it matters.**
  `hyper-rust` compiles a source file with rustc once, caches the
  binary by the source's hash, and runs it at full speed, inside a
  wall the type checker holds: no std, no unsafe in any form, and the
  runtime in `rust/hypervm.rs` as the only door.  That is WASI's
  capability model natively, enforced at compile time, with no fuel
  but at full speed.  The compile is inside the request's budget, so a
  node that compiles Rust is configured to let rustc run.  The kernel's
  sandbox stays as the backstop for rustc's own bugs.  Single files;
  no crates.
- **WebAssembly is the quote's language.**  The code that moves
  between nodes: content-addressed, deterministic, metered by fuel,
  safe by construction, written in whatever compiles to it, Rust and
  Python included.  `hyper-wasm` is the metered path, and the first
  VM where the bytes alone carry both the behavior and the cost.
  "On the portable language" below has what is still open.

Adding a language is adding one `hyper-<name>` executable; `vmexec` does
not care what it is.

## From here to a node manager

`client/hypervm.py` is the piece a node manager imports.  The old node
manager (below) owned authentication, balances and routing and was going
to hand code to the VM; with the client module, that hand-off is
`HyperVM(...).run(code, stdin, hypercycle=envelope)` and a `Result` back.
The `hypercycle` header is where the manager's envelope rides.
`hypervm-manager` (at the end of this file) does exactly this.

## The other half: node-manager

`hypercycle-development/node-manager` (Python, last upstream commit
`70b0c902`, January 2025) is the HyperCycle node daemon.  It has the
stubs this was meant to plug into:

- `controller_serve.py`: a `/vm` POST route that cannot run (it calls a
  method that does not exist).  The working copy on the Mac also has an
  uncommitted `/hypervm` route "hacked in for experimentation"; that
  file imports a module that does not exist and cannot start either.
- `services/hypervm_service.py`: returns version `0.0.1`, cost zero, and
  an empty result.
- `loops/hypervm_loop.py`: a loop that sleeps.
- `config.py`: `hypervm_enabled = False`.
- `drivers/toda_micropay.py`: the TODA payment driver, with the actual
  twin/binder verification commented out (it imported a `trivialapi.toda`
  module that isn't in the repo).

The wire between the two was never built upstream.  `hypervm-manager`
builds it: the node manager owns authentication and payment and
`vmexec` just runs what it's handed; the `hypercycle` header carries the
node manager's envelope.

## Security posture, then and now

The original plan was defense in depth around the VM: host OS → KVM →
guest OS → Docker → (NsJail) → Gramine libOS → SGX enclave → application
(`archive/security-layers.md`).  That was reasonable in 2023 for running
strangers' code on strangers' licensed hardware.  Two things changed:
the retail-operator network that needed it didn't materialize, and
sandboxing untrusted code is now routine (gVisor, Firecracker, WASM
runtimes, every cloud's function service).  Pick whichever is current
and wrap the whole server in it; the Gramine/SGX targets in the Makefile
are left in but unexercised.

What the server itself does now: confines VM names and code paths,
limits each program's CPU, memory, files, processes and wall-clock time,
runs it as an unprivileged user, caps concurrent programs and returned
output, and times out slow clients.  What it doesn't do: authenticate
anyone, or isolate programs from each other beyond a uid.  README
"Security boundary" says where that line is and why.

## Why the HTTP framing

It was the cheapest thing that worked with tools already on hand
(`curl`, Python's `http.client`, a C `sscanf`).  It was understood to be
a placeholder for TODA-file packets.  Since 8 December 2026 the request
line is optional and a reply is a message (PROTOCOL.md "The message
form", DESIGN.md section 12): HTTP is one carrier of the message, and
`vmexec.c`'s `parse_request` is still the only place that knows it.

## Where things are

- This repo: `~/hypervm`, split from `hypercycle-development/VM`
  (`git subtree split --prefix=hypervm`); all 100-odd original commits
  are in the log.
- `hypercycle-development/VM`: the original, with the `feat/hyper_vm`
  branch, an `ethereum/` directory (a trimmed fork of execution-specs
  with `evm.py` running bytecode in a child process; presumably a
  placeholder for an EVM VM, never wired in), and a `hypervm-history`
  branch that is the split point.
- `hypercycle-development/node-manager`: as above.
- Upstream: `github.com/hypercycle-development/{VM,node-manager}`.
  The VM repo's `origin/feat/hyper_vm` is one commit behind the local
  branch as of the split.

## On the portable language

The EVM minus its chain opcodes is a candidate.  About forty opcodes
exist to touch a chain: the block fields, BALANCE, CALLER, SLOAD/SSTORE
and the transient pair, LOG, CALL and its kin, CREATE, SELFDESTRUCT.
Without them the EVM is a stack machine: arithmetic at 256 bits (or 64
with EVM64), memory, calldata in, RETURN/REVERT out, and EIP-7979's
subroutines.  About a hundred opcodes, sixty-four of them
PUSH/DUP/SWAP.  The EIP-7979 RISC-V experiment
(`ethereum/EIPs/assets/eip-7979/riscv`) already implements exactly that
subset, with validation and translators to a register IR, to native
code, and to LLVM.

For it: validation gives the safety guarantees up front; gas gives
deterministic metering, which a node that issues computation receipts
wants; the compilers exist.  Against: it is a 256-bit word machine for
reasons unrelated to portable compute, and without the chain opcodes
existing contracts do not run, so the toolchain carries over but not
the ecosystem.

WASM is the other candidate: built for portable compute, a much larger
surface to restrict, and no metering without instrumentation.

December 2026: the instrumentation exists in the runtimes already.
wasmtime's *fuel* (Wasmer calls it metering) charges a counter per
basic block as the program runs and traps when it is gone:
deterministic, the same count for the same program and input on any
machine, which is gas without the price list.  `hyper-wasm` turns the
budget's CPU seconds into fuel and its memory into the most the
program's linear memory may grow to; both are enforced exactly and
need nothing from the kernel.  What it does not yet do: report the
fuel used (the C API can, the command line cannot), which is what a
receipt that a third party can check by replay would carry; and give
a wasm program names, since WASI has no sockets, which would be host
functions in this VM.  CPython builds for WASI, so a metered Python
is possible too, slowly.

Still undecided between this and the EVM subset, but less so: the
metering question is answered.

## The node manager: hypervm-manager

The plan agreed on 5 December 2026 was carried out on 6 December, in a
repository of its own, `hypervm-manager`, so that hypervm stays a small
tool with no dependencies.  The manager depends on hypervm (it carries
a copy of `client/hypervm.py`); not the other way round.  The plan, and
what came of each step:

1. **COMPAT.md** -- the contract a drop-in must meet, derived from the
   old code at commit `70b0c902` and checked against the three public
   clients.  Thirteen public routes, not the seven counted here before
   (that count came from the uncommitted working copy); twenty-two
   defects found in the old code.
2. **A reference AIM** -- a manifest, cost queries, results.  One file.
3. **The manager** -- the public API, receipts, a null driver, SQLite.
   Its tests are COMPAT.md made executable; the unmodified
   `pyhypercycle-aim` client passes against it.
4. **`/vm` through hypervm** -- with a receipt over the `Result`, a new
   format (COMPAT.md 15).
5. **Admin API and UI** -- every old path answers; the old admin UI was
   run against it and works.
6. **Loops and payments** -- AIM health, gossip, the monitor log,
   passive receipts and merklizer posting are real; the rest are named
   stubs.  The driver interface is documented (DRIVERS.md).
7. **Docker and the jail** -- Dockerfiles and a compose file, written
   and not yet run; this still needs a machine with Docker.

Found on the way and fixed here: vmexec created the code directory and
file with a 077 umask, so a node started as root (the container case)
could not run anything.  `make test` as root now passes.

The manager is capped in this form as of 6 December 2026.

## Where this stopped

8 December 2026.  Unpaid work, wrapped cleanly so it can be picked up
later, by me or by whoever the company sends.  Read in this order:
README (what it is and how to run it), PROTOCOL.md (the contract),
DESIGN.md (why it is shaped this way), this file (the history).

What exists and is verified, all by `make test`, 77 cases, on Linux as
root with programs as `nobody`, on Linux as one unprivileged user, and
on macOS:

- The node: `hypervm` and `vmexec`, POST/PUT/GET/SEND, names (hashes,
  self-names, identities), mailboxes, `from`, `self`, budgets that
  divide, the Result with `self`, `children` and `budget`.
- `hyper-python` with the runtime library (`client/hypervm.py`:
  `self`, `parent`, `run`, `spawn`, `send`, `receive`, and for the
  calculi `select`, `call`, `reply`; DESIGN.md Appendix B).
- `hyper-rust`: native, walled (no std, no unsafe, the runtime in
  `rust/hypervm.rs` as the only door), cached by source hash.
- `hyper-wasm`: metered (fuel from the budget, memory capped), cached
  compiled modules.
- hypervm-manager's 76 tests still pass against this node; it is
  capped and untouched.

What exists and is not verified, because it needs a Linux machine
with nsjail, Docker and cgroup v2, which there was not:

- The jail: `test/jail.sh` (eight cases, three of them new: `/node`,
  `/names`, a child through the jail), `jail/nsjail.cfg`, the mounts
  vmexec adds (`/names`, `/cache`, `/node`).  The seccomp policy was
  tuned against `python3`; expect `rustc`, `cc` and wasmtime's JIT to
  need syscalls it does not list.
- `sample/Dockerfile` and hypervm-manager's `docker-compose.yaml`.
- `-g`: the budget's memory and processes as nsjail cgroup limits.

What comes next, in order, when the work resumes:

1. **Raise the jail.**  A Linux box with nsjail: run `make test-jail`,
   fix the seccomp policy for the three VMs, build the container.  One
   day, most of it waiting for builds.
2. **The cgroup tree in vmexec** (DESIGN.md 6.3, section 11 item 3):
   a cgroup per run with its own processes in a leaf and its children
   beside the leaf, limits on the run's cgroup, `cpu.stat` polled and
   `cgroup.kill` at the grant.  Replaces `-g`.  100 to 150 lines; the
   same box as item 1.
3. **`hyper-wasm`, the two missing pieces:** report fuel used (the C
   API, `libwasmtime`, not the command line), which is what a receipt
   a third party can check by replay would carry; and `send`, `run`,
   `receive` as host functions, so a wasm program is not a leaf.
4. **`hyper-rust`, the same door:** `send`, `run`, `receive` in
   `rust/hypervm.rs`, over the node's socket, inside the runtime where
   unsafe is allowed.
5. **A metered Python:** `python.wasm` under `hyper-wasm`, precompiled
   into the cache.  Twenty lines and a download.
6. **The directory carrier** (DESIGN.md section 12): the node's own
   inbox, a mailbox that `hypervm` watches, with the reply delivered to
   `from`'s mailbox instead of a connection.  The proof that the
   protocol is the message and HTTP only carries it.  Then node names
   as keys, which is a design question before it is code.
7. **The manager**, if it is ever uncapped: take the new client, pass a
   `budget`, put fuel in the receipt.

What was decided and should not be relitigated without reading
DESIGN.md first: names are quotes or addresses, never both; a run's
lifetime is its budget; `POST` keeps nothing; a mailbox is a directory;
the envelope passes through untouched; the node is below both the rho
and the actor readings; the protocol is the message, and HTTP is a
carrier of it (section 12).

## Next: the calculus

Part 2 is live again, from the VM side.  DESIGN.md (6 December 2026)
reads hypervm as it stands in rho terms -- it is the comm rule, made
to run, and nothing else -- and says what makes it the calculus rather
than one rule of it: names that are quotes, names a program can use
from inside, and budgets that divide; and reads the same design
against the Actor model, which it serves with the same primitives.
Built on 7 December 2026: about 400 lines of C, 200 of Python, 22 new
smoke tests; PROTOCOL.md is the contract, DESIGN.md section 11 lists
what the code taught.  The manager is not involved; its `/vm` still
works unchanged against the new node.

Possible, not scheduled: a `bench/` script that times a trivial program
under each configuration (bare, limits, nsjail, container; JSON and
streaming; Python and Rust) and at N concurrent requests, producing a
table labeled with the machine it ran on.
