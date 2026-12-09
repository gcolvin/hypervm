"""
hypervm client and runtime library.  Standard library only.

As a client, from outside the node:

    from hypervm import HyperVM
    vm = HyperVM("/tmp/hypervm.sock")          # or ("127.0.0.1", 6666)
    r = vm.run('print("hi")')                  # POST: run once
    r.exit, r.stdout, r.stderr, r.timed_out    # 0, "hi\\n", "", False
    r.self, r.children, r.budget               # the run's name, what it started, what it was granted

    name = vm.put(code)                        # PUT: store; the name is the hash of the code
    r = vm.get(name, stdin="...")              # GET: run stored code
    vm.put(code, identity=ident)               # bind an identity (32 hex) to the code
    vm.send(ident, message)                    # SEND: run it with the message as stdin
    vm.send(run_name, message)                 # SEND: a message to a live run's mailbox

    for chunk in vm.stream(code, stdin=...):   # raw streaming mode
        ...

As the runtime library, from inside a program the node is running:

    import hypervm
    hypervm.self()                             # my name
    hypervm.parent()                           # who started me, or None
    hypervm.budget()                           # what I was granted
    r = hypervm.run(code)                      # a child run; blocks for its Result
    child = hypervm.spawn(code)                # a child run in the background
    hypervm.send(child.name, b"hello")         # it is waiting when the child first looks
    child.result()                             # its Result
    msg = hypervm.receive(timeout=5)           # the next message on my name, or None
    msg.headers, msg.body, msg.name
    msg = hypervm.receive(some_name)           # on any name I hold
    name, msg = hypervm.select([a, b], timeout=5)   # the first message on any of them: choice
    reply = hypervm.call(name, "request")      # send, and wait for the reply to me: a rendezvous
    hypervm.reply(msg, "response")             # answer a message, so the caller's call() returns

Command line:

    python3 hypervm.py [--json] ADDRESS CODE [STDIN]
    python3 hypervm.py ADDRESS -f script.py

See PROTOCOL.md for the wire format this wraps.
"""
import json
import os
import secrets
import socket
import sys
import threading
import time
from dataclasses import dataclass, field
from typing import Callable, Dict, Iterator, Optional, Sequence, Tuple, Union

Address = Union[str, Tuple[str, int]]


@dataclass
class Result:
    exit: int
    signal: int
    timed_out: bool       # killed at the wall-clock limit
    cpu_limit: bool       # killed at the CPU-time limit
    stdout: str
    stderr: str
    truncated: bool
    self: str = ""        # the run's name
    children: int = 0     # runs it started
    budget: dict = field(default_factory=dict)   # wall, cpu, mem, procs as granted

    @property
    def ok(self) -> bool:
        return self.exit == 0 and not self.signal and not self.timed_out and not self.cpu_limit


@dataclass
class Message:
    name: str             # the message's own name: the hash of its file
    headers: Dict[str, str]
    body: bytes

    @classmethod
    def parse(cls, filename: str, data: bytes) -> "Message":
        head, sep, body = data.partition(b"\r\n\r\n")
        if not sep:
            head, sep, body = data.partition(b"\n\n")
        headers = {}
        for line in head.decode("utf-8", "replace").splitlines():
            k, _, v = line.partition(":")
            if k.strip():
                headers[k.strip().lower()] = v.strip()
        return cls(filename.partition("-")[2] or filename, headers, body)

    @property
    def sender(self) -> Optional[str]:
        return self.headers.get("from")

    @property
    def text(self) -> str:
        return self.body.decode("utf-8", "replace")


class HyperVMError(Exception):
    """The server refused the request; .status is the HTTP status line."""
    def __init__(self, status: str):
        super().__init__(status)
        self.status = status


def mint() -> str:
    """A fresh name: 32 hex characters, unguessable."""
    return secrets.token_hex(16)


def _budget_header(budget: Optional[dict]) -> Optional[str]:
    if not budget:
        return None
    return " ".join("%s=%d" % (k, int(v)) for k, v in budget.items())


class HyperVM:
    def __init__(self, address: Address, vm: str = "python", timeout: Optional[float] = 60.0,
                 sender: Optional[str] = None):
        """
        address: a Unix socket path, or (host, port) for TCP.
        vm:      the hyper-<vm> executable to run code with.
        timeout: socket timeout in seconds; should exceed the server's -t.
        sender:  a self-name to send as `from`, so runs started here are
                 children of that run (the runtime library sets it).
        """
        self.address = address
        self.vm = vm
        self.timeout = timeout
        self.sender = sender

    # ---- public API ----------------------------------------------------------

    def run(self, code: str, stdin: str = "", name: str = "code.py",
            hypercycle: Optional[dict] = None, budget: Optional[dict] = None,
            self_name: Optional[str] = None) -> Result:
        """POST code, run it now, return the Result.  self_name names the run."""
        return self._request("POST", name, code.encode(), stdin.encode(), hypercycle,
                             budget=budget, self_name=self_name)

    def put(self, code: str, identity: Optional[str] = None) -> str:
        """Store code; returns its name, the SHA-256 of its bytes.  With an
        identity (32 hex), binds the identity to it too."""
        return self._request("PUT", identity or "-", code.encode(), b"", None)

    def get(self, name: str, stdin: str = "", hypercycle: Optional[dict] = None,
            budget: Optional[dict] = None, self_name: Optional[str] = None) -> Result:
        """Run stored code: a hash, or an identity bound to one."""
        return self._request("GET", name, b"", stdin.encode(), hypercycle,
                             budget=budget, self_name=self_name)

    def send(self, name: str, message: Union[bytes, str], hypercycle: Optional[dict] = None,
             budget: Optional[dict] = None, **headers: str) -> str:
        """A message to a name.  To a live run, it lands in its mailbox and
        the run reads it; to an identity, the node runs what the identity
        is bound to with the message as stdin.  Returns the message's
        name (the hash of what landed), or the run's name for an identity."""
        if isinstance(message, str):
            message = message.encode()
        return self._request("SEND", name, message, b"", hypercycle, budget=budget, extra=headers)

    def stream(self, code: str, stdin: Optional[bytes] = None, name: str = "code.py",
               hypercycle: Optional[dict] = None) -> Iterator[bytes]:
        """
        Streaming mode: yields the program's stdout as it arrives.  stdin,
        if given, is sent after the request and the write side closed; for
        interactive use, open the socket yourself (see _connect/_headers).
        """
        s = self._connect()
        try:
            s.sendall(self._headers("POST", name, len(code.encode()), 0, hypercycle, stream=True) + code.encode())
            if stdin is not None:
                s.sendall(stdin)
            s.shutdown(socket.SHUT_WR)
            f = s.makefile("rb")
            status = f.readline().decode().strip()
            if not status.startswith("HTTP/1.1 202"):
                raise HyperVMError(status)
            while True:
                chunk = f.read1(65536) if hasattr(f, "read1") else f.read(65536)
                if not chunk:
                    return
                yield chunk
        finally:
            s.close()

    # ---- wire ----------------------------------------------------------------

    def _connect(self) -> socket.socket:
        if isinstance(self.address, str):
            s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        else:
            s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        s.settimeout(self.timeout)
        try:
            s.connect(self.address)
        except OSError:
            s.close()
            raise
        return s

    def _headers(self, method: str, name: str, body_len: int, stdin_len: int,
                 hypercycle: Optional[dict], stream: bool = False, budget: Optional[dict] = None,
                 self_name: Optional[str] = None, extra: Optional[Dict[str, str]] = None) -> bytes:
        h = [f"{method} {name} HTTP/1.1",
             f"content-type: application/hyper-{self.vm}",
             f"content-length: {body_len}"]
        if stdin_len:
            h.append(f"stdin-length: {stdin_len}")
        if stream:
            h.append("accept: text/plain")
        if hypercycle is not None:
            h.append("hypercycle: " + json.dumps(hypercycle, separators=(",", ":")))
        if self.sender:
            h.append("from: " + self.sender)
        if self_name:
            h.append("self: " + self_name)
        b = _budget_header(budget)
        if b:
            h.append("budget: " + b)
        for k, v in (extra or {}).items():
            h.append(f"{k.replace('_', '-')}: {v}")
        return ("\r\n".join(h) + "\r\n\r\n").encode()

    def _request(self, method: str, name: str, body: bytes, stdin: bytes,
                 hypercycle: Optional[dict], budget: Optional[dict] = None,
                 self_name: Optional[str] = None, extra: Optional[Dict[str, str]] = None):
        s = self._connect()
        try:
            s.sendall(self._headers(method, name, len(body), len(stdin), hypercycle,
                                    budget=budget, self_name=self_name, extra=extra) + body + stdin)
            s.shutdown(socket.SHUT_WR)
            f = s.makefile("rb")
            status = f.readline().decode().strip()
            headers = {}
            while True:
                line = f.readline()
                if line in (b"\r\n", b"\n", b""):
                    break
                k, _, v = line.decode().partition(":")
                headers[k.strip().lower()] = v.strip()
            if status.startswith("HTTP/1.1 202"):
                return headers.get("location", "")
            if not status.startswith("HTTP/1.1 200"):
                raise HyperVMError(status)
            length = headers.get("content-length")
            data = f.read(int(length)) if length is not None else f.read()
            d = json.loads(data)
            return Result(d["exit"], d["signal"], d["timed_out"], d.get("cpu_limit", False),
                          d["stdout"], d["stderr"], d["truncated"],
                          d.get("self", ""), d.get("children", 0), d.get("budget", {}))
        finally:
            s.close()


# ---- the runtime library: inside a program the node is running ----------------

def self() -> Optional[str]:
    """My name, or None outside a node."""
    return os.environ.get("HYPERVM_SELF")


def parent() -> Optional[str]:
    """The run that started me, or None."""
    return os.environ.get("HYPERVM_PARENT")


def names() -> Optional[str]:
    """The store: the directory that holds mailboxes and stored code."""
    return os.environ.get("HYPERVM_NAMES")


def mailbox(name: Optional[str] = None) -> str:
    """The mailbox directory of a name I hold; mine by default."""
    return os.path.join(names() or "", name or self() or "")


def budget() -> dict:
    """What I was granted: wall, cpu, mem, procs."""
    b = {}
    for tok in os.environ.get("HYPERVM_BUDGET", "").split():
        k, _, v = tok.partition("=")
        if v.isdigit():
            b[k] = int(v)
    return b


_remaining = {k: v for k, v in budget().items() if k in ("cpu", "procs")}


def _share(asked: Optional[dict]) -> Optional[dict]:
    """The budget to ask for a child.  The node would give a child all of
    my remaining budget, which is right for one child and wrong for two;
    so, asked nothing, give half of what I think I have left, and keep
    count.  An explicit budget is sent as given."""
    if not _remaining:
        return asked
    give = dict(asked or {})
    for k in ("cpu", "procs"):
        if k not in give:
            give[k] = max(1, _remaining[k] // 2)
        _remaining[k] = max(0, _remaining[k] - give[k])
    return give


def node(vm: str = "python", timeout: Optional[float] = None) -> HyperVM:
    """The node I am running on, as a client, sending as me.  Raises if
    the node gave me no name for itself (a TCP node under the jail)."""
    address = os.environ.get("HYPERVM_NODE")
    if not address:
        raise RuntimeError("no node name in this environment")
    return HyperVM(_parse_address(address), vm, timeout, sender=self())


def run(code: str, stdin: str = "", budget: Optional[dict] = None,
        self_name: Optional[str] = None, **kw) -> Result:
    """A child run; blocks for its Result."""
    return node().run(code, stdin, budget=_share(budget), self_name=self_name, **kw)


def put(code: str, identity: Optional[str] = None) -> str:
    return node().put(code, identity)


def get(name: str, stdin: str = "", budget: Optional[dict] = None, **kw) -> Result:
    return node().get(name, stdin, budget=_share(budget), **kw)


def send(name: str, message: Union[bytes, str], **kw) -> str:
    """A message to a name I hold."""
    return node().send(name, message, **kw)


class Child:
    """A run started in the background.  .name is its name from the
    start, so it can be sent to before it has looked; .result() waits."""
    def __init__(self, name: str, thread: threading.Thread):
        self.name = name
        self._thread = thread
        self._result: Optional[Result] = None
        self._error: Optional[BaseException] = None

    def result(self, timeout: Optional[float] = None) -> Result:
        self._thread.join(timeout)
        if self._error:
            raise self._error
        if self._result is None:
            raise TimeoutError("child %s still running" % self.name)
        return self._result


def spawn(code: str, stdin: str = "", budget: Optional[dict] = None,
          self_name: Optional[str] = None, **kw) -> Child:
    """A child run that runs while I go on; its name is known at once."""
    name = self_name or mint()
    vm = node()
    share = _share(budget)

    def go():
        try:
            child._result = vm.run(code, stdin, budget=share, self_name=name, **kw)
        except BaseException as e:      # noqa: B902 - handed to result()
            child._error = e
    t = threading.Thread(target=go, daemon=True)
    child = Child(name, t)
    t.start()
    # the mailbox exists once the node has accepted the request; wait for it
    box = mailbox(name)
    for _ in range(200):
        if os.path.isdir(box) or not t.is_alive():
            break
        time.sleep(0.01)
    return child


def _claim(box: str, entry: str, match: Optional[Callable[[Message], bool]] = None) -> Optional[Message]:
    """Take one message from a mailbox, by renaming it into mine: the
    claim is atomic, so two readers never take one message.  With match,
    the message is read first and taken only if match says so.  None if
    it was gone, or did not match."""
    src = os.path.join(box, entry)
    if match is not None:
        try:
            with open(src, "rb") as f:
                peek = Message.parse(entry, f.read())
        except OSError:
            return None                 # someone else took it
        if not match(peek):
            return None
    dst = os.path.join(mailbox(), ".claimed-%d-%s" % (os.getpid(), entry))
    try:
        os.rename(src, dst)
    except OSError:
        return None                     # someone else took it
    with open(dst, "rb") as f:
        data = f.read()
    os.unlink(dst)
    return Message.parse(entry, data)


def _entries(box: str) -> Optional[list]:
    """A mailbox's messages, oldest first; None if the name is dead."""
    try:
        return sorted(e for e in os.listdir(box) if not e.startswith("."))
    except FileNotFoundError:
        return None


def receive(name: Optional[str] = None, timeout: Optional[float] = None,
            poll: float = 0.05, match: Optional[Callable[[Message], bool]] = None) -> Optional[Message]:
    """The next message on a name I hold, mine by default; with match, the
    next one match accepts.  Returns None when the time is up, or when
    the name is dead."""
    box = mailbox(name)
    deadline = None if timeout is None else time.monotonic() + timeout
    while True:
        entries = _entries(box)
        if entries is None:
            return None
        for e in entries:
            m = _claim(box, e, match)
            if m is not None:
                return m
        if deadline is not None and time.monotonic() >= deadline:
            return None
        time.sleep(poll)


def select(names: Sequence[str], timeout: Optional[float] = None, poll: float = 0.05,
           match: Optional[Callable[[Message], bool]] = None) -> Optional[Tuple[str, Message]]:
    """The next message on any of several names I hold: input-guarded
    choice.  Returns (name, message), or None when the time is up or
    every name is dead.  Names are tried in turn from a rotating start,
    so none starves; the claim is the commit, so two selectors never
    take one message."""
    boxes = [(n, mailbox(n)) for n in names]
    deadline = None if timeout is None else time.monotonic() + timeout
    start = 0
    while True:
        alive = False
        for i in range(len(boxes)):
            n, box = boxes[(start + i) % len(boxes)]
            entries = _entries(box)
            if entries is None:
                continue
            alive = True
            for e in entries:
                m = _claim(box, e, match)
                if m is not None:
                    return n, m
        if not alive or (deadline is not None and time.monotonic() >= deadline):
            return None
        start += 1
        time.sleep(poll)


def call(name: str, message: Union[bytes, str], timeout: Optional[float] = None,
         **headers: str) -> Optional[Message]:
    """Send to a name and wait for the answer: a rendezvous, or a request.
    The answer is the first message on my name whose re: header names
    what the send returned (the message's name; for an actor, its run's
    name), which is what reply() sets.  None when the time is up."""
    tag = send(name, message, **headers)
    return receive(timeout=timeout, match=lambda m: m.headers.get("re") == tag)


def reply(message: Optional[Message], answer: Union[bytes, str], **headers: str) -> str:
    """Answer a message: to its sender, marked re: its name, which is what
    the sender's call() waits for.  An actor answering its stdin passes
    None: the answer goes to its parent, marked re: the actor's run."""
    if message is None:
        return send(parent(), answer, re=self(), **headers)
    return send(message.sender, answer, re=message.name, **headers)


# ---- command line -------------------------------------------------------------

def _parse_address(a: str) -> Address:
    if ":" in a and not a.startswith("/"):
        host, _, port = a.rpartition(":")
        return (host, int(port))
    return a


def main(argv) -> int:
    as_json = False
    if argv and argv[0] == "--json":
        as_json = True
        argv = argv[1:]
    if len(argv) < 2:
        print(__doc__, file=sys.stderr)
        return 2
    address = _parse_address(argv[0])
    if argv[1] == "-f":
        code = open(argv[2]).read()
        stdin = argv[3] if len(argv) > 3 else ""
    else:
        code = argv[1]
        stdin = argv[2] if len(argv) > 2 else ""
    try:
        r = HyperVM(address).run(code, stdin)
    except HyperVMError as e:
        print(e.status, file=sys.stderr)
        return 1
    if as_json:
        print(json.dumps(r.__dict__))
        return 0
    sys.stdout.write(r.stdout)
    sys.stderr.write(r.stderr)
    if r.timed_out:
        print("[timed out]", file=sys.stderr)
    return 124 if r.timed_out else (128 + r.signal if r.signal else r.exit)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
