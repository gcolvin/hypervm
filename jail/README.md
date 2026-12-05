# jail — running programs under nsjail

`vmexec -j jail/nsjail.cfg ...` runs every program inside
[nsjail](https://github.com/google/nsjail) instead of directly.  Linux only.
Off unless `-j` is given; nothing else changes.

What the jail adds to vmexec's own limits:

| Concern | Without `-j` | With `-j` |
|---------|--------------|-----------|
| Filesystem | The host's, as the VM's uid sees it | Read-only `/usr`, `/lib`, `/bin`; the one code file; empty `/tmp` and `/dev`; nothing else |
| Network | The host's | None (`clone_newnet`) |
| Other processes | Visible, signalable if same uid | None (`clone_newpid`); `/proc` shows only the program |
| Identity | vmexec's `-u` user, or the node's | uid 65534 in a user namespace |
| Syscalls | All | Kafel seccomp policy in the config; dangerous ones return EPERM |
| Limits | setrlimit from vmexec | Both: nsjail's from the config, vmexec's outside as backstop |

## How vmexec drives it

    nsjail --config jail/nsjail.cfg \
           --bindmount_ro <codedir>/<file>:/code/<file> \
           --time_limit <vmexec -t> \
           -- /vms/hyper-<vm> /code/<file> --hyper <json>

The config does nearly everything; vmexec adds only the code file's bind
mount and the wall-clock limit per run.  Inside the jail the VM binary is
at `/vms/hyper-<vm>`, so the config must mount VMDIR there — it binds
`/hypervm/vms` by default, which is where `sample/Dockerfile` puts them.
Running elsewhere, change that `mount` line or bind your VMDIR to `/vms`.

## Requirements

- `nsjail` on `PATH`.  No distro packages: build from source
  (`git clone https://github.com/google/nsjail && make`), needing
  protobuf, libnl-3 and libnl-route-3 dev packages, flex and bison.
  `sample/Dockerfile` does this.
- User namespaces enabled (`/proc/sys/kernel/unprivileged_userns_clone`
  = 1 on older Debian/Ubuntu; default on most current kernels).  If the
  node runs as root, nsjail can use them regardless.
- The host's `/usr` holds `python3`.  The jail reuses it read-only.

## Testing

    make test-jail

runs `test/jail.sh`: the program cannot read `/etc/shadow` or the node's
own files, cannot open a network socket, sees no other processes, cannot
write outside `/tmp`, and is still killed at the limits.  Skips unless
`nsjail` is installed.

## Hardening further

- Replace the deny-list seccomp policy with an allow-list for the Python
  VM.  Set `seccomp_log: true`, run the test suite and a few real
  programs, and build the list from the log.
- Cap `/tmp` smaller; cap `max_cpus`.
- Bind only the Python directories under `/usr` rather than all of it.
