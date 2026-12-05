#!/usr/bin/env python3
"""
A sample agent: the thing that sits "behind a framework" and ships code to
a hypervm node.

It plays the model's part with a fixed script rather than a real LLM, so it
runs anywhere, but the loop is the real one: generate code for a task, run
it on the node, read stdout/stderr/exit, and on failure feed the traceback
back and try again.  Swap generate() for a call to your model.

    python3 sample/agent.py 127.0.0.1:6666        # against the Docker node
    python3 sample/agent.py /tmp/hypervm.sock     # against a local server
"""
import json
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "client"))
from hypervm import HyperVM, HyperVMError, Result  # noqa: E402


# ---- the "model" -------------------------------------------------------------
# Three tasks.  The second deliberately produces a buggy first attempt so the
# retry path runs; the third exceeds the node's limits so the timeout shows.

TASKS = [
    {
        "task": "Sum the numbers on stdin, one per line.",
        "stdin": "3\n4\n5\n",
        "attempts": [
            "import sys\nprint(sum(int(l) for l in sys.stdin if l.strip()))\n",
        ],
    },
    {
        "task": "Parse the JSON on stdin and print the 'name' field, upper-cased.",
        "stdin": '{"name": "hypervm", "kind": "node"}\n',
        "attempts": [
            "import sys, json\nd = json.loads(sys.stdin.read())\nprint(d['Name'].upper())\n",   # KeyError
            "import sys, json\nd = json.loads(sys.stdin.read())\nprint(d['name'].upper())\n",
        ],
    },
    {
        "task": "Compute primes forever (will hit the node's time limit).",
        "stdin": "",
        "attempts": [
            "n = 2\nwhile True:\n    n += 1\n",
        ],
    },
]


def generate(task: str, history: list) -> str:
    """Stand-in for a model call.  history is [(code, Result), ...] so far."""
    t = next(t for t in TASKS if t["task"] == task)
    i = min(len(history), len(t["attempts"]) - 1)
    return t["attempts"][i]


# ---- the agent loop -------------------------------------------------------------

def solve(vm: HyperVM, task: dict, max_attempts: int = 3) -> Result:
    history = []
    for attempt in range(1, max_attempts + 1):
        code = generate(task["task"], history)
        print(f"  attempt {attempt}:")
        for line in code.rstrip().splitlines():
            print(f"    | {line}")
        r = vm.run(code, stdin=task["stdin"], hypercycle={"agent": "sample", "task": task["task"][:40]})
        history.append((code, r))
        if r.timed_out or r.cpu_limit:
            print(f"    -> stopped by the node's {'wall-clock' if r.timed_out else 'CPU'} limit; giving up")
            return r
        if r.ok:
            print(f"    -> ok: {r.stdout.strip()!r}")
            return r
        last = r.stderr.strip().splitlines()[-1] if r.stderr.strip() else f"exit {r.exit}"
        print(f"    -> failed ({last}); feeding it back")
    return history[-1][1]


def main(argv):
    if len(argv) != 1:
        print(__doc__, file=sys.stderr)
        return 2
    a = argv[0]
    address = (a.rsplit(":", 1)[0], int(a.rsplit(":", 1)[1])) if ":" in a and not a.startswith("/") else a
    vm = HyperVM(address, timeout=90)

    # is the node up?
    try:
        r = vm.run("print('ready')")
    except (OSError, HyperVMError) as e:
        print(f"node at {a} not reachable: {e}", file=sys.stderr)
        return 1
    print(f"node at {a}: {r.stdout.strip()}\n")

    failures = 0
    for task in TASKS:
        print(f"task: {task['task']}")
        r = solve(vm, task)
        if not r.ok:
            failures += 1
        print()
    print(f"{len(TASKS) - failures} of {len(TASKS)} tasks succeeded "
          f"(the last one is meant to fail: it shows the node enforcing its limits)")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
