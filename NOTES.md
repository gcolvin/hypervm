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
   picture.  It never got past pseudocode.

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

Python is the MVP language because that is where AI components live.
Follow-on languages are hard to predict, but two directions are clear:

- **Rust** for high-stakes, high-performance work.  `hyper-rust` is a
  proof of concept and stays one until the compile step is sandboxed:
  `rustc` on hostile source can run build scripts and proc macros.
- **A carefully restricted, sandboxed language for truly portable code.**
  This is the TODA-file-as-packet idea from part 2 in its smallest form:
  code that any node can run with no trust in the sender beyond the
  packet's own provenance.  Nothing has been built; two candidates are
  weighed under "On the portable language" below.

Adding a language is adding one `hyper-<name>` executable; `vmexec` does
not care what it is.

## From here to a node manager

`client/hypervm.py` is the piece a node-manager rewrite would import.  The
old node manager (below) owned authentication, balances and routing and
was going to hand code to the VM; with the client module, that hand-off is
`HyperVM(...).run(code, stdin, hypercycle=envelope)` and a `Result` back.
The `hypercycle` header is where the manager's envelope rides.

## The other half: node-manager

`hypercycle-development/node-manager` (Python, last upstream commit
January 2025) is the HyperCycle node daemon.  It has the stubs this was
meant to plug into:

- `controller_serve.py`: a `/hypervm` POST route marked "hacked in for
  experimentation" that calls `HyperVMService.process_request`.
- `services/hypervm_service.py`: returns version `0.0.1`, cost zero, and
  an empty result.
- `loops/hypervm_loop.py`: a loop that sleeps.
- `config.py`: `hypervm_enabled = False`.
- `drivers/toda_micropay.py`: the TODA payment driver, with the actual
  twin/binder verification commented out (it imported a `trivialapi.toda`
  module that isn't in the repo).

The wire between the two was never built.  If it is, the node manager
owns authentication and payment and `vmexec` just runs what it's handed;
the `hypercycle` header is the obvious place to carry the node manager's
decision.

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
a placeholder for TODA-file packets.  If you replace it, `vmexec.c`'s
`parse_request` is the only place that knows about it.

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

Undecided.  Decide when the direction is live.

## Next: a node manager

The plan agreed on 5 December 2026, in order.  Each step ends with
something to run and judge.  The manager is a drop-in replacement for
the old node manager, as far as possible, built on `client/hypervm.py`.

1. **COMPAT.md** -- the contract a drop-in must meet: the seven public
   routes with the signature-and-nonce scheme; the AIM interface
   (`manifest.json`, the cost-then-call pattern, the headers passed in);
   the computation receipt (hashes and signature, byte for byte).
   Derived from the old code; no running old node exists to check
   against.  This step produces only a document, and it is the one to
   read most carefully.
2. **A reference AIM** -- the smallest container that serves a manifest,
   answers `cost_only`, and returns a result.  The old project never
   provided one.
3. **`hypervm-manager`, a new repo** -- the public API with `/aim` only,
   receipts included, tested against step 2.  The tests are COMPAT.md
   made executable.
4. **`/vm` through hypervm** -- via the client module, with a receipt
   over the `Result`: a new format, marked as new in COMPAT.md.
5. **Admin API and UI** -- every old path answers; what the UI needs is
   real; the rest returns "not configured", listed in a table in
   COMPAT.md.  The old UI works against it.
6. **Loops and payments** -- AIM health and node gossip real, the rest
   stubs with the right names; the payment driver interface documented
   with a `null` driver, written so a driver can be built from the doc.
7. **Docker and the jail** -- on any machine with Docker.  Independent
   of the rest.

Possible, not scheduled: a `bench/` script that times a trivial program
under each configuration (bare, limits, nsjail, container; JSON and
streaming; Python and Rust) and at N concurrent requests, producing a
table labeled with the machine it ran on.
