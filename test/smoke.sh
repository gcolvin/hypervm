#!/bin/sh
# Smoke test for hypervm: start a server on a local socket, exercise
# POST, PUT+GET and streaming with the Python VM, and Rust if rustc exists.
# Run from the repo root after `make`:   sh test/smoke.sh
set -u
HERE=$(cd "$(dirname "$0")/.." && pwd)
TMP=$(mktemp -d /tmp/hypervm-test-XXXXXX)
SOCK=$TMP/sock
CODE=$TMP/code
LOG=$TMP/server.log
fails=0

cleanup() { kill "$SRV" 2>/dev/null; wait "$SRV" 2>/dev/null; rm -rf "$TMP"; }
trap cleanup EXIT

"$HERE/hypervm" "$SOCK" "$HERE/vmexec" "$HERE" "$CODE" >"$LOG" 2>&1 &
SRV=$!
i=0; while [ ! -S "$SOCK" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i+1)); done
[ -S "$SOCK" ] || { echo "FAIL: server did not start"; cat "$LOG"; exit 1; }

# request METHOD PATH VM BODY  -> writes an exact message on stdout
request() {
   len=$(printf '%s' "$4" | wc -c | tr -d ' ')
   printf '%s %s HTTP/1.1\r\ncontent-type: application/hyper-%s\r\ncontent-length: %s\r\nhypercycle: {"src": "smoke", "dst": "%s"}\r\n\r\n' "$1" "$2" "$3" "$len" "$2"
   printf '%s' "$4"
}

check() {  # check NAME EXPECTED ACTUAL
   if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1"; echo "  expected: $2"; echo "  actual:   $3"; fails=$((fails+1)); fi
}

# 1. POST runs code now
body='print("Hello World!")
'
request POST hello.py python "$body" >"$TMP/post.http"
out=$("$HERE/vmclient" "$SOCK" "$TMP/post.http" </dev/null 2>"$TMP/err")
check "POST python hello" "Hello World!" "$out"
check "POST temp file removed" "" "$(ls "$CODE" 2>/dev/null)"

# 2. POST streams stdin through the VM
body='import sys
for line in sys.stdin: sys.stdout.write(line.upper())
'
request POST thru.py python "$body" >"$TMP/thru.http"
out=$(printf 'one\ntwo\n' | "$HERE/vmclient" "$SOCK" "$TMP/thru.http" 2>"$TMP/err")
check "POST streaming stdin" "ONE
TWO" "$out"

# 3. hypercycle header reaches the VM
body='import sys, json
print(json.loads(sys.argv[2])["dst"])
'
request POST hdr.py python "$body" >"$TMP/hdr.http"
out=$("$HERE/vmclient" "$SOCK" "$TMP/hdr.http" </dev/null 2>"$TMP/err")
check "hypercycle header passed as --hyper" "hdr.py" "$out"

# 4. PUT stores, GET runs
body='print("stored")
'
request PUT keep.py python "$body" >"$TMP/put.http"
out=$("$HERE/vmclient" "$SOCK" "$TMP/put.http" </dev/null 2>"$TMP/err")
check "PUT stores code" "" "$out"
check "PUT file present" "keep.py" "$(ls "$CODE")"
request GET keep.py python "" >"$TMP/get.http"
out=$("$HERE/vmclient" "$SOCK" "$TMP/get.http" </dev/null 2>"$TMP/err")
check "GET runs stored code" "stored" "$out"

# 4b. a client that sends more than content-length still gets its output
{ request POST extra.py python 'print("ok")'; printf '\n\n'; } >"$TMP/extra.http"
out=$("$HERE/vmclient" "$SOCK" "$TMP/extra.http" </dev/null 2>"$TMP/err")
check "excess input drained, output intact" "ok" "$out"

# 5. bad requests are refused (read the raw status line, bypassing vmclient)
status() {  # status MESSAGE-FILE -> first response line
   python3 -c '
import socket, sys
s = socket.socket(socket.AF_UNIX); s.connect(sys.argv[1])
s.sendall(open(sys.argv[2], "rb").read()); s.shutdown(socket.SHUT_WR)
print(s.makefile("rb").readline().decode().strip())' "$SOCK" "$1"
}
request POST ../escape.py python "" >"$TMP/bad1.http"
check "reject .. in code path" "HTTP/1.1 400 Bad Request" "$(status "$TMP/bad1.http")"
request POST x.py nosuchvm "" >"$TMP/bad2.http"
check "reject unknown VM" "HTTP/1.1 404 Not Found" "$(status "$TMP/bad2.http")"
request POST x.py 'python; rm -rf /' "" >"$TMP/bad3.http"
check "reject VM name with bad characters" "HTTP/1.1 415 Unsupported Media Type" "$(status "$TMP/bad3.http")"

# 6. Rust, if available
if command -v rustc >/dev/null 2>&1; then
   body='fn main() { println!("Hello from Rust"); }
'
   request POST hello.rs rust "$body" >"$TMP/rust.http"
   out=$("$HERE/vmclient" "$SOCK" "$TMP/rust.http" </dev/null 2>"$TMP/err")
   check "POST rust hello" "Hello from Rust" "$out"
else
   echo "skip POST rust hello (no rustc)"
fi

if [ $fails -eq 0 ]; then echo "[ Success ]"; else echo "[ $fails failures ]"; echo "--- server log:"; cat "$LOG"; fi
exit $fails
