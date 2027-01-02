# Architecture

How SandboxLite is put together and why. This file grows with the code: it
describes only what exists today, which is the arch layer, its checks, and the
environments they run in. The tracer is not written yet.

## The arch layer

A tracer asks three questions each time a traced program stops at a system call:
which call is it, what are the arguments, and what did it return. The answers
are in CPU registers, and each architecture uses different ones:

| | x86-64 | aarch64 |
|---|---|---|
| Syscall number | `orig_rax` | `x8` |
| Arguments 0 to 5 | `rdi` `rsi` `rdx` `r10` `r8` `r9` | `x0` to `x5` |
| Return value | `rax` | `x0` |

Only `src/arch.h`, `src/arch_x86_64.c` and `src/arch_aarch64.c` know this. The
rest of the program calls the functions in `arch.h`, so a port to another
architecture is one new `.c` file and one new branch in that header.

| Function | What it does |
|---|---|
| `sl_regs_get`, `sl_regs_set` | Read or write all the registers of a stopped process |
| `sl_syscall_nr`, `sl_arg`, `sl_retval` | Read one value from registers already fetched |
| `sl_set_syscall_nr` | Change which syscall runs, or cancel it with -1 |
| `sl_set_retval` | Change what the program receives as the result |
| `sl_arch_name` | Name the architecture, for logs and benchmarks |

### One ptrace call per stop

`sl_regs_get` fetches every register with a single `PTRACE_GETREGSET`, and the
read functions then work on that copy. Reading the number and six arguments one
at a time would cost seven calls into the kernel for every stop.

### The architecture is chosen when compiling

The Makefile compiles exactly one `arch_*.c`, chosen from `uname -m`. That keeps
the code that runs at every syscall stop free of any dispatch. The cost is that
a 64-bit build cannot trace a 32-bit program.

### Where the two architectures really differ

Reading is only a matter of different names. Writing is not:

- **Changing the syscall number.** On x86-64 it is part of the general registers.
  On aarch64 the kernel has already copied `x8` by the time the tracer sees the
  stop, so writing `x8` succeeds and changes nothing. The copy has its own
  register set, `NT_ARM_SYSTEM_CALL`, and that is what has to be written.
- **Cancelling a call.** A call cancelled with -1 returns `ENOSYS` on x86-64. On
  aarch64 it returns its own first argument, because argument 0 and the return
  value share `x0`. So a tracer must always set the return value of a call it
  blocks.

Both mistakes are silent. The tracer would report that a call was blocked when it
had run, or the program would take a blocked call for a success.

### How it is checked

`make check` runs `arch-probe`, which traces a child that makes syscalls with
values chosen in advance and compares what the arch layer reports. For writes, it
checks what the kernel did and what the child received, not what the register
says afterwards. `make probe-test` then breaks the source in several ways and
requires `make check` to fail each time. Results are in
[ENVIRONMENT.md](ENVIRONMENT.md).

## Running in Docker

`make docker-test` runs `make check` in a container with Docker's default
security settings. It needs no `--cap-add` and no `--security-opt`.

Earlier versions of this repository passed `--cap-add=SYS_PTRACE` and
`--security-opt seccomp=unconfined`, and said that Docker would otherwise block
ptrace and seccomp. That was wrong. Each part of the sandbox has to get past two
separate gates, the kernel's own rules and Docker's filter, and it passes both:

| | Kernel rule | Docker's default seccomp profile |
|---|---|---|
| `ptrace(2)` | No capability is needed to trace your own child, which asks for it with `PTRACE_TRACEME` | Allowed on kernel 4.8 and later |
| `seccomp(2)` | No capability is needed once the process has set `no_new_privs` | Always allowed |

The second column is from
[Docker's published profile](https://github.com/moby/profiles/blob/main/seccomp/default.json).
Both columns were tested on 2 January 2027 with Docker Engine 29.9.2, kernel
7.0.14-linuxkit, aarch64:

| Container settings | `make check` |
|---|---|
| Default | pass |
| User 1000, `--cap-drop=ALL`, `--security-opt no-new-privileges` | pass |
| The two old flags | pass |
| A custom profile that denies `seccomp` | fails in `seccomp_install` |
| A custom profile that denies `ptrace` | fails in `arch-probe` |

The last two rows show that the checks would notice a container that really did
block either call. If that happens with an older engine or a stricter profile,
allow that one call in a custom profile. `seccomp=unconfined` also works, but it
turns off Docker's filter for everything in the container, which is a poor trade
when the purpose is to run untrusted programs.

### What Docker's filter still changes

A container has a second filter, and the program being traced is under it too.
Some syscalls therefore give a different result there. On the same engine:

| Call | Default container | `seccomp=unconfined` |
|---|---|---|
| `clone3`, null arguments | `ENOSYS` | `EINVAL` |
| `io_uring_setup`, null arguments | `EPERM` | `EFAULT` |
| `unshare(CLONE_NEWUSER)` | `EPERM` | succeeds |

`EINVAL` and `EFAULT` mean that the kernel really looked at the call. This
matters in three places later on:

- **Logs and baselines.** A program that gets `ENOSYS` from `clone3` falls back
  to another call, so the same program can leave a different trace in a
  container. Compare runs only from the same kind of environment.
- **Escape tests.** An escape that fails in a container may have been stopped by
  Docker, not by SandboxLite. These tests belong in the VM.
- **Benchmarks.** Docker's filter runs on every syscall and adds its own cost, so
  overhead is measured in the VM as well.

This is why development happens in a VM although the container passes the same
checks.
