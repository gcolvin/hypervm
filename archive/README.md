# archive

Material from the original HyperCycle project that is not part of the
working inetd-for-code, kept for reference.  Nothing here is built or tested.

- `neurodes/` — sketch of a relay process (a "neurode") that would read
  HTTP-style messages, optionally transform them with a Python expression
  carried in the `hypercycle` header, forward them, and relay the reply.
  Pseudocode, never run.  This is where composing nodes out of VMs was
  headed; see NOTES.md.
- `security-layers.md` — Copilot summary of the defense-in-depth stack the
  project assumed (host → KVM → guest → Docker → Gramine → SGX → app).
- `design-summary.md` — an 8-layer expansion of the same list.  Generated
  boilerplate; kept only because it was in the repo.
- `original-state-2026-11-01.md` — the inventory of the original repos and
  the HyperCycle/TODA background, as written the day the wrap-up began.
