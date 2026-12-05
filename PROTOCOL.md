# hypervm request protocol

One request per connection.  The framing borrows HTTP/1.1 syntax because
every language has tools for it, but this is a subset: no keep-alive, no
chunked encoding, one request, one reply, close.

## Request

    <METHOD> <code-path> HTTP/1.1
    content-type: application/hyper-<vm>
    content-length: <n>
    stdin-length: <m>
    accept: text/plain
    hypercycle: <json>
    <blank line>
    <n bytes of code><m bytes of stdin>

Lines end in `\r\n` or `\n`.  Header names are case-insensitive; a
repeated header takes its last value; unknown headers are ignored; at
most 32 headers; no line longer than 64 KiB.  The whole request must
arrive within the node's `-r` seconds or the reply is `408`.

| Field            | Required  | Meaning |
|------------------|-----------|---------|
| `METHOD`         | yes       | `POST`, `PUT` or `GET` (below). |
| `code-path`      | yes       | Relative path, chars `[A-Za-z0-9_./-]`, no `..` component. For POST only its basename matters. |
| `content-type`   | yes       | `application/hyper-<vm>`; `<vm>` is `[A-Za-z0-9_-]` and names `<vmdir>/hyper-<vm>`. |
| `content-length` | POST, PUT | Byte length of the code. `-1` or absent: read until the client half-closes (then no stdin can follow). |
| `stdin-length`   | no        | Byte length of the program's stdin, which follows the code. Default 0. Not allowed with `accept: text/plain`. |
| `accept`         | no        | `text/plain` selects streaming mode. Anything else, or absent, selects JSON mode. |
| `hypercycle`     | no        | Opaque string, by convention JSON. Passed to the VM as `--hyper <value>`, unexamined. Default `{}`. |

### Methods

- `POST` — write the code to `<codedir>/<pid>-<basename>`, run it, delete it.
- `PUT`  — write the code to `<codedir>/<code-path>` and reply `202`.
  Parent directories are not created.
- `GET`  — run `<codedir>/<code-path>`, which must exist.  Code bytes in
  the body are ignored; `stdin-length` bytes still apply.

## Reply: JSON mode (default)

The program runs to completion with stdin from the request and stdout and
stderr captured, then:

    HTTP/1.1 200 OK
    content-type: application/json
    content-length: <n>
    connection: close
    <blank line>
    {"exit": <int>, "signal": <int>, "timed_out": <bool>, "cpu_limit": <bool>,
     "stdout": "<string>", "stderr": "<string>", "truncated": <bool>}

| Field       | Meaning |
|-------------|---------|
| `exit`      | Exit status, or -1 if the program did not exit normally. |
| `signal`    | Signal that killed it, or 0.  9 after a timeout. |
| `timed_out` | The wall-clock limit (`-t`) passed and the program was killed. |
| `cpu_limit` | The CPU-time limit (`-c`) was exceeded and the program was killed (SIGXCPU). |
| `stdout`, `stderr` | Captured output as JSON strings (UTF-8 passed through; control characters escaped). |
| `truncated` | Either stream exceeded the `-o` limit and was cut. |

`200` means the request was valid and the program ran — it says nothing
about whether the program succeeded; read `exit`, `signal`, `timed_out`
and `cpu_limit` for that.

## Reply: streaming mode (`accept: text/plain`)

    HTTP/1.1 202 Accepted

and then the connection *is* the program's stdin and stdout until it
exits.  Whatever the client sends after the request is the program's
input; whatever the program prints comes back raw.  stderr goes to the
node's log.  The program's exit status is not reported.  This is the
original hypervm behaviour, kept for interactive and long-running use.

## Error replies

A status line, then close.

| Status | When |
|--------|------|
| `400 Bad Request` | Malformed request line, bad `code-path`, missing `content-type`, bad `stdin-length`, unreadable body, `stdin-length` with streaming, or (GET) file missing. |
| `404 Not Found` | No executable `<vmdir>/hyper-<vm>`, or GET of a missing file. |
| `408 Request Timeout` | The request did not arrive within `-r` seconds. |
| `414 URI Too Long` | Resolved path would not fit in `PATH_MAX`. |
| `415 Unsupported Media Type` | `content-type` is not `application/hyper-<vm>` with a valid `<vm>`. |
| `500 Internal Server Error` | fork/wait failure or `vmexec` misconfigured. |
| `503 Service Unavailable` | The node is at its `-n` connection cap. Try again. |

## What the program sees

    hyper-<vm> <code-file> --hyper <json>

Run under `setrlimit` (CPU, address space, file size, open files, process
count, no core dumps) in its own session, as the node's `-u` user when the
node runs as root.  The code file is world-readable (the program's user
must read it) and lives in `<codedir>`.  Killed with SIGKILL, along with
its whole session, when the wall-clock limit passes.

After the program exits, `vmexec` discards up to 1 MiB of unread client
input for up to 500 ms before closing, so the close doesn't reset the
connection and lose buffered output.

## The `hypercycle` header

In the original design this was the envelope for the surrounding network:
sender, destination, payment, provenance.  The node passes it through
untouched; it belongs to whatever owns authentication — an agent
framework, or the node manager of the original design.  The sample agent
sends `{"agent": ..., "task": ...}`; nothing in the node depends on any
key.
