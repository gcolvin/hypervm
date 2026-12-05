# State of the original code, 1 November 2026

The summary written at the start of the wrap-up, before any changes: what was
in `hypercycle-development/VM` and `node-manager`, and the system hypervm was
meant to be part of.  Kept as a record of the starting point; NOTES.md is the
maintained version of this material.

---

I'll pull the local files and research HyperCycle/TODA·IP on the web in parallel, then write up the summary. First I need access to that folder.

Good — the repo is small and mostly documentation plus a C runtime. Reading the docs first.

Now the node-manager side (the thing the hypervm was supposed to hook into) and your BBEdit scratchpads, which may hold notes.

Interesting — the installed node_controller has a `hypervm_loop.py` and `hypervm_service.py`, which is the other end of the hookup. Let me read those plus the TODA micropay driver.

Local picture is clear. Now the web side — HyperCycle, TODA/IP, and what was ever said publicly about a HyperVM.

Here's the picture, from the files first and then the web.

## What's actually in `hypercycle-development/`

Two checkouts of `hypercycle-development` GitHub repos, plus BBEdit project files (the VM scratchpad holds only your string-algebra note, nothing about the project).

**`VM/`** — repo `hypercycle-development/VM`, on branch `feat/hyper_vm`. Your commits run July 2024 → June 2025, and there's a new local commit from this afternoon ("month's of little fixes") that isn't on `origin` yet. Three parts:

- `hypervm/` — the thing itself. About 700 lines of C:
  - `hypervm.c`: accept loop, fork per connection, `dup2` the socket onto stdin/stdout, `execv` a handler. That's it; it's deliberately an inetd.
  - `vmexec.c`: the handler. Parses a minimal HTTP request — `POST`/`PUT`/`GET <code-path>`, a `hypercycle: <json>` header, `content-type: application/hyper-<vm>`, `content-length` — copies the body to a (POST: unlinked) code file, answers `202 Accepted`, then `execv`s the named VM with `--hyper <json>` appended. PUT stores code for a later GET.
  - `vmutils.c/.h`: careful byte-at-a-time line reader, bounded copy, local/inet bind. Solid.
  - `vmclient.c`: test client that sends a message file then streams stdin→socket and socket→stdout.
  - `hyper-python.c`: execs `python3` on the file (pylint hook commented out). Works.
  - `hyper-rust.c`: rustc-then-run. **Doesn't compile** — `wstatus` is undefined, braces are unbalanced in the second spawn block, and the Makefile never builds it. Your own confession comment at the bottom says Copilot ported it and never dealt with the temp files properly.
  - `neurodes/`: two Python sketches (relay client, HTTP utils) that are pseudocode — `sscanf`, `while request = ...`, `return` at module level. Intent is clear (a relay that reads HTTP messages, optionally `eval`s a Python snippet carried in the `hypercycle` header, forwards, and relays the response), but nothing runs.
  - Gramine manifest template and `SGX=0/1` make targets; `security-layers.md` (your Copilot dialogue, 7 layers: host → KVM → guest → Docker → Gramine → SGX → app) and `design-summary.md` (an 8-layer version adding NsJail — reads as generated boilerplate; every layer "is configured to use a secure boot process").
  - Makefile hardcodes python3.10 paths for Linux and 3.11 for macOS; `.o` files, `.DS_Store`, `__pycache__` are untracked.
- `ethereum/` — a trimmed fork of `execution-specs` (Shanghai), with `evm.py` running bytecode in a child process over a pipe. Presumably the "other VM" placeholder; it isn't wired to `hypervm` at all.
- `README.md` at top: two lines.

**`node-manager/`** — repo `hypercycle-development/node-manager`, last upstream commit Jan 2025 (Barry Rowe). This is the other end of the hookup. It has a `/hypervm` POST route marked "hacked in for experimentation", a `HyperVMService` stub (version `0.0.1`, cost always zero, `process_request` returns an empty result), a `HyperVMLoop` that sleeps, and `hypervm_enabled = False` in config. There's also a `toda_micropay.py` payment driver whose actual TODA twin/binder verification is commented out. So both sides have a socket for the hookup, but no wire between them was ever completed.

**Bottom line on state:** Python hello-world over a socket works, locally and (per the README) under `gramine-direct`. Everything beyond that — the Rust VM, the relay/neurodes layer, the `hypercycle:` envelope semantics, the node-manager integration, cost accounting, SGX attestation — is sketched, not built.

## The system it was meant to be part of

HyperCycle was founded in October 2022 following discussions between CEO Toufi Saliba and Ben Goertzel of SingularityNET. The pitch is a "Layer 0++" architecture for fast, cheap on-chain execution of microservices, built from three things: the TODA/IP ledgerless protocol, SingularityNET's Proof of Reputation, and (originally) Cardano's EUTxO/Hydra. The Cardano piece faded; the money side became HyPC on Ethereum, with node licences, HyperShare as a "marriage certificate" between HyPC and a licence, and HyperPG pools lending HyPC to licence/hardware owners.

**TODA/IP** (Saliba and Dann Toliver) is the part that's intellectually real. Each asset carries its own ledger and shares it only with the counterparty during a transaction. The data structure is in Coward & Toliver's "Simple Rigs Hold Fast": rigs are made of twists, where a twist holds hashes of its previous twist (forming a line), its tether twist (relating lines), and a rigging trie of key-value pairs. The open-source `TODAQopen/toda` library implements twists, lines, tethers, and capability objects. That's what `toda_micropay.py` was going to verify against — a node's "binder" of received twists.

**A node**, per the current developer guide, is a Linux machine running a Node Manager, one licence (ANFE/Node Factory), and one or more AIMs — AI Machines, which are self-contained services packaged as Docker containers exposing HTTP endpoints and declaring pricing. The Node Manager is the only component that handles payments and authorization; AIMs never touch money. Saliba described nodes as containing a virtual machine, transaction machine, and AI machine — and that's exactly the `{"aim", "tm", "vm"}` triple in the node-manager's `notes.py`.

**Where hypervm fits:** it's the "VM" slot. AIMs are pre-packaged containers you *call*; the HyperVM was the piece that would let a requester *ship code* — Python, Rust, EVM bytecode, whatever — to a node, run it in an enclave, pay for it in HyPC/TODA micropayments through the Node Manager, and stream results back over the same socket. The `hypercycle:` JSON header was going to carry the transaction/routing envelope (your test files show `src`/`dst` and `from`/`to`), and "neurodes" were relay nodes that could pre- and post-process messages in flight. The defense-in-depth stack was the answer to "how do you run strangers' code on strangers' hardware."

**Why it was abandoned:** in November 2024 HyperCycle forked. The TODA team keeps H2 (HyperCycle.HyperCycle), which allows closed-source components on an open network, uses crypto only for onboarding node factories, and pursues B2B licensing and royalties; the SingularityNET side takes H.M. (MetaCycle), fully open source and pro-crypto. That lines up with your commits thinning out in early 2025 and the node-manager upstream going quiet the same January. Since then: headquarters moved to Abu Dhabi, a 2026 developer guide that describes only the Node Manager + Docker AIM model (no code-shipping VM), and HYPC trading around half a cent in October 2026 versus roughly $0.40 in mid-2024. The code-shipping VM doesn't appear in anything they publish now.

One hazard worth knowing: "HyperVM" is a heavily overloaded name — it's Avalanche's `hypersdk` runtime and an old LxCenter OpenVZ/Xen panel. Nothing about the HyperCycle one is public.

## What a clean wrapping-off would need

Not asked for, but since it bears on scope: (1) make `hyper-rust.c` compile or drop it; (2) make the Makefile find Python instead of hardcoding versions; (3) decide whether `neurodes/` and `ethereum/` are in or out; (4) write the `hypercycle:` header down as a one-page spec, since right now it's defined by `sscanf` calls; (5) either rewrite `design-summary.md` or delete it; (6) a `.gitignore`. And your local commit should go somewhere — pushing to `feat/hyper_vm` is fine since it's your branch, but a fresh branch keeps the upstream one untouched if you'd rather not disturb it.

Want this as a doc you can keep alongside the repo, and shall I start on the wrap-off list?

Sources:
- [Introducing HyperCycle: A Layer 0++ Blockchain Architecture](https://medium.com/hypercycle/introducing-hypercycle-a-layer-0-blockchain-architecture-optimised-for-scalable-ai-microservices-15c2d16b2fef)
- [Introducing HyperCycle: SingularityNET's Ledgerless Cardano Sidechain](https://medium.com/singularitynet/introducing-hypercycle-singularitynets-radically-scalable-ledgerless-cardano-sidechain-3abbb24ff880)
- [HyperCycle — The Journey to a Fully AI-Capable Blockchain (Goertzel)](https://medium.com/singularitynet/hypercycle-the-journey-to-a-fully-ai-capable-blockchain-9d2b7431cfa1)
- [HyperCycle Developer Build Guide](https://hypercycle-cbno.gitbook.io/hypercycle-developer-build-guide)
- [Conversation with Dr. Robert Moir, CSO HyperCycle](https://defillama.com/research/interview/conversation-dr-robert-moir-chief-science-officer-hypercycle)
- [HyperCycle Forks (H2 / H.M.)](https://www.bitget.cloud/news/detail/12560604341161)
- [Simple Rigs Hold Fast — Coward & Toliver](https://arxiv.org/pdf/2208.13617.pdf)
- [TODAQopen/toda](https://github.com/TODAQopen/toda)
- [HyperShare explainer](https://dataconomy.com/2024/06/04/understanding-hypercycles-automated-smart-contract-feature-hypershare)
- [Introducing HyperPG Pools](https://medium.com/hypercycle/introducing-hyperpg-pools-b456fa54fa1f)
- [347k nodes claim (Cointelegraph via TradingView)](https://ru.tradingview.com/news/cointelegraph%3Ae1515ce32094b%3A0-370k-nodes-on-hypercycle-could-combat-agi-threat-to-humanity)
- [HyperCycle HQ to Abu Dhabi](https://gulfnews.com/business/corporate-news/hyper-cycle-global-moves-headquarters-to-abu-dhabi-boosting-ai-innovation-1.500271014)
