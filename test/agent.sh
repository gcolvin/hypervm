#!/bin/sh
# Model-in-the-loop test: a real language model writes the programs, the
# node runs them, and the agent feeds failures back.  This is the MVP's
# defining claim, so it gets its own test -- but it needs a model, so it
# is separate from the deterministic smoke test and skips without one.
#
#   OPENAI_BASE_URL=http://localhost:11434/v1 OPENAI_MODEL=qwen2.5-coder:7b make test-agent
#   ANTHROPIC_API_KEY=... make test-agent
#
# Checks: each task's output is exactly right; at least one task needed
# a retry (the feedback loop actually fired); and a task that can't be
# done within the node's limits is refused rather than run forever.
# Models are nondeterministic, so a run can fail on a bad day; a failure
# here means "look", not "broken".
set -u
HERE=$(cd "$(dirname "$0")/.." && pwd)
if [ -z "${OPENAI_BASE_URL:-}" ] && [ -z "${ANTHROPIC_API_KEY:-}" ]; then
   echo "skip: set OPENAI_BASE_URL (+OPENAI_MODEL) or ANTHROPIC_API_KEY to run the model-in-the-loop test"
   exit 0
fi
BIN=$HERE/build
TMP=$(mktemp -d /tmp/hypervm-agent-XXXXXX)
SOCK=$TMP/sock
fails=0
retries=0

cleanup() { kill "$SRV" 2>/dev/null; wait "$SRV" 2>/dev/null; rm -rf "$TMP"; }
trap cleanup EXIT

"$BIN/hypervm" "$SOCK" "$BIN/vmexec" -t 8 -c 5 "$BIN" "$TMP/code" >"$TMP/server.log" 2>&1 &
SRV=$!
i=0; while [ ! -S "$SOCK" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i+1)); done
[ -S "$SOCK" ] || { echo "FAIL: server did not start"; cat "$TMP/server.log"; exit 1; }

# task NAME EXPECTED-OUTPUT STDIN TASK-TEXT
task() {
   name=$1; expected=$2; input=$3; text=$4
   printf '%s' "$input" | python3 "$HERE/sample/llm_agent.py" "$SOCK" "$text" >"$TMP/$name.out" 2>"$TMP/$name.err"
   status=$?
   actual=$(sed -n '/^=== output$/,$p' "$TMP/$name.out" | sed '1d')
   n=$(grep -c '^--- attempt' "$TMP/$name.out")
   [ "$n" -gt 1 ] && retries=$((retries + 1))
   if [ "$status" -eq 0 ] && [ "$actual" = "$expected" ]; then
      echo "ok   $name ($n attempt(s))"
   else
      echo "FAIL $name (exit $status, $n attempt(s))"
      echo "  expected: $expected"
      echo "  actual:   $actual"
      sed 's/^/  | /' "$TMP/$name.out" | tail -30
      fails=$((fails + 1))
   fi
}

task "sort numbers"     "1 2 3"                     "3 1 2
"  "sort the numbers on stdin and print them on one line, space-separated"
task "names by count"   "banana
cherry
apple"                                               "apple 3
banana 12
cherry 7
"  "stdin has one 'name count' pair per line; print the names in descending order of count, one per line"
task "word frequency"   "the 3
cat 2
sat 1"                                               "the cat sat the cat the
"  "count how often each word occurs on stdin; print 'word count' lines, most frequent first, ties broken alphabetically"
task "json field"       "HYPERVM"                   '{"name": "hypervm", "kind": "node"}
'  "stdin is a JSON object; print its 'name' field in upper case"

# A task that is hard to finish within the node's limits and whose answer
# we know, so "exit 0" can be checked rather than trusted: either the node
# stops every attempt, or the model finds a fast enough program AND it is
# right.  The 1,000,000th prime is 15485863; a sieve finds it in well
# under a second, naive trial division does not.
printf '' | python3 "$HERE/sample/llm_agent.py" "$SOCK" "print the 1,000,000th prime number (the first prime is 2)" >"$TMP/limit.out" 2>&1
answer=$(sed -n '/^=== output$/,$p' "$TMP/limit.out" | sed '1d' | tr -d '[:space:]')
n=$(grep -c '^--- attempt' "$TMP/limit.out")
if grep -q "ran past the node's wall-clock limit\|used more CPU time\|killed by signal" "$TMP/limit.out" && [ "$answer" != "15485863" ]; then
   echo "ok   limit: node stopped a too-slow program ($n attempt(s), no answer)"
elif [ "$answer" = "15485863" ]; then
   echo "ok   limit: model found a fast enough program and the answer is right ($n attempt(s))"
else
   echo "FAIL limit: program finished but the answer is wrong ($n attempt(s))"
   echo "  expected: 15485863"; echo "  actual:   $answer"
   tail -20 "$TMP/limit.out"; fails=$((fails + 1))
fi

if [ "$retries" -gt 0 ]; then
   echo "ok   feedback loop fired ($retries task(s) needed a retry)"
else
   echo "note feedback loop never fired: the model got every task right first time, so retry is untested this run"
fi

if [ $fails -eq 0 ]; then echo "[ Success ]"; else echo "[ $fails failures ]"; fi
exit $fails
