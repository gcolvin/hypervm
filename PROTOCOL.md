# hypervm request protocol

One request per connection.  One reply.  Then close.

The framing uses HTTP/1.1 syntax because every language has tools for
it.  It is a subset: no keep-alive, no chunked encoding.

## Request

    <METHOD> <code-path> HTTP/1.1
    content-type: application/hyper-<vm>
    content-length: <n>
    stdin-length: <m>
    accept: text/plain
    hypercycle: <json>
    <blank line>
    <n bytes of code><m bytes of stdin>

Lines end in `\r\n` or `\n`.  Header names are case-insensitive.  A
repeated header takes its last value.  Unknown headers are ignored.  At
most 32 headers.  No line longer than 64 KiB.  The whole request must
arrive within the node's `-r` seconds, or the reply is `408`.

| Field            | Required  | Meaning |
|------------------|-----------|---------|
| `METHOD`         | yes       | `POST`, `PUT` or `GET`.  See Methods. |
| `code-path`      | yes       | A relative path.  Characters `[A-Za-z0-9_./-]`.  No `..` component.  For `POST`, only the basename is used. |
| `content-type`   | yes       | `application/hyper-<vm>`.  `<vm>` is `[A-Za-z0-9_-]` and names `<vmdir>/hyper-<vm>`. |
| `content-length` | POST, PUT | Byte length of the code.  `-1` or absent: read until the client half-closes.  Then no stdin can follow. |
| `stdin-length`   | no        | Byte length of the program's stdin.  It follows the code.  Default 0.  Not allowed with `accept: text/plain`. |
| `accept`         | no        | `text/plain` selects streaming mode.  Anything else, or absent, selects JSON mode. |
| `hypercycle`     | no        | An opaque string, by convention JSON.  Passed to the VM as `--hyper <value>`.  Not examined.  Default `{}`. |

### Methods

- `POST`: write the code to `<codedir>/<pid>-<basename>`.  Run it.  Delete it.
- `PUT`: write the code to `<codedir>/<code-path>`.  Reply `202`.
  Parent directories are not created.
- `GET`: run `<codedir>/<code-path>`.  The file must exist.  Code bytes
  in the body are ignored.  `stdin-length` bytes still apply.

## Reply: JSON mode (default)

The program runs to completion.  Its stdin is the request's stdin bytes.
Its stdout and stderr are captured.  Then the node replies:

    HTTP/1.1 200 OK
    content-type: application/json
    content-length: <n>
    connection: close
    <blank line>
    {"exit": <int>, "signal": <int>, "timed_out": <bool>, "cpu_limit": <bool>,
     "stdout": "<string>", "stderr": "<string>", "truncated": <bool>}

| Field       | Meaning |
|-------------|---------|
| `exit`      | Exit status.  `-1` if the program did not exit normally. |
| `signal`    | The signal that killed it, or `0`. |
| `timed_out` | The wall-clock limit (`-t`) passed.  The program was killed. |
| `cpu_limit` | The CPU-time limit (`-c`) was exceeded.  The program was killed. |
| `stdout`, `stderr` | Captured output as JSON strings.  UTF-8 passes through.  Control characters are escaped. |
| `truncated` | A stream exceeded the `-o` limit and was cut. |

`200` means the request was valid and the program ran.  It does not mean
the program succeeded.  Read `exit`, `signal`, `timed_out` and
`cpu_limit` for that.

## Reply: streaming mode (`accept: text/plain`)

    HTTP/1.1 202 Accepted

Then the connection is the program's stdin and stdout until it exits.
What the client sends after the request is the program's input.  What
the program prints comes back raw.  stderr goes to the node's log.  The
exit status is not reported.  This is the original hypervm behaviour.
Use it for interactive and long-running programs.

## Error replies

A status line.  Then close.

| Status | When |
|--------|------|
| `400 Bad Request` | Malformed request line.  Bad `code-path`.  Missing `content-type`.  Bad `stdin-length`.  Unreadable body.  `stdin-length` with streaming.  `GET` of a missing file. |
| `404 Not Found` | No executable `<vmdir>/hyper-<vm>`.  `GET` of a missing file. |
| `408 Request Timeout` | The request did not arrive within `-r` seconds. |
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
`<codedir>`.  When the wall-clock limit passes, the program and its whole
session get SIGKILL.

With `-j`, the program runs inside nsjail instead.  See `jail/README.md`.
The code file is then at `/code/<basename>` and the VM at
`/vms/hyper-<vm>`.

After the program exits, vmexec reads and discards up to 1 MiB of unread
client input for up to 500 ms.  Then it closes.  This stops the close
from resetting the connection and losing buffered output.

## The `hypercycle` header

In the original design this was the envelope for the surrounding
network: sender, destination, payment, provenance.  The node passes it
through untouched.  It belongs to whatever owns authentication: an agent
framework, or the node manager of the original design.  The sample
agents send `{"agent": ..., "task": ...}`.  Nothing in the node depends
on any key.
