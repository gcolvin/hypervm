# hypervm request protocol

One request per connection.  The framing borrows HTTP/1.1 syntax because
every language has tools for it, but this is not HTTP: there is no
keep-alive, no chunked encoding, no response headers, and the connection
stays open as the running program's stdin/stdout after the status line.

## Request

    <METHOD> <code-path> HTTP/1.1
    content-type: application/hyper-<vm>
    content-length: <n>
    hypercycle: <json>
    <blank line>
    <body>

Lines end in `\r\n` or `\n`.  Header names are case-insensitive; a
repeated header takes its last value; unknown headers are ignored; at
most 32 headers; no line longer than 64 KiB.

| Field            | Required | Meaning |
|------------------|----------|---------|
| `METHOD`         | yes      | `POST`, `PUT` or `GET` (below) |
| `code-path`      | yes      | Relative path, chars `[A-Za-z0-9_./-]`, no `..` component. For POST only its basename matters. |
| `content-type`   | yes      | `application/hyper-<vm>`; `<vm>` is `[A-Za-z0-9_-]` and names `<vmdir>/hyper-<vm>`. |
| `content-length` | POST, PUT| Byte length of the body. `-1` or absent: read until the client half-closes. |
| `hypercycle`     | no       | Opaque string, intended to be JSON. Passed to the VM as `--hyper <value>`. Default `{}`. |
| body             | POST, PUT| Source code for the VM. Ignored for GET. |

### Methods

- `POST` — write the body to `<codedir>/<pid>-<basename>`, run it, delete it.
- `PUT`  — write the body to `<codedir>/<code-path>` and stop.  (Parent
  directories are not created; a path with `/` in it only works if the
  directory already exists.)
- `GET`  — run `<codedir>/<code-path>`, which must exist.

## Response

The first line is a status:

| Status | When |
|--------|------|
| `202 Accepted` | Request parsed, code staged, VM about to run (or PUT stored). Not a promise that the code ran or succeeded. |
| `400 Bad Request` | Malformed request line, bad `code-path`, missing `content-type`, unreadable body, or (GET) file missing. |
| `404 Not Found` | No executable `<vmdir>/hyper-<vm>`, or GET of a missing file. |
| `414 URI Too Long` | Resolved path would not fit in `PATH_MAX`. |
| `415 Unsupported Media Type` | `content-type` is not `application/hyper-<vm>` with a valid `<vm>`. |
| `500 Internal Server Error` | fork/wait failure or `vmexec` misconfigured. |

After `202` on POST/GET, whatever the program writes to stdout follows,
and whatever the client sends is the program's stdin.  The connection
closes when the program exits.  Status lines end in `\n`.

`vmexec` exits with the program's exit status (128+signal if killed); the
client doesn't see this since there is no trailer.

## What the VM sees

    hyper-<vm> <code-file> --hyper <json>

with stdin and stdout connected to the client and stderr going to the
server's stderr.  The code file is readable by the VM's user only
(`umask 077`).  After the VM exits, `vmexec` reads and discards up to
1 MiB of any remaining client input for up to 500 ms so that closing the
socket does not reset the connection and lose buffered output.

## The `hypercycle` header

In the original design this was the envelope for the surrounding network:
sender, destination, payment and provenance, eventually to be replaced by
a TODA file carrying the code.  The server only passes it through.  Tests
use `{"src": ..., "dst": ...}`; nothing depends on those keys.
