# DESIGN.md: hypervm as the rho calculus

Status: proposed 6 December 2026; built 7 December 2026 (sections 4,
5 and 6, with the departures listed in section 11).  PROTOCOL.md is
the contract for what exists; this file keeps the reasoning.

## 1. What this is

hypervm is the comm rule of the rho calculus, made to run:
`for(y <- x){ P } | x!(Q) → P{@Q/y}` with `P = *y`.  A request arrives
on the node's name; the program it carries runs.  The parallel rule is
the fork, and the congruence laws hold by construction (2.1).
Everything else in hypervm is framing for the comm rule or walls
around it.

This file says what it takes for hypervm to be the calculus rather than
one rule of it.  Three changes, in order, each small:

1. **Names that are quotes.**  A stored program is named by the hash
   of its bytes.
2. **Names in scope.**  A running program can send to the node and to
   another run, and receive on a name of its own.
3. **Budgets that divide.**  A run that starts another gives it part of
   its own budget, so the tree under a request lives inside what the
   request bought.

About 300 lines of C, 100 of Python, and some jail configuration.  Two
lines change in `hypervm.c`.  Nothing changes in the node manager.
Appendix A reads the same design against the Actor model, which draws
its line in a different place and asked for two small additions
(4.1 and `self` in 5.3).  The node serves both models with one set of
primitives: which one a program follows is a discipline of use, chosen
per name, and vmexec never knows (decision 11, "Both at once").

The notation is Rholang's: `x!(P)` sends the process `P` on the name
`x`; `for(y <- x){ Q }` receives on `x` and runs `Q` with `y` bound to
what arrived, as a name; `for(y <= x){ Q }` does so persistently;
`@P` is the process `P` quoted, as a name; `*y` is the name `y`
unquoted, running; `P | Q` runs both.  A name is a quoted process, so
code and data are the same stuff, and so is the address space.

## 2. The reading: hypervm as it stands

| rho                              | hypervm                                                    | fit     |
|----------------------------------|------------------------------------------------------------|---------|
| a name `x`                       | `ADDRESS`; a `code-path`; a `hyper-<vm>` tag               | loose: labels that point at a quote, not quotes |
| a quote `@P`                     | the code bytes; a file in `CODEDIR`; the stdin bytes too   | exact; one kind of quote per `hyper-<vm>` |
| drop `*y`                        | vmexec exec-ing `hyper-<vm> <code-file>`                   | exact   |
| send `x!(P)`                     | a connection to `ADDRESS` carrying a `POST`                | exact   |
| persistent send `x!!(P)`         | `PUT`: a quote bound to a name and kept                    | exact; `GET` is `for(y <- name){ *y }` against it |
| linear send                      | `POST`: run once, file deleted                             | exact   |
| persistent receive `for(y <= x)` | the accept loop on `ADDRESS`                               | exact; `-n` bounds the continuations |
| the comm rule                    | accept, read the request, exec                             | exact: this is hypervm |
| `P \| Q`                         | fork: one OS process per connection                        | exact at the node's level; nothing inside a program |
| the bound name `y`               | the program's own code file, stdin, stdout, stderr, `--hyper` | loose: three I/O names and an envelope |
| the program's sends              | stdout; in streaming mode the connection itself            | exact   |
| fresh names                      | `POST` names its file `<pid>-<basename>`                   | loose: the pid is the node's `new` |
| name equivalence                 | string equality on `code-path`                             | missing |
| scoping                          | the jail: no names but stdin, stdout, stderr and its code  | exact with `-j` |
| replication from inside          | a running program cannot cause another run                 | missing |

After sections 4 to 6 the loose and missing rows read: a stored
program's name is its quote's hash and a run's is fresh (4, 7); the
bound name is also the node and the self (5); equivalence is byte
equality (4); and replication is 5.8.

### 2.1 The other rules

The calculus has three reduction rules, two name-equivalence rules,
the congruence laws, and a substitution.  Against the node:

| Rule                           | Says                                                  | In hypervm |
|--------------------------------|-------------------------------------------------------|------------|
| COMM                           | `x₀ ≡ₙ x₁ ⇒ for(y <- x₀){ P } \| x₁!(Q) → P{@Q/y}`     | a request on the socket, and vmexec |
| substitution of a dropped name | `(*y){@Q/y} = Q`                                      | vmexec writes the body to a file and execs the interpreter on it; this is where `P = *y` comes from |
| substitution under a quote     | `(@P){@Q/y} = @(P{@Q/y})`: a received name can be plugged into a quote before it is sent on | not the node's.  A program builds a new program as text in its own language and sends that.  The node rewrites no terms; to it a quote is bytes |
| PAR                            | `P → P′ ⇒ P \| Q → P′ \| Q`                            | fork per connection, up to `-n`: one run never waits for another |
| EQUIV                          | reduce up to structural congruence                    | holds by construction, mostly (the next three rows) |
| `P \| 0 ≡ P`                   | a finished process leaves nothing                     | a `POST` deletes its file and a mailbox dies with its run.  A `PUT` leaves a quote, which is a persistent send, not `0` |
| `P \| Q ≡ Q \| P`, associativity | order of composition does not matter               | connections are independent of each other and of arrival order, modulo the cap and a shared budget |
| alpha-equivalence              | bound names can be renamed                            | the bound name of a `POST` is its `code-path`, used only as a basename; by hash there is no name to rename |
| quote-drop, `@*x ≡ₙ x`         | quoting a running name gives the name back            | a running program's `argv[1]` is the quote it was started from |
| name equivalence, `P ≡ Q ⇒ @P ≡ₙ @Q` | COMM's side condition uses it                   | string equality: the socket path, the file name.  Section 4 |

So: hypervm is COMM with its substitution, and PAR, with the
congruence laws holding by construction.  What it lacks is name
equivalence beyond strings.  Substitution under quotes is the
program's language's job, not the node's, which is consistent with the
VM running what it is handed.

## 3. What stays outside the calculus

The calculus has no cost, no address and no envelope.  Three things in
hypervm are outside it and stay there:

- **The limits** (`-t -c -m -f -p -o -r`): a budget on reduction, not
  part of the term.  The budgets of section 6 are limits.
- **The `hypercycle` envelope**: a quoted process the node carries
  without ever dropping it.  To, From, cost and provenance belong in
  it.  The one rule is that the node passes it through untouched; the
  mailbox of section 5 keeps that rule.
- **The wire framing**: header lines, a blank line, a body.  The
  calculus's message is just a process; the framing says where it
  starts and ends, and the HTTP request line in front of it is one
  carrier's prefix (section 12).

## 4. Names that are quotes

*Built.  PROTOCOL.md "Names" and "Methods".*

A name in the calculus carries its process: `*@P` is `P` because `@P`
is `P`, held still.  A hash does not carry anything; it is a
fingerprint, and it can be unquoted only where the bytes are.  So the
name that carries its meaning is the quote itself, and a hash is a
handle for a quote that both sides already hold.  hypervm uses the
handle for its store and nothing else.

- `PUT` stores the code under the SHA-256 of its bytes, 64 lower-case
  hex characters, and answers `202 Accepted` with a `location` header
  that holds the name.  The `code-path` of a `PUT` request is ignored;
  `-` by convention.  Two `PUT`s of the same bytes are one file.
- `GET <hash>` runs the stored code, as now.  `GET` of a hash the node
  does not hold is `404`; the client sends the bytes.  Nothing has lost
  its meaning: the sender has them.
- `POST` is unchanged: run once, file deleted.  Keeping is a cache
  question, not a calculus question, and `PUT` is the explicit answer
  to it.
- The hash is of the bytes alone.  The content type travels with every
  request, `GET` included, and says which unquote applies.  The same
  bytes under two VMs are two processes with one name, which is right:
  the name is of the quote, the VM is the choice of drop.
- Equality of names is equality of bytes.  The calculus's equality is
  structural (`P | Q` and `Q | P` are one name); that needs a canonical
  form, which is a normalizer per language, and for Python there is no
  useful one.  Nothing in hypervm depends on which.

A hash is 64 hex characters; a self-name (section 5) is 32.  The length
tells the two kinds of name apart.

### 4.1 Identities: mutable names

A hash names a quote and cannot change.  The Actor model (Appendix A)
needs the other kind of name: an identity that stays the same while
its behavior changes.  An **identity** is 32 hex characters, minted by
whoever creates it, like a self-name, so that holding it is the only
way to use it.  `CODEDIR/<identity>` is a symbolic link to a hash.

- `PUT <identity>` stores the body under its hash and binds the
  identity to it, by atomic rename over the link.  Rebinding is
  *become*.  `PUT -` stores without binding.
- `GET <identity>` runs what the identity is bound to now.
- `SEND <identity>` runs what it is bound to with the message as stdin,
  and answers `202`: an actor receiving a message.
- Runs on one identity are serialized: vmexec holds a lock on the link
  for the run's duration, so a run that rebinds its own identity cannot
  race another.  One message at a time per actor is the Actor model's
  rule, and it costs one `flock`.

An identity is not a rho name: it carries no quote and nothing can be
computed from it.  It is an address.  The store holds both kinds, and
the length and the link tell them apart.

Cost: ~120 lines of SHA-256 in `vmutils.c`, so the no-dependencies rule
holds; ~30 lines in `vmexec.c` where the code file is named (`main`,
the `PUT` branch); ~20 lines for identities; the client's `put()`
returns the name.

## 5. Names in scope

*Built.  PROTOCOL.md "Names", "Methods", "The mailbox", "What the
program sees"; the runtime half of `client/hypervm.py`.*

A program today has three names: stdin, stdout, stderr.  It cannot
send on any other, or receive on any but the first.  So there is no
communication between unquoted processes under the calculus, only
through the client, outside.  The node is `for(y <= node){ *y }` and
nothing else: a one-level drop.  This section puts names inside.

### 5.1 The self-name and the mailbox

Every run gets a **self-name**: 128 random bits as 32 hex characters,
made by vmexec.  It is unguessable, so holding it is the only way to
use it: a name is a capability, as in the calculus, where a process can
speak only on the names it was given.

Every run gets a **mailbox**: the directory `<codedir>/<self-name>/`,
made before the program starts and removed after it ends.  A message
is one file in it.  The mailbox dies with its run.

A mailbox may be read by any run that holds its name, not only the run
it was made for.  `CODEDIR` has mode `0711` and is owned by the node,
so a program that knows a name can open `CODEDIR/<name>` but no
program can list `CODEDIR`; a mailbox is owned by the VM user, so a
run that holds the name can take from it.  A reader claims a message
by renaming it into its own mailbox, which is atomic, so two readers
never take one message.  In rho's terms any number of processes may
receive on a name; in the Actor model's, one.  Both hold here: an
actor is a program that receives only on its own name, and nothing in
the node enforces or knows that.

The program learns its names from the environment:

```
HYPERVM_SELF=<self-name>
HYPERVM_NODE=<path of the node's socket>
HYPERVM_NAMES=<path of CODEDIR>; the mailbox of a name is HYPERVM_NAMES/<name>
HYPERVM_PARENT=<the creator's self-name, when created with from>
```

Inside the jail the socket is bind-mounted at `/node` and `CODEDIR`,
read-write, at `/names`, and the variables say so.  Outside the jail
they are the host paths.  The node's socket must be a Unix socket to
be handed in; the jail has no network, so a TCP node gives programs no
node name.

### 5.2 `SEND`: a message to a name

A new method:

```
SEND <self-name> HTTP/1.1
content-type: <anything>            (optional)
content-length: <n>
from: <sender's self-name>          (optional)
hypercycle: <json>                  (optional)
<blank line>
<n bytes>
```

vmexec writes the request as it arrived, the headers and the body
without the request line, to a temporary file in the named mailbox and
renames it into place.  The rename is atomic, so a reader never sees
half a message, and many senders cannot interfere.  The file is named
`<arrival time, 16 hex microseconds>-<SHA-256 of the file>`: the first
part orders the mailbox, the second is the message's own name, since a
message at rest is a quote.  The reply is `202 Accepted` with
`location: <that name>`.  `404 Not Found` if no such mailbox: the run
has ended or never was.

A message carries its headers, so the receiver sees the sender's
`from`, the content type and the envelope.  The node reads none of
them; it passes the envelope through untouched, as it does on every
other request.

Receiving is the runtime library's (5.4): list the mailbox, claim the
first file by renaming it into one's own mailbox, read it, delete it.
A blocking receive polls.  No new method is needed, and `ls` and `cat`
show a person what is waiting.

### 5.3 `from`: who sent this

Any request may carry `from: <self-name>`.  vmexec checks that the
named run is live (its record exists, 6.2); otherwise `400`.  A
self-name is random and held only by its run, so a `from` that checks
is proof of who sent the request.  This is To and From in miniature:
the mailbox name is To, the `from` is From, both are capabilities, and
holding one is the proof.

`from` on a `POST` or `GET` makes the new run a child of the sender,
which is what section 6 needs.  `from` on a `SEND` tells the receiver
whom to answer.

A creator that wants to talk to its child needs the child's name at
once, not in the Result when the child is done.  So a `POST` or `GET`
may carry `self: <name>`, 32 hex characters minted by the creator; the
new run takes that name if it is unused, else `409`.  Without the
header vmexec mints one and reports it in the Result.  A run created
with `from` finds its parent's name in `HYPERVM_PARENT`.  The mailbox
exists before the program starts, so a message sent to a child the
moment it is created is waiting when the child first looks.

### 5.4 The runtime library

A program imports `hypervm`:

```python
import hypervm
me   = hypervm.self()                  # my name
r    = hypervm.run(code, stdin="")     # node!(P): a child run; returns its Result
name = hypervm.put(code)               # store a quote; its name
r    = hypervm.get(name, stdin="")     # run a stored quote
hypervm.send(name, message, **headers) # a message to a mailbox
msg  = hypervm.receive(name=None, timeout=None)  # the next message on a name I hold; mine by default
```

It is `client/hypervm.py` plus `self`, `send` and `receive`, about 60
lines more.  Inside the jail it is mounted read-only at `/vms/lib`;
`hyper-python` adds that to `PYTHONPATH`.  A VM for another language
needs its own, or none: a program that speaks HTTP can do all of this
with no library.

### 5.5 Persistent receivers

A program that waits in `for(y <= self)` for messages would be killed
at its wall clock.  The calculus's persistent receiver is already in
hypervm in another form: `PUT` the code, and every `GET <hash>` with
stdin is a send to it, with the node's own accept loop as the
`for(y <= x)`.  So a server is stored code the node runs once per
message, not a process that lives.  Mailboxes are for runs that are
alive and expecting an answer.  Every process stays finite, which
section 6 needs.

### 5.6 Cross-node sends are not hypervm's

A program's node name is a local socket.  A send to another node has
to go through something that knows addresses, and that is the node
manager.  The operator may mount a second socket into the jail, say at
`/network`; hypervm does not know what it is, and a send on it passes
the manager's gate and price.  hypervm stays ignorant of the address
space.

### 5.7 Outside the jail

Names are capabilities when programs run as a user other than the
node's: under `-j`, or as root with `-u`.  Then `CODEDIR`'s mode keeps
them from listing it, and the run records are not theirs.  Without
that, every program is the node's own user, can list `CODEDIR`, read
every mailbox and edit the run records, so the names are advisory and
so are the budgets of section 6.  README "Security boundary" already
says that programs can see each other without `-j`; this sharpens it.

### 5.8 Replication

Rho has no replication primitive.  The paper derives `!P` from
reflection: a process receives its own quote, runs a copy, and sends
the quote on again.  In hypervm the quote is already in hand, since a
program's own code file is `argv[1]`.  With the node's name in scope,
`node!(@me)` is replication, one copy per send.  It differs from the
calculus in one way: `!P` there is unbounded, and here each copy is
paid for from the budget of section 6, so it is as many copies as the
budget allows.  That is the one place the walls show through into the
calculus, and it is the right place.  Replication is not a fourth
change; it is what this section gives and section 6 bounds.

Cost: ~70 lines in `vmexec.c` (the method in `parse_request`, the
mailbox, the write and the cleanup), ~20 lines for the mounts and the
environment, two lines in `hypervm.c` to pass `ADDRESS` down, ~60 lines
of Python.

## 6. Budgets that divide

*Built, with the departures in section 11.  PROTOCOL.md "Budgets".*

### 6.1 The rule

A run's budget is what its parent gave it out of the parent's
remaining budget, never a fresh copy of the node's limits.  The budget
of an outer request is the node's limits, or less if the request asks.
Then the whole tree under an outer request lives inside what the
request bought, and another process can depend on a run for exactly
its budget.  Nothing lives past the outer deadline.

The budget is a vector:

| Part        | Kind       | Inherited how                                            |
|-------------|------------|----------------------------------------------------------|
| wall clock  | a deadline | whole: a child's deadline is at most its parent's        |
| CPU seconds | consumed   | divided: the parent gives a share and has that much less |
| memory      | consumed   | divided under the jail (6.3); per process without it     |
| processes   | consumed   | divided under the jail; per user without it              |

A request names what it asks or gives:

```
budget: wall=10 cpu=5 mem=256 procs=8
```

Any subset; seconds, seconds, MiB, a count.  On an outer request it is
clamped to the node's limits.  On a request with `from`, it is clamped
to the parent's remaining, and the parent's remaining is reduced by
what it gave.  Absent from inside, the child gets all of the parent's
remaining, which is right for one child and wrong for a fan-out, and
that is the parent's problem.  The Result reports what was granted.

### 6.2 The run record

vmexec keeps one small file per live run, `<codedir>/.runs/<self-name>`:
the parent's name, the deadline, the remaining CPU, memory and
process allowance, and the count of children.  It is written at the
start, read and updated under `flock` at each inner send, and removed
at the end.  It is not mounted into the jail, so a program cannot edit
its own budget.  A `from` that names no record is `400`.

### 6.3 Enforcement

Wall clock and CPU are vmexec's already: the deadline and `RLIMIT_CPU`,
now set from the budget instead of the options.  Memory and processes
cannot be divided with `setrlimit`: `RLIMIT_AS` is per process and
`RLIMIT_NPROC` is per user, and every program is `nobody`.  Under the
jail they can: nsjail puts each run in a cgroup, cgroups are
hierarchical budgets by design, and a child's cgroup nested under its
parent's is exactly "the subtree's total stays inside the parent's",
enforced by the kernel, with the subtree's consumption readable
afterwards.  vmexec passes the parent's cgroup as the child's parent
(nsjail's `cgroup_*_parent` options; to verify when built).  Outside
the jail only wall clock and CPU divide, which is fine for the
development case the unjailed node is.

### 6.4 What it settles

- One run cannot outspend the request that started it, so the manager
  can price the outer request and ignore the tree (issue 1 of section
  8).
- Every live process descends from an outer request with a finite
  budget, so nothing lives forever (issue 5).
- A parent that wants a reply waits for it, and waiting is safe, since
  the child finishes inside the parent's clock.  A parent that exits
  early has declined the reply, so a mailbox dying with its run loses
  nothing anyone wanted (issue 10).
- A run waiting at the `-n` cap for a child that cannot get a slot
  ends at its deadline at the latest (issue 11).

The calculus stays clean: the budget is a property of the unquote, not
of the term.  `*y` under budget b can start `*z` under b′ ≤ b, with b
reduced; the term never mentions b.

Cost: ~30 lines in `vmexec.c` and some nsjail configuration.

## 7. The decisions

| # | Decision                              | Choice                                                                                       | Why |
|---|---------------------------------------|----------------------------------------------------------------------------------------------|-----|
| 1 | Does `POST` keep the code file?       | No.  `POST` runs once and deletes.  `PUT` keeps, under the hash.  A `GET` that finds nothing is `404` and the client sends the bytes. | A name carries its process; a hash is a handle.  Keeping is a cache question, and explicit is simpler than a pruning policy. |
| 2 | What a mailbox is made of             | A directory; one file per message, renamed into place.                                       | One whole quoted process at a time, not a byte stream.  Atomic, many senders, nothing blocks, and `ls` shows it. |
| 3 | What a mailbox message holds          | The request as it arrived, headers and body.                                                 | The envelope passes through untouched, between programs as between a client and the node. |
| 4 | What a name is made of                | A stored program: the hash of its bytes.  A run: 128 random bits.                           | The first names a quote; the second is fresh and unguessable.  The length tells them apart. |
| 5 | How long a run can be depended on     | For its budget, which is part of its parent's.                                              | Finite trees; no orphans past the outer deadline; the outer price covers the tree. |
| 6 | Long-lived receivers                  | None.  A server is stored code the node runs once per message.                              | The node's accept loop is the persistent receive; every process stays finite. |
| 7 | Who may send to a name                | Whoever holds it.                                                                            | Names are capabilities, as in the calculus.  The jail is what makes them so. |
| 8 | Cross-node sends                      | Not hypervm's.  The manager's socket may be mounted in; hypervm does not know what it is.    | The VM knows nothing of the address space. |
| 9 | When a creator learns its child's name | At creation: the creator mints it and sends it as `self`; the child learns its parent from `HYPERVM_PARENT`. | An actor that creates another holds its address at once. |
| 10 | Behavior that changes under a stable name | An identity: a capability name bound to a quote by a link; `PUT` rebinds it, which is *become*; runs on one identity are serialized. | The Actor model's address is identity, not content.  The store holds both kinds. |
| 11 | How many receivers a name may have     | Any number: a mailbox is readable by whoever holds its name, and a message is claimed by rename.  An actor is a program that receives only on its own name; nothing enforces that. | Rho's channels and the Actor model's addresses are one mechanism with two disciplines of use.  The node is below both. |

## 8. The issues, and where each lands

| #  | Issue                                                        | Lands                                               |
|----|--------------------------------------------------------------|-----------------------------------------------------|
| 1  | Inner sends bypass the manager: no gate, no price, no receipt for what a run spawns | Section 6: the outer request's budget bounds the tree; the manager prices the outer request. |
| 2  | Attribution: which run sent this                             | 5.3: `from`, proved by holding the name.            |
| 3  | Cross-node sends need addresses                              | 5.6: the manager's, through a mounted socket.       |
| 4  | Mailboxes are readable by all programs without the jail      | 5.7: names are capabilities only under `-j`.        |
| 5  | A long-lived receiver dies at the wall clock                 | 5.5: stored code run per message.                   |
| 6  | Byte equality is not structural equivalence                  | Section 4: bytes now; a normalizer per language later. |
| 7  | A hash does not travel                                       | Section 4: messages carry quotes; a fetch by hash is a network question. |
| 8  | Two kinds of name: a program's and a run's                   | Decision 4.                                         |
| 9  | The interpreter is not in the name                           | Section 4: the content type travels with the request. |
| 10 | Orphans and lost replies                                     | 6.4: a parent that wants a reply waits; a child finishes inside the parent's clock. |
| 11 | Deadlock at the `-n` cap                                     | 6.4: ends at the deadline; the budget prevents it.  |
| 12 | The calculus is unordered; a mailbox is ordered              | 5.2: a refinement, not a conflict.                  |

## 9. Order of work

Each step leaves the node working and tested, and moves its protocol
text into PROTOCOL.md.

1. **Names that are quotes.**  SHA-256; `PUT` by hash; `location`;
   identities; the client.  Tests: `PUT` then `GET` by hash; `GET` of a
   hash not held; two `PUT`s of one program; `PUT` an identity, rebind
   it, `GET` runs the new one; two `SEND`s to one identity run in
   turn.  ~170 lines.
2. **Names in scope.**  Self-names, mailboxes, `SEND`, `from`, `self`,
   the mounts, the environment, the runtime library.  Tests: a program
   that runs a child and reads its Result; a creator that names its
   child and sends to it before it starts; a program that sends to a
   sibling that receives; two runs that receive on one name, each
   message taken once; `SEND` to a dead name; `from` that does not
   check.  ~160 lines of C, ~60 of Python.
3. **Budgets that divide.**  The run record, `budget`, the clamping,
   the Result's report; nested cgroups under the jail.  Tests: a child
   cannot outlive its parent; CPU given is CPU gone; a fan-out that
   asks for too much is clamped; under `-j`, memory and processes of
   the subtree stay inside the parent's.  ~30 lines and configuration.

The node manager is not touched.  Its `/vm` sends an outer request and
reads a Result, as before; it may pass a `budget` when it wants to
price by it.

## 10. Protocol additions

Moved to PROTOCOL.md on 7 December 2026, as the sections "Names",
"Methods", "The mailbox", "Budgets" and "What the program sees".

## 11. What was built differently

What the code taught, in the order it came up:

1. **The program knows its budget.**  `HYPERVM_BUDGET` is in the
   environment.  Without it the runtime library could not divide
   sensibly.
2. **The node gives all; the library gives half.**  A child that asks
   nothing gets all of its parent's remaining budget, as designed, and
   the second child then gets nothing.  So `hypervm.run` and
   `hypervm.spawn`, asked nothing, ask for half of what the program
   thinks it has left, and keep count.  An explicit budget is sent as
   given.  The rule stays in the library, where the parent's problem
   belongs.
3. **Processes do not divide without cgroups.**  `RLIMIT_NPROC` is per
   user, and every program is the VM user, so a per-run value is a cap
   on all of them together: a child granted four processes could not
   exec while its parent and siblings existed.  The node's `-p` now
   caps all programs together, as it did before, and the budget's
   `procs` is accounting unless the jail has cgroups (`-j -g`), where
   it and the memory are the run's cgroup limits.  Each run's cgroup is
   its own, not nested under its parent's; the nesting of 6.3 is not
   built, so the division of memory and processes is accounting plus a
   cap per run.
4. **A parent's own limits stay what it was granted.**  Giving CPU to a
   child reduces what the parent may give next, not what the kernel
   lets the parent use.  The tree's total is bounded by the wall clock
   and, per level, by the grant; cgroups would make it exact.
5. **`SEND` to an identity answers with the run's name** in
   `location`, and the run's output goes to the node's log.  `GET` on
   an identity is the synchronous form and returns the Result.
6. **`PUT` with a chosen name is refused.**  The old `PUT keep.py` is
   `400`; a name is `-` or an identity.
7. **The socket is `0666`.**  Programs run as another user than the
   node, and connecting to a Unix socket needs write permission on it.
8. **Identity locks live in `.locks/`**, run records in `.runs/`, both
   `0700` and the node's.

## 12. Transport

*The message form is built.  PROTOCOL.md "The message form".  The
directory carrier and node names are not.*

The calculus has no transport.  A message is a process sent on a name;
how the bytes move is not part of the term.  The node was wired to the
shape of HTTP, a request line, a status line, a connection per request,
because the tools were at hand (NOTES.md "Why the HTTP framing").  How
deep that wiring goes:

- `vmexec` reads a request on stdin and writes a reply on stdout.  It
  never opens a socket; `hypervm` hands it one, Unix or TCP, and
  `vmexec < message > reply` is the whole protocol.  The transport was
  already outside.
- Of the bytes, HTTP owns two lines: the request line and the status
  line.  Header lines, a blank line and a body are RFC 822, and are
  what a mailbox stores.
- What was wired in is the connection as the unit, a request and its
  reply on one connection.  That fits `run` and nothing else.  `SEND`
  is one-way; receive is a file operation; a Result is a message to
  `from` that the connection happens to carry back.

So the unit is the message, and the message says what it is.  The
request line is optional: `to:` names the target, `store:` keeps code,
`name:` names it, `reply: wait` asks for the Result.  A reply is a
message too, `status:` first and `to:` the sender; the HTTP form puts
the status line in front.  Nothing else changes: names, mailboxes,
identities, budgets and the VMs were already the message form.

Carriers:

1. **A stream**: a Unix socket, TCP, ssh, a pipe.  One message in, the
   reply out on the same stream.  Built.
2. **HTTP**: the stream, with the request line in front.  `curl` works.
   Built.
3. **A directory**: a message dropped in the node's own mailbox, its
   reply delivered to `from`'s.  Not built.  It is the proof of the
   claim, because a file can also go by rsync, by email, or inside a
   TODA file.

Streaming mode is a channel, not a message, and stays with the stream.

What stays wired: a node's name.  `HYPERVM_NODE` is an address, a
socket path or host:port.  Rho has no location; an actor's address is
opaque.  A node should be named by what it is, a key, with the
resolution of a key to a carrier outside the calculus and outside this
program.  That resolution, finding the node that holds the credential
you want, was never designed; the neurodes (NOTES.md) were a start on
it.  `from` across nodes is the same question: here it is checked
against this node's live runs; across nodes it is a claim unless it is
signed.

### 12.1 Where TODA attaches

The original design had TODA files carry the packets (NOTES.md): a file
whose history is its own proof, with no ledger, and which can go by any
road because the proof goes with it.  That is the property above, and
the HTTP framing was standing in for it.  Three places it attaches,
none of them the node:

1. **The envelope.**  The `hypercycle` envelope (section 3) is where
   To, From, cost and provenance were to go.  A TODA file is that
   envelope: the owner's key as From, the recipient as To, the quoted
   process as payload, the file's history as proof.
2. **The budget.**  Budgets are the linear part of this design: what
   is given is gone (section 6), and the Result reports what was
   spent.  That is the shape of an asset, splittable and not
   double-spendable.  The chain of grants from the outer request down
   is a provenance chain; a Result's budget is a receipt.  Payment is
   the TODA file that buys the budget, and the exchange, payment in
   and budget granted, is the manager's work.  The node sees budget and
   never money.
3. **Credentials.**  Self-names and identities are 32 hex with local
   meaning.  Bound to keys they become credentials with reach, and
   TODA's identities are a ready source.

The node's rule is unchanged: pass the envelope through.  Verification,
pricing and payment are programs on names, the transaction machine as
a receiver.  The front door of a paid node is a program that receives
a TODA-wrapped message, has it checked, and runs the payload with the
budget the payment bought.  The node is below both models (Appendix A),
and below TODA.

## Appendix A: the actor reading

The Actor model (Hewitt 1973; Agha 1986) draws its line in a different
place from rho.  In rho a name is content, a quoted process, and any
number of processes may receive on it.  In the Actor model an address
is identity, unforgeable and stable while the actor's behavior
changes, and exactly one actor receives at it.  On receiving a message
an actor may send messages to addresses it holds, create actors, and
designate its behavior for the next message (*become*).  It may send
only to addresses it created, was sent, or is (locality).  Delivery is
guaranteed and unordered, one message at a time per actor, and an
actor lives until it stops itself.

hypervm has one name of each kind: a stored program's hash is a rho
name, a self-name or an identity is an actor address.

| Actor model | hypervm, with this design | fit |
|---|---|---|
| an actor: address, mailbox, behavior | a live run: self-name, mailbox, its program.  The node itself is a factory actor: constant behavior, one actor created per message | good |
| an actor with constant behavior | a stored program run per message (5.5): immortal while the node holds it | good |
| an actor whose behavior changes | an identity bound to a quote (4.1); *become* is rebinding | good |
| address: unforgeable, held only by those told it | a self-name or identity: 128 random bits; the jail makes it unforgeable in practice | exact |
| mailbox: asynchronous, buffered | the directory; the node's accept queue | exact |
| message | a request: body and headers | exact |
| the customer: a reply-to address in the message | `from` | exact; Hewitt's word for it |
| send | `SEND`, `POST`, `GET` to a name | exact |
| create, holding the new address at once | `POST` with `self`; the child holds `HYPERVM_PARENT` | exact |
| locality | the jail's scoping | exact |
| one message at a time per actor | a live run: the program's choice; an identity: serialized by vmexec; a stored program: fresh concurrent runs, fine while it has no state | ok |
| guaranteed delivery, eventually | `404` to a dead run; stored programs and identities while the node is up | partial |
| immortal unless it stops itself | a run dies at its budget; stored code and identities are immortal | partial |
| no first-class channels | a mailbox has one receiver by discipline and any number by mechanism (5.1): a program that receives only on its own name is an actor, one that receives on names it was handed is a rho process.  Across nodes a content name has many receivers and the manager picks one | both |

Three things this reading exposed:

1. **Creation hands back the address.**  A creator that wants to talk
   to its child needs the child's name at once; hence `self` and
   `HYPERVM_PARENT` (5.3, decision 9).
2. **Become needs a mutable name.**  A hash cannot change; an identity
   can be rebound; hence 4.1 and decision 10.  An actor is then an
   identity bound to a quote: a message runs the quote; the run may
   `PUT` its successor, with its state written into the text, and
   rebind.  That is Agha's functional actor: a behavior applied to a
   message yields messages, creations, and the next behavior.
   Serialization per identity is what keeps two messages from racing
   on the rebind.
3. **Mortality is the real difference.**  Actors live until they
   choose to stop; runs live for their budget.  The immortal actor here
   is stored code, stateless by itself and stateful through *become*.
   It is the same answer section 6 gave rho: the walls show through in
   one place, lifetime, and nowhere else.

### Both at once

The node serves both models with one set of primitives and no mode.
At the node both are the same operation, a quote arriving on a name
and being unquoted; they differ in the discipline of names, and each
difference is a choice a program makes per name, never a choice the
node makes:

| Where the models differ                            | Both, how |
|----------------------------------------------------|-----------|
| a name is content (rho) or identity (actors)       | a hash names a quote; a self-name or identity is an address |
| a persistent receiver runs copies concurrently (rho) or one message at a time (actors) | a hash runs a fresh copy per message; an identity is serialized |
| behavior that changes                              | identities rebind; rho never asks |
| a reply goes on a channel (rho) or to a customer (actors) | `from` is both |
| one receiver per name (actors) or any number (rho) | any number by mechanism, one by discipline (5.1, decision 11) |
| ordering, delivery, lifetime                       | the models agree, and the node's answers are the same for both |

Nothing in `vmexec.c` knows which model a program follows.  The
runtime library may offer both idioms; the choice lives in the
program's text.  The node is below both models, which is also where
the limits live, and neither model has limits.

## Appendix B: the π and CSP readings

*The library's `select`, `call` and `reply` are built; the barrier is a
pattern.  `test/smoke.sh` "calculi".*

### π

hypervm is an asynchronous π-calculus (Honda and Tokoro 1991; Boudol
1992) with owned channels and a little more.

| π                        | hypervm |
|--------------------------|---------|
| `x̄⟨z⟩`, output           | `send(x, z)`.  It does not block: the asynchronous variant. |
| `x(y).P`, input          | `receive(x)`: one message, claimed atomically.  Receivers on one name compete, and each message goes to one of them. |
| name passing, scope extrusion | a name is a string in a body, and a received name is usable at once: the capability is the string. |
| `ν`, restriction         | `mint()`, or the name `spawn` gives.  Hiding is not passing the name. |
| `P \| Q`                 | `spawn`. |
| `!x(y).P`, replication   | an identity: each send runs a fresh copy of P.  Or a run that loops on `receive`. |
| `[x = y]`, match         | string equality. |
| synchronous output       | the standard encoding: send with `from`, wait for the ack in your own mailbox.  `call` and `reply`. |
| `x(y).P + z(w).Q`, input-guarded sum | `select([x, z])`: a scan across the mailboxes you hold with a claim on the first message found.  Race-free, because the claim is the commit. |
| mixed sum, output guards | not uniformly encodable in asynchronous π (Palamidessi 1997), and no distributed system has it for free.  Doable with lock mailboxes, a token claimed and returned, because the claim is a test-and-set. |

Beyond π: budgets; and a hash is a quoted program that can be sent and
run, which is rho's reflection.  The one discipline π does not impose:
a mailbox is a run's, so a channel lives as long as the run that made
it.  Make the receiver first, then send.

### CSP

CSP (Hoare 1978, 1985) is synchronous and unbuffered; hypervm is
buffered.  The encodings are the ones occam and JCSP use.

| CSP                       | hypervm |
|---------------------------|---------|
| an event on a channel     | send and ack: `call` on one side, `reply` on the other.  The sender cannot go on until the receiver took the message, which is what the rendezvous means; the buffer between them is invisible to both. |
| external choice `□`       | `select`, on inputs.  Output guards are the mixed-sum problem above: occam dropped them, JCSP never had them, Go has them because its channels share one lock order in one address space. |
| interface parallel `P ‖_A Q`, several parties on one event | a barrier: a coordinator run whose mailbox collects "ready" and answers "go" to each.  A pattern, below. |
| hiding `\A`               | not passing the name.  Hiding and restriction are the same thing here, which is the π reading of CSP. |
| point-to-point channels   | the reader's mailbox. |
| shared channels           | several runs holding one name. |
| sequence, recursion, internal choice | the program. |
| traces                    | every message is a file with an arrival-ordered name; the trace is on disk. |

The barrier, as a program:

```python
import hypervm
n = int(hypervm.receive().text)                    # how many parties
waiting = [hypervm.receive() for _ in range(n)]    # "ready" from each
for m in waiting:
    hypervm.reply(m, "go")                         # releases each party's call()
```

A party is `hypervm.call(barrier, "ready")`, which returns when the
last has arrived.

### Granularity

A hypervm process is an OS process with a budget, and a message is a
file, so an event costs a write and a rename, around a millisecond.  A
system of ten thousand small processes keeps most of them inside one
run, as coroutines or goroutines, and uses the node's names where the
unit of trust, failure or budget changes.  The calculus is the same at
both levels, which was the claim of section 1; the node is the level
where the walls are.  Across nodes the encodings do not change (section
12), once names resolve to carriers.

One node-level question is left open: whether a mailbox may outlive its
run, for CSP's static channel networks.  Leave it until a real system
asks.
