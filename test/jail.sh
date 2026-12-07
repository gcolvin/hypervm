#!/bin/sh
# Jail test: with -j, a program cannot reach what the jail hides.  Linux
# with nsjail installed; skips otherwise.  Run after `make`: make test-jail
set -u
HERE=$(cd "$(dirname "$0")/.." && pwd)
command -v nsjail >/dev/null 2>&1 || { echo "skip: nsjail not installed"; exit 0; }
[ "$(uname)" = Linux ] || { echo "skip: nsjail is Linux only"; exit 0; }
BIN=$HERE/build
TMP=$(mktemp -d /tmp/hypervm-jail-XXXXXX)
SOCK=$TMP/sock
fails=0
cleanup() { kill "$SRV" 2>/dev/null; wait "$SRV" 2>/dev/null; rm -rf "$TMP"; }
trap cleanup EXIT

# the jail expects VM binaries at /hypervm/vms; bind ours there via the
# config's --bindmount_ro from the command line is per-run, so instead point
# the jail at a copy under a path we control by overriding with a tiny cfg
cp "$HERE/jail/nsjail.cfg" "$TMP/nsjail.cfg"
mkdir -p "$TMP/vms" && cp "$BIN/hyper-python" "$TMP/vms/" && cp -r "$BIN/lib" "$TMP/vms/"
sed -i "s|src: \"/hypervm/vms\"|src: \"$TMP/vms\"|" "$TMP/nsjail.cfg"

"$BIN/hypervm" "$SOCK" "$BIN/vmexec" -t 5 -j "$TMP/nsjail.cfg" "$BIN" "$TMP/code" >"$TMP/server.log" 2>&1 &
SRV=$!
i=0; while [ ! -S "$SOCK" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i+1)); done
[ -S "$SOCK" ] || { echo "FAIL: server did not start"; cat "$TMP/server.log"; exit 1; }

run() { python3 "$HERE/client/hypervm.py" --json "$SOCK" "$1" "${2:-}"; }
field() { python3 -c 'import json,sys; v=json.load(sys.stdin)[sys.argv[1]]; sys.stdout.write(v if isinstance(v,str) else (str(v).lower() if isinstance(v,bool) else str(v)))' "$1"; }
check() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1"; echo "  expected: $2"; echo "  actual:   $3"; fails=$((fails+1)); fi; }

out=$(run 'print("hello from the jail")')
check "jail: program runs"           "hello from the jail" "$(printf '%s' "$out" | field stdout)"
check "jail: exit 0"                 "0" "$(printf '%s' "$out" | field exit)"

out=$(run 'import os; print(os.getuid())')
check "jail: uid is nobody"          "65534" "$(printf '%s' "$out" | field stdout)"

out=$(run 'import os; print(os.path.exists("/etc/shadow"), os.path.exists("/home"), os.path.exists("'"$HERE"'/vmexec.c"))')
check "jail: host files invisible"   "False False False" "$(printf '%s' "$out" | field stdout)"

out=$(run 'import socket
try:
    s = socket.create_connection(("127.0.0.1", 9), timeout=1); print("connected")
except OSError as e:
    print("refused:", type(e).__name__)')
check "jail: no network"             "yes" "$(printf '%s' "$out" | field stdout | grep -q refused && echo yes)"

out=$(run 'import os; print(sorted(int(p) for p in os.listdir("/proc") if p.isdigit()))')
check "jail: no other processes"     "[1]" "$(printf '%s' "$out" | field stdout)"

out=$(run 'open("/tmp/x", "w").write("ok"); print(open("/tmp/x").read())')
check "jail: /tmp writable"          "ok" "$(printf '%s' "$out" | field stdout)"

out=$(run 'try:
    open("/usr/x", "w"); print("wrote")
except OSError as e:
    print("denied")')
check "jail: /usr read-only"         "denied" "$(printf '%s' "$out" | field stdout)"

out=$(run 'import time; time.sleep(30)')
check "jail: wall limit still kills" "yes" "$(printf '%s' "$out" | python3 -c 'import json,sys; r=json.load(sys.stdin); print("yes" if r["timed_out"] or r["signal"] else "no")')"

out=$(run 'import os
try:
    os.unshare(os.CLONE_NEWNET); print("unshared")
except OSError as e:
    print("blocked")')
check "jail: seccomp blocks unshare" "blocked" "$(printf '%s' "$out" | field stdout)"

# the names a jailed program holds: the node at /node, the store at /names
out=$(run 'import os, hypervm
print(os.environ["HYPERVM_NODE"], os.environ["HYPERVM_NAMES"], os.path.isdir(hypervm.mailbox()))')
check "jail: the node and the store are mounted" "/node /names True" "$(printf '%s' "$out" | field stdout)"
out=$(run 'import hypervm
c = hypervm.spawn("import hypervm\nprint(hypervm.receive(timeout=3).text)")
hypervm.send(c.name, "through the jail")
print(c.result().stdout.strip())')
check "jail: a program runs and messages a child" "through the jail" "$(printf '%s' "$out" | field stdout)"
out=$(run 'import os
try:
    print(sorted(os.listdir("/names")))
except OSError as e:
    print("unlistable")')
check "jail: the store cannot be listed" "unlistable" "$(printf '%s' "$out" | field stdout)"

if [ $fails -eq 0 ]; then echo "[ Success ]"; else echo "[ $fails failures ]"; echo "--- server log:"; tail -30 "$TMP/server.log"; fi
exit $fails
