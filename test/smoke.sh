#!/bin/sh
# Smoke test for hypervm.  Run from the repo root after `make`:  sh test/smoke.sh
#
# Starts a server on a local socket with short limits and exercises JSON
# mode (the default), streaming mode, PUT+GET by hash, identities, names
# (self, mailboxes, SEND, from), budgets, the resource limits, the
# connection cap, request validation, Rust if rustc exists, and wasm if
# wasmtime exists.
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

# -t 3 wall, -c 20 cpu (trees of runs divide it), -m 256 MB, -p 32 procs,
# -r 2 s to receive, cap 8 connections (trees of runs hold several)
"$BIN/hypervm" -n 8 "$SOCK" "$BIN/vmexec" -t 3 -c 20 -m 256 -p 32 -r 2 "$BIN" "$CODE" >"$LOG" 2>&1 &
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

# the children stay alive: the cap is on live processes (whether a zombie
# counts depends on the kernel), and vmexec kills what a run leaves behind
out=$(run 'import os, time
n = 0
try:
    for i in range(200):
        if os.fork() == 0: time.sleep(60); os._exit(0)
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

# ---- PUT / GET by hash, identities ------------------------------------------

request PUT - python 'print("stored")
' >"$TMP/put.http"
HASH=$(printf 'print("stored")\n' | python3 -c 'import hashlib,sys; print(hashlib.sha256(sys.stdin.buffer.read()).hexdigest())')
check "put: 202"            "HTTP/1.1 202 Accepted" "$(send "$TMP/put.http" | head -1 | tr -d '\r')"
check "put: location is the hash" "location: $HASH" "$(send "$TMP/put.http" | grep '^location:' | tr -d '\r')"
check "put: file named by hash" "$HASH" "$(ls "$CODE")"
request GET "$HASH" python "" >"$TMP/get.http"
check "get: runs stored code" "stored" "$(send "$TMP/get.http" | sed '1,/^\r$/d' | field stdout)"
request GET 0000000000000000000000000000000000000000000000000000000000000000 python "" >"$TMP/get0.http"
check "get: unknown hash is 404" "HTTP/1.1 404 Not Found" "$(send "$TMP/get0.http" | head -1 | tr -d '\r')"
request PUT keep.py python 'print("stored")
' >"$TMP/putname.http"
check "put: a chosen name is refused" "HTTP/1.1 400 Bad Request" "$(send "$TMP/putname.http" | head -1 | tr -d '\r')"
request GET "$HASH" python 'ignored code' 'fed' >"$TMP/getbody.http"
check "get: body bytes are skipped, stdin follows" "stored" "$(send "$TMP/getbody.http" | sed '1,/^\r$/d' | field stdout)"

# ---- the message form: no request line -------------------------------------

# The headers say what the message is, and the reply is a message too.
# PROTOCOL.md "The message form".
message() {  # message HEADERS BODY
   len=$(printf '%s' "$2" | wc -c | tr -d ' ')
   printf '%s\r\ncontent-length: %s\r\n\r\n%s' "$1" "$len" "$2"
}
header() { sed '/^\r$/q' | tr -d '\r' | sed -n "s/^$1: //p"; }   # a reply header's value
message 'content-type: application/hyper-python
name: hi.py' 'print("message form", __file__.endswith("-hi.py"))' >"$TMP/m1.msg"
out=$(send "$TMP/m1.msg")
check "message: a run with no request line, named"  "message form True" "$(printf '%s' "$out" | sed '1,/^\r$/d' | field stdout)"
check "message: the reply is a message, status first" "status: 200 OK" "$(printf '%s' "$out" | head -1 | tr -d '\r')"
message 'store: -
content-type: application/hyper-python' 'import sys; print("kept", sys.stdin.read().strip())
' >"$TMP/m2.msg"
KHASH=$(printf 'import sys; print("kept", sys.stdin.read().strip())\n' | python3 -c 'import hashlib,sys; print(hashlib.sha256(sys.stdin.buffer.read()).hexdigest())')
status_location() { tr -d '\r' | awk '/^status:/{s=$2" "$3} /^location:/{l=$2} END{print s" "l}'; }
check "message: store is PUT"            "202 Accepted $KHASH" "$(send "$TMP/m2.msg" | status_location)"
message "to: $KHASH
content-type: application/hyper-python" 'the body' >"$TMP/m3.msg"
check "message: to a hash runs it, the body as stdin" "kept the body" "$(send "$TMP/m3.msg" | sed '1,/^\r$/d' | field stdout)"
IDENT=0123456789abcdef0123456789abcdef
message "store: $IDENT
content-type: application/hyper-python" 'import sys; print("actor got", sys.stdin.read().strip())
' >"$TMP/m4.msg"
check "message: store under an identity" "202 Accepted" "$(send "$TMP/m4.msg" | header status)"
message "to: $IDENT
reply: wait
content-type: application/hyper-python" 'ping' >"$TMP/m5.msg"
check "message: to an identity, reply: wait, is GET" "actor got ping" "$(send "$TMP/m5.msg" | sed '1,/^\r$/d' | field stdout)"
message "to: $IDENT
content-type: application/hyper-python" 'ping' >"$TMP/m6.msg"
check "message: to an identity is an actor send"   "202 Accepted 32" "$(send "$TMP/m6.msg" | status_location | awk '{print $1" "$2" "length($3)}')"
message 'to: nowhere' 'x' >"$TMP/m7.msg"
check "message: a bad name is 400, as a message" "status: 400 Bad Request" "$(send "$TMP/m7.msg" | head -1 | tr -d '\r')"
check "message: the HTTP form's reply carries status too" "status: 200 OK" "$(send "$TMP/get.http" | sed -n 2p | tr -d '\r')"

# an identity: a name bound to a hash, rebindable, one run at a time
python3 - "$SOCK" "$HERE/client" "$CODE" "$TMP" <<'PY' >"$TMP/names.out" 2>&1
import sys, os, time, threading, json
sock, client, codedir, tmp = sys.argv[1:5]
sys.path.insert(0, client)
from hypervm import HyperVM, HyperVMError, mint
fails = 0
def check(name, expected, actual):
    global fails
    if expected == actual: print("ok   " + name)
    else: print("FAIL " + name); print("  expected: %r" % (expected,)); print("  actual:   %r" % (actual,)); fails += 1
vm = HyperVM(sock)
ident = mint()
code1 = 'import sys; print("first", sys.stdin.read().strip())\n'
code2 = 'import sys; print("second", sys.stdin.read().strip())\n'
h1 = vm.put(code1, identity=ident)
check("identity: bound to the hash", h1, os.readlink(os.path.join(codedir, ident)))
check("identity: get runs it", "first a", vm.get(ident, "a").stdout.strip())
vm.put(code2, identity=ident)
check("identity: rebind (become)", "second b", vm.get(ident, "b").stdout.strip())
# SEND to an identity runs it with the message as stdin, one at a time
log = os.path.join(tmp, "actor.log"); open(log, "w").close(); os.chmod(log, 0o666)
actor = ('import sys, time\nd = sys.stdin.read().strip()\n'
         'open(%r, "a").write("start " + d + "\\n"); time.sleep(0.4); open(%r, "a").write("end " + d + "\\n")\n') % (log, log)
vm.put(actor, identity=ident)
ts = [threading.Thread(target=vm.send, args=(ident, "m%d" % i)) for i in (1, 2)]
[t.start() for t in ts]; [t.join() for t in ts]
time.sleep(1.5)
lines = open(log).read().split("\n")[:4]
check("identity: SEND runs it, in turn", ["start", "end", "start", "end"], [l.split()[0] for l in lines])
check("identity: both messages ran", ["m1", "m2"], sorted(set(l.split()[1] for l in lines)))

# names: self, children, mailboxes, from
r = vm.run('print("x")')
check("names: a run has a self-name", 32, len(r.self))
check("names: the Result reports the budget", {"wall": 3, "cpu": 20, "mem": 256, "procs": 32}, r.budget)
r = vm.run('import hypervm, os\nprint(hypervm.self() == os.environ["HYPERVM_SELF"], hypervm.parent())\n', self_name="a" * 32)
check("names: self header names the run", "a" * 32, r.self)
check("names: the program knows its name", "True None", r.stdout.strip())
try:
    vm.run("print(1)", self_name=ident); check("names: self in use is 409", "409", "no error")
except HyperVMError as e:
    check("names: self in use is 409", "HTTP/1.1 409 Conflict", e.status)
try:
    vm.send(mint(), b"x"); check("names: SEND to a dead name is 404", "404", "no error")
except HyperVMError as e:
    check("names: SEND to a dead name is 404", "HTTP/1.1 404 Not Found", e.status)
try:
    HyperVM(sock, sender=mint()).run("print(1)"); check("names: from that is no run is 400", "400", "no error")
except HyperVMError as e:
    check("names: from that is no run is 400", "HTTP/1.1 400 Bad Request", e.status)

# a program runs a child, names one and sends to it first, siblings talk,
# and two runs receive on one name
r = vm.run("""import hypervm
r = hypervm.run("print(6*7)")
print(r.stdout.strip(), r.self != hypervm.self())
c = hypervm.spawn("import hypervm\\nm = hypervm.receive(timeout=2)\\nprint(m.text, m.sender == hypervm.parent())")
hypervm.send(c.name, "hello child")
print(c.result().stdout.strip())
a = hypervm.spawn("import hypervm\\nm = hypervm.receive(timeout=2)\\nprint(m.text, m.sender)")
b = hypervm.spawn("import hypervm\\nhypervm.send(%r, 'ping')" % a.name)
print(a.result().stdout.strip() == "ping " + b.name)
hypervm.send(hypervm.self(), "one"); hypervm.send(hypervm.self(), "two")
kids = [hypervm.spawn("import hypervm\\nm = hypervm.receive(hypervm.parent(), timeout=2)\\nprint(m.text if m else None)") for _ in range(2)]
print(sorted(k.result().stdout.strip() for k in kids))
""")
lines = r.stdout.strip().split("\n")
check("names: a program runs a child", "42 True", lines[0] if lines else r.stderr)
check("names: a creator names its child and sends first", "hello child True", lines[1] if len(lines) > 1 else r.stderr)
check("names: siblings send and receive", "True", lines[2] if len(lines) > 2 else r.stderr)
check("names: two receivers on one name, each message once", "['one', 'two']", lines[3] if len(lines) > 3 else r.stderr)
check("names: the Result counts the children", 6, r.children)
check("names: mailboxes die with their runs", [], [e for e in os.listdir(codedir) if os.path.isdir(os.path.join(codedir, e)) and not e.startswith(".")])

# budgets divide
r = vm.run("""import hypervm, json
a = hypervm.run("print(1)", budget={"wall": 100, "cpu": 2, "procs": 100})
b = hypervm.run("print(2)", budget={"cpu": 18})
c = hypervm.run("print(3)", budget={"cpu": 5})
print(json.dumps([a.budget["wall"] <= 3, a.budget["cpu"], a.budget["procs"], b.budget["cpu"], c.budget["cpu"], c.cpu_limit]))
""")
check("budget: a child cannot outlive its parent, and asks are clamped", "[true, 2, 32, 18, 0, true]", r.stdout.strip() or r.stderr)
r = vm.run("import time; time.sleep(5)", budget={"wall": 1})
check("budget: an outer request may ask for less", (1, True), (r.budget.get("wall"), r.timed_out))

# the calculi (DESIGN.md Appendix B): choice across names, a rendezvous,
# an actor answering a call, and a barrier
r = vm.run("""import hypervm
me = hypervm.self()
chan = hypervm.spawn("import time; time.sleep(1.5)")              # a second channel I hold: a sleeper's mailbox
hypervm.spawn("import hypervm, time\\ntime.sleep(0.3); hypervm.send(%r, 'a')" % me)
hypervm.spawn("import hypervm, time\\ntime.sleep(0.1); hypervm.send(%r, 'b')" % chan.name)
got = [hypervm.select([me, chan.name], timeout=2) for _ in range(2)]
print([("me" if n == me else "chan", m.text) for n, m in got])
server = hypervm.spawn("import hypervm\\nm = hypervm.receive(timeout=2)\\nhypervm.reply(m, m.text.upper())")
print(hypervm.call(server.name, "ping", timeout=2).text)
""")
lines = r.stdout.strip().split("\n")
check("calculi: select is input-guarded choice across names", "[('chan', 'b'), ('me', 'a')]", lines[0] if lines else r.stderr)
check("calculi: call and reply are a rendezvous", "PING", lines[1] if len(lines) > 1 else r.stderr)
ident2 = mint()
vm.put('import sys, hypervm\nhypervm.reply(None, "pong " + sys.stdin.read().strip())\n', identity=ident2)
r = vm.run("import hypervm\nm = hypervm.call(%r, 'x', timeout=2)\nprint(m.text if m else None)" % ident2)
check("calculi: an actor answers a call", "pong x", r.stdout.strip() or r.stderr)
r = vm.run("""import hypervm, time
coord = hypervm.spawn("import hypervm\\nn = int(hypervm.receive(timeout=2).text)\\nwaiting = [hypervm.receive(timeout=2) for _ in range(n)]\\nfor m in waiting: hypervm.reply(m, 'go')")
hypervm.send(coord.name, "3")
party = "import hypervm, time\\nt = time.monotonic(); m = hypervm.call(%r, 'ready', timeout=2)\\nprint(m.text if m else None, time.monotonic() - t)"
kids = [hypervm.spawn(party % coord.name) for _ in range(2)]
time.sleep(0.6)
kids.append(hypervm.spawn(party % coord.name))
outs = [k.result().stdout.split() for k in kids]
print(sorted(o[0] for o in outs), min(float(o[1]) for o in outs[:2]) >= 0.5)
""")
check("calculi: a barrier holds the early until the last arrives", "['go', 'go', 'go'] True", r.stdout.strip() or r.stderr)
sys.exit(fails)
PY
nfails=$?
cat "$TMP/names.out"
fails=$((fails + nfails))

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

# connection cap: hold 8 slots with sleepers, the 9th gets 503
python3 - "$SOCK" <<'PY' > "$TMP/cap.out"
import socket, sys, time
sock = sys.argv[1]
body = b"import time; time.sleep(2)"
req = (b"POST s.py HTTP/1.1\r\ncontent-type: application/hyper-python\r\ncontent-length: %d\r\n\r\n" % len(body)) + body
held = []
for i in range(8):
    s = socket.socket(socket.AF_UNIX); s.connect(sock); s.sendall(req); held.append(s)
time.sleep(0.5)
s = socket.socket(socket.AF_UNIX); s.connect(sock)
try: s.sendall(req)
except BrokenPipeError: pass      # the node may answer and close before the request is in
print(s.makefile("rb").readline().decode().strip())
PY
check "connection cap (503)"          "HTTP/1.1 503 Service Unavailable" "$(cat "$TMP/cap.out")"
sleep 2.5   # let the sleepers finish before the next tests

# ---- Rust, native, walled ---------------------------------------------------

# hyper-rust compiles with rustc inside the request's budget, with no std,
# no unsafe and the runtime in lib/rust as the only door, and caches the
# binary by the source's hash.  rustc needs more than the limits above, so
# this runs a second node with limits that let it compile.  Needs rustc on
# the PATH; skips otherwise.
if command -v rustc >/dev/null 2>&1; then
   SOCK2=$TMP/sock2
   "$BIN/hypervm" -n 4 "$SOCK2" "$BIN/vmexec" -t 120 -c 120 -m 4096 -p 64 -r 2 "$BIN" "$TMP/code2" >"$TMP/server2.log" 2>&1 &
   SRV2=$!
   i=0; while [ ! -S "$SOCK2" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i+1)); done
   python3 - "$SOCK2" "$HERE/client" "$TMP/code2" <<'PY' >"$TMP/rust.out" 2>&1
import sys, os, time, hashlib
sock, client, codedir = sys.argv[1:4]
sys.path.insert(0, client)
from hypervm import HyperVM
fails = 0
def check(name, expected, actual):
    global fails
    if expected == actual: print("ok   " + name)
    else: print("FAIL " + name); print("  expected: %r" % (expected,)); print("  actual:   %r" % (actual,)); fails += 1
vm = HyperVM(sock, vm="rust", timeout=300)
src = """extern crate alloc;
use alloc::vec::Vec;
use hypervm::{println, read_to_string, env};
fn main() {
    let input = read_to_string();
    let mut words: Vec<&str> = input.split_whitespace().collect();
    words.sort();
    println!("{:?} self={}", words, env("HYPERVM_SELF").map(|s| s.len()).unwrap_or(0));
}
"""
t = time.time(); r = vm.run(src, name="sort.rs", stdin="c a b"); first = time.time() - t
check("rust: compiles and runs, with stdin and the environment", ('["a", "b", "c"] self=32\n', 0), (r.stdout, r.exit))
if r.exit != 0: print("  stderr:   %r" % (r.stderr[-800:],))
h = hashlib.sha256(src.encode()).hexdigest()
check("rust: the binary is cached by the source's hash", True, os.access(os.path.join(codedir, ".cache", "rust", h), os.X_OK))
t = time.time(); r = vm.run(src, name="sort.rs", stdin="z y"); second = time.time() - t
check("rust: the second run does not compile", (True, '["y", "z"] self=32\n'), (second < first / 2, r.stdout))
r = vm.run('fn main() { let x: i32 = "no"; }\n', name="bad.rs")
check("rust: a compile error reaches the client, on the right line", True, r.exit == 1 and "mismatched types" in r.stderr and "program.rs:1:" in r.stderr)
walls = [("unsafe",     'fn main() { unsafe { let p = 0 as *const u8; let _ = *p; } }', "usage of an `unsafe` block"),
         ("std",        'use std::net::TcpStream; fn main() { let _ = TcpStream::connect("1.2.3.4:80"); }', "cannot find module or crate `std`"),
         ("extern",     'extern "C" { fn socket(a: i32, b: i32, c: i32) -> i32; } fn main() { unsafe { socket(2,1,0); } }', "usage of an `unsafe` block"),
         ("global_asm", 'core::arch::global_asm!(".quad 0"); fn main() {}', "usage of `core::arch::global_asm`"),
         ("no_mangle",  '#[no_mangle] pub extern "C" fn getpid() -> i32 { 7 } fn main() {}', "declaration of a `no_mangle` function"),
         ("allow",      '#![allow(unsafe_code)] fn main() { unsafe { core::arch::asm!("nop"); } }', "incompatible with previous forbid")]
for name, bad, msg in walls:
    r = vm.run(bad, name="wall.rs")
    check("rust: the wall holds against " + name, (1, True), (r.exit, msg in r.stderr))
r = vm.run('fn main() { panic!("boom {}", 1); }\n', name="panic.rs")
check("rust: a panic is exit 101 with its message", (101, True), (r.exit, "boom 1" in r.stderr))
sys.exit(fails)
PY
   nfails=$?
   cat "$TMP/rust.out"
   [ "$nfails" -eq 0 ] || { echo "--- rust node log:"; tail -20 "$TMP/server2.log"; }
   fails=$((fails + nfails))
   kill "$SRV2" 2>/dev/null; wait "$SRV2" 2>/dev/null
else
   echo "info rust VM: skipped (no rustc)"
fi

# ---- WebAssembly, metered ---------------------------------------------------

# hyper-wasm turns the budget's cpu seconds into wasmtime fuel, which is
# deterministic: the same program on the same input uses the same fuel
# on any machine.  Needs wasmtime on the PATH; skips otherwise.
if command -v wasmtime >/dev/null 2>&1; then
   request POST hello.wat wasm "$(cat "$HERE/test/hello.wat")
" >"$TMP/wasm.http"
   out=$(send "$TMP/wasm.http" | sed '1,/^\r$/d')
   check "wasm: a WASI program runs" "hello from wasm" "$(printf '%s' "$out" | field stdout)"
   check "wasm: exit 0" "0" "$(printf '%s' "$out" | field exit)"
   python3 - "$SOCK" "$HERE/client" "$HERE/test/burn.wat" <<'PY' >"$TMP/wasm.out" 2>&1
import sys
sock, client, burn = sys.argv[1:4]
sys.path.insert(0, client)
from hypervm import HyperVM
vm = HyperVM(sock, vm="wasm")
fails = 0
r = vm.run(open(burn).read(), name="burn.wat", budget={"cpu": 1})
ok = r.exit == 134 and "fuel" in r.stderr and not r.timed_out and not r.cpu_limit
fails += not ok
print(("ok   " if ok else "FAIL ") + "wasm: fuel runs out before the CPU limit (exit %d, timed_out %s, cpu_limit %s)" % (r.exit, r.timed_out, r.cpu_limit))
grow = '(module (func (export "_start") (memory.grow (i32.const 2000)) drop) (memory 1))'
r = vm.run(grow, name="grow.wat", budget={"mem": 64})
ok = r.exit != 0 and "grow" in r.stderr
fails += not ok
print(("ok   " if ok else "FAIL ") + "wasm: growing memory past the budget traps (exit %d)" % r.exit)
sys.exit(fails)
PY
   nfails=$?
   cat "$TMP/wasm.out"
   fails=$((fails + nfails))
else
   echo "info wasm VM: skipped (no wasmtime)"
fi

if [ $fails -eq 0 ]; then echo "[ Success ]"; else echo "[ $fails failures ]"; echo "--- server log:"; tail -40 "$LOG"; fi
exit $fails
