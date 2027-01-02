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
| x86-64 cross gcc, libc headers | 13.3.0, 2.39 |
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

Added on 30 December 2026, same VM, also passing:

| Check | Result |
|---|---|
| arch-probe: a replaced `getppid` return value is what the child receives | pass |
| arch-probe: a cancelled `close` gives the child -1 and `EPERM` | pass |
| arch-probe: closing the same descriptor again succeeds, so the cancelled call did not run | pass |
| arch-probe: setting the return value of a dead tracee fails with `ESRCH`, snapshot unchanged | pass |

These were also run against three deliberately wrong arch layers, and each one
failed: a return value changed only in the snapshot, a syscall number written
only to `x8`, and a snapshot not restored after a failed write. With the second,
the child still saw `EPERM` although the `close` had run. Only the second
`close` exposed it.

On this kernel a cancelled call does not return `ENOSYS`. A `close(3)` whose
number was set to -1 came back with 3, its own first argument, because aarch64
keeps argument 0 and the return value in `x0` and the kernel leaves it alone. A
tracer must therefore always set the return value of a call it blocks.

Added on 31 December 2026, same VM, also passing:

| Check | Result |
|---|---|
| cross-x86_64: the probe and the x86-64 arch layer build with `-Werror` into an x86-64 binary | pass |
| cross-test: a wrong register, a missing function, a wrong signature or a warning fails the build | pass |
| cross-test: a missing cross-compiler, or one without libc headers, is reported by name | pass |

`make vm-test` now runs these after `make check`. They were also run against
three deliberately wrong Makefiles, and each one failed: `-Werror` removed,
compiler errors ignored, and the aarch64 layer built in place of the x86-64 one.

A VM created before this date has the cross-compiler but not its libc headers,
because Ubuntu only recommends that package. Re-run `./vm/setup.sh` to add it.

Added on 1 January 2027, same VM, also passing:

| Check | Result |
|---|---|
| probe-test: `make check` fails for four wrong aarch64 arch layers, each at the expected check | pass |
| probe-test: `make check` fails when a test program exits with an error | pass |

`make vm-test` now runs these too.

Added on 2 January 2027, same VM, also passing:

| Check | Result |
|---|---|
| seccomp_install: an ordinary user can install a seccomp-bpf filter, and it blocks `getppid` with `EPERM` | pass |
| probe-test: `make check` fails for a filter that blocks nothing and for one the kernel rejects | pass |

`make check` also passes in a container with Docker's default settings. The
settings tried are in [ARCHITECTURE.md](ARCHITECTURE.md#running-in-docker).

## x86-64 in CI

This VM is aarch64 and ptrace does not work under qemu-user emulation, so the
x86-64 arch layer runs in GitHub Actions instead, on every push to `main` and
every pull request. The workflow is `.github/workflows/ci.yml` and uses GitHub's
`ubuntu-24.04` x86-64 runners.

The [first run](https://github.com/Kunal0626/SandboxLite/actions/runs/53107384719),
on 1 January 2027, was also the first time the x86-64 layer was run at all:

| Check | Result |
|---|---|
| make check, on the runner | pass |
| make probe-test: `make check` fails for four wrong x86-64 arch layers, each at the expected check | pass |
| make cross-test | pass |
| make docker-test: `make check` in the Dockerfile's image | pass |

Two of the wrong layers also show what the x86-64 kernel does:

- With the return value written to `rdx` instead of `rax`, the cancelled `close`
  gave the child `ENOSYS`. That is what `src/arch.h` says a cancelled call
  returns on x86-64 when the tracer does not replace it.
- With the syscall number read from `rax` instead of `orig_rax`, the probe got
  -38, which is `-ENOSYS`, at the entry stop. So that mistake is visible at entry
  too, not only at exit as the comments in `src/` used to say.
