#!/usr/bin/env python3
"""
A real agent: a language model writes the code, a hypervm node runs it.

Same loop as sample/agent.py -- ask the model for a program, run it on the
node, read the Result, and on failure hand the traceback back for another
try -- but generate() calls an actual model.  Standard library only.

Which model, from the environment (first match wins):

    ANTHROPIC_API_KEY=...                  Anthropic Messages API
      ANTHROPIC_MODEL (default claude-sonnet-4-20250514)
    OPENAI_BASE_URL=http://localhost:11434/v1   any OpenAI-compatible server
      OPENAI_API_KEY (any string for local servers), OPENAI_MODEL

Usage:

    python3 sample/llm_agent.py ADDRESS "task in English" [< stdin-for-the-program]
    python3 sample/llm_agent.py /tmp/hypervm.sock "print the 20th Fibonacci number"
    echo "3 1 2" | python3 sample/llm_agent.py 127.0.0.1:6666 "sort the numbers on stdin"

Prints the program the model wrote and what the node said about running it.
Exit status is the program's.
"""
import json
import os
import re
import sys
import urllib.request

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "client"))
from hypervm import HyperVM, HyperVMError, Result  # noqa: E402

SYSTEM = (
    "You write small Python 3 programs that run unattended on a sandboxed node: "
    "no network, no packages beyond the standard library, a few seconds of CPU, "
    "input on stdin, results on stdout. Reply with ONE fenced ```python code block "
    "and nothing else. No explanations, no input() prompts, no sys.exit() unless "
    "reporting an error."
)

MAX_ATTEMPTS = 4


# ---- model calls -----------------------------------------------------------------

def _post(url, headers, body):
    req = urllib.request.Request(url, data=json.dumps(body).encode(), method="POST",
                                 headers={"content-type": "application/json", **headers})
    with urllib.request.urlopen(req, timeout=120) as resp:
        return json.load(resp)


def call_anthropic(messages):
    key = os.environ["ANTHROPIC_API_KEY"]
    model = os.environ.get("ANTHROPIC_MODEL", "claude-sonnet-4-20250514")
    out = _post("https://api.anthropic.com/v1/messages",
                {"x-api-key": key, "anthropic-version": "2023-06-01"},
                {"model": model, "max_tokens": 2048, "system": SYSTEM, "messages": messages})
    return "".join(b.get("text", "") for b in out["content"])


def call_openai_compatible(messages):
    base = os.environ["OPENAI_BASE_URL"].rstrip("/")
    key = os.environ.get("OPENAI_API_KEY", "none")
    model = os.environ.get("OPENAI_MODEL", "gpt-4o-mini")
    out = _post(f"{base}/chat/completions", {"authorization": f"Bearer {key}"},
                {"model": model, "messages": [{"role": "system", "content": SYSTEM}] + messages})
    return out["choices"][0]["message"]["content"]


def pick_model():
    if os.environ.get("ANTHROPIC_API_KEY"):
        return call_anthropic, "anthropic/" + os.environ.get("ANTHROPIC_MODEL", "claude-sonnet-4-20250514")
    if os.environ.get("OPENAI_BASE_URL"):
        return call_openai_compatible, os.environ["OPENAI_BASE_URL"] + " " + os.environ.get("OPENAI_MODEL", "gpt-4o-mini")
    sys.exit("set ANTHROPIC_API_KEY, or OPENAI_BASE_URL (+ OPENAI_MODEL) for an OpenAI-compatible server")


def extract_code(text):
    m = re.search(r"```(?:python)?\s*\n(.*?)```", text, re.S)
    return (m.group(1) if m else text).strip() + "\n"


# ---- the agent loop ---------------------------------------------------------------

def solve(vm, call, task, stdin):
    messages = [{"role": "user", "content": task + ("\n\nThe program's stdin will be:\n" + stdin if stdin else "")}]
    last = None
    for attempt in range(1, MAX_ATTEMPTS + 1):
        reply = call(messages)
        code = extract_code(reply)
        print(f"--- attempt {attempt}: the model wrote")
        print("".join("    " + l for l in code.splitlines(True)), end="")
        r = vm.run(code, stdin=stdin, hypercycle={"agent": "llm_agent", "attempt": attempt})
        last = r
        if r.ok:
            print(f"--- node: exit 0")
            return r
        if r.timed_out:
            why = ("it ran past the node's wall-clock limit and was killed. The approach is too slow, "
                   "not merely buggy: use a fundamentally faster algorithm or data structure")
        elif r.cpu_limit:
            why = ("it used more CPU time than the node allows and was killed. The approach is too slow, "
                   "not merely buggy: use a fundamentally faster algorithm or data structure")
        elif r.signal:
            why = f"it was killed by signal {r.signal}, probably a memory or process limit"
        else:
            why = f"it exited with status {r.exit}"
        err = r.stderr.strip()
        print(f"--- node: {why.split('.')[0]}")
        if err:
            print("".join("    " + l for l in (err + "\n").splitlines(True)), end="")
        messages.append({"role": "assistant", "content": reply})
        messages.append({"role": "user", "content":
            f"That program failed: {why}.\n\nstderr:\n{err or '(none)'}\n\nstdout so far:\n{r.stdout or '(none)'}\n\n"
            "Fix it. Reply with one fenced python code block only."})
    return last


def main(argv):
    if len(argv) != 2:
        print(__doc__, file=sys.stderr)
        return 2
    a, task = argv
    address = (a.rsplit(":", 1)[0], int(a.rsplit(":", 1)[1])) if ":" in a and not a.startswith("/") else a
    stdin = "" if sys.stdin.isatty() else sys.stdin.read()
    call, name = pick_model()
    vm = HyperVM(address, timeout=90)
    try:
        vm.run("pass")
    except (OSError, HyperVMError) as e:
        print(f"node at {a} not reachable: {e}", file=sys.stderr)
        return 1
    print(f"model: {name}\nnode:  {a}\ntask:  {task}\n")
    r = solve(vm, call, task, stdin)
    print("\n=== output")
    sys.stdout.write(r.stdout)
    if not r.ok:
        print(f"=== gave up after {MAX_ATTEMPTS} attempts", file=sys.stderr)
    return 0 if r.ok else (124 if r.timed_out else (128 + r.signal if r.signal else r.exit))


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
