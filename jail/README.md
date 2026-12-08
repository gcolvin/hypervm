# jail — running programs under nsjail

`vmexec -j jail/nsjail.cfg ...` runs every program inside
[nsjail](https://github.com/google/nsjail) instead of directly.  Linux only.
Off unless `-j` is given; nothing else changes.

What the jail adds to vmexec's own limits:

| Concern | Without `-j` | With `-j` |
|---------|--------------|-----------|
| Filesystem | The host's, as the VM's uid sees it | Read-only `/usr`, `/lib`, `/bin`; the one code file; the store at `/names` (mode 0711: open what you hold a name for, list nothing); the VMs' cache at `/cache`, shared by every run; the node's socket at `/node`; empty `/tmp` and `/dev`; nothing else |
| Network | The host's | None (`clone_newnet`) |
| Other processes | Visible, signalable if same uid | None (`clone_newpid`); `/proc` shows only the program |
| Identity | vmexec's `-u` user, or the node's | uid 65534 in a user namespace |
| Syscalls | All | Kafel seccomp policy in the config; dangerous ones return EPERM |
| Limits | setrlimit from vmexec | Both: the run's budget as nsjail's rlimits, vmexec's outside as backstop; with `-g`, memory and processes as cgroup limits on the whole subtree |

## How vmexec drives it

    nsjail --config jail/nsjail.cfg \
           --bindmount_ro <codedir>/<file>:/code/<file> \
           --bindmount <codedir>:/names \
           --bindmount <codedir>/.cache:/cache \
           --bindmount <socket>:/node \
           --env HYPERVM_SELF=... --env HYPERVM_NAMES=/names --env HYPERVM_NODE=/node ... \
           --rlimit_cpu <budget> --rlimit_as <budget> --rlimit_nproc <-p> \
           [--cgroup_mem_max <budget> --cgroup_pids_max <budget>]      (with -g)
           --time_limit <seconds to the run's deadline> \
           -- /vms/hyper-<vm> /code/<file> --hyper <json>

The config does the namespaces, the filesystem and the seccomp policy;
vmexec adds what is per run: the code file, the store, the node's
socket (a Unix socket; a TCP node gives jailed programs no node name),
the environment that names them, and the budget.  Inside the jail the
VM binary is at `/vms/hyper-<vm>` and the runtime library at
`/vms/lib/hypervm.py`, so the config must mount VMDIR there — it binds
`/hypervm/vms` by default, which is where `sample/Dockerfile` puts them.
Running elsewhere, change that `mount` line or bind your VMDIR to `/vms`.

A VM's toolchain must be reachable inside the jail: `python3`, `rustc`
and `cc`, `wasmtime` under `/usr`, since that is what the jail mounts.

`-g` tells vmexec the jail has cgroups.  Then a run's memory and
process budget are cgroup limits on its whole subtree, which is the
only way those two divide for real (`RLIMIT_AS` is per process and
`RLIMIT_NPROC` per user).  A child's cgroup is not nested under its
parent's; each run is capped by what it was granted.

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
write outside `/tmp`, is still killed at the limits, holds the node at
`/node` and the store at `/names`, can run and message a child through
them, and cannot list the store.  Skips unless `nsjail` is installed.

## Hardening further

- Replace the deny-list seccomp policy with an allow-list for the Python
  VM.  Set `seccomp_log: true`, run the test suite and a few real
  programs, and build the list from the log.
- Cap `/tmp` smaller; cap `max_cpus`.
- Bind only the Python directories under `/usr` rather than all of it.
