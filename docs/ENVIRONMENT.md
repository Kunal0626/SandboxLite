# Test environment

The Linux VM that SandboxLite is built and tested in, and the first recorded
result from it. Quote these versions next to any benchmark number.

## VM

Created by `./vm/setup.sh` with Multipass 1.17.0 on an Apple Silicon Mac.
Recorded on 28 December 2026.

| Item | Value |
|---|---|
| Distribution | Ubuntu 24.04.5 LTS |
| Kernel | Linux 6.8.0-155-generic aarch64 |
| CPUs, memory | 2, 2 GB |
| gcc | 13.3.0 |
| glibc | 2.39 |
| libseccomp | 2.5.5 |
| strace | 6.8 |
| Python | 3.12.3 |
| Yama `ptrace_scope` | 1 |

`ptrace_scope` 1 lets a process trace its own descendants but not unrelated
processes. SandboxLite only traces children it forks, so it needs no change to
that setting and no root.

## Baseline result

`make vm-test` copies the working tree into the VM and runs `make check` there
as an ordinary user. On 28 December 2026 it built without warnings and passed:

| Check | Result |
|---|---|
| arch-probe: `getppid` number at entry and exit, exact return value | pass |
| arch-probe: `mmap` number at entry and exit, all six arguments, non-error return | pass |
| hello, untraced | pass |

Added on 29 December 2026, same VM, also passing:

| Check | Result |
|---|---|
| arch-probe: `getppid` redirected to `getpid` returns the child's pid | pass |
| arch-probe: redirecting a dead tracee fails with `ESRCH`, snapshot unchanged | pass |

The redirect check was also run against a deliberately wrong arch layer that
writes only `x8`. The original `getppid` ran and the check failed, as it should.

## Not covered yet

- The x86-64 arch layer has not been run. This VM is aarch64, and ptrace does
  not work under qemu-user emulation.
- `sl_set_retval()` is compiled but no check calls it.
