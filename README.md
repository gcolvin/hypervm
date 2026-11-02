# hypervm — an inetd for code

`hypervm` accepts a connection, reads one HTTP-style request whose body is
source code, and runs that code in a child process with the connection as
its standard input and output.  It is to code what `inetd` is to daemons.

It is small on purpose: about 600 lines of C99 with no dependencies beyond
POSIX, `python3` for the Python VM, and `rustc` for the Rust VM.

    client ──socket──▶ hypervm ──fork/exec──▶ vmexec ──fork/exec──▶ hyper-<vm> <code-file>
                        accept loop            parse request,         e.g. python3 code.py
                                               stage code file        with the socket as stdio

## Build and test

    make              # release
    make DEBUG=1      # with tracing on stderr
    make test         # runs test/smoke.sh; needs python3, uses rustc if present

Builds on Linux and macOS with any C99 compiler.

## Run

    hypervm <address> <vmexec> <vmdir> [<codedir>]

    hypervm /tmp/hypervm.sock ./vmexec . /tmp/hypervm-code     # local socket
    hypervm 127.0.0.1:6666    ./vmexec .                        # TCP

- `<address>` is a path (Unix socket) or `host:port` (TCP).
- `<vmexec>` is the per-connection handler; everything after it is passed to it.
- `<vmdir>` holds the VM executables, named `hyper-<name>`.  `.` works after `make`.
- `<codedir>` is where PUT code is stored and POST code is staged
  (default `/tmp/hypervm-code`, created if missing).

Then, from another shell:

    ./vmclient /tmp/hypervm.sock test/hello.http < /dev/null
    printf 'abc\n' | ./vmclient /tmp/hypervm.sock test/thru.http

`vmclient` sends a request file, streams its own stdin to the running code,
and streams the code's output to stdout.  Any socket client works; see
test/smoke.sh for a five-line Python one.

## Protocol

See [PROTOCOL.md](PROTOCOL.md).  Briefly:

    POST hello.py HTTP/1.1
    content-type: application/hyper-python
    content-length: 22
    hypercycle: {"src": "you", "dst": "hello.py"}

    print("Hello World!")

`POST` runs the body now, `PUT` stores it under `<codedir>`, `GET` runs
what was stored.  The response is `HTTP/1.1 202 Accepted` followed directly
by the program's output, or a 4xx/5xx status line.

## Adding a VM

A VM is any executable `hyper-<name>` in `<vmdir>` that takes a code file
as its first argument and runs it with stdin/stdout left alone.  Extra
arguments (`--hyper <json>`) follow the file.  `hyper-python.c` is twenty
lines; `hyper-rust.c` shows a compile-then-run VM.

## Status

Working and tested: the server, `vmexec`, `vmclient`, the Python VM, the
Rust VM (process logic; run `make test` with `rustc` installed to see it
end to end), and the smoke test.

Not done, in rough order of what a next engineer would want:

1. **Resource limits.**  Nothing bounds a VM's CPU, memory, run time, file
   or network use.  `setrlimit` in `vmexec` before exec, plus a timeout,
   is the obvious first step; a real deployment needs a sandbox around
   the whole server (containers, Gramine/SGX, or whatever is current).
2. **Authentication and accounting.**  The `hypercycle` header is passed
   through unexamined.  Who may run code, and who pays, were to be the
   node manager's job (see NOTES.md).
3. **Concurrency.**  One process per connection, no limit on how many.
4. **HTTP.**  Only enough of it to be convenient: request line, a few
   headers, `content-length`.  No chunked encoding, no keep-alive, no
   response headers.  Deliberate; replacing the framing was always on
   the table.
5. **Gramine/SGX.**  The `SGX=` Makefile targets and manifest are carried
   over from the original project and have not been exercised since the
   rewrite.

## History

This was the "VM" component of HyperCycle's node software, extracted from
`hypercycle-development/VM` (its history is in this repo's log).  NOTES.md
explains what it was meant to grow into and why it stopped.  Material
that isn't part of the working program is in `archive/`.
