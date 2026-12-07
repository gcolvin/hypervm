#!/bin/sh
# Smoke test for hypervm.  Run from the repo root after `make`:  sh test/smoke.sh
#
# Starts a server on a local socket with short limits and exercises JSON
# mode (the default), streaming mode, PUT+GET, the resource limits, the
# connection cap, request validation, and Rust if rustc exists.
set -u
HERE=$(cd "$(dirname "$0")/.." && pwd)
BIN=$HERE/build
TMP=$(mktemp -d /tmp/hypervm-test-XXXXXX)
chmod 755 "$TMP"   # the VM user must be able to enter it when the node runs as root
SOCK=$TMP/sock
CODE=$TMP/code
LOG=$TMP/server.log
fails=0

cleanup() { kill "$SRV" 2>/dev/null; wait "$SRV" 2>/dev/null; rm -rf "$TMP"; }
trap cleanup EXIT

# -t 3 wall, -c 2 cpu, -m 256 MB, -p 8 procs, -r 2 s to receive, cap 4 connections
"$BIN/hypervm" -n 4 "$SOCK" "$BIN/vmexec" -t 3 -c 2 -m 256 -p 8 -r 2 "$BIN" "$CODE" >"$LOG" 2>&1 &
SRV=$!
i=0; while [ ! -S "$SOCK" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i+1)); done
[ -S "$SOCK" ] || { echo "FAIL: server did not start"; cat "$LOG"; exit 1; }

# send a raw request file over the socket and print the whole reply
# usage: send FILE
send() {
   python3 -c '
import socket, sys
s = socket.socket(socket.AF_UNIX); s.connect(sys.argv[1])
s.sendall(open(sys.argv[2], "rb").read()); s.shutdown(socket.SHUT_WR)
data = b""
while True:
    c = s.recv(65536)
    if not c: break
    data += c
sys.stdout.buffer.write(data)' "$SOCK" "$1"
}

# run CODE [STDIN] through JSON mode via the client module; prints the JSON
run() {
   python3 "$HERE/client/hypervm.py" --json "$SOCK" "$1" "${2:-}"
}

# extract a field from JSON on stdin; strings are printed without a trailing
# newline added, and $(...) strips trailing newlines anyway, so expectations
# below are written without them
field() { python3 -c 'import json,sys; v=json.load(sys.stdin)[sys.argv[1]]; sys.stdout.write(v if isinstance(v,str) else (str(v).lower() if isinstance(v,bool) else str(v)))' "$1"; }

# build a request file: request METHOD PATH VM BODY [STDIN] [EXTRA-HEADERS] > file
request() {
   len=$(printf '%s' "$4" | wc -c | tr -d ' ')
   printf '%s %s HTTP/1.1\r\ncontent-type: application/hyper-%s\r\ncontent-length: %s\r\nhypercycle: {"src": "smoke", "dst": "%s"}\r\n' "$1" "$2" "$3" "$len" "$2"
   if [ -n "${5:-}" ]; then slen=$(printf '%s' "$5" | wc -c | tr -d ' '); printf 'stdin-length: %s\r\n' "$slen"; fi
   [ -n "${6:-}" ] && printf '%s\r\n' "$6"
   printf '\r\n%s%s' "$4" "${5:-}"
}

check() {  # check NAME EXPECTED ACTUAL
   if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1"; echo "  expected: $2"; echo "  actual:   $3"; fails=$((fails+1)); fi
}

# ---- JSON mode (default) ----------------------------------------------------

out=$(run 'print("Hello World!")')
check "json: hello stdout"      "Hello World!" "$(printf '%s' "$out" | field stdout)"
check "json: exit 0"            "0"     "$(printf '%s' "$out" | field exit)"
check "json: temp file removed" ""      "$(ls "$CODE" 2>/dev/null)"

out=$(run 'import sys; [sys.stdout.write(l.upper()) for l in sys.stdin]' 'one
two
')
check "json: stdin delivered"   "ONE
TWO" "$(printf '%s' "$out" | field stdout)"

out=$(run 'import sys; print("oops", file=sys.stderr); sys.exit(3)')
check "json: nonzero exit"      "3"     "$(printf '%s' "$out" | field exit)"
check "json: stderr captured"   "oops" "$(printf '%s' "$out" | field stderr)"

out=$(run 'raise ValueError("bad")')
check "json: traceback in stderr" "yes" "$(printf '%s' "$out" | field stderr | grep -q 'ValueError: bad' && echo yes)"
check "json: traceback exit 1"  "1"     "$(printf '%s' "$out" | field exit)"

out=$(python3 -c '
import sys; sys.path.insert(0, sys.argv[1]); from hypervm import HyperVM
r = HyperVM(sys.argv[2]).run("import sys, json; print(json.loads(sys.argv[2])[\"dst\"])", hypercycle={"src": "smoke", "dst": "node-7"})
sys.stdout.write(r.stdout)' "$HERE/client" "$SOCK")
check "json: hypercycle header reaches VM" "node-7" "$out"

out=$(run 'print("\"quoted\" \\ tab\there \x01")')
check "json: escaping round-trips" '"quoted" \ tab	here '"$(printf '\001')" "$(printf '%s' "$out" | field stdout)"

# ---- limits -----------------------------------------------------------------

out=$(run 'while True: pass')
check "limit: cpu loop stopped"     "yes" "$(printf '%s' "$out" | python3 -c 'import json,sys; r=json.load(sys.stdin); print("yes" if r["cpu_limit"] or r["timed_out"] else "no")')"

out=$(run 'import time; time.sleep(30)')
check "limit: wall timeout"         "true" "$(printf '%s' "$out" | field timed_out)"
check "limit: killed by SIGKILL"    "9"    "$(printf '%s' "$out" | field signal)"

if [ "$(uname)" != Darwin ]; then
out=$(run 'x = bytearray(1 << 30); print("allocated")')
check "limit: memory hog refused"   "no"  "$(printf '%s' "$out" | field stdout | grep -q allocated && echo yes || echo no)"
else
echo "skip limit: memory hog refused (RLIMIT_AS not applied on macOS)"
fi

out=$(run 'import os
n = 0
try:
    for i in range(200):
        if os.fork() == 0: os._exit(0)
        n += 1
except OSError: pass
print(n)')
check "limit: fork bomb contained"  "yes" "$(printf '%s' "$out" | python3 -c 'import json,sys; r=json.load(sys.stdin); print("yes" if r["timed_out"] or int((r["stdout"] or "0").strip() or 0) < 200 else "no")')"

out=$(run 'print("x" * (2 << 20))')
check "limit: oversize output truncated" "true" "$(printf '%s' "$out" | field truncated)"

# ---- streaming mode ---------------------------------------------------------

request POST thru.py python 'import sys
for line in sys.stdin: sys.stdout.write(line.upper())
' "" "accept: text/plain" >"$TMP/thru.http"
out=$(printf 'one\ntwo\n' | "$BIN/vmclient" "$SOCK" "$TMP/thru.http" 2>"$TMP/err")
check "stream: stdin/stdout through socket" "ONE
TWO" "$out"

# ---- PUT / GET --------------------------------------------------------------

request PUT keep.py python 'print("stored")
' >"$TMP/put.http"
check "put: 202"            "HTTP/1.1 202 Accepted" "$(send "$TMP/put.http" | head -1 | tr -d '\r')"
check "put: file present"   "keep.py" "$(ls "$CODE")"
request GET keep.py python "" >"$TMP/get.http"
check "get: runs stored code" "stored" "$(send "$TMP/get.http" | sed '1,/^\r$/d' | field stdout)"

# ---- validation -------------------------------------------------------------

status() { send "$1" | head -1 | tr -d '\r'; }
request POST ../escape.py python "" >"$TMP/bad1.http"
check "reject .. in code path"        "HTTP/1.1 400 Bad Request"            "$(status "$TMP/bad1.http")"
request POST x.py nosuchvm "" >"$TMP/bad2.http"
check "reject unknown VM"             "HTTP/1.1 404 Not Found"              "$(status "$TMP/bad2.http")"
request POST x.py 'python; rm -rf /' "" >"$TMP/bad3.http"
check "reject bad VM name"            "HTTP/1.1 415 Unsupported Media Type" "$(status "$TMP/bad3.http")"

# a client that connects and says nothing is cut off
out=$(python3 -c '
import socket, sys, time
s = socket.socket(socket.AF_UNIX); s.connect(sys.argv[1])
s.sendall(b"POST x.py HTTP/1.1\r\n")   # never finishes the headers
print(s.makefile("rb").readline().decode().strip())' "$SOCK")
check "reject idle client (408)"      "HTTP/1.1 408 Request Timeout" "$out"

# connection cap: hold 4 slots with sleepers, the 5th gets 503
python3 - "$SOCK" <<'PY' > "$TMP/cap.out"
import socket, sys, time
sock = sys.argv[1]
body = b"import time; time.sleep(2)"
req = (b"POST s.py HTTP/1.1\r\ncontent-type: application/hyper-python\r\ncontent-length: %d\r\n\r\n" % len(body)) + body
held = []
for i in range(4):
    s = socket.socket(socket.AF_UNIX); s.connect(sock); s.sendall(req); held.append(s)
time.sleep(0.5)
s = socket.socket(socket.AF_UNIX); s.connect(sock); s.sendall(req)
print(s.makefile("rb").readline().decode().strip())
PY
check "connection cap (503)"          "HTTP/1.1 503 Service Unavailable" "$(cat "$TMP/cap.out")"
sleep 2.5   # let the sleepers finish before the next tests

# ---- Rust (proof of concept) ------------------------------------------------

# Informational only: hyper-rust is a proof of concept, and rustc now runs
# under the same limits as the program (CPU, file size, process count),
# which it may well exceed.  That is the point -- compiling untrusted code
# needs its own sandbox and budget -- so this reports but never fails.
if command -v rustc >/dev/null 2>&1; then
   request POST hello.rs rust 'fn main() { println!("Hello from Rust"); }
' >"$TMP/rust.http"
   out=$(send "$TMP/rust.http" | sed '1,/^\r$/d')
   if [ "$(printf '%s' "$out" | field stdout 2>/dev/null)" = "Hello from Rust" ]; then
      echo "info rust POC: compiled and ran under program limits"
   else
      echo "info rust POC: did not run under program limits (expected; exit=$(printf '%s' "$out" | field exit 2>/dev/null) signal=$(printf '%s' "$out" | field signal 2>/dev/null) timed_out=$(printf '%s' "$out" | field timed_out 2>/dev/null))"
   fi
else
   echo "info rust POC: skipped (no rustc)"
fi

if [ $fails -eq 0 ]; then echo "[ Success ]"; else echo "[ $fails failures ]"; echo "--- server log:"; tail -40 "$LOG"; fi
exit $fails
